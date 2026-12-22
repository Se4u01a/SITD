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
    float cooldown{0.0f};
    bool  pauseCooldownWhileActive{true};
    bool  resetCooldownOnKill{true};
    float ambushWindow{0.45f};
    float highAlertDuration{7.0f};

    // [Shroud]
    float speedBonus{25.0f};
    float playerStealthAlpha{0.55f};
    bool  shadowEffectShader{true};
    bool  shroudEnterSound{true};
    float shroudAmbientVolume{1.0f};
    bool  requireDaggerToEnter{true};
    bool  breakOnEquipNonDagger{true};
    bool  breakOnSprint{false};
    bool  breakOnSpellCast{true};
    bool  breakOnNonDaggerAttack{true};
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
    float highAlertRadiusMult{1.30f};
    float combatRadiusMult{1.5f};
    float hardMaxMultiplier{1.50f};
    float closeActivationRatio{0.60f};
    float verticalUpRatio{0.35f};
    float verticalDownRatio{0.35f};
    float scanRadius{2600.0f};

    // [LightZones]
    bool                 breakOnLightZones{true};
    bool                 highlightLightZones{true};
    float                lightMinSourceRadius{120.0f};
    float                lightMaxSourceRadius{900.0f};
    float                lightMinIntensity{0.65f};
    float                lightZoneRadiusScale{0.55f};
    float                lightDispelDelay{0.20f};
    std::array<float, 4> lightZoneColorRGBA{1.0f, 0.78f, 0.32f, 0.55f};

    // [AlertCone]
    float coneHalfAngleDeg{22.0f};
    float baseFillSpeed{0.85f};
    float decaySpeed{1.40f};
    float highAlertSpeedMult{1.75f};
    float peripheralSpeedMult{0.45f};
    float backSpeedMult{0.50f};
    float sneakSlowdownFactor{0.45f};
    float maxProximityMult{1.60f};

    // [Ambush]
    bool        applySneakAttack{true};
    bool        requireDagger{true};
    bool        enableShadowDash{true};
    bool        shadowDashOnHoldHotkey{true};
    float       shadowDashHoldDuration{0.50f};
    bool        shadowDashOnAttack{false};
    bool        shadowBlink{true};
    float       shadowBlinkDelay{0.22f};
    bool        ambushPairedBackstab{true};
    float       ambushPairedSpeed{2.0f};
    float       shadowDashMaxDistance{550.0f};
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
    float       ambushHitstop{0.06f};
    bool        ambushSlashVfx{false};
    bool        shadowDashBehindTarget{true};
    std::string ambushSpell{};
    bool        ambushBackstabStagger{true};
    float       ambushStaggerMagnitude{0.85f};
    bool        ambushStaggerBypassImmunity{true};

    // [ShadowMark]
    bool  enableTurnSlowMark{true};
    bool  markOnlyFromBehind{true};
    float markDuration{5.0f};
    float markTurnSpeedMult{0.70f};
    float markMaxTurnDegPerSec{0.0f};
    bool  enableMarkVisual{true};

    // [Triggers]
    std::uint32_t hotkeyScanCode{45};  // 0x2D = 'X'
    bool          hotkeyCanCancelShroud{false};

    // [Visual]
    bool                 enableRenderer{true};
    std::string          rendererMode{"auto"};  // auto | d3d11 | imgui
    bool                 enableShadowWorld{true};
    float                shadowWorldDesaturation{0.72f};
    float                shadowWorldDarken{0.12f};
    std::array<float, 4> shadowWorldTintRGBA{0.68f, 0.82f, 1.00f, 0.65f};
    float                circleLightIntensity{0.55f};
    bool                 enableVignette{true};
    float                vignetteStrength{0.85f};
    bool                 enableAmbushMark{true};
    bool                 enableOffscreenIndicators{true};
    bool                 enableHudTimer{true};
    std::uint32_t        circleSegments{40};
    std::uint32_t        groundSamplePoints{16};
    std::array<float, 4> circleColorRGBA{0.85f, 0.92f, 1.0f, 0.45f};
    std::array<float, 4> highAlertCircleColorRGBA{1.0f, 0.58f, 0.18f, 0.68f};
    std::array<float, 4> coneColorRGBA{0.58f, 0.05f, 0.05f, 0.62f};

    // [General]
    std::string logLevel{"info"};
  };

  void              SanitizeConfig(OpenStealthConfig& config) noexcept;
  OpenStealthConfig ParseIniConfig(std::string_view iniText);
  OpenStealthConfig LoadConfigFromFile(const std::filesystem::path& path);
}  // namespace SITD::Domain
