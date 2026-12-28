#include "PCH.h"
#include "engine/EnemySensor.h"

#include "engine/HavokRayQueries.h"
#include "domain/DarkMist.h"
#include "domain/DetectionFormula.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace SITD::Engine
{
  namespace
  {
    bool IsExcludedActor(RE::Actor* actor, RE::PlayerCharacter* player)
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
      if (const auto* base = actor->GetActorBase(); base && !base->AffectsStealthMeter()) {
        return true;
      }
      if (actor->IsPlayerTeammate() || actor->IsSummonedByPlayer()) {
        return true;
      }
      if (actor->IsAMount() && !actor->IsHostileToActor(player)) {
        return true;
      }
      if (actor->IsCommandedActor()) {
        const auto commander = actor->GetCommandingActor();
        if (commander && commander->IsPlayerRef()) {
          return true;
        }
      }
      if (const auto* state = actor->AsActorState()) {
        if (state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping || state->IsUnconscious()) {
          return true;
        }
      }
      return false;
    }

    RE::NiPoint3 ComputeEyePoint(RE::Actor* actor, float heightRatio)
    {
      auto        pos    = actor->GetPosition();
      const float height = std::clamp(actor->GetHeight(), 50.0f, 220.0f);
      pos.z += height * heightRatio;
      return pos;
    }

    Domain::Vec3 ToVec3(const RE::NiPoint3& p) noexcept
    {
      return Domain::Vec3{p.x, p.y, p.z};
    }

    bool IsActorInCombatWithPlayer(RE::Actor* actor, RE::ActorHandle playerHandle)
    {
      if (!actor || !actor->IsInCombat() || !playerHandle) {
        return false;
      }
      if (actor->GetActorRuntimeData().currentCombatTarget == playerHandle) {
        return true;
      }
      if (auto* group = actor->GetCombatGroup()) {
        RE::BSReadLockGuard locker(group->lock);
        for (const auto& ct : group->targets) {
          if (ct.targetHandle == playerHandle) {
            return true;
          }
        }
      }
      return false;
    }

    float GetActorFacingYaw(const RE::Actor* actor) noexcept
    {
      if (!actor) {
        return 0.0f;
      }
      // Verified in SE 1.5.97 (ID 36225): matches Character::GetEyeVector yaw and handles immobile races.
      const float h = actor->GetHeading(false);
      return std::isfinite(h) ? h : actor->GetAngleZ();
    }

    bool IsActorRanged(const RE::Actor* actor) noexcept
    {
      if (!actor) {
        return false;
      }
      const auto* state = actor->AsActorState();
      if (!state || !state->IsWeaponDrawn()) {
        return false;
      }
      auto isBowOrCrossbow = [](const RE::TESForm* form) noexcept -> bool {
        if (!form) return false;
        const auto* weap = form->As<RE::TESObjectWEAP>();
        return weap && (weap->IsBow() || weap->IsCrossbow());
      };
      return isBowOrCrossbow(actor->GetEquippedObject(false)) || isBowOrCrossbow(actor->GetEquippedObject(true));
    }
  }  // namespace

  bool EnemySensor::HasGeometricLOS(RE::bhkWorld* world, RE::Actor* source, RE::Actor* target)
  {
    return HavokRayQueries::HasActorLOS(world, source, target);
  }

  void EnemySensor::Scan(
    RE::PlayerCharacter*              player,
    float                             dt,
    float                             scanRadius,
    std::vector<Domain::EnemySample>& outSamples,
    float                             highGroundMaxDrop)
  {
    outSamples.clear();
    if (!player) {
      return;
    }

    auto* processLists = RE::ProcessLists::GetSingleton();
    if (!processLists) {
      return;
    }

    const float safeDt = (std::isfinite(dt) && dt > 0.0f) ? dt : 0.0f;
    for (auto& [id, entry] : losCache_) {
      entry.age += safeDt;
      entry.overlookAge += safeDt;
      entry.seen = false;
    }

    const auto         playerHandle = player->GetHandle();
    const RE::NiPoint3 playerPos    = player->GetPosition();
    const float        radiusSq     = scanRadius * scanRadius;
    auto*              parentCell   = player->GetParentCell();
    RE::bhkWorld*      world        = parentCell ? parentCell->GetbhkWorld() : nullptr;

    std::unordered_map<const RE::CombatGroup*, std::uint32_t> fallbackGroupIds;
    std::uint32_t                                             nextFallbackGroupId = 0xF0000001u;
    std::uint32_t                                             raycastsUsed        = 0u;
    std::uint32_t                                             overlooksUsed       = 0u;

    outSamples.reserve(32);

    for (const auto& actorHandle : processLists->highActorHandles) {
      auto  actorPtr = actorHandle.get();
      auto* actor    = actorPtr.get();
      if (IsExcludedActor(actor, player)) {
        continue;
      }

      const RE::NiPoint3 actorPos = actor->GetPosition();
      if (actorPos.GetSquaredDistance(playerPos) > radiusSq) {
        continue;
      }

      const std::uint32_t formId = actor->GetFormID();
      if (formId == 0) {
        continue;
      }

      std::uint32_t groupId = 0u;
      if (const auto* group = actor->GetCombatGroup()) {
        if (group->groupID != 0u) {
          groupId = group->groupID;
        } else {
          auto [it, inserted] = fallbackGroupIds.try_emplace(group, nextFallbackGroupId);
          if (inserted) {
            ++nextFallbackGroupId;
          }
          groupId = it->second;
        }
      }

      bool hasLOS = false;
      auto [cacheIt, isNew] = losCache_.try_emplace(formId, LosCacheEntry{});
      cacheIt->second.seen  = true;

      const bool needsRefresh = isNew || (cacheIt->second.age >= kLosRefreshIntervalSec);
      if (needsRefresh && world && raycastsUsed < kMaxRaycastsPerFrame) {
        cacheIt->second.hasLOS = HasGeometricLOS(world, actor, player);
        cacheIt->second.age    = 0.0f;
        ++raycastsUsed;
      }
      hasLOS = cacheIt->second.hasLOS;

      const float facingYaw = GetActorFacingYaw(actor);
      float       overlookDrop = 0.0f;
      if (highGroundMaxDrop > 90.0f && world) {
        const float dxO = actorPos.x - cacheIt->second.lastOverlookPos.x;
        const float dyO = actorPos.y - cacheIt->second.lastOverlookPos.y;
        const float dzO = actorPos.z - cacheIt->second.lastOverlookPos.z;
        const float movedDistSq = dxO * dxO + dyO * dyO + dzO * dzO;
        const bool  yawChanged =
          std::fabs(Domain::WrapAnglePi(facingYaw - cacheIt->second.lastOverlookYaw)) > 0.22f;
        const bool needOverlook = isNew || cacheIt->second.overlookAge >= kOverlookRefreshIntervalSec ||
                                  movedDistSq > (40.0f * 40.0f) || yawChanged;
        if (needOverlook && overlooksUsed < kMaxOverlookActorsPerFrame) {
          cacheIt->second.overlookDrop    = HavokRayQueries::ProbeOverlookDrop(world, actor, facingYaw, highGroundMaxDrop);
          cacheIt->second.overlookAge     = 0.0f;
          cacheIt->second.lastOverlookPos = ToVec3(actorPos);
          cacheIt->second.lastOverlookYaw = facingYaw;
          ++overlooksUsed;
        }
        overlookDrop = cacheIt->second.overlookDrop;
      } else {
        cacheIt->second.overlookDrop = 0.0f;
      }

      const bool isInCombat          = IsActorInCombatWithPlayer(actor, playerHandle);
      const bool isHostileOrInCombat = isInCombat || actor->IsHostileToActor(player);

      outSamples.push_back(Domain::EnemySample{
        .actorFormId         = formId,
        .combatGroupId       = groupId,
        .position            = ToVec3(actorPos),
        .facingYawRad        = facingYaw,
        .level               = static_cast<float>(actor->GetLevel()),
        .hasLOS              = hasLOS,
        .isHostileOrInCombat = isHostileOrInCombat,
        .isInCombat          = isInCombat,
        .isRanged            = IsActorRanged(actor),
        .overlookDrop        = overlookDrop,
      });
    }

    std::erase_if(losCache_, [](const auto& pair) { return !pair.second.seen; });
  }

  Domain::WorldDetectionSample EnemySensor::SampleWorldDetection(
    RE::PlayerCharacter*                         player,
    float                                        dt,
    float                                        scanRadius,
    std::span<const Domain::DarkMistCloudVisual> mistClouds,
    const Domain::OpenStealthConfig&             config)
  {
    const float closeVisionRadius = config.darkMistCloseVisionRadius;
    Domain::WorldDetectionSample out{};
    if (!player) {
      return out;
    }

    auto* processLists = RE::ProcessLists::GetSingleton();
    if (!processLists) {
      return out;
    }

    out.valid = true;

    const float safeDt = (std::isfinite(dt) && dt > 0.0f) ? dt : 0.0f;
    for (auto& [id, entry] : losCache_) {
      entry.age += safeDt;
      entry.seen = false;
    }

    const RE::NiPoint3 playerPos  = player->GetPosition();
    const Domain::Vec3 playerFoot = ToVec3(playerPos);
    const Domain::Vec3 playerHead{playerPos.x, playerPos.y, playerPos.z + 110.0f};
    const float            radiusSq     = scanRadius * scanRadius;
    const auto             playerHandle = player->GetHandle();
    auto*                  parentCell   = player->GetParentCell();
    RE::bhkWorld*      world      = parentCell ? parentCell->GetbhkWorld() : nullptr;

    bool playerInMist = false;
    for (const auto& cloud : mistClouds) {
      if (Domain::IsPointInSphere(playerFoot, cloud.center, cloud.radius) ||
          Domain::IsPointInSphere(playerHead, cloud.center, cloud.radius)) {
        playerInMist = true;
        break;
      }
    }

    std::uint32_t raycastsUsed = 0u;

    for (const auto& actorHandle : processLists->highActorHandles) {
      auto  actorPtr = actorHandle.get();
      auto* actor    = actorPtr.get();
      if (IsExcludedActor(actor, player)) {
        continue;
      }

      const RE::NiPoint3 actorPos = actor->GetPosition();
      if (actorPos.GetSquaredDistance(playerPos) > radiusSq) {
        continue;
      }

      const bool isInCombat = actor->IsInCombat();
      const bool isHostile  = isInCombat || actor->IsHostileToActor(player);
      auto*      group      = actor->GetCombatGroup();
      if (!isInCombat && !isHostile && !group) {
        continue;
      }

      bool         hasKnowledgeEntry = false;
      std::int32_t knowledgeLevel    = -1000;
      bool         knowledgeLOS      = false;
      if (const auto* high = actor->GetHighProcess()) {
        RE::BSReadLockGuard knowledgeGuard(high->knowledgeLock);
        for (const auto& entry : high->knowledgeArray) {
          if (entry.second && entry.second->target == playerHandle && entry.second->detectionState) {
            hasKnowledgeEntry = true;
            knowledgeLevel    = entry.second->detectionState->level;
            knowledgeLOS      = (entry.second->detectionState->hasLOS != 0u);
            break;
          }
        }
      }

      bool         groupSearching   = false;
      bool         groupTargetKnown = false;
      bool         groupTargetLost  = false;
      std::int32_t groupDetectLevel = -1000;
      if (group) {
        groupSearching = group->IsSearching();
        RE::BSReadLockGuard groupGuard(group->lock);
        for (const auto& tgt : group->targets) {
          if (auto tgtPtr = tgt.targetHandle.get(); tgtPtr && tgtPtr->IsPlayerRef()) {
            groupDetectLevel = std::max(groupDetectLevel, tgt.detectLevel);
            groupTargetKnown = tgt.flags.all(RE::CombatTarget::Flags::kTargetKnown);
            groupTargetLost  = tgt.flags.all(RE::CombatTarget::Flags::kTargetLost);
            break;
          }
        }
      }

      const std::int32_t bestLevel = std::max(knowledgeLevel, groupDetectLevel);
      if (hasKnowledgeEntry || groupDetectLevel > -1000) {
        out.highestDetectLevel = std::max(out.highestDetectLevel, bestLevel);
      }

      const std::uint32_t formId  = actor->GetFormID();
      bool                geomLOS = false;
      if (formId != 0u) {
        auto [cacheIt, isNew] = losCache_.try_emplace(formId, LosCacheEntry{});
        cacheIt->second.seen  = true;
        if ((isNew || cacheIt->second.age >= kLosRefreshIntervalSec) && world && raycastsUsed < kMaxRaycastsPerFrame) {
          cacheIt->second.hasLOS = HasGeometricLOS(world, actor, player);
          cacheIt->second.age    = 0.0f;
          ++raycastsUsed;
        }
        geomLOS = cacheIt->second.hasLOS;
      }

      const Domain::Vec3 actorFoot   = ToVec3(actorPos);
      const Domain::Vec3 actorEye    = ToVec3(ComputeEyePoint(actor, 0.80f));
      const float        dx          = actorEye.x - playerHead.x;
      const float        dy          = actorEye.y - playerHead.y;
      const float        dz          = actorEye.z - playerHead.z;
      const float        distSq      = dx * dx + dy * dy + dz * dz;
      const bool         canSeeClose = (closeVisionRadius > 0.0f) && (distSq <= closeVisionRadius * closeVisionRadius);
      bool               mistBlocked = false;
      if (!canSeeClose && !mistClouds.empty()) {
        mistBlocked = playerInMist;
        if (!mistBlocked) {
          for (const auto& cloud : mistClouds) {
            if (Domain::IsPointInSphere(actorFoot, cloud.center, cloud.radius) ||
                Domain::IsPointInSphere(actorEye, cloud.center, cloud.radius) ||
                Domain::DoesSegmentIntersectSphere(actorEye, playerHead, cloud.center, cloud.radius)) {
              mistBlocked = true;
              break;
            }
          }
        }
      }

      const float facingYaw    = GetActorFacingYaw(actor);
      const bool  inVisionCone =
        !config.visionConeOnly ||
        (Domain::ClassifyVisionZone(actorFoot, facingYaw, playerFoot, config) != Domain::VisionZone::Outside);
      const bool effectiveLOS = !mistBlocked && inVisionCone && (world ? geomLOS : knowledgeLOS);
      const bool seesPlayer =
        effectiveLOS && ((knowledgeLevel > 0) || (groupDetectLevel > 0 && groupTargetKnown && !groupTargetLost));
      const bool searching =
        groupSearching || groupTargetLost || (isInCombat && !seesPlayer) || (hasKnowledgeEntry && !seesPlayer && bestLevel > -100);

      if (seesPlayer) {
        out.anyEnemySeesPlayer = true;
        ++out.seeingEnemyCount;
      } else if (searching) {
        out.anyEnemySearching = true;
        ++out.searchingEnemyCount;
      }
    }

    std::erase_if(losCache_, [](const auto& pair) { return !pair.second.seen; });
    return out;
  }

  Domain::CrosshairTargetSample EnemySensor::QueryCrosshairTarget(
    RE::PlayerCharacter* player,
    float                maxDistance,
    bool                 allowPartialCover)
  {
    Domain::CrosshairTargetSample result{};
    if (!player) {
      return result;
    }

    auto*         parentCell = player->GetParentCell();
    RE::bhkWorld* world      = parentCell ? parentCell->GetbhkWorld() : nullptr;
    if (!world) {
      return result;
    }
    auto* worldCam = RE::Main::WorldRootCamera();

    auto populateFromActor = [&](RE::Actor* candidate, bool knownLOS, bool hasPrecomputedLOS) -> bool {
      if (IsExcludedActor(candidate, player)) {
        return false;
      }
      const float dist = player->GetPosition().GetDistance(candidate->GetPosition());
      if (dist > maxDistance) {
        return false;
      }
      result.actorFormId   = candidate->GetFormID();
      result.position      = ToVec3(candidate->GetPosition());
      result.torsoPosition = ToVec3(ComputeEyePoint(candidate, 0.66f));
      result.facingYawRad  = GetActorFacingYaw(candidate);
      result.level         = static_cast<float>(candidate->GetLevel());
      result.hasLOS        = hasPrecomputedLOS
                               ? knownLOS
                               : HavokRayQueries::HasCrosshairTargetLOS(world, player, candidate, allowPartialCover);
      result.isInCombat    = IsActorInCombatWithPlayer(candidate, player->GetHandle());
      result.isValidTarget = (result.actorFormId != 0u);
      return result.isValidTarget;
    };

    // 1. Direct CrosshairPickData hit (covers standard melee / activate range), always verified by strict LOS.
    if (const auto* pickData = RE::CrosshairPickData::GetSingleton()) {
      if (const auto activeRef = pickData->GetActiveTarget().get()) {
        if (auto* actor = activeRef->As<RE::Actor>()) {
          if (!IsExcludedActor(actor, player) &&
              player->GetPosition().GetDistance(actor->GetPosition()) <= maxDistance &&
              HavokRayQueries::HasCrosshairTargetLOS(world, player, actor, allowPartialCover)) {
            if (populateFromActor(actor, true, true)) {
              return result;
            }
          }
        }
      }
    }

    // 2. Screen-center crosshair projection fallback for Shadow Dash ranges beyond vanilla activate pick length.
    auto* processLists = RE::ProcessLists::GetSingleton();
    if (!processLists || !worldCam) {
      return result;
    }

    const auto&        worldToCam   = worldCam->GetRuntimeData().worldToCam;
    const auto&        port         = worldCam->GetRuntimeData2().port;
    const RE::NiPoint3 playerPos    = player->GetPosition();
    const float        maxDistSq    = maxDistance * maxDistance;
    constexpr float    kMaxReticleR = 0.12f;  // 12% of screen radius around crosshair center (0.5, 0.5)
    constexpr float    kMaxReticleSq = kMaxReticleR * kMaxReticleR;

    RE::Actor* bestActor     = nullptr;
    float      bestCenterSq  = kMaxReticleSq;

    auto projectCenterSq = [&](const RE::NiPoint3& pt, float& outSq) -> bool {
      float sx = 0.0f;
      float sy = 0.0f;
      float sz = 0.0f;
      if (!RE::NiCamera::WorldPtToScreenPt3(worldToCam, port, pt, sx, sy, sz, 1e-5f)) {
        return false;
      }
      if (sz <= 0.0f || !std::isfinite(sx) || !std::isfinite(sy)) {
        return false;
      }
      const float dx = sx - 0.5f;
      const float dy = sy - 0.5f;
      outSq          = dx * dx + dy * dy;
      return true;
    };

    for (const auto& actorHandle : processLists->highActorHandles) {
      auto  actorPtr = actorHandle.get();
      auto* actor    = actorPtr.get();
      if (IsExcludedActor(actor, player)) {
        continue;
      }
      if (actor->GetPosition().GetSquaredDistance(playerPos) > maxDistSq) {
        continue;
      }

      float torsoSq = kMaxReticleSq + 1.0f;
      float headSq  = kMaxReticleSq + 1.0f;
      const bool okTorso = projectCenterSq(ComputeEyePoint(actor, 0.58f), torsoSq);
      const bool okHead  = projectCenterSq(ComputeEyePoint(actor, 0.90f), headSq);
      if (!okTorso && !okHead) {
        continue;
      }
      const float centerSq = std::min(torsoSq, headSq);
      if (centerSq < bestCenterSq) {
        // Check LOS inside selection so an occluded enemy behind a wall never hides a visible enemy near the reticle.
        if (!HavokRayQueries::HasCrosshairTargetLOS(world, player, actor, allowPartialCover)) {
          continue;
        }
        bestCenterSq = centerSq;
        bestActor    = actor;
      }
    }

    if (bestActor) {
      (void)populateFromActor(bestActor, true, true);
    }

    return result;
  }

  bool EnemySensor::HasNearbyCombatEnemy(RE::PlayerCharacter* player, float radius)
  {
    if (!player || !std::isfinite(radius) || radius <= 0.0f) {
      return false;
    }
    auto* processLists = RE::ProcessLists::GetSingleton();
    if (!processLists) {
      return false;
    }

    const RE::NiPoint3 playerPos = player->GetPosition();
    const float        radiusSq  = radius * radius;
    for (const auto& actorHandle : processLists->highActorHandles) {
      auto  actorPtr = actorHandle.get();
      auto* actor    = actorPtr.get();
      if (IsExcludedActor(actor, player)) {
        continue;
      }
      if (!actor->IsInCombat() && !actor->IsHostileToActor(player)) {
        continue;
      }
      if (actor->GetPosition().GetSquaredDistance(playerPos) <= radiusSq) {
        return true;
      }
    }
    return false;
  }

  void EnemySensor::Reset() noexcept
  {
    losCache_.clear();
  }
}  // namespace SITD::Engine
