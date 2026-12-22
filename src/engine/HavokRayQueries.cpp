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
