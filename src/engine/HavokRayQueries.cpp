#include "PCH.h"
#include "engine/HavokRayQueries.h"

#include <algorithm>
#include <cmath>

namespace SITD::Engine::HavokRayQueries
{
  namespace
  {
    RE::NiPoint3 ComputeEyePoint(RE::Actor* actor, float heightRatio)
    {
      auto        pos    = actor->GetPosition();
      const float height = std::clamp(actor->GetHeight(), 50.0f, 220.0f);
      pos.z += height * heightRatio;
      return pos;
    }
  }  // namespace

  bool CastClearRay(
    RE::bhkWorld*       world,
    const RE::NiPoint3& fromWorld,
    const RE::NiPoint3& toWorld,
    RE::Actor*          ignoreA,
    RE::Actor*          ignoreB,
    float&              outHitFraction)
  {
    outHitFraction = 1.0f;
    if (!world) {
      return true;
    }

    const float worldScale = RE::bhkWorld::GetWorldScale();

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
      if (hitRef == ignoreA || hitRef == ignoreB) {
        return true;
      }
    }

    outHitFraction = std::clamp(pick.rayOutput.hitFraction, 0.0f, 1.0f);
    return false;
  }

  bool HasClearSegment(
    RE::bhkWorld*       world,
    const RE::NiPoint3& fromWorld,
    const RE::NiPoint3& toWorld,
    RE::Actor*          ignoreA,
    RE::Actor*          ignoreB)
  {
    float hitFrac = 1.0f;
    return CastClearRay(world, fromWorld, toWorld, ignoreA, ignoreB, hitFrac);
  }

  bool HasActorLOS(RE::bhkWorld* world, RE::Actor* source, RE::Actor* target)
  {
    if (!world || !source || !target) {
      return false;
    }
    const RE::NiPoint3 fromWorld = ComputeEyePoint(source, 0.78f);
    const RE::NiPoint3 toWorld   = ComputeEyePoint(target, 0.65f);
    return HasClearSegment(world, fromWorld, toWorld, source, target);
  }

  bool HasCrosshairTargetLOS(
    RE::bhkWorld*       world,
    RE::Actor*          source,
    RE::Actor*          target,
    const RE::NiPoint3* cameraPos,
    bool                allowPartialCover)
  {
    if (!world || !source || !target) {
      return false;
    }
    if (HasActorLOS(world, source, target)) {
      return true;
    }
    if (!allowPartialCover) {
      return false;
    }

    const RE::NiPoint3 playerEye    = ComputeEyePoint(source, 0.88f);
    const RE::NiPoint3 targetHead   = ComputeEyePoint(target, 0.92f);
    if (HasClearSegment(world, playerEye, targetHead, source, target)) {
      return true;
    }

    const RE::NiPoint3 srcPos = source->GetPosition();
    const RE::NiPoint3 tgtPos = target->GetPosition();
    const float        dx     = tgtPos.x - srcPos.x;
    const float        dy     = tgtPos.y - srcPos.y;
    const float        len2D  = std::sqrt(dx * dx + dy * dy);
    const float        rx     = (len2D > 1e-3f) ? (-dy / len2D) : 1.0f;
    const float        ry     = (len2D > 1e-3f) ? (dx / len2D) : 0.0f;

    const RE::NiPoint3 shoulderBase  = ComputeEyePoint(target, 0.78f);
    const RE::NiPoint3 leftShoulder{shoulderBase.x - rx * 18.0f, shoulderBase.y - ry * 18.0f, shoulderBase.z};
    const RE::NiPoint3 rightShoulder{shoulderBase.x + rx * 18.0f, shoulderBase.y + ry * 18.0f, shoulderBase.z};
    if (HasClearSegment(world, playerEye, leftShoulder, source, target) ||
        HasClearSegment(world, playerEye, rightShoulder, source, target)) {
      return true;
    }

    if (cameraPos && cameraPos->GetDistance(playerEye) <= 320.0f &&
        HasClearSegment(world, playerEye, *cameraPos, source, target)) {
      const RE::NiPoint3 targetChest = ComputeEyePoint(target, 0.65f);
      if (HasClearSegment(world, *cameraPos, targetHead, source, target) ||
          HasClearSegment(world, *cameraPos, targetChest, source, target)) {
        return true;
      }
    }

    return false;
  }

  bool SampleGroundZ(
    RE::bhkWorld* world,
    float         x,
    float         y,
    float         refZ,
    float         upOffset,
    float         downOffset,
    float         maxAbsDelta,
    float&        outZ)
  {
    if (!world) {
      outZ = refZ;
      return true;
    }

    const float worldScale = RE::bhkWorld::GetWorldScale();
    const float fromZ      = refZ + upOffset;
    const float toZ        = refZ - downOffset;

    RE::bhkPickData pick{};
    pick.rayInput.from = RE::hkVector4(x * worldScale, y * worldScale, fromZ * worldScale, 0.0f);
    pick.rayInput.to   = RE::hkVector4(x * worldScale, y * worldScale, toZ * worldScale, 0.0f);
    pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
    pick.ray = pick.rayInput.to - pick.rayInput.from;

    {
      RE::BSReadLockGuard lock(world->worldLock);
      world->PickObject(pick);
    }

    if (!pick.rayOutput.HasHit()) {
      return false;
    }

    const float hitZ = fromZ + (toZ - fromZ) * pick.rayOutput.hitFraction;
    if (!std::isfinite(hitZ) || std::fabs(hitZ - refZ) > maxAbsDelta) {
      return false;
    }

    outZ = hitZ;
    return true;
  }
}  // namespace SITD::Engine::HavokRayQueries
