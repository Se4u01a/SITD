#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthRenderData.h"

namespace SITD::Domain
{
  enum class VisionZone : std::uint8_t
  {
    Outside    = 0,
    Main       = 1,
    Peripheral = 2
  };

  struct LightMultipliers
  {
    float normalizedLight{0.5f};
    float radiusMult{1.0f};
    float fillSpeedMult{1.0f};
  };

  struct DetectionRadiusResult
  {
    float visualRadius{0.0f};
    float effectiveRadius{0.0f};
    bool  isHighLevel{false};
  };

  struct ShadowDashPlan
  {
    bool  shouldDash{false};
    bool  preferBehind{true};
    Vec3  primaryDestination{};
    Vec3  fallbackDestination{};
    float facingYawToTargetRad{0.0f};
    float effectiveMaxDistance{0.0f};
  };

  // Skyrim heading convention: yaw = 0 points North (+Y), yaw = +pi/2 points East (+X).
  // Forward XY vector = (sin(yaw), cos(yaw)).
  [[nodiscard]] float Distance2D(Vec3 a, Vec3 b) noexcept;
  [[nodiscard]] float Distance3D(Vec3 a, Vec3 b) noexcept;
  [[nodiscard]] float ComputeHeadingYaw(Vec3 from, Vec3 to) noexcept;
  [[nodiscard]] float WrapAnglePi(float angleRad) noexcept;

  [[nodiscard]] bool IsHighLevelEnemy(float enemyLevel, float playerSneak, const OpenStealthConfig& cfg) noexcept;
  [[nodiscard]] float ComputeEffectiveVerticalDown(
    float                    baseRadius,
    float                    overlookDrop,
    const OpenStealthConfig& cfg) noexcept;
  [[nodiscard]] float ComputeHighGroundDeadZoneRadius(
    float                    enemyZ,
    float                    targetZ,
    float                    overlookDrop,
    const OpenStealthConfig& cfg) noexcept;
  [[nodiscard]] float ComputeHighGroundExpandedRadius(
    float                    baseRadius,
    float                    enemyZ,
    float                    targetZ,
    float                    overlookDrop,
    const OpenStealthConfig& cfg) noexcept;
  [[nodiscard]] bool IsWithinVerticalRange(
    float                    enemyZ,
    float                    playerZ,
    float                    effectiveRadius,
    const OpenStealthConfig& cfg,
    float                    overlookDrop = 0.0f) noexcept;
  [[nodiscard]] bool IsPlayerBehindEnemy(Vec3 enemyPos, float enemyYawRad, Vec3 playerPos) noexcept;
  [[nodiscard]] VisionZone ClassifyVisionZone(
    Vec3                     enemyPos,
    float                    enemyYawRad,
    Vec3                     playerPos,
    const OpenStealthConfig& cfg) noexcept;

  [[nodiscard]] LightMultipliers ComputeLightMultipliers(
    float                    smoothedLightLevel,
    const OpenStealthConfig& cfg) noexcept;

  [[nodiscard]] DetectionRadiusResult ComputeDetectionRadius(
    float                    playerSneak,
    float                    enemyLevel,
    bool                     isBehindEnemy,
    bool                     isHighAlert,
    const OpenStealthConfig& cfg,
    float                    lightRadiusMult = 1.0f,
    bool                     isRanged        = false) noexcept;

  [[nodiscard]] DetectionRadiusResult ComputeVisionDetectionRadius(
    float                    playerSneak,
    float                    enemyLevel,
    VisionZone               zone,
    bool                     isHighAlert,
    const OpenStealthConfig& cfg,
    float                    lightRadiusMult = 1.0f,
    bool                     isRanged        = false) noexcept;

  [[nodiscard]] float ComputeConeFillRate(
    float                    playerSneak,
    float                    distance,
    float                    effectiveRadius,
    bool                     isBehindEnemy,
    bool                     isHighAlert,
    const OpenStealthConfig& cfg,
    float                    lightFillMult = 1.0f) noexcept;

  [[nodiscard]] float ComputeVisionConeFillRate(
    float                    playerSneak,
    float                    distance,
    float                    effectiveRadius,
    VisionZone               zone,
    bool                     isHighAlert,
    const OpenStealthConfig& cfg,
    float                    lightFillMult = 1.0f) noexcept;

  inline constexpr float kSkyrimUnitsPerMeter = 70.0f;

  [[nodiscard]] float ComputeEffectiveShadowDashRange(float playerSneak, const OpenStealthConfig& cfg) noexcept;
  [[nodiscard]] float ComputeMaxCrosshairQueryDistance(const OpenStealthConfig& cfg, float playerSneak = -1.0f) noexcept;

  [[nodiscard]] ShadowDashPlan ComputeShadowDashPlan(
    Vec3                     playerPos,
    Vec3                     targetPos,
    float                    targetYawRad,
    bool                     hasLOS,
    const OpenStealthConfig& cfg,
    float                    targetVisualRadius = 0.0f,
    float                    playerSneak        = 0.0f) noexcept;
}  // namespace SITD::Domain
