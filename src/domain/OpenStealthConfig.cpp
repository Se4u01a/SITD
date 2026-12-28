#include "domain/OpenStealthConfig.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <fstream>
#include <sstream>

namespace SITD::Domain
{
  namespace
  {
    std::string_view Trim(std::string_view sv) noexcept
    {
      while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) {
        sv.remove_prefix(1);
      }
      while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) {
        sv.remove_suffix(1);
      }
      return sv;
    }

    std::string ToLower(std::string_view sv)
    {
      std::string out;
      out.reserve(sv.size());
      for (const char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
      }
      return out;
    }

    float ClampFinite(float value, float lo, float hi, float fallback) noexcept
    {
      if (!std::isfinite(value)) return fallback;
      return std::clamp(value, lo, hi);
    }

    bool ParseBool(std::string_view value, bool fallback) noexcept
    {
      const auto lower = ToLower(Trim(value));
      if (lower == "1" || lower == "true" || lower == "yes" || lower == "on") return true;
      if (lower == "0" || lower == "false" || lower == "no" || lower == "off") return false;
      return fallback;
    }

    float ParseFloat(std::string_view value, float fallback) noexcept
    {
      const auto trimmed = Trim(value);
      if (trimmed.empty()) return fallback;
      float      parsed    = fallback;
      const auto [ptr, ec] = std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), parsed);
      if (ec != std::errc{} || ptr != trimmed.data() + trimmed.size() || !std::isfinite(parsed)) {
        return fallback;
      }
      return parsed;
    }

    std::uint32_t ParseUInt(std::string_view value, std::uint32_t fallback) noexcept
    {
      auto trimmed = Trim(value);
      if (trimmed.empty()) return fallback;
      int base = 10;
      if (trimmed.size() > 2 && trimmed[0] == '0' && (trimmed[1] == 'x' || trimmed[1] == 'X')) {
        trimmed.remove_prefix(2);
        base = 16;
      }
      std::uint32_t parsed    = fallback;
      const auto    [ptr, ec] = std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), parsed, base);
      if (ec != std::errc{} || ptr != trimmed.data() + trimmed.size()) {
        return fallback;
      }
      return parsed;
    }

    std::array<float, 4> ParseRGBA(std::string_view value, const std::array<float, 4>& fallback) noexcept
    {
      std::array<float, 4> out = fallback;
      std::size_t          idx = 0;
      while (!value.empty() && idx < 4) {
        const auto pos   = value.find(',');
        const auto token = (pos == std::string_view::npos) ? value : value.substr(0, pos);
        out[idx]         = ClampFinite(ParseFloat(token, fallback[idx]), 0.0f, 1.0f, fallback[idx]);
        ++idx;
        if (pos == std::string_view::npos) break;
        value.remove_prefix(pos + 1);
      }
      return (idx == 4) ? out : fallback;
    }
  }  // namespace

  void SanitizeConfig(OpenStealthConfig& config) noexcept
  {
    if (!std::isfinite(config.duration) || config.duration <= 0.0f) {
      config.duration = 0.0f;  // 0.0 = unlimited
    } else {
      config.duration = std::clamp(config.duration, 0.5f, 3600.0f);
    }
    if (!std::isfinite(config.combatDuration) || config.combatDuration <= 0.0f) {
      config.combatDuration = 0.0f;  // 0.0 = unlimited / use Duration
    } else {
      config.combatDuration = std::clamp(config.combatDuration, 0.5f, 3600.0f);
    }
    config.cooldown          = ClampFinite(config.cooldown, 0.0f, 300.0f, 0.0f);
    config.combatCooldown    = ClampFinite(config.combatCooldown, 0.0f, 300.0f, 4.0f);
    config.ambushWindow      = ClampFinite(config.ambushWindow, 0.05f, 2.0f, 0.45f);
    config.highAlertDuration = ClampFinite(config.highAlertDuration, 0.0f, 60.0f, 7.0f);

    config.speedBonus          = ClampFinite(config.speedBonus, 0.0f, 200.0f, 25.0f);
    config.playerStealthAlpha  = ClampFinite(config.playerStealthAlpha, 0.05f, 1.0f, 0.55f);
    config.shroudAmbientVolume = ClampFinite(config.shroudAmbientVolume, 0.0f, 1.0f, 1.0f);
    config.lostSightDelaySec   = ClampFinite(config.lostSightDelaySec, 0.0f, 5.0f, 0.75f);

    config.entryPhantomDuration = ClampFinite(config.entryPhantomDuration, 0.1f, 5.0f, 0.5f);
    for (auto& c : config.phantomColorRGBA) c = ClampFinite(c, 0.0f, 1.0f, 0.0f);
    config.phantomIntensity  = ClampFinite(config.phantomIntensity, 0.0f, 10.0f, 0.0f);
    config.phantomRimPower   = ClampFinite(config.phantomRimPower, 0.1f, 10.0f, 2.0f);
    config.dashGhostCount    = std::clamp(config.dashGhostCount, 1u, 16u);
    config.dashGhostInterval = ClampFinite(config.dashGhostInterval, 0.0f, 0.25f, 0.022f);
    config.dashGhostLifetime = ClampFinite(config.dashGhostLifetime, 0.1f, 3.0f, 0.65f);
    for (auto& c : config.dashGhostColorRGBA) c = ClampFinite(c, 0.0f, 1.0f, 0.5f);
    config.dashGhostIntensity = ClampFinite(config.dashGhostIntensity, 0.0f, 10.0f, 2.2f);
    config.dashGhostRimPower  = ClampFinite(config.dashGhostRimPower, 0.1f, 10.0f, 1.8f);

    config.minRadius            = ClampFinite(config.minRadius, 50.0f, 2000.0f, 180.0f);
    config.maxRadius            = ClampFinite(config.maxRadius, config.minRadius, 3000.0f, 700.0f);
    config.baseRadius           = ClampFinite(config.baseRadius, 50.0f, 3000.0f, 420.0f);
    config.sneakWeight          = ClampFinite(config.sneakWeight, 0.0f, 50.0f, 3.0f);
    config.levelWeight          = ClampFinite(config.levelWeight, 0.0f, 50.0f, 6.0f);
    config.mainVisionAngleDeg   = ClampFinite(config.mainVisionAngleDeg, 15.0f, 180.0f, 90.0f);
    config.peripheralAngleDeg   = ClampFinite(config.peripheralAngleDeg, 0.0f, 90.0f, 30.0f);
    config.peripheralRadiusMult = ClampFinite(config.peripheralRadiusMult, 0.30f, 1.00f, 1.0f);
    config.backRadiusMult       = ClampFinite(config.backRadiusMult, 0.25f, 1.0f, 0.72f);
    config.highLevelThreshold   = ClampFinite(config.highLevelThreshold, -50.0f, 100.0f, 0.0f);
    config.highLevelRadiusMult  = ClampFinite(config.highLevelRadiusMult, 1.0f, 2.5f, 1.25f);
    config.highAlertRadiusMult         = ClampFinite(config.highAlertRadiusMult, 1.0f, 2.5f, 1.15f);
    config.hardMaxMultiplier           = ClampFinite(config.hardMaxMultiplier, 1.0f, 3.0f, 1.50f);
    config.closeActivationRatio        = ClampFinite(config.closeActivationRatio, 0.0f, 2.0f, 0.60f);
    config.closeActivationGraceSeconds = ClampFinite(config.closeActivationGraceSeconds, 0.0f, 5.0f, 0.80f);
    config.verticalUpRatio             = ClampFinite(config.verticalUpRatio, 0.05f, 2.0f, 0.35f);
    config.verticalDownRatio           = ClampFinite(config.verticalDownRatio, 0.05f, 2.0f, 0.35f);
    config.highGroundMaxDrop           = ClampFinite(config.highGroundMaxDrop, 0.0f, 2000.0f, 850.0f);
    config.highGroundRangePerDrop      = ClampFinite(config.highGroundRangePerDrop, 0.0f, 2.5f, 0.85f);
    config.highGroundMaxRangeMult      = ClampFinite(config.highGroundMaxRangeMult, 1.0f, 3.0f, 1.85f);
    config.highGroundDeadZoneSlope     = ClampFinite(config.highGroundDeadZoneSlope, 0.0f, 1.5f, 0.55f);
    config.rangedRadiusMult            = ClampFinite(config.rangedRadiusMult, 1.0f, 2.0f, 1.30f);
    config.scanRadius                  = ClampFinite(config.scanRadius, 500.0f, 6000.0f, 2600.0f);

    config.lightMinLevel      = ClampFinite(config.lightMinLevel, 0.0f, 150.0f, 15.0f);
    config.lightMaxLevel      = ClampFinite(config.lightMaxLevel, config.lightMinLevel + 1.0f, 200.0f, 95.0f);
    config.lightSmoothSpeed   = ClampFinite(config.lightSmoothSpeed, 0.5f, 30.0f, 4.0f);
    config.lightRadiusMinMult = ClampFinite(config.lightRadiusMinMult, 0.40f, 1.0f, 0.80f);
    config.lightRadiusMaxMult = ClampFinite(config.lightRadiusMaxMult, config.lightRadiusMinMult, 2.0f, 1.15f);
    config.lightFillMinMult   = ClampFinite(config.lightFillMinMult, 0.30f, 1.0f, 0.70f);
    config.lightFillMaxMult   = ClampFinite(config.lightFillMaxMult, config.lightFillMinMult, 2.5f, 1.25f);

    config.coneHalfAngleDeg    = ClampFinite(config.coneHalfAngleDeg, 5.0f, 60.0f, 22.0f);
    config.baseFillSpeed       = ClampFinite(config.baseFillSpeed, 0.1f, 5.0f, 0.85f);
    config.decaySpeed          = ClampFinite(config.decaySpeed, 0.1f, 5.0f, 1.40f);
    config.highAlertSpeedMult  = ClampFinite(config.highAlertSpeedMult, 1.0f, 4.0f, 2.10f);
    config.peripheralSpeedMult = ClampFinite(config.peripheralSpeedMult, 0.10f, 1.00f, 0.45f);
    config.backSpeedMult       = ClampFinite(config.backSpeedMult, 0.2f, 1.0f, 0.50f);
    config.sneakSlowdownFactor = ClampFinite(config.sneakSlowdownFactor, 0.0f, 0.75f, 0.45f);
    config.maxProximityMult       = ClampFinite(config.maxProximityMult, 1.0f, 3.0f, 1.60f);
    config.highGroundFarSpeedMult = ClampFinite(config.highGroundFarSpeedMult, 0.20f, 1.00f, 0.65f);

    config.autoFocusDuration       = ClampFinite(config.autoFocusDuration, 0.10f, 3.0f, 0.50f);
    config.autoFocusHysteresisSec  = ClampFinite(config.autoFocusHysteresisSec, 0.0f, 0.50f, 0.18f);
    config.shadowDashHoldDuration  = ClampFinite(config.shadowDashHoldDuration, 0.10f, 3.0f, 0.50f);
    config.shadowBlinkDelay        = ClampFinite(config.shadowBlinkDelay, 0.0f, 0.80f, 0.22f);
    config.ambushPairedSpeed       = ClampFinite(config.ambushPairedSpeed, 0.5f, 4.0f, 2.0f);
    config.shadowDashMaxDistance          = ClampFinite(config.shadowDashMaxDistance, 100.0f, 1500.0f, 550.0f);
    config.shadowBlinkBaseRangeMeters     = ClampFinite(config.shadowBlinkBaseRangeMeters, 1.0f, 60.0f, 10.0f);
    config.shadowBlinkRangePerSneakMeters = ClampFinite(config.shadowBlinkRangePerSneakMeters, 0.0f, 2.0f, 0.15f);
    config.shadowBlinkMaxRangeMeters      = ClampFinite(
      config.shadowBlinkMaxRangeMeters, config.shadowBlinkBaseRangeMeters, 100.0f, 40.0f);
    config.shadowDashCircleRatio          = ClampFinite(config.shadowDashCircleRatio, 0.0f, 3.0f, 0.0f);
    config.shadowDashStopOffset    = ClampFinite(config.shadowDashStopOffset, 40.0f, 200.0f, 72.0f);
    config.shadowDashSpeed         = ClampFinite(config.shadowDashSpeed, 400.0f, 5000.0f, 2400.0f);
    config.shadowDashDissolveAlpha = ClampFinite(config.shadowDashDissolveAlpha, 0.02f, 1.0f, 0.04f);
    config.shadowDashFovBoost      = ClampFinite(config.shadowDashFovBoost, 0.0f, 25.0f, 9.0f);
    config.ambushSlowWorld         = ClampFinite(config.ambushSlowWorld, 0.05f, 1.0f, 0.35f);
    config.ambushSlowPlayer        = ClampFinite(config.ambushSlowPlayer, 0.20f, 2.0f, 1.0f);
    config.ambushSlowHold          = ClampFinite(config.ambushSlowHold, 0.0f, 2.0f, 0.22f);
    config.ambushSlowEaseOut       = ClampFinite(config.ambushSlowEaseOut, 0.0f, 2.0f, 0.22f);
    config.ambushAnimSpeed         = ClampFinite(config.ambushAnimSpeed, 0.5f, 3.5f, 1.50f);
    if (Trim(config.ambushAnimEvent).empty()) {
      config.ambushAnimEvent = "attackStart";
    }
    config.ambushDamageMult       = ClampFinite(config.ambushDamageMult, 0.25f, 10.0f, 1.0f);
    config.immuneBackstabMult     = ClampFinite(config.immuneBackstabMult, 1.0f, 5.0f, 1.60f);
    config.ambushHitstop          = ClampFinite(config.ambushHitstop, 0.0f, 0.25f, 0.06f);
    config.ambushStaggerMagnitude = ClampFinite(config.ambushStaggerMagnitude, 0.10f, 1.00f, 0.85f);

    config.dashInputMode          = std::clamp(config.dashInputMode, 0u, 1u);
    config.dashDoubleTapWindowSec = ClampFinite(config.dashDoubleTapWindowSec, 0.10f, 0.60f, 0.25f);
    config.dashBufferWindowSec    = ClampFinite(config.dashBufferWindowSec, 0.05f, 0.35f, 0.17f);
    config.dashStaminaCost        = ClampFinite(config.dashStaminaCost, 0.0f, 500.0f, 20.0f);
    config.dashPointCost          = ClampFinite(config.dashPointCost, 0.0f, 100.0f, 0.0f);
    config.dashDistance           = ClampFinite(config.dashDistance, 100.0f, 900.0f, 350.0f);
    config.dashDurationSec        = ClampFinite(config.dashDurationSec, 0.08f, 0.60f, 0.22f);
    config.dashCooldownSec        = ClampFinite(config.dashCooldownSec, 0.0f, 10.0f, 1.40f);
    config.dashDissolveAlpha      = ClampFinite(config.dashDissolveAlpha, 0.02f, 1.0f, 0.05f);

    config.reflexDurationRealSec = ClampFinite(config.reflexDurationRealSec, 0.20f, 5.0f, 1.80f);
    config.reflexWorldTimeScale  = ClampFinite(config.reflexWorldTimeScale, 0.05f, 0.90f, 0.28f);
    config.reflexPlayerTimeScale = ClampFinite(config.reflexPlayerTimeScale, 0.20f, 1.50f, 0.75f);
    config.reflexCooldownSec     = ClampFinite(config.reflexCooldownSec, 0.0f, 180.0f, 45.0f);

    config.nightBladeCost                = ClampFinite(config.nightBladeCost, 0.0f, 200.0f, 40.0f);
    config.nightBladeDurationSec         = ClampFinite(config.nightBladeDurationSec, 1.0f, 20.0f, 5.0f);
    config.nightBladeMaxDurationSec      = ClampFinite(
      config.nightBladeMaxDurationSec, config.nightBladeDurationSec, 30.0f, std::max(config.nightBladeDurationSec, 8.0f));
    config.nightBladeAttackSpeedBonus    = ClampFinite(config.nightBladeAttackSpeedBonus, 0.0f, 1.0f, 0.20f);
    config.nightBladeStepRangeMeters     = ClampFinite(config.nightBladeStepRangeMeters, 2.0f, 30.0f, 12.0f);
    config.nightBladeStepStopOffset      = ClampFinite(config.nightBladeStepStopOffset, 50.0f, 180.0f, 95.0f);
    config.nightBladeStepDurationSec     = ClampFinite(config.nightBladeStepDurationSec, 0.06f, 0.50f, 0.16f);
    config.nightBladeCleaveRangeMeters   = ClampFinite(config.nightBladeCleaveRangeMeters, 1.5f, 8.0f, 3.5f);
    config.nightBladeCleaveAngleDeg      = ClampFinite(config.nightBladeCleaveAngleDeg, 45.0f, 180.0f, 115.0f);
    config.nightBladeCleaveDamageMult    = ClampFinite(config.nightBladeCleaveDamageMult, 0.10f, 2.0f, 0.80f);
    config.nightBladeExtendOnMarkedSec   = ClampFinite(config.nightBladeExtendOnMarkedSec, 0.0f, 5.0f, 0.75f);
    config.nightBladeStaminaOnHit        = ClampFinite(config.nightBladeStaminaOnHit, 0.0f, 100.0f, 12.0f);
    config.nightBladeCdReduceOnHitSec    = ClampFinite(config.nightBladeCdReduceOnHitSec, 0.0f, 5.0f, 0.75f);
    config.nightBladeVanishKillsRequired = std::clamp(config.nightBladeVanishKillsRequired, 0u, 10u);

    config.darkMistRadius            = ClampFinite(config.darkMistRadius, 80.0f, 800.0f, 360.0f);
    config.darkMistDurationSec       = ClampFinite(config.darkMistDurationSec, 0.5f, 30.0f, 6.0f);
    config.darkMistMaxClouds         = std::clamp(config.darkMistMaxClouds, 1u, 4u);
    config.darkMistInsideRadiusMult  = ClampFinite(config.darkMistInsideRadiusMult, 0.15f, 1.0f, 0.50f);
    config.darkMistCloseVisionRadius = ClampFinite(config.darkMistCloseVisionRadius, 0.0f, 400.0f, 155.0f);
    config.darkMistDensity           = ClampFinite(config.darkMistDensity, 0.001f, 0.060f, 0.018f);
    config.darkMistMaxOpacity        = ClampFinite(config.darkMistMaxOpacity, 0.10f, 1.00f, 0.82f);
    config.darkMistClearBubbleRadius = ClampFinite(config.darkMistClearBubbleRadius, 0.0f, 600.0f, 190.0f);
    for (auto& c : config.darkMistColorRGBA) c = ClampFinite(c, 0.0f, 1.0f, 0.43f);
    config.darkMistHoldDuration          = ClampFinite(config.darkMistHoldDuration, 0.10f, 2.0f, 0.35f);
    config.darkMistCastCost              = ClampFinite(config.darkMistCastCost, 0.0f, 200.0f, 40.0f);
    config.darkMistCastCooldownSec       = ClampFinite(config.darkMistCastCooldownSec, 0.0f, 120.0f, 14.0f);
    config.darkMistHotkeyScanCode        = std::clamp(config.darkMistHotkeyScanCode, 0u, 255u);
    config.darkMistStrongBurstStaggerMag = ClampFinite(config.darkMistStrongBurstStaggerMag, 0.10f, 1.00f, 0.50f);
    config.darkMistStrongTurnSpeedMult   = ClampFinite(config.darkMistStrongTurnSpeedMult, 0.10f, 1.00f, 0.70f);
    config.darkMistStrongAmbushIcdSec    = ClampFinite(config.darkMistStrongAmbushIcdSec, 0.0f, 10.0f, 1.50f);
    config.darkMistWeakRadius            = ClampFinite(config.darkMistWeakRadius, 80.0f, 500.0f, 210.0f);
    config.darkMistWeakDurationSec       = ClampFinite(config.darkMistWeakDurationSec, 0.5f, 15.0f, 3.2f);
    config.darkMistWeakDensityMult       = ClampFinite(config.darkMistWeakDensityMult, 0.15f, 1.00f, 0.80f);

    config.markDuration            = ClampFinite(config.markDuration, 0.5f, 30.0f, 5.0f);
    config.markDurationMin         = ClampFinite(config.markDurationMin, 0.5f, 30.0f, 4.0f);
    config.markDurationMax         = ClampFinite(config.markDurationMax, config.markDurationMin, 30.0f, 7.0f);
    config.markArmorShredMin       = ClampFinite(config.markArmorShredMin, 0.0f, 0.80f, 0.10f);
    config.markArmorShredMax       = ClampFinite(config.markArmorShredMax, config.markArmorShredMin, 0.80f, 0.25f);
    config.markIncomingStaggerMult = ClampFinite(config.markIncomingStaggerMult, 1.0f, 3.0f, 1.35f);
    config.markTurnSpeedMult       = ClampFinite(config.markTurnSpeedMult, 0.05f, 1.00f, 0.70f);
    config.markMaxTurnDegPerSec    = ClampFinite(config.markMaxTurnDegPerSec, 0.0f, 360.0f, 0.0f);
    config.markBackstabDamageMult  = ClampFinite(config.markBackstabDamageMult, 1.0f, 3.0f, 1.20f);

    config.maxShadowPoints             = ClampFinite(config.maxShadowPoints, 20.0f, 500.0f, 100.0f);
    config.shadowPointsPerShard        = ClampFinite(config.shadowPointsPerShard, 5.0f, 100.0f, 20.0f);
    config.shadowBaseShards            = std::clamp(config.shadowBaseShards, 1u, 12u);
    config.shadowMaxShards             = std::clamp(config.shadowMaxShards, config.shadowBaseShards, 12u);
    config.shadowSneakPerShard         = ClampFinite(config.shadowSneakPerShard, 5.0f, 100.0f, 20.0f);
    config.shadowRegenOutOfCombat      = ClampFinite(config.shadowRegenOutOfCombat, 0.0f, 100.0f, 2.0f);
    config.shadowRegenInCombat         = ClampFinite(config.shadowRegenInCombat, 0.0f, 100.0f, 0.5f);
    config.shroudEnterCostInCombat     = ClampFinite(config.shroudEnterCostInCombat, 0.0f, 100.0f, 20.0f);
    config.shroudMinPointsInCombat     = ClampFinite(config.shroudMinPointsInCombat, 0.0f, 100.0f, 20.0f);
    config.shroudDrainPerSecInCombat   = ClampFinite(config.shroudDrainPerSecInCombat, 0.0f, 50.0f, 0.0f);
    config.shroudDrainGraceSec         = ClampFinite(config.shroudDrainGraceSec, 0.0f, 5.0f, 0.50f);
    config.shadowBlinkCost             = ClampFinite(config.shadowBlinkCost, 0.0f, 500.0f, 60.0f);
    config.shadowGainOnKill            = ClampFinite(config.shadowGainOnKill, 0.0f, 100.0f, 20.0f);
    config.shadowGainOnHit             = ClampFinite(config.shadowGainOnHit, 0.0f, 50.0f, 4.0f);
    config.autoShroudGraceSec          = ClampFinite(config.autoShroudGraceSec, 0.0f, 5.0f, 1.50f);
    config.autoShroudAttackGraceSec    = ClampFinite(config.autoShroudAttackGraceSec, 0.0f, 2.0f, 0.80f);
    config.freeShroudWindowSec         = ClampFinite(config.freeShroudWindowSec, 0.0f, 60.0f, 12.0f);
    config.shadowGainAmbushKillBonus   = ClampFinite(config.shadowGainAmbushKillBonus, 0.0f, 100.0f, 0.0f);
    config.shadowGainOnBackstabHit     = ClampFinite(config.shadowGainOnBackstabHit, 0.0f, 50.0f, 0.0f);
    config.shadowGainOnMarkedHit       = ClampFinite(config.shadowGainOnMarkedHit, 0.0f, 50.0f, 0.0f);
    config.shadowGainOnMarkedBackstabHit = ClampFinite(config.shadowGainOnMarkedBackstabHit, 0.0f, 50.0f, 0.0f);
    config.markedBackstabCdReduceSec   = ClampFinite(config.markedBackstabCdReduceSec, 0.0f, 10.0f, 1.0f);
    config.shadowHitGainIcdSec         = ClampFinite(config.shadowHitGainIcdSec, 0.0f, 5.0f, 0.35f);
    config.shadowGainOnDodge           = ClampFinite(config.shadowGainOnDodge, 0.0f, 50.0f, 0.0f);
    config.shadowDodgeEnemyRadius      = ClampFinite(config.shadowDodgeEnemyRadius, 50.0f, 1500.0f, 300.0f);
    config.shadowDodgeGainIcdSec       = ClampFinite(config.shadowDodgeGainIcdSec, 0.1f, 10.0f, 1.80f);

    config.shroudCancelHoldDuration    = ClampFinite(config.shroudCancelHoldDuration, 0.0f, 5.0f, 1.0f);

    const auto rmode = ToLower(config.rendererMode);
    if (rmode == "auto" || rmode == "d3d11" || rmode == "imgui") {
      config.rendererMode = rmode;
    } else {
      config.rendererMode = "auto";
    }

    config.shadowWorldDesaturation = ClampFinite(config.shadowWorldDesaturation, 0.0f, 1.0f, 0.72f);
    config.shadowWorldDarken       = ClampFinite(config.shadowWorldDarken, 0.0f, 0.85f, 0.28f);
    for (auto& c : config.shadowWorldTintRGBA) c = ClampFinite(c, 0.0f, 1.0f, 0.8f);
    config.circleLightIntensity    = ClampFinite(config.circleLightIntensity, 0.0f, 1.5f, 0.50f);
    config.neutralNpcConeAlpha     = ClampFinite(config.neutralNpcConeAlpha, 0.0f, 1.0f, 0.22f);
    config.vignetteStrength        = ClampFinite(config.vignetteStrength, 0.0f, 1.0f, 0.85f);
    config.detectionEyePosX        = ClampFinite(config.detectionEyePosX, 0.05f, 0.95f, 0.50f);
    config.detectionEyePosY        = ClampFinite(config.detectionEyePosY, 0.05f, 0.95f, 0.555f);
    config.detectionEyeScale       = ClampFinite(config.detectionEyeScale, 0.5f, 2.0f, 1.0f);
    config.ambushMarkScale         = ClampFinite(config.ambushMarkScale, 0.5f, 2.5f, 1.0f);
    config.shadowMarkScale         = ClampFinite(config.shadowMarkScale, 0.5f, 2.5f, 1.0f);
    config.shadowWidgetPosX        = ClampFinite(config.shadowWidgetPosX, 0.05f, 0.95f, 0.50f);
    config.shadowWidgetPosY        = ClampFinite(config.shadowWidgetPosY, 0.05f, 0.95f, 0.885f);
    config.shadowWidgetScale       = ClampFinite(config.shadowWidgetScale, 0.5f, 2.0f, 1.0f);

    config.circleSegments     = std::clamp(config.circleSegments, 16u, 96u);
    config.groundSamplePoints = std::clamp(config.groundSamplePoints, 0u, 24u);

    for (auto& c : config.circleColorRGBA) c = ClampFinite(c, 0.0f, 1.0f, 0.5f);
    for (auto& c : config.highAlertCircleColorRGBA) c = ClampFinite(c, 0.0f, 1.0f, 0.5f);
    for (auto& c : config.coneColorRGBA) c = ClampFinite(c, 0.0f, 1.0f, 0.5f);

    const auto lvl = ToLower(config.logLevel);
    if (lvl == "debug" || lvl == "info" || lvl == "warn" || lvl == "error") {
      config.logLevel = lvl;
    } else {
      config.logLevel = "info";
    }
  }

  OpenStealthConfig ParseIniConfig(std::string_view iniText)
  {
    OpenStealthConfig cfg{};
    std::string       section;

    std::size_t start = 0;
    while (start <= iniText.size()) {
      const auto end  = iniText.find('\n', start);
      auto       line = (end == std::string_view::npos) ? iniText.substr(start) : iniText.substr(start, end - start);
      start           = (end == std::string_view::npos) ? iniText.size() + 1 : end + 1;

      if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
      }
      line = Trim(line);
      if (line.empty() || line.front() == ';' || line.front() == '#') {
        continue;
      }
      if (line.front() == '[' && line.back() == ']') {
        section = ToLower(Trim(line.substr(1, line.size() - 2)));
        continue;
      }

      const auto eq = line.find('=');
      if (eq == std::string_view::npos) {
        continue;
      }
      const auto key = ToLower(Trim(line.substr(0, eq)));
      const auto val = Trim(line.substr(eq + 1));

      if (section == "timings") {
        if (key == "duration") cfg.duration = ParseFloat(val, cfg.duration);
        else if (key == "combatduration") cfg.combatDuration = ParseFloat(val, cfg.combatDuration);
        else if (key == "cooldown") cfg.cooldown = ParseFloat(val, cfg.cooldown);
        else if (key == "combatcooldown") cfg.combatCooldown = ParseFloat(val, cfg.combatCooldown);
        else if (key == "pausecooldownwhileactive") cfg.pauseCooldownWhileActive = ParseBool(val, cfg.pauseCooldownWhileActive);
        else if (key == "cooldownontimerexpired") cfg.cooldownOnTimerExpired = ParseBool(val, cfg.cooldownOnTimerExpired);
        else if (key == "resetcooldownonkill") cfg.resetCooldownOnKill = ParseBool(val, cfg.resetCooldownOnKill);
        else if (key == "ambushwindow") cfg.ambushWindow = ParseFloat(val, cfg.ambushWindow);
        else if (key == "highalertduration") cfg.highAlertDuration = ParseFloat(val, cfg.highAlertDuration);
      } else if (section == "shroud") {
        if (key == "speedbonus") cfg.speedBonus = ParseFloat(val, cfg.speedBonus);
        else if (key == "playerstealthalpha") cfg.playerStealthAlpha = ParseFloat(val, cfg.playerStealthAlpha);
        else if (key == "shadoweffectshader") cfg.shadowEffectShader = ParseBool(val, cfg.shadowEffectShader);
        else if (key == "shroudentersound") cfg.shroudEnterSound = ParseBool(val, cfg.shroudEnterSound);
        else if (key == "shroudambientvolume") cfg.shroudAmbientVolume = ParseFloat(val, cfg.shroudAmbientVolume);
        else if (key == "countassneaking") cfg.countAsSneaking = ParseBool(val, cfg.countAsSneaking);
        else if (key == "requirelostsighttoenter") cfg.requireLostSightToEnter = ParseBool(val, cfg.requireLostSightToEnter);
        else if (key == "lostsightdelaysec") cfg.lostSightDelaySec = ParseFloat(val, cfg.lostSightDelaySec);
        else if (key == "requiredaggertoenter") cfg.requireDaggerToEnter = ParseBool(val, cfg.requireDaggerToEnter);
        else if (key == "breakonequipnondagger") cfg.breakOnEquipNonDagger = ParseBool(val, cfg.breakOnEquipNonDagger);
        else if (key == "breakonsprint") cfg.breakOnSprint = ParseBool(val, cfg.breakOnSprint);
        else if (key == "breakonspellcast") cfg.breakOnSpellCast = ParseBool(val, cfg.breakOnSpellCast);
        else if (key == "breakonnondaggerattack") cfg.breakOnNonDaggerAttack = ParseBool(val, cfg.breakOnNonDaggerAttack);
        else if (key == "breakonairdaggerswing") cfg.breakOnAirDaggerSwing = ParseBool(val, cfg.breakOnAirDaggerSwing);
        else if (key == "breakonactivate") cfg.breakOnActivate = ParseBool(val, cfg.breakOnActivate);
        else if (key == "breakondamagetaken") cfg.breakOnDamageTaken = ParseBool(val, cfg.breakOnDamageTaken);
      } else if (section == "phantom") {
        if (key == "enableentryphantom") cfg.enableEntryPhantom = ParseBool(val, cfg.enableEntryPhantom);
        else if (key == "entryphantomduration") cfg.entryPhantomDuration = ParseFloat(val, cfg.entryPhantomDuration);
        else if (key == "useghosttrailsdefault") cfg.useGhostTrailsDefault = ParseBool(val, cfg.useGhostTrailsDefault);
        else if (key == "phantomcolorrgba") cfg.phantomColorRGBA = ParseRGBA(val, cfg.phantomColorRGBA);
        else if (key == "phantomintensity") cfg.phantomIntensity = ParseFloat(val, cfg.phantomIntensity);
        else if (key == "phantomrimpower") cfg.phantomRimPower = ParseFloat(val, cfg.phantomRimPower);
        else if (key == "enabledashghosts") cfg.enableDashGhosts = ParseBool(val, cfg.enableDashGhosts);
        else if (key == "dashghostcount") cfg.dashGhostCount = ParseUInt(val, cfg.dashGhostCount);
        else if (key == "dashghostinterval") cfg.dashGhostInterval = ParseFloat(val, cfg.dashGhostInterval);
        else if (key == "dashghostlifetime") cfg.dashGhostLifetime = ParseFloat(val, cfg.dashGhostLifetime);
        else if (key == "dashghostcolorrgba") cfg.dashGhostColorRGBA = ParseRGBA(val, cfg.dashGhostColorRGBA);
        else if (key == "dashghostintensity") cfg.dashGhostIntensity = ParseFloat(val, cfg.dashGhostIntensity);
        else if (key == "dashghostrimpower") cfg.dashGhostRimPower = ParseFloat(val, cfg.dashGhostRimPower);
      } else if (section == "detectioncircle") {
        if (key == "minradius") cfg.minRadius = ParseFloat(val, cfg.minRadius);
        else if (key == "maxradius") cfg.maxRadius = ParseFloat(val, cfg.maxRadius);
        else if (key == "baseradius") cfg.baseRadius = ParseFloat(val, cfg.baseRadius);
        else if (key == "sneakweight") cfg.sneakWeight = ParseFloat(val, cfg.sneakWeight);
        else if (key == "levelweight") cfg.levelWeight = ParseFloat(val, cfg.levelWeight);
        else if (key == "visionconeonly") cfg.visionConeOnly = ParseBool(val, cfg.visionConeOnly);
        else if (key == "mainvisionangledeg") cfg.mainVisionAngleDeg = ParseFloat(val, cfg.mainVisionAngleDeg);
        else if (key == "peripheralangledeg") cfg.peripheralAngleDeg = ParseFloat(val, cfg.peripheralAngleDeg);
        else if (key == "peripheralradiusmult") cfg.peripheralRadiusMult = ParseFloat(val, cfg.peripheralRadiusMult);
        else if (key == "backradiusmult") cfg.backRadiusMult = ParseFloat(val, cfg.backRadiusMult);
        else if (key == "highlevelthreshold") cfg.highLevelThreshold = ParseFloat(val, cfg.highLevelThreshold);
        else if (key == "highlevelradiusmult") cfg.highLevelRadiusMult = ParseFloat(val, cfg.highLevelRadiusMult);
        else if (key == "highalertradiusmult") cfg.highAlertRadiusMult = ParseFloat(val, cfg.highAlertRadiusMult);
        else if (key == "hardmaxmultiplier") cfg.hardMaxMultiplier = ParseFloat(val, cfg.hardMaxMultiplier);
        else if (key == "closeactivationratio") cfg.closeActivationRatio = ParseFloat(val, cfg.closeActivationRatio);
        else if (key == "closeactivationgraceseconds") cfg.closeActivationGraceSeconds = ParseFloat(val, cfg.closeActivationGraceSeconds);
        else if (key == "verticalupratio") cfg.verticalUpRatio = ParseFloat(val, cfg.verticalUpRatio);
        else if (key == "verticaldownratio") cfg.verticalDownRatio = ParseFloat(val, cfg.verticalDownRatio);
        else if (key == "enablehighgroundvision") cfg.enableHighGroundVision = ParseBool(val, cfg.enableHighGroundVision);
        else if (key == "highgroundmaxdrop") cfg.highGroundMaxDrop = ParseFloat(val, cfg.highGroundMaxDrop);
        else if (key == "highgroundrangeperdrop") cfg.highGroundRangePerDrop = ParseFloat(val, cfg.highGroundRangePerDrop);
        else if (key == "highgroundmaxrangemult") cfg.highGroundMaxRangeMult = ParseFloat(val, cfg.highGroundMaxRangeMult);
        else if (key == "highgrounddeadzoneslope") cfg.highGroundDeadZoneSlope = ParseFloat(val, cfg.highGroundDeadZoneSlope);
        else if (key == "rangedradiusmult") cfg.rangedRadiusMult = ParseFloat(val, cfg.rangedRadiusMult);
        else if (key == "scanradius") cfg.scanRadius = ParseFloat(val, cfg.scanRadius);
      } else if (section == "lighting") {
        if (key == "enabledynamiclighting") cfg.enableDynamicLighting = ParseBool(val, cfg.enableDynamicLighting);
        else if (key == "lightminlevel") cfg.lightMinLevel = ParseFloat(val, cfg.lightMinLevel);
        else if (key == "lightmaxlevel") cfg.lightMaxLevel = ParseFloat(val, cfg.lightMaxLevel);
        else if (key == "lightsmoothspeed") cfg.lightSmoothSpeed = ParseFloat(val, cfg.lightSmoothSpeed);
        else if (key == "lightradiusminmult") cfg.lightRadiusMinMult = ParseFloat(val, cfg.lightRadiusMinMult);
        else if (key == "lightradiusmaxmult") cfg.lightRadiusMaxMult = ParseFloat(val, cfg.lightRadiusMaxMult);
        else if (key == "lightfillminmult") cfg.lightFillMinMult = ParseFloat(val, cfg.lightFillMinMult);
        else if (key == "lightfillmaxmult") cfg.lightFillMaxMult = ParseFloat(val, cfg.lightFillMaxMult);
      } else if (section == "alertcone") {
        if (key == "conehalfangledeg") cfg.coneHalfAngleDeg = ParseFloat(val, cfg.coneHalfAngleDeg);
        else if (key == "basefillspeed") cfg.baseFillSpeed = ParseFloat(val, cfg.baseFillSpeed);
        else if (key == "decayspeed") cfg.decaySpeed = ParseFloat(val, cfg.decaySpeed);
        else if (key == "highalertspeedmult") cfg.highAlertSpeedMult = ParseFloat(val, cfg.highAlertSpeedMult);
        else if (key == "peripheralspeedmult") cfg.peripheralSpeedMult = ParseFloat(val, cfg.peripheralSpeedMult);
        else if (key == "backspeedmult") cfg.backSpeedMult = ParseFloat(val, cfg.backSpeedMult);
        else if (key == "sneakslowdownfactor") cfg.sneakSlowdownFactor = ParseFloat(val, cfg.sneakSlowdownFactor);
        else if (key == "maxproximitymult") cfg.maxProximityMult = ParseFloat(val, cfg.maxProximityMult);
        else if (key == "highgroundfarspeedmult") cfg.highGroundFarSpeedMult = ParseFloat(val, cfg.highGroundFarSpeedMult);
      } else if (section == "ambush") {
        if (key == "applysneakattack") cfg.applySneakAttack = ParseBool(val, cfg.applySneakAttack);
        else if (key == "requiredagger") cfg.requireDagger = ParseBool(val, cfg.requireDagger);
        else if (key == "enableshadowdash") cfg.enableShadowDash = ParseBool(val, cfg.enableShadowDash);
        else if (key == "shadowblinkallowoutofshroud") cfg.shadowBlinkAllowOutOfShroud = ParseBool(val, cfg.shadowBlinkAllowOutOfShroud);
        else if (key == "enableautofocus") cfg.enableAutoFocus = ParseBool(val, cfg.enableAutoFocus);
        else if (key == "autofocusduration") cfg.autoFocusDuration = ParseFloat(val, cfg.autoFocusDuration);
        else if (key == "autofocushysteresissec") cfg.autoFocusHysteresisSec = ParseFloat(val, cfg.autoFocusHysteresisSec);
        else if (key == "autofocusreadysound") cfg.autoFocusReadySound = ParseBool(val, cfg.autoFocusReadySound);
        else if (key == "shadowdashonholdhotkey") cfg.shadowDashOnHoldHotkey = ParseBool(val, cfg.shadowDashOnHoldHotkey);
        else if (key == "shadowdashholdduration") cfg.shadowDashHoldDuration = ParseFloat(val, cfg.shadowDashHoldDuration);
        else if (key == "shadowdashonattack") cfg.shadowDashOnAttack = ParseBool(val, cfg.shadowDashOnAttack);
        else if (key == "shadowblink") cfg.shadowBlink = ParseBool(val, cfg.shadowBlink);
        else if (key == "shadowblinkdelay") cfg.shadowBlinkDelay = ParseFloat(val, cfg.shadowBlinkDelay);
        else if (key == "ambushpairedbackstab") cfg.ambushPairedBackstab = ParseBool(val, cfg.ambushPairedBackstab);
        else if (key == "ambushpairedspeed") cfg.ambushPairedSpeed = ParseFloat(val, cfg.ambushPairedSpeed);
        else if (key == "shadowdashmaxdistance") cfg.shadowDashMaxDistance = ParseFloat(val, cfg.shadowDashMaxDistance);
        else if (key == "shadowblinkscalewithsneak") cfg.shadowBlinkScaleWithSneak = ParseBool(val, cfg.shadowBlinkScaleWithSneak);
        else if (key == "shadowblinkbaserangemeters") cfg.shadowBlinkBaseRangeMeters = ParseFloat(val, cfg.shadowBlinkBaseRangeMeters);
        else if (key == "shadowblinkrangepersneakmeters") cfg.shadowBlinkRangePerSneakMeters = ParseFloat(val, cfg.shadowBlinkRangePerSneakMeters);
        else if (key == "shadowblinkmaxrangemeters") cfg.shadowBlinkMaxRangeMeters = ParseFloat(val, cfg.shadowBlinkMaxRangeMeters);
        else if (key == "shadowblinkallowpartialcover") cfg.shadowBlinkAllowPartialCover = ParseBool(val, cfg.shadowBlinkAllowPartialCover);
        else if (key == "shadowdashcircleratio") cfg.shadowDashCircleRatio = ParseFloat(val, cfg.shadowDashCircleRatio);
        else if (key == "shadowdashstopoffset") cfg.shadowDashStopOffset = ParseFloat(val, cfg.shadowDashStopOffset);
        else if (key == "shadowdashspeed") cfg.shadowDashSpeed = ParseFloat(val, cfg.shadowDashSpeed);
        else if (key == "shadowdashdissolvealpha") cfg.shadowDashDissolveAlpha = ParseFloat(val, cfg.shadowDashDissolveAlpha);
        else if (key == "shadowdashfovboost") cfg.shadowDashFovBoost = ParseFloat(val, cfg.shadowDashFovBoost);
        else if (key == "shadowdashsound") cfg.shadowDashSound = ParseBool(val, cfg.shadowDashSound);
        else if (key == "ambushhitsound") cfg.ambushHitSound = ParseBool(val, cfg.ambushHitSound);
        else if (key == "ambushmuteambient") cfg.ambushMuteAmbient = ParseBool(val, cfg.ambushMuteAmbient);
        else if (key == "ambushmutekillmovesound") cfg.ambushMuteKillMoveSound = ParseBool(val, cfg.ambushMuteKillMoveSound);
        else if (key == "ambushslowmo") cfg.ambushSlowMo = ParseBool(val, cfg.ambushSlowMo);
        else if (key == "ambushslowworld") cfg.ambushSlowWorld = ParseFloat(val, cfg.ambushSlowWorld);
        else if (key == "ambushslowplayer") cfg.ambushSlowPlayer = ParseFloat(val, cfg.ambushSlowPlayer);
        else if (key == "ambushslowhold") cfg.ambushSlowHold = ParseFloat(val, cfg.ambushSlowHold);
        else if (key == "ambushsloweaseout") cfg.ambushSlowEaseOut = ParseFloat(val, cfg.ambushSlowEaseOut);
        else if (key == "ambushbackstabanim") cfg.ambushBackstabAnim = ParseBool(val, cfg.ambushBackstabAnim);
        else if (key == "ambushanimspeed") cfg.ambushAnimSpeed = ParseFloat(val, cfg.ambushAnimSpeed);
        else if (key == "ambushanimevent") cfg.ambushAnimEvent = std::string(val);
        else if (key == "ambushdamagemult") cfg.ambushDamageMult = ParseFloat(val, cfg.ambushDamageMult);
        else if (key == "immunebackstabmult") cfg.immuneBackstabMult = ParseFloat(val, cfg.immuneBackstabMult);
        else if (key == "ambushhitstop") cfg.ambushHitstop = ParseFloat(val, cfg.ambushHitstop);
        else if (key == "ambushslashvfx") cfg.ambushSlashVfx = ParseBool(val, cfg.ambushSlashVfx);
        else if (key == "shadowdashbehindtarget") cfg.shadowDashBehindTarget = ParseBool(val, cfg.shadowDashBehindTarget);
        else if (key == "ambushspell") cfg.ambushSpell = std::string(val);
        else if (key == "ambushbackstabstagger") cfg.ambushBackstabStagger = ParseBool(val, cfg.ambushBackstabStagger);
        else if (key == "ambushstaggermagnitude") cfg.ambushStaggerMagnitude = ParseFloat(val, cfg.ambushStaggerMagnitude);
        else if (key == "ambushstaggerbypassimmunity") cfg.ambushStaggerBypassImmunity = ParseBool(val, cfg.ambushStaggerBypassImmunity);
      } else if (section == "shadowdash") {
        if (key == "enableshadowdash") cfg.enableDirectionalDash = ParseBool(val, cfg.enableDirectionalDash);
        else if (key == "dashinputmode") cfg.dashInputMode = ParseUInt(val, cfg.dashInputMode);
        else if (key == "dashdoubletapwindowsec") cfg.dashDoubleTapWindowSec = ParseFloat(val, cfg.dashDoubleTapWindowSec);
        else if (key == "dashbufferwindowsec") cfg.dashBufferWindowSec = ParseFloat(val, cfg.dashBufferWindowSec);
        else if (key == "dashstaminacost") cfg.dashStaminaCost = ParseFloat(val, cfg.dashStaminaCost);
        else if (key == "dashpointcost") cfg.dashPointCost = ParseFloat(val, cfg.dashPointCost);
        else if (key == "dashdistance") cfg.dashDistance = ParseFloat(val, cfg.dashDistance);
        else if (key == "dashdurationsec") cfg.dashDurationSec = ParseFloat(val, cfg.dashDurationSec);
        else if (key == "dashcooldownsec") cfg.dashCooldownSec = ParseFloat(val, cfg.dashCooldownSec);
        else if (key == "dashpassthroughactors") cfg.dashPassThroughActors = ParseBool(val, cfg.dashPassThroughActors);
        else if (key == "dashdissolvealpha") cfg.dashDissolveAlpha = ParseFloat(val, cfg.dashDissolveAlpha);
      } else if (section == "reflexwindow") {
        if (key == "enablereflexwindow") cfg.enableReflexWindow = ParseBool(val, cfg.enableReflexWindow);
        else if (key == "reflexallowincombat") cfg.reflexAllowInCombat = ParseBool(val, cfg.reflexAllowInCombat);
        else if (key == "reflexdurationrealsec") cfg.reflexDurationRealSec = ParseFloat(val, cfg.reflexDurationRealSec);
        else if (key == "reflexworldtimescale") cfg.reflexWorldTimeScale = ParseFloat(val, cfg.reflexWorldTimeScale);
        else if (key == "reflexplayertimescale") cfg.reflexPlayerTimeScale = ParseFloat(val, cfg.reflexPlayerTimeScale);
        else if (key == "reflexcooldownsec") cfg.reflexCooldownSec = ParseFloat(val, cfg.reflexCooldownSec);
        else if (key == "reflexinstantfocusondetector") cfg.reflexInstantFocusOnDetector = ParseBool(val, cfg.reflexInstantFocusOnDetector);
        else if (key == "reflexfreezeothercones") cfg.reflexFreezeOtherCones = ParseBool(val, cfg.reflexFreezeOtherCones);
        else if (key == "reflexescapepersonalhighalert") cfg.reflexEscapePersonalHighAlert = ParseBool(val, cfg.reflexEscapePersonalHighAlert);
        else if (key == "reflexlocalduelonnonlethalhit") cfg.reflexLocalDuelOnNonLethalHit = ParseBool(val, cfg.reflexLocalDuelOnNonLethalHit);
      } else if (section == "nightblade") {
        if (key == "enableswordnightblade") cfg.enableSwordNightBlade = ParseBool(val, cfg.enableSwordNightBlade);
        else if (key == "allowswordsinshroud") cfg.allowSwordsInShroud = ParseBool(val, cfg.allowSwordsInShroud);
        else if (key == "allowtwohandedswords") cfg.allowTwoHandedSwords = ParseBool(val, cfg.allowTwoHandedSwords);
        else if (key == "nightbladeallowoutofshroud") cfg.nightBladeAllowOutOfShroud = ParseBool(val, cfg.nightBladeAllowOutOfShroud);
        else if (key == "nightbladecost") cfg.nightBladeCost = ParseFloat(val, cfg.nightBladeCost);
        else if (key == "nightbladedurationsec") cfg.nightBladeDurationSec = ParseFloat(val, cfg.nightBladeDurationSec);
        else if (key == "nightblademaxdurationsec") cfg.nightBladeMaxDurationSec = ParseFloat(val, cfg.nightBladeMaxDurationSec);
        else if (key == "nightbladeattackspeedbonus") cfg.nightBladeAttackSpeedBonus = ParseFloat(val, cfg.nightBladeAttackSpeedBonus);
        else if (key == "nightbladesteprangemeters") cfg.nightBladeStepRangeMeters = ParseFloat(val, cfg.nightBladeStepRangeMeters);
        else if (key == "nightbladestepstopoffset") cfg.nightBladeStepStopOffset = ParseFloat(val, cfg.nightBladeStepStopOffset);
        else if (key == "nightbladestepdurationsec") cfg.nightBladeStepDurationSec = ParseFloat(val, cfg.nightBladeStepDurationSec);
        else if (key == "nightbladecleaverangemeters") cfg.nightBladeCleaveRangeMeters = ParseFloat(val, cfg.nightBladeCleaveRangeMeters);
        else if (key == "nightbladecleaveangledeg") cfg.nightBladeCleaveAngleDeg = ParseFloat(val, cfg.nightBladeCleaveAngleDeg);
        else if (key == "nightbladecleavedamagemult") cfg.nightBladeCleaveDamageMult = ParseFloat(val, cfg.nightBladeCleaveDamageMult);
        else if (key == "nightbladecleaveappliesmark") cfg.nightBladeCleaveAppliesMark = ParseBool(val, cfg.nightBladeCleaveAppliesMark);
        else if (key == "nightbladeextendonmarkedsec") cfg.nightBladeExtendOnMarkedSec = ParseFloat(val, cfg.nightBladeExtendOnMarkedSec);
        else if (key == "nightbladestaminaonhit") cfg.nightBladeStaminaOnHit = ParseFloat(val, cfg.nightBladeStaminaOnHit);
        else if (key == "nightbladecdreduceonhitsec") cfg.nightBladeCdReduceOnHitSec = ParseFloat(val, cfg.nightBladeCdReduceOnHitSec);
        else if (key == "nightbladevanishkillsrequired") cfg.nightBladeVanishKillsRequired = ParseUInt(val, cfg.nightBladeVanishKillsRequired);
        else if (key == "nightbladeautovanish") cfg.nightBladeAutoVanish = ParseBool(val, cfg.nightBladeAutoVanish);
        else if (key == "nightbladevisualarcs") cfg.nightBladeVisualArcs = ParseBool(val, cfg.nightBladeVisualArcs);
      } else if (section == "darkmist") {
        if (key == "enabledarkmist") cfg.enableDarkMist = ParseBool(val, cfg.enableDarkMist);
        else if (key == "darkmistradius") cfg.darkMistRadius = ParseFloat(val, cfg.darkMistRadius);
        else if (key == "darkmistdurationsec") cfg.darkMistDurationSec = ParseFloat(val, cfg.darkMistDurationSec);
        else if (key == "darkmistmaxclouds") cfg.darkMistMaxClouds = ParseUInt(val, cfg.darkMistMaxClouds);
        else if (key == "darkmistinsideradiusmult") cfg.darkMistInsideRadiusMult = ParseFloat(val, cfg.darkMistInsideRadiusMult);
        else if (key == "darkmistclosevisionradius") cfg.darkMistCloseVisionRadius = ParseFloat(val, cfg.darkMistCloseVisionRadius);
        else if (key == "darkmistvolumetric") cfg.darkMistVolumetric = ParseBool(val, cfg.darkMistVolumetric);
        else if (key == "darkmistdensity") cfg.darkMistDensity = ParseFloat(val, cfg.darkMistDensity);
        else if (key == "darkmistmaxopacity") cfg.darkMistMaxOpacity = ParseFloat(val, cfg.darkMistMaxOpacity);
        else if (key == "darkmistclearbubbleradius") cfg.darkMistClearBubbleRadius = ParseFloat(val, cfg.darkMistClearBubbleRadius);
        else if (key == "darkmistcolorrgba") cfg.darkMistColorRGBA = ParseRGBA(val, cfg.darkMistColorRGBA);
        else if (key == "darkmistcastonholdhotkey") cfg.darkMistCastOnHoldHotkey = ParseBool(val, cfg.darkMistCastOnHoldHotkey);
        else if (key == "darkmistholdduration") cfg.darkMistHoldDuration = ParseFloat(val, cfg.darkMistHoldDuration);
        else if (key == "darkmistcastcost") cfg.darkMistCastCost = ParseFloat(val, cfg.darkMistCastCost);
        else if (key == "darkmistcastcooldownsec") cfg.darkMistCastCooldownSec = ParseFloat(val, cfg.darkMistCastCooldownSec);
        else if (key == "darkmistcastallowoutofshroud") cfg.darkMistCastAllowOutOfShroud = ParseBool(val, cfg.darkMistCastAllowOutOfShroud);
        else if (key == "darkmisthotkeyscancode") cfg.darkMistHotkeyScanCode = ParseUInt(val, cfg.darkMistHotkeyScanCode);
        else if (key == "darkmiststrongburststagger") cfg.darkMistStrongBurstStagger = ParseBool(val, cfg.darkMistStrongBurstStagger);
        else if (key == "darkmiststrongburststaggermag") cfg.darkMistStrongBurstStaggerMag = ParseFloat(val, cfg.darkMistStrongBurstStaggerMag);
        else if (key == "darkmiststrongturnspeedmult") cfg.darkMistStrongTurnSpeedMult = ParseFloat(val, cfg.darkMistStrongTurnSpeedMult);
        else if (key == "darkmiststrongenableambush") cfg.darkMistStrongEnableAmbush = ParseBool(val, cfg.darkMistStrongEnableAmbush);
        else if (key == "darkmiststrongambushicdsec") cfg.darkMistStrongAmbushIcdSec = ParseFloat(val, cfg.darkMistStrongAmbushIcdSec);
        else if (key == "darkmistweakonkill") cfg.darkMistWeakOnKill = ParseBool(val, cfg.darkMistWeakOnKill);
        else if (key == "darkmistweakondash") cfg.darkMistWeakOnDash = ParseBool(val, cfg.darkMistWeakOnDash);
        else if (key == "darkmistweakradius") cfg.darkMistWeakRadius = ParseFloat(val, cfg.darkMistWeakRadius);
        else if (key == "darkmistweakdurationsec") cfg.darkMistWeakDurationSec = ParseFloat(val, cfg.darkMistWeakDurationSec);
        else if (key == "darkmistweakdensitymult") cfg.darkMistWeakDensityMult = ParseFloat(val, cfg.darkMistWeakDensityMult);
      } else if (section == "shadowmark") {
        if (key == "enableturnslowmark") cfg.enableTurnSlowMark = ParseBool(val, cfg.enableTurnSlowMark);
        else if (key == "markonlyfrombehind") cfg.markOnlyFromBehind = ParseBool(val, cfg.markOnlyFromBehind);
        else if (key == "markduration") cfg.markDuration = ParseFloat(val, cfg.markDuration);
        else if (key == "markscalewithsneak") cfg.markScaleWithSneak = ParseBool(val, cfg.markScaleWithSneak);
        else if (key == "markdurationmin") cfg.markDurationMin = ParseFloat(val, cfg.markDurationMin);
        else if (key == "markdurationmax") cfg.markDurationMax = ParseFloat(val, cfg.markDurationMax);
        else if (key == "markarmorshredmin") cfg.markArmorShredMin = ParseFloat(val, cfg.markArmorShredMin);
        else if (key == "markarmorshredmax") cfg.markArmorShredMax = ParseFloat(val, cfg.markArmorShredMax);
        else if (key == "markincomingstaggermult") cfg.markIncomingStaggerMult = ParseFloat(val, cfg.markIncomingStaggerMult);
        else if (key == "markturnspeedmult") cfg.markTurnSpeedMult = ParseFloat(val, cfg.markTurnSpeedMult);
        else if (key == "markmaxturndegpersec") cfg.markMaxTurnDegPerSec = ParseFloat(val, cfg.markMaxTurnDegPerSec);
        else if (key == "markbackstabdamagemult") cfg.markBackstabDamageMult = ParseFloat(val, cfg.markBackstabDamageMult);
        else if (key == "enablemarkvisual") cfg.enableMarkVisual = ParseBool(val, cfg.enableMarkVisual);
      } else if (section == "shadowpoints") {
        if (key == "enableshadowpoints") cfg.enableShadowPoints = ParseBool(val, cfg.enableShadowPoints);
        else if (key == "maxshadowpoints") cfg.maxShadowPoints = ParseFloat(val, cfg.maxShadowPoints);
        else if (key == "shadowscalemaxwithsneak") cfg.shadowScaleMaxWithSneak = ParseBool(val, cfg.shadowScaleMaxWithSneak);
        else if (key == "shadowpointspershard") cfg.shadowPointsPerShard = ParseFloat(val, cfg.shadowPointsPerShard);
        else if (key == "shadowbaseshards") cfg.shadowBaseShards = ParseUInt(val, cfg.shadowBaseShards);
        else if (key == "shadowmaxshards") cfg.shadowMaxShards = ParseUInt(val, cfg.shadowMaxShards);
        else if (key == "shadowsneakpershard") cfg.shadowSneakPerShard = ParseFloat(val, cfg.shadowSneakPerShard);
        else if (key == "shadowregenoutofcombat") cfg.shadowRegenOutOfCombat = ParseFloat(val, cfg.shadowRegenOutOfCombat);
        else if (key == "shadowregenincombat") cfg.shadowRegenInCombat = ParseFloat(val, cfg.shadowRegenInCombat);
        else if (key == "shroudentercostincombat") cfg.shroudEnterCostInCombat = ParseFloat(val, cfg.shroudEnterCostInCombat);
        else if (key == "shroudminpointsincombat") cfg.shroudMinPointsInCombat = ParseFloat(val, cfg.shroudMinPointsInCombat);
        else if (key == "shrouddrainpersecincombat") cfg.shroudDrainPerSecInCombat = ParseFloat(val, cfg.shroudDrainPerSecInCombat);
        else if (key == "shrouddraingracesec") cfg.shroudDrainGraceSec = ParseFloat(val, cfg.shroudDrainGraceSec);
        else if (key == "shadowblinkcost") cfg.shadowBlinkCost = ParseFloat(val, cfg.shadowBlinkCost);
        else if (key == "shadowgainonkill") cfg.shadowGainOnKill = ParseFloat(val, cfg.shadowGainOnKill);
        else if (key == "shadowgainonhit") cfg.shadowGainOnHit = ParseFloat(val, cfg.shadowGainOnHit);
        else if (key == "freeshroudonmarkedkill") cfg.freeShroudOnMarkedKill = ParseBool(val, cfg.freeShroudOnMarkedKill);
        else if (key == "freeshroudonambushoneshot") cfg.freeShroudOnAmbushOneShot = ParseBool(val, cfg.freeShroudOnAmbushOneShot);
        else if (key == "autoentershroudonmarkedkill") cfg.autoEnterShroudOnMarkedKill = ParseBool(val, cfg.autoEnterShroudOnMarkedKill);
        else if (key == "autoshroudgracesec") cfg.autoShroudGraceSec = ParseFloat(val, cfg.autoShroudGraceSec);
        else if (key == "autoshroudattackgracesec") cfg.autoShroudAttackGraceSec = ParseFloat(val, cfg.autoShroudAttackGraceSec);
        else if (key == "freeshroudwindowsec") cfg.freeShroudWindowSec = ParseFloat(val, cfg.freeShroudWindowSec);
        else if (key == "shadowgainambushkillbonus") cfg.shadowGainAmbushKillBonus = ParseFloat(val, cfg.shadowGainAmbushKillBonus);
        else if (key == "shadowgainonbackstabhit") cfg.shadowGainOnBackstabHit = ParseFloat(val, cfg.shadowGainOnBackstabHit);
        else if (key == "shadowgainonmarkedhit") cfg.shadowGainOnMarkedHit = ParseFloat(val, cfg.shadowGainOnMarkedHit);
        else if (key == "shadowgainonmarkedbackstabhit") cfg.shadowGainOnMarkedBackstabHit = ParseFloat(val, cfg.shadowGainOnMarkedBackstabHit);
        else if (key == "markedbackstabcdreducesec") cfg.markedBackstabCdReduceSec = ParseFloat(val, cfg.markedBackstabCdReduceSec);
        else if (key == "shadowhitgainicdsec") cfg.shadowHitGainIcdSec = ParseFloat(val, cfg.shadowHitGainIcdSec);
        else if (key == "shadowgainondodge") cfg.shadowGainOnDodge = ParseFloat(val, cfg.shadowGainOnDodge);
        else if (key == "shadowdodgeenemyradius") cfg.shadowDodgeEnemyRadius = ParseFloat(val, cfg.shadowDodgeEnemyRadius);
        else if (key == "shadowdodgegainicdsec") cfg.shadowDodgeGainIcdSec = ParseFloat(val, cfg.shadowDodgeGainIcdSec);
      } else if (section == "triggers") {
        if (key == "hotkeyscancode") cfg.hotkeyScanCode = ParseUInt(val, cfg.hotkeyScanCode);
        else if (key == "hotkeycancancelshroud") cfg.hotkeyCanCancelShroud = ParseBool(val, cfg.hotkeyCanCancelShroud);
        else if (key == "shroudcancelholdduration") cfg.shroudCancelHoldDuration = ParseFloat(val, cfg.shroudCancelHoldDuration);
      } else if (section == "visual") {
        if (key == "enablerenderer") cfg.enableRenderer = ParseBool(val, cfg.enableRenderer);
        else if (key == "renderermode") cfg.rendererMode = std::string(val);
        else if (key == "usecustomwidgeticons") cfg.useCustomWidgetIcons = ParseBool(val, cfg.useCustomWidgetIcons);
        else if (key == "tintcustomicons") cfg.tintCustomIcons = ParseBool(val, cfg.tintCustomIcons);
        else if (key == "enablehuddpiscale") cfg.enableHudDpiScale = ParseBool(val, cfg.enableHudDpiScale);
        else if (key == "ambushmarkscale") cfg.ambushMarkScale = ParseFloat(val, cfg.ambushMarkScale);
        else if (key == "shadowmarkscale") cfg.shadowMarkScale = ParseFloat(val, cfg.shadowMarkScale);
        else if (key == "enabledarkmistcooldownwidget") cfg.enableDarkMistCooldownWidget = ParseBool(val, cfg.enableDarkMistCooldownWidget);
        else if (key == "enableshadowworld") cfg.enableShadowWorld = ParseBool(val, cfg.enableShadowWorld);
        else if (key == "shadowworlddesaturation") cfg.shadowWorldDesaturation = ParseFloat(val, cfg.shadowWorldDesaturation);
        else if (key == "shadowworlddarken") cfg.shadowWorldDarken = ParseFloat(val, cfg.shadowWorldDarken);
        else if (key == "shadowworldtintrgba") cfg.shadowWorldTintRGBA = ParseRGBA(val, cfg.shadowWorldTintRGBA);
        else if (key == "circlelightintensity") cfg.circleLightIntensity = ParseFloat(val, cfg.circleLightIntensity);
        else if (key == "neutralnpcconealpha") cfg.neutralNpcConeAlpha = ParseFloat(val, cfg.neutralNpcConeAlpha);
        else if (key == "enablevignette") cfg.enableVignette = ParseBool(val, cfg.enableVignette);
        else if (key == "vignettestrength") cfg.vignetteStrength = ParseFloat(val, cfg.vignetteStrength);
        else if (key == "enableambushmark") cfg.enableAmbushMark = ParseBool(val, cfg.enableAmbushMark);
        else if (key == "enableoffscreenindicators") cfg.enableOffscreenIndicators = ParseBool(val, cfg.enableOffscreenIndicators);
        else if (key == "enablehudtimer") cfg.enableHudTimer = ParseBool(val, cfg.enableHudTimer);
        else if (key == "enabledetectioneyewidget") cfg.enableDetectionEyeWidget = ParseBool(val, cfg.enableDetectionEyeWidget);
        else if (key == "detectioneyeautohide") cfg.detectionEyeAutoHide = ParseBool(val, cfg.detectionEyeAutoHide);
        else if (key == "detectioneyeposx") cfg.detectionEyePosX = ParseFloat(val, cfg.detectionEyePosX);
        else if (key == "detectioneyeposy") cfg.detectionEyePosY = ParseFloat(val, cfg.detectionEyePosY);
        else if (key == "detectioneyescale") cfg.detectionEyeScale = ParseFloat(val, cfg.detectionEyeScale);
        else if (key == "enableshadowpointswidget") cfg.enableShadowPointsWidget = ParseBool(val, cfg.enableShadowPointsWidget);
        else if (key == "shadowwidgetautohide") cfg.shadowWidgetAutoHide = ParseBool(val, cfg.shadowWidgetAutoHide);
        else if (key == "shadowwidgetposx") cfg.shadowWidgetPosX = ParseFloat(val, cfg.shadowWidgetPosX);
        else if (key == "shadowwidgetposy") cfg.shadowWidgetPosY = ParseFloat(val, cfg.shadowWidgetPosY);
        else if (key == "shadowwidgetscale") cfg.shadowWidgetScale = ParseFloat(val, cfg.shadowWidgetScale);
        else if (key == "circlesegments") cfg.circleSegments = ParseUInt(val, cfg.circleSegments);
        else if (key == "groundsamplepoints") cfg.groundSamplePoints = ParseUInt(val, cfg.groundSamplePoints);
        else if (key == "circlecolorrgba") cfg.circleColorRGBA = ParseRGBA(val, cfg.circleColorRGBA);
        else if (key == "highalertcirclecolorrgba") cfg.highAlertCircleColorRGBA = ParseRGBA(val, cfg.highAlertCircleColorRGBA);
        else if (key == "conecolorrgba") cfg.coneColorRGBA = ParseRGBA(val, cfg.coneColorRGBA);
      } else if (section == "general") {
        if (key == "loglevel") cfg.logLevel = std::string(val);
      }
    }

    SanitizeConfig(cfg);
    return cfg;
  }

  OpenStealthConfig LoadConfigFromFile(const std::filesystem::path& path)
  {
    std::ifstream file(path);
    if (!file.is_open()) {
      OpenStealthConfig defaults{};
      SanitizeConfig(defaults);
      return defaults;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return ParseIniConfig(buffer.str());
  }
}  // namespace SITD::Domain
