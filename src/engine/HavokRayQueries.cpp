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

    bool IsActorLayer(RE::COL_LAYER layer) noexcept
    {
      return layer == RE::COL_LAYER::kBiped || layer == RE::COL_LAYER::kCharController ||
             layer == RE::COL_LAYER::kDeadBip || layer == RE::COL_LAYER::kBipedNoCC;
    }

    bool IsNonGroundLayer(RE::COL_LAYER layer) noexcept
    {
      return IsActorLayer(layer) || layer == RE::COL_LAYER::kWeapon ||
             layer == RE::COL_LAYER::kProjectile || layer == RE::COL_LAYER::kTrigger ||
             layer == RE::COL_LAYER::kNonCollidable || layer == RE::COL_LAYER::kSpell ||
             layer == RE::COL_LAYER::kCloudTrap || layer == RE::COL_LAYER::kSpellExplosion ||
             layer == RE::COL_LAYER::kProjectileZone;
    }

    // Skips colliders belonging to ignoreA/ignoreB (and optionally all actors) WITHOUT shrinking earlyOutHitFraction,
    // so rays originating inside an actor's own capsule still catch walls/doors behind them.
    class IgnoringClosestRayHitCollector final : public RE::hkpClosestRayHitCollector
    {
    public:
      IgnoringClosestRayHitCollector(RE::Actor* a_ignoreA, RE::Actor* a_ignoreB, bool a_ignoreAllActors) noexcept
        : ignoreA_(a_ignoreA), ignoreB_(a_ignoreB), ignoreAllActors_(a_ignoreAllActors)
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
          if (ignoreAllActors_ && IsActorLayer(collidable->GetCollisionLayer())) {
            return;
          }
          if (const auto* hitRef = RE::TESHavokUtilities::FindCollidableRef(*collidable)) {
            if (hitRef == ignoreA_ || hitRef == ignoreB_) {
              return;
            }
            if (ignoreAllActors_ && hitRef->GetFormType() == RE::FormType::ActorCharacter) {
              return;
            }
          }
        }
        RE::hkpClosestRayHitCollector::AddRayHit(a_body, a_hitInfo);
      }

    private:
      RE::Actor* ignoreA_{nullptr};
      RE::Actor* ignoreB_{nullptr};
      bool       ignoreAllActors_{false};
    };

    class GroundOnlyRayHitCollector final : public RE::hkpClosestRayHitCollector
    {
    public:
      explicit GroundOnlyRayHitCollector(RE::Actor* a_ignoreActor) noexcept : ignoreActor_(a_ignoreActor) {}

      void AddRayHit(
        const RE::hkpCdBody&                      a_body,
        const RE::hkpShapeRayCastCollectorOutput& a_hitInfo) override
      {
        const RE::hkpCdBody* root = &a_body;
        while (root->parent) {
          root = root->parent;
        }
        if (const auto* collidable = static_cast<const RE::hkpCollidable*>(root)) {
          if (IsNonGroundLayer(collidable->GetCollisionLayer())) {
            return;
          }
          if (const auto* hitRef = RE::TESHavokUtilities::FindCollidableRef(*collidable)) {
            if (hitRef == ignoreActor_ || hitRef->GetFormType() == RE::FormType::ActorCharacter) {
              return;
            }
          }
        }
        RE::hkpClosestRayHitCollector::AddRayHit(a_body, a_hitInfo);
      }

    private:
      RE::Actor* ignoreActor_{nullptr};
    };
  }  // namespace

  bool CastClearRay(
    RE::bhkWorld*       world,
    const RE::NiPoint3& fromWorld,
    const RE::NiPoint3& toWorld,
    RE::Actor*          ignoreA,
    RE::Actor*          ignoreB,
    float&              outHitFraction,
    bool                ignoreAllActors)
  {
    outHitFraction = 0.0f;
    if (!world) {
      return false;
    }

    const float worldScale = RE::bhkWorld::GetWorldScale();

    IgnoringClosestRayHitCollector collector{ignoreA, ignoreB, ignoreAllActors};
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
    float&        outZ,
    RE::Actor*    ignoreActor)
  {
    if (!world) {
      outZ = refZ;
      return true;
    }

    const float worldScale = RE::bhkWorld::GetWorldScale();
    const float fromZ      = refZ + upOffset;
    const float toZ        = refZ - downOffset;

    GroundOnlyRayHitCollector collector{ignoreActor};
    RE::bhkPickData           pick{};
    pick.rayInput.from = RE::hkVector4(x * worldScale, y * worldScale, fromZ * worldScale, 0.0f);
    pick.rayInput.to   = RE::hkVector4(x * worldScale, y * worldScale, toZ * worldScale, 0.0f);
    pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
    pick.ray                    = pick.rayInput.to - pick.rayInput.from;
    pick.closestRayHitCollector = &collector;

    {
      RE::BSReadLockGuard lock(world->worldLock);
      world->PickObject(pick);
    }

    if (pick.pickFailed || !collector.HasHit() || !collector.rayHit.rootCollidable) {
      return false;
    }

    const float hitZ = fromZ + (toZ - fromZ) * std::clamp(collector.rayHit.hitFraction, 0.0f, 1.0f);
    if (!std::isfinite(hitZ) || std::fabs(hitZ - refZ) > maxAbsDelta) {
      return false;
    }

    outZ = hitZ;
    return true;
  }
}  // namespace SITD::Engine::HavokRayQueries
