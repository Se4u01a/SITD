#include "PCH.h"
#include "engine/BackstabDebuffController.h"

#include "engine/GameEvents.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace SITD::Engine
{
  namespace
  {
    constexpr float kPendingStaggerTimeoutSec = 0.40f;
    constexpr float kStaggerMaxDurationSec    = 3.0f;  // Skyrim fStaggerMaxDuration default

    struct AtomicMarkSlot
    {
      std::atomic<RE::FormID> formId{0u};
      std::atomic<float>      turnSpeedMult{1.0f};
      std::atomic<float>      maxTurnDegPerSec{0.0f};
    };

    // Lock-free mirrors read by VTABLE_Character[0] slot 0x11A on parallel AI movement threads.
    constexpr std::size_t                                         kMaxMistSlowActors = 16u;
    std::atomic<bool>                                             g_anyMarkActive{false};
    std::array<AtomicMarkSlot, Domain::kMaxActiveTurnSlowMarks>   g_atomicMarks{};
    std::atomic<bool>                                             g_mistSlowActive{false};
    std::atomic<float>                                            g_mistTurnSpeedMult{1.0f};
    std::array<std::atomic<RE::FormID>, kMaxMistSlowActors>       g_atomicMistSlowIds{};

    using ModifyMovementDataFn =
      void (*)(RE::Actor* self, float a_delta, RE::NiPoint3& a_deltaPos, RE::NiPoint3& a_deltaAngle);
    REL::Relocation<ModifyMovementDataFn> g_origCharModifyMovementData;
    bool                                  g_movementHookInstalled{false};

    void CharModifyMovementDataThunk(
      RE::Actor*    self,
      float         a_delta,
      RE::NiPoint3& a_deltaPos,
      RE::NiPoint3& a_deltaAngle)
    {
      g_origCharModifyMovementData(self, a_delta, a_deltaPos, a_deltaAngle);

      const bool anyMark = g_anyMarkActive.load(std::memory_order_acquire);
      const bool anyMist = g_mistSlowActive.load(std::memory_order_acquire);
      if ((!anyMark && !anyMist) || !self) {
        return;
      }
      if (self->IsDead() || self->IsInKillMove()) {
        return;
      }
      if (const auto* st = self->AsActorState(); st && st->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal) {
        return;
      }

      const RE::FormID actorId = self->GetFormID();
      if (actorId == 0u) {
        return;
      }

      bool  matched = false;
      float mult    = 1.0f;
      float maxDeg  = 0.0f;
      if (anyMark) {
        for (const auto& slot : g_atomicMarks) {
          if (slot.formId.load(std::memory_order_acquire) == actorId) {
            matched = true;
            mult    = slot.turnSpeedMult.load(std::memory_order_relaxed);
            maxDeg  = slot.maxTurnDegPerSec.load(std::memory_order_relaxed);
            break;
          }
        }
      }
      if (anyMist) {
        for (const auto& slotId : g_atomicMistSlowIds) {
          if (slotId.load(std::memory_order_acquire) == actorId) {
            const float mistMult = g_mistTurnSpeedMult.load(std::memory_order_relaxed);
            matched              = true;
            mult                 = std::min(mult, mistMult);
            break;
          }
        }
      }
      if (matched) {
        const float clamped = Domain::ComputeClampedTurnDeltaRad(a_deltaAngle.z, a_delta, mult, maxDeg);
        a_deltaAngle.z      = clamped;

        // Intentionally leave middleHigh->rotationSpeed.z untouched: MovementHandlerAgentAngleController (ID 90085)
        // reads it every frame as the previous angular velocity (v_n) of its acceleration-limited integrator.
        // Overwriting it creates exponential collapse: v_inf = (mult / (1 - mult)) * a_max * dt.
      }
    }

    void CallNativeActorStagger(RE::Actor* victim, float magnitude, RE::TESObjectREFR* aggressor)
    {
      if (!REL::Module::IsSE() || !victim) {
        return;
      }
      // Verified in SkyrimSE.exe 1.5.97: REL::ID(36700), RVA +0x5FA1B0.
      using ActorStaggerFn = void (*)(RE::Actor* victim, float magnitude, RE::TESObjectREFR* aggressor);
      static REL::Relocation<ActorStaggerFn> fn{REL::ID(36700)};
      fn(victim, magnitude, aggressor);
    }
  }  // namespace

  bool BackstabDebuffController::InstallHooks()
  {
    if (g_movementHookInstalled) {
      return true;
    }
    if (!REL::Module::IsSE()) {
      logger::warn("BackstabDebuffController: ModifyMovementData hook is verified for Skyrim SE 1.5.97 only");
      return false;
    }

    // Verified in SkyrimSE.exe 1.5.97:
    //   VTABLE_Character[0] (REL::ID(261397)) slot 0x11A -> REL::ID(36965) (+0x60AA70).
    //   PlayerCharacter has its own override (REL::ID(39379)), so this hook runs strictly on NPCs.
    REL::Relocation<std::uintptr_t> charVtbl{RE::VTABLE_Character[0]};
    g_origCharModifyMovementData = charVtbl.write_vfunc(0x11A, CharModifyMovementDataThunk);
    g_movementHookInstalled      = true;
    logger::info("Installed NPC turn-slow hook on Character::ModifyMovementData (vtable slot 0x11A)");
    return true;
  }

  void BackstabDebuffController::SyncAtomicMarks() const noexcept
  {
    const auto active = tracker_.GetActiveMarks();
    for (std::size_t i = 0; i < g_atomicMarks.size(); ++i) {
      if (i < active.size()) {
        g_atomicMarks[i].turnSpeedMult.store(active[i].turnSpeedMult, std::memory_order_relaxed);
        g_atomicMarks[i].maxTurnDegPerSec.store(active[i].maxTurnDegPerSec, std::memory_order_relaxed);
        g_atomicMarks[i].formId.store(active[i].actorFormId, std::memory_order_release);
      } else {
        g_atomicMarks[i].formId.store(0u, std::memory_order_release);
        g_atomicMarks[i].turnSpeedMult.store(1.0f, std::memory_order_relaxed);
        g_atomicMarks[i].maxTurnDegPerSec.store(0.0f, std::memory_order_relaxed);
      }
    }
    g_anyMarkActive.store(!active.empty(), std::memory_order_release);
  }

  void BackstabDebuffController::QueueBackstabStagger(
    RE::PlayerCharacter*             player,
    RE::Actor*                       victim,
    const Domain::OpenStealthConfig& config,
    bool                             forceBehindDir,
    bool                             waitForHitstop,
    int                              minFrames)
  {
    if (!config.ambushBackstabStagger || !victim || victim->IsDead()) {
      return;
    }

    const RE::FormID vid = victim->GetFormID();
    if (vid == 0u) {
      return;
    }

    const PendingStagger req{
      .victimFormId       = vid,
      .victimHandle       = victim->GetHandle(),
      .aggressorHandle    = player ? player->GetHandle() : RE::ActorHandle{},
      .magnitude          = std::clamp(config.ambushStaggerMagnitude, 0.10f, 1.00f),
      .forceBehindDir     = forceBehindDir,
      .bypassImmunity     = config.ambushStaggerBypassImmunity,
      .waitForHitstop     = waitForHitstop,
      .minFramesRemaining = std::max(0, minFrames),
      .timeoutRemaining   = kPendingStaggerTimeoutSec,
    };

    for (auto& existing : pendingStaggers_) {
      if (existing.victimFormId == vid) {
        existing = req;
        return;
      }
    }
    pendingStaggers_.push_back(req);
  }

  void BackstabDebuffController::QueueMistBurstStagger(
    RE::PlayerCharacter* player,
    RE::Actor*           victim,
    float                magnitude,
    bool                 bypassImmunity)
  {
    if (!victim || victim->IsDead()) {
      return;
    }

    const RE::FormID vid = victim->GetFormID();
    if (vid == 0u) {
      return;
    }

    const PendingStagger req{
      .victimFormId       = vid,
      .victimHandle       = victim->GetHandle(),
      .aggressorHandle    = player ? player->GetHandle() : RE::ActorHandle{},
      .magnitude          = std::clamp(magnitude, 0.10f, 1.00f),
      .forceBehindDir     = false,
      .bypassImmunity     = bypassImmunity,
      .waitForHitstop     = false,
      .minFramesRemaining = 0,
      .timeoutRemaining   = kPendingStaggerTimeoutSec,
    };

    for (auto& existing : pendingStaggers_) {
      if (existing.victimFormId == vid) {
        existing = req;
        return;
      }
    }
    pendingStaggers_.push_back(req);
  }

  void BackstabDebuffController::SetMistSlowedActors(
    std::span<const std::uint32_t> actorFormIds,
    float                          turnSpeedMult) noexcept
  {
    const float clampedMult = std::clamp(turnSpeedMult, 0.10f, 1.00f);
    if (actorFormIds.empty() || clampedMult >= 0.999f) {
      for (auto& slotId : g_atomicMistSlowIds) {
        slotId.store(0u, std::memory_order_release);
      }
      g_mistTurnSpeedMult.store(1.0f, std::memory_order_relaxed);
      g_mistSlowActive.store(false, std::memory_order_release);
      return;
    }

    const std::size_t count = std::min(actorFormIds.size(), kMaxMistSlowActors);
    g_mistTurnSpeedMult.store(clampedMult, std::memory_order_relaxed);
    for (std::size_t i = 0; i < kMaxMistSlowActors; ++i) {
      g_atomicMistSlowIds[i].store(
        i < count ? static_cast<RE::FormID>(actorFormIds[i]) : 0u,
        std::memory_order_release);
    }
    g_mistSlowActive.store(count > 0u, std::memory_order_release);
  }

  void BackstabDebuffController::ApplyTurnSlowMark(
    RE::Actor*                       victim,
    const Domain::OpenStealthConfig& config,
    float                            playerSneak)
  {
    if (!config.enableTurnSlowMark || !victim || victim->IsDead()) {
      return;
    }

    const RE::FormID vid              = victim->GetFormID();
    const bool       wasAlreadyMarked = tracker_.IsMarked(vid);
    const float      dur              = Domain::ComputeScaledMarkDuration(playerSneak, config);
    const float      shred            = Domain::ComputeScaledMarkArmorShred(playerSneak, config);
    if (tracker_.ApplyOrRefresh(
          vid, dur, config.markTurnSpeedMult, config.markMaxTurnDegPerSec, shred, config.markIncomingStaggerMult)) {
      SyncAtomicMarks();
      if (!wasAlreadyMarked) {
        logger::info(
          "Applied Shadow Mark on '{}' (0x{:08X}): dur={:.1f}s, turn={:.2f}x, maxDeg={:.0f}/s, shred={:.0f}%, stagger={:.2f}x",
          victim->GetName(),
          vid,
          dur,
          config.markTurnSpeedMult,
          config.markMaxTurnDegPerSec,
          shred * 100.0f,
          config.markIncomingStaggerMult);
      } else {
        logger::debug(
          "Refreshed Shadow Mark on '{}' (0x{:08X}): dur={:.1f}s", victim->GetName(), vid, dur);
      }
    }
  }

  void BackstabDebuffController::OnConfigChanged(const Domain::OpenStealthConfig& config) noexcept
  {
    if (!config.enableTurnSlowMark) {
      tracker_.Clear();
    } else {
      tracker_.UpdateLiveTuning(config.markTurnSpeedMult, config.markMaxTurnDegPerSec, config.markIncomingStaggerMult);
    }
    SyncAtomicMarks();
  }

  void BackstabDebuffController::TryExecuteStagger(const PendingStagger& req)
  {
    auto  vicPtr = req.victimHandle.get();
    auto* victim = vicPtr.get();
    if (!victim || victim->IsDead() || victim->IsDisabled() || !victim->Is3DLoaded()) {
      return;
    }

    auto* proc = victim->GetActorRuntimeData().currentProcess;
    if (!victim->Get3D2() || !proc || victim->IsInRagdollState()) {
      return;
    }

    auto* state = victim->AsActorState();
    if (!state || state->GetLifeState() == RE::ACTOR_LIFE_STATE::kRestrained ||
        state->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal || state->IsFlying()) {
      return;
    }

    if (victim->IsStaggering()) {
      return;
    }

    auto  aggPtr    = req.aggressorHandle.get();
    auto* aggressor = aggPtr.get();

    // 1. Try native Actor::Stagger (respects kModIncomingStagger / kModTargetStagger perks).
    CallNativeActorStagger(victim, req.magnitude, aggressor);
    if (victim->IsStaggering()) {
      logger::info(
        "Backstab stagger (native) triggered on '{}' (0x{:08X}): mag={:.2f}",
        victim->GetName(),
        victim->GetFormID(),
        req.magnitude);
      return;
    }

    if (!req.bypassImmunity) {
      logger::debug(
        "Backstab stagger (native) resisted on '{}' (0x{:08X}); bypass disabled",
        victim->GetName(),
        victim->GetFormID());
      return;
    }

    // 2. Guaranteed forward ambush stagger (respects UltimateCombat.dll NotifyAnimationGraph boss immunity hook).
    const auto         vPos = victim->GetPosition();
    const auto         aPos = aggressor ? aggressor->GetPosition() : vPos;
    const float        dir  = Domain::ComputeStaggerDirectionNormalized(
      Domain::Vec3{vPos.x, vPos.y, vPos.z},
      victim->GetHeading(false),
      Domain::Vec3{aPos.x, aPos.y, aPos.z},
      req.forceBehindDir);

    (void)victim->SetGraphVariableFloat("staggerMagnitude", req.magnitude);
    (void)victim->SetGraphVariableFloat("staggerDirection", dir);

    GameEvents::ScopedIgnoreSyntheticAnim ignoreAnim;
    const bool accepted = victim->NotifyAnimationGraph("staggerStart");
    if (accepted) {
      state->actorState2.staggered = 1u;
      if (proc->middleHigh) {
        proc->middleHigh->unk2DC = kStaggerMaxDurationSec;
      }
      logger::info(
        "Backstab stagger (direct) triggered on '{}' (0x{:08X}): mag={:.2f}, dir={:.2f}",
        victim->GetName(),
        victim->GetFormID(),
        req.magnitude,
        dir);
    } else {
      logger::debug(
        "Backstab stagger (direct) rejected by Havok graph on '{}' (0x{:08X})",
        victim->GetName(),
        victim->GetFormID());
    }
  }

  void BackstabDebuffController::Tick(
    RE::PlayerCharacter*             player,
    float                            dt,
    bool                             isHitstopActive,
    const Domain::OpenStealthConfig& config)
  {
    const float safeDt = (std::isfinite(dt) && dt > 0.0f) ? dt : 0.0f;

    // 0. Tick race-proof grace cache for marks whose owners died before DeathSink ran.
    if (!recentlyDeadMarks_.empty()) {
      for (auto& deadMark : recentlyDeadMarks_) {
        deadMark.graceRemaining -= safeDt;
      }
      std::erase_if(recentlyDeadMarks_, [](const RecentlyDeadMark& m) { return m.graceRemaining <= 0.0f; });
    }

    // 1. Advance turn-slow mark durations and prune dead/unloaded/cross-cell actors.
    if (!tracker_.GetActiveMarks().empty()) {
      tracker_.Tick(safeDt);

      auto* playerCell  = player ? player->GetParentCell() : nullptr;
      auto* playerWorld = player ? player->GetWorldspace() : nullptr;

      std::vector<RE::FormID> toRemove;
      for (const auto& mark : tracker_.GetActiveMarks()) {
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(mark.actorFormId);
        if (!actor || actor->IsDead() || actor->IsDisabled() || !actor->Is3DLoaded()) {
          if (actor && actor->IsDead()) {
            bool updated = false;
            for (auto& deadMark : recentlyDeadMarks_) {
              if (deadMark.actorFormId == mark.actorFormId) {
                deadMark.graceRemaining = 1.0f;
                updated                 = true;
                break;
              }
            }
            if (!updated) {
              recentlyDeadMarks_.push_back(RecentlyDeadMark{.actorFormId = mark.actorFormId, .graceRemaining = 1.0f});
            }
          }
          toRemove.push_back(mark.actorFormId);
          continue;
        }
        auto* actorCell = actor->GetParentCell();
        if (!actorCell || !playerCell) {
          toRemove.push_back(mark.actorFormId);
          continue;
        }
        if (playerCell->IsInteriorCell() && actorCell != playerCell) {
          toRemove.push_back(mark.actorFormId);
          continue;
        }
        if (!playerCell->IsInteriorCell() && playerWorld != actor->GetWorldspace()) {
          toRemove.push_back(mark.actorFormId);
          continue;
        }
      }
      for (const RE::FormID id : toRemove) {
        tracker_.Remove(id);
      }
      if (!config.enableTurnSlowMark) {
        tracker_.Clear();
      }
      SyncAtomicMarks();
    }

    // 2. Process deferred backstab stagger requests once Havok leaves KillMove_State / bIsSynced.
    if (pendingStaggers_.empty()) {
      return;
    }

    for (auto it = pendingStaggers_.begin(); it != pendingStaggers_.end();) {
      it->timeoutRemaining -= safeDt;
      auto  vicPtr = it->victimHandle.get();
      auto* victim = vicPtr.get();
      if (!victim || victim->IsDead() || victim->IsDisabled() || !victim->Is3DLoaded() || it->timeoutRemaining <= 0.0f) {
        it = pendingStaggers_.erase(it);
        continue;
      }

      if (it->waitForHitstop && isHitstopActive) {
        ++it;
        continue;
      }

      if (it->minFramesRemaining > 0) {
        --it->minFramesRemaining;
        ++it;
        continue;
      }

      bool isSynced      = false;
      bool inKillMoveVar = false;
      bool syncStateVar  = false;
      (void)victim->GetGraphVariableBool("bIsSynced", isSynced);
      (void)victim->GetGraphVariableBool("bInKillMove", inKillMoveVar);
      (void)victim->GetGraphVariableBool("bSynchronizedState", syncStateVar);
      if (victim->IsInKillMove() || isSynced || inKillMoveVar || syncStateVar) {
        ++it;
        continue;
      }

      const PendingStagger ready = *it;
      it                         = pendingStaggers_.erase(it);
      TryExecuteStagger(ready);
    }
  }

  void BackstabDebuffController::FillRenderMarks(std::vector<Domain::TurnSlowMarkVisual>& outMarks) const
  {
    outMarks.clear();
    const auto active = tracker_.GetActiveMarks();
    if (active.empty()) {
      return;
    }

    outMarks.reserve(active.size());
    for (const auto& mark : active) {
      auto* actor = RE::TESForm::LookupByID<RE::Actor>(mark.actorFormId);
      if (!actor || actor->IsDead() || actor->IsDisabled() || !actor->Is3DLoaded()) {
        continue;
      }

      RE::NiPoint3 pos = actor->GetPosition();
      pos.z += 95.0f;
      if (auto* root = actor->Get3D()) {
        if (auto* node = root->GetObjectByName("NPC Spine2 [Spn2]")) {
          pos = node->world.translate;
        }
      }

      outMarks.push_back(Domain::TurnSlowMarkVisual{
        .actorFormId      = mark.actorFormId,
        .worldPos         = Domain::Vec3{pos.x, pos.y, pos.z},
        .remainingSeconds = mark.remainingSeconds,
        .maxDuration      = mark.maxDuration,
      });
    }
  }

  float BackstabDebuffController::GetArmorShred(std::uint32_t actorFormId) const noexcept
  {
    const auto* mark = tracker_.Find(actorFormId);
    return mark ? mark->armorShredFraction : 0.0f;
  }

  float BackstabDebuffController::GetIncomingStaggerMult(std::uint32_t actorFormId) const noexcept
  {
    const auto* mark = tracker_.Find(actorFormId);
    return mark ? mark->incomingStaggerMult : 1.0f;
  }

  bool BackstabDebuffController::ConsumeMarkedForKill(std::uint32_t actorFormId) noexcept
  {
    if (actorFormId == 0u) {
      return false;
    }

    bool found = false;
    if (tracker_.IsMarked(actorFormId)) {
      tracker_.Remove(actorFormId);
      SyncAtomicMarks();
      found = true;
    }

    const auto prevCount = recentlyDeadMarks_.size();
    std::erase_if(recentlyDeadMarks_, [actorFormId](const RecentlyDeadMark& m) { return m.actorFormId == actorFormId; });
    if (recentlyDeadMarks_.size() != prevCount) {
      found = true;
    }
    return found;
  }

  void BackstabDebuffController::Reset() noexcept
  {
    pendingStaggers_.clear();
    recentlyDeadMarks_.clear();
    tracker_.Clear();
    SyncAtomicMarks();
    SetMistSlowedActors({}, 1.0f);
  }
}  // namespace SITD::Engine
