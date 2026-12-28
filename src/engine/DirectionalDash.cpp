#include "PCH.h"
#include "engine/DirectionalDash.h"

#include "engine/HavokRayQueries.h"
#include "engine/PlayerVisualController.h"
#include "engine/StealthAudio.h"

#include <algorithm>
#include <cmath>

namespace SITD::Engine
{
  namespace
  {
    float EaseOutQuad(float t) noexcept
    {
      const float x = std::clamp(t, 0.0f, 1.0f);
      const float u = 1.0f - x;
      return 1.0f - u * u;
    }

    float SmoothStep(float x) noexcept
    {
      const float c = std::clamp(x, 0.0f, 1.0f);
      return c * c * (3.0f - 2.0f * c);
    }
  }  // namespace

  void DirectionalDash::SetCollisions(RE::PlayerCharacter* player, bool off) noexcept
  {
    if (off == collisionsOff_) {
      return;
    }
    if (!player) {
      if (!off) {
        collisionsOff_ = false;
      }
      return;
    }
    auto* controller = player->GetCharController();
    if (!controller) {
      if (!off) {
        collisionsOff_ = false;
      }
      return;
    }

    if (off) {
      hadNoCharCollisions_ = controller->flags.all(RE::CHARACTER_FLAGS::kNoCharacterCollisions);
      hadNotPushable_      = controller->flags.all(RE::CHARACTER_FLAGS::kNotPushable);
      controller->flags.set(RE::CHARACTER_FLAGS::kNoCharacterCollisions);
      controller->flags.set(RE::CHARACTER_FLAGS::kNotPushable);
    } else {
      if (!hadNoCharCollisions_) {
        controller->flags.reset(RE::CHARACTER_FLAGS::kNoCharacterCollisions);
      }
      if (!hadNotPushable_) {
        controller->flags.reset(RE::CHARACTER_FLAGS::kNotPushable);
      }
    }
    collisionsOff_ = off;
  }

  void DirectionalDash::SetFovOffset(float desiredOffset) noexcept
  {
    const float safeDesired = std::isfinite(desiredOffset) ? std::clamp(desiredOffset, 0.0f, 20.0f) : 0.0f;
    const float delta       = safeDesired - fovApplied_;
    if (std::fabs(delta) < 1e-4f) {
      return;
    }
    if (auto* cam = RE::PlayerCamera::GetSingleton()) {
      auto& rd2 = cam->GetRuntimeData2();
      rd2.worldFOV += delta;
      rd2.firstPersonFOV += delta;
    }
    fovApplied_ = safeDesired;
  }

  void DirectionalDash::RestoreFovOffset() noexcept
  {
    SetFovOffset(0.0f);
    fovDecaying_     = false;
    fovDecayStart_   = 0.0f;
    fovDecayElapsed_ = 0.0f;
  }

  bool DirectionalDash::Start(
    RE::PlayerCharacter*             player,
    const Domain::Command&           cmd,
    const Domain::OpenStealthConfig& config,
    StealthAudio*                    audio)
  {
    if (!player || player->IsDead() || !config.enableDirectionalDash) {
      return false;
    }

    Reset(player);

    const float dx   = cmd.directionalDashDir.x;
    const float dy   = cmd.directionalDashDir.y;
    const float dLen = std::hypot(dx, dy);
    if (!std::isfinite(dLen) || dLen < 1e-4f) {
      return false;
    }

    active_            = true;
    startPos_          = player->GetPosition();
    dirX_              = dx / dLen;
    dirY_              = dy / dLen;
    totalDistance_     = std::clamp(cmd.directionalDashDistance, 100.0f, 900.0f);
    distanceTraveled_  = 0.0f;
    duration_          = std::clamp(cmd.directionalDashDuration, 0.08f, 0.60f);
    elapsed_           = 0.0f;
    dissolveAlpha_     = std::clamp(cmd.directionalDashDissolveAlpha, 0.02f, 1.0f);
    passThroughActors_ = cmd.directionalDashPassThroughActors;

    if (passThroughActors_) {
      SetCollisions(player, true);
    }

    if (cmd.directionalDashStaminaCost > 0.0f) {
      if (auto* av = player->AsActorValueOwner()) {
        av->DamageActorValue(RE::ActorValue::kStamina, cmd.directionalDashStaminaCost);
      }
    }

    auto& visuals = GetPlayerVisualController();
    if (visuals.IsActive()) {
      savedAlpha_ = visuals.TargetAlpha();
      visuals.UpdateLiveAlpha(player, dissolveAlpha_);
      alphaApplied_ = true;
    }

    fovDecaying_ = false;
    SetFovOffset(kFovPeakDeg);

    if (audio) {
      audio->PlayDirectionalDashSound(startPos_, config);
    }

    logger::debug(
      "Directional Shadow Dash started (dir=({:.2f},{:.2f}), dist={:.0f}, dur={:.2f}s, passActors={})",
      dirX_,
      dirY_,
      totalDistance_,
      duration_,
      passThroughActors_);
    return true;
  }

  void DirectionalDash::Tick(
    RE::PlayerCharacter*             player,
    float                            dt,
    const Domain::OpenStealthConfig& config,
    bool                             isShroudActive)
  {
    if (dt <= 0.0f) {
      return;
    }

    if (!active_) {
      if (fovDecaying_) {
        fovDecayElapsed_ += dt;
        const float t = std::clamp(fovDecayElapsed_ / kFovDecaySec, 0.0f, 1.0f);
        SetFovOffset(fovDecayStart_ * (1.0f - SmoothStep(t)));
        if (t >= 1.0f) {
          RestoreFovOffset();
        }
      }
      return;
    }

    if (!player || player->IsDead()) {
      Reset(player);
      return;
    }

    elapsed_ += dt;
    const float rawT       = std::clamp(elapsed_ / std::max(0.05f, duration_), 0.0f, 1.0f);
    const float targetDist = totalDistance_ * EaseOutQuad(rawT);
    const float stepDist   = targetDist - distanceTraveled_;

    const RE::NiPoint3 curPos     = player->GetPosition();
    auto*              parentCell = player->GetParentCell();
    RE::bhkWorld*      world      = parentCell ? parentCell->GetbhkWorld() : nullptr;
    bool               hitWall    = false;

    if (stepDist > 0.25f) {
      const float probeDist = stepDist + kWallMarginUnits;
      float       waistFrac = 1.0f;
      float       chestFrac = 1.0f;
      if (world) {
        const RE::NiPoint3 waistFrom{curPos.x, curPos.y, curPos.z + 45.0f};
        const RE::NiPoint3 waistTo{curPos.x + dirX_ * probeDist, curPos.y + dirY_ * probeDist, curPos.z + 45.0f};
        const RE::NiPoint3 chestFrom{curPos.x, curPos.y, curPos.z + 90.0f};
        const RE::NiPoint3 chestTo{curPos.x + dirX_ * probeDist, curPos.y + dirY_ * probeDist, curPos.z + 90.0f};
        (void)HavokRayQueries::CastClearRay(world, waistFrom, waistTo, player, nullptr, waistFrac, passThroughActors_);
        (void)HavokRayQueries::CastClearRay(world, chestFrom, chestTo, player, nullptr, chestFrac, passThroughActors_);
      }

      const float minFrac   = std::min(waistFrac, chestFrac);
      float       allowed   = stepDist;
      if (minFrac < 0.999f) {
        allowed = std::max(0.0f, minFrac * probeDist - kWallMarginUnits);
        hitWall = true;
      }

      if (allowed > 0.05f) {
        const float nextX   = curPos.x + dirX_ * allowed;
        const float nextY   = curPos.y + dirY_ * allowed;
        float       groundZ = curPos.z;
        if (world && HavokRayQueries::SampleGroundZ(world, nextX, nextY, curPos.z, 36.0f, 80.0f, 40.0f, groundZ, player)) {
          groundZ = std::clamp(groundZ, startPos_.z - 220.0f, startPos_.z + 140.0f);
          player->SetPosition(RE::NiPoint3{nextX, nextY, groundZ}, true);
        } else {
          player->SetPosition(RE::NiPoint3{nextX, nextY, curPos.z}, true);
        }
        distanceTraveled_ += allowed;
      }
    }

    if (rawT >= 1.0f || hitWall) {
      active_ = false;
      SetCollisions(player, false);
      if (alphaApplied_) {
        auto& visuals = GetPlayerVisualController();
        if (visuals.IsActive()) {
          visuals.UpdateLiveAlpha(player, isShroudActive ? config.playerStealthAlpha : 1.0f);
        }
        alphaApplied_ = false;
      }
      if (fovApplied_ > 0.01f) {
        fovDecaying_     = true;
        fovDecayStart_   = fovApplied_;
        fovDecayElapsed_ = 0.0f;
      }
    }
  }

  void DirectionalDash::Reset(RE::PlayerCharacter* player) noexcept
  {
    auto* targetPlayer = player ? player : RE::PlayerCharacter::GetSingleton();
    active_            = false;
    distanceTraveled_  = 0.0f;
    elapsed_           = 0.0f;
    SetCollisions(targetPlayer, false);
    if (alphaApplied_) {
      auto& visuals = GetPlayerVisualController();
      if (targetPlayer && visuals.IsActive()) {
        visuals.UpdateLiveAlpha(targetPlayer, savedAlpha_);
      }
      alphaApplied_ = false;
    }
    RestoreFovOffset();
  }
}  // namespace SITD::Engine
