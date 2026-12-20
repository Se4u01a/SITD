#include "PCH.h"
#include "engine/ShadowDash.h"

#include "domain/DetectionFormula.h"

#include <algorithm>
#include <cmath>

namespace SITD::Engine
{
  namespace
  {
    bool HasClearSegment(
      RE::bhkWorld*       world,
      const RE::NiPoint3& fromWorld,
      const RE::NiPoint3& toWorld,
      RE::Actor*          ignoreA,
      RE::Actor*          ignoreB)
    {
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
      return false;
    }

    bool SampleGroundForDash(
      RE::bhkWorld* world,
      float         x,
      float         y,
      float         refZ,
      float&        outZ)
    {
      if (!world) {
        outZ = refZ;
        return true;
      }

      const float worldScale = RE::bhkWorld::GetWorldScale();
      const float fromZ      = refZ + 70.0f;
      const float toZ        = refZ - 90.0f;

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
      if (!std::isfinite(hitZ) || std::fabs(hitZ - refZ) > 75.0f) {
        return false;
      }

      outZ = hitZ + 2.0f;
      return true;
    }

    bool ProbeSafeDestination(
      RE::bhkWorld*       world,
      const RE::NiPoint3& playerPos,
      const RE::NiPoint3& targetPos,
      const Domain::Vec3& candidate,
      RE::Actor*          player,
      RE::Actor*          target,
      RE::NiPoint3&       outPos)
    {
      if (!std::isfinite(candidate.x) || !std::isfinite(candidate.y) || !std::isfinite(candidate.z)) {
        return false;
      }

      // 1. Check horizontal clearance from target center to candidate at waist & chest height (avoids clipping behind walls).
      const RE::NiPoint3 targetWaist{targetPos.x, targetPos.y, targetPos.z + 45.0f};
      const RE::NiPoint3 candWaist{candidate.x, candidate.y, targetPos.z + 45.0f};
      if (!HasClearSegment(world, targetWaist, candWaist, player, target)) {
        return false;
      }

      const RE::NiPoint3 targetChest{targetPos.x, targetPos.y, targetPos.z + 90.0f};
      const RE::NiPoint3 candChest{candidate.x, candidate.y, targetPos.z + 90.0f};
      if (!HasClearSegment(world, targetChest, candChest, player, target)) {
        return false;
      }

      // 2. Check path from player to candidate at torso height (prevents dashing through closed doors/walls).
      const RE::NiPoint3 playerChest{playerPos.x, playerPos.y, playerPos.z + 70.0f};
      if (!HasClearSegment(world, playerChest, candChest, player, target)) {
        return false;
      }

      // 3. Snap to valid walkable ground within reasonable elevation delta of target.
      float groundZ = targetPos.z;
      if (!SampleGroundForDash(world, candidate.x, candidate.y, targetPos.z, groundZ)) {
        return false;
      }

      // 4. Verify vertical headroom so player does not embed inside low ceilings/props.
      const RE::NiPoint3 lowPt{candidate.x, candidate.y, groundZ + 25.0f};
      const RE::NiPoint3 highPt{candidate.x, candidate.y, groundZ + 120.0f};
      if (!HasClearSegment(world, lowPt, highPt, player, target)) {
        return false;
      }

      outPos = RE::NiPoint3{candidate.x, candidate.y, groundZ};
      return true;
    }
  }  // namespace

  bool ShadowDash::Execute(
    RE::PlayerCharacter*             player,
    const Domain::Command&           cmd,
    const Domain::OpenStealthConfig& config)
  {
    if (!config.enableShadowDash || !player || player->IsDead() || cmd.dashTargetFormId == 0u || !cmd.dashPlan.shouldDash) {
      return false;
    }

    auto* target = RE::TESForm::LookupByID<RE::Actor>(cmd.dashTargetFormId);
    if (!target || target == player || target->IsDead() || target->IsDisabled() || !target->Is3DLoaded()) {
      return false;
    }

    auto* playerCell = player->GetParentCell();
    auto* targetCell = target->GetParentCell();
    if (!playerCell || !targetCell) {
      return false;
    }
    if (playerCell->IsInteriorCell() && playerCell != targetCell) {
      return false;
    }
    if (!playerCell->IsInteriorCell() && player->GetWorldspace() != target->GetWorldspace()) {
      return false;
    }

    const RE::NiPoint3 playerPos = player->GetPosition();
    const RE::NiPoint3 targetPos = target->GetPosition();
    const float        liveDist  = playerPos.GetDistance(targetPos);
    if (!std::isfinite(liveDist) || liveDist > config.shadowDashMaxDistance * 1.15f ||
        liveDist <= config.shadowDashStopOffset * 0.85f) {
      return false;
    }

    // Shift planned destinations by any motion of the target between attackStart and task execution.
    const float shiftX = targetPos.x - cmd.dashTargetPosition.x;
    const float shiftY = targetPos.y - cmd.dashTargetPosition.y;
    const float shiftZ = targetPos.z - cmd.dashTargetPosition.z;

    const Domain::Vec3 primary{
      cmd.dashPlan.primaryDestination.x + shiftX,
      cmd.dashPlan.primaryDestination.y + shiftY,
      cmd.dashPlan.primaryDestination.z + shiftZ,
    };
    const Domain::Vec3 fallback{
      cmd.dashPlan.fallbackDestination.x + shiftX,
      cmd.dashPlan.fallbackDestination.y + shiftY,
      cmd.dashPlan.fallbackDestination.z + shiftZ,
    };

    RE::bhkWorld* world = playerCell->GetbhkWorld();

    RE::NiPoint3 dest{};
    bool         usedPrimary = false;
    bool         foundSafe   = ProbeSafeDestination(world, playerPos, targetPos, primary, player, target, dest);
    if (foundSafe) {
      usedPrimary = true;
    } else {
      foundSafe = ProbeSafeDestination(world, playerPos, targetPos, fallback, player, target, dest);
    }

    if (!foundSafe) {
      logger::debug(
        "ShadowDash skipped: neither primary nor fallback destination was clear around '{}' (0x{:08X})",
        target->GetName(),
        target->GetFormID());
      return false;
    }

    const Domain::Vec3 destVec{dest.x, dest.y, dest.z};
    const Domain::Vec3 targetVec{targetPos.x, targetPos.y, targetPos.z};
    const float        facingYaw = Domain::ComputeHeadingYaw(destVec, targetVec);

    player->SetPosition(dest, true);
    player->SetAngle(RE::NiPoint3{player->GetAngleX(), 0.0f, facingYaw});

    if (auto* cam = RE::PlayerCamera::GetSingleton(); cam && cam->IsInThirdPerson()) {
      if (auto* tps = static_cast<RE::ThirdPersonState*>(cam->currentState.get()); tps && !tps->freeRotationEnabled) {
        tps->freeRotation.x = 0.0f;
      }
      cam->UpdateYaw();
    }

    logger::info(
      "ShadowDash executed toward '{}' (0x{:08X}): dist={:.0f}, usedPrimary={}, preferBehind={}",
      target->GetName(),
      target->GetFormID(),
      liveDist,
      usedPrimary,
      cmd.dashPlan.preferBehind);
    return true;
  }
}  // namespace SITD::Engine
