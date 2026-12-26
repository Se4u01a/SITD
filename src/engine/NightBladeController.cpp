#include "PCH.h"
#include "engine/NightBladeController.h"

#include "domain/NightBlade.h"
#include "engine/BackstabDebuffController.h"
#include "engine/GameEvents.h"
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

    float ComputeSwingYaw(const RE::PlayerCharacter* player) noexcept
    {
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

  void NightBladeController::ApplyWeaponSpeed(RE::PlayerCharacter* player, float bonusFraction) noexcept
  {
    RestoreWeaponSpeed(player);
    if (!player || !std::isfinite(bonusFraction) || bonusFraction <= 1e-3f) {
      return;
    }
    auto* av = player->AsActorValueOwner();
    if (!av) {
      return;
    }
    const float current  = av->GetActorValue(RE::ActorValue::kWeaponSpeedMult);
    const float normal   = (std::isfinite(current) && current > 0.0f) ? current : 1.0f;
    const float target   = normal * (1.0f + std::clamp(bonusFraction, 0.0f, 1.0f));
    weaponSpeedDelta_    = target - current;
    weaponSpeedGraphVal_ = target;

    av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kWeaponSpeedMult, weaponSpeedDelta_);
    (void)player->SetGraphVariableFloat("weaponSpeedMult", target);
  }

  void NightBladeController::RestoreWeaponSpeed(RE::PlayerCharacter* player) noexcept
  {
    if (std::fabs(weaponSpeedDelta_) < 1e-4f) {
      weaponSpeedDelta_    = 0.0f;
      weaponSpeedGraphVal_ = 1.0f;
      return;
    }
    auto* targetPlayer = player ? player : RE::PlayerCharacter::GetSingleton();
    if (targetPlayer) {
      if (auto* av = targetPlayer->AsActorValueOwner()) {
        av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kWeaponSpeedMult, -weaponSpeedDelta_);
        const float restored = av->GetActorValue(RE::ActorValue::kWeaponSpeedMult);
        (void)targetPlayer->SetGraphVariableFloat("weaponSpeedMult", restored > 0.0f ? restored : 1.0f);
      }
    }
    weaponSpeedDelta_    = 0.0f;
    weaponSpeedGraphVal_ = 1.0f;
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
    stepEndPos_                 = RE::NiPoint3{
      cmd.dashPlan.primaryDestination.x,
      cmd.dashPlan.primaryDestination.y,
      cmd.dashPlan.primaryDestination.z,
    };
    stepDuration_ = std::clamp(cmd.nightBladeStepDuration, 0.06f, 0.50f);
    stepElapsed_  = 0.0f;
    stepFaceYaw_  = cmd.dashPlan.facingYawToTargetRad;

    const float dx   = stepEndPos_.x - startPos.x;
    const float dy   = stepEndPos_.y - startPos.y;
    const float dist = std::hypot(dx, dy);

    if (dist > 32.0f) {
      stepActive_ = true;
      SetCollisions(player, true);
      auto& visuals = GetPlayerVisualController();
      if (visuals.IsActive()) {
        savedAlpha_ = visuals.TargetAlpha();
        visuals.UpdateLiveAlpha(player, 0.12f);
        alphaApplied_ = true;
      }
      fovDecaying_ = false;
      SetFovOffset(kFovPeakDeg);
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

    const auto         pos    = player->GetPosition();
    const Domain::Vec3 origin{pos.x, pos.y, pos.z + 75.0f};
    const float        yaw    = ComputeSwingYaw(player);
    const float        range  = Domain::ComputeNightBladeCleaveRangeUnits(config);
    const float        angle  = std::clamp(config.nightBladeCleaveAngleDeg, 45.0f, 180.0f);

    if (config.nightBladeVisualArcs) {
      activeSlashes_.push_back(ActiveSlashArc{
        .origin     = origin,
        .yawRad     = yaw,
        .rangeUnits = range,
        .angleDeg   = angle,
        .elapsed    = 0.0f,
        .duration   = kSlashDurationSec,
        .leftHand   = leftHand,
        .variant    = slashCounter_++,
      });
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

    // Re-sync weaponSpeedMult graph variable so animation resets never drop the NightBlade attack-speed bonus.
    if (std::fabs(weaponSpeedDelta_) > 1e-4f) {
      (void)player->SetGraphVariableFloat("weaponSpeedMult", weaponSpeedGraphVal_);
    }

    if (stepActive_) {
      stepElapsed_ += dt;
      const float rawT  = std::clamp(stepElapsed_ / std::max(0.05f, stepDuration_), 0.0f, 1.0f);
      const float eased = EaseOutQuad(rawT);
      const float goalX = stepStartPos_.x + (stepEndPos_.x - stepStartPos_.x) * eased;
      const float goalY = stepStartPos_.y + (stepEndPos_.y - stepStartPos_.y) * eased;

      const RE::NiPoint3 curPos     = player->GetPosition();
      const float        stepDx     = goalX - curPos.x;
      const float        stepDy     = goalY - curPos.y;
      const float        stepDist   = std::hypot(stepDx, stepDy);
      auto*              parentCell = player->GetParentCell();
      RE::bhkWorld*      world      = parentCell ? parentCell->GetbhkWorld() : nullptr;
      bool               hitWall    = false;

      if (stepDist > 0.25f) {
        const float dirX      = stepDx / stepDist;
        const float dirY      = stepDy / stepDist;
        const float probeDist = stepDist + kWallMarginUnits;
        float       waistFrac = 1.0f;
        float       chestFrac = 1.0f;
        if (world) {
          const RE::NiPoint3 waistFrom{curPos.x, curPos.y, curPos.z + 45.0f};
          const RE::NiPoint3 waistTo{curPos.x + dirX * probeDist, curPos.y + dirY * probeDist, curPos.z + 45.0f};
          const RE::NiPoint3 chestFrom{curPos.x, curPos.y, curPos.z + 90.0f};
          const RE::NiPoint3 chestTo{curPos.x + dirX * probeDist, curPos.y + dirY * probeDist, curPos.z + 90.0f};
          (void)HavokRayQueries::CastClearRay(world, waistFrom, waistTo, player, nullptr, waistFrac);
          (void)HavokRayQueries::CastClearRay(world, chestFrom, chestTo, player, nullptr, chestFrac);
        }

        const float minFrac = std::min(waistFrac, chestFrac);
        float       allowed = stepDist;
        if (minFrac < 0.999f) {
          allowed = std::max(0.0f, minFrac * probeDist - kWallMarginUnits);
          hitWall = true;
        }
        if (allowed > 0.05f) {
          const float nextX   = curPos.x + dirX * allowed;
          const float nextY   = curPos.y + dirY * allowed;
          float       groundZ = curPos.z;
          if (world && HavokRayQueries::SampleGroundZ(world, nextX, nextY, curPos.z, 55.0f, 80.0f, 65.0f, groundZ)) {
            player->SetPosition(RE::NiPoint3{nextX, nextY, groundZ}, true);
          } else {
            player->SetPosition(RE::NiPoint3{nextX, nextY, curPos.z}, true);
          }
        }
      }

      if (rawT >= 1.0f || hitWall) {
        player->SetAngle(RE::NiPoint3{player->GetAngleX(), 0.0f, stepFaceYaw_});
        if (auto* cam = RE::PlayerCamera::GetSingleton(); cam && cam->IsInThirdPerson()) {
          if (auto* tps = static_cast<RE::ThirdPersonState*>(cam->currentState.get()); tps && !tps->freeRotationEnabled) {
            tps->freeRotation.x = 0.0f;
          }
          cam->UpdateYaw();
        }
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
