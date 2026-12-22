#include "PCH.h"
#include "engine/ImGuiOpenStealthRenderer.h"

#include "engine/HavokRayQueries.h"
#include "engine/SMFBridge.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>

namespace SITD::Engine
{
  namespace
  {
    std::atomic<ImGuiOpenStealthRenderer*> g_activeRenderer{nullptr};

    constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;
    constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;

    float ComputeClipW(const float m[4][4], const Domain::Vec3& p) noexcept
    {
      return m[3][0] * p.x + m[3][1] * p.y + m[3][2] * p.z + m[3][3];
    }

    bool ProjectClippedPoint(
      const float              m[4][4],
      const RE::NiRect<float>& port,
      const SMF::ImVec2&       vpPos,
      const SMF::ImVec2&       vpSize,
      const Domain::Vec3&      p,
      SMF::ImVec2&             outScreen) noexcept
    {
      float xOut = 0.0f;
      float yOut = 0.0f;
      float zOut = 0.0f;
      const RE::NiPoint3 pt{p.x, p.y, p.z};
      if (!RE::NiCamera::WorldPtToScreenPt3(m, port, pt, xOut, yOut, zOut, 1e-5f)) {
        return false;
      }
      if (!std::isfinite(xOut) || !std::isfinite(yOut)) {
        return false;
      }
      outScreen.x = vpPos.x + xOut * vpSize.x;
      outScreen.y = vpPos.y + (1.0f - yOut) * vpSize.y;
      return true;
    }

    void DrawClippedTriangle3D(
      const SMF::Api&          api,
      SMF::ImDrawList*         drawList,
      const float              m[4][4],
      const RE::NiRect<float>& port,
      float                    minW,
      const SMF::ImVec2&       vpPos,
      const SMF::ImVec2&       vpSize,
      const Domain::Vec3&      p0,
      const Domain::Vec3&      p1,
      const Domain::Vec3&      p2,
      SMF::ImU32               color)
    {
      // Sutherland-Hodgman clipping against near plane w >= minW (produces 0, 3, or 4 vertices).
      const std::array<Domain::Vec3, 3> input{p0, p1, p2};
      std::array<Domain::Vec3, 4>       clipped{};
      std::size_t                       outCount = 0;

      Domain::Vec3 prev   = input[2];
      float        prevW  = ComputeClipW(m, prev);
      bool         prevIn = (prevW >= minW);

      for (std::size_t i = 0; i < 3; ++i) {
        const Domain::Vec3 curr   = input[i];
        const float        currW  = ComputeClipW(m, curr);
        const bool         currIn = (currW >= minW);

        if (currIn != prevIn) {
          const float denom = currW - prevW;
          if (std::fabs(denom) >= 1e-6f && outCount < 4) {
            const float t = (minW - prevW) / denom;
            clipped[outCount++] = Domain::Vec3{
              prev.x + (curr.x - prev.x) * t,
              prev.y + (curr.y - prev.y) * t,
              prev.z + (curr.z - prev.z) * t,
            };
          }
        }
        if (currIn && outCount < 4) {
          clipped[outCount++] = curr;
        }

        prev   = curr;
        prevW  = currW;
        prevIn = currIn;
      }

      if (outCount < 3) {
        return;
      }

      std::array<SMF::ImVec2, 4> screen{};
      for (std::size_t i = 0; i < outCount; ++i) {
        if (!ProjectClippedPoint(m, port, vpPos, vpSize, clipped[i], screen[i])) {
          return;
        }
      }

      api.addTriangleFilled(drawList, screen[0], screen[1], screen[2], color);
      if (outCount == 4) {
        api.addTriangleFilled(drawList, screen[0], screen[2], screen[3], color);
      }
    }

    void DrawClippedSegment3D(
      const SMF::Api&          api,
      SMF::ImDrawList*         drawList,
      const float              m[4][4],
      const RE::NiRect<float>& port,
      float                    minW,
      const SMF::ImVec2&       vpPos,
      const SMF::ImVec2&       vpSize,
      const Domain::Vec3&      p0,
      const Domain::Vec3&      p1,
      SMF::ImU32               color,
      float                    thickness)
    {
      Domain::Vec3 a   = p0;
      Domain::Vec3 b   = p1;
      float        wa  = ComputeClipW(m, a);
      float        wb  = ComputeClipW(m, b);
      const bool   inA = (wa >= minW);
      const bool   inB = (wb >= minW);
      if (!inA && !inB) {
        return;
      }
      if (inA != inB) {
        const float denom = wb - wa;
        if (std::fabs(denom) < 1e-6f) {
          return;
        }
        const float        t = (minW - wa) / denom;
        const Domain::Vec3 clipped{
          a.x + (b.x - a.x) * t,
          a.y + (b.y - a.y) * t,
          a.z + (b.z - a.z) * t,
        };
        if (!inA) {
          a = clipped;
        } else {
          b = clipped;
        }
      }
      SMF::ImVec2 sa{};
      SMF::ImVec2 sb{};
      if (ProjectClippedPoint(m, port, vpPos, vpSize, a, sa) && ProjectClippedPoint(m, port, vpPos, vpSize, b, sb)) {
        api.addLine(drawList, sa, sb, color, thickness);
      }
    }

    bool ShouldSuppressHud()
    {
      auto* ui = RE::UI::GetSingleton();
      if (!ui) return true;
      if (ui->IsMenuOpen(RE::MainMenu::MENU_NAME) || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) ||
          ui->IsMenuOpen(RE::MapMenu::MENU_NAME) || ui->IsMenuOpen(RE::JournalMenu::MENU_NAME) ||
          ui->IsMenuOpen(RE::BookMenu::MENU_NAME) || ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) ||
          ui->IsMenuOpen(RE::MagicMenu::MENU_NAME) || ui->IsMenuOpen(RE::StatsMenu::MENU_NAME)) {
        return true;
      }
      return false;
    }
  }  // namespace

  ImGuiOpenStealthRenderer::~ImGuiOpenStealthRenderer()
  {
    Shutdown();
  }

  bool ImGuiOpenStealthRenderer::Initialize()
  {
    if (initialized_) {
      return true;
    }
    if (!SMF::Initialize()) {
      return false;
    }

    const auto& api = SMF::GetApi();
    if (!api.available || !api.registerHudElement) {
      return false;
    }

    // Initialize D3D11 pass and publish active pointer BEFORE registering the render-thread HUD callback.
    (void)d3d11Pass_.Initialize();
    g_activeRenderer.store(this, std::memory_order_release);
    hudHandle_   = api.registerHudElement(&ImGuiOpenStealthRenderer::OnHudRenderThunk);
    initialized_ = (hudHandle_ >= 0);
    if (initialized_) {
      logger::info(
        "Registered ImGuiOpenStealthRenderer HUD element (handle={}, d3d11Decals={})",
        hudHandle_,
        d3d11Pass_.IsReady());
    } else {
      g_activeRenderer.store(nullptr, std::memory_order_release);
      d3d11Pass_.Shutdown();
      logger::warn("SKSEMenuFramework::RegisterHudElement returned invalid handle {}", hudHandle_);
    }
    return initialized_;
  }

  void ImGuiOpenStealthRenderer::Shutdown()
  {
    if (!initialized_) {
      return;
    }
    const auto& api = SMF::GetApi();
    if (api.available && api.unregisterHudElement && hudHandle_ >= 0) {
      api.unregisterHudElement(static_cast<std::uint64_t>(hudHandle_));
    }
    d3d11Pass_.Shutdown();
    hudHandle_   = -1;
    initialized_ = false;
    ImGuiOpenStealthRenderer* expected = this;
    (void)g_activeRenderer.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);
    Reset();
  }

  void ImGuiOpenStealthRenderer::Reset()
  {
    groundCache_.clear();
    shadowFade_ = 0.0f;
    std::scoped_lock lock(snapshotMutex_);
    snapshot_ = {};
  }

  float ImGuiOpenStealthRenderer::SampleGroundHeight(RE::bhkWorld* world, float x, float y, float baseZ) const
  {
    float hitZ = baseZ;
    if (!HavokRayQueries::SampleGroundZ(world, x, y, baseZ, 55.0f, 75.0f, 1000.0f, hitZ)) {
      return baseZ;
    }
    return std::clamp(hitZ, baseZ - 65.0f, baseZ + 50.0f);
  }

  float ImGuiOpenStealthRenderer::InterpolateSampledZ(
    const std::vector<float>& sampleZ,
    float                     baseZ,
    float                     angleFraction) const noexcept
  {
    if (sampleZ.empty()) {
      return baseZ + kGroundLift;
    }
    const std::size_t n = sampleZ.size();
    if (n == 1) {
      return sampleZ[0] + kGroundLift;
    }

    float wrapped = std::fmod(angleFraction, 1.0f);
    if (wrapped < 0.0f) {
      wrapped += 1.0f;
    }

    const float       scaled = wrapped * static_cast<float>(n);
    const std::size_t idx0   = static_cast<std::size_t>(scaled) % n;
    const std::size_t idx1   = (idx0 + 1) % n;
    const float       t      = scaled - std::floor(scaled);
    // Smooth cosine interpolation eliminates piecewise-linear kinks between terrain samples.
    const float       smooth = 0.5f - 0.5f * std::cos(t * std::numbers::pi_v<float>);
    const float       z      = sampleZ[idx0] + (sampleZ[idx1] - sampleZ[idx0]) * smooth;
    return z + kGroundLift;
  }

  void ImGuiOpenStealthRenderer::UpdateFrame(
    const Domain::OpenStealthRenderFrame& frame,
    const Domain::OpenStealthConfig&      config,
    RE::PlayerCharacter*                  player,
    float                                 dt)
  {
    if (!initialized_) {
      return;
    }

    const float safeDt = (std::isfinite(dt) && dt > 0.0f) ? dt : 0.0f;
    if (config.enableRenderer && frame.isActive) {
      shadowFade_ = std::min(1.0f, shadowFade_ + safeDt / 0.25f);
    } else {
      shadowFade_ = std::max(0.0f, shadowFade_ - safeDt / 0.20f);
    }

    RenderSnapshot next{};
    next.hasFrame          = true;
    next.suppressHud       = ShouldSuppressHud();
    next.isActive          = frame.isActive;
    next.isUnlimited       = frame.isUnlimited;
    next.remainingDuration = frame.remainingDuration;
    next.maxDuration       = frame.maxDuration;
    next.remainingCooldown = frame.remainingCooldown;
    next.maxCooldown       = frame.maxCooldown;
    next.maxThreatProgress = frame.maxThreatProgress;
    next.shadowFade        = shadowFade_;
    next.timeSeconds       = elapsedTime_;
    next.ambushMarker      = frame.ambushMarker;
    next.playerPosition    = frame.playerPosition;
    next.lightZones        = frame.lightZones;
    next.markedEnemies     = frame.markedEnemies;
    next.config            = config;

    const bool   hasVisibleMarks = config.enableMarkVisual && !frame.markedEnemies.empty();
    Domain::Vec3 camPos{};
    if (config.enableRenderer && (frame.isActive || shadowFade_ > 0.002f || hasVisibleMarks) && player) {
      elapsedTime_ += safeDt;

      if (auto* cam = RE::Main::WorldRootCamera()) {
        std::memcpy(next.camera.worldToCam, cam->GetRuntimeData().worldToCam, sizeof(next.camera.worldToCam));
        next.camera.port      = cam->GetRuntimeData2().port;
        next.camera.nearPlane = std::max(2.0f, cam->GetNearPlane());
        next.camera.valid     = true;
        camPos                = Domain::Vec3{cam->world.translate.x, cam->world.translate.y, cam->world.translate.z};
      }
    }

    if (config.enableRenderer && (frame.isActive || shadowFade_ > 0.002f) && player) {
      const bool wantD3D11 = (config.rendererMode != "imgui") && d3d11Pass_.IsReady() && next.camera.valid;
      if (wantD3D11) {
        if (D3D11DecalPass::BuildCameraRelativeInvViewProj(
              next.camera.worldToCam, camPos, next.d3d11Frame.invViewProjCamRel)) {
          const auto pPos                              = player->GetPosition();
          next.useD3D11                                = true;
          next.d3d11Frame.valid                        = true;
          next.d3d11Frame.timeSeconds                  = elapsedTime_;
          next.d3d11Frame.playerRelPosX                = pPos.x - camPos.x;
          next.d3d11Frame.playerRelPosY                = pPos.y - camPos.y;
          next.d3d11Frame.playerRelPosZ                = pPos.z - camPos.z;
          next.d3d11Frame.shadowFade                   = shadowFade_;
          next.d3d11Frame.shadowWorldDesaturation      = config.enableShadowWorld ? config.shadowWorldDesaturation : 0.0f;
          next.d3d11Frame.shadowWorldDarken            = config.enableShadowWorld ? config.shadowWorldDarken : 0.0f;
          next.d3d11Frame.circleLightIntensity         = config.circleLightIntensity;
          next.d3d11Frame.vignetteStrength             = config.enableVignette ? config.vignetteStrength : 0.0f;
          next.d3d11Frame.maxThreatProgress            = frame.maxThreatProgress;
          next.d3d11Frame.shadowWorldTintRGBA          = config.enableShadowWorld ? config.shadowWorldTintRGBA : std::array<float, 4>{1.0f, 1.0f, 1.0f, 0.0f};
          next.d3d11Frame.circleColorRGBA              = config.circleColorRGBA;
          next.d3d11Frame.highAlertCircleColorRGBA     = config.highAlertCircleColorRGBA;
          next.d3d11Frame.coneColorRGBA                = config.coneColorRGBA;

          float dynX = 1.0f;
          float dynY = 1.0f;
          if (const auto* bsState = RE::BSGraphics::State::GetSingleton()) {
            const auto& rd = bsState->GetRuntimeData();
            if (std::isfinite(rd.dynamicResolutionWidthRatio) && rd.dynamicResolutionWidthRatio > 0.1f &&
                rd.dynamicResolutionWidthRatio <= 1.0f) {
              dynX = rd.dynamicResolutionWidthRatio;
            }
            if (std::isfinite(rd.dynamicResolutionHeightRatio) && rd.dynamicResolutionHeightRatio > 0.1f &&
                rd.dynamicResolutionHeightRatio <= 1.0f) {
              dynY = rd.dynamicResolutionHeightRatio;
            }
          }
          const float mainHalfDeg  = std::clamp(config.mainVisionAngleDeg, 15.0f, 180.0f) * 0.5f;
          const float totalHalfDeg = std::min(180.0f, mainHalfDeg + std::max(0.0f, config.peripheralAngleDeg));
          next.d3d11Frame.visionMainHalfRad          = mainHalfDeg * kDegToRad;
          next.d3d11Frame.visionTotalHalfRad         = totalHalfDeg * kDegToRad;
          next.d3d11Frame.visionPeripheralRadiusMult = config.peripheralRadiusMult;
          next.d3d11Frame.visionConeOnly             = config.visionConeOnly;
          next.d3d11Frame.verticalUpRatio            = config.verticalUpRatio;
          next.d3d11Frame.verticalDownRatio          = config.verticalDownRatio;
          next.d3d11Frame.highlightLightZones        = config.highlightLightZones;
          next.d3d11Frame.lightZoneColorRGBA         = config.lightZoneColorRGBA;
          next.d3d11Frame.dynResScaleX               = dynX;
          next.d3d11Frame.dynResScaleY               = dynY;

          std::uint32_t gpuLightIdx = 0u;
          if (config.highlightLightZones) {
            for (const auto& light : frame.lightZones) {
              if (gpuLightIdx >= D3D11DecalFrameData::kMaxLightZones) break;
              next.d3d11Frame.lightZones[gpuLightIdx++] = LightZoneGpuData{
                .relPosX = light.position.x - camPos.x,
                .relPosY = light.position.y - camPos.y,
                .relPosZ = light.position.z - camPos.z,
                .radius  = light.radius,
              };
            }
          }
          next.d3d11Frame.lightZoneCount = gpuLightIdx;

          std::uint32_t gpuIdx = 0u;
          for (const auto& enemy : frame.enemies) {
            if (gpuIdx >= D3D11DecalFrameData::kMaxEnemies) break;
            std::uint32_t bits = 0u;
            if (enemy.hasLOS) bits |= 1u;
            if (enemy.isHighAlert) bits |= 2u;
            if (enemy.isHighLevel) bits |= 4u;

            next.d3d11Frame.enemies[gpuIdx++] = DecalEnemyGpuData{
              .relPosX          = enemy.position.x - camPos.x,
              .relPosY          = enemy.position.y - camPos.y,
              .relPosZ          = enemy.position.z - camPos.z,
              .visualRadius     = enemy.visualRadius,
              .coneProgress     = enemy.coneProgress,
              .coneYawRad       = enemy.coneYawRad,
              .coneHalfAngleRad = enemy.coneHalfAngleDeg * kDegToRad,
              .flags            = static_cast<float>(bits),
              .facingYawRad     = enemy.facingYawRad,
            };
          }
          next.d3d11Frame.enemyCount = gpuIdx;
        }
      }

      if (next.useD3D11) {
        // Lightweight metadata only for 2D off-screen threat arcs (zero ground raycasts!).
        next.enemies.reserve(frame.enemies.size());
        for (const auto& enemy : frame.enemies) {
          PreparedEnemyVisual vis{};
          vis.center       = Domain::Vec3{enemy.position.x, enemy.position.y, enemy.position.z + kGroundLift};
          vis.coneProgress = enemy.coneProgress;
          next.enemies.push_back(std::move(vis));
        }
        groundCache_.clear();
      } else {
        for (auto& [id, entry] : groundCache_) {
          entry.age += safeDt;
          entry.seen = false;
        }

        auto*         parentCell    = player->GetParentCell();
        RE::bhkWorld* world         = parentCell ? parentCell->GetbhkWorld() : nullptr;
        const auto    sampleCount   = config.groundSamplePoints;
        const auto    circleSegs    = std::clamp(config.circleSegments, 16u, 96u);
        std::uint32_t raycastsSpent = 0u;

        next.enemies.reserve(frame.enemies.size());

        for (const auto& enemy : frame.enemies) {
          auto [cacheIt, isNew] = groundCache_.try_emplace(enemy.actorFormId, GroundCacheEntry{});
          auto& entry           = cacheIt->second;
          entry.seen            = true;

          const float dx          = enemy.position.x - entry.lastPos.x;
          const float dy          = enemy.position.y - entry.lastPos.y;
          const float dz          = enemy.position.z - entry.lastPos.z;
          const bool  movedFar    = (dx * dx + dy * dy + dz * dz) > kGroundMoveThresholdSq;
          const bool  radiusDelta = std::fabs(enemy.visualRadius - entry.lastRadius) > 10.0f;
          const bool  sizeChanged = entry.sampleZ.size() != sampleCount;

          if (sampleCount == 0) {
            entry.sampleZ.clear();
          } else if (
            (isNew || entry.age >= kGroundRefreshIntervalSec || movedFar || radiusDelta || sizeChanged) &&
            (raycastsSpent + sampleCount <= kMaxGroundRaycastsPerFrame)) {
            entry.sampleZ.resize(sampleCount);
            for (std::uint32_t i = 0; i < sampleCount; ++i) {
              const float angle = kTwoPi * (static_cast<float>(i) / static_cast<float>(sampleCount));
              const float sx    = enemy.position.x + std::sin(angle) * enemy.visualRadius;
              const float sy    = enemy.position.y + std::cos(angle) * enemy.visualRadius;
              entry.sampleZ[i]  = SampleGroundHeight(world, sx, sy, enemy.position.z);
            }
            if (sampleCount >= 3) {
              std::vector<float> tmp(sampleCount);
              for (int pass = 0; pass < 3; ++pass) {
                for (std::uint32_t i = 0; i < sampleCount; ++i) {
                  const auto prevIdx = (i == 0) ? (sampleCount - 1) : (i - 1);
                  const auto nextIdx = (i + 1) % sampleCount;
                  tmp[i]             = 0.25f * entry.sampleZ[prevIdx] + 0.50f * entry.sampleZ[i] + 0.25f * entry.sampleZ[nextIdx];
                }
                entry.sampleZ.swap(tmp);
              }
            }
            raycastsSpent += sampleCount;
            entry.lastPos    = enemy.position;
            entry.lastRadius = enemy.visualRadius;
            entry.age        = 0.0f;
          }

          PreparedEnemyVisual vis{};
          vis.center           = Domain::Vec3{enemy.position.x, enemy.position.y, enemy.position.z + kGroundLift};
          vis.visualRadius     = enemy.visualRadius;
          vis.facingYawRad     = enemy.facingYawRad;
          vis.coneProgress     = enemy.coneProgress;
          vis.coneYawRad       = enemy.coneYawRad;
          vis.coneHalfAngleDeg = enemy.coneHalfAngleDeg;
          vis.hasLOS           = enemy.hasLOS;
          vis.isHighAlert      = enemy.isHighAlert;
          vis.isHighLevel      = enemy.isHighLevel;

          auto buildArc = [&](float startYaw, float endYaw, float rad, std::uint32_t steps, std::vector<Domain::Vec3>& outPts) {
            if (endYaw - startYaw <= 1e-3f || steps == 0u) {
              return;
            }
            outPts.resize(steps + 1u);
            for (std::uint32_t i = 0; i <= steps; ++i) {
              const float t   = static_cast<float>(i) / static_cast<float>(steps);
              const float yaw = startYaw + (endYaw - startYaw) * t;
              const float px  = enemy.position.x + std::sin(yaw) * rad;
              const float py  = enemy.position.y + std::cos(yaw) * rad;
              const float pz  = InterpolateSampledZ(entry.sampleZ, enemy.position.z, yaw / kTwoPi);
              outPts[i]       = Domain::Vec3{px, py, pz};
            }
          };

          const float mainHalfRad  = std::clamp(config.mainVisionAngleDeg, 15.0f, 180.0f) * 0.5f * kDegToRad;
          const float totalHalfRad = std::min(std::numbers::pi_v<float>, mainHalfRad + std::max(0.0f, config.peripheralAngleDeg) * kDegToRad);
          const float periphRadius = enemy.visualRadius * config.peripheralRadiusMult;
          const auto  mainSteps    = std::max(6u, circleSegs / 3u);
          const auto  wingSteps    = std::max(4u, circleSegs / 6u);

          buildArc(enemy.facingYawRad - mainHalfRad, enemy.facingYawRad + mainHalfRad, enemy.visualRadius, mainSteps, vis.mainArcPoints);
          if (totalHalfRad > mainHalfRad + 1e-3f) {
            buildArc(enemy.facingYawRad - totalHalfRad, enemy.facingYawRad - mainHalfRad, periphRadius, wingSteps, vis.leftPeriphArcPoints);
            buildArc(enemy.facingYawRad + mainHalfRad, enemy.facingYawRad + totalHalfRad, periphRadius, wingSteps, vis.rightPeriphArcPoints);
          }
          if (!config.visionConeOnly && totalHalfRad < std::numbers::pi_v<float> - 1e-3f) {
            buildArc(
              enemy.facingYawRad + totalHalfRad,
              enemy.facingYawRad + kTwoPi - totalHalfRad,
              enemy.visualRadius,
              std::max(6u, circleSegs / 2u),
              vis.backArcPoints);
          }

          // Directional gaze sightline + forward chevron on ground plane.
          const float fx        = std::sin(enemy.facingYawRad);
          const float fy        = std::cos(enemy.facingYawRad);
          const float rx        = fy;
          const float ry        = -fx;
          const float tipDist   = std::clamp(enemy.visualRadius * 0.30f, 55.0f, 125.0f);
          const float startDist = 26.0f;
          const float chevHalfW = std::clamp(enemy.visualRadius * 0.09f, 18.0f, 32.0f);
          const float gazeZ     = vis.center.z + 1.5f;
          vis.hasGazeIndicator  = true;
          vis.gazeStart         = Domain::Vec3{enemy.position.x + fx * startDist, enemy.position.y + fy * startDist, gazeZ};
          vis.gazeTip           = Domain::Vec3{enemy.position.x + fx * tipDist, enemy.position.y + fy * tipDist, gazeZ};
          vis.chevLeft          = Domain::Vec3{
            vis.gazeTip.x - fx * chevHalfW - rx * chevHalfW, vis.gazeTip.y - fy * chevHalfW - ry * chevHalfW, gazeZ};
          vis.chevRight = Domain::Vec3{
            vis.gazeTip.x - fx * chevHalfW + rx * chevHalfW, vis.gazeTip.y - fy * chevHalfW + ry * chevHalfW, gazeZ};

          if (enemy.coneProgress > 0.01f) {
            const float coneLen = enemy.visualRadius * std::clamp(enemy.coneProgress, 0.0f, 1.0f);
            const float halfRad = enemy.coneHalfAngleDeg * kDegToRad;
            vis.coneArcPoints.resize(kConeWedgeSteps + 1);
            for (std::uint32_t i = 0; i <= kConeWedgeSteps; ++i) {
              const float t        = static_cast<float>(i) / static_cast<float>(kConeWedgeSteps);
              const float yaw      = enemy.coneYawRad - halfRad + (2.0f * halfRad * t);
              const float frac     = yaw / kTwoPi;
              const float px       = enemy.position.x + std::sin(yaw) * coneLen;
              const float py       = enemy.position.y + std::cos(yaw) * coneLen;
              const float rimZ     = InterpolateSampledZ(entry.sampleZ, enemy.position.z, frac);
              const float pz       = vis.center.z + (rimZ - vis.center.z) * std::clamp(enemy.coneProgress, 0.0f, 1.0f) + 1.0f;
              vis.coneArcPoints[i] = Domain::Vec3{px, py, pz};
            }
          }

          next.enemies.push_back(std::move(vis));
        }

        std::erase_if(groundCache_, [](const auto& pair) { return !pair.second.seen; });
      }
    } else if (!frame.isActive) {
      groundCache_.clear();
    }

    std::scoped_lock lock(snapshotMutex_);
    snapshot_ = std::move(next);
  }

  void ImGuiOpenStealthRenderer::OnHudRenderThunk()
  {
    if (auto* renderer = g_activeRenderer.load(std::memory_order_acquire)) {
      renderer->RenderHud();
    }
  }

  void ImGuiOpenStealthRenderer::OnD3D11CallbackThunk(const SMF::ImDrawList*, const void*)
  {
    if (auto* renderer = g_activeRenderer.load(std::memory_order_acquire)) {
      renderer->RenderD3D11Callback();
    }
  }

  void ImGuiOpenStealthRenderer::RenderD3D11Callback()
  {
    d3d11Pass_.Render(
      pendingD3D11Frame_,
      pendingViewportPos_.x,
      pendingViewportPos_.y,
      pendingViewportSize_.x,
      pendingViewportSize_.y);
  }

  void ImGuiOpenStealthRenderer::RenderHud()
  {
    const auto& api = SMF::GetApi();
    if (!api.available) {
      return;
    }

    RenderSnapshot snap{};
    {
      std::scoped_lock lock(snapshotMutex_);
      snap = snapshot_;
    }

    if (!snap.hasFrame || snap.suppressHud || !snap.config.enableRenderer) {
      return;
    }

    auto* vp = api.getMainViewport ? api.getMainViewport() : nullptr;
    auto* bg = api.getBackgroundDrawList ? api.getBackgroundDrawList() : nullptr;
    auto* fg = api.getForegroundDrawList ? api.getForegroundDrawList() : nullptr;
    if (!vp || !bg || !fg || vp->size.x <= 1.0f || vp->size.y <= 1.0f) {
      return;
    }

    const SMF::ImVec2 vpPos  = vp->pos;
    const SMF::ImVec2 vpSize = vp->size;

    // 1. ImGui fallback vignette only when D3D11 radial vignette is not active.
    if (!snap.useD3D11 && snap.shadowFade > 0.002f && snap.config.enableVignette) {
      const float threat = std::clamp(snap.maxThreatProgress, 0.0f, 1.0f);
      const float edgeR  = 0.04f + 0.34f * threat;
      const float edgeG  = 0.04f * (1.0f - threat);
      const float edgeB  = 0.12f * (1.0f - threat);
      const float edgeA  = (0.36f + 0.24f * threat) * snap.shadowFade * snap.config.vignetteStrength;

      const SMF::ImU32 colEdge  = SMF::PackRGBA(edgeR, edgeG, edgeB, edgeA);
      const SMF::ImU32 colClear = SMF::PackRGBA(edgeR, edgeG, edgeB, 0.0f);

      const float bandY = vpSize.y * 0.14f;
      const float bandX = vpSize.x * 0.10f;

      // Top
      api.addRectFilledMultiColor(bg, vpPos, {vpPos.x + vpSize.x, vpPos.y + bandY}, colEdge, colEdge, colClear, colClear);
      // Bottom
      api.addRectFilledMultiColor(
        bg, {vpPos.x, vpPos.y + vpSize.y - bandY}, {vpPos.x + vpSize.x, vpPos.y + vpSize.y}, colClear, colClear, colEdge, colEdge);
      // Left
      api.addRectFilledMultiColor(bg, vpPos, {vpPos.x + bandX, vpPos.y + vpSize.y}, colEdge, colClear, colClear, colEdge);
      // Right
      api.addRectFilledMultiColor(
        bg, {vpPos.x + vpSize.x - bandX, vpPos.y}, {vpPos.x + vpSize.x, vpPos.y + vpSize.y}, colClear, colEdge, colEdge, colClear);
    }

    // 2. Stealth Vision (desaturation + radial vignette) & 3D ground detection lighting.
    if ((snap.isActive || snap.shadowFade > 0.002f) && snap.camera.valid) {
      const bool d3d11HasWork =
        snap.d3d11Frame.shadowWorldDesaturation > 0.002f || snap.d3d11Frame.shadowWorldDarken > 0.002f ||
        snap.d3d11Frame.vignetteStrength > 0.002f || snap.d3d11Frame.enemyCount > 0u ||
        (snap.d3d11Frame.highlightLightZones && snap.d3d11Frame.lightZoneCount > 0u);
      if (snap.useD3D11 && api.addCallback && d3d11HasWork) {
        pendingD3D11Frame_   = snap.d3d11Frame;
        pendingViewportPos_  = vpPos;
        pendingViewportSize_ = vpSize;
        api.addCallback(bg, &ImGuiOpenStealthRenderer::OnD3D11CallbackThunk, nullptr);
      }

      const auto& m    = snap.camera.worldToCam;
      const auto& port = snap.camera.port;
      const float minW = snap.camera.nearPlane;

      // ImGui fallback: draw bright local light dispel zones on ground plane.
      if (!snap.useD3D11 && snap.config.highlightLightZones && !snap.lightZones.empty()) {
        constexpr int kLightSegs = 28;
        const float   planeZ     = snap.playerPosition.z + kGroundLift;
        for (const auto& light : snap.lightZones) {
          const float dz = planeZ - light.position.z;
          const float r2 = light.radius * light.radius - dz * dz;
          if (r2 <= 64.0f) {
            continue;
          }
          const float        horizR  = std::sqrt(r2);
          const float        losMul  = light.hasLOS ? 1.0f : 0.35f;
          const SMF::ImU32   fillCol = SMF::PackColor(snap.config.lightZoneColorRGBA, 0.30f * losMul);
          const SMF::ImU32   rimCol  = SMF::PackColor(snap.config.lightZoneColorRGBA, 0.85f * losMul);
          const Domain::Vec3 center{light.position.x, light.position.y, planeZ};
          Domain::Vec3       prev{};
          for (int s = 0; s <= kLightSegs; ++s) {
            const float        ang = kTwoPi * (static_cast<float>(s) / static_cast<float>(kLightSegs));
            const Domain::Vec3 cur{light.position.x + std::sin(ang) * horizR, light.position.y + std::cos(ang) * horizR, planeZ};
            if (s > 0) {
              DrawClippedTriangle3D(api, bg, m, port, minW, vpPos, vpSize, center, prev, cur, fillCol);
              DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, prev, cur, rimCol, 1.8f);
            }
            prev = cur;
          }
        }
      }

      for (const auto& enemy : snap.enemies) {
        if (!snap.useD3D11) {
          const auto& baseRgba = enemy.isHighAlert ? snap.config.highAlertCircleColorRGBA : snap.config.circleColorRGBA;
          const float fillMult = enemy.isHighLevel ? 0.58f : (enemy.isHighAlert ? 0.52f : 0.46f);
          const float losScale = enemy.hasLOS ? 1.0f : 0.34f;

          auto drawFan = [&](const std::vector<Domain::Vec3>& arc, float mult) {
            if (arc.size() < 2) return;
            const auto col = SMF::PackColor(baseRgba, mult * losScale);
            for (std::size_t i = 0; i + 1 < arc.size(); ++i) {
              DrawClippedTriangle3D(api, bg, m, port, minW, vpPos, vpSize, enemy.center, arc[i], arc[i + 1], col);
            }
          };

          drawFan(enemy.backArcPoints, fillMult * 0.22f);
          drawFan(enemy.leftPeriphArcPoints, fillMult * 0.40f);
          drawFan(enemy.rightPeriphArcPoints, fillMult * 0.40f);
          drawFan(enemy.mainArcPoints, fillMult);

          // Main/peripheral dividers & forward gaze indicator.
          const auto lineCol = SMF::PackColor(baseRgba, 0.78f * losScale);
          if (enemy.mainArcPoints.size() >= 2 && !enemy.leftPeriphArcPoints.empty()) {
            DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, enemy.center, enemy.mainArcPoints.front(), lineCol, 1.5f);
            DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, enemy.center, enemy.mainArcPoints.back(), lineCol, 1.5f);
          }
          if (enemy.hasGazeIndicator) {
            const auto gazeCol = SMF::PackColor(baseRgba, 0.95f * losScale);
            DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, enemy.gazeStart, enemy.gazeTip, gazeCol, 2.0f);
            DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, enemy.chevLeft, enemy.gazeTip, gazeCol, 2.2f);
            DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, enemy.chevRight, enemy.gazeTip, gazeCol, 2.2f);
          }

          if (enemy.coneProgress > 0.01f && enemy.coneArcPoints.size() >= 2) {
            const auto coneFillCol = SMF::PackColor(snap.config.coneColorRGBA, enemy.hasLOS ? 1.0f : 0.42f);
            for (std::size_t i = 0; i + 1 < enemy.coneArcPoints.size(); ++i) {
              DrawClippedTriangle3D(
                api, bg, m, port, minW, vpPos, vpSize, enemy.center, enemy.coneArcPoints[i], enemy.coneArcPoints[i + 1], coneFillCol);
            }
          }
        }

        // Off-screen directional red threat arc for enemies behind camera or outside viewport whose cone is filling.
        if (snap.config.enableOffscreenIndicators && enemy.coneProgress > 0.05f) {
          const float clipX = m[0][0] * enemy.center.x + m[0][1] * enemy.center.y + m[0][2] * enemy.center.z + m[0][3];
          const float clipY = m[1][0] * enemy.center.x + m[1][1] * enemy.center.y + m[1][2] * enemy.center.z + m[1][3];
          const float clipW = ComputeClipW(m, enemy.center);

          bool        isOffscreen = (clipW <= minW);
          SMF::ImVec2 proj{};
          if (!isOffscreen) {
            if (!ProjectClippedPoint(m, port, vpPos, vpSize, enemy.center, proj)) {
              isOffscreen = true;
            } else if (
              proj.x < vpPos.x || proj.x > vpPos.x + vpSize.x || proj.y < vpPos.y || proj.y > vpPos.y + vpSize.y) {
              isOffscreen = true;
            }
          }

          if (isOffscreen) {
            float dirX = clipX;
            float dirY = -clipY;  // screen Y grows downward
            if (clipW <= minW) {
              // Enemy is behind the camera: always bias the arc toward the bottom half so "behind" is unmistakable.
              dirY = std::max(std::fabs(dirY), 0.45f * std::max(1.0f, std::fabs(dirX)));
            }
            const float centerAngle = std::atan2(dirY, dirX);
            const float arcHalfRad  = (14.0f + 16.0f * enemy.coneProgress) * kDegToRad;
            const float cx          = vpPos.x + vpSize.x * 0.5f;
            const float cy          = vpPos.y + vpSize.y * 0.5f;
            const float rx          = vpSize.x * 0.36f;
            const float ry          = vpSize.y * 0.36f;

            const auto  arcCol = SMF::PackRGBA(0.72f, 0.08f, 0.08f, 0.50f + 0.50f * enemy.coneProgress);
            const float arcW   = 3.5f + 4.5f * enemy.coneProgress;

            constexpr int                    kArcSegs = 12;
            std::array<SMF::ImVec2, kArcSegs + 1> pts{};
            for (int s = 0; s <= kArcSegs; ++s) {
              const float t = static_cast<float>(s) / static_cast<float>(kArcSegs);
              const float a = centerAngle - arcHalfRad + (2.0f * arcHalfRad * t);
              pts[static_cast<std::size_t>(s)] = SMF::ImVec2{cx + std::cos(a) * rx, cy + std::sin(a) * ry};
            }
            api.addPolyline(fg, pts.data(), kArcSegs + 1, arcCol, SMF::kDrawFlagsNone, arcW);
          }
        }
      }
      // Sekiro / Shadow-of-Mordor minimalist assassin diamond mark on the crosshair target when Shadow Dash is ready.
      if (snap.isActive && snap.config.enableAmbushMark && snap.ambushMarker.valid &&
          ComputeClipW(m, snap.ambushMarker.worldPos) > minW) {
        SMF::ImVec2 pt{};
        if (ProjectClippedPoint(m, port, vpPos, vpSize, snap.ambushMarker.worldPos, pt)) {
          const float pulse = 1.0f + 0.12f * std::sin(snap.timeSeconds * 6.5f);
          const float outer = 11.5f * pulse;
          const float inner = 5.2f * pulse;
          const float tick  = 16.5f * pulse;

          const SMF::ImU32 darkBack = SMF::PackRGBA(0.02f, 0.02f, 0.03f, 0.78f);
          const SMF::ImU32 ringCol  = SMF::PackRGBA(0.96f, 0.22f, 0.22f, 0.94f);
          const SMF::ImU32 coreCol  = SMF::PackRGBA(1.00f, 0.88f, 0.84f, 0.96f);

          const std::array<SMF::ImVec2, 5> outerDia{
            SMF::ImVec2{pt.x, pt.y - outer},
            SMF::ImVec2{pt.x + outer, pt.y},
            SMF::ImVec2{pt.x, pt.y + outer},
            SMF::ImVec2{pt.x - outer, pt.y},
            SMF::ImVec2{pt.x, pt.y - outer},
          };
          const std::array<SMF::ImVec2, 4> innerDia{
            SMF::ImVec2{pt.x, pt.y - inner},
            SMF::ImVec2{pt.x + inner, pt.y},
            SMF::ImVec2{pt.x, pt.y + inner},
            SMF::ImVec2{pt.x - inner, pt.y},
          };

          // Subtle dark backing + crimson diamond outline + bright core diamond.
          api.addPolyline(fg, outerDia.data(), 5, darkBack, SMF::kDrawFlagsNone, 4.0f);
          api.addPolyline(fg, outerDia.data(), 5, ringCol, SMF::kDrawFlagsNone, 1.8f);
          api.addTriangleFilled(fg, innerDia[0], innerDia[1], innerDia[2], coreCol);
          api.addTriangleFilled(fg, innerDia[0], innerDia[2], innerDia[3], coreCol);

          // 4 subtle exterior cross-ticks (reads instantly as an execution/dash lock-on).
          api.addLine(fg, {pt.x - tick, pt.y}, {pt.x - outer - 2.0f, pt.y}, ringCol, 1.6f);
          api.addLine(fg, {pt.x + outer + 2.0f, pt.y}, {pt.x + tick, pt.y}, ringCol, 1.6f);
          api.addLine(fg, {pt.x, pt.y - tick}, {pt.x, pt.y - outer - 2.0f}, ringCol, 1.6f);
          api.addLine(fg, {pt.x, pt.y + outer + 2.0f}, {pt.x, pt.y + tick}, ringCol, 1.6f);

          // Hold-X circular charge ring around the diamond (fills clockwise over ShadowDashHoldDuration).
          if (snap.config.shadowDashOnHoldHotkey) {
            constexpr int   kRingSegs   = 28;
            constexpr float kRingRadius = 21.0f;
            constexpr float kStartAng   = -std::numbers::pi_v<float> * 0.5f;
            const float     charge      = std::clamp(snap.ambushMarker.chargeProgress, 0.0f, 1.0f);

            std::array<SMF::ImVec2, kRingSegs + 1> trackPts{};
            for (int s = 0; s <= kRingSegs; ++s) {
              const float a = kStartAng + kTwoPi * (static_cast<float>(s) / static_cast<float>(kRingSegs));
              trackPts[static_cast<std::size_t>(s)] =
                SMF::ImVec2{pt.x + std::cos(a) * kRingRadius, pt.y + std::sin(a) * kRingRadius};
            }

            if (charge > 0.005f) {
              api.addPolyline(
                fg, trackPts.data(), kRingSegs + 1, SMF::PackRGBA(0.02f, 0.02f, 0.03f, 0.68f), SMF::kDrawFlagsNone, 5.2f);
              api.addPolyline(
                fg, trackPts.data(), kRingSegs + 1, SMF::PackRGBA(0.95f, 0.85f, 0.85f, 0.22f), SMF::kDrawFlagsNone, 1.4f);

              const int activeSegs = std::max(1, static_cast<int>(std::ceil(charge * static_cast<float>(kRingSegs))));
              std::array<SMF::ImVec2, kRingSegs + 1> arcPts{};
              for (int s = 0; s <= activeSegs; ++s) {
                const float t = (static_cast<float>(s) / static_cast<float>(activeSegs)) * charge;
                const float a = kStartAng + kTwoPi * t;
                arcPts[static_cast<std::size_t>(s)] =
                  SMF::ImVec2{pt.x + std::cos(a) * kRingRadius, pt.y + std::sin(a) * kRingRadius};
              }

              const float      arcR     = 0.96f + 0.04f * charge;
              const float      arcG     = 0.22f + 0.62f * charge;
              const float      arcB     = 0.22f + 0.08f * charge;
              const SMF::ImU32 glowCol  = SMF::PackRGBA(arcR, arcG, arcB, 0.36f + 0.24f * charge);
              const SMF::ImU32 fillCol  = SMF::PackRGBA(arcR, arcG, arcB, 0.96f);
              api.addPolyline(fg, arcPts.data(), activeSegs + 1, glowCol, SMF::kDrawFlagsNone, 6.2f);
              api.addPolyline(fg, arcPts.data(), activeSegs + 1, fillCol, SMF::kDrawFlagsNone, 3.0f);
            } else {
              api.addPolyline(
                fg, trackPts.data(), kRingSegs + 1, SMF::PackRGBA(0.02f, 0.02f, 0.03f, 0.40f), SMF::kDrawFlagsNone, 3.2f);
              api.addPolyline(
                fg, trackPts.data(), kRingSegs + 1, SMF::PackRGBA(0.95f, 0.90f, 0.85f, 0.28f), SMF::kDrawFlagsNone, 1.3f);
            }
          }
        }
      }
    }

    // 2b. World-space Shadow Turn-Slow Mark sigils with radial countdown arcs (persists after Shroud ends).
    if (snap.config.enableMarkVisual && !snap.markedEnemies.empty() && snap.camera.valid) {
      const auto& m    = snap.camera.worldToCam;
      const auto& port = snap.camera.port;
      const float minW = snap.camera.nearPlane;

      // ImGui fallback: draw bright local light dispel zones on ground plane.
      if (!snap.useD3D11 && snap.config.highlightLightZones && !snap.lightZones.empty()) {
        constexpr int kLightSegs = 28;
        const float   planeZ     = snap.playerPosition.z + kGroundLift;
        for (const auto& light : snap.lightZones) {
          const float dz = planeZ - light.position.z;
          const float r2 = light.radius * light.radius - dz * dz;
          if (r2 <= 64.0f) {
            continue;
          }
          const float        horizR  = std::sqrt(r2);
          const float        losMul  = light.hasLOS ? 1.0f : 0.35f;
          const SMF::ImU32   fillCol = SMF::PackColor(snap.config.lightZoneColorRGBA, 0.30f * losMul);
          const SMF::ImU32   rimCol  = SMF::PackColor(snap.config.lightZoneColorRGBA, 0.85f * losMul);
          const Domain::Vec3 center{light.position.x, light.position.y, planeZ};
          Domain::Vec3       prev{};
          for (int s = 0; s <= kLightSegs; ++s) {
            const float        ang = kTwoPi * (static_cast<float>(s) / static_cast<float>(kLightSegs));
            const Domain::Vec3 cur{light.position.x + std::sin(ang) * horizR, light.position.y + std::cos(ang) * horizR, planeZ};
            if (s > 0) {
              DrawClippedTriangle3D(api, bg, m, port, minW, vpPos, vpSize, center, prev, cur, fillCol);
              DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, prev, cur, rimCol, 1.8f);
            }
            prev = cur;
          }
        }
      }

      constexpr int   kArcSegs  = 24;
      constexpr float kArcRadius = 17.5f;
      constexpr float kStartAng  = -std::numbers::pi_v<float> * 0.5f;

      for (const auto& mark : snap.markedEnemies) {
        if (mark.remainingSeconds <= 0.0f || mark.maxDuration <= 1e-3f) {
          continue;
        }
        if (ComputeClipW(m, mark.worldPos) <= minW) {
          continue;
        }
        SMF::ImVec2 pt{};
        if (!ProjectClippedPoint(m, port, vpPos, vpSize, mark.worldPos, pt)) {
          continue;
        }

        const float frac = std::clamp(mark.remainingSeconds / mark.maxDuration, 0.0f, 1.0f);
        const float fade = std::clamp(mark.remainingSeconds / 0.30f, 0.0f, 1.0f);
        const float pulse = 1.0f + 0.06f * std::sin(snap.timeSeconds * 5.0f);

        const SMF::ImU32 backRingCol = SMF::PackRGBA(0.06f, 0.03f, 0.10f, 0.62f * fade);
        const SMF::ImU32 arcGlowCol  = SMF::PackRGBA(0.76f, 0.32f, 0.98f, 0.94f * fade);
        const SMF::ImU32 coreCol     = SMF::PackRGBA(0.95f, 0.85f, 1.00f, 0.92f * fade);
        const SMF::ImU32 rimCol      = SMF::PackRGBA(0.88f, 0.24f, 0.68f, 0.90f * fade);

        // Full dark backing ring for readability against bright snow/torches.
        std::array<SMF::ImVec2, kArcSegs + 1> fullRing{};
        for (int s = 0; s <= kArcSegs; ++s) {
          const float a = kStartAng + kTwoPi * (static_cast<float>(s) / static_cast<float>(kArcSegs));
          fullRing[static_cast<std::size_t>(s)] = SMF::ImVec2{pt.x + std::cos(a) * kArcRadius, pt.y + std::sin(a) * kArcRadius};
        }
        api.addPolyline(fg, fullRing.data(), kArcSegs + 1, backRingCol, SMF::kDrawFlagsNone, 5.2f);

        // Clockwise remaining-duration arc from 12 o'clock.
        const int activeSegs = std::max(1, static_cast<int>(std::ceil(frac * static_cast<float>(kArcSegs))));
        std::array<SMF::ImVec2, kArcSegs + 1> arcPts{};
        for (int s = 0; s <= activeSegs; ++s) {
          const float t = (static_cast<float>(s) / static_cast<float>(activeSegs)) * frac;
          const float a = kStartAng + kTwoPi * t;
          arcPts[static_cast<std::size_t>(s)] = SMF::ImVec2{pt.x + std::cos(a) * kArcRadius, pt.y + std::sin(a) * kArcRadius};
        }
        api.addPolyline(fg, arcPts.data(), activeSegs + 1, arcGlowCol, SMF::kDrawFlagsNone, 2.8f);

        // Inner shadow-violet diamond + crisp center core.
        const float outer = 7.5f * pulse;
        const float inner = 3.2f * pulse;
        const std::array<SMF::ImVec2, 5> outerDia{
          SMF::ImVec2{pt.x, pt.y - outer},
          SMF::ImVec2{pt.x + outer, pt.y},
          SMF::ImVec2{pt.x, pt.y + outer},
          SMF::ImVec2{pt.x - outer, pt.y},
          SMF::ImVec2{pt.x, pt.y - outer},
        };
        const std::array<SMF::ImVec2, 4> innerDia{
          SMF::ImVec2{pt.x, pt.y - inner},
          SMF::ImVec2{pt.x + inner, pt.y},
          SMF::ImVec2{pt.x, pt.y + inner},
          SMF::ImVec2{pt.x - inner, pt.y},
        };
        api.addPolyline(fg, outerDia.data(), 5, rimCol, SMF::kDrawFlagsNone, 1.8f);
        api.addTriangleFilled(fg, innerDia[0], innerDia[1], innerDia[2], coreCol);
        api.addTriangleFilled(fg, innerDia[0], innerDia[2], innerDia[3], coreCol);
      }
    }

    // 3. Compact HUD timer / cooldown bar.
    if (snap.config.enableHudTimer && (snap.isActive || snap.remainingCooldown > 0.01f)) {
      const float barW = 220.0f;
      const float barH = 10.0f;
      const float barX = vpPos.x + (vpSize.x - barW) * 0.5f;
      const float barY = vpPos.y + vpSize.y * 0.87f;

      const SMF::ImU32 bgCol     = SMF::PackRGBA(0.05f, 0.05f, 0.08f, 0.72f);
      const SMF::ImU32 borderCol = SMF::PackRGBA(0.75f, 0.80f, 0.90f, 0.55f);

      float      fillFrac = 0.0f;
      SMF::ImU32 fillCol  = SMF::PackRGBA(0.55f, 0.65f, 0.95f, 0.85f);
      char       label[64]{};

      if (snap.isActive) {
        const float threat = std::clamp(snap.maxThreatProgress, 0.0f, 1.0f);
        fillFrac           = snap.isUnlimited ? 1.0f
                                              : ((snap.maxDuration > 1e-3f)
                                                   ? std::clamp(snap.remainingDuration / snap.maxDuration, 0.0f, 1.0f)
                                                   : 0.0f);
        fillCol = SMF::PackRGBA(0.45f + 0.55f * threat, 0.62f * (1.0f - threat) + 0.16f * threat, 0.95f * (1.0f - threat) + 0.16f * threat, 0.90f);
        if (snap.isUnlimited) {
          std::snprintf(label, sizeof(label), "Shroud of Shadow  INF");
        } else {
          std::snprintf(label, sizeof(label), "Shroud of Shadow  %.1fs", snap.remainingDuration);
        }
      } else {
        fillFrac = (snap.maxCooldown > 1e-3f) ? std::clamp(snap.remainingCooldown / snap.maxCooldown, 0.0f, 1.0f) : 0.0f;
        fillCol  = SMF::PackRGBA(0.55f, 0.58f, 0.65f, 0.70f);
        std::snprintf(label, sizeof(label), "Shroud Cooldown  %.1fs", snap.remainingCooldown);
      }

      api.addRectFilled(fg, {barX, barY}, {barX + barW, barY + barH}, bgCol, 3.0f, SMF::kDrawFlagsNone);
      if (fillFrac > 0.005f) {
        api.addRectFilled(fg, {barX, barY}, {barX + barW * fillFrac, barY + barH}, fillCol, 3.0f, SMF::kDrawFlagsNone);
      }
      api.addRect(fg, {barX, barY}, {barX + barW, barY + barH}, borderCol, 3.0f, SMF::kDrawFlagsNone, 1.0f);

      const SMF::ImVec2 textPos{barX, barY - 18.0f};
      api.addText(fg, {textPos.x + 1.0f, textPos.y + 1.0f}, SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.85f), label, nullptr);
      api.addText(fg, textPos, SMF::PackRGBA(0.92f, 0.95f, 1.0f, 0.95f), label, nullptr);
    }
  }
}  // namespace SITD::Engine
