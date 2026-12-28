#include "domain/DetectionFormula.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SITD::Domain
{
  namespace
  {
    constexpr float kEpsilonSq = 1e-6f;
  }

  float Distance2D(Vec3 a, Vec3 b) noexcept
  {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    return std::sqrt(dx * dx + dy * dy);
  }

  float Distance3D(Vec3 a, Vec3 b) noexcept
  {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float dz = b.z - a.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
  }

  float ComputeHeadingYaw(Vec3 from, Vec3 to) noexcept
  {
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    if ((dx * dx + dy * dy) < kEpsilonSq) {
      return 0.0f;
    }
    return std::atan2(dx, dy);
  }

  float WrapAnglePi(float angleRad) noexcept
  {
    constexpr float kPi    = std::numbers::pi_v<float>;
    constexpr float kTwoPi = 2.0f * kPi;
    float           a      = std::fmod(angleRad + kPi, kTwoPi);
    if (a < 0.0f) {
      a += kTwoPi;
    }
    return a - kPi;
  }

  bool IsHighLevelEnemy(float enemyLevel, float playerSneak, const OpenStealthConfig& cfg) noexcept
  {
    const float safeLevel = std::isfinite(enemyLevel) ? std::max(0.0f, enemyLevel) : 0.0f;
    const float safeSneak = std::isfinite(playerSneak) ? std::max(0.0f, playerSneak) : 0.0f;
    return safeLevel >= (safeSneak + cfg.highLevelThreshold);
  }

  float ComputeEffectiveVerticalDown(
    float                    baseRadius,
    float                    overlookDrop,
    const OpenStealthConfig& cfg) noexcept
  {
    const float baseDown = baseRadius * std::max(0.0f, cfg.verticalDownRatio);
    if (!cfg.enableHighGroundVision || !std::isfinite(overlookDrop) || overlookDrop <= 1.0f) {
      return baseDown;
    }
    const float clampedDrop = std::min(overlookDrop, std::max(0.0f, cfg.highGroundMaxDrop));
    return std::max(baseDown, clampedDrop + 65.0f);
  }

  float ComputeHighGroundDeadZoneRadius(
    float                    enemyZ,
    float                    targetZ,
    float                    overlookDrop,
    const OpenStealthConfig& cfg) noexcept
  {
    if (!cfg.enableHighGroundVision || cfg.highGroundDeadZoneSlope <= 0.0f ||
        !std::isfinite(overlookDrop) || overlookDrop <= 1.0f ||
        !std::isfinite(enemyZ) || !std::isfinite(targetZ)) {
      return 0.0f;
    }
    const float drop = std::min(
      std::max(0.0f, enemyZ - targetZ),
      std::min(overlookDrop, std::max(0.0f, cfg.highGroundMaxDrop)));
    return std::max(0.0f, drop - 120.0f) * cfg.highGroundDeadZoneSlope;
  }

  float ComputeHighGroundExpandedRadius(
    float                    baseRadius,
    float                    enemyZ,
    float                    targetZ,
    float                    overlookDrop,
    const OpenStealthConfig& cfg) noexcept
  {
    if (!cfg.enableHighGroundVision || !std::isfinite(baseRadius) || baseRadius <= 0.0f ||
        !std::isfinite(overlookDrop) || overlookDrop <= 1.0f ||
        !std::isfinite(enemyZ) || !std::isfinite(targetZ)) {
      return std::max(0.0f, baseRadius);
    }
    const float drop = std::min(
      std::max(0.0f, enemyZ - targetZ),
      std::min(overlookDrop, std::max(0.0f, cfg.highGroundMaxDrop)));
    const float bonus = std::max(0.0f, drop - 90.0f) * std::max(0.0f, cfg.highGroundRangePerDrop);
    const float cap   = baseRadius * std::max(1.0f, cfg.highGroundMaxRangeMult);
    return std::min(baseRadius + bonus, cap);
  }

  bool IsWithinVerticalRange(
    float                    enemyZ,
    float                    playerZ,
    float                    effectiveRadius,
    const OpenStealthConfig& cfg,
    float                    overlookDrop) noexcept
  {
    if (!std::isfinite(enemyZ) || !std::isfinite(playerZ) || !std::isfinite(effectiveRadius) ||
        effectiveRadius <= 0.0f) {
      return false;
    }
    const float dz      = playerZ - enemyZ;
    const float maxUp   = effectiveRadius * std::max(0.0f, cfg.verticalUpRatio);
    const float maxDown = ComputeEffectiveVerticalDown(effectiveRadius, overlookDrop, cfg);
    return dz <= maxUp && dz >= -maxDown;
  }

  bool IsPlayerBehindEnemy(Vec3 enemyPos, float enemyYawRad, Vec3 playerPos) noexcept
  {
    const float dx     = playerPos.x - enemyPos.x;
    const float dy     = playerPos.y - enemyPos.y;
    const float lenSq  = dx * dx + dy * dy;
    if (lenSq < kEpsilonSq) {
      return false;
    }
    const float fwdX = std::sin(enemyYawRad);
    const float fwdY = std::cos(enemyYawRad);
    const float dot  = fwdX * dx + fwdY * dy;
    return dot < 0.0f;
  }

  VisionZone ClassifyVisionZone(
    Vec3                     enemyPos,
    float                    enemyYawRad,
    Vec3                     playerPos,
    const OpenStealthConfig& cfg) noexcept
  {
    if (Distance2D(enemyPos, playerPos) < 1e-3f) {
      return VisionZone::Main;
    }
    const float yawToPlayer = ComputeHeadingYaw(enemyPos, playerPos);
    const float absDeg      = std::fabs(WrapAnglePi(yawToPlayer - enemyYawRad)) * (180.0f / std::numbers::pi_v<float>);
    const float mainHalf    = std::clamp(cfg.mainVisionAngleDeg, 15.0f, 180.0f) * 0.5f;
    const float totalHalf   = std::min(180.0f, mainHalf + std::max(0.0f, cfg.peripheralAngleDeg));

    if (absDeg <= mainHalf) {
      return VisionZone::Main;
    }
    if (absDeg <= totalHalf) {
      return VisionZone::Peripheral;
    }
    return VisionZone::Outside;
  }

  LightMultipliers ComputeLightMultipliers(
    float                    smoothedLightLevel,
    const OpenStealthConfig& cfg) noexcept
  {
    if (!cfg.enableDynamicLighting || !std::isfinite(smoothedLightLevel) || smoothedLightLevel < 0.0f) {
      return LightMultipliers{};
    }
    const float span = std::max(1.0f, cfg.lightMaxLevel - cfg.lightMinLevel);
    const float t    = std::clamp((smoothedLightLevel - cfg.lightMinLevel) / span, 0.0f, 1.0f);
    return LightMultipliers{
      .normalizedLight = t,
      .radiusMult      = cfg.lightRadiusMinMult + (cfg.lightRadiusMaxMult - cfg.lightRadiusMinMult) * t,
      .fillSpeedMult   = cfg.lightFillMinMult + (cfg.lightFillMaxMult - cfg.lightFillMinMult) * t,
    };
  }

  DetectionRadiusResult ComputeDetectionRadius(
    float                    playerSneak,
    float                    enemyLevel,
    bool                     isBehindEnemy,
    bool                     isHighAlert,
    const OpenStealthConfig& cfg,
    float                    lightRadiusMult,
    bool                     isRanged) noexcept
  {
    const float safeSneak = std::isfinite(playerSneak) ? std::max(0.0f, playerSneak) : 0.0f;
    const float safeLevel = std::isfinite(enemyLevel) ? std::max(0.0f, enemyLevel) : 0.0f;
    const float safeLight = (std::isfinite(lightRadiusMult) && lightRadiusMult > 0.05f) ? lightRadiusMult : 1.0f;

    const float rawRadius     = cfg.baseRadius + (safeLevel * cfg.levelWeight) - (safeSneak * cfg.sneakWeight);
    const float clampedRadius = std::clamp(rawRadius, cfg.minRadius, cfg.maxRadius);

    const bool  isHighLevel = IsHighLevelEnemy(safeLevel, safeSneak, cfg);
    const float mHighLevel  = isHighLevel ? cfg.highLevelRadiusMult : 1.0f;
    const float mAlert      = isHighAlert ? cfg.highAlertRadiusMult : 1.0f;
    const float mRanged     = isRanged ? std::max(1.0f, cfg.rangedRadiusMult) : 1.0f;
    const float hardMax     = cfg.maxRadius * cfg.hardMaxMultiplier;
    const float minBound    = cfg.minRadius * std::min(1.0f, safeLight);
    const float maxBound    = hardMax * std::max(1.0f, safeLight);

    const float visualRadius    = std::clamp(clampedRadius * mHighLevel * mAlert * mRanged * safeLight, minBound, maxBound);
    const float mFacing         = isBehindEnemy ? cfg.backRadiusMult : 1.0f;
    const float effectiveRadius = std::clamp(visualRadius * mFacing, minBound, maxBound);

    return DetectionRadiusResult{
      .visualRadius    = visualRadius,
      .effectiveRadius = effectiveRadius,
      .isHighLevel     = isHighLevel,
    };
  }

  DetectionRadiusResult ComputeVisionDetectionRadius(
    float                    playerSneak,
    float                    enemyLevel,
    VisionZone               zone,
    bool                     isHighAlert,
    const OpenStealthConfig& cfg,
    float                    lightRadiusMult,
    bool                     isRanged) noexcept
  {
    auto        result    = ComputeDetectionRadius(playerSneak, enemyLevel, false, isHighAlert, cfg, lightRadiusMult, isRanged);
    const float safeLight = (std::isfinite(lightRadiusMult) && lightRadiusMult > 0.05f) ? lightRadiusMult : 1.0f;
    const float hardMax   = cfg.maxRadius * cfg.hardMaxMultiplier;
    const float minBound  = cfg.minRadius * std::min(1.0f, safeLight);
    const float maxBound  = hardMax * std::max(1.0f, safeLight);

    switch (zone) {
      case VisionZone::Main:
        result.effectiveRadius = result.visualRadius;
        break;
      case VisionZone::Peripheral:
        result.effectiveRadius = std::clamp(result.visualRadius * cfg.peripheralRadiusMult, minBound, maxBound);
        break;
      case VisionZone::Outside:
        result.effectiveRadius =
          cfg.visionConeOnly ? 0.0f : std::clamp(result.visualRadius * cfg.backRadiusMult, minBound, maxBound);
        break;
    }
    return result;
  }

  float ComputeConeFillRate(
    float                    playerSneak,
    float                    distance,
    float                    effectiveRadius,
    bool                     isBehindEnemy,
    bool                     isHighAlert,
    const OpenStealthConfig& cfg,
    float                    lightFillMult) noexcept
  {
    const float clampedSneak = std::isfinite(playerSneak) ? std::clamp(playerSneak, 0.0f, 100.0f) : 0.0f;
    const float sneakFactor  = std::clamp(1.0f - (clampedSneak / 100.0f) * cfg.sneakSlowdownFactor, 0.35f, 1.25f);

    float normDist = 0.0f;
    if (effectiveRadius > 1e-3f && std::isfinite(distance)) {
      normDist = std::clamp(distance / effectiveRadius, 0.0f, 1.0f);
    }
    const float proximityFactor = 1.0f + (1.0f - normDist) * (cfg.maxProximityMult - 1.0f);

    const float mAlertSpeed = isHighAlert ? cfg.highAlertSpeedMult : 1.0f;
    const float mBackSpeed  = isBehindEnemy ? cfg.backSpeedMult : 1.0f;
    const float safeFill    = (std::isfinite(lightFillMult) && lightFillMult > 0.0f) ? lightFillMult : 1.0f;

    return cfg.baseFillSpeed * mAlertSpeed * mBackSpeed * sneakFactor * proximityFactor * safeFill;
  }

  float ComputeVisionConeFillRate(
    float                    playerSneak,
    float                    distance,
    float                    effectiveRadius,
    VisionZone               zone,
    bool                     isHighAlert,
    const OpenStealthConfig& cfg,
    float                    lightFillMult) noexcept
  {
    if (zone == VisionZone::Outside && cfg.visionConeOnly) {
      return 0.0f;
    }

    const float clampedSneak = std::isfinite(playerSneak) ? std::clamp(playerSneak, 0.0f, 100.0f) : 0.0f;
    const float sneakFactor  = std::clamp(1.0f - (clampedSneak / 100.0f) * cfg.sneakSlowdownFactor, 0.35f, 1.25f);

    float normDist = 0.0f;
    if (effectiveRadius > 1e-3f && std::isfinite(distance)) {
      normDist = std::clamp(distance / effectiveRadius, 0.0f, 1.0f);
    }
    const float proximityFactor = 1.0f + (1.0f - normDist) * (cfg.maxProximityMult - 1.0f);

    const float mAlertSpeed = isHighAlert ? cfg.highAlertSpeedMult : 1.0f;
    float       mZoneSpeed  = 1.0f;
    if (zone == VisionZone::Peripheral) {
      mZoneSpeed = cfg.peripheralSpeedMult;
    } else if (zone == VisionZone::Outside) {
      mZoneSpeed = cfg.backSpeedMult;
    }
    const float safeFill = (std::isfinite(lightFillMult) && lightFillMult > 0.0f) ? lightFillMult : 1.0f;

    return cfg.baseFillSpeed * mAlertSpeed * mZoneSpeed * sneakFactor * proximityFactor * safeFill;
  }

  float ComputeEffectiveShadowDashRange(float playerSneak, const OpenStealthConfig& cfg) noexcept
  {
    if (!cfg.shadowBlinkScaleWithSneak) {
      return cfg.shadowDashMaxDistance;
    }
    const float safeSneak = std::isfinite(playerSneak) ? std::max(0.0f, playerSneak) : 0.0f;
    const float maxMeters = std::max(1.0f, cfg.shadowBlinkMaxRangeMeters);
    const float meters    = std::clamp(
      cfg.shadowBlinkBaseRangeMeters + safeSneak * cfg.shadowBlinkRangePerSneakMeters, 1.0f, maxMeters);
    return meters * kSkyrimUnitsPerMeter;
  }

  float ComputeMaxCrosshairQueryDistance(const OpenStealthConfig& cfg, float playerSneak) noexcept
  {
    const float maxCircleDash = (cfg.shadowDashCircleRatio > 0.0f)
                                  ? (cfg.maxRadius * cfg.hardMaxMultiplier * cfg.shadowDashCircleRatio)
                                  : 0.0f;
    float baseRange = cfg.shadowDashMaxDistance;
    if (playerSneak >= 0.0f) {
      baseRange = ComputeEffectiveShadowDashRange(playerSneak, cfg);
    } else if (cfg.shadowBlinkScaleWithSneak) {
      baseRange = std::max(1.0f, cfg.shadowBlinkMaxRangeMeters) * kSkyrimUnitsPerMeter;
    }
    return std::max(baseRange, maxCircleDash);
  }

  ShadowDashPlan ComputeShadowDashPlan(
    Vec3                     playerPos,
    Vec3                     targetPos,
    float                    targetYawRad,
    bool                     hasLOS,
    const OpenStealthConfig& cfg,
    float                    targetVisualRadius,
    float                    playerSneak) noexcept
  {
    ShadowDashPlan plan{};
    plan.preferBehind = cfg.shadowDashBehindTarget;

    const float circleRange = (std::isfinite(targetVisualRadius) && targetVisualRadius > 0.0f)
                                ? (targetVisualRadius * cfg.shadowDashCircleRatio)
                                : 0.0f;
    const float maxDashDist   = std::max(ComputeEffectiveShadowDashRange(playerSneak, cfg), circleRange);
    plan.effectiveMaxDistance = maxDashDist;

    if (!cfg.enableShadowDash || !hasLOS) {
      return plan;
    }

    const float dist = Distance3D(playerPos, targetPos);
    if (!std::isfinite(dist) || dist > maxDashDist || dist <= cfg.shadowDashStopOffset) {
      return plan;
    }

    const float fwdX = std::sin(targetYawRad);
    const float fwdY = std::cos(targetYawRad);

    // Position behind the target (opposite of target's forward vector).
    const Vec3 behindPos{
      .x = targetPos.x - fwdX * cfg.shadowDashStopOffset,
      .y = targetPos.y - fwdY * cfg.shadowDashStopOffset,
      .z = targetPos.z,
    };

    // Position on the approach side (between target and player at stopOffset from target).
    const float toPlayerX = playerPos.x - targetPos.x;
    const float toPlayerY = playerPos.y - targetPos.y;
    const float toLen2D   = std::sqrt(toPlayerX * toPlayerX + toPlayerY * toPlayerY);

    float approachDirX = fwdX;
    float approachDirY = fwdY;
    if (toLen2D > 1e-3f) {
      approachDirX = toPlayerX / toLen2D;
      approachDirY = toPlayerY / toLen2D;
    }

    const Vec3 frontPos{
      .x = targetPos.x + approachDirX * cfg.shadowDashStopOffset,
      .y = targetPos.y + approachDirY * cfg.shadowDashStopOffset,
      .z = targetPos.z,
    };

    plan.shouldDash           = true;
    plan.primaryDestination   = cfg.shadowDashBehindTarget ? behindPos : frontPos;
    plan.fallbackDestination  = cfg.shadowDashBehindTarget ? frontPos : behindPos;
    plan.facingYawToTargetRad = ComputeHeadingYaw(plan.primaryDestination, targetPos);
    return plan;
  }
}  // namespace SITD::Domain
