#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace SITD::Domain
{
  struct OpenStealthConfig
  {
    // [Timings]
    // 0.0f = unlimited duration (for testing or toggle-only playstyle); > 0 = timed [0.5..3600.0]
    float duration{0.0f};
    float combatDuration{20.0f};
    float cooldown{0.0f};
    float combatCooldown{4.0f};
    bool  pauseCooldownWhileActive{true};
    bool  cooldownOnTimerExpired{true};
    bool  resetCooldownOnKill{true};
    float ambushWindow{0.45f};
    float highAlertDuration{7.0f};

    // [Shroud]
    float speedBonus{25.0f};
    float playerStealthAlpha{0.55f};
    bool  shadowEffectShader{true};
    bool  shroudEnterSound{true};
    float shroudAmbientVolume{1.0f};
    bool  countAsSneaking{true};
    bool  requireLostSightToEnter{true};
    float lostSightDelaySec{0.75f};
    bool  requireDaggerToEnter{true};
    bool  breakOnEquipNonDagger{true};
    bool  breakOnSprint{false};
    bool  breakOnSpellCast{true};
    bool  breakOnNonDaggerAttack{true};
    bool  breakOnAirDaggerSwing{false};
    bool  breakOnActivate{false};
    bool  breakOnDamageTaken{false};

    // [Phantom]
    bool                 enableEntryPhantom{false};
    float                entryPhantomDuration{0.5f};
    bool                 useGhostTrailsDefault{false};
    std::array<float, 4> phantomColorRGBA{0.0f, 0.0f, 0.0f, 0.65f};
    float                phantomIntensity{0.0f};
    float                phantomRimPower{2.0f};
    bool                 enableDashGhosts{false};
    std::uint32_t        dashGhostCount{6};
    float                dashGhostInterval{0.022f};
    float                dashGhostLifetime{0.65f};
    std::array<float, 4> dashGhostColorRGBA{0.34f, 0.46f, 0.78f, 0.76f};
    float                dashGhostIntensity{2.2f};
    float                dashGhostRimPower{1.8f};

    // [DetectionCircle]
    float minRadius{180.0f};
    float maxRadius{700.0f};
    float baseRadius{420.0f};
    float sneakWeight{3.0f};
    float levelWeight{6.0f};
    bool  visionConeOnly{true};
    float mainVisionAngleDeg{90.0f};
    float peripheralAngleDeg{30.0f};
    float peripheralRadiusMult{1.0f};
    float backRadiusMult{0.72f};
    float highLevelThreshold{0.0f};
    float highLevelRadiusMult{1.25f};
    float highAlertRadiusMult{1.15f};
    float hardMaxMultiplier{1.50f};
    float closeActivationRatio{0.60f};
    float closeActivationGraceSeconds{0.80f};
    float verticalUpRatio{0.35f};
    float verticalDownRatio{0.35f};
    bool  enableHighGroundVision{true};
    float highGroundMaxDrop{850.0f};
    float highGroundRangePerDrop{0.85f};
    float highGroundMaxRangeMult{1.85f};
    float highGroundDeadZoneSlope{0.55f};
    float rangedRadiusMult{1.30f};
    float scanRadius{2600.0f};

    // [Lighting]
    bool  enableDynamicLighting{true};
    float lightMinLevel{15.0f};
    float lightMaxLevel{95.0f};
    float lightSmoothSpeed{4.0f};
    float lightRadiusMinMult{0.80f};
    float lightRadiusMaxMult{1.15f};
    float lightFillMinMult{0.70f};
    float lightFillMaxMult{1.25f};

    // [AlertCone]
    float coneHalfAngleDeg{22.0f};
    float baseFillSpeed{0.85f};
    float decaySpeed{1.40f};
    float highAlertSpeedMult{2.10f};
    float peripheralSpeedMult{0.45f};
    float backSpeedMult{0.50f};
    float sneakSlowdownFactor{0.45f};
    float maxProximityMult{1.60f};
    float highGroundFarSpeedMult{0.65f};

    // [Ambush]
    bool        applySneakAttack{true};
    bool        requireDagger{true};
    bool        enableShadowDash{true};
    bool        shadowBlinkAllowOutOfShroud{false};
    bool        enableAutoFocus{true};
    float       autoFocusDuration{0.50f};
    float       autoFocusHysteresisSec{0.18f};
    bool        autoFocusReadySound{true};
    bool        shadowDashOnHoldHotkey{true};
    float       shadowDashHoldDuration{0.50f};
    bool        shadowDashOnAttack{false};
    bool        shadowBlink{true};
    float       shadowBlinkDelay{0.22f};
    bool        ambushPairedBackstab{true};
    float       ambushPairedSpeed{2.0f};
    float       shadowDashMaxDistance{550.0f};
    bool        shadowBlinkScaleWithSneak{true};
    float       shadowBlinkBaseRangeMeters{10.0f};
    float       shadowBlinkRangePerSneakMeters{0.15f};
    float       shadowBlinkMaxRangeMeters{40.0f};
    bool        shadowBlinkAllowPartialCover{true};
    float       shadowDashCircleRatio{0.0f};
    float       shadowDashStopOffset{72.0f};
    float       shadowDashSpeed{2400.0f};
    float       shadowDashDissolveAlpha{0.04f};
    float       shadowDashFovBoost{9.0f};
    bool        shadowDashSound{true};
    bool        ambushHitSound{true};
    bool        ambushMuteAmbient{false};
    bool        ambushMuteKillMoveSound{false};
    bool        ambushSlowMo{false};
    float       ambushSlowWorld{0.35f};
    float       ambushSlowPlayer{1.0f};
    float       ambushSlowHold{0.22f};
    float       ambushSlowEaseOut{0.22f};
    bool        ambushBackstabAnim{true};
    float       ambushAnimSpeed{1.50f};
    std::string ambushAnimEvent{"attackStart"};
    float       ambushDamageMult{1.0f};
    float       immuneBackstabMult{1.60f};
    float       ambushHitstop{0.06f};
    bool        ambushSlashVfx{false};
    bool        shadowDashBehindTarget{true};
    std::string ambushSpell{};
    bool        ambushBackstabStagger{true};
    float       ambushStaggerMagnitude{0.85f};
    bool        ambushStaggerBypassImmunity{true};

    // [ShadowDash]
    bool          enableDirectionalDash{true};
    std::uint32_t dashInputMode{0u};
    float         dashDoubleTapWindowSec{0.25f};
    float         dashBufferWindowSec{0.17f};
    float         dashStaminaCost{20.0f};
    float         dashPointCost{0.0f};
    float         dashDistance{350.0f};
    float         dashDurationSec{0.22f};
    float         dashCooldownSec{1.40f};
    bool          dashPassThroughActors{true};
    float         dashDissolveAlpha{0.05f};

    // [ReflexWindow]
    bool  enableReflexWindow{true};
    bool  reflexAllowInCombat{true};
    float reflexDurationRealSec{1.80f};
    float reflexWorldTimeScale{0.28f};
    float reflexPlayerTimeScale{0.75f};
    float reflexCooldownSec{45.0f};
    bool  reflexInstantFocusOnDetector{true};
    bool  reflexFreezeOtherCones{true};
    bool  reflexEscapePersonalHighAlert{true};
    bool  reflexLocalDuelOnNonLethalHit{true};

    // [NightBlade]
    bool          enableSwordNightBlade{false};
    bool          allowSwordsInShroud{false};
    bool          allowTwoHandedSwords{true};
    bool          nightBladeAllowOutOfShroud{true};
    float         nightBladeCost{40.0f};
    float         nightBladeDurationSec{5.0f};
    float         nightBladeMaxDurationSec{8.0f};
    float         nightBladeAttackSpeedBonus{0.20f};
    float         nightBladeStepRangeMeters{12.0f};
    float         nightBladeStepStopOffset{95.0f};
    float         nightBladeStepDurationSec{0.16f};
    float         nightBladeCleaveRangeMeters{3.5f};
    float         nightBladeCleaveAngleDeg{115.0f};
    float         nightBladeCleaveDamageMult{0.80f};
    bool          nightBladeCleaveAppliesMark{true};
    float         nightBladeExtendOnMarkedSec{0.75f};
    float         nightBladeStaminaOnHit{12.0f};
    float         nightBladeCdReduceOnHitSec{0.75f};
    std::uint32_t nightBladeVanishKillsRequired{2u};
    bool          nightBladeAutoVanish{true};
    bool          nightBladeVisualArcs{true};

    // [DarkMist]
    bool                 enableDarkMist{true};
    float                darkMistRadius{360.0f};
    float                darkMistDurationSec{6.0f};
    std::uint32_t        darkMistMaxClouds{3u};
    float                darkMistInsideRadiusMult{0.50f};
    float                darkMistCloseVisionRadius{155.0f};
    bool                 darkMistVolumetric{true};
    float                darkMistDensity{0.028f};
    float                darkMistMaxOpacity{0.96f};
    float                darkMistClearBubbleRadius{155.0f};
    std::array<float, 4> darkMistColorRGBA{0.42f, 0.43f, 0.47f, 1.0f};
    bool                 darkMistCastOnHoldHotkey{false};
    float                darkMistHoldDuration{0.35f};
    float                darkMistCastCost{40.0f};
    float                darkMistCastCooldownSec{14.0f};
    bool                 darkMistCastAllowOutOfShroud{true};
    std::uint32_t        darkMistHotkeyScanCode{46u};
    bool                 darkMistStrongBurstStagger{true};
    float                darkMistStrongBurstStaggerMag{0.50f};
    float                darkMistStrongTurnSpeedMult{0.70f};
    bool                 darkMistStrongEnableAmbush{false};
    float                darkMistStrongAmbushIcdSec{1.50f};
    bool                 darkMistWeakOnKill{true};
    bool                 darkMistWeakOnDash{true};
    float                darkMistWeakRadius{210.0f};
    float                darkMistWeakDurationSec{3.2f};
    float                darkMistWeakDensityMult{0.80f};

    // [ShadowMark]
    bool  enableTurnSlowMark{true};
    bool  markOnlyFromBehind{true};
    float markDuration{5.0f};
    bool  markScaleWithSneak{true};
    float markDurationMin{4.0f};
    float markDurationMax{7.0f};
    float markArmorShredMin{0.10f};
    float markArmorShredMax{0.25f};
    float markIncomingStaggerMult{1.35f};
    float markTurnSpeedMult{0.70f};
    float markMaxTurnDegPerSec{0.0f};
    float markBackstabDamageMult{1.20f};
    bool  enableMarkVisual{true};

    // [ShadowPoints]
    bool          enableShadowPoints{true};
    float         maxShadowPoints{100.0f};
    bool          shadowScaleMaxWithSneak{true};
    float         shadowPointsPerShard{20.0f};
    std::uint32_t shadowBaseShards{4u};
    std::uint32_t shadowMaxShards{8u};
    float         shadowSneakPerShard{20.0f};
    float         shadowRegenOutOfCombat{2.0f};
    float         shadowRegenInCombat{0.5f};
    float         shroudEnterCostInCombat{20.0f};
    float         shroudMinPointsInCombat{20.0f};
    float         shroudDrainPerSecInCombat{0.0f};
    float         shroudDrainGraceSec{0.50f};
    float         shadowBlinkCost{60.0f};
    float         shadowGainOnKill{20.0f};
    float         shadowGainOnHit{4.0f};
    bool          freeShroudOnMarkedKill{true};
    bool          freeShroudOnAmbushOneShot{true};
    bool          autoEnterShroudOnMarkedKill{true};
    float         autoShroudGraceSec{1.50f};
    float         autoShroudAttackGraceSec{0.80f};
    float         freeShroudWindowSec{12.0f};
    float         shadowGainAmbushKillBonus{0.0f};
    float         shadowGainOnBackstabHit{0.0f};
    float         shadowGainOnMarkedHit{0.0f};
    float         shadowGainOnMarkedBackstabHit{0.0f};
    float         markedBackstabCdReduceSec{1.0f};
    float         shadowHitGainIcdSec{0.35f};
    float         shadowGainOnDodge{0.0f};
    float shadowDodgeEnemyRadius{300.0f};
    float shadowDodgeGainIcdSec{1.80f};

    // [Triggers]
    std::uint32_t hotkeyScanCode{45};  // 0x2D = 'X'
    bool          hotkeyCanCancelShroud{false};
    float         shroudCancelHoldDuration{1.0f};

    // [Visual]
    bool                 enableRenderer{true};
    std::string          rendererMode{"auto"};  // auto | d3d11 | imgui
    bool                 useCustomWidgetIcons{true};
    bool                 tintCustomIcons{true};
    bool                 enableHudDpiScale{true};
    float                ambushMarkScale{1.0f};
    float                shadowMarkScale{1.0f};
    bool                 enableDarkMistCooldownWidget{true};
    bool                 enableShadowWorld{true};
    float                shadowWorldDesaturation{0.72f};
    float                shadowWorldDarken{0.28f};
    std::array<float, 4> shadowWorldTintRGBA{0.68f, 0.82f, 1.00f, 0.65f};
    float                circleLightIntensity{0.50f};
    float                neutralNpcConeAlpha{0.22f};
    bool                 enableVignette{true};
    float                vignetteStrength{0.85f};
    bool                 enableAmbushMark{true};
    bool                 enableOffscreenIndicators{true};
    bool                 enableHudTimer{true};
    bool                 enableDetectionEyeWidget{true};
    bool                 detectionEyeAutoHide{false};
    float                detectionEyePosX{0.50f};
    float                detectionEyePosY{0.555f};
    float                detectionEyeScale{1.0f};
    bool                 enableShadowPointsWidget{true};
    bool                 shadowWidgetAutoHide{true};
    float                shadowWidgetPosX{0.50f};
    float                shadowWidgetPosY{0.885f};
    float                shadowWidgetScale{1.0f};
    std::uint32_t        circleSegments{40};
    std::uint32_t        groundSamplePoints{16};
    std::array<float, 4> circleColorRGBA{0.94f, 0.97f, 1.0f, 0.68f};
    std::array<float, 4> highAlertCircleColorRGBA{1.0f, 0.58f, 0.18f, 0.68f};
    std::array<float, 4> coneColorRGBA{0.58f, 0.05f, 0.05f, 0.62f};

    // [General]
    std::string logLevel{"info"};
  };

  void              SanitizeConfig(OpenStealthConfig& config) noexcept;
  OpenStealthConfig ParseIniConfig(std::string_view iniText);
  OpenStealthConfig LoadConfigFromFile(const std::filesystem::path& path);
}  // namespace SITD::Domain
