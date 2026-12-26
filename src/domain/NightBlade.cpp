#include "domain/NightBlade.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SITD::Domain
{
  namespace
  {
    constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;

    bool IsFiniteVec(Vec3 v) noexcept
    {
      return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }
  }  // namespace

  float ComputeNightBladeStepRangeUnits(const OpenStealthConfig& config) noexcept
  {
    const float meters = std::isfinite(config.nightBladeStepRangeMeters)
                           ? std::clamp(config.nightBladeStepRangeMeters, 2.0f, 30.0f)
                           : 12.0f;
    return meters * kSkyrimUnitsPerMeter;
  }

  float ComputeNightBladeCleaveRangeUnits(const OpenStealthConfig& config) noexcept
  {
    const float meters = std::isfinite(config.nightBladeCleaveRangeMeters)
                           ? std::clamp(config.nightBladeCleaveRangeMeters, 1.5f, 8.0f)
                           : 3.5f;
    return meters * kSkyrimUnitsPerMeter;
  }

  bool IsTargetInNightBladeArc(
    Vec3  playerPos,
    float playerYawRad,
    Vec3  targetPos,
    float rangeUnits,
    float fullAngleDeg,
    float maxVerticalDiff) noexcept
  {
    if (!IsFiniteVec(playerPos) || !IsFiniteVec(targetPos) || !std::isfinite(playerYawRad) ||
        !std::isfinite(rangeUnits) || rangeUnits <= 0.0f || !std::isfinite(fullAngleDeg) ||
        !std::isfinite(maxVerticalDiff) || maxVerticalDiff < 0.0f) {
      return false;
    }

    const float dz = targetPos.z - playerPos.z;
    if (std::fabs(dz) > maxVerticalDiff) {
      return false;
    }

    const float dx     = targetPos.x - playerPos.x;
    const float dy     = targetPos.y - playerPos.y;
    const float dist2D = std::hypot(dx, dy);
    if (!std::isfinite(dist2D) || dist2D > rangeUnits) {
      return false;
    }

    const float fwdX = std::sin(playerYawRad);
    const float fwdY = std::cos(playerYawRad);
    const float dot  = dx * fwdX + dy * fwdY;

    // Slight overlap tolerance so enemies colliding almost directly in front/inside player still register cleanly.
    if (dist2D < 35.0f) {
      return dot >= -0.25f * dist2D;
    }

    const float halfRad = std::clamp(fullAngleDeg, 10.0f, 360.0f) * 0.5f * kDegToRad;
    return (dot / dist2D) >= std::cos(halfRad);
  }

  ShadowDashPlan ComputeNightBladeStepPlan(
    Vec3                     playerPos,
    Vec3                     targetPos,
    float                    targetFacingYawRad,
    bool                     hasLOS,
    const OpenStealthConfig& config) noexcept
  {
    ShadowDashPlan plan{};
    plan.preferBehind         = false;
    plan.effectiveMaxDistance = ComputeNightBladeStepRangeUnits(config);

    if (!config.enableSwordNightBlade || !hasLOS || !IsFiniteVec(playerPos) || !IsFiniteVec(targetPos) ||
        !std::isfinite(targetFacingYawRad)) {
      return plan;
    }

    const float dist3D = Distance3D(playerPos, targetPos);
    if (!std::isfinite(dist3D) || dist3D > plan.effectiveMaxDistance) {
      return plan;
    }

    const float stopOffset = std::clamp(config.nightBladeStepStopOffset, 50.0f, 180.0f);
    plan.shouldDash        = true;

    const float dx     = playerPos.x - targetPos.x;
    const float dy     = playerPos.y - targetPos.y;
    const float dist2D = std::hypot(dx, dy);

    if (dist2D <= stopOffset + 25.0f) {
      plan.primaryDestination = playerPos;
    } else {
      const float invD        = 1.0f / dist2D;
      plan.primaryDestination = Vec3{
        targetPos.x + dx * invD * stopOffset,
        targetPos.y + dy * invD * stopOffset,
        targetPos.z,
      };
    }

    const float fX           = std::sin(targetFacingYawRad);
    const float fY           = std::cos(targetFacingYawRad);
    plan.fallbackDestination = Vec3{
      targetPos.x + fX * stopOffset,
      targetPos.y + fY * stopOffset,
      targetPos.z,
    };
    plan.facingYawToTargetRad = ComputeHeadingYaw(plan.primaryDestination, targetPos);
    return plan;
  }
}  // namespace SITD::Domain
