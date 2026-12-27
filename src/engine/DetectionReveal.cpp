#include "PCH.h"
#include "engine/DetectionReveal.h"

namespace SITD::Engine
{
  namespace
  {
    void SetActorKnowledgeDetected(RE::Actor* observer, RE::ActorHandle playerHandle, const RE::NiPoint3& playerPos)
    {
      if (!observer || !playerHandle) return;
      auto* proc = observer->GetActorRuntimeData().currentProcess;
      if (!proc || !proc->high) return;

      auto*                high = proc->high;
      RE::BSWriteLockGuard locker(high->knowledgeLock);
      for (auto& entry : high->knowledgeArray) {
        auto* knowledge = entry.second.get();
        if (!knowledge || knowledge->target != playerHandle) continue;
        if (auto* state = knowledge->detectionState.get()) {
          state->level  = 100;
          state->hasLOS = 1;
          state->unk1C  = playerPos;
          state->unk2C  = playerPos;
          state->unk3C  = playerPos;
        }
      }
    }

    const char* ReflexSkipReasonName(Domain::ReflexSkipReason reason) noexcept
    {
      switch (reason) {
        case Domain::ReflexSkipReason::None: return "None";
        case Domain::ReflexSkipReason::Disabled: return "Disabled";
        case Domain::ReflexSkipReason::NeutralNpc: return "NeutralNpc";
        case Domain::ReflexSkipReason::InCombat: return "InCombat";
        case Domain::ReflexSkipReason::HighAlert: return "HighAlert";
        case Domain::ReflexSkipReason::OnCooldown: return "OnCooldown";
      }
      return "Unknown";
    }

    RE::BGSWorldLocation MakePlayerWorldLocation(RE::PlayerCharacter* player, const RE::NiPoint3& pos)
    {
      RE::BGSWorldLocation loc{};
      loc.pos = pos;
      if (player) {
        if (auto* ws = player->GetWorldspace()) {
          loc.space = ws;
        } else if (auto* cell = player->GetParentCell()) {
          loc.space = cell;
        }
      }
      return loc;
    }
  }  // namespace

  void DetectionReveal::RevealPlayerToEnemy(RE::PlayerCharacter* player, const Domain::Command& revealCmd)
  {
    if (!player || revealCmd.detectorFormId == 0u) {
      return;
    }

    auto* detector = RE::TESForm::LookupByID<RE::Actor>(revealCmd.detectorFormId);
    if (!detector || detector->IsDead()) {
      return;
    }

    const auto         playerHandle = player->GetHandle();
    const RE::NiPoint3 playerPos    = player->GetPosition();

    const char* detectorName = detector->GetName();
    if (!detectorName || detectorName[0] == '\0') {
      detectorName = "<unnamed>";
    }

    // Always reveal in detector's ActorKnowledge (detectLevel = 100, hasLOS = 1).
    SetActorKnowledgeDetected(detector, playerHandle, playerPos);

    if (!revealCmd.isHostileOrInCombat) {
      // Neutral NPC outside combat: reveal detectLevel = 100 ONLY without forcing aggro/combat.
      logger::info(
        "Shroud of Shadow revealed to neutral NPC '{}' (0x{:08X}, dist={:.0f}, visR={:.0f}, effR={:.0f}, lvl={:.0f}, "
        "sneak={:.0f}, highAlert={}, behind={}) - detectLevel=100, no forced aggro",
        detectorName,
        revealCmd.detectorFormId,
        revealCmd.detectorDistance,
        revealCmd.detectorVisualRadius,
        revealCmd.detectorEffectiveRadius,
        revealCmd.detectorLevel,
        revealCmd.playerSneak,
        revealCmd.wasHighAlert,
        revealCmd.wasBehindEnemy);
      return;
    }

    if (revealCmd.localDuelOnly) {
      // Reflex Outcome 3: local 1v1 duel ONLY with this spotter — do NOT touch CombatGroup or wake allies.
      if (!detector->IsInCombat() && detector->IsHostileToActor(player)) {
        detector->StartCombat(player);
      }
      logger::info(
        "Reflex Window local 1v1 duel started with '{}' (0x{:08X}) - CombatGroup unaware",
        detectorName,
        revealCmd.detectorFormId);
      return;
    }

    // Hostile or in-combat enemy: propagate position to CombatGroup and all group members.
    const auto playerWorldLoc = MakePlayerWorldLocation(player, playerPos);
    if (auto* group = detector->GetCombatGroup()) {
      std::vector<RE::ActorHandle> memberHandles;
      {
        RE::BSWriteLockGuard locker(group->lock);
        for (auto& target : group->targets) {
          if (target.targetHandle == playerHandle) {
            target.detectLevel = 100;
            target.flags.set(RE::CombatTarget::Flags::kTargetKnown);
            target.flags.reset(RE::CombatTarget::Flags::kTargetLost);
            target.lastKnownLoc = playerWorldLoc;
            target.searchLoc    = playerWorldLoc;
            break;
          }
        }
        memberHandles.reserve(group->members.size());
        for (const auto& member : group->members) {
          memberHandles.push_back(member.memberHandle);
        }
      }

      for (const auto& memberHandle : memberHandles) {
        if (auto memberPtr = memberHandle.get()) {
          if (auto* member = memberPtr.get(); member && !member->IsDead()) {
            SetActorKnowledgeDetected(member, playerHandle, playerPos);
          }
        }
      }
    }

    if (!detector->IsInCombat() && detector->IsHostileToActor(player)) {
      detector->StartCombat(player);
    }

    if (revealCmd.reflexSkipReason != Domain::ReflexSkipReason::None) {
      logger::info(
        "Shroud of Shadow broken by hostile '{}' (0x{:08X}, group={}, dist={:.0f}, visR={:.0f}, effR={:.0f}, lvl={:.0f}, "
        "sneak={:.0f}, highAlert={}, behind={}, reflexSkip={})",
        detectorName,
        revealCmd.detectorFormId,
        revealCmd.combatGroupId,
        revealCmd.detectorDistance,
        revealCmd.detectorVisualRadius,
        revealCmd.detectorEffectiveRadius,
        revealCmd.detectorLevel,
        revealCmd.playerSneak,
        revealCmd.wasHighAlert,
        revealCmd.wasBehindEnemy,
        ReflexSkipReasonName(revealCmd.reflexSkipReason));
    } else {
      logger::info(
        "Shroud of Shadow broken by hostile '{}' (0x{:08X}, group={}, dist={:.0f}, visR={:.0f}, effR={:.0f}, lvl={:.0f}, "
        "sneak={:.0f}, highAlert={}, behind={})",
        detectorName,
        revealCmd.detectorFormId,
        revealCmd.combatGroupId,
        revealCmd.detectorDistance,
        revealCmd.detectorVisualRadius,
        revealCmd.detectorEffectiveRadius,
        revealCmd.detectorLevel,
        revealCmd.playerSneak,
        revealCmd.wasHighAlert,
        revealCmd.wasBehindEnemy);
    }
  }
}  // namespace SITD::Engine
