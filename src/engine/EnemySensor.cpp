#include "PCH.h"
#include "engine/EnemySensor.h"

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
  }  // namespace

  bool EnemySensor::HasGeometricLOS(RE::bhkWorld* world, RE::Actor* source, RE::Actor* target)
  {
    if (!world || !source || !target) {
      return false;
    }

    const float        worldScale = RE::bhkWorld::GetWorldScale();
    const RE::NiPoint3 fromWorld  = ComputeEyePoint(source, 0.78f);
    const RE::NiPoint3 toWorld    = ComputeEyePoint(target, 0.65f);

    RE::bhkPickData pick{};
    pick.rayInput.from = RE::hkVector4(fromWorld.x * worldScale, fromWorld.y * worldScale, fromWorld.z * worldScale, 0.0f);
    pick.rayInput.to   = RE::hkVector4(toWorld.x * worldScale, toWorld.y * worldScale, toWorld.z * worldScale, 0.0f);
    pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
    pick.ray = pick.rayInput.to - pick.rayInput.from;

    {
      RE::BSReadLockGuard lock(world->worldLock);
      world->PickObject(pick);
    }

    if (!pick.rayOutput.HasHit() || !pick.rayOutput.rootCollidable) {
      return true;
    }

    if (const auto* hitRef = RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable)) {
      if (hitRef == source || hitRef == target) {
        return true;
      }
    }
    return false;
  }

  void EnemySensor::Scan(
    RE::PlayerCharacter*              player,
    float                             dt,
    float                             scanRadius,
    std::vector<Domain::EnemySample>& outSamples)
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
      entry.seen = false;
    }

    const RE::NiPoint3 playerPos = player->GetPosition();
    const float        radiusSq  = scanRadius * scanRadius;
    auto*              parentCell = player->GetParentCell();
    RE::bhkWorld*      world      = parentCell ? parentCell->GetbhkWorld() : nullptr;

    std::unordered_map<const RE::CombatGroup*, std::uint32_t> fallbackGroupIds;
    std::uint32_t                                             nextFallbackGroupId = 0xF0000001u;
    std::uint32_t                                             raycastsUsed        = 0u;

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

      const bool isHostileOrInCombat = actor->IsInCombat() || actor->IsHostileToActor(player);

      outSamples.push_back(Domain::EnemySample{
        .actorFormId         = formId,
        .combatGroupId       = groupId,
        .position            = ToVec3(actorPos),
        .facingYawRad        = actor->GetAngleZ(),
        .level               = static_cast<float>(actor->GetLevel()),
        .hasLOS              = hasLOS,
        .isHostileOrInCombat = isHostileOrInCombat,
      });
    }

    std::erase_if(losCache_, [](const auto& pair) { return !pair.second.seen; });
  }

  Domain::CrosshairTargetSample EnemySensor::QueryCrosshairTarget(RE::PlayerCharacter* player, float maxDistance)
  {
    Domain::CrosshairTargetSample result{};
    if (!player) {
      return result;
    }

    auto*         parentCell = player->GetParentCell();
    RE::bhkWorld* world      = parentCell ? parentCell->GetbhkWorld() : nullptr;

    auto populateFromActor = [&](RE::Actor* candidate) -> bool {
      if (IsExcludedActor(candidate, player)) {
        return false;
      }
      const float dist = player->GetPosition().GetDistance(candidate->GetPosition());
      if (dist > maxDistance) {
        return false;
      }
      result.actorFormId   = candidate->GetFormID();
      result.position      = ToVec3(candidate->GetPosition());
      result.torsoPosition = ToVec3(ComputeEyePoint(candidate, 0.58f));
      result.facingYawRad  = candidate->GetAngleZ();
      result.level         = static_cast<float>(candidate->GetLevel());
      result.hasLOS        = world ? HasGeometricLOS(world, player, candidate) : true;
      result.isValidTarget = (result.actorFormId != 0u);
      return result.isValidTarget;
    };

    // 1. Direct CrosshairPickData hit (covers standard melee / activate range).
    if (const auto* pickData = RE::CrosshairPickData::GetSingleton()) {
      if (const auto activeRef = pickData->GetActiveTarget().get()) {
        if (auto* actor = activeRef->As<RE::Actor>()) {
          if (populateFromActor(actor)) {
            return result;
          }
        }
      }
    }

    // 2. Screen-center crosshair projection fallback for Shadow Dash ranges beyond vanilla activate pick length.
    auto* processLists = RE::ProcessLists::GetSingleton();
    auto* worldCam     = RE::Main::WorldRootCamera();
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

    for (const auto& actorHandle : processLists->highActorHandles) {
      auto  actorPtr = actorHandle.get();
      auto* actor    = actorPtr.get();
      if (IsExcludedActor(actor, player)) {
        continue;
      }
      if (actor->GetPosition().GetSquaredDistance(playerPos) > maxDistSq) {
        continue;
      }

      const RE::NiPoint3 targetCenter = ComputeEyePoint(actor, 0.55f);
      float              sx           = 0.0f;
      float              sy           = 0.0f;
      float              sz           = 0.0f;
      if (!RE::NiCamera::WorldPtToScreenPt3(worldToCam, port, targetCenter, sx, sy, sz, 1e-5f)) {
        continue;
      }
      if (sz <= 0.0f || !std::isfinite(sx) || !std::isfinite(sy)) {
        continue;
      }

      const float dx       = sx - 0.5f;
      const float dy       = sy - 0.5f;
      const float centerSq = dx * dx + dy * dy;
      if (centerSq < bestCenterSq) {
        bestCenterSq = centerSq;
        bestActor    = actor;
      }
    }

    if (bestActor) {
      (void)populateFromActor(bestActor);
    }

    return result;
  }

  void EnemySensor::Reset() noexcept
  {
    losCache_.clear();
  }
}  // namespace SITD::Engine
