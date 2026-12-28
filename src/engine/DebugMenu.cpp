#include "PCH.h"
#include "engine/DebugMenu.h"

#include "engine/SMFBridge.h"
#include "engine/VolumetricMistPass.h"
#include "engine/WidgetIconAtlas.h"

namespace SITD::Engine
{
  namespace
  {
    bool                         g_registered{false};
    Domain::OpenStealthConfig    g_uiConfig{};
    Domain::OpenStealthConfig    g_initialConfig{};
    DebugMenu::OnConfigChangedFn g_onChanged{};
    DebugMenu::GetStatusFn       g_getStatus{};

    void RenderDebugMenu()
    {
      const auto& api = SMF::GetApi();
      if (!api.available) return;

      api.text("Shadows in the Darkness - Shroud of Shadow (v0.1.0)");
      if (g_getStatus) {
        const auto  st       = g_getStatus();
        const char* eyeLabel = (st.detectionEyeState == 2u) ? "DETECTED" : ((st.detectionEyeState == 1u) ? "LOST" : "HIDDEN");
        if (g_uiConfig.enableSwordNightBlade || st.nightBladeActive) {
          api.text(
            "Status: %s%s%s%s | Eye: %s | Shadow: %.0f/%.0f (%u) | Light: %.0f (%.2fx) | Rem: %.1fs | CD: %.1fs | NB: %.1fs (%u) | ReflexCD: %.1fs | Mist: %u | Threat: %.0f%% | NPCs: %u",
            st.isActive ? "ACTIVE" : "Inactive",
            st.freeShroudReady ? " [FREE]" : "",
            st.reflexActive ? " [REFLEX]" : "",
            st.nightBladeActive ? " [NIGHTBLADE]" : "",
            eyeLabel,
            st.shadowPoints,
            st.maxShadowPoints,
            st.shadowShardCount,
            st.lightLevel,
            st.lightRadiusMult,
            st.remainingDuration,
            st.remainingCooldown,
            st.nightBladeRemaining,
            st.nightBladeKills,
            st.reflexCooldown,
            st.activeMistCount,
            st.maxThreatProgress * 100.0f,
            st.trackedEnemyCount);
        } else {
          api.text(
            "Status: %s%s%s | Eye: %s | Shadow: %.0f/%.0f (%u) | Light: %.0f (%.2fx) | Rem: %.1fs | CD: %.1fs | ReflexCD: %.1fs | Mist: %u | Threat: %.0f%% | NPCs: %u",
            st.isActive ? "ACTIVE" : "Inactive",
            st.freeShroudReady ? " [FREE]" : "",
            st.reflexActive ? " [REFLEX]" : "",
            eyeLabel,
            st.shadowPoints,
            st.maxShadowPoints,
            st.shadowShardCount,
            st.lightLevel,
            st.lightRadiusMult,
            st.remainingDuration,
            st.remainingCooldown,
            st.reflexCooldown,
            st.activeMistCount,
            st.maxThreatProgress * 100.0f,
            st.trackedEnemyCount);
        }
      }
      api.separator();

      bool changed = false;

      if (api.collapsingHeader("Shroud of Shadow", SMF::kTreeNodeDefaultOpen)) {
        changed |= api.sliderFloat("Duration (s, OOC, 0 = Unlimited)", &g_uiConfig.duration, 0.0f, 120.0f, "%.1f", 0);
        changed |= api.sliderFloat("Combat Duration (s, 0 = Unlimited)", &g_uiConfig.combatDuration, 0.0f, 120.0f, "%.1f", 0);
        changed |= api.sliderFloat("Cooldown (s, Out of Combat)", &g_uiConfig.cooldown, 0.0f, 60.0f, "%.1f", 0);
        changed |= api.sliderFloat("Combat Cooldown (s)", &g_uiConfig.combatCooldown, 0.0f, 60.0f, "%.1f", 0);
        if (g_uiConfig.cooldown > 0.0f || g_uiConfig.combatCooldown > 0.0f) {
          changed |= api.checkbox("Pause Cooldown While Active", &g_uiConfig.pauseCooldownWhileActive);
          changed |= api.checkbox("Cooldown On Timer Expired", &g_uiConfig.cooldownOnTimerExpired);
          changed |= api.checkbox("Reset Cooldown On Kill", &g_uiConfig.resetCooldownOnKill);
        }
        changed |= api.sliderFloat("Speed Bonus (%)", &g_uiConfig.speedBonus, 0.0f, 150.0f, "%.0f%%", 0);
        changed |= api.sliderFloat("Player Opacity", &g_uiConfig.playerStealthAlpha, 0.05f, 1.0f, "%.2f", 0);
        changed |= api.checkbox("Shadow Body Shader (DA02ArmorShadow)", &g_uiConfig.shadowEffectShader);
        changed |= api.checkbox("Count As Sneaking (Perks/Effects/Scripts)", &g_uiConfig.countAsSneaking);
        changed |= api.checkbox("Require Lost Sight To Enter", &g_uiConfig.requireLostSightToEnter);
        if (g_uiConfig.requireLostSightToEnter) {
          changed |= api.sliderFloat("Lost Sight Delay (s)", &g_uiConfig.lostSightDelaySec, 0.0f, 5.0f, "%.2f", 0);
        }
        changed |= api.sliderFloat("High Alert Duration (s)", &g_uiConfig.highAlertDuration, 0.0f, 30.0f, "%.1f", 0);

        api.separator();

        // Unified Dagger-Only toggle synchronizes entry, equip, attack, and ambush dagger gates without 4 duplicate checkboxes.
        bool daggerOnly = g_uiConfig.requireDaggerToEnter && g_uiConfig.breakOnEquipNonDagger &&
                          g_uiConfig.breakOnNonDaggerAttack && g_uiConfig.requireDagger;
        if (api.checkbox("Dagger-Only Mode", &daggerOnly)) {
          g_uiConfig.requireDaggerToEnter   = daggerOnly;
          g_uiConfig.breakOnEquipNonDagger  = daggerOnly;
          g_uiConfig.breakOnNonDaggerAttack = daggerOnly;
          g_uiConfig.requireDagger          = daggerOnly;
          changed                           = true;
        }
        if (!daggerOnly) {
          changed |= api.checkbox("Require Dagger To Enter", &g_uiConfig.requireDaggerToEnter);
          changed |= api.checkbox("Break On Equip Non-Dagger", &g_uiConfig.breakOnEquipNonDagger);
          changed |= api.checkbox("Break On Non-Dagger Attack", &g_uiConfig.breakOnNonDaggerAttack);
          changed |= api.checkbox("Require Dagger For Ambush", &g_uiConfig.requireDagger);
        }

        changed |= api.checkbox("Hotkey Can Cancel Shroud", &g_uiConfig.hotkeyCanCancelShroud);
        changed |= api.sliderFloat("Hold X To Cancel Shroud (s, 0 = Off)", &g_uiConfig.shroudCancelHoldDuration, 0.0f, 5.0f, "%.2f", 0);
        changed |= api.checkbox("Break On Air Dagger Swing", &g_uiConfig.breakOnAirDaggerSwing);
        changed |= api.checkbox("Break On Sprint", &g_uiConfig.breakOnSprint);
        changed |= api.checkbox("Break On Spell Cast", &g_uiConfig.breakOnSpellCast);
        changed |= api.checkbox("Break On Activate", &g_uiConfig.breakOnActivate);
        changed |= api.checkbox("Break On Damage Taken", &g_uiConfig.breakOnDamageTaken);
      }

      if (api.collapsingHeader("Ambush & Shadow Blink", SMF::kTreeNodeDefaultOpen)) {
        changed |= api.checkbox("Apply Standing Sneak Attack (Vanilla/Requiem)", &g_uiConfig.applySneakAttack);
        changed |= api.sliderFloat("Ambush Extra Damage Mult", &g_uiConfig.ambushDamageMult, 0.25f, 5.0f, "%.2fx", 0);
        changed |= api.sliderFloat("Immune Backstab Mult (No Crit)", &g_uiConfig.immuneBackstabMult, 1.0f, 5.0f, "%.2fx", 0);
        changed |= api.sliderFloat("Ambush Hitstop (s)", &g_uiConfig.ambushHitstop, 0.0f, 0.25f, "%.3f", 0);
        changed |= api.checkbox("Ambush Slash VFX (ssex)", &g_uiConfig.ambushSlashVfx);
        changed |= api.checkbox("Backstab Stagger", &g_uiConfig.ambushBackstabStagger);
        if (g_uiConfig.ambushBackstabStagger) {
          changed |= api.sliderFloat("Stagger Strength", &g_uiConfig.ambushStaggerMagnitude, 0.10f, 1.00f, "%.2f", 0);
          changed |= api.checkbox("Bypass Stagger Immunity Perks", &g_uiConfig.ambushStaggerBypassImmunity);
        }

        api.separator();
        changed |= api.checkbox("Enable Shadow Blink / Rush", &g_uiConfig.enableShadowDash);
        if (g_uiConfig.enableShadowDash) {
          changed |= api.checkbox("Allow Blink Outside Shroud", &g_uiConfig.shadowBlinkAllowOutOfShroud);
          changed |= api.checkbox("Auto-Focus (Passive Ring + Short X)", &g_uiConfig.enableAutoFocus);
          if (g_uiConfig.enableAutoFocus) {
            changed |= api.sliderFloat("Auto-Focus Duration (s)", &g_uiConfig.autoFocusDuration, 0.10f, 3.0f, "%.2f", 0);
            changed |= api.sliderFloat("Auto-Focus Hysteresis (s)", &g_uiConfig.autoFocusHysteresisSec, 0.0f, 0.50f, "%.2f", 0);
            changed |= api.checkbox("Auto-Focus Ready Sound", &g_uiConfig.autoFocusReadySound);
          } else {
            changed |= api.checkbox("Hold Hotkey To Blink (Charge Ring)", &g_uiConfig.shadowDashOnHoldHotkey);
            if (g_uiConfig.shadowDashOnHoldHotkey) {
              changed |= api.sliderFloat("Hold Charge Duration (s)", &g_uiConfig.shadowDashHoldDuration, 0.10f, 3.0f, "%.2f", 0);
            }
          }
          changed |= api.checkbox("Trigger Blink On Normal Attack", &g_uiConfig.shadowDashOnAttack);
          changed |= api.checkbox("Shadow Blink (Teleport)", &g_uiConfig.shadowBlink);
          if (g_uiConfig.shadowBlink) {
            changed |= api.sliderFloat("Blink Vanish Delay (s)", &g_uiConfig.shadowBlinkDelay, 0.0f, 0.60f, "%.2f", 0);
          } else {
            changed |= api.sliderFloat("Rush Speed (u/s)", &g_uiConfig.shadowDashSpeed, 400.0f, 5000.0f, "%.0f", 0);
          }
          if (!g_uiConfig.shadowBlink || g_uiConfig.shadowBlinkDelay > 0.01f) {
            changed |= api.sliderFloat("Vanish Opacity", &g_uiConfig.shadowDashDissolveAlpha, 0.02f, 1.0f, "%.2f", 0);
          }

          changed |= api.checkbox("Allow Blink Over Low Cover (Blocked By Walls)", &g_uiConfig.shadowBlinkAllowPartialCover);
          changed |= api.checkbox("Scale Blink Range With Sneak", &g_uiConfig.shadowBlinkScaleWithSneak);
          if (g_uiConfig.shadowBlinkScaleWithSneak) {
            changed |= api.sliderFloat("Blink Base Range (m)", &g_uiConfig.shadowBlinkBaseRangeMeters, 1.0f, 60.0f, "%.1fm", 0);
            changed |= api.sliderFloat("Blink +Range / Sneak (m)", &g_uiConfig.shadowBlinkRangePerSneakMeters, 0.0f, 2.0f, "%.2fm", 0);
            changed |= api.sliderFloat("Blink Max Range (m)", &g_uiConfig.shadowBlinkMaxRangeMeters, g_uiConfig.shadowBlinkBaseRangeMeters, 100.0f, "%.1fm", 0);
          } else {
            changed |= api.sliderFloat("Max Strike Distance", &g_uiConfig.shadowDashMaxDistance, 100.0f, 1500.0f, "%.0f", 0);
          }
          changed |= api.sliderFloat("Stop Offset Behind Target", &g_uiConfig.shadowDashStopOffset, 40.0f, 200.0f, "%.0f", 0);
          changed |= api.checkbox("Blink Behind Target", &g_uiConfig.shadowDashBehindTarget);
          changed |= api.sliderFloat("Blink FOV Kick (deg)", &g_uiConfig.shadowDashFovBoost, 0.0f, 25.0f, "%.1f", 0);

          api.separator();
          changed |= api.checkbox("Non-Lethal Paired Backstab", &g_uiConfig.ambushPairedBackstab);
          if (g_uiConfig.ambushPairedBackstab) {
            changed |= api.sliderFloat("Paired Backstab Speed", &g_uiConfig.ambushPairedSpeed, 0.5f, 4.0f, "%.2fx", 0);
          }

          changed |= api.checkbox("Cinematic Slow-Mo", &g_uiConfig.ambushSlowMo);
          if (g_uiConfig.ambushSlowMo) {
            changed |= api.sliderFloat("Slow-Mo World Speed", &g_uiConfig.ambushSlowWorld, 0.05f, 1.0f, "%.2fx", 0);
            changed |= api.sliderFloat("Slow-Mo Player Speed", &g_uiConfig.ambushSlowPlayer, 0.25f, 2.0f, "%.2fx", 0);
            changed |= api.sliderFloat("Slow-Mo Hold (s)", &g_uiConfig.ambushSlowHold, 0.0f, 1.5f, "%.2f", 0);
            changed |= api.sliderFloat("Slow-Mo Ease-Out (s)", &g_uiConfig.ambushSlowEaseOut, 0.0f, 1.5f, "%.2f", 0);
          }

          changed |= api.checkbox("Fallback Strike Anim (Creatures)", &g_uiConfig.ambushBackstabAnim);
          if (g_uiConfig.ambushBackstabAnim) {
            changed |= api.sliderFloat("Fallback Anim Speed", &g_uiConfig.ambushAnimSpeed, 0.5f, 3.5f, "%.2fx", 0);
          }
        }
      }

      if (api.collapsingHeader("Shadow Dash (X + X)", 0)) {
        changed |= api.checkbox("Enable Directional Shadow Dash", &g_uiConfig.enableDirectionalDash);
        if (g_uiConfig.enableDirectionalDash) {
          bool modeB = (g_uiConfig.dashInputMode != 0u);
          if (api.checkbox("Variant B (Micro-Buffer X+X Override)", &modeB)) {
            g_uiConfig.dashInputMode = modeB ? 1u : 0u;
            changed                  = true;
          }
          changed |= api.sliderFloat("Double-Tap Window (s)", &g_uiConfig.dashDoubleTapWindowSec, 0.10f, 0.60f, "%.2f", 0);
          if (modeB) {
            changed |= api.sliderFloat("Focus Micro-Buffer (s)", &g_uiConfig.dashBufferWindowSec, 0.05f, 0.35f, "%.2f", 0);
          }
          changed |= api.sliderFloat("Dash Stamina Cost", &g_uiConfig.dashStaminaCost, 0.0f, 500.0f, "%.0f", 0);
          changed |= api.sliderFloat("Dash Cost (Shadow Points)", &g_uiConfig.dashPointCost, 0.0f, 100.0f, "%.0f", 0);
          changed |= api.sliderFloat("Dash Distance (u)", &g_uiConfig.dashDistance, 100.0f, 900.0f, "%.0f", 0);
          changed |= api.sliderFloat("Dash Duration / Pause (s)", &g_uiConfig.dashDurationSec, 0.08f, 0.60f, "%.2f", 0);
          changed |= api.sliderFloat("Dash Cooldown (s)", &g_uiConfig.dashCooldownSec, 0.0f, 10.0f, "%.2f", 0);
          changed |= api.checkbox("Pass Through Actors", &g_uiConfig.dashPassThroughActors);
          changed |= api.sliderFloat("Dash Dissolve Opacity", &g_uiConfig.dashDissolveAlpha, 0.02f, 1.0f, "%.2f", 0);
        }
      }

      if (api.collapsingHeader("Reflex Window (Last Chance)", 0)) {
        changed |= api.checkbox("Enable Reflex Window", &g_uiConfig.enableReflexWindow);
        if (g_uiConfig.enableReflexWindow) {
          changed |= api.checkbox("Allow In Combat (Searching)", &g_uiConfig.reflexAllowInCombat);
          changed |= api.sliderFloat("Reflex Duration (s, Real-Time)", &g_uiConfig.reflexDurationRealSec, 0.20f, 5.0f, "%.2f", 0);
          changed |= api.sliderFloat("World Time Scale", &g_uiConfig.reflexWorldTimeScale, 0.05f, 0.90f, "%.2fx", 0);
          changed |= api.sliderFloat("Player Time Scale", &g_uiConfig.reflexPlayerTimeScale, 0.20f, 1.50f, "%.2fx", 0);
          changed |= api.sliderFloat("Reflex Cooldown (s)", &g_uiConfig.reflexCooldownSec, 0.0f, 180.0f, "%.1f", 0);
          changed |= api.checkbox("Instant Focus On Spotter", &g_uiConfig.reflexInstantFocusOnDetector);
          changed |= api.checkbox("Freeze Other Cones", &g_uiConfig.reflexFreezeOtherCones);
          changed |= api.checkbox("Personal High Alert On Escape", &g_uiConfig.reflexEscapePersonalHighAlert);
          changed |= api.checkbox("Local 1v1 Duel On Non-Lethal Hit", &g_uiConfig.reflexLocalDuelOnNonLethalHit);
        }
      }

      if (api.collapsingHeader("NightBlade (Sword Archetype - Shelved)", 0)) {
        changed |= api.checkbox("Enable Sword NightBlade", &g_uiConfig.enableSwordNightBlade);
        if (g_uiConfig.enableSwordNightBlade) {
          changed |= api.checkbox("Allow Swords In Shroud", &g_uiConfig.allowSwordsInShroud);
          changed |= api.checkbox("Allow Two-Handed Swords", &g_uiConfig.allowTwoHandedSwords);
          changed |= api.checkbox("Allow Outside Shroud", &g_uiConfig.nightBladeAllowOutOfShroud);
          changed |= api.sliderFloat("Cost (Shadow Points)", &g_uiConfig.nightBladeCost, 0.0f, 200.0f, "%.0f", 0);
          changed |= api.sliderFloat("Base Duration (s)", &g_uiConfig.nightBladeDurationSec, 1.0f, 20.0f, "%.1f", 0);
          changed |= api.sliderFloat("Max Extended Duration (s)", &g_uiConfig.nightBladeMaxDurationSec, g_uiConfig.nightBladeDurationSec, 30.0f, "%.1f", 0);
          changed |= api.sliderFloat("Attack Speed Bonus", &g_uiConfig.nightBladeAttackSpeedBonus, 0.0f, 1.0f, "%.2fx", 0);
          changed |= api.sliderFloat("Shadow Step Range (m)", &g_uiConfig.nightBladeStepRangeMeters, 2.0f, 30.0f, "%.1fm", 0);
          changed |= api.sliderFloat("Step Stop Offset (u)", &g_uiConfig.nightBladeStepStopOffset, 50.0f, 180.0f, "%.0f", 0);
          changed |= api.sliderFloat("Step Duration (s)", &g_uiConfig.nightBladeStepDurationSec, 0.06f, 0.50f, "%.2f", 0);
          changed |= api.sliderFloat("Cleave Range (m)", &g_uiConfig.nightBladeCleaveRangeMeters, 1.5f, 8.0f, "%.1fm", 0);
          changed |= api.sliderFloat("Cleave Angle (deg)", &g_uiConfig.nightBladeCleaveAngleDeg, 45.0f, 180.0f, "%.0f", 0);
          changed |= api.sliderFloat("Cleave Damage Mult", &g_uiConfig.nightBladeCleaveDamageMult, 0.10f, 2.0f, "%.2fx", 0);
          changed |= api.checkbox("Cleave Applies Shadow Mark", &g_uiConfig.nightBladeCleaveAppliesMark);
          changed |= api.sliderFloat("Extend On Marked Hit (s)", &g_uiConfig.nightBladeExtendOnMarkedSec, 0.0f, 5.0f, "%.2f", 0);
          changed |= api.sliderFloat("Stamina Restore On Hit", &g_uiConfig.nightBladeStaminaOnHit, 0.0f, 100.0f, "%.0f", 0);
          changed |= api.sliderFloat("Shroud CD Trim On Hit (s)", &g_uiConfig.nightBladeCdReduceOnHitSec, 0.0f, 5.0f, "%.2f", 0);
          int vanishKills = static_cast<int>(g_uiConfig.nightBladeVanishKillsRequired);
          if (api.sliderInt("Vanish Kills Required", &vanishKills, 0, 10, "%d", 0)) {
            g_uiConfig.nightBladeVanishKillsRequired = static_cast<std::uint32_t>(vanishKills);
            changed                                  = true;
          }
          changed |= api.checkbox("Auto-Enter Shroud On Vanish", &g_uiConfig.nightBladeAutoVanish);
          changed |= api.checkbox("3D Shadow Crescent Arcs", &g_uiConfig.nightBladeVisualArcs);
        }
      }

      if (api.collapsingHeader("Dark Mist", 0)) {
        changed |= api.checkbox("Enable Dark Mist", &g_uiConfig.enableDarkMist);
        if (g_uiConfig.enableDarkMist) {
          changed |= api.checkbox("Manual Cast On Hold X (legacy)", &g_uiConfig.darkMistCastOnHoldHotkey);
          if (g_uiConfig.darkMistCastOnHoldHotkey) {
            changed |= api.sliderFloat("Hold X Duration (s)", &g_uiConfig.darkMistHoldDuration, 0.10f, 2.0f, "%.2f", 0);
          }
          int dmKey = static_cast<int>(g_uiConfig.darkMistHotkeyScanCode);
          if (api.sliderInt("Strong Mist Hotkey ScanCode (46=C, 0=Hold X)", &dmKey, 0, 211, "%d", 0)) {
            g_uiConfig.darkMistHotkeyScanCode = static_cast<std::uint32_t>(dmKey);
            changed                           = true;
          }
          if (api.button) {
            if (api.button("Use C (46)", {90.0f, 0.0f})) {
              g_uiConfig.darkMistHotkeyScanCode = 46u;
              changed                           = true;
            }
            if (api.button("Use V (47)", {90.0f, 0.0f})) {
              g_uiConfig.darkMistHotkeyScanCode = 47u;
              changed                           = true;
            }
            if (api.button("Use G (34)", {90.0f, 0.0f})) {
              g_uiConfig.darkMistHotkeyScanCode = 34u;
              changed                           = true;
            }
            if (api.button("Use Hold X (0)", {110.0f, 0.0f})) {
              g_uiConfig.darkMistHotkeyScanCode = 0u;
              changed                           = true;
            }
          }
          if (g_uiConfig.darkMistCastOnHoldHotkey || g_uiConfig.darkMistHotkeyScanCode != 0u) {
            changed |= api.sliderFloat("Strong Cast Cost (Shadow Points)", &g_uiConfig.darkMistCastCost, 0.0f, 200.0f, "%.0f", 0);
            changed |= api.sliderFloat("Strong Cast Cooldown (s)", &g_uiConfig.darkMistCastCooldownSec, 0.0f, 120.0f, "%.1f", 0);
            changed |= api.checkbox("Allow Strong Cast Outside Shroud", &g_uiConfig.darkMistCastAllowOutOfShroud);
          }
          api.separator();
          changed |= api.sliderFloat("Strong Mist Radius (u)", &g_uiConfig.darkMistRadius, 80.0f, 800.0f, "%.0f", 0);
          changed |= api.sliderFloat("Strong Mist Duration (s)", &g_uiConfig.darkMistDurationSec, 0.5f, 30.0f, "%.1f", 0);
          int maxClouds = static_cast<int>(g_uiConfig.darkMistMaxClouds);
          if (api.sliderInt("Max Active Clouds", &maxClouds, 1, 4, "%d", 0)) {
            g_uiConfig.darkMistMaxClouds = static_cast<std::uint32_t>(maxClouds);
            changed                      = true;
          }
          changed |= api.sliderFloat("Enemy Inside Strong Mist Radius Mult", &g_uiConfig.darkMistInsideRadiusMult, 0.15f, 1.0f, "%.2fx", 0);
          changed |= api.sliderFloat("Enemy Close Vision In Mist (u)", &g_uiConfig.darkMistCloseVisionRadius, 0.0f, 400.0f, "%.0f", 0);
          changed |= api.checkbox("Strong Burst Micro-Stagger", &g_uiConfig.darkMistStrongBurstStagger);
          if (g_uiConfig.darkMistStrongBurstStagger) {
            changed |= api.sliderFloat("Burst Stagger Magnitude", &g_uiConfig.darkMistStrongBurstStaggerMag, 0.10f, 1.00f, "%.2f", 0);
          }
          changed |= api.sliderFloat("Enemy Turn Speed Inside Strong Mist", &g_uiConfig.darkMistStrongTurnSpeedMult, 0.10f, 1.00f, "%.2fx", 0);
          changed |= api.checkbox("Allow Dagger Ambush Inside Strong Mist", &g_uiConfig.darkMistStrongEnableAmbush);
          if (g_uiConfig.darkMistStrongEnableAmbush) {
            changed |= api.sliderFloat("Strong Mist Ambush Target ICD (s)", &g_uiConfig.darkMistStrongAmbushIcdSec, 0.0f, 10.0f, "%.2f", 0);
          }
          api.separator();
          changed |= api.checkbox("Weak Mist On Kill", &g_uiConfig.darkMistWeakOnKill);
          changed |= api.checkbox("Weak Mist On Shadow Dash (X+X)", &g_uiConfig.darkMistWeakOnDash);
          if (g_uiConfig.darkMistWeakOnKill || g_uiConfig.darkMistWeakOnDash) {
            changed |= api.sliderFloat("Weak Mist Radius (u)", &g_uiConfig.darkMistWeakRadius, 80.0f, 500.0f, "%.0f", 0);
            changed |= api.sliderFloat("Weak Mist Duration (s)", &g_uiConfig.darkMistWeakDurationSec, 0.5f, 15.0f, "%.1f", 0);
            changed |= api.sliderFloat("Weak Mist Density Mult", &g_uiConfig.darkMistWeakDensityMult, 0.15f, 1.00f, "%.2fx", 0);
          }
          api.separator();
          changed |= api.checkbox("Volumetric 3D Black Smoke (D3D11 CS)", &g_uiConfig.darkMistVolumetric);
          if (g_uiConfig.darkMistVolumetric) {
            changed |= api.sliderFloat("Volumetric Smoke Density", &g_uiConfig.darkMistDensity, 0.001f, 0.060f, "%.4f", 0);
            changed |= api.sliderFloat("Max Mist Opacity", &g_uiConfig.darkMistMaxOpacity, 0.10f, 1.00f, "%.2f", 0);
            changed |= api.sliderFloat("Clear Player Bubble (u)", &g_uiConfig.darkMistClearBubbleRadius, 0.0f, 600.0f, "%.0f", 0);
            if (api.colorEdit4) {
              changed |= api.colorEdit4("Mist Smoke Color", g_uiConfig.darkMistColorRGBA.data(), SMF::kColorEditNoInputs);
            }
            const auto md = VolumetricMistPass::GetSingleton().GetDiagnostics();
            api.text(
              "Mist CS: hook=%s shaders=%s targets=%s frames=%llu lights=%u",
              md.hookInstalled ? "ok" : "no",
              md.shadersReady ? "ok" : "no",
              md.targetsReady ? "ok" : "no",
              static_cast<unsigned long long>(md.renderedFrames),
              md.lastPointLights);
          }
        }
      }

      if (api.collapsingHeader("Shadow Mark (Combat Debuff)", SMF::kTreeNodeDefaultOpen)) {
        changed |= api.checkbox("Enable Shadow Mark", &g_uiConfig.enableTurnSlowMark);
        if (g_uiConfig.enableTurnSlowMark) {
          changed |= api.checkbox("Only On Backstab (From Behind)", &g_uiConfig.markOnlyFromBehind);
          changed |= api.checkbox("Scale Duration & Shred With Sneak", &g_uiConfig.markScaleWithSneak);
          if (g_uiConfig.markScaleWithSneak) {
            changed |= api.sliderFloat("Mark Duration Min (s)", &g_uiConfig.markDurationMin, 0.5f, 30.0f, "%.1f", 0);
            changed |= api.sliderFloat("Mark Duration Max (s)", &g_uiConfig.markDurationMax, g_uiConfig.markDurationMin, 30.0f, "%.1f", 0);
            changed |= api.sliderFloat("Armor Shred Min", &g_uiConfig.markArmorShredMin, 0.0f, 0.80f, "%.2f", 0);
            changed |= api.sliderFloat("Armor Shred Max", &g_uiConfig.markArmorShredMax, g_uiConfig.markArmorShredMin, 0.80f, "%.2f", 0);
          } else {
            changed |= api.sliderFloat("Mark Duration (s)", &g_uiConfig.markDuration, 0.5f, 30.0f, "%.1f", 0);
            changed |= api.sliderFloat("Armor Shred", &g_uiConfig.markArmorShredMin, 0.0f, 0.80f, "%.2f", 0);
          }
          changed |= api.sliderFloat("Incoming Stagger Mult", &g_uiConfig.markIncomingStaggerMult, 1.0f, 3.0f, "%.2fx", 0);
          changed |= api.sliderFloat("Turn Speed Mult", &g_uiConfig.markTurnSpeedMult, 0.05f, 1.00f, "%.2fx", 0);
          changed |= api.sliderFloat("Max Turn Speed (deg/s)", &g_uiConfig.markMaxTurnDegPerSec, 0.0f, 180.0f, "%.0f", 0);
          changed |= api.sliderFloat("Marked Backstab Damage Mult", &g_uiConfig.markBackstabDamageMult, 1.0f, 3.0f, "%.2fx", 0);
          changed |= api.checkbox("Show 3D Mark & Timer Ring", &g_uiConfig.enableMarkVisual);
        }
      }

      if (api.collapsingHeader("Shadow Points & Combat Loop", 0)) {
        changed |= api.checkbox("Enable Shadow Points Economy", &g_uiConfig.enableShadowPoints);
        if (g_uiConfig.enableShadowPoints) {
          changed |= api.checkbox("Scale Max Shards With Sneak", &g_uiConfig.shadowScaleMaxWithSneak);
          if (g_uiConfig.shadowScaleMaxWithSneak) {
            int baseShards = static_cast<int>(g_uiConfig.shadowBaseShards);
            if (api.sliderInt("Base Shards (Sneak 0)", &baseShards, 1, 12, "%d", 0)) {
              g_uiConfig.shadowBaseShards = static_cast<std::uint32_t>(baseShards);
              changed                     = true;
            }
            int maxShards = static_cast<int>(g_uiConfig.shadowMaxShards);
            if (api.sliderInt("Max Shards", &maxShards, baseShards, 12, "%d", 0)) {
              g_uiConfig.shadowMaxShards = static_cast<std::uint32_t>(maxShards);
              changed                    = true;
            }
            changed |= api.sliderFloat("Sneak Per +1 Shard", &g_uiConfig.shadowSneakPerShard, 5.0f, 100.0f, "%.0f", 0);
            changed |= api.sliderFloat("Points Per Shard", &g_uiConfig.shadowPointsPerShard, 5.0f, 100.0f, "%.0f", 0);
          } else {
            changed |= api.sliderFloat("Max Shadow Points", &g_uiConfig.maxShadowPoints, 20.0f, 300.0f, "%.0f", 0);
          }
          changed |= api.sliderFloat("Regen Out of Combat (/s)", &g_uiConfig.shadowRegenOutOfCombat, 0.0f, 60.0f, "%.1f", 0);
          changed |= api.sliderFloat("Regen In Combat (/s)", &g_uiConfig.shadowRegenInCombat, 0.0f, 30.0f, "%.1f", 0);
          changed |= api.sliderFloat("Combat Entry Cost", &g_uiConfig.shroudEnterCostInCombat, 0.0f, 100.0f, "%.0f", 0);
          changed |= api.sliderFloat("Combat Min Points To Enter", &g_uiConfig.shroudMinPointsInCombat, 0.0f, 100.0f, "%.0f", 0);
          changed |= api.sliderFloat("Combat Drain (/s)", &g_uiConfig.shroudDrainPerSecInCombat, 0.0f, 40.0f, "%.1f", 0);
          changed |= api.sliderFloat("Combat Drain Grace (s)", &g_uiConfig.shroudDrainGraceSec, 0.0f, 3.0f, "%.2f", 0);
          changed |= api.sliderFloat("Shadow Blink Cost", &g_uiConfig.shadowBlinkCost, 0.0f, 200.0f, "%.0f", 0);
          api.separator();
          changed |= api.sliderFloat("Gain On Hit (Any Attack)", &g_uiConfig.shadowGainOnHit, 0.0f, 50.0f, "%.0f", 0);
          changed |= api.sliderFloat("Gain On Kill", &g_uiConfig.shadowGainOnKill, 0.0f, 100.0f, "%.0f", 0);
          changed |= api.checkbox("Free Shroud On Marked Kill", &g_uiConfig.freeShroudOnMarkedKill);
          changed |= api.checkbox("Free Shroud On Ambush One-Shot", &g_uiConfig.freeShroudOnAmbushOneShot);
          if (g_uiConfig.freeShroudOnMarkedKill || g_uiConfig.freeShroudOnAmbushOneShot) {
            changed |= api.checkbox("Auto-Enter Shroud On Marked Kill", &g_uiConfig.autoEnterShroudOnMarkedKill);
            if (g_uiConfig.autoEnterShroudOnMarkedKill) {
              changed |= api.sliderFloat("Auto-Shroud Detect Grace (s)", &g_uiConfig.autoShroudGraceSec, 0.0f, 5.0f, "%.2f", 0);
              changed |= api.sliderFloat("Auto-Shroud Swing Grace (s)", &g_uiConfig.autoShroudAttackGraceSec, 0.0f, 2.0f, "%.2f", 0);
            }
            changed |= api.sliderFloat("Free Shroud Window (s, 0 = No Expiry)", &g_uiConfig.freeShroudWindowSec, 0.0f, 60.0f, "%.1f", 0);
          }
          changed |= api.sliderFloat("Marked Backstab CD Trim (s)", &g_uiConfig.markedBackstabCdReduceSec, 0.0f, 5.0f, "%.2f", 0);
          changed |= api.sliderFloat("Hit Gain ICD (s)", &g_uiConfig.shadowHitGainIcdSec, 0.0f, 2.0f, "%.2f", 0);
          api.separator();
          api.text("Legacy / Reserved Gains:");
          changed |= api.sliderFloat("Ambush Kill Bonus", &g_uiConfig.shadowGainAmbushKillBonus, 0.0f, 100.0f, "%.0f", 0);
          changed |= api.sliderFloat("Extra On Backstab Hit", &g_uiConfig.shadowGainOnBackstabHit, 0.0f, 50.0f, "%.0f", 0);
          changed |= api.sliderFloat("Extra On Marked Hit", &g_uiConfig.shadowGainOnMarkedHit, 0.0f, 50.0f, "%.0f", 0);
          changed |= api.sliderFloat("Extra On Marked Backstab", &g_uiConfig.shadowGainOnMarkedBackstabHit, 0.0f, 50.0f, "%.0f", 0);
          changed |= api.sliderFloat("Gain On Combat Dodge (Reserved)", &g_uiConfig.shadowGainOnDodge, 0.0f, 50.0f, "%.0f", 0);
          changed |= api.sliderFloat("Dodge Enemy Radius", &g_uiConfig.shadowDodgeEnemyRadius, 50.0f, 1000.0f, "%.0f", 0);
          changed |= api.sliderFloat("Dodge Gain ICD (s)", &g_uiConfig.shadowDodgeGainIcdSec, 0.1f, 5.0f, "%.2f", 0);
        }
        api.separator();
        changed |= api.sliderFloat("Close Activation Grace (s)", &g_uiConfig.closeActivationGraceSeconds, 0.0f, 3.0f, "%.2f", 0);
      }

      if (api.collapsingHeader("Audio", 0)) {
        changed |= api.checkbox("Shroud Entry Sound", &g_uiConfig.shroudEnterSound);
        changed |= api.checkbox("Shadow Blink Sound", &g_uiConfig.shadowDashSound);
        changed |= api.checkbox("Ambush Sneak-Hit Sound", &g_uiConfig.ambushHitSound);
        api.separator();
        changed |= api.checkbox("Mute Ambient Wind During Ambush", &g_uiConfig.ambushMuteAmbient);
        if (g_uiConfig.enableShadowDash && g_uiConfig.ambushPairedBackstab) {
          changed |= api.checkbox("Mute Paired Killmove SFX", &g_uiConfig.ambushMuteKillMoveSound);
        }
        changed |= api.sliderFloat("Shroud Ambient Volume", &g_uiConfig.shroudAmbientVolume, 0.0f, 1.0f, "%.2f", 0);
      }

      if (api.collapsingHeader("Visual Overlay", 0)) {
        changed |= api.checkbox("Enable Overlay Renderer", &g_uiConfig.enableRenderer);
        if (g_uiConfig.enableRenderer) {
          bool useD3D11 = (g_uiConfig.rendererMode != "imgui");
          if (api.checkbox("Use Native D3D11 Post-Process", &useD3D11)) {
            g_uiConfig.rendererMode = useD3D11 ? "auto" : "imgui";
            changed                 = true;
          }

          if (useD3D11) {
            changed |= api.checkbox("Stealth Vision (Desat / Cool Grade)", &g_uiConfig.enableShadowWorld);
            if (g_uiConfig.enableShadowWorld) {
              changed |= api.sliderFloat("Desaturation", &g_uiConfig.shadowWorldDesaturation, 0.0f, 1.0f, "%.2f", 0);
              changed |= api.sliderFloat("Subtle Dimming", &g_uiConfig.shadowWorldDarken, 0.0f, 0.85f, "%.2f", 0);
              changed |= api.colorEdit4("Cool Grade (RGB) + Strength (A)", g_uiConfig.shadowWorldTintRGBA.data(), 0);
            }
            changed |= api.sliderFloat("Ground Illumination", &g_uiConfig.circleLightIntensity, 0.0f, 1.5f, "%.2f", 0);
          }
          changed |= api.sliderFloat("Neutral NPC Cone Alpha", &g_uiConfig.neutralNpcConeAlpha, 0.0f, 1.0f, "%.2f", 0);

          changed |= api.checkbox("Radial Screen Vignette", &g_uiConfig.enableVignette);
          if (g_uiConfig.enableVignette) {
            changed |= api.sliderFloat("Vignette Strength", &g_uiConfig.vignetteStrength, 0.0f, 1.0f, "%.2f", 0);
          }

          changed |= api.checkbox("Ambush Target Mark", &g_uiConfig.enableAmbushMark);
          changed |= api.sliderFloat("Ambush Mark Scale", &g_uiConfig.ambushMarkScale, 0.5f, 2.5f, "%.2f", 0);
          changed |= api.sliderFloat("Shadow Mark Scale", &g_uiConfig.shadowMarkScale, 0.5f, 2.5f, "%.2f", 0);
          changed |= api.checkbox("Off-screen Threat Arcs", &g_uiConfig.enableOffscreenIndicators);
          changed |= api.checkbox("HUD Timer", &g_uiConfig.enableHudTimer);
          changed |= api.checkbox("Dark Mist Cooldown Widget", &g_uiConfig.enableDarkMistCooldownWidget);
          changed |= api.checkbox("HUD DPI Scaling (1080p Base)", &g_uiConfig.enableHudDpiScale);
          changed |= api.checkbox("Use Custom PNG Widget Icons", &g_uiConfig.useCustomWidgetIcons);
          if (g_uiConfig.useCustomWidgetIcons) {
            changed |= api.checkbox("Tint Monochrome Icons", &g_uiConfig.tintCustomIcons);
            api.text("Loaded PNG Icons: %u / 8", WidgetIconAtlas::GetSingleton().GetLoadedCount());
            if (api.button && api.button("Reload Widget Icons", {180.0f, 0.0f})) {
              WidgetIconAtlas::GetSingleton().RequestReload();
            }
          }
          changed |= api.checkbox("Detection Eye Widget", &g_uiConfig.enableDetectionEyeWidget);
          if (g_uiConfig.enableDetectionEyeWidget) {
            changed |= api.checkbox("Eye Auto-Hide (Hidden OOC)", &g_uiConfig.detectionEyeAutoHide);
            changed |= api.sliderFloat("Eye Pos X", &g_uiConfig.detectionEyePosX, 0.05f, 0.95f, "%.3f", 0);
            changed |= api.sliderFloat("Eye Pos Y", &g_uiConfig.detectionEyePosY, 0.05f, 0.95f, "%.3f", 0);
            changed |= api.sliderFloat("Eye Scale", &g_uiConfig.detectionEyeScale, 0.5f, 2.0f, "%.2f", 0);
          }
          changed |= api.checkbox("Shadow Shards Widget", &g_uiConfig.enableShadowPointsWidget);
          if (g_uiConfig.enableShadowPointsWidget) {
            changed |= api.checkbox("Widget Auto-Hide (OOC 100%)", &g_uiConfig.shadowWidgetAutoHide);
            changed |= api.sliderFloat("Widget Pos X", &g_uiConfig.shadowWidgetPosX, 0.05f, 0.95f, "%.3f", 0);
            changed |= api.sliderFloat("Widget Pos Y", &g_uiConfig.shadowWidgetPosY, 0.05f, 0.95f, "%.3f", 0);
            changed |= api.sliderFloat("Widget Scale", &g_uiConfig.shadowWidgetScale, 0.5f, 2.0f, "%.2f", 0);
          }

          if (!useD3D11) {
            int segs = static_cast<int>(g_uiConfig.circleSegments);
            if (api.sliderInt("ImGui Circle Segments", &segs, 16, 96, "%d", 0)) {
              g_uiConfig.circleSegments = static_cast<std::uint32_t>(segs);
              changed                   = true;
            }
            int samples = static_cast<int>(g_uiConfig.groundSamplePoints);
            if (api.sliderInt("ImGui Ground Samples", &samples, 0, 24, "%d", 0)) {
              g_uiConfig.groundSamplePoints = static_cast<std::uint32_t>(samples);
              changed                       = true;
            }
          }

          api.separator();
          changed |= api.colorEdit4("Circle Color", g_uiConfig.circleColorRGBA.data(), 0);
          changed |= api.colorEdit4("High Alert Circle Color", g_uiConfig.highAlertCircleColorRGBA.data(), 0);
          changed |= api.colorEdit4("Alert Cone Color", g_uiConfig.coneColorRGBA.data(), 0);
        }
      }

      if (api.collapsingHeader("Detection Circle & Alert Cone", 0)) {
        changed |= api.sliderFloat("Min Radius", &g_uiConfig.minRadius, 50.0f, 1000.0f, "%.0f", 0);
        changed |= api.sliderFloat("Max Radius", &g_uiConfig.maxRadius, 100.0f, 2000.0f, "%.0f", 0);
        changed |= api.sliderFloat("Base Radius", &g_uiConfig.baseRadius, 100.0f, 1500.0f, "%.0f", 0);
        changed |= api.sliderFloat("Sneak Weight", &g_uiConfig.sneakWeight, 0.0f, 15.0f, "%.2f", 0);
        changed |= api.sliderFloat("Level Weight", &g_uiConfig.levelWeight, 0.0f, 20.0f, "%.2f", 0);
        changed |= api.checkbox("Vision Cone Only (Blind Behind)", &g_uiConfig.visionConeOnly);
        changed |= api.sliderFloat("Main Vision Angle (deg)", &g_uiConfig.mainVisionAngleDeg, 15.0f, 180.0f, "%.0f", 0);
        changed |= api.sliderFloat("Peripheral Wing (deg each side)", &g_uiConfig.peripheralAngleDeg, 0.0f, 90.0f, "%.0f", 0);
        if (g_uiConfig.peripheralAngleDeg > 0.5f) {
          changed |= api.sliderFloat("Peripheral Radius Mult", &g_uiConfig.peripheralRadiusMult, 0.30f, 1.00f, "%.2f", 0);
          changed |= api.sliderFloat("Peripheral Fill Speed Mult", &g_uiConfig.peripheralSpeedMult, 0.10f, 1.00f, "%.2f", 0);
        }
        if (!g_uiConfig.visionConeOnly) {
          changed |= api.sliderFloat("Back Radius Mult (Logic)", &g_uiConfig.backRadiusMult, 0.25f, 1.0f, "%.2f", 0);
        }
        changed |= api.sliderFloat("High-Level Threshold (k)", &g_uiConfig.highLevelThreshold, -50.0f, 50.0f, "%.0f", 0);
        changed |= api.sliderFloat("High-Level Radius Mult", &g_uiConfig.highLevelRadiusMult, 1.0f, 2.5f, "%.2f", 0);
        changed |= api.sliderFloat("High Alert Radius Mult", &g_uiConfig.highAlertRadiusMult, 1.0f, 2.5f, "%.2f", 0);
        changed |= api.sliderFloat("Hard Max Multiplier", &g_uiConfig.hardMaxMultiplier, 1.0f, 3.0f, "%.2f", 0);
        changed |= api.sliderFloat("Close Activation Ratio", &g_uiConfig.closeActivationRatio, 0.0f, 2.0f, "%.2f", 0);
        changed |= api.sliderFloat("Vertical Up Ratio", &g_uiConfig.verticalUpRatio, 0.05f, 2.0f, "%.2f", 0);
        changed |= api.sliderFloat("Vertical Down Ratio", &g_uiConfig.verticalDownRatio, 0.05f, 2.0f, "%.2f", 0);
        changed |= api.sliderFloat("Ranged / Archer Radius Mult", &g_uiConfig.rangedRadiusMult, 1.0f, 2.0f, "%.2fx", 0);
        changed |= api.checkbox("Smart High-Ground Overlook", &g_uiConfig.enableHighGroundVision);
        if (g_uiConfig.enableHighGroundVision) {
          changed |= api.sliderFloat("High-Ground Max Drop (u)", &g_uiConfig.highGroundMaxDrop, 0.0f, 2000.0f, "%.0f", 0);
          changed |= api.sliderFloat("High-Ground +Range / Drop", &g_uiConfig.highGroundRangePerDrop, 0.0f, 2.5f, "%.2f", 0);
          changed |= api.sliderFloat("High-Ground Max Range Mult", &g_uiConfig.highGroundMaxRangeMult, 1.0f, 3.0f, "%.2fx", 0);
          changed |= api.sliderFloat("Under-Wall Dead Zone Slope", &g_uiConfig.highGroundDeadZoneSlope, 0.0f, 1.5f, "%.2f", 0);
          changed |= api.sliderFloat("High-Ground Far Fill Mult", &g_uiConfig.highGroundFarSpeedMult, 0.20f, 1.00f, "%.2fx", 0);
        }
        changed |= api.sliderFloat("Scan Radius", &g_uiConfig.scanRadius, 500.0f, 6000.0f, "%.0f", 0);
        api.separator();
        changed |= api.sliderFloat("Cone Half-Angle (deg)", &g_uiConfig.coneHalfAngleDeg, 5.0f, 60.0f, "%.1f", 0);
        changed |= api.sliderFloat("Cone Base Fill Speed (/s)", &g_uiConfig.baseFillSpeed, 0.1f, 4.0f, "%.2f", 0);
        changed |= api.sliderFloat("Cone Decay Speed (/s)", &g_uiConfig.decaySpeed, 0.1f, 5.0f, "%.2f", 0);
        changed |= api.sliderFloat("High Alert Fill Speed Mult", &g_uiConfig.highAlertSpeedMult, 1.0f, 4.0f, "%.2f", 0);
        if (!g_uiConfig.visionConeOnly) {
          changed |= api.sliderFloat("Behind Enemy Fill Speed Mult", &g_uiConfig.backSpeedMult, 0.2f, 1.0f, "%.2f", 0);
        }
        changed |= api.sliderFloat("Sneak Slowdown Factor", &g_uiConfig.sneakSlowdownFactor, 0.0f, 0.75f, "%.2f", 0);
        changed |= api.sliderFloat("Max Proximity Speed Mult", &g_uiConfig.maxProximityMult, 1.0f, 3.0f, "%.2f", 0);
        api.separator();
        changed |= api.checkbox("Enable Dynamic Lighting", &g_uiConfig.enableDynamicLighting);
        if (g_uiConfig.enableDynamicLighting) {
          changed |= api.sliderFloat("Light Min Level (Dark)", &g_uiConfig.lightMinLevel, 0.0f, 150.0f, "%.0f", 0);
          changed |= api.sliderFloat("Light Max Level (Bright)", &g_uiConfig.lightMaxLevel, g_uiConfig.lightMinLevel + 1.0f, 200.0f, "%.0f", 0);
          changed |= api.sliderFloat("Light Smooth Speed (/s)", &g_uiConfig.lightSmoothSpeed, 0.5f, 30.0f, "%.1f", 0);
          changed |= api.sliderFloat("Light Radius Min Mult", &g_uiConfig.lightRadiusMinMult, 0.40f, 1.0f, "%.2fx", 0);
          changed |= api.sliderFloat("Light Radius Max Mult", &g_uiConfig.lightRadiusMaxMult, g_uiConfig.lightRadiusMinMult, 2.0f, "%.2fx", 0);
          changed |= api.sliderFloat("Light Fill Min Mult", &g_uiConfig.lightFillMinMult, 0.30f, 1.0f, "%.2fx", 0);
          changed |= api.sliderFloat("Light Fill Max Mult", &g_uiConfig.lightFillMaxMult, g_uiConfig.lightFillMinMult, 2.5f, "%.2fx", 0);
        }
      }

      if (api.collapsingHeader("GhostTrails (Optional)", 0)) {
        changed |= api.checkbox("Enable Entry Phantom (on X)", &g_uiConfig.enableEntryPhantom);
        if (g_uiConfig.enableEntryPhantom) {
          changed |= api.sliderFloat("Entry Phantom Duration (s)", &g_uiConfig.entryPhantomDuration, 0.1f, 3.0f, "%.2f", 0);
          changed |= api.checkbox("Use GhostTrails Default Look", &g_uiConfig.useGhostTrailsDefault);
          if (!g_uiConfig.useGhostTrailsDefault) {
            changed |= api.colorEdit4("Entry Phantom Color", g_uiConfig.phantomColorRGBA.data(), 0);
            changed |= api.sliderFloat("Entry Phantom Intensity", &g_uiConfig.phantomIntensity, 0.0f, 5.0f, "%.2f", 0);
            changed |= api.sliderFloat("Entry Phantom Rim Power", &g_uiConfig.phantomRimPower, 0.1f, 5.0f, "%.2f", 0);
          }
        }
        if (g_uiConfig.enableShadowDash && !g_uiConfig.shadowBlink) {
          api.separator();
          changed |= api.checkbox("Enable Rush Ghost Trail", &g_uiConfig.enableDashGhosts);
          if (g_uiConfig.enableDashGhosts) {
            int ghostCount = static_cast<int>(g_uiConfig.dashGhostCount);
            if (api.sliderInt("Rush Ghost Count", &ghostCount, 1, 16, "%d", 0)) {
              g_uiConfig.dashGhostCount = static_cast<std::uint32_t>(ghostCount);
              changed                   = true;
            }
            changed |= api.sliderFloat("Rush Ghost Interval (s)", &g_uiConfig.dashGhostInterval, 0.0f, 0.15f, "%.3f", 0);
            changed |= api.sliderFloat("Rush Ghost Lifetime (s)", &g_uiConfig.dashGhostLifetime, 0.1f, 2.5f, "%.2f", 0);
            changed |= api.colorEdit4("Rush Ghost Color", g_uiConfig.dashGhostColorRGBA.data(), 0);
            changed |= api.sliderFloat("Rush Ghost Intensity", &g_uiConfig.dashGhostIntensity, 0.0f, 6.0f, "%.2f", 0);
            changed |= api.sliderFloat("Rush Ghost Rim Power", &g_uiConfig.dashGhostRimPower, 0.1f, 6.0f, "%.2f", 0);
          }
        }
      }

      api.separator();
      if (api.button("Reset to INI Defaults", SMF::ImVec2{0.0f, 0.0f})) {
        g_uiConfig = g_initialConfig;
        changed    = true;
      }

      if (changed) {
        Domain::SanitizeConfig(g_uiConfig);
        if (g_onChanged) {
          g_onChanged(g_uiConfig);
        }
      }
    }
  }  // namespace

  bool DebugMenu::Initialize(
    const Domain::OpenStealthConfig& initialConfig,
    OnConfigChangedFn                onConfigChanged,
    GetStatusFn                      getStatus)
  {
    if (g_registered) {
      return true;
    }
    if (!SMF::Initialize()) {
      return false;
    }

    const auto& api = SMF::GetApi();
    if (!api.available || !api.addSectionItem) {
      return false;
    }

    g_initialConfig = initialConfig;
    g_uiConfig      = initialConfig;
    g_onChanged     = std::move(onConfigChanged);
    g_getStatus     = std::move(getStatus);

    api.addSectionItem("Shadows in the Darkness/Settings", &RenderDebugMenu);
    g_registered = true;
    logger::info("Registered SKSE Menu Framework section 'Shadows in the Darkness/Settings'");
    return true;
  }
}  // namespace SITD::Engine
