#include "PCH.h"
#include "engine/PhantomVisualAdapter.h"

#include <algorithm>
#include <cmath>

namespace SITD::Engine
{
  namespace
  {
    constexpr float         kWarmupIntervalSeconds = 6.0f;
    constexpr std::uint32_t kWarmupSlots           = 6u;
    constexpr float         kCloneMatchRadiusSq    = 220.0f * 220.0f;
    constexpr float         kTrailMatchRadiusSq    = 750.0f * 750.0f;

    bool IsTerminalState(GhostTrailsAPI::State state) noexcept
    {
      using S = GhostTrailsAPI::State;
      return state == S::Completed || state == S::Partial || state == S::Failed || state == S::Canceled;
    }

    bool IsDarkEntryAppearance(const Domain::OpenStealthConfig& config) noexcept
    {
      if (config.useGhostTrailsDefault) return false;
      return config.phantomColorRGBA[0] <= 0.10f && config.phantomColorRGBA[1] <= 0.10f &&
             config.phantomColorRGBA[2] <= 0.10f && config.phantomIntensity <= 0.10f;
    }

    bool IsDarkDashAppearance(const Domain::OpenStealthConfig& config) noexcept
    {
      if (config.useGhostTrailsDefault) return false;
      return config.dashGhostColorRGBA[0] <= 0.10f && config.dashGhostColorRGBA[1] <= 0.10f &&
             config.dashGhostColorRGBA[2] <= 0.10f && config.dashGhostIntensity <= 0.10f;
    }

    // Recolors a detached GhostTrails silhouette clone from fxwhite.dds to vanilla textures\black.dds
    // so scene lighting does not wash out a black shadow phantom into white/grey.
    bool DarkenGhostCloneTree(
      RE::NiAVObject*                           root,
      const RE::BSFadeNode*                     playerFadeNode,
      const RE::NiPointer<RE::NiSourceTexture>& blackTex)
    {
      if (!root || !blackTex) return false;

      bool                         modifiedAny = false;
      std::vector<RE::NiAVObject*> stack{root};
      while (!stack.empty()) {
        auto* obj = stack.back();
        stack.pop_back();
        if (!obj) continue;

        if (auto* geom = obj->AsGeometry()) {
          const auto& geomData = geom->GetGeometryRuntimeData();
          auto*       shader   = netimmerse_cast<RE::BSLightingShaderProperty*>(geomData.shaderProperty.get());
          if (shader && shader->material && shader->fadeNode && shader->fadeNode != playerFadeNode &&
              shader->flags.all(RE::BSShaderProperty::EShaderPropertyFlag::kOwnEmit)) {
            auto*      mat = static_cast<RE::BSLightingShaderMaterialBase*>(shader->material);
            const bool preservesTextureAlpha =
              geomData.alphaProperty &&
              (geomData.alphaProperty->GetAlphaTesting() || geomData.alphaProperty->GetAlphaBlending());

            if (!preservesTextureAlpha && mat->diffuseTexture.get() != blackTex.get()) {
              mat->diffuseTexture = blackTex;
              modifiedAny         = true;
            } else if (!preservesTextureAlpha && mat->diffuseTexture.get() == blackTex.get()) {
              modifiedAny = true;
            }
          }
        }

        if (auto* node = obj->AsNode()) {
          const auto& children = node->GetChildren();
          for (std::uint16_t i = 0; i < children.capacity(); ++i) {
            if (auto* child = children[i].get()) {
              stack.push_back(child);
            }
          }
        }
      }
      return modifiedAny;
    }
  }  // namespace

  void PhantomVisualAdapter::AcquireAPI()
  {
    if (api_) return;
    api_ = GhostTrailsAPI::RequestPluginAPI();
    if (api_) {
      logger::info("Connected to GhostTrails.dll API v1 (shadow phantom & dash trail enabled)");
    } else if (!warnedUnavailable_) {
      warnedUnavailable_ = true;
      logger::warn("GhostTrails.dll API v1 unavailable; entry shadow phantom silhouettes skipped");
    }
  }

  void PhantomVisualAdapter::SpawnEntryPhantom(
    std::uint64_t                    sessionId,
    RE::PlayerCharacter*             player,
    float                            lifetime,
    const Domain::OpenStealthConfig& config)
  {
    if (!config.enableEntryPhantom || !player) return;

    if (!api_) {
      AcquireAPI();
      if (!api_) return;
    }

    const auto handle = player->GetHandle().native_handle();
    if (handle == 0) return;

    const float safeLifetime = std::clamp(lifetime, 0.1f, 5.0f);

    GhostTrailsAPI::SpawnOptions opts{};
    if (config.useGhostTrailsDefault) {
      opts.appearance = api_->GetDefaultAppearance();
    } else {
      opts.appearance.red       = config.phantomColorRGBA[0];
      opts.appearance.green     = config.phantomColorRGBA[1];
      opts.appearance.blue      = config.phantomColorRGBA[2];
      opts.appearance.alpha     = config.phantomColorRGBA[3];
      opts.appearance.intensity = config.phantomIntensity;
      opts.appearance.rimPower  = config.phantomRimPower;
    }
    opts.count       = 1;
    opts.interval    = 0.0f;
    opts.lifetime    = safeLifetime;
    opts.retryWindow = 0.10f;
    opts.spawnWindow = 0.15f;

    GhostTrailsAPI::RequestID reqId{};
    const auto                res = api_->Spawn(handle, &opts, &reqId);
    if (res == GhostTrailsAPI::Result::Accepted && reqId != 0) {
      const auto pos = player->GetPosition();
      requests_.push_back(ActiveRequest{
        .sessionId        = sessionId,
        .requestId        = reqId,
        .releaseCountdown = safeLifetime + 0.15f,
        .ended            = false,
        .darkSilhouette   = IsDarkEntryAppearance(config),
        .darkApplied      = false,
        .multiCloneTrail  = false,
        .anchorX          = pos.x,
        .anchorY          = pos.y,
        .anchorZ          = pos.z,
      });
      logger::debug("session={} entry shadow phantom spawned (reqId={}, lifetime={:.2f}s)", sessionId, reqId, safeLifetime);
    } else {
      logger::warn("session={} GhostTrails Spawn rejected (result={})", sessionId, static_cast<std::uint32_t>(res));
    }
  }

  void PhantomVisualAdapter::SpawnDashTrail(
    RE::PlayerCharacter*             player,
    const Domain::OpenStealthConfig& config)
  {
    if (!config.enableDashGhosts || !player) {
      return;
    }

    if (!api_) {
      AcquireAPI();
      if (!api_) return;
    }

    const auto handle = player->GetHandle().native_handle();
    if (handle == 0) return;

    const std::uint32_t trailCount    = std::clamp(config.dashGhostCount, 1u, 16u);
    const float         trailInterval = std::clamp(config.dashGhostInterval, 0.0f, 0.25f);
    const float         trailLifetime = std::clamp(config.dashGhostLifetime, 0.1f, 3.0f);

    GhostTrailsAPI::SpawnOptions opts{};
    if (config.useGhostTrailsDefault) {
      opts.appearance = api_->GetDefaultAppearance();
    } else {
      opts.appearance.red       = config.dashGhostColorRGBA[0];
      opts.appearance.green     = config.dashGhostColorRGBA[1];
      opts.appearance.blue      = config.dashGhostColorRGBA[2];
      opts.appearance.alpha     = config.dashGhostColorRGBA[3];
      opts.appearance.intensity = config.dashGhostIntensity;
      opts.appearance.rimPower  = config.dashGhostRimPower;
    }
    opts.count       = trailCount;
    opts.interval    = trailInterval;
    opts.lifetime    = trailLifetime;
    opts.retryWindow = 0.05f;
    opts.spawnWindow = 0.0f;

    GhostTrailsAPI::RequestID reqId{};
    const auto                res = api_->Spawn(handle, &opts, &reqId);
    if (res == GhostTrailsAPI::Result::Accepted && reqId != 0) {
      const auto pos = player->GetPosition();
      requests_.push_back(ActiveRequest{
        .sessionId        = 0,
        .requestId        = reqId,
        // Extra linger headroom so slow-mo (0.22x world time) never releases the request while clones are still fading.
        .releaseCountdown = trailLifetime * 3.0f + 0.35f,
        .ended            = false,
        .darkSilhouette   = IsDarkDashAppearance(config),
        .darkApplied      = false,
        .multiCloneTrail  = true,
        .anchorX          = pos.x,
        .anchorY          = pos.y,
        .anchorZ          = pos.z,
      });
      logger::debug(
        "ShadowDash GhostTrails burst accepted (reqId={}, count={}, color=({:.2f},{:.2f},{:.2f},{:.2f}), intensity={:.2f})",
        reqId,
        trailCount,
        opts.appearance.red,
        opts.appearance.green,
        opts.appearance.blue,
        opts.appearance.alpha,
        opts.appearance.intensity);
    } else {
      logger::warn("ShadowDash GhostTrails Spawn rejected (result={})", static_cast<std::uint32_t>(res));
    }
  }

  void PhantomVisualAdapter::ApplyDarkSilhouetteOverrides(RE::PlayerCharacter* player)
  {
    if (!player) return;

    bool anyPending = false;
    for (const auto& req : requests_) {
      if (req.darkSilhouette && !req.darkApplied) {
        anyPending = true;
        break;
      }
    }
    if (!anyPending) return;

    if (!blackTexture_ && !triedLoadBlackTexture_) {
      triedLoadBlackTexture_ = true;
      RE::NiPointer<RE::NiTexture> tex;
      RE::BSShaderManager::GetTexture("textures\\black.dds", true, tex, false);
      blackTexture_.reset(netimmerse_cast<RE::NiSourceTexture*>(tex.get()));
      if (!blackTexture_) {
        logger::warn("Could not load textures\\black.dds for black shadow phantom");
      }
    }
    if (!blackTexture_) return;

    auto* playerRoot = player->Get3D(false);
    if (!playerRoot || !playerRoot->parent) return;

    const auto* playerFadeNode = netimmerse_cast<RE::BSFadeNode*>(playerRoot);
    auto*       sceneParent    = playerRoot->parent;
    const auto& children       = sceneParent->GetChildren();

    for (auto& req : requests_) {
      if (!req.darkSilhouette || (!req.multiCloneTrail && req.darkApplied)) continue;

      const float maxDistSq = req.multiCloneTrail ? kTrailMatchRadiusSq : kCloneMatchRadiusSq;
      for (std::uint16_t i = 0; i < children.capacity(); ++i) {
        auto* child = children[i].get();
        if (!child || child == playerRoot) continue;
        if (child->GetUserData() != nullptr) continue;
        if (child->GetFlags().all(RE::NiAVObject::Flag::kHidden)) continue;

        const float dx = child->world.translate.x - req.anchorX;
        const float dy = child->world.translate.y - req.anchorY;
        const float dz = child->world.translate.z - req.anchorZ;
        if ((dx * dx + dy * dy + dz * dz) > maxDistSq) continue;

        if (DarkenGhostCloneTree(child, playerFadeNode, blackTexture_) && !req.multiCloneTrail) {
          req.darkApplied = true;
          break;
        }
      }
    }
  }

  void PhantomVisualAdapter::Tick(float deltaSeconds, RE::PlayerCharacter* player, bool allowWarmup)
  {
    if (!api_) return;

    PollWarmup();
    ApplyDarkSilhouetteOverrides(player);

    if (deltaSeconds > 0.0f) {
      std::erase_if(requests_, [this, deltaSeconds](ActiveRequest& entry) {
        if (!entry.ended) {
          GhostTrailsAPI::Status status{};
          if (api_->GetStatus(entry.requestId, &status) != GhostTrailsAPI::Result::Accepted) {
            return true;
          }
          entry.ended = IsTerminalState(status.state);
          if (!entry.ended) {
            return false;
          }
        }
        entry.releaseCountdown -= deltaSeconds;
        if (entry.releaseCountdown <= 0.0f) {
          (void)api_->Release(entry.requestId);
          return true;
        }
        return false;
      });

      if (warmupCooldown_ > 0.0f) {
        warmupCooldown_ = std::max(0.0f, warmupCooldown_ - deltaSeconds);
      }
    }

    if (!player || !allowWarmup) return;

    const bool inCombat = player->IsInCombat();
    if ((inCombat || warmupCooldown_ <= 0.0f) && !warmupRequest_.has_value() && warmupCooldown_ <= 0.0f) {
      const auto handle = player->GetHandle().native_handle();
      if (handle != 0) {
        GhostTrailsAPI::RequestID prepId{};
        if (api_->Prepare(handle, kWarmupSlots, &prepId) == GhostTrailsAPI::Result::Accepted && prepId != 0) {
          warmupRequest_  = prepId;
          warmupCooldown_ = kWarmupIntervalSeconds;
        }
      }
    }
    wasInCombat_ = inCombat;
  }

  void PhantomVisualAdapter::Reset()
  {
    if (api_) {
      for (const auto& entry : requests_) {
        (void)api_->Cancel(entry.requestId);
        (void)api_->Release(entry.requestId);
      }
      if (warmupRequest_.has_value()) {
        (void)api_->Cancel(*warmupRequest_);
        (void)api_->Release(*warmupRequest_);
      }
    }
    requests_.clear();
    warmupRequest_.reset();
    warmupCooldown_ = 0.0f;
    wasInCombat_    = false;
  }

  void PhantomVisualAdapter::PollWarmup()
  {
    if (!api_ || !warmupRequest_.has_value()) return;

    GhostTrailsAPI::Status status{};
    const auto             res = api_->GetStatus(*warmupRequest_, &status);
    if (res != GhostTrailsAPI::Result::Accepted || IsTerminalState(status.state)) {
      if (res == GhostTrailsAPI::Result::Accepted) {
        (void)api_->Release(*warmupRequest_);
      }
      warmupRequest_.reset();
    }
  }
}  // namespace SITD::Engine
