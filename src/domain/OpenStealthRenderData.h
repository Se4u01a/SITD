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
    bool  isReflexSpotter{false};
    float overlookDrop{0.0f};
    bool  isRanged{false};
  };

  enum class StealthWeaponProfile : std::uint8_t
  {
    None   = 0,
    Dagger = 1,
    Sword  = 2
  };

  struct AmbushTargetMarker
  {
    bool                 valid{false};
    bool                 hasEnoughPoints{true};
    StealthWeaponProfile actionProfile{StealthWeaponProfile::Dagger};
    std::uint32_t        actorFormId{0};
    Vec3                 worldPos{};
    float                distance{0.0f};
    float                chargeProgress{0.0f};  // [0.0..1.0] Auto-Focus or hold-X blink charge ring around the diamond
    bool                 focusReady{false};
    bool                 focusJustReady{false};
  };

  struct NightBladeState
  {
    bool          active{false};
    float         remainingSeconds{0.0f};
    float         maxDuration{5.0f};
    float         attackSpeedBonus{0.20f};
    std::uint32_t killsDuringWindow{0u};
    std::uint32_t vanishKillsRequired{2u};
  };

  struct NightBladeSlashVisual
  {
    Vec3          origin{};
    float         yawRad{0.0f};
    float         rangeUnits{245.0f};
    float         fullAngleDeg{115.0f};
    float         progress{0.0f};  // [0.0..1.0]
    bool          leftHand{false};
    std::uint32_t variant{0u};
  };

  struct ShadowPointsState
  {
    bool  enabled{true};
    bool  isInCombat{false};
    bool  isDraining{false};
    bool  isRegenerating{false};
    bool  freeShroudReady{false};
    float freeShroudRemaining{0.0f};
    float         currentPoints{100.0f};
    float         maxPoints{100.0f};
    std::uint32_t shardCount{5u};
    float gainFlash{0.0f};
    float spendFlash{0.0f};
    float insufficientFlash{0.0f};
  };

  struct TurnSlowMarkVisual
  {
    std::uint32_t actorFormId{0};
    Vec3          worldPos{};
    float         remainingSeconds{0.0f};
    float         maxDuration{0.0f};
  };

  enum class DarkMistTier : std::uint8_t
  {
    Weak   = 0,
    Strong = 1
  };

  struct DarkMistCloudVisual
  {
    Vec3         center{};
    float        radius{300.0f};
    float        remainingSeconds{0.0f};
    float        maxDuration{6.0f};
    DarkMistTier tier{DarkMistTier::Strong};
  };

  enum class DarkMistCastRejectReason : std::uint8_t
  {
    None                     = 0,
    OnCooldown               = 1,
    InsufficientShadowPoints = 2
  };

  enum class DetectionEyeState : std::uint8_t
  {
    Hidden    = 0,
    LostSight = 1,
    Detected  = 2
  };

  struct DetectionEyeSnapshot
  {
    DetectionEyeState state{DetectionEyeState::Hidden};
    float             openness{0.0f};      // [0.0..1.0] 0=closed, 0.5=half-open, 1.0=wide open
    float             blockedFlash{0.0f};  // [0.0..1.0] red flash on rejected Shroud entry
    bool              canEnterShroud{true};
    std::uint32_t     seeingEnemyCount{0u};
    std::uint32_t     searchingEnemyCount{0u};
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
    float                           directionalDashCooldownRemaining{0.0f};
    bool                            isDirectionalDashing{false};
    bool                            reflexActive{false};
    float                           reflexRemaining{0.0f};
    float                           reflexMaxDuration{0.0f};
    float                           reflexCooldownRemaining{0.0f};
    std::uint32_t                   reflexSpotterFormId{0u};
    Vec3                            reflexSpotterWorldPos{};
    Vec3                            playerPosition{};
    float                           playerYawRad{0.0f};
    AmbushTargetMarker                 ambushMarker{};
    ShadowPointsState                  shadowPoints{};
    DetectionEyeSnapshot               detectionEye{};
    NightBladeState                    nightBlade{};
    std::vector<NightBladeSlashVisual> nightBladeSlashes{};
    std::vector<EnemyRenderTrack>      enemies{};
    std::vector<TurnSlowMarkVisual> markedEnemies{};
    std::vector<DarkMistCloudVisual> darkMistClouds{};
    float                            darkMistHoldProgress{0.0f};      // [0.0..1.0] hold-X manual Dark Mist charge ring
    float                            shroudCancelHoldProgress{0.0f};  // [0.0..1.0] hold-X voluntary Shroud exit ring
    float                            darkMistCastCooldownRemaining{0.0f};
    float                            darkMistCastCooldownMax{0.0f};
    DarkMistCastRejectReason         darkMistCastRejectReason{DarkMistCastRejectReason::None};
  };
}  // namespace SITD::Domain
