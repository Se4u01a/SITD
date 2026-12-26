#pragma once

#include "domain/DetectionFormula.h"
#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthRenderData.h"

namespace SITD::Domain
{
  [[nodiscard]] float ComputeNightBladeStepRangeUnits(const OpenStealthConfig& config) noexcept;
  [[nodiscard]] float ComputeNightBladeCleaveRangeUnits(const OpenStealthConfig& config) noexcept;

  // Checks if targetPos lies inside the horizontal angular sector (Skyrim heading yaw: 0=+Y North, +pi/2=+X East)
  // and vertical envelope of a NightBlade crescent cleave wave centered at playerPos.
  [[nodiscard]] bool IsTargetInNightBladeArc(
    Vec3  playerPos,
    float playerYawRad,
    Vec3  targetPos,
    float rangeUnits,
    float fullAngleDeg,
    float maxVerticalDiff = 110.0f) noexcept;

  // Computes a front-facing Shadow Step lunge destination in front of the target for Sword NightBlade entry.
  // Point-blank targets within (stopOffset + 25u) still return shouldDash=true staying near playerPos.
  [[nodiscard]] ShadowDashPlan ComputeNightBladeStepPlan(
    Vec3                     playerPos,
    Vec3                     targetPos,
    float                    targetFacingYawRad,
    bool                     hasLOS,
    const OpenStealthConfig& config) noexcept;
}  // namespace SITD::Domain
