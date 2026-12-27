#include "PCH.h"
#include "engine/ShadowDash.h"

#include "domain/DetectionFormula.h"
#include "engine/BackstabDebuffController.h"
#include "engine/GameEvents.h"
#include "engine/HavokRayQueries.h"
#include "engine/PhantomVisualAdapter.h"
#include "engine/StealthAudio.h"
#include "engine/StealthForms.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <numbers>

namespace SITD::Engine
{
  namespace
  {
    constexpr float kFovDecayDurationSec    = 0.22f;
    constexpr float kHitstopScale           = 0.03f;
    constexpr float kRecoveryExitDelaySec   = 0.18f;
    constexpr float kAmbushAudioDuckTailSec = 0.65f;
    constexpr float kBackstabTimeoutSec     = 0.85f;
    constexpr float kPairedTimeoutSec       = 4.20f;
    constexpr float kPairedEarlyExitMinSec  = 0.85f;
    constexpr float kPostLethalWatchdogSec  = 2.50f;
    constexpr float kFaceTrackDurationSec   = 0.14f;
    constexpr float kGuaranteedHitDelaySec  = 0.14f;
    constexpr auto  kShadowAmbushGraphVar   = "bSITD_ShadowAmbush";

    // --- SE 1.5.97 KillActorHandler hook (suppresses instant-kill during our paired backstab, triggers real MeleeHit instead) ---
    using KillActorExecuteFn = bool (*)(void* self, RE::Actor* victim, const RE::BSFixedString& event);
    REL::Relocation<KillActorExecuteFn> g_origKillActorExecute;
    bool                                g_killActorHookInstalled{false};
    std::atomic<RE::FormID>             g_pairedVictimFormId{0u};
    std::atomic<std::uint64_t>          g_pairedGeneration{0u};
    ShadowDash*                         g_dashInstance{nullptr};
    StealthAudio*                       g_audioInstance{nullptr};
    BackstabDebuffController*           g_debuffsInstance{nullptr};

    // --- SE 1.5.97 ModifyAnimationUpdateData (vtable slot 0x79) hooks for synchronized paired animation speed ---
    using ModifyAnimUpdateFn = void (*)(RE::Actor* self, RE::BSAnimationUpdateData& data);
    REL::Relocation<ModifyAnimUpdateFn> g_origPlayerModifyAnimUpdate;
    REL::Relocation<ModifyAnimUpdateFn> g_origCharModifyAnimUpdate;
    bool                                g_animSpeedHooksInstalled{false};
    std::atomic<RE::FormID>             g_speedBoostVictimFormId{0u};
    std::atomic<float>                  g_speedBoostMult{1.0f};
    std::atomic<bool>                   g_speedBoostCompensateTimeScale{false};
    std::atomic<float>                  g_playerAttackSpeedMult{1.0f};
    std::atomic<bool>                   g_localHitstopActive{false};
    std::atomic<RE::FormID>             g_localHitstopTargetId{0u};

    float ComputeEffectivePairedSpeedMult() noexcept
    {
      float mult = g_speedBoostMult.load(std::memory_order_relaxed);
      if (g_speedBoostCompensateTimeScale.load(std::memory_order_relaxed)) {
        const float gtm = RE::BSTimer::QGlobalTimeMultiplier();
        if (std::isfinite(gtm) && gtm > 0.05f && gtm < 0.99f) {
          mult = std::clamp(mult / std::max(0.20f, gtm), 0.5f, 10.0f);
        }
      }
      return mult;
    }

    void PlayerModifyAnimUpdateThunk(RE::Actor* self, RE::BSAnimationUpdateData& data)
    {
      g_origPlayerModifyAnimUpdate(self, data);
      if (g_localHitstopActive.load(std::memory_order_acquire)) {
        data.deltaTime *= kHitstopScale;
        return;
      }
      if (g_speedBoostVictimFormId.load(std::memory_order_acquire) != 0u) {
        const float mult = ComputeEffectivePairedSpeedMult();
        if (std::isfinite(mult) && std::fabs(mult - 1.0f) > 1e-2f) {
          data.deltaTime *= mult;
        }
        return;
      }
      const float atkMult = g_playerAttackSpeedMult.load(std::memory_order_relaxed);
      if (std::isfinite(atkMult) && atkMult > 1.001f && self) {
        if (const auto* st = self->AsActorState(); st && st->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone) {
          data.deltaTime *= atkMult;
        }
      }
    }

    void CharModifyAnimUpdateThunk(RE::Actor* self, RE::BSAnimationUpdateData& data)
    {
      g_origCharModifyAnimUpdate(self, data);
      if (g_localHitstopActive.load(std::memory_order_acquire)) {
        const RE::FormID hsTarget = g_localHitstopTargetId.load(std::memory_order_acquire);
        if (hsTarget != 0u && self && self->GetFormID() == hsTarget) {
          data.deltaTime *= kHitstopScale;
          return;
        }
      }
      const RE::FormID targetId = g_speedBoostVictimFormId.load(std::memory_order_acquire);
      if (targetId != 0u && self && self->GetFormID() == targetId) {
        const float mult = ComputeEffectivePairedSpeedMult();
        if (std::isfinite(mult) && std::fabs(mult - 1.0f) > 1e-2f) {
          data.deltaTime *= mult;
        }
      }
    }

    void NeutralizeKillMoveDeathState(RE::Actor* victim) noexcept
    {
      if (!victim) return;
      victim->GetActorRuntimeData().myKiller.reset();
      if (auto* proc = victim->GetActorRuntimeData().currentProcess; proc && proc->middleHigh) {
        proc->middleHigh->unk2F8            = 0;
        proc->middleHigh->deferredKillTimer = 0.0f;
        proc->middleHigh->inDeferredKill    = false;
      }
    }

    void ForceExitPairedIdle(RE::PlayerCharacter* player, RE::Actor* victim)
    {
      GameEvents::ScopedIgnoreSyntheticAnim ignoreAnim;

      if (player) {
        player->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);
        if (auto* proc = player->GetActorRuntimeData().currentProcess) {
          if (proc->middleHigh) {
            proc->middleHigh->killMoveTimer = 0.0f;
          }
          proc->StopCurrentIdle(player, true);
        }
        (void)player->NotifyAnimationGraph("IdleStopInstant");
      }

      if (victim) {
        NeutralizeKillMoveDeathState(victim);
        victim->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);
        if (auto* proc = victim->GetActorRuntimeData().currentProcess) {
          if (proc->middleHigh) {
            proc->middleHigh->killMoveTimer = 0.0f;
          }
          proc->StopCurrentIdle(victim, true);
        }
        (void)victim->NotifyAnimationGraph("IdleStopInstant");
      }
    }

    void TriggerRealMeleeHit(RE::PlayerCharacter* player, RE::Actor* target)
    {
      if (!player || !target || target->IsDead()) return;
      if (!REL::Module::IsSE()) return;

      using MeleeHitFn = void (*)(RE::Actor* attacker, RE::Actor* target, RE::Projectile* projectile, bool leftHand);
      static REL::Relocation<MeleeHitFn> meleeHit{REL::ID(37673)};
      meleeHit(player, target, nullptr, false);
    }

    bool IsHumanoidNpc(RE::Actor* actor) noexcept
    {
      if (!actor) return false;
      auto* kw = StealthForms::Get().actorTypeNpcKeyword;
      return kw ? actor->HasKeyword(kw) : false;
    }

    float SmoothStep(float x) noexcept
    {
      x = std::clamp(x, 0.0f, 1.0f);
      return x * x * (3.0f - 2.0f * x);
    }

    bool SampleGroundForDash(RE::bhkWorld* world, float x, float y, float refZ, float& outZ)
    {
      // Snap cleanly to terrain surface (no +2u hover) so bhkCharacterController is grounded when PlayIdle fires.
      return HavokRayQueries::SampleGroundZ(world, x, y, refZ, 70.0f, 90.0f, 75.0f, outZ);
    }

    bool ProbeSafeDestination(
      RE::bhkWorld*       world,
      const RE::NiPoint3& playerPos,
      const RE::NiPoint3& targetPos,
      const Domain::Vec3& candidate,
      RE::Actor*          player,
      RE::Actor*          target,
      bool                allowThroughCover,
      RE::NiPoint3&       outPos)
    {
      if (!std::isfinite(candidate.x) || !std::isfinite(candidate.y) || !std::isfinite(candidate.z)) {
        return false;
      }

      const RE::NiPoint3 targetWaist{targetPos.x, targetPos.y, targetPos.z + 45.0f};
      const RE::NiPoint3 candWaist{candidate.x, candidate.y, targetPos.z + 45.0f};
      if (!HavokRayQueries::HasClearSegment(world, targetWaist, candWaist, player, target)) {
        return false;
      }

      const RE::NiPoint3 targetChest{targetPos.x, targetPos.y, targetPos.z + 90.0f};
      const RE::NiPoint3 candChest{candidate.x, candidate.y, targetPos.z + 90.0f};
      if (!HavokRayQueries::HasClearSegment(world, targetChest, candChest, player, target)) {
        return false;
      }

      float groundZ = targetPos.z;
      if (!SampleGroundForDash(world, candidate.x, candidate.y, targetPos.z, groundZ)) {
        return false;
      }

      const RE::NiPoint3 playerChest{playerPos.x, playerPos.y, playerPos.z + 70.0f};
      const RE::NiPoint3 candChestLive{candidate.x, candidate.y, groundZ + 90.0f};
      bool pathClear = HavokRayQueries::HasClearSegment(world, playerChest, candChestLive, player, target);
      if (!pathClear && allowThroughCover) {
        // Low cover vault only (< ~85u): BOTH playerHead->targetHead AND playerHead->candHead must be clear.
        // Full-height walls, closed doors, pillars, and floors strictly block both rays.
        const float        pHeadZ = playerPos.z + std::clamp(player->GetHeight(), 50.0f, 220.0f) * 0.88f;
        const float        tHeadZ = targetPos.z + std::clamp(target->GetHeight(), 50.0f, 220.0f) * 0.92f;
        const RE::NiPoint3 playerHead{playerPos.x, playerPos.y, pHeadZ};
        const RE::NiPoint3 targetHead{targetPos.x, targetPos.y, tHeadZ};
        const RE::NiPoint3 candHead{candidate.x, candidate.y, groundZ + 115.0f};
        pathClear =
          HavokRayQueries::HasClearSegment(world, playerHead, targetHead, player, target) &&
          HavokRayQueries::HasClearSegment(world, playerHead, candHead, player, target);
      }
      if (!pathClear) {
        return false;
      }

      const RE::NiPoint3 lowPt{candidate.x, candidate.y, groundZ + 25.0f};
      const RE::NiPoint3 highPt{candidate.x, candidate.y, groundZ + 120.0f};
      if (!HavokRayQueries::HasClearSegment(world, lowPt, highPt, player, target)) {
        return false;
      }

      outPos = RE::NiPoint3{candidate.x, candidate.y, groundZ};
      return true;
    }

    void ApplyPlayerYawAndCamera(RE::PlayerCharacter* player, float yawRad)
    {
      player->SetAngle(RE::NiPoint3{player->GetAngleX(), 0.0f, yawRad});
      if (auto* cam = RE::PlayerCamera::GetSingleton(); cam && cam->IsInThirdPerson()) {
        if (auto* tps = static_cast<RE::ThirdPersonState*>(cam->currentState.get()); tps && !tps->freeRotationEnabled) {
          tps->freeRotation.x = 0.0f;
        }
        cam->UpdateYaw();
      }
    }
  }  // namespace

  bool ShadowDash::InstallHooks()
  {
    if (g_killActorHookInstalled) {
      return true;
    }
    if (!REL::Module::IsSE()) {
      logger::warn("ShadowDash: KillActorHandler vtable hook is currently verified for Skyrim SE 1.5.97 only");
      return false;
    }

    // Verified directly from SkyrimSE.exe 1.5.97:
    //   KillActorHandler vtable = REL::ID(263323) (+0x1672170), slot 1 ExecuteHandler = REL::ID(41757) (+0x07217B0).
    REL::Relocation<std::uintptr_t> vtbl{REL::ID(263323)};
    const std::uintptr_t            expectedSlot1 = REL::ID(41757).address();
    const std::uintptr_t            actualSlot1   = *reinterpret_cast<const std::uintptr_t*>(vtbl.address() + sizeof(std::uintptr_t));
    if (actualSlot1 != expectedSlot1) {
      logger::error(
        "ShadowDash: KillActorHandler vtable slot 1 mismatch (expected {:X}, got {:X}); non-lethal paired backstab disabled",
        expectedSlot1,
        actualSlot1);
      return false;
    }

    g_origKillActorExecute = vtbl.write_vfunc(1, +[](void* self, RE::Actor* victim, const RE::BSFixedString& event) -> bool {
      const RE::FormID expected = g_pairedVictimFormId.load(std::memory_order_acquire);
      if (expected != 0u && victim && victim->GetFormID() == expected) {
        if (g_pairedVictimFormId.exchange(0u, std::memory_order_acq_rel) == expected) {
          const std::uint64_t gen = g_pairedGeneration.load(std::memory_order_acquire);
          NeutralizeKillMoveDeathState(victim);
          const auto victimHandle = victim->GetHandle();
          if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask([gen, victimHandle]() {
              if (g_dashInstance) {
                g_dashInstance->ResolvePairedBackstabStab(gen, victimHandle, g_audioInstance, g_debuffsInstance);
              }
            });
          }
          return true;
        }
      }
      return g_origKillActorExecute(self, victim, event);
    });
    g_killActorHookInstalled = true;
    logger::info("Installed non-lethal paired backstab hook on KillActorHandler (SE ID 263323/41757)");

    if (!g_animSpeedHooksInstalled) {
      REL::Relocation<std::uintptr_t> playerVtbl{RE::VTABLE_PlayerCharacter[0]};
      REL::Relocation<std::uintptr_t> charVtbl{RE::VTABLE_Character[0]};
      g_origPlayerModifyAnimUpdate = playerVtbl.write_vfunc(0x79, PlayerModifyAnimUpdateThunk);
      g_origCharModifyAnimUpdate   = charVtbl.write_vfunc(0x79, CharModifyAnimUpdateThunk);
      g_animSpeedHooksInstalled    = true;
      logger::info("Installed synchronized paired animation speed hooks on ModifyAnimationUpdateData (slot 0x79)");
    }

    return true;
  }

  void ShadowDash::SetPlayerAttackSpeedMult(float mult) noexcept
  {
    const float safe = std::isfinite(mult) ? std::clamp(mult, 0.5f, 2.5f) : 1.0f;
    g_playerAttackSpeedMult.store(safe, std::memory_order_release);
  }

  void ShadowDash::CleanupLeakedWeaponSpeed(RE::PlayerCharacter* player, float leakedDelta) noexcept
  {
    if (!std::isfinite(leakedDelta) || std::fabs(leakedDelta) < 1e-4f) {
      return;
    }
    auto* targetPlayer = player ? player : RE::PlayerCharacter::GetSingleton();
    if (!targetPlayer) return;
    if (auto* av = targetPlayer->AsActorValueOwner()) {
      const float safeDelta = std::clamp(leakedDelta, -5.0f, 5.0f);
      av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kWeaponSpeedMult, -safeDelta);
      const float restored = av->GetActorValue(RE::ActorValue::kWeaponSpeedMult);
      (void)targetPlayer->SetGraphVariableFloat("weaponSpeedMult", restored > 0.0f ? restored : 1.0f);
      logger::info("Cleaned up leaked SITD weaponSpeedMult delta ({:.3f}) from loaded save", safeDelta);
    }
  }

  void ShadowDash::CleanupLeakedFovOffset(float leakedFov) noexcept
  {
    if (!std::isfinite(leakedFov) || std::fabs(leakedFov) < 1e-4f || std::fabs(leakedFov) > 35.0f) {
      return;
    }
    if (auto* cam = RE::PlayerCamera::GetSingleton()) {
      auto& rd2 = cam->GetRuntimeData2();
      rd2.worldFOV -= leakedFov;
      rd2.firstPersonFOV -= leakedFov;
      logger::info("Cleaned up leaked SITD FOV offset ({:.2f} deg) from loaded save", leakedFov);
    }
  }

  void ShadowDash::SetCollisions(RE::PlayerCharacter* player, bool off) noexcept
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

  void ShadowDash::SetFade(RE::PlayerCharacter* player, float fade) noexcept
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

  void ShadowDash::SetFovOffset(float desiredOffset) noexcept
  {
    const float safeDesired = std::isfinite(desiredOffset) ? std::clamp(desiredOffset, 0.0f, 30.0f) : 0.0f;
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

  void ShadowDash::RestoreFovOffset() noexcept
  {
    SetFovOffset(0.0f);
    fovPeak_         = 0.0f;
    fovDecaying_     = false;
    fovDecayStart_   = 0.0f;
    fovDecayElapsed_ = 0.0f;
  }

  void ShadowDash::ApplyWeaponSpeed(RE::PlayerCharacter* player, float mult) noexcept
  {
    RestoreWeaponSpeed(player);
    if (!player || !std::isfinite(mult) || std::fabs(mult - 1.0f) < 0.01f) {
      return;
    }

    auto* av = player->AsActorValueOwner();
    if (!av) return;

    const float current  = av->GetActorValue(RE::ActorValue::kWeaponSpeedMult);
    const float normal   = (std::isfinite(current) && current > 0.0f) ? current : 1.0f;
    const float target   = normal * std::clamp(mult, 0.5f, 3.5f);
    weaponSpeedDelta_    = target - current;
    weaponSpeedGraphVal_ = target;
    weaponSpeedTimer_    = 0.70f;

    av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kWeaponSpeedMult, weaponSpeedDelta_);
    (void)player->SetGraphVariableFloat("weaponSpeedMult", target);
  }

  void ShadowDash::RestoreWeaponSpeed(RE::PlayerCharacter* player) noexcept
  {
    weaponSpeedTimer_ = 0.0f;
    if (std::fabs(weaponSpeedDelta_) < 1e-4f) {
      weaponSpeedDelta_ = 0.0f;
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

  void ShadowDash::SendBackstabEvent(RE::PlayerCharacter* player, const std::string& eventName) noexcept
  {
    if (!player) return;

    GameEvents::ScopedIgnoreSyntheticAnim ignoreAnim;
    if (std::fabs(weaponSpeedDelta_) > 1e-4f) {
      (void)player->SetGraphVariableFloat("weaponSpeedMult", weaponSpeedGraphVal_);
    }

    bool started = false;
    if (!eventName.empty()) {
      started = player->NotifyAnimationGraph(RE::BSFixedString(eventName));
    }
    if (!started && eventName != "attackStart") {
      started = player->NotifyAnimationGraph("attackStart");
    }

    if (std::fabs(weaponSpeedDelta_) > 1e-4f) {
      (void)player->SetGraphVariableFloat("weaponSpeedMult", weaponSpeedGraphVal_);
    }

    logger::debug("ShadowDash fallback strike event '{}' {}", eventName, started ? "started" : "rejected");
  }

  void ShadowDash::StartSlowMo(
    RE::PlayerCharacter*             player,
    const Domain::OpenStealthConfig& config,
    StealthAudio*                    audio) noexcept
  {
    if (!config.ambushSlowMo || config.ambushSlowWorld >= 0.99f) {
      return;
    }
    auto* vats = RE::VATS::GetSingleton();
    if (!vats || vats->mode != RE::VATS::VATS_MODE::kNone) {
      return;
    }

    slowActive_       = true;
    slowWorldTarget_  = std::clamp(config.ambushSlowWorld, 0.05f, 1.0f);
    slowPlayerTarget_ = std::clamp(config.ambushSlowPlayer, 0.20f, 2.0f);
    slowHoldSec_      = std::clamp(config.ambushSlowHold, 0.0f, 2.0f);
    slowEaseOutSec_   = std::clamp(config.ambushSlowEaseOut, 0.0f, 2.0f);
    slowReleaseStart_ = Clock::now();
    slowLastWorld_    = slowWorldTarget_;

    vats->SetMagicTimeSlowdown(slowWorldTarget_, slowPlayerTarget_);

    if (config.shadowDashSound && audio) {
      audio->PlaySlowMoSound(player);
    }
  }

  void ShadowDash::UpdateSlowMo(bool holding) noexcept
  {
    auto*      vats = RE::VATS::GetSingleton();
    const auto now  = Clock::now();

    if (hitstopActive_) {
      if (now >= hitstopUntil_) {
        hitstopActive_ = false;
        g_localHitstopActive.store(false, std::memory_order_release);
        g_localHitstopTargetId.store(0u, std::memory_order_release);
        if (hitstopUsesVats_) {
          hitstopUsesVats_ = false;
          if (!slowActive_ && vats && std::fabs(vats->magicTimeSlowdown - kHitstopScale) < 1e-3f) {
            vats->SetMagicTimeSlowdown(0.0f, 1.0f);
          }
        }
      } else {
        if (hitstopUsesVats_ && vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
          vats->SetMagicTimeSlowdown(kHitstopScale, kHitstopScale);
          slowLastWorld_ = kHitstopScale;
        }
        if (slowActive_) {
          slowReleaseStart_ = now;
        }
        return;
      }
    }

    if (!slowActive_) {
      return;
    }

    if (!vats || vats->mode != RE::VATS::VATS_MODE::kNone) {
      slowActive_ = false;
      return;
    }

    if (std::fabs(vats->magicTimeSlowdown - slowLastWorld_) > 2e-3f && !holding) {
      slowActive_ = false;
      return;
    }

    if (holding) {
      slowReleaseStart_ = now;
      vats->SetMagicTimeSlowdown(slowWorldTarget_, slowPlayerTarget_);
      slowLastWorld_ = slowWorldTarget_;
      return;
    }

    const float elapsed = std::chrono::duration<float>(now - slowReleaseStart_).count();
    const float total   = slowHoldSec_ + slowEaseOutSec_;
    if (elapsed >= total) {
      EndSlowMoAndHitstop();
      return;
    }

    float k = 1.0f;
    if (elapsed >= slowHoldSec_) {
      k = (slowEaseOutSec_ > 1e-4f) ? (1.0f - SmoothStep((elapsed - slowHoldSec_) / slowEaseOutSec_)) : 0.0f;
    }

    const float worldScale  = std::lerp(1.0f, slowWorldTarget_, k);
    const float playerScale = std::lerp(1.0f, slowPlayerTarget_, k);
    vats->SetMagicTimeSlowdown(worldScale, playerScale);
    slowLastWorld_ = worldScale;
  }

  void ShadowDash::EndSlowMoAndHitstop() noexcept
  {
    const bool hadVats = slowActive_ || hitstopUsesVats_;
    slowActive_        = false;
    hitstopActive_     = false;
    hitstopUsesVats_   = false;
    g_localHitstopActive.store(false, std::memory_order_release);
    g_localHitstopTargetId.store(0u, std::memory_order_release);
    if (!hadVats) {
      return;
    }

    if (auto* vats = RE::VATS::GetSingleton(); vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
      if (std::fabs(vats->magicTimeSlowdown - slowLastWorld_) < 2e-3f ||
          std::fabs(vats->magicTimeSlowdown - kHitstopScale) < 2e-3f) {
        vats->SetMagicTimeSlowdown(0.0f, 1.0f);
      }
    }
    slowLastWorld_ = 0.0f;
  }

  void ShadowDash::Reset(RE::PlayerCharacter* player, StealthAudio* audio) noexcept
  {
    auto* targetPlayer = player ? player : RE::PlayerCharacter::GetSingleton();

    g_speedBoostVictimFormId.store(0u, std::memory_order_release);
    g_speedBoostMult.store(1.0f, std::memory_order_relaxed);
    g_speedBoostCompensateTimeScale.store(false, std::memory_order_release);
    g_pairedGeneration.fetch_add(1u, std::memory_order_acq_rel);
    const RE::FormID prevPaired = g_pairedVictimFormId.exchange(0u, std::memory_order_acq_rel);
    if (prevPaired != 0u) {
      if (auto* prevTarget = RE::TESForm::LookupByID<RE::Actor>(prevPaired)) {
        NeutralizeKillMoveDeathState(prevTarget);
        prevTarget->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);
      }
    }
    if ((ownsPlayerKillMove_ || pairedActive_) && targetPlayer) {
      ForceExitPairedIdle(targetPlayer, nullptr);
    }
    ownsPlayerKillMove_         = false;
    activePairedGen_            = 0u;
    postLethalKillMoveWatchdog_ = -1.0f;

    active_               = false;
    blinkDelayActive_     = false;
    waitingForWeaponDraw_ = false;
    blinkDelayElapsed_    = 0.0f;
    blinkDelayDuration_   = 0.22f;
    suppressMidDashHit_   = false;
    pendingArrivalStrike_ = false;
    lastDashWasBehind_    = false;
    lastDashWasPaired_    = false;
    targetFormId_         = 0u;
    startPos_             = {};
    prevPos_              = {};
    offsetFromTarget_     = {};
    elapsed_              = 0.0f;
    duration_             = 0.14f;
    pairedActive_         = false;
    pairedDamageDealt_    = false;
    pairedBeforeHP_       = 0.0f;
    pairedBeforeStbPts_   = -1.0f;
    pendingBackstab_      = false;
    deferredBackstabEvent_.clear();
    guaranteedHitTimer_ = -1.0f;
    impactLanded_       = false;
    faceTrackTimer_     = 0.0f;
    recoveryExitTimer_  = -1.0f;

    blinkVfx_.StopAll(targetPlayer);
    EndSlowMoAndHitstop();
    if (audio) {
      audio->RestoreAllNow();
    }
    RestoreWeaponSpeed(targetPlayer);
    RestoreFovOffset();
    if (vanished_) {
      SetFade(targetPlayer, 1.0f);
      vanished_ = false;
    }
    SetCollisions(targetPlayer, false);

    if (graphVarActive_ && targetPlayer) {
      (void)targetPlayer->SetGraphVariableBool(kShadowAmbushGraphVar, false);
    }
    graphVarActive_ = false;
  }

  void ShadowDash::ResolvePairedBackstabStab(
    std::uint64_t             generation,
    RE::ActorHandle           victimHandle,
    StealthAudio*             audio,
    BackstabDebuffController* debuffs)
  {
    if (generation == 0u || generation != activePairedGen_) {
      return;
    }

    // Copy config to stack before TriggerRealMeleeHit so synchronous Reset callbacks cannot invalidate references.
    const Domain::OpenStealthConfig cfgCopy = activePairedConfig_;
    auto*                           player  = RE::PlayerCharacter::GetSingleton();
    auto                            vicPtr  = victimHandle.get();
    auto*                           victim  = vicPtr.get();

    g_speedBoostVictimFormId.store(0u, std::memory_order_release);
    g_speedBoostCompensateTimeScale.store(false, std::memory_order_release);
    pairedActive_      = false;
    pairedDamageDealt_ = true;
    pendingBackstab_   = false;
    activePairedGen_   = 0u;

    if (!player || !victim) {
      if (player && ownsPlayerKillMove_) {
        player->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);
        ownsPlayerKillMove_ = false;
      }
      return;
    }

    NeutralizeKillMoveDeathState(victim);
    victim->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);

    auto*       av        = victim->AsActorValueOwner();
    const float currentHP = av ? av->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
    const float beforeHP  = (pairedBeforeHP_ > 0.0f) ? pairedBeforeHP_ : currentHP;
    const float stbBefore = (pairedBeforeStbPts_ >= 0.0f) ? pairedBeforeStbPts_ : StealthForms::ReadStbStealthPoints();

    if (!impactLanded_ || (currentHP >= beforeHP - 0.5f && !victim->IsDead())) {
      TriggerRealMeleeHit(player, victim);
    }

    const float afterHP  = av ? av->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
    const float dealt    = std::max(0.0f, beforeHP - afterHP);
    const float stbAfter = StealthForms::ReadStbStealthPoints();
    const bool  lethal   = victim->IsDead() || afterHP <= 0.0f;

    if (lethal) {
      if (!victim->IsDead() && !victim->IsEssential()) {
        victim->KillImpl(player, std::max(1.0f, dealt), true, false);
      }
      postLethalKillMoveWatchdog_ = kPostLethalWatchdogSec;
      logger::info(
        "Paired backstab LETHAL on '{}' (0x{:08X}): HP {:.0f} -> {:.0f} (dealt {:.1f}, stbStealthPts={:.1f}->{:.1f})",
        victim->GetName(),
        victim->GetFormID(),
        beforeHP,
        afterHP,
        dealt,
        stbBefore,
        stbAfter);
    } else {
      ForceExitPairedIdle(player, victim);
      ownsPlayerKillMove_ = false;
      if (debuffs) {
        const auto* avOwner = player->AsActorValueOwner();
        const float sneak   = avOwner ? avOwner->GetActorValue(RE::ActorValue::kSneak) : 0.0f;
        debuffs->QueueBackstabStagger(player, victim, cfgCopy, /*forceBehindDir=*/true, /*waitForHitstop=*/false, 1);
        debuffs->ApplyTurnSlowMark(victim, cfgCopy, sneak);
      }
      logger::info(
        "Paired backstab NON-LETHAL on '{}' (0x{:08X}): HP {:.0f} -> {:.0f} (dealt {:.1f}, stbStealthPts={:.1f}->{:.1f})",
        victim->GetName(),
        victim->GetFormID(),
        beforeHP,
        afterHP,
        dealt,
        stbBefore,
        stbAfter);
    }

    if (!impactLanded_) {
      OnAmbushImpact(player, victim, cfgCopy, audio, debuffs, /*isBackstab=*/!lethal);
    }
  }

  bool ShadowDash::TryStartPairedBackstab(
    RE::PlayerCharacter*             player,
    RE::Actor*                       target,
    const Domain::OpenStealthConfig& config,
    StealthAudio*                    audio,
    BackstabDebuffController*        debuffs)
  {
    if (!config.ambushPairedBackstab || !g_killActorHookInstalled || !player || !target) {
      return false;
    }

    // Clear any stale killmove ownership left by a previous interrupted sequence before checking preconditions.
    if (ownsPlayerKillMove_) {
      player->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);
      ownsPlayerKillMove_ = false;
    }

    if (!IsHumanoidNpc(target) || target->IsDead() || target->IsInKillMove() || player->IsInKillMove()) {
      return false;
    }

    const auto* playerState = player->AsActorState();
    const auto* targetState = target->AsActorState();
    if (!playerState || !playerState->IsWeaponDrawn()) {
      return false;
    }
    if (targetState) {
      if (targetState->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal || targetState->IsSwimming() ||
          targetState->IsFlying()) {
        return false;
      }
    }

    auto* proc = player->GetActorRuntimeData().currentProcess;
    auto* idle = StealthForms::Get().pairedBackstabIdle;
    if (!proc || !idle) {
      return false;
    }

    if (target->GetOccupiedFurniture()) {
      target->StopInteractingQuick(true);
      target->EvaluatePackage(true, true);
      if (const auto* ts = target->AsActorState(); ts && ts->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
        return false;
      }
    }

    g_dashInstance      = this;
    g_audioInstance     = audio;
    g_debuffsInstance   = debuffs;
    activePairedConfig_ = config;
    const auto gen      = g_pairedGeneration.fetch_add(1u, std::memory_order_acq_rel) + 1u;
    activePairedGen_    = gen;
    g_pairedVictimFormId.store(target->GetFormID(), std::memory_order_release);

    // SE 1.5.97 ID 32029 (+0x4EAB68): BGSSynchronizedAnimationInstance::AddActor rejects the player whenever
    // VATS+0x80 (magicTimeSlowdown) != 0.0f. Temporarily move slowdown to BSTimer alone so both paired actors stay in lockstep.
    float savedVatsWorld  = 0.0f;
    float savedVatsPlayer = 1.0f;
    auto* vats            = RE::VATS::GetSingleton();
    if (vats && vats->mode == RE::VATS::VATS_MODE::kNone && vats->magicTimeSlowdown > 0.0f) {
      savedVatsWorld  = vats->magicTimeSlowdown;
      savedVatsPlayer = vats->playerMagicTimeSlowdown;
      vats->SetMagicTimeSlowdown(0.0f, 1.0f);
      if (auto* timer = RE::BSTimer::GetSingleton()) {
        timer->SetGlobalTimeMultiplier(savedVatsWorld, false);
      }
    }

    const bool started = proc->PlayIdle(player, idle, target);
    if (!started) {
      if (savedVatsWorld > 0.0f && vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
        vats->SetMagicTimeSlowdown(savedVatsWorld, savedVatsPlayer);
      }
      g_pairedVictimFormId.store(0u, std::memory_order_release);
      activePairedGen_ = 0u;
      logger::debug(
        "Paired backstab (0x{:08X}) refused by Havok graph for '{}' (0x{:08X}); using fallback strike",
        StealthFormCache::kPairedBackstabIdleId,
        target->GetName(),
        target->GetFormID());
      return false;
    }

    pairedActive_       = true;
    pairedDamageDealt_  = false;
    lastDashWasPaired_  = true;
    ownsPlayerKillMove_ = true;
    pairedBeforeHP_     = target->AsActorValueOwner() ? target->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
    pairedBeforeStbPts_ = StealthForms::ReadStbStealthPoints();
    pairedStartedAt_    = Clock::now();
    pairedDeadline_     = pairedStartedAt_ + std::chrono::duration_cast<Clock::duration>(
                                               std::chrono::duration<float>(kPairedTimeoutSec));
    pendingBackstab_    = true;
    backstabDeadline_   = pairedDeadline_;

    // Keep kIsInKillMove SET on player (blocks nested killcams & hit-stagger), while clearing it on victim
    // so Actor::DoDamage (SkyrimSE.exe+0x5D6336) allows real non-10x HP damage + STB.dll Stealth Strike!
    player->GetActorRuntimeData().boolFlags.set(RE::Actor::BOOL_FLAGS::kIsInKillMove);
    NeutralizeKillMoveDeathState(target);
    target->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);

    g_speedBoostMult.store(std::clamp(config.ambushPairedSpeed, 0.5f, 4.0f), std::memory_order_relaxed);
    g_speedBoostCompensateTimeScale.store(!config.ambushSlowMo, std::memory_order_release);
    g_speedBoostVictimFormId.store(target->GetFormID(), std::memory_order_release);

    if (config.ambushSlowMo) {
      StartSlowMo(player, config, audio);
    }

    logger::info(
      "Paired dagger backstab (pa_1HMKillMoveBackStab) started on '{}' (0x{:08X}) at {:.2f}x speed (HP={:.0f}, stbStealthPts={:.1f})",
      target->GetName(),
      target->GetFormID(),
      config.ambushPairedSpeed,
      pairedBeforeHP_,
      pairedBeforeStbPts_);
    return true;
  }

  void ShadowDash::StartFallbackMeleeStrike(
    RE::PlayerCharacter*             player,
    RE::Actor*                       target,
    const Domain::OpenStealthConfig& config,
    StealthAudio*                    audio)
  {
    if (!player || !target) return;

    if (config.ambushSlowMo) {
      StartSlowMo(player, config, audio);
    }

    if (config.ambushBackstabAnim) {
      ApplyWeaponSpeed(player, config.ambushAnimSpeed);
      pendingBackstab_    = true;
      backstabDeadline_   = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                             std::chrono::duration<float>(kBackstabTimeoutSec));
      faceTrackTimer_     = kFaceTrackDurationSec;
      guaranteedHitTimer_ = kGuaranteedHitDelaySec;

      const auto* state     = player->AsActorState();
      const bool  attacking = state && state->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone;
      bool        stopped   = false;
      if (attacking) {
        GameEvents::ScopedIgnoreSyntheticAnim ignoreAnim;
        stopped = player->NotifyAnimationGraph("attackStop");
      }
      if (stopped) {
        deferredBackstabEvent_ = config.ambushAnimEvent;
      } else {
        SendBackstabEvent(player, config.ambushAnimEvent);
      }
    } else {
      guaranteedHitTimer_ = 0.05f;
      if (const auto* state = player->AsActorState()) {
        const auto atkState = state->GetAttackState();
        if (atkState == RE::ATTACK_STATE_ENUM::kNone || atkState == RE::ATTACK_STATE_ENUM::kFollowThrough) {
          GameEvents::ScopedIgnoreSyntheticAnim ignoreAnim;
          (void)player->NotifyAnimationGraph("attackStart");
        }
      }
    }
  }

  void ShadowDash::ExecuteArrival(
    RE::PlayerCharacter*             player,
    RE::Actor*                       target,
    const RE::NiPoint3&              arrivalPos,
    const Domain::OpenStealthConfig& config,
    StealthAudio*                    audio,
    BackstabDebuffController*        debuffs)
  {
    g_debuffsInstance = debuffs;
    if (!player || !target) return;

    const auto  targetPos = target->GetPosition();
    const float facingYaw = Domain::ComputeHeadingYaw(
      Domain::Vec3{arrivalPos.x, arrivalPos.y, arrivalPos.z}, Domain::Vec3{targetPos.x, targetPos.y, targetPos.z});
    ApplyPlayerYawAndCamera(player, facingYaw);

    SetCollisions(player, false);
    if (vanished_) {
      SetFade(player, 1.0f);
      vanished_ = false;
    }

    blinkVfx_.PlayArrivalVfx(player);
    if (audio) {
      audio->PlayBlinkArrivalSound(arrivalPos, config);
      if (config.ambushMuteAmbient) {
        audio->ArmAmbushDuckTail(kAmbushAudioDuckTailSec);
      }
    }
    RE::ShakeCamera(0.12f, arrivalPos, 0.12f);

    if (fovPeak_ > 0.01f) {
      SetFovOffset(fovPeak_);
      fovDecaying_     = true;
      fovDecayStart_   = fovApplied_;
      fovDecayElapsed_ = 0.0f;
    }

    // Defer paired backstab / fallback strike by 1 frame so Havok & 3D transforms reflect the new behind-the-back pose.
    pendingArrivalStrike_ = true;
  }

  bool ShadowDash::Start(
    RE::PlayerCharacter*             player,
    const Domain::Command&           cmd,
    const Domain::OpenStealthConfig& config,
    PhantomVisualAdapter*            phantom,
    StealthAudio*                    audio,
    BackstabDebuffController*        debuffs)
  {
    Reset(player, /*audio=*/nullptr);

    if (!config.enableShadowDash || !player || player->IsDead() || cmd.dashTargetFormId == 0u || !cmd.dashPlan.shouldDash) {
      return false;
    }

    auto* target = RE::TESForm::LookupByID<RE::Actor>(cmd.dashTargetFormId);
    if (!target || target == player || target->IsDead() || target->IsDisabled() || !target->Is3DLoaded()) {
      return false;
    }

    auto* playerCell = player->GetParentCell();
    auto* targetCell = target->GetParentCell();
    if (!playerCell || !targetCell) {
      return false;
    }
    if (playerCell->IsInteriorCell() && playerCell != targetCell) {
      return false;
    }
    if (!playerCell->IsInteriorCell() && player->GetWorldspace() != target->GetWorldspace()) {
      return false;
    }

    const RE::NiPoint3 playerPos = player->GetPosition();
    const RE::NiPoint3 targetPos = target->GetPosition();
    const float        liveDist  = playerPos.GetDistance(targetPos);
    const float        maxDist   = std::max(config.shadowDashMaxDistance, cmd.dashPlan.effectiveMaxDistance);
    if (!std::isfinite(liveDist) || liveDist > maxDist * 1.15f || liveDist <= config.shadowDashStopOffset * 0.85f) {
      return false;
    }

    const float shiftX = targetPos.x - cmd.dashTargetPosition.x;
    const float shiftY = targetPos.y - cmd.dashTargetPosition.y;
    const float shiftZ = targetPos.z - cmd.dashTargetPosition.z;

    const Domain::Vec3 primary{
      cmd.dashPlan.primaryDestination.x + shiftX,
      cmd.dashPlan.primaryDestination.y + shiftY,
      cmd.dashPlan.primaryDestination.z + shiftZ,
    };
    const Domain::Vec3 fallback{
      cmd.dashPlan.fallbackDestination.x + shiftX,
      cmd.dashPlan.fallbackDestination.y + shiftY,
      cmd.dashPlan.fallbackDestination.z + shiftZ,
    };

    RE::bhkWorld* world             = playerCell->GetbhkWorld();
    const bool    allowThroughCover = config.shadowBlink && config.shadowBlinkAllowPartialCover;
    if (!world || !HavokRayQueries::HasCrosshairTargetLOS(world, player, target, allowThroughCover)) {
      logger::debug("ShadowDash skipped: no line of sight to '{}' (0x{:08X})", target->GetName(), target->GetFormID());
      return false;
    }

    RE::NiPoint3 dest{};
    bool         usedPrimary = false;
    bool         foundSafe   = ProbeSafeDestination(world, playerPos, targetPos, primary, player, target, allowThroughCover, dest);
    if (foundSafe) {
      usedPrimary = true;
    } else {
      foundSafe = ProbeSafeDestination(world, playerPos, targetPos, fallback, player, target, allowThroughCover, dest);
    }
    if (!foundSafe) {
      const float        targetYaw  = target->GetAngleZ();
      const float        rightX     = std::cos(targetYaw);
      const float        rightY     = -std::sin(targetYaw);
      const float        stopOff    = config.shadowDashStopOffset;
      const Domain::Vec3 leftFlank{targetPos.x - rightX * stopOff, targetPos.y - rightY * stopOff, targetPos.z};
      const Domain::Vec3 rightFlank{targetPos.x + rightX * stopOff, targetPos.y + rightY * stopOff, targetPos.z};
      foundSafe = ProbeSafeDestination(world, playerPos, targetPos, leftFlank, player, target, allowThroughCover, dest) ||
                  ProbeSafeDestination(world, playerPos, targetPos, rightFlank, player, target, allowThroughCover, dest);
    }

    if (!foundSafe) {
      logger::debug(
        "ShadowDash skipped: neither primary nor fallback destination was clear around '{}' (0x{:08X})",
        target->GetName(),
        target->GetFormID());
      return false;
    }

    g_dashInstance    = this;
    g_audioInstance   = audio;
    g_debuffsInstance = debuffs;

    const float dashDist = playerPos.GetDistance(dest);
    const float safeSpd  = std::max(400.0f, config.shadowDashSpeed);

    targetFormId_       = cmd.dashTargetFormId;
    lastDashWasBehind_  = usedPrimary && config.shadowDashBehindTarget;
    lastDashWasPaired_  = false;
    startPos_           = playerPos;
    prevPos_            = playerPos;
    offsetFromTarget_   = RE::NiPoint3{dest.x - targetPos.x, dest.y - targetPos.y, dest.z - targetPos.z};
    elapsed_            = 0.0f;
    duration_           = std::clamp(dashDist / safeSpd, 0.09f, 0.22f);
    fovPeak_            = config.shadowDashFovBoost;
    fovDecaying_        = false;
    impactLanded_       = false;
    suppressMidDashHit_ = (config.ambushPairedBackstab || config.ambushBackstabAnim);

    if (suppressMidDashHit_) {
      GameEvents::ScopedIgnoreSyntheticAnim ignoreAnim;
      (void)player->NotifyAnimationGraph("attackStop");
    }

    if (const auto* playerState = player->AsActorState(); playerState && !playerState->IsWeaponDrawn()) {
      player->DrawWeaponMagicHands(true);
      if (config.shadowBlink && config.shadowBlinkDelay > 0.01f) {
        waitingForWeaponDraw_ = true;
      }
    }

    (void)player->SetGraphVariableBool(kShadowAmbushGraphVar, true);
    graphVarActive_ = true;

    if (audio) {
      if (config.ambushMuteAmbient) {
        audio->ArmAmbushDuckTail(kAmbushAudioDuckTailSec);
      }
      audio->PlayBlinkOriginSound(playerPos, config);
    }
    blinkVfx_.PlayOriginVfx(player);

    if (config.shadowBlink) {
      active_ = false;
      if (config.shadowBlinkDelay > 0.01f) {
        blinkDelayActive_   = true;
        blinkDelayElapsed_  = 0.0f;
        blinkDelayDuration_ = std::clamp(config.shadowBlinkDelay, 0.02f, 0.80f);
        SetCollisions(player, true);
        RE::ShakeCamera(0.10f, playerPos, 0.12f);

        logger::info(
          "ShadowBlink vanish started toward '{}' (0x{:08X}): dist={:.0f}, delay={:.2f}s, usedPrimary={}, pairedBackstab={}, internalVfx={}",
          target->GetName(),
          target->GetFormID(),
          dashDist,
          blinkDelayDuration_,
          usedPrimary,
          config.ambushPairedBackstab,
          StealthForms::Get().hasInternalBlinkVfx);
        return true;
      }

      player->SetPosition(dest, true);
      prevPos_ = dest;
      ExecuteArrival(player, target, dest, config, audio, debuffs);

      logger::info(
        "ShadowBlink behind '{}' (0x{:08X}): dist={:.0f}, usedPrimary={}, pairedBackstab={}, internalVfx={}",
        target->GetName(),
        target->GetFormID(),
        dashDist,
        usedPrimary,
        config.ambushPairedBackstab,
        StealthForms::Get().hasInternalBlinkVfx);
      return true;
    }

    active_ = true;
    SetCollisions(player, true);
    if (phantom && config.enableDashGhosts) {
      phantom->SpawnDashTrail(player, config);
    }
    if (config.shadowDashDissolveAlpha < 0.99f) {
      vanished_ = true;
      SetFade(player, config.shadowDashDissolveAlpha <= 0.05f ? 0.0f : config.shadowDashDissolveAlpha);
    }

    logger::info(
      "ShadowDash through-rush started toward '{}' (0x{:08X}): dist={:.0f}, duration={:.2f}s, usedPrimary={}, pairedBackstab={}",
      target->GetName(),
      target->GetFormID(),
      dashDist,
      duration_,
      usedPrimary,
      config.ambushPairedBackstab);
    return true;
  }

  void ShadowDash::OnAmbushImpact(
    RE::PlayerCharacter*             player,
    RE::Actor*                       target,
    const Domain::OpenStealthConfig& config,
    StealthAudio*                    audio,
    BackstabDebuffController*        debuffs,
    bool                             isBackstab)
  {
    if (!player || !target) return;

    impactLanded_       = true;
    guaranteedHitTimer_ = -1.0f;
    pendingBackstab_    = false;
    faceTrackTimer_     = 0.0f;

    if (config.ambushSlashVfx) {
      BlinkVfx::SpawnSlashVfx(player, target);
    }

    if (audio) {
      audio->PlayAmbushImpactSounds(target, config, pairedActive_);
    }

    RE::ShakeCamera(0.22f, target->GetPosition(), 0.16f);

    if (config.ambushHitstop > 0.005f) {
      hitstopActive_ = true;
      hitstopUntil_  = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                       std::chrono::duration<float>(config.ambushHitstop));
      if (slowActive_) {
        if (auto* vats = RE::VATS::GetSingleton(); vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
          hitstopUsesVats_ = true;
          vats->SetMagicTimeSlowdown(kHitstopScale, kHitstopScale);
          slowLastWorld_    = kHitstopScale;
          slowReleaseStart_ = Clock::now();
        }
      } else {
        hitstopUsesVats_ = false;
        g_localHitstopTargetId.store(target->GetFormID(), std::memory_order_release);
        g_localHitstopActive.store(true, std::memory_order_release);
      }
    } else if (slowActive_) {
      slowReleaseStart_ = Clock::now();
    }

    if (!pairedActive_) {
      recoveryExitTimer_ = kRecoveryExitDelaySec;
      if (debuffs && isBackstab && !target->IsDead()) {
        const auto* avOwner        = player ? player->AsActorValueOwner() : nullptr;
        const float sneak          = avOwner ? avOwner->GetActorValue(RE::ActorValue::kSneak) : 0.0f;
        const bool  waitForHitstop = (config.ambushHitstop > 0.005f);
        debuffs->QueueBackstabStagger(player, target, config, /*forceBehindDir=*/lastDashWasBehind_, waitForHitstop, 1);
        debuffs->ApplyTurnSlowMark(target, config, sneak);
      }
    }
  }

  void ShadowDash::Tick(
    RE::PlayerCharacter*             player,
    float                            dt,
    float                            realDt,
    const Domain::OpenStealthConfig& config,
    PhantomVisualAdapter*            /*phantom*/,
    StealthAudio*                    audio,
    BackstabDebuffController*        debuffs,
    bool                             isAmbushWindowOpen,
    ShadowBlinkTickEvent*            outBlinkEvent)
  {
    if (outBlinkEvent) {
      *outBlinkEvent = ShadowBlinkTickEvent::None;
    }
    const auto  now      = Clock::now();
    const float unscaled = (std::isfinite(realDt) && realDt > 0.0f) ? realDt : dt;

    // Failsafe watchdog for active paired backstab (checks graph sync state before declaring early exit).
    if (pairedActive_) {
      auto*       target   = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
      const float elapsedP = std::chrono::duration<float>(now - pairedStartedAt_).count();
      const bool  timedOut = now >= pairedDeadline_;
      bool        syncActive    = false;
      bool        graphKillMove = false;
      if (player) {
        (void)player->GetGraphVariableBool("bSynchronizedState", syncActive);
        (void)player->GetGraphVariableBool("bInKillMove", graphKillMove);
      }
      const bool exitedEarly =
        (elapsedP > kPairedEarlyExitMinSec) && !syncActive && !graphKillMove &&
        (!player || !player->IsInKillMove()) && (!target || !target->IsInKillMove());

      if (timedOut || exitedEarly || !target) {
        g_speedBoostVictimFormId.store(0u, std::memory_order_release);
        g_speedBoostCompensateTimeScale.store(false, std::memory_order_release);
        g_pairedGeneration.fetch_add(1u, std::memory_order_acq_rel);
        const RE::FormID prev = g_pairedVictimFormId.exchange(0u, std::memory_order_acq_rel);
        pairedActive_         = false;
        pendingBackstab_      = false;
        activePairedGen_      = 0u;

        ForceExitPairedIdle(player, target);
        ownsPlayerKillMove_ = false;

        if (!pairedDamageDealt_ && !impactLanded_ && prev != 0u && player && target && !target->IsDead()) {
          logger::debug(
            "Paired backstab ended before HitFrame/KillActor; applying fallback MeleeHit on '{}' (0x{:08X})",
            target->GetName(),
            target->GetFormID());
          TriggerRealMeleeHit(player, target);
          pairedDamageDealt_ = true;
        } else if (target && !target->IsDead() && debuffs && (pairedDamageDealt_ || impactLanded_)) {
          const auto* avOwner = player ? player->AsActorValueOwner() : nullptr;
          const float sneak   = avOwner ? avOwner->GetActorValue(RE::ActorValue::kSneak) : 0.0f;
          debuffs->QueueBackstabStagger(player, target, config, /*forceBehindDir=*/true, /*waitForHitstop=*/false, 1);
          debuffs->ApplyTurnSlowMark(target, config, sneak);
        }
      }
    }

    if (pendingBackstab_ && !pairedActive_ && (now >= backstabDeadline_ || !isAmbushWindowOpen)) {
      pendingBackstab_ = false;
    }

    UpdateSlowMo(/*holding=*/pendingBackstab_ || pairedActive_);

    if (!std::isfinite(dt) || dt <= 0.0f) {
      return;
    }

    if (postLethalKillMoveWatchdog_ >= 0.0f) {
      if (!player || !player->IsInKillMove()) {
        postLethalKillMoveWatchdog_ = -1.0f;
        ownsPlayerKillMove_         = false;
      } else {
        postLethalKillMoveWatchdog_ -= unscaled;
        if (postLethalKillMoveWatchdog_ <= 0.0f) {
          postLethalKillMoveWatchdog_ = -1.0f;
          ForceExitPairedIdle(player, nullptr);
          ownsPlayerKillMove_ = false;
        }
      }
    }

    blinkVfx_.Tick(player, dt);

    if (blinkDelayActive_) {
      if (!player || player->IsDead()) {
        Reset(player, audio);
        return;
      }
      auto* target = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
      if (!target || target->IsDead() || target->IsDisabled() || !target->Is3DLoaded()) {
        if (outBlinkEvent) {
          *outBlinkEvent = ShadowBlinkTickEvent::AbortedTargetLost;
        }
        Reset(player, audio);
        return;
      }
      auto* playerCell = player->GetParentCell();
      auto* targetCell = target->GetParentCell();
      if (!playerCell || !targetCell || (playerCell->IsInteriorCell() && playerCell != targetCell)) {
        if (outBlinkEvent) {
          *outBlinkEvent = ShadowBlinkTickEvent::AbortedTargetLost;
        }
        Reset(player, audio);
        return;
      }

      blinkDelayElapsed_ += unscaled;
      const float u = std::clamp(blinkDelayElapsed_ / std::max(0.02f, blinkDelayDuration_), 0.0f, 1.0f);

      if (fovPeak_ > 0.01f) {
        SetFovOffset(fovPeak_ * std::sin(std::numbers::pi_v<float> * 0.5f * u));
      }

      if (u >= 0.30f && config.shadowDashDissolveAlpha < 0.99f) {
        vanished_ = true;
        SetFade(player, config.shadowDashDissolveAlpha <= 0.05f ? 0.0f : config.shadowDashDissolveAlpha);
      }

      bool weaponReady = true;
      if (waitingForWeaponDraw_) {
        const auto* st    = player->AsActorState();
        const bool  drawn = st && st->IsWeaponDrawn();
        if (drawn || blinkDelayElapsed_ >= blinkDelayDuration_ + 0.55f) {
          waitingForWeaponDraw_ = false;
        } else {
          weaponReady = false;
        }
      }

      if (u >= 1.0f && weaponReady) {
        blinkDelayActive_ = false;

        const RE::NiPoint3 livePlayerPos = player->GetPosition();
        const RE::NiPoint3 liveTargetPos = target->GetPosition();
        const float        targetYaw     = target->GetAngleZ();
        const float        fwdX          = std::sin(targetYaw);
        const float        fwdY          = std::cos(targetYaw);

        const Domain::Vec3 liveBehind{
          liveTargetPos.x - fwdX * config.shadowDashStopOffset,
          liveTargetPos.y - fwdY * config.shadowDashStopOffset,
          liveTargetPos.z,
        };
        const Domain::Vec3 liveFallback{
          liveTargetPos.x + offsetFromTarget_.x,
          liveTargetPos.y + offsetFromTarget_.y,
          liveTargetPos.z + offsetFromTarget_.z,
        };

        RE::bhkWorld* world             = playerCell->GetbhkWorld();
        const bool    allowThroughCover = config.shadowBlink && config.shadowBlinkAllowPartialCover;
        RE::NiPoint3  dest              = RE::NiPoint3{liveFallback.x, liveFallback.y, liveFallback.z};
        bool          usedLiveBehind    = false;
        bool          liveFound         = false;
        if (config.shadowDashBehindTarget) {
          if (ProbeSafeDestination(world, livePlayerPos, liveTargetPos, liveBehind, player, target, allowThroughCover, dest)) {
            usedLiveBehind = true;
            liveFound      = true;
          } else {
            liveFound = ProbeSafeDestination(world, livePlayerPos, liveTargetPos, liveFallback, player, target, allowThroughCover, dest);
          }
        } else {
          liveFound = ProbeSafeDestination(world, livePlayerPos, liveTargetPos, liveFallback, player, target, allowThroughCover, dest);
        }
        if (!liveFound) {
          const float        rightX = std::cos(targetYaw);
          const float        rightY = -std::sin(targetYaw);
          const float        stopOff = config.shadowDashStopOffset;
          const Domain::Vec3 liveLeftFlank{liveTargetPos.x - rightX * stopOff, liveTargetPos.y - rightY * stopOff, liveTargetPos.z};
          const Domain::Vec3 liveRightFlank{liveTargetPos.x + rightX * stopOff, liveTargetPos.y + rightY * stopOff, liveTargetPos.z};
          liveFound = ProbeSafeDestination(world, livePlayerPos, liveTargetPos, liveLeftFlank, player, target, allowThroughCover, dest) ||
                      ProbeSafeDestination(world, livePlayerPos, liveTargetPos, liveRightFlank, player, target, allowThroughCover, dest);
        }
        if (!liveFound) {
          logger::debug(
            "ShadowBlink aborted at arrival: destination blocked around '{}' (0x{:08X})",
            target->GetName(),
            target->GetFormID());
          if (outBlinkEvent) {
            *outBlinkEvent = ShadowBlinkTickEvent::AbortedPathBlocked;
          }
          Reset(player, audio);
          return;
        }
        lastDashWasBehind_ = usedLiveBehind;

        player->SetPosition(dest, true);
        prevPos_ = dest;
        if (outBlinkEvent) {
          *outBlinkEvent = ShadowBlinkTickEvent::Arrived;
        }
        ExecuteArrival(player, target, dest, config, audio, debuffs);
      }
      return;
    }

    if (pendingArrivalStrike_ && player) {
      pendingArrivalStrike_ = false;
      suppressMidDashHit_   = false;
      auto* target          = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
      if (target && !target->IsDead() && target->Is3DLoaded()) {
        const auto p = player->GetPosition();
        const auto t = target->GetPosition();
        ApplyPlayerYawAndCamera(
          player, Domain::ComputeHeadingYaw(Domain::Vec3{p.x, p.y, p.z}, Domain::Vec3{t.x, t.y, t.z}));

        if (!TryStartPairedBackstab(player, target, config, audio, debuffs)) {
          StartFallbackMeleeStrike(player, target, config, audio);
        }
      }
    }

    if (!deferredBackstabEvent_.empty() && player) {
      const std::string ev = std::move(deferredBackstabEvent_);
      deferredBackstabEvent_.clear();
      SendBackstabEvent(player, ev);
    }

    if (guaranteedHitTimer_ >= 0.0f) {
      guaranteedHitTimer_ -= unscaled;
      if (guaranteedHitTimer_ <= 0.0f) {
        guaranteedHitTimer_ = -1.0f;
        if (!impactLanded_ && player) {
          if (auto* target = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
              target && !target->IsDead() && target->Is3DLoaded() &&
              player->GetPosition().GetDistance(target->GetPosition()) <= 185.0f) {
            auto*       av       = target->AsActorValueOwner();
            const float beforeHP = av ? av->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
            TriggerRealMeleeHit(player, target);
            const float afterHP = av ? av->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
            logger::info(
              "Fallback Ambush MeleeHit on '{}' (0x{:08X}): HP {:.0f} -> {:.0f} (dealt {:.1f}, stbStealthPts={:.1f})",
              target->GetName(),
              target->GetFormID(),
              beforeHP,
              afterHP,
              std::max(0.0f, beforeHP - afterHP),
              StealthForms::ReadStbStealthPoints());
          }
        }
      }
    }

    if (weaponSpeedTimer_ > 0.0f) {
      weaponSpeedTimer_ -= unscaled;
      if (weaponSpeedTimer_ <= 0.0f) {
        RestoreWeaponSpeed(player);
      }
    }

    if (faceTrackTimer_ > 0.0f && player && !active_ && !pairedActive_) {
      faceTrackTimer_ -= unscaled;
      if (auto* target = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
          target && !target->IsDead() && target->Is3DLoaded()) {
        const auto p = player->GetPosition();
        const auto t = target->GetPosition();
        ApplyPlayerYawAndCamera(
          player, Domain::ComputeHeadingYaw(Domain::Vec3{p.x, p.y, p.z}, Domain::Vec3{t.x, t.y, t.z}));
      }
    }

    if (recoveryExitTimer_ >= 0.0f) {
      recoveryExitTimer_ -= unscaled;
      if (recoveryExitTimer_ <= 0.0f) {
        recoveryExitTimer_ = -1.0f;
        RestoreWeaponSpeed(player);
        if (player && !pairedActive_) {
          if (const auto* state = player->AsActorState();
              state && state->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone) {
            GameEvents::ScopedIgnoreSyntheticAnim ignoreAnim;
            (void)player->NotifyAnimationGraph("attackStop");
          }
        }
      }
    }

    if (!active_) {
      if (fovDecaying_) {
        fovDecayElapsed_ += unscaled;
        const float u     = std::clamp(fovDecayElapsed_ / kFovDecayDurationSec, 0.0f, 1.0f);
        const float inv   = 1.0f - u;
        const float eased = inv * inv * inv;
        SetFovOffset(fovDecayStart_ * eased);
        if (u >= 1.0f) {
          RestoreFovOffset();
        }
      }
      if (graphVarActive_ && !isAmbushWindowOpen && !pendingBackstab_ && !pairedActive_ && player) {
        (void)player->SetGraphVariableBool(kShadowAmbushGraphVar, false);
        graphVarActive_ = false;
      }
      return;
    }

    if (!player || player->IsDead()) {
      Reset(player, audio);
      return;
    }

    auto* target = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
    if (!target || target->IsDead() || target->IsDisabled() || !target->Is3DLoaded()) {
      Reset(player, audio);
      return;
    }

    auto* playerCell = player->GetParentCell();
    auto* targetCell = target->GetParentCell();
    if (!playerCell || !targetCell || (playerCell->IsInteriorCell() && playerCell != targetCell)) {
      Reset(player, audio);
      return;
    }

    elapsed_ += unscaled;
    const float t     = std::clamp(elapsed_ / std::max(0.05f, duration_), 0.0f, 1.0f);
    const float inv   = 1.0f - t;
    const float eased = 1.0f - (inv * inv * inv);

    if (vanished_) {
      SetFade(player, config.shadowDashDissolveAlpha <= 0.05f ? 0.0f : config.shadowDashDissolveAlpha);
    }

    if (fovPeak_ > 0.01f) {
      const float fovRamp = std::sin(std::numbers::pi_v<float> * 0.5f * t);
      SetFovOffset(fovPeak_ * fovRamp);
    }

    const RE::NiPoint3 targetPos = target->GetPosition();
    const RE::NiPoint3 endPos{
      targetPos.x + offsetFromTarget_.x,
      targetPos.y + offsetFromTarget_.y,
      targetPos.z + offsetFromTarget_.z,
    };

    float desX = startPos_.x + (endPos.x - startPos_.x) * eased;
    float desY = startPos_.y + (endPos.y - startPos_.y) * eased;
    float desZ = startPos_.z + (endPos.z - startPos_.z) * eased;

    RE::bhkWorld*      world       = playerCell->GetbhkWorld();
    bool               hitObstacle = false;
    float              hitFraction = 1.0f;
    const RE::NiPoint3 rayFrom{prevPos_.x, prevPos_.y, prevPos_.z + 65.0f};
    const RE::NiPoint3 rayTo{desX, desY, desZ + 65.0f};
    if (!HavokRayQueries::CastClearRay(world, rayFrom, rayTo, player, target, hitFraction)) {
      const float safeFrac = std::max(0.0f, hitFraction * 0.80f);
      desX                 = prevPos_.x + (desX - prevPos_.x) * safeFrac;
      desY                 = prevPos_.y + (desY - prevPos_.y) * safeFrac;
      hitObstacle          = true;
    }

    float snappedZ = desZ;
    if (SampleGroundForDash(world, desX, desY, desZ, snappedZ)) {
      desZ = snappedZ;
    }

    const RE::NiPoint3 stepPos{desX, desY, desZ};
    player->SetPosition(stepPos, true);
    prevPos_ = stepPos;

    const bool finished = (t >= 1.0f) || hitObstacle;
    if (finished) {
      active_ = false;
      ExecuteArrival(player, target, stepPos, config, audio, debuffs);
    }
  }
}  // namespace SITD::Engine
