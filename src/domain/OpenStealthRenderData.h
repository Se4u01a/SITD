#pragma once

#include <cstdint>
#include <vector>

namespace SITD::Domain
{
  struct Vec3
  {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
  };

  struct EnemyRenderTrack
  {
    std::uint32_t actorFormId{0};
    Vec3          position{};
    float         facingYawRad{0.0f};
    // Always drawn as a smooth circle using front-facing radius so circling behind an enemy never snaps the visual.
    float visualRadius{0.0f};
    // Logical detection radius (scaled by BackRadiusMult when the player is behind the enemy).
    float effectiveRadius{0.0f};
    float coneProgress{0.0f};  // [0.0..1.0]
    float coneYawRad{0.0f};    // Skyrim heading yaw (0 = +Y North, +pi/2 = +X East)
    float coneHalfAngleDeg{22.0f};
    bool  hasLOS{false};
    bool  isHighAlert{false};
    bool  isHighLevel{false};
    bool  isHostileOrInCombat{false};
    bool  isInCombat{false};
    bool  isBehindEnemy{false};
  };

  struct AmbushTargetMarker
  {
    bool          valid{false};
    std::uint32_t actorFormId{0};
    Vec3          worldPos{};
    float         distance{0.0f};
    float         chargeProgress{0.0f};  // [0.0..1.0] hold-X blink charge ring around the diamond
  };

  struct LightZoneRenderData
  {
    Vec3  position{};
    float radius{0.0f};
    float intensity{0.0f};
    bool  hasLOS{true};
    bool  playerInside{false};
  };

  struct TurnSlowMarkVisual
  {
    std::uint32_t actorFormId{0};
    Vec3          worldPos{};
    float         remainingSeconds{0.0f};
    float         maxDuration{0.0f};
  };

  struct OpenStealthRenderFrame
  {
    bool                            isActive{false};
    bool                            isUnlimited{false};
    float                           remainingDuration{0.0f};
    float                           maxDuration{0.0f};
    float                           remainingCooldown{0.0f};
    float                           maxCooldown{0.0f};
    float                           maxThreatProgress{0.0f};  // [0.0..1.0]
    float                           lightExposureProgress{0.0f};  // [0.0..1.0]
    Vec3                            playerPosition{};
    float                           playerYawRad{0.0f};
    AmbushTargetMarker              ambushMarker{};
    std::vector<EnemyRenderTrack>   enemies{};
    std::vector<LightZoneRenderData> lightZones{};
    std::vector<TurnSlowMarkVisual> markedEnemies{};
  };
}  // namespace SITD::Domain
