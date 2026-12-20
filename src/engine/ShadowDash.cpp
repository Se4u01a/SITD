#include "PCH.h"
#include "engine/ShadowDash.h"

#include "domain/DetectionFormula.h"
#include "engine/PhantomVisualAdapter.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SITD::Engine
{
  namespace
  {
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

      const RE::NiPoint3 playerChest{playerPos.x, playerPos.y, playerPos.z + 70.0f};
      if (!HasClearSegment(world, playerChest, candChest, player, target)) {
        return false;
      }

      float groundZ = targetPos.z;
      if (!SampleGroundForDash(world, candidate.x, candidate.y, targetPos.z, groundZ)) {
        return false;
      }

      const RE::NiPoint3 lowPt{candidate.x, candidate.y, groundZ + 25.0f};
      const RE::NiPoint3 highPt{candidate.x, candidate.y, groundZ + 120.0f};
      if (!HasClearSegment(world, lowPt, highPt, player, target)) {
        return false;
      }

      outPos = RE::NiPoint3{candidate.x, candidate.y, groundZ};
      return true;
    }

    void ApplyPlayerYawAndCamera(RE::PlayerCharacter* player, float yawRad)
    {
      player->SetAngle(RE::NiPoint3{player->GetAngleX(), 0.0f, yawRad});
      if (auto* cam = RE::PlayerCamera::GetSingleton(); cam && cam->IsInThirdPerson()) {
        if (auto* tps = static_cast<RE::ThirdPersonState*>(cam->currentState.get()); tps && !tps->freeRotationEnabled) {
          tps->freeRotation.x = 0.0f;
        }
        cam->UpdateYaw();
      }
    }
  }  // namespace

  void ShadowDash::Reset() noexcept
  {
    active_           = false;
    targetFormId_     = 0u;
    startPos_         = {};
    prevPos_          = {};
    offsetFromTarget_ = {};
    flankVec_         = {};
    elapsed_          = 0.0f;
    duration_         = 0.16f;
    trailTimer_       = 0.0f;
  }

  bool ShadowDash::Start(
    RE::PlayerCharacter*             player,
    const Domain::Command&           cmd,
    const Domain::OpenStealthConfig& config,
    PhantomVisualAdapter*            phantom)
  {
    Reset();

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
    const float        maxDist   = std::max(config.shadowDashMaxDistance, cmd.dashPlan.effectiveMaxDistance);
    if (!std::isfinite(liveDist) || liveDist > maxDist * 1.15f || liveDist <= config.shadowDashStopOffset * 0.85f) {
      return false;
    }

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

    const float dashDist = playerPos.GetDistance(dest);
    const float safeSpd  = std::max(400.0f, config.shadowDashSpeed);

    // Optional smooth flank arc when sweeping behind a target so the player glides around their side.
    RE::NiPoint3 flank{};
    if (usedPrimary && cmd.dashPlan.preferBehind && dashDist > 80.0f) {
      const float dx    = dest.x - playerPos.x;
      const float dy    = dest.y - playerPos.y;
      const float len2D = std::sqrt(dx * dx + dy * dy);
      if (len2D > 1e-3f) {
        const float arcMag = std::min(46.0f, dashDist * 0.16f);
        const float sideX  = (-dy / len2D) * arcMag;
        const float sideY  = (dx / len2D) * arcMag;

        const RE::NiPoint3 midBase{
          (playerPos.x + dest.x) * 0.5f,
          (playerPos.y + dest.y) * 0.5f,
          (playerPos.z + dest.z) * 0.5f + 65.0f,
        };
        const RE::NiPoint3 startChest{playerPos.x, playerPos.y, playerPos.z + 65.0f};
        const RE::NiPoint3 endChest{dest.x, dest.y, dest.z + 65.0f};

        const RE::NiPoint3 midPosA{midBase.x + sideX, midBase.y + sideY, midBase.z};
        const RE::NiPoint3 midPosB{midBase.x - sideX, midBase.y - sideY, midBase.z};
        if (HasClearSegment(world, startChest, midPosA, player, target) &&
            HasClearSegment(world, midPosA, endChest, player, target)) {
          flank = RE::NiPoint3{sideX, sideY, 0.0f};
        } else if (
          HasClearSegment(world, startChest, midPosB, player, target) &&
          HasClearSegment(world, midPosB, endChest, player, target)) {
          flank = RE::NiPoint3{-sideX, -sideY, 0.0f};
        }
      }
    }

    active_           = true;
    targetFormId_     = cmd.dashTargetFormId;
    startPos_         = playerPos;
    prevPos_          = playerPos;
    offsetFromTarget_ = RE::NiPoint3{dest.x - targetPos.x, dest.y - targetPos.y, dest.z - targetPos.z};
    flankVec_         = flank;
    elapsed_          = 0.0f;
    duration_         = std::clamp(dashDist / safeSpd, 0.09f, 0.34f);
    trailTimer_       = 0.0f;

    if (phantom) {
      phantom->SpawnDashAfterimage(player, 0.26f, config);
    }

    logger::info(
      "ShadowDash rush started toward '{}' (0x{:08X}): dist={:.0f}, duration={:.2f}s, usedPrimary={}, preferBehind={}",
      target->GetName(),
      target->GetFormID(),
      dashDist,
      duration_,
      usedPrimary,
      cmd.dashPlan.preferBehind);
    return true;
  }

  void ShadowDash::Tick(
    RE::PlayerCharacter*             player,
    float                            dt,
    const Domain::OpenStealthConfig& config,
    PhantomVisualAdapter*            phantom,
    bool                             isAmbushWindowOpen)
  {
    if (!active_ || !player || player->IsDead()) {
      if (active_) {
        Reset();
      }
      return;
    }

    if (!std::isfinite(dt) || dt <= 0.0f) {
      return;
    }

    auto* target = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
    if (!target || target->IsDead() || target->IsDisabled() || !target->Is3DLoaded()) {
      Reset();
      return;
    }

    auto* playerCell = player->GetParentCell();
    auto* targetCell = target->GetParentCell();
    if (!playerCell || !targetCell || (playerCell->IsInteriorCell() && playerCell != targetCell)) {
      Reset();
      return;
    }

    elapsed_ += dt;
    const float t     = std::clamp(elapsed_ / std::max(0.05f, duration_), 0.0f, 1.0f);
    const float inv   = 1.0f - t;
    // Cubic ease-out: explosive Whirlwind-Sprint burst into crisp arrival at strike range.
    const float eased = 1.0f - (inv * inv * inv);
    const float arc   = std::sin(std::numbers::pi_v<float> * eased);

    const RE::NiPoint3 targetPos = target->GetPosition();
    const RE::NiPoint3 endPos{
      targetPos.x + offsetFromTarget_.x,
      targetPos.y + offsetFromTarget_.y,
      targetPos.z + offsetFromTarget_.z,
    };

    float desX = startPos_.x + (endPos.x - startPos_.x) * eased + flankVec_.x * arc;
    float desY = startPos_.y + (endPos.y - startPos_.y) * eased + flankVec_.y * arc;
    float desZ = startPos_.z + (endPos.z - startPos_.z) * eased;

    RE::bhkWorld* world       = playerCell->GetbhkWorld();
    bool          hitObstacle = false;
    float         hitFraction = 1.0f;
    const RE::NiPoint3 rayFrom{prevPos_.x, prevPos_.y, prevPos_.z + 65.0f};
    const RE::NiPoint3 rayTo{desX, desY, desZ + 65.0f};
    if (!CastClearRay(world, rayFrom, rayTo, player, target, hitFraction)) {
      const float safeFrac = std::max(0.0f, hitFraction * 0.80f);
      desX                 = prevPos_.x + (desX - prevPos_.x) * safeFrac;
      desY                 = prevPos_.y + (desY - prevPos_.y) * safeFrac;
      hitObstacle          = true;
    }

    float snappedZ = desZ;
    if (SampleGroundForDash(world, desX, desY, desZ, snappedZ)) {
      desZ = snappedZ;
    }

    const RE::NiPoint3 stepPos{desX, desY, desZ};
    player->SetPosition(stepPos, true);

    const Domain::Vec3 stepVec{stepPos.x, stepPos.y, stepPos.z};
    const Domain::Vec3 targetVec{targetPos.x, targetPos.y, targetPos.z};
    const float        desiredYaw = Domain::ComputeHeadingYaw(stepVec, targetVec);

    const bool finished = (t >= 1.0f) || hitObstacle;
    float      newYaw   = desiredYaw;
    if (!finished) {
      const float curYaw   = player->GetAngleZ();
      const float deltaYaw = Domain::WrapAnglePi(desiredYaw - curYaw);
      newYaw               = curYaw + deltaYaw * std::min(1.0f, dt * 20.0f + t * 0.45f);
    }
    ApplyPlayerYawAndCamera(player, newYaw);

    prevPos_ = stepPos;

    trailTimer_ += dt;
    if (phantom && !finished && t < 0.85f && trailTimer_ >= 0.045f) {
      trailTimer_ = 0.0f;
      phantom->SpawnDashAfterimage(player, 0.24f, config);
    }

    if (finished) {
      Reset();
      // If the initial dagger swing already completed during a long dash and Ambush is still ready,
      // trigger an immediate follow-through dagger strike on arrival.
      if (isAmbushWindowOpen) {
        if (const auto* state = player->AsActorState()) {
          const auto atkState = state->GetAttackState();
          if (atkState == RE::ATTACK_STATE_ENUM::kNone || atkState == RE::ATTACK_STATE_ENUM::kFollowThrough) {
            (void)player->NotifyAnimationGraph("attackStart");
          }
        }
      }
    }
  }
}  // namespace SITD::Engine
