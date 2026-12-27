#include "PCH.h"
#include "engine/NightBladeController.h"

#include "domain/NightBlade.h"
#include "engine/BackstabDebuffController.h"
#include "engine/GameEvents.h"
#include "engine/HavokRayQueries.h"
#include "engine/PlayerVisualController.h"
#include "engine/ShadowDash.h"
#include "engine/StealthAudio.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SITD::Engine
{
  namespace
  {
    float EaseOutCubic(float t) noexcept
    {
      const float x = std::clamp(t, 0.0f, 1.0f);
      const float u = 1.0f - x;
      return 1.0f - u * u * u;
    }

    void SetActorFade(RE::PlayerCharacter* player, float fade) noexcept
    {
      if (!player) return;
      for (const bool fp : {false, true}) {
        if (auto* root = player->Get3D(fp)) {
          if (auto* node = root->AsFadeNode()) {
            node->GetRuntimeData().currentFade = fade;
          }
        }
      }
    }

    float SmoothStep(float x) noexcept
    {
      const float c = std::clamp(x, 0.0f, 1.0f);
      return c * c * (3.0f - 2.0f * c);
    }

    bool IsSwordEquippedInHand(const RE::PlayerCharacter* player, bool leftHand, bool allowTwoHanded) noexcept
    {
      if (!player) {
        return false;
      }
      const auto* obj = player->GetEquippedObject(leftHand);
      if (!obj) {
        obj = player->GetEquippedObject(!leftHand);
      }
      const auto* weap = obj ? obj->As<RE::TESObjectWEAP>() : nullptr;
      if (!weap) {
        return false;
      }
      return weap->IsOneHandedSword() || (allowTwoHanded && weap->IsTwoHandedSword());
    }

    bool IsExcludedCleaveTarget(RE::Actor* actor, RE::PlayerCharacter* player)
    {
      if (!actor || !player || actor == player || actor->IsPlayerRef()) {
        return true;
      }
      if (actor->IsDead() || actor->IsDisabled() || actor->IsGhost() || actor->IsInBleedout() || actor->IsChild()) {
        return true;
      }
      if (!actor->Is3DLoaded() || !actor->Get3D()) {
        return true;
      }
      if (actor->IsPlayerTeammate() || actor->IsSummonedByPlayer()) {
        return true;
      }
      if (actor->IsAMount() && !actor->IsHostileToActor(player)) {
        return true;
      }
      if (actor->IsCommandedActor()) {
        if (const auto cmdr = actor->GetCommandingActor(); cmdr && cmdr->IsPlayerRef()) {
          return true;
        }
      }
      return false;
    }

    RE::NiMatrix3 BuildWaveRotation(float yaw, float pitch, float roll) noexcept
    {
      RE::NiMatrix3 z{};
      RE::NiMatrix3 x{};
      RE::NiMatrix3 y{};
      const float   cz = std::cos(yaw);
      const float   sz = std::sin(yaw);
      z.entry[0][0]    = cz;
      z.entry[0][1]    = sz;
      z.entry[0][2]    = 0.0f;
      z.entry[1][0]    = -sz;
      z.entry[1][1]    = cz;
      z.entry[1][2]    = 0.0f;
      z.entry[2][0]    = 0.0f;
      z.entry[2][1]    = 0.0f;
      z.entry[2][2]    = 1.0f;

      const float cx = std::cos(pitch);
      const float sx = std::sin(pitch);
      x.entry[0][0]  = 1.0f;
      x.entry[0][1]  = 0.0f;
      x.entry[0][2]  = 0.0f;
      x.entry[1][0]  = 0.0f;
      x.entry[1][1]  = cx;
      x.entry[1][2]  = -sx;
      x.entry[2][0]  = 0.0f;
      x.entry[2][1]  = sx;
      x.entry[2][2]  = cx;

      const float cy = std::cos(roll);
      const float sy = std::sin(roll);
      y.entry[0][0]  = cy;
      y.entry[0][1]  = 0.0f;
      y.entry[0][2]  = sy;
      y.entry[1][0]  = 0.0f;
      y.entry[1][1]  = 1.0f;
      y.entry[1][2]  = 0.0f;
      y.entry[2][0]  = -sy;
      y.entry[2][1]  = 0.0f;
      y.entry[2][2]  = cy;

      return z * x * y;
    }

    float ComputeSwingYaw(const RE::PlayerCharacter* player) noexcept
    {
      if (auto* cam = RE::PlayerCamera::GetSingleton(); cam && cam->IsInThirdPerson()) {
        return player ? player->GetAngleZ() : 0.0f;
      }
      if (auto* cam = RE::Main::WorldRootCamera()) {
        const auto& m    = cam->GetRuntimeData().worldToCam;
        const float fwdX = m[3][0];
        const float fwdY = m[3][1];
        if (std::isfinite(fwdX) && std::isfinite(fwdY) && (fwdX * fwdX + fwdY * fwdY) > 1e-6f) {
          return std::atan2(fwdX, fwdY);
        }
      }
      return player ? player->GetAngleZ() : 0.0f;
    }

    void TriggerCleaveMeleeHit(RE::PlayerCharacter* player, RE::Actor* target, bool leftHand)
    {
      if (!player || !target || target->IsDead() || !REL::Module::IsSE()) {
        return;
      }
      using MeleeHitFn = void (*)(RE::Actor* attacker, RE::Actor* target, RE::Projectile* projectile, bool leftHand);
      static REL::Relocation<MeleeHitFn> meleeHit{REL::ID(37673)};
      meleeHit(player, target, nullptr, leftHand);
    }

    struct ScopedCleaveFlag
    {
      explicit ScopedCleaveFlag(bool& f) noexcept : flag(f) { flag = true; }
      ~ScopedCleaveFlag() noexcept { flag = false; }
      bool& flag;
    };
  }  // namespace

  void NightBladeController::ApplyWeaponSpeed(RE::PlayerCharacter*, float bonusFraction) noexcept
  {
    const float safeBonus = std::isfinite(bonusFraction) ? std::clamp(bonusFraction, 0.0f, 1.0f) : 0.0f;
    ShadowDash::SetPlayerAttackSpeedMult(1.0f + safeBonus);
    weaponSpeedDelta_ = 0.0f;
  }

  void NightBladeController::RestoreWeaponSpeed(RE::PlayerCharacter*) noexcept
  {
    ShadowDash::SetPlayerAttackSpeedMult(1.0f);
    weaponSpeedDelta_ = 0.0f;
  }

  void NightBladeController::SetCollisions(RE::PlayerCharacter* player, bool off) noexcept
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

  void NightBladeController::SetFovOffset(float desiredOffset) noexcept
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

  void NightBladeController::RestoreFovOffset() noexcept
  {
    SetFovOffset(0.0f);
    fovDecaying_     = false;
    fovDecayStart_   = 0.0f;
    fovDecayElapsed_ = 0.0f;
  }

  void NightBladeController::FinishStep(RE::PlayerCharacter* player) noexcept
  {
    stepActive_ = false;
    SetCollisions(player, false);
    if (stepVanished_) {
      SetActorFade(player, 1.0f);
      stepVanished_ = false;
    }
    if (alphaApplied_) {
      auto& visuals = GetPlayerVisualController();
      if (player && visuals.IsActive()) {
        visuals.UpdateLiveAlpha(player, savedAlpha_);
      }
      alphaApplied_ = false;
    }
    if (fovApplied_ > 0.01f) {
      fovDecaying_     = true;
      fovDecayStart_   = fovApplied_;
      fovDecayElapsed_ = 0.0f;
    }
  }

  bool NightBladeController::Start(
    RE::PlayerCharacter*             player,
    const Domain::Command&           cmd,
    const Domain::OpenStealthConfig& config,
    StealthAudio*                    audio)
  {
    if (!player || player->IsDead() || !config.enableSwordNightBlade) {
      return false;
    }

    FinishStep(player);
    pendingWaves_.clear();
    recentPhysicalHits_.clear();
    swingDebounce_ = 0.0f;
    active_        = true;
    entryTargetId_ = cmd.dashTargetFormId;

    if (const auto* state = player->AsActorState(); state && !state->IsWeaponDrawn()) {
      player->DrawWeaponMagicHands(true);
    }

    ApplyWeaponSpeed(player, cmd.nightBladeAttackSpeedBonus);

    const RE::NiPoint3 startPos = player->GetPosition();
    stepStartPos_               = startPos;
    stepPrevPos_                = startPos;
    stepEndPos_                 = RE::NiPoint3{
      cmd.dashPlan.primaryDestination.x,
      cmd.dashPlan.primaryDestination.y,
      cmd.dashPlan.primaryDestination.z,
    };
    RE::NiPoint3 refTargetPos{
      cmd.dashTargetPosition.x,
      cmd.dashTargetPosition.y,
      cmd.dashTargetPosition.z,
    };
    if (entryTargetId_ != 0u) {
      if (auto* targetActor = RE::TESForm::LookupByID<RE::Actor>(entryTargetId_); targetActor && targetActor->Is3DLoaded()) {
        refTargetPos = targetActor->GetPosition();
      }
    }
    stepOffsetFromTarget_ = RE::NiPoint3{
      stepEndPos_.x - refTargetPos.x,
      stepEndPos_.y - refTargetPos.y,
      stepEndPos_.z - refTargetPos.z,
    };
    stepDuration_ = std::clamp(cmd.nightBladeStepDuration, 0.06f, 0.50f);
    stepElapsed_  = 0.0f;
    stepFaceYaw_  = cmd.dashPlan.facingYawToTargetRad;

    const float dx   = stepEndPos_.x - startPos.x;
    const float dy   = stepEndPos_.y - startPos.y;
    const float dist = std::hypot(dx, dy);

    if (dist > 32.0f) {
      stepActive_   = true;
      stepVanished_ = true;
      SetCollisions(player, true);
      SetActorFade(player, 0.18f);
      fovDecaying_ = false;
      SetFovOffset(kFovPeakDeg);
      RE::ShakeCamera(0.10f, startPos, 0.12f);
    } else {
      player->SetAngle(RE::NiPoint3{player->GetAngleX(), 0.0f, stepFaceYaw_});
      fovDecaying_     = true;
      fovDecayStart_   = kFovPeakDeg * 0.65f;
      fovDecayElapsed_ = 0.0f;
      SetFovOffset(fovDecayStart_);
    }

    if (audio) {
      audio->PlayNightBladeActivateSound(player, config);
    }

    logger::info(
      "NightBlade activated (target=0x{:08X}, dur={:.1f}s, atkSpd=+{:.0f}%, stepDist={:.0f}u)",
      entryTargetId_,
      cmd.nightBladeDuration,
      cmd.nightBladeAttackSpeedBonus * 100.0f,
      dist);
    return true;
  }

  void NightBladeController::OnSwordSwing(
    RE::PlayerCharacter*             player,
    bool                             leftHand,
    const Domain::OpenStealthConfig& config,
    StealthAudio*                    audio)
  {
    if (!active_ || !player || player->IsDead() || swingDebounce_ > 0.0f) {
      return;
    }
    if (!IsSwordEquippedInHand(player, leftHand, config.allowTwoHandedSwords)) {
      return;
    }

    swingDebounce_ = kSwingDebounceSec;

    const auto  pos   = player->GetPosition();
    const float yaw   = ComputeSwingYaw(player);
    const float range = Domain::ComputeNightBladeCleaveRangeUnits(config);
    const float angle = std::clamp(config.nightBladeCleaveAngleDeg, 45.0f, 180.0f);

    if (config.nightBladeVisualArcs) {
      if (auto* cell = player->GetParentCell()) {
        constexpr float     kDegToRad = std::numbers::pi_v<float> / 180.0f;
        const float         pitch     = std::clamp(-player->GetAngleX(), -0.55f, 0.55f);
        const std::uint32_t idx       = slashCounter_++;
        const float         rollDeg   = ((idx % 3u) == 0u) ? (leftHand ? 18.0f : -18.0f)
                                                           : (((idx % 3u) == 1u) ? (leftHand ? -18.0f : 18.0f) : 0.0f);
        const auto          rot       = BuildWaveRotation(yaw, pitch, rollDeg * kDegToRad);
        const RE::NiPoint3  spawnPos{pos.x + std::sin(yaw) * 24.0f, pos.y + std::cos(yaw) * 24.0f, pos.z + 78.0f};
        const float         scale     = std::clamp(config.nightBladeCleaveRangeMeters / 3.5f, 0.55f, 2.0f);
        (void)RE::BSTempEffectParticle::Spawn(
          cell, 0.58f, "ShadowsInTheDarkness\\NightBladeWave.nif", rot, spawnPos, scale, 7, nullptr);
      }
    }

    pendingWaves_.push_back(PendingCleaveWave{
      .origin         = Domain::Vec3{pos.x, pos.y, pos.z},
      .yawRad         = yaw,
      .rangeUnits     = range,
      .angleDeg       = angle,
      .delayRemaining = kWaveDelaySec,
      .leftHand       = leftHand,
    });

    if (audio) {
      audio->PlayNightBladeSwingSound(pos, config);
    }
  }

  void NightBladeController::RecordPhysicalHit(std::uint32_t targetFormId) noexcept
  {
    if (!active_ || targetFormId == 0u) {
      return;
    }
    for (auto& rec : recentPhysicalHits_) {
      if (rec.targetFormId == targetFormId) {
        rec.ttl = kPhysHitTtlSec;
        return;
      }
    }
    recentPhysicalHits_.push_back(RecentPhysicalHit{targetFormId, kPhysHitTtlSec});
  }

  bool NightBladeController::WasRecentlyHitPhysically(std::uint32_t targetFormId) const noexcept
  {
    for (const auto& rec : recentPhysicalHits_) {
      if (rec.targetFormId == targetFormId && rec.ttl > 0.0f) {
        return true;
      }
    }
    return false;
  }

  void NightBladeController::ApplyHitEffects(
    RE::PlayerCharacter*             player,
    RE::Actor*                       target,
    bool                             targetWasAlreadyMarked,
    const Domain::OpenStealthConfig& config,
    BackstabDebuffController*        debuffs,
    Domain::OpenStealthController&   controller) noexcept
  {
    if (!active_ || !player || !target) {
      return;
    }
    const auto* av    = player->AsActorValueOwner();
    const float sneak = av ? av->GetActorValue(RE::ActorValue::kSneak) : 15.0f;

    if (config.nightBladeCleaveAppliesMark && debuffs) {
      debuffs->ApplyTurnSlowMark(target, config, sneak);
    }

    const auto res = controller.OnNightBladeCleaveHit(targetWasAlreadyMarked);
    if (res.triggered && res.staminaRestore > 0.0f) {
      if (auto* mutAv = player->AsActorValueOwner()) {
        mutAv->RestoreActorValue(RE::ActorValue::kStamina, res.staminaRestore);
      }
    }
  }

  void NightBladeController::Tick(
    RE::PlayerCharacter*             player,
    float                            dt,
    const Domain::OpenStealthConfig& config,
    BackstabDebuffController*        debuffs,
    Domain::OpenStealthController&   controller)
  {
    if (dt <= 0.0f) {
      return;
    }

    if (swingDebounce_ > 0.0f) {
      swingDebounce_ = std::max(0.0f, swingDebounce_ - dt);
    }

    if (fovDecaying_) {
      fovDecayElapsed_ += dt;
      const float t = std::clamp(fovDecayElapsed_ / kFovDecaySec, 0.0f, 1.0f);
      SetFovOffset(fovDecayStart_ * (1.0f - SmoothStep(t)));
      if (t >= 1.0f) {
        RestoreFovOffset();
      }
    }

    for (auto& arc : activeSlashes_) {
      arc.elapsed += dt;
    }
    std::erase_if(activeSlashes_, [](const ActiveSlashArc& arc) { return arc.elapsed >= arc.duration; });

    for (auto& rec : recentPhysicalHits_) {
      rec.ttl -= dt;
    }
    std::erase_if(recentPhysicalHits_, [](const RecentPhysicalHit& rec) { return rec.ttl <= 0.0f; });

    if (!active_) {
      return;
    }
    if (!player || player->IsDead()) {
      Reset(player);
      return;
    }

    if (stepActive_) {
      stepElapsed_ += dt;
      const float rawT  = std::clamp(stepElapsed_ / std::max(0.05f, stepDuration_), 0.0f, 1.0f);
      const float eased = EaseOutCubic(rawT);

      RE::Actor*   entryTarget = (entryTargetId_ != 0u) ? RE::TESForm::LookupByID<RE::Actor>(entryTargetId_) : nullptr;
      RE::NiPoint3 endPos      = stepEndPos_;
      if (entryTarget && !entryTarget->IsDead() && entryTarget->Is3DLoaded()) {
        const auto tPos = entryTarget->GetPosition();
        endPos          = RE::NiPoint3{
          tPos.x + stepOffsetFromTarget_.x,
          tPos.y + stepOffsetFromTarget_.y,
          tPos.z + stepOffsetFromTarget_.z,
        };
      }

      float desX = stepStartPos_.x + (endPos.x - stepStartPos_.x) * eased;
      float desY = stepStartPos_.y + (endPos.y - stepStartPos_.y) * eased;
      float desZ = stepStartPos_.z + (endPos.z - stepStartPos_.z) * eased;

      auto*         parentCell  = player->GetParentCell();
      RE::bhkWorld* world       = parentCell ? parentCell->GetbhkWorld() : nullptr;
      bool          hitObstacle = false;
      if (world) {
        float              hitFraction = 1.0f;
        const RE::NiPoint3 rayFrom{stepPrevPos_.x, stepPrevPos_.y, stepPrevPos_.z + 68.0f};
        const RE::NiPoint3 rayTo{desX, desY, desZ + 68.0f};
        if (!HavokRayQueries::CastClearRay(world, rayFrom, rayTo, player, entryTarget, hitFraction)) {
          const float safeFrac = std::max(0.0f, hitFraction * 0.80f);
          desX                 = stepPrevPos_.x + (desX - stepPrevPos_.x) * safeFrac;
          desY                 = stepPrevPos_.y + (desY - stepPrevPos_.y) * safeFrac;
          hitObstacle          = true;
        }
        float snappedZ = desZ;
        if (HavokRayQueries::SampleGroundZ(world, desX, desY, desZ, 70.0f, 90.0f, 75.0f, snappedZ)) {
          desZ = snappedZ;
        }
      }

      const RE::NiPoint3 stepPos{desX, desY, desZ};
      player->SetPosition(stepPos, true);
      stepPrevPos_ = stepPos;

      if (rawT >= 1.0f || hitObstacle) {
        float faceYaw = stepFaceYaw_;
        if (entryTarget && !entryTarget->IsDead() && entryTarget->Is3DLoaded()) {
          const auto tPos = entryTarget->GetPosition();
          faceYaw         = Domain::ComputeHeadingYaw(
            Domain::Vec3{stepPos.x, stepPos.y, stepPos.z}, Domain::Vec3{tPos.x, tPos.y, tPos.z});
        }
        player->SetAngle(RE::NiPoint3{player->GetAngleX(), 0.0f, faceYaw});
        if (auto* cam = RE::PlayerCamera::GetSingleton(); cam && cam->IsInThirdPerson()) {
          if (auto* tps = static_cast<RE::ThirdPersonState*>(cam->currentState.get()); tps && !tps->freeRotationEnabled) {
            tps->freeRotation.x = 0.0f;
          }
          cam->UpdateYaw();
        }
        RE::ShakeCamera(0.12f, stepPos, 0.10f);
        const float movedDist = std::hypot(stepPos.x - stepStartPos_.x, stepPos.y - stepStartPos_.y);
        logger::debug("NightBlade Shadow Step finished (movedDist={:.0f}u, hitWall={})", movedDist, hitObstacle);
        FinishStep(player);
      }
    }

    // Resolve delayed crescent cleave waves (avoids double-hitting targets already struck physically by Precision/vanilla).
    if (!pendingWaves_.empty()) {
      std::vector<PendingCleaveWave> ready;
      for (auto it = pendingWaves_.begin(); it != pendingWaves_.end();) {
        it->delayRemaining -= dt;
        if (it->delayRemaining <= 0.0f) {
          ready.push_back(*it);
          it = pendingWaves_.erase(it);
        } else {
          ++it;
        }
      }

      if (!ready.empty()) {
        auto*         processLists = RE::ProcessLists::GetSingleton();
        auto*         parentCell   = player->GetParentCell();
        RE::bhkWorld* world        = parentCell ? parentCell->GetbhkWorld() : nullptr;

        for (const auto& wave : ready) {
          if (!processLists) {
            continue;
          }
          std::vector<RE::ActorHandle> hitHandles;
          for (const auto& handle : processLists->highActorHandles) {
            auto  actorPtr = handle.get();
            auto* actor    = actorPtr.get();
            if (IsExcludedCleaveTarget(actor, player)) {
              continue;
            }
            const auto formId = actor->GetFormID();
            const bool validHostile =
              actor->IsInCombat() || actor->IsHostileToActor(player) || (entryTargetId_ != 0u && formId == entryTargetId_);
            if (!validHostile) {
              continue;
            }
            if (WasRecentlyHitPhysically(formId)) {
              continue;
            }
            const auto         aPos = actor->GetPosition();
            const Domain::Vec3 targetVec{aPos.x, aPos.y, aPos.z};
            if (!Domain::IsTargetInNightBladeArc(wave.origin, wave.yawRad, targetVec, wave.rangeUnits, wave.angleDeg)) {
              continue;
            }
            if (world && !HavokRayQueries::HasActorLOS(world, player, actor)) {
              continue;
            }
            hitHandles.push_back(handle);
          }

          ScopedCleaveFlag guard(inCleaveHit_);
          for (const auto& handle : hitHandles) {
            auto  actorPtr = handle.get();
            auto* actor    = actorPtr.get();
            if (!actor || actor->IsDead()) {
              continue;
            }
            const bool wasMarked = debuffs ? debuffs->IsMarked(actor->GetFormID()) : false;
            TriggerCleaveMeleeHit(player, actor, wave.leftHand);
            if (!actor->IsDead()) {
              ApplyHitEffects(player, actor, wasMarked, config, debuffs, controller);
            }
          }
        }
      }
    }
  }

  void NightBladeController::End(RE::PlayerCharacter* player) noexcept
  {
    auto* targetPlayer = player ? player : RE::PlayerCharacter::GetSingleton();
    active_            = false;
    entryTargetId_     = 0u;
    swingDebounce_     = 0.0f;
    pendingWaves_.clear();
    recentPhysicalHits_.clear();
    FinishStep(targetPlayer);
    RestoreWeaponSpeed(targetPlayer);
  }

  void NightBladeController::Reset(RE::PlayerCharacter* player) noexcept
  {
    End(player);
    activeSlashes_.clear();
    RestoreFovOffset();
  }

  void NightBladeController::FillSlashVisuals(std::vector<Domain::NightBladeSlashVisual>& outSlashes) const
  {
    outSlashes.clear();
    outSlashes.reserve(activeSlashes_.size());
    for (const auto& arc : activeSlashes_) {
      outSlashes.push_back(Domain::NightBladeSlashVisual{
        .origin       = arc.origin,
        .yawRad       = arc.yawRad,
        .rangeUnits   = arc.rangeUnits,
        .fullAngleDeg = arc.angleDeg,
        .progress     = std::clamp(arc.elapsed / std::max(0.05f, arc.duration), 0.0f, 1.0f),
        .leftHand     = arc.leftHand,
        .variant      = arc.variant,
      });
    }
  }
}  // namespace SITD::Engine
