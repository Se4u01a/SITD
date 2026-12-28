#include "PCH.h"
#include "engine/DetectionOverrides.h"

#include "domain/DarkMist.h"

#include <algorithm>
#include <unordered_set>

namespace SITD::Engine
{
  namespace
  {
    const Domain::DetectionSnapshot* g_snapshot{nullptr};

    // --- Hook 1: Actor::CalculateDetection / DoDetect (SE 41659+0x526, AE 42742+0x67B) ---
    using DoDetectFn = void (*)(
      RE::Actor*    a_source,
      RE::Actor*    a_target,
      std::int32_t& a_score,
      std::uint8_t& a_spotted,
      std::uint8_t& a_hasLOS,
      std::int32_t& a_reason,
      RE::NiPoint3& a_pos,
      float&        a_unk8,
      float&        a_unk9,
      float&        a_unk10);

    REL::Relocation<DoDetectFn> g_originalDoDetect;

    void DoDetectThunk(
      RE::Actor*    a_source,
      RE::Actor*    a_target,
      std::int32_t& a_score,
      std::uint8_t& a_spotted,
      std::uint8_t& a_hasLOS,
      std::int32_t& a_reason,
      RE::NiPoint3& a_pos,
      float&        a_unk8,
      float&        a_unk9,
      float&        a_unk10)
    {
      if (g_snapshot && g_snapshot->IsStealthActiveFast() && a_target && a_target->IsPlayerRef()) {
        const auto view = g_snapshot->Read();
        if (view.stealthActive) {
          a_score   = -100;
          a_spotted = 0;
          a_hasLOS  = 0;
          a_reason  = 0;
          a_pos     = RE::NiPoint3{view.anchor.x, view.anchor.y, view.anchor.z};
          a_unk8    = 0.0f;
          a_unk9    = 0.0f;
          a_unk10   = 0.0f;
          return;
        }
      }

      if (g_snapshot && g_snapshot->IsMistActiveFast() && a_source && !a_source->IsPlayerRef() &&
          a_target && a_target->IsPlayerRef()) {
        const auto view = g_snapshot->Read();
        if (view.mistCount > 0u) {
          const auto          srcPos = a_source->GetPosition();
          const auto          tgtPos = a_target->GetPosition();
          const Domain::Vec3  srcFoot{srcPos.x, srcPos.y, srcPos.z};
          const Domain::Vec3  srcEye{srcPos.x, srcPos.y, srcPos.z + 110.0f};
          const Domain::Vec3  tgtFoot{tgtPos.x, tgtPos.y, tgtPos.z};
          const Domain::Vec3  tgtHead{tgtPos.x, tgtPos.y, tgtPos.z + 110.0f};
          const float         dx     = srcEye.x - tgtHead.x;
          const float         dy     = srcEye.y - tgtHead.y;
          const float         dz     = srcEye.z - tgtHead.z;
          const float         distSq = dx * dx + dy * dy + dz * dz;
          const float         closeR = view.mistCloseVisionRadius;
          const bool          withinCloseVision = (closeR > 0.0f) && (distSq <= closeR * closeR);
          if (!withinCloseVision) {
            const std::uint32_t count =
              std::min<std::uint32_t>(view.mistCount, static_cast<std::uint32_t>(view.mistClouds.size()));
            for (std::uint32_t i = 0u; i < count; ++i) {
              const auto&        mc = view.mistClouds[i];
              const Domain::Vec3 center{mc.x, mc.y, mc.z};
              if (Domain::IsPointInSphere(tgtFoot, center, mc.radius) ||
                  Domain::IsPointInSphere(tgtHead, center, mc.radius) ||
                  Domain::IsPointInSphere(srcFoot, center, mc.radius) ||
                  Domain::IsPointInSphere(srcEye, center, mc.radius) ||
                  Domain::DoesSegmentIntersectSphere(srcEye, tgtHead, center, mc.radius)) {
                a_score   = -50;
                a_spotted = 0;
                a_hasLOS  = 0;
                a_reason  = 0;
                a_pos     = RE::NiPoint3{mc.x, mc.y, mc.z};
                a_unk8    = 0.0f;
                a_unk9    = 0.0f;
                a_unk10   = 0.0f;
                return;
              }
            }
          }
        }
      }

      g_originalDoDetect(a_source, a_target, a_score, a_spotted, a_hasLOS, a_reason, a_pos, a_unk8, a_unk9, a_unk10);
    }

    // --- Hook 2: AIProcess::SetActorsDetectionEvent (SE 1.5.97 verified 7 call sites) ---
    using SetDetectionEventFn = void (*)(
      RE::AIProcess*      a_process,
      RE::Actor*          a_actor,
      const RE::NiPoint3& a_location,
      std::int32_t        a_soundLevel,
      RE::TESObjectREFR*  a_ref);

    template <std::size_t Index>
    struct DetectionEventHook
    {
      static inline REL::Relocation<SetDetectionEventFn> original;

      static void Thunk(
        RE::AIProcess*      a_process,
        RE::Actor*          a_actor,
        const RE::NiPoint3& a_location,
        std::int32_t        a_soundLevel,
        RE::TESObjectREFR*  a_ref)
      {
        if (g_snapshot && g_snapshot->IsStealthActiveFast()) {
          const bool fromPlayer = (a_actor && a_actor->IsPlayerRef()) || (a_ref && a_ref->IsPlayerRef());
          if (fromPlayer) {
            return;
          }
        }
        original(a_process, a_actor, a_location, a_soundLevel, a_ref);
      }
    };

    template <class HookStruct>
    bool PatchCall5(std::uintptr_t site, const char* label)
    {
      if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8) {
        logger::warn(
          "Hook '{}' skipped: expected 0xE8 at {:X}, got {:02X}",
          label,
          site,
          *reinterpret_cast<const std::uint8_t*>(site));
        return false;
      }
      HookStruct::original = SKSE::GetTrampoline().write_call<5>(site, HookStruct::Thunk);
      return true;
    }

    RE::BGSWorldLocation MakeWorldLocation(const Domain::AnchorPose& anchor)
    {
      RE::BGSWorldLocation loc{};
      loc.pos = RE::NiPoint3{anchor.x, anchor.y, anchor.z};
      if (anchor.worldspaceFormId != 0) {
        loc.space = RE::TESForm::LookupByID<RE::TESWorldSpace>(anchor.worldspaceFormId);
      }
      if (!loc.space && anchor.cellFormId != 0) {
        loc.space = RE::TESForm::LookupByID<RE::TESObjectCELL>(anchor.cellFormId);
      }
      return loc;
    }
  }  // namespace

  bool DetectionOverrides::Install(const Domain::DetectionSnapshot* snapshot)
  {
    g_snapshot = snapshot;

    bool ok = true;

    // 1. DoDetect call site (SE 1.5.97 verified: 41659 + 0x526 -> 0x5FD870; AE 42742 + 0x67B)
    {
      const REL::Relocation<std::uintptr_t> updateDetect{REL::VariantID(41659, 42742, 0)};
      const auto                            site = updateDetect.address() + REL::Relocate(0x526, 0x67B);
      if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8) {
        logger::error("DoDetect call encoding mismatch at {:X}", site);
        ok = false;
      } else {
        g_originalDoDetect = SKSE::GetTrampoline().write_call<5>(site, DoDetectThunk);
        logger::info("Installed DoDetect hook at {:X}", site);
      }
    }

    // 2. SE 1.5.97 verified call sites for AIProcess::SetActorsDetectionEvent (38311)
    if (REL::Module::IsSE()) {
      int eventHooks = 0;
      eventHooks += PatchCall5<DetectionEventHook<0>>(REL::ID(22073).address() + 0xA4, "SetDetectionEvent#0");
      eventHooks += PatchCall5<DetectionEventHook<1>>(REL::ID(33668).address() + 0x8B, "SetDetectionEvent#1");
      eventHooks += PatchCall5<DetectionEventHook<2>>(REL::ID(34197).address() + 0x1D5, "SetDetectionEvent#2");
      eventHooks += PatchCall5<DetectionEventHook<3>>(REL::ID(42696).address() + 0x30C, "SetDetectionEvent#3");
      eventHooks += PatchCall5<DetectionEventHook<4>>(REL::ID(43022).address() + 0x14F, "SetDetectionEvent#4");
      eventHooks += PatchCall5<DetectionEventHook<5>>(REL::ID(43025).address() + 0x543, "SetDetectionEvent#5");
      eventHooks += PatchCall5<DetectionEventHook<6>>(REL::ID(55623).address() + 0x2C, "SetDetectionEvent#6");
      logger::info("Installed {}/7 SetActorsDetectionEvent hooks (SE)", eventHooks);
    } else {
      logger::warn("Non-SE runtime detected: SetActorsDetectionEvent call-site hooks require AE verification");
    }

    return ok;
  }

  Domain::AnchorPose DetectionOverrides::CaptureAnchorPose(RE::PlayerCharacter* player)
  {
    Domain::AnchorPose pose{};
    if (!player) {
      return pose;
    }

    const auto pos = player->GetPosition();
    pose.x         = pos.x;
    pose.y         = pos.y;
    pose.z         = pos.z;
    pose.angleZ    = player->GetAngleZ();
    if (const auto* cell = player->GetParentCell()) {
      pose.cellFormId = cell->GetFormID();
    }
    if (const auto* ws = player->GetWorldspace()) {
      pose.worldspaceFormId = ws->GetFormID();
    }
    return pose;
  }

  void DetectionOverrides::SuppressNearbyDetection(
    RE::PlayerCharacter*      player,
    const Domain::AnchorPose& anchor,
    float                     radius)
  {
    if (!player) return;

    auto* processLists = RE::ProcessLists::GetSingleton();
    if (!processLists) return;

    const auto                 playerHandle   = player->GetHandle();
    const RE::NiPoint3         playerPos      = player->GetPosition();
    const float                radiusSq       = radius * radius;
    const RE::BGSWorldLocation anchorWorldLoc = MakeWorldLocation(anchor);

    std::unordered_set<RE::CombatGroup*> visitedGroups;
    visitedGroups.reserve(16);

    for (const auto& actorHandle : processLists->highActorHandles) {
      auto  actorPtr = actorHandle.get();
      auto* actor    = actorPtr.get();
      if (!actor || actor->IsPlayerRef() || actor->IsDead()) continue;

      if (actor->GetPosition().GetSquaredDistance(playerPos) > radiusSq) continue;

      // Clear bump-detection state on nearby NPCs around the moving player.
      if (auto* charCtrl = actor->GetCharController()) {
        charCtrl->bumpedForce = 0.0f;
        charCtrl->bumpedCharCollisionObject.reset();
      }

      // Suppress per-actor ActorKnowledge for both combat and non-combat NPCs so Skyrim's native
      // detection meter never reveals the player before the PoE2 Alert Cone reaches 1.0.
      if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc && proc->high) {
        auto*                high = proc->high;
        RE::BSWriteLockGuard kLocker(high->knowledgeLock);
        for (auto& entry : high->knowledgeArray) {
          auto* knowledge = entry.second.get();
          if (!knowledge || knowledge->target != playerHandle) continue;
          if (auto* state = knowledge->detectionState.get()) {
            if (state->level > -100 || state->hasLOS != 0) {
              state->level  = -100;
              state->hasLOS = 0;
              state->unk15  = 0;
              state->unk16  = 0;
            }
          }
        }
      }

      if (!actor->IsInCombat()) continue;

      auto* group = actor->GetCombatGroup();
      if (!group || !visitedGroups.insert(group).second) continue;

      RE::BSWriteLockGuard locker(group->lock);
      for (auto& target : group->targets) {
        if (target.targetHandle == playerHandle) {
          target.detectLevel   = -100;
          target.stealthPoints = 0.0f;
          target.flags.reset(RE::CombatTarget::Flags::kTargetKnown);
          target.flags.set(RE::CombatTarget::Flags::kTargetLost);
          target.lastKnownLoc = anchorWorldLoc;
          target.searchLoc    = anchorWorldLoc;
          break;
        }
      }
    }
  }

  void DetectionOverrides::BreakMistLOS(
    RE::PlayerCharacter* player,
    const Domain::Vec3&  mistCenter,
    float                mistRadius,
    float                scanRadius,
    float                closeVisionRadius)
  {
    if (!player || mistRadius <= 1.0f) return;

    auto* processLists = RE::ProcessLists::GetSingleton();
    if (!processLists) return;

    const auto         playerHandle = player->GetHandle();
    const RE::NiPoint3 playerPos    = player->GetPosition();
    const Domain::Vec3 playerFoot{playerPos.x, playerPos.y, playerPos.z};
    const Domain::Vec3 playerHead{playerPos.x, playerPos.y, playerPos.z + 110.0f};
    const bool         playerInMist = Domain::IsPointInSphere(playerFoot, mistCenter, mistRadius) ||
                                      Domain::IsPointInSphere(playerHead, mistCenter, mistRadius);
    const float radiusSq      = scanRadius * scanRadius;
    const float closeRadiusSq = closeVisionRadius * closeVisionRadius;

    Domain::AnchorPose mistAnchor = CaptureAnchorPose(player);
    mistAnchor.x                  = mistCenter.x;
    mistAnchor.y                  = mistCenter.y;
    mistAnchor.z                  = mistCenter.z;
    const RE::BGSWorldLocation mistWorldLoc = MakeWorldLocation(mistAnchor);

    std::unordered_set<RE::CombatGroup*> visitedGroups;
    visitedGroups.reserve(16);

    for (const auto& actorHandle : processLists->highActorHandles) {
      auto  actorPtr = actorHandle.get();
      auto* actor    = actorPtr.get();
      if (!actor || actor->IsPlayerRef() || actor->IsDead()) continue;

      const RE::NiPoint3 actorPos = actor->GetPosition();
      if (actorPos.GetSquaredDistance(playerPos) > radiusSq) continue;

      const float        actorHeight = std::clamp(actor->GetHeight(), 50.0f, 220.0f);
      const Domain::Vec3 actorFoot{actorPos.x, actorPos.y, actorPos.z};
      const Domain::Vec3 actorEye{actorPos.x, actorPos.y, actorPos.z + actorHeight * 0.80f};
      if (closeVisionRadius > 0.0f) {
        const float dx = actorEye.x - playerHead.x;
        const float dy = actorEye.y - playerHead.y;
        const float dz = actorEye.z - playerHead.z;
        if (dx * dx + dy * dy + dz * dz <= closeRadiusSq) {
          continue;
        }
      }
      const bool affected =
        playerInMist || Domain::IsPointInSphere(actorFoot, mistCenter, mistRadius) ||
        Domain::IsPointInSphere(actorEye, mistCenter, mistRadius) ||
        Domain::DoesSegmentIntersectSphere(actorEye, playerHead, mistCenter, mistRadius);
      if (!affected) continue;

      if (auto* proc = actor->GetActorRuntimeData().currentProcess; proc && proc->high) {
        auto*                high = proc->high;
        RE::BSWriteLockGuard kLocker(high->knowledgeLock);
        for (auto& entry : high->knowledgeArray) {
          auto* knowledge = entry.second.get();
          if (!knowledge || knowledge->target != playerHandle) continue;
          if (auto* state = knowledge->detectionState.get()) {
            state->hasLOS = 0;
            state->unk15  = 0;
            state->unk16  = 0;
            if (state->level > 0) {
              state->level = 0;
            }
          }
        }
      }

      if (!actor->IsInCombat()) continue;

      auto* group = actor->GetCombatGroup();
      if (!group || !visitedGroups.insert(group).second) continue;

      RE::BSWriteLockGuard locker(group->lock);
      for (auto& target : group->targets) {
        if (target.targetHandle == playerHandle) {
          target.detectLevel   = std::min(target.detectLevel, 0);
          target.stealthPoints = 0.0f;
          target.flags.reset(RE::CombatTarget::Flags::kTargetKnown);
          target.flags.set(RE::CombatTarget::Flags::kTargetLost);
          target.lastKnownLoc = mistWorldLoc;
          target.searchLoc    = mistWorldLoc;
          break;
        }
      }
    }
  }
}  // namespace SITD::Engine
