#include "PCH.h"
#include "engine/HavokRayQueries.h"

#include "RE/H/hkpClosestRayHitCollector.h"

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

    // Skips colliders belonging to ignoreA/ignoreB WITHOUT shrinking earlyOutHitFraction,
    // so rays originating inside an actor's own capsule still catch walls/doors behind them.
    class IgnoringClosestRayHitCollector final : public RE::hkpClosestRayHitCollector
    {
    public:
      IgnoringClosestRayHitCollector(RE::Actor* a_ignoreA, RE::Actor* a_ignoreB) noexcept
        : ignoreA_(a_ignoreA), ignoreB_(a_ignoreB)
      {}

      void AddRayHit(
        const RE::hkpCdBody&                      a_body,
        const RE::hkpShapeRayCastCollectorOutput& a_hitInfo) override
      {
        const RE::hkpCdBody* root = &a_body;
        while (root->parent) {
          root = root->parent;
        }
        if (const auto* collidable = static_cast<const RE::hkpCollidable*>(root)) {
          if (const auto* hitRef = RE::TESHavokUtilities::FindCollidableRef(*collidable)) {
            if (hitRef == ignoreA_ || hitRef == ignoreB_) {
              return;
            }
          }
        }
        RE::hkpClosestRayHitCollector::AddRayHit(a_body, a_hitInfo);
      }

    private:
      RE::Actor* ignoreA_{nullptr};
      RE::Actor* ignoreB_{nullptr};
    };
  }  // namespace

  bool CastClearRay(
    RE::bhkWorld*       world,
    const RE::NiPoint3& fromWorld,
    const RE::NiPoint3& toWorld,
    RE::Actor*          ignoreA,
    RE::Actor*          ignoreB,
    float&              outHitFraction)
  {
    outHitFraction = 0.0f;
    if (!world) {
      return false;
    }

    const float worldScale = RE::bhkWorld::GetWorldScale();

    IgnoringClosestRayHitCollector collector{ignoreA, ignoreB};
    RE::CFilter                    cf{};
    if (ignoreA) {
      ignoreA->GetCollisionFilterInfo(cf);
    }
    cf.filter = (cf.filter & 0xFFFF0000u) | static_cast<std::uint32_t>(RE::COL_LAYER::kLOS);

    RE::bhkPickData pick{};
    pick.rayInput.from          = RE::hkVector4(fromWorld.x * worldScale, fromWorld.y * worldScale, fromWorld.z * worldScale, 0.0f);
    pick.rayInput.to            = RE::hkVector4(toWorld.x * worldScale, toWorld.y * worldScale, toWorld.z * worldScale, 0.0f);
    pick.rayInput.filterInfo    = cf;
    pick.ray                    = pick.rayInput.to - pick.rayInput.from;
    pick.closestRayHitCollector = &collector;

    {
      RE::BSReadLockGuard lock(world->worldLock);
      world->PickObject(pick);
    }

    if (pick.pickFailed) {
      outHitFraction = 0.0f;
      return false;
    }

    if (collector.HasHit() && collector.rayHit.rootCollidable) {
      outHitFraction = std::clamp(collector.rayHit.hitFraction, 0.0f, 1.0f);
      return false;
    }

    outHitFraction = 1.0f;
    return true;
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
    RE::bhkWorld* world,
    RE::Actor*    source,
    RE::Actor*    target,
    bool          allowPartialCover)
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

    // Strict head-to-head check only (allows low waist-high cover while walls, closed doors, pillars, and floors block).
    const RE::NiPoint3 playerEye  = ComputeEyePoint(source, 0.88f);
    const RE::NiPoint3 targetHead = ComputeEyePoint(target, 0.92f);
    return HasClearSegment(world, playerEye, targetHead, source, target);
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

    if (pick.pickFailed || !pick.rayOutput.HasHit()) {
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
