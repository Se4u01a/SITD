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
    // Caller must hold RE::BSReadLockGuard on world->worldLock.
    bool CastClearRayUnlocked(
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
      pick.rayInput.from = RE::hkVector4(fromWorld.x * worldScale, fromWorld.y * worldScale, fromWorld.z * worldScale, 0.0f);
      pick.rayInput.to   = RE::hkVector4(toWorld.x * worldScale, toWorld.y * worldScale, toWorld.z * worldScale, 0.0f);
      pick.rayInput.filterInfo    = cf;
      pick.ray                    = pick.rayInput.to - pick.rayInput.from;
      pick.closestRayHitCollector = &collector;

      world->PickObject(pick);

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

    // Caller must hold RE::BSReadLockGuard on world->worldLock.
    bool SampleGroundZUnlocked(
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

      world->PickObject(pick);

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
    RE::BSReadLockGuard lock(world->worldLock);
    return CastClearRayUnlocked(world, fromWorld, toWorld, ignoreA, ignoreB, outHitFraction, ignoreAllActors);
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
    RE::BSReadLockGuard lock(world->worldLock);
    return SampleGroundZUnlocked(world, x, y, refZ, upOffset, downOffset, maxAbsDelta, outZ, ignoreActor);
  }

  float ProbeOverlookDrop(
    RE::bhkWorld* world,
    RE::Actor*    actor,
    float         facingYawRad,
    float         maxDrop)
  {
    if (!world || !actor || !std::isfinite(maxDrop) || maxDrop <= 90.0f) {
      return 0.0f;
    }

    const auto         pos     = actor->GetPosition();
    const float        height  = std::clamp(actor->GetHeight(), 50.0f, 220.0f);
    const RE::NiPoint3 eye{pos.x, pos.y, pos.z + height * 0.84f};
    const float        safeYaw = std::isfinite(facingYawRad) ? facingYawRad : 0.0f;

    struct ProbeSpec
    {
      float yawOffsetRad;
      float dist;
    };
    static constexpr ProbeSpec kProbes[4] = {
      {0.0f, 420.0f},
      {0.0f, 800.0f},
      {-0.61f, 560.0f},
      {0.61f, 560.0f},
    };

    // Hold a single Havok world read-lock across all overlook rays instead of locking per ray.
    RE::BSReadLockGuard lock(world->worldLock);

    float       overheadFrac = 1.0f;
    const float maxRaise     =
      CastClearRayUnlocked(world, eye, RE::NiPoint3{eye.x, eye.y, eye.z + 40.0f}, actor, nullptr, overheadFrac, true)
        ? 36.0f
        : std::max(0.0f, overheadFrac * 40.0f - 6.0f);

    float bestDrop = 0.0f;
    for (const auto& probe : kProbes) {
      const float yaw  = safeYaw + probe.yawOffsetRad;
      const float dirX = std::sin(yaw);
      const float dirY = std::cos(yaw);

      // Cast over fort merlons/parapets when overhead clearance permits.
      float       probeZ    = eye.z + std::min(18.0f, maxRaise);
      float       useDist   = probe.dist;
      float       hitFrac   = 1.0f;
      RE::NiPoint3 originPt{pos.x, pos.y, probeZ};
      RE::NiPoint3 airPt{pos.x + dirX * useDist, pos.y + dirY * useDist, probeZ};
      if (!CastClearRayUnlocked(world, originPt, airPt, actor, nullptr, hitFrac, /*ignoreAllActors=*/true)) {
        float clearDist = hitFrac * probe.dist;
        if (clearDist < 180.0f && maxRaise >= 30.0f) {
          probeZ   = eye.z + 34.0f;
          originPt = RE::NiPoint3{pos.x, pos.y, probeZ};
          airPt    = RE::NiPoint3{pos.x + dirX * probe.dist, pos.y + dirY * probe.dist, probeZ};
          hitFrac  = 1.0f;
          if (CastClearRayUnlocked(world, originPt, airPt, actor, nullptr, hitFrac, /*ignoreAllActors=*/true)) {
            clearDist = probe.dist;
          } else {
            clearDist = hitFrac * probe.dist;
          }
        }
        if (clearDist < 180.0f) {
          continue;
        }
        useDist = (hitFrac >= 0.999f) ? probe.dist : (clearDist * 0.85f);
      }

      const float probeX  = pos.x + dirX * useDist;
      const float probeY  = pos.y + dirY * useDist;
      float       groundZ = 0.0f;
      if (!SampleGroundZUnlocked(
            world,
            probeX,
            probeY,
            probeZ,
            10.0f,
            maxDrop + height + 80.0f,
            maxDrop + height + 140.0f,
            groundZ,
            actor)) {
        continue;
      }

      const float drop = pos.z - groundZ;
      if (!std::isfinite(drop) || drop < 130.0f) {
        continue;
      }

      // Filter out gradual stairs and gentle hills: require a steep drop or an abrupt ledge relative to near ground.
      bool isSteepLedge = (drop / std::max(useDist, 1.0f)) >= 0.58f;
      if (!isSteepLedge) {
        const float nearDist = std::min(160.0f, useDist * 0.35f);
        float       nearZ    = 0.0f;
        if (SampleGroundZUnlocked(
              world,
              pos.x + dirX * nearDist,
              pos.y + dirY * nearDist,
              probeZ,
              10.0f,
              maxDrop + height + 80.0f,
              maxDrop + height + 140.0f,
              nearZ,
              actor)) {
          const float nearDrop = pos.z - nearZ;
          isSteepLedge =
            (nearDrop >= 115.0f) ||
            (nearDrop < 25.0f && ((drop - nearDrop) / std::max(useDist - nearDist, 1.0f)) >= 0.62f);
        }
      }
      if (!isSteepLedge) {
        continue;
      }

      const RE::NiPoint3 targetChest{probeX, probeY, groundZ + 72.0f};
      float              losFrac = 1.0f;
      bool               hasSight =
        CastClearRayUnlocked(world, eye, targetChest, actor, nullptr, losFrac, /*ignoreAllActors=*/true);
      if (!hasSight) {
        // Lean-over vantage ahead of guard's own parapet floor so standing slightly back from a wall edge still detects drops.
        const float        leanDist = std::min(115.0f, useDist * 0.30f);
        const RE::NiPoint3 leanPt{pos.x + dirX * leanDist, pos.y + dirY * leanDist, probeZ};
        float              leanFrac1 = 1.0f;
        float              leanFrac2 = 1.0f;
        hasSight =
          CastClearRayUnlocked(world, eye, leanPt, actor, nullptr, leanFrac1, /*ignoreAllActors=*/true) &&
          CastClearRayUnlocked(world, leanPt, targetChest, actor, nullptr, leanFrac2, /*ignoreAllActors=*/true);
      }
      if (hasSight) {
        bestDrop = std::max(bestDrop, std::min(drop, maxDrop));
      }
    }

    return bestDrop;
  }
}  // namespace SITD::Engine::HavokRayQueries
