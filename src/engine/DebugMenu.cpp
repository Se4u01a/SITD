#include "PCH.h"
#include "engine/DebugMenu.h"

#include "engine/SMFBridge.h"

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
        const auto st = g_getStatus();
        api.text(
          "Status: %s | Remaining: %.1fs | Cooldown: %.1fs | Threat: %.0f%% | Tracked NPCs: %u",
          st.isActive ? "ACTIVE" : "Inactive",
          st.remainingDuration,
          st.remainingCooldown,
          st.maxThreatProgress * 100.0f,
          st.trackedEnemyCount);
      }
      api.separator();

      bool changed = false;

      if (api.collapsingHeader("Timings", SMF::kTreeNodeDefaultOpen)) {
        changed |= api.sliderFloat("Duration (0 = Unlimited)", &g_uiConfig.duration, 0.0f, 120.0f, "%.1f", 0);
        changed |= api.sliderFloat("Cooldown (s)", &g_uiConfig.cooldown, 0.0f, 60.0f, "%.1f", 0);
        changed |= api.checkbox("Pause Cooldown While Active", &g_uiConfig.pauseCooldownWhileActive);
        changed |= api.checkbox("Reset Cooldown On Kill", &g_uiConfig.resetCooldownOnKill);
        changed |= api.sliderFloat("Ambush Window (s)", &g_uiConfig.ambushWindow, 0.05f, 2.0f, "%.2f", 0);
        changed |= api.sliderFloat("High Alert Duration (s)", &g_uiConfig.highAlertDuration, 0.0f, 30.0f, "%.1f", 0);
      }

      if (api.collapsingHeader("Shroud & Break Flags", SMF::kTreeNodeDefaultOpen)) {
        changed |= api.sliderFloat("Speed Bonus (%)", &g_uiConfig.speedBonus, 0.0f, 150.0f, "%.0f%%", 0);
        changed |= api.sliderFloat("Player Alpha", &g_uiConfig.playerStealthAlpha, 0.05f, 1.0f, "%.2f", 0);
        changed |= api.checkbox("Shadow Effect Shader (DA02ArmorShadow)", &g_uiConfig.shadowEffectShader);
        changed |= api.checkbox("Shroud Entry Sound", &g_uiConfig.shroudEnterSound);
        changed |= api.sliderFloat("Shroud Ambient Volume", &g_uiConfig.shroudAmbientVolume, 0.0f, 1.0f, "%.2f", 0);
        changed |= api.checkbox("Require Dagger To Enter", &g_uiConfig.requireDaggerToEnter);
        changed |= api.checkbox("Break On Equip Sword / Non-Dagger", &g_uiConfig.breakOnEquipNonDagger);
        changed |= api.checkbox("Break On Sprint", &g_uiConfig.breakOnSprint);
        changed |= api.checkbox("Break On Spell Cast", &g_uiConfig.breakOnSpellCast);
        changed |= api.checkbox("Break On Non-Dagger Attack", &g_uiConfig.breakOnNonDaggerAttack);
        changed |= api.checkbox("Break On Activate", &g_uiConfig.breakOnActivate);
        changed |= api.checkbox("Break On Damage Taken", &g_uiConfig.breakOnDamageTaken);
      }

      if (api.collapsingHeader("Shadow Phantom & Dash Ghosts (GhostTrails)", 0)) {
        changed |= api.checkbox("Enable Entry Phantom (on X)", &g_uiConfig.enableEntryPhantom);
        changed |= api.sliderFloat("Entry Phantom Duration (s)", &g_uiConfig.entryPhantomDuration, 0.1f, 3.0f, "%.2f", 0);
        changed |= api.checkbox("Use GhostTrails Default Look", &g_uiConfig.useGhostTrailsDefault);
        changed |= api.colorEdit4("Entry Phantom Color", g_uiConfig.phantomColorRGBA.data(), 0);
        changed |= api.sliderFloat("Entry Phantom Intensity", &g_uiConfig.phantomIntensity, 0.0f, 5.0f, "%.2f", 0);
        changed |= api.sliderFloat("Entry Phantom Rim Power", &g_uiConfig.phantomRimPower, 0.1f, 5.0f, "%.2f", 0);
        api.separator();
        changed |= api.checkbox("Enable Dash Ghost Trail", &g_uiConfig.enableDashGhosts);
        int ghostCount = static_cast<int>(g_uiConfig.dashGhostCount);
        if (api.sliderInt("Dash Ghost Count", &ghostCount, 1, 16, "%d", 0)) {
          g_uiConfig.dashGhostCount = static_cast<std::uint32_t>(ghostCount);
          changed                   = true;
        }
        changed |= api.sliderFloat("Dash Ghost Interval (s)", &g_uiConfig.dashGhostInterval, 0.0f, 0.15f, "%.3f", 0);
        changed |= api.sliderFloat("Dash Ghost Lifetime (s)", &g_uiConfig.dashGhostLifetime, 0.1f, 2.5f, "%.2f", 0);
        changed |= api.colorEdit4("Dash Ghost Color", g_uiConfig.dashGhostColorRGBA.data(), 0);
        changed |= api.sliderFloat("Dash Ghost Intensity", &g_uiConfig.dashGhostIntensity, 0.0f, 6.0f, "%.2f", 0);
        changed |= api.sliderFloat("Dash Ghost Rim Power", &g_uiConfig.dashGhostRimPower, 0.1f, 6.0f, "%.2f", 0);
      }

      if (api.collapsingHeader("Detection Circle", 0)) {
        changed |= api.sliderFloat("Min Radius", &g_uiConfig.minRadius, 50.0f, 1000.0f, "%.0f", 0);
        changed |= api.sliderFloat("Max Radius", &g_uiConfig.maxRadius, 100.0f, 2000.0f, "%.0f", 0);
        changed |= api.sliderFloat("Base Radius", &g_uiConfig.baseRadius, 100.0f, 1500.0f, "%.0f", 0);
        changed |= api.sliderFloat("Sneak Weight", &g_uiConfig.sneakWeight, 0.0f, 15.0f, "%.2f", 0);
        changed |= api.sliderFloat("Level Weight", &g_uiConfig.levelWeight, 0.0f, 20.0f, "%.2f", 0);
        changed |= api.sliderFloat("Back Radius Mult (Logic)", &g_uiConfig.backRadiusMult, 0.25f, 1.0f, "%.2f", 0);
        changed |= api.sliderFloat("High-Level Threshold (k)", &g_uiConfig.highLevelThreshold, -50.0f, 50.0f, "%.0f", 0);
        changed |= api.sliderFloat("High-Level Radius Mult", &g_uiConfig.highLevelRadiusMult, 1.0f, 2.5f, "%.2f", 0);
        changed |= api.sliderFloat("High Alert Radius Mult", &g_uiConfig.highAlertRadiusMult, 1.0f, 2.5f, "%.2f", 0);
        changed |= api.sliderFloat("Hard Max Multiplier", &g_uiConfig.hardMaxMultiplier, 1.0f, 3.0f, "%.2f", 0);
        changed |= api.sliderFloat("Close Activation Ratio", &g_uiConfig.closeActivationRatio, 0.0f, 2.0f, "%.2f", 0);
        changed |= api.sliderFloat("Scan Radius", &g_uiConfig.scanRadius, 500.0f, 6000.0f, "%.0f", 0);
      }

      if (api.collapsingHeader("Alert Cone", 0)) {
        changed |= api.sliderFloat("Cone Half-Angle (deg)", &g_uiConfig.coneHalfAngleDeg, 5.0f, 60.0f, "%.1f", 0);
        changed |= api.sliderFloat("Base Fill Speed (/s)", &g_uiConfig.baseFillSpeed, 0.1f, 4.0f, "%.2f", 0);
        changed |= api.sliderFloat("Decay Speed (/s)", &g_uiConfig.decaySpeed, 0.1f, 5.0f, "%.2f", 0);
        changed |= api.sliderFloat("High Alert Speed Mult", &g_uiConfig.highAlertSpeedMult, 1.0f, 4.0f, "%.2f", 0);
        changed |= api.sliderFloat("Back Speed Mult", &g_uiConfig.backSpeedMult, 0.2f, 1.0f, "%.2f", 0);
        changed |= api.sliderFloat("Sneak Slowdown Factor", &g_uiConfig.sneakSlowdownFactor, 0.0f, 0.75f, "%.2f", 0);
        changed |= api.sliderFloat("Max Proximity Mult", &g_uiConfig.maxProximityMult, 1.0f, 3.0f, "%.2f", 0);
      }

      if (api.collapsingHeader("Ambush & Shadow Blink / Backstab", 0)) {
        changed |= api.checkbox("Apply Sneak Attack (Requiem/STB)", &g_uiConfig.applySneakAttack);
        changed |= api.checkbox("Require Dagger (v0.1)", &g_uiConfig.requireDagger);
        changed |= api.checkbox("Enable Shadow Blink/Dash", &g_uiConfig.enableShadowDash);
        changed |= api.checkbox("Shadow Blink (Flash Apparation)", &g_uiConfig.shadowBlink);
        changed |= api.sliderFloat("Blink Vanish Delay (s)", &g_uiConfig.shadowBlinkDelay, 0.0f, 0.60f, "%.2f", 0);
        changed |= api.checkbox("Non-Lethal Paired Backstab Killmove", &g_uiConfig.ambushPairedBackstab);
        changed |= api.sliderFloat("Paired Backstab Speed", &g_uiConfig.ambushPairedSpeed, 0.5f, 4.0f, "%.2fx", 0);
        changed |= api.sliderFloat("Shadow Blink Max Distance", &g_uiConfig.shadowDashMaxDistance, 100.0f, 1200.0f, "%.0f", 0);
        changed |= api.sliderFloat("Shadow Blink Circle Ratio", &g_uiConfig.shadowDashCircleRatio, 0.0f, 2.5f, "%.2fx", 0);
        changed |= api.sliderFloat("Stop Offset Behind Target", &g_uiConfig.shadowDashStopOffset, 40.0f, 200.0f, "%.0f", 0);
        changed |= api.sliderFloat("Dash Speed (when Blink=0)", &g_uiConfig.shadowDashSpeed, 400.0f, 5000.0f, "%.0f", 0);
        changed |= api.sliderFloat("Dash Dissolve Alpha", &g_uiConfig.shadowDashDissolveAlpha, 0.02f, 1.0f, "%.2f", 0);
        changed |= api.sliderFloat("Blink FOV Kick (deg)", &g_uiConfig.shadowDashFovBoost, 0.0f, 25.0f, "%.1f", 0);
        changed |= api.checkbox("Shadow Blink Departure Sound", &g_uiConfig.shadowDashSound);
        changed |= api.checkbox("Ambush Sneak-Hit Sound", &g_uiConfig.ambushHitSound);
        changed |= api.checkbox("Mute Ambient Wind During Ambush", &g_uiConfig.ambushMuteAmbient);
        changed |= api.checkbox("Mute Paired Killmove SFX", &g_uiConfig.ambushMuteKillMoveSound);
        changed |= api.checkbox("Cinematic Slow-Mo on Backstab", &g_uiConfig.ambushSlowMo);
        changed |= api.sliderFloat("Slow-Mo World Speed", &g_uiConfig.ambushSlowWorld, 0.05f, 1.0f, "%.2fx", 0);
        changed |= api.sliderFloat("Slow-Mo Player Speed", &g_uiConfig.ambushSlowPlayer, 0.25f, 2.0f, "%.2fx", 0);
        changed |= api.sliderFloat("Slow-Mo Hold (s)", &g_uiConfig.ambushSlowHold, 0.0f, 1.5f, "%.2f", 0);
        changed |= api.sliderFloat("Slow-Mo Ease-Out (s)", &g_uiConfig.ambushSlowEaseOut, 0.0f, 1.5f, "%.2f", 0);
        changed |= api.checkbox("Fallback Strike Anim (creatures)", &g_uiConfig.ambushBackstabAnim);
        changed |= api.sliderFloat("Fallback Anim Speed", &g_uiConfig.ambushAnimSpeed, 0.5f, 3.5f, "%.2fx", 0);
        changed |= api.sliderFloat("Ambush Extra Damage Mult", &g_uiConfig.ambushDamageMult, 0.25f, 5.0f, "%.2fx", 0);
        changed |= api.sliderFloat("Ambush Hitstop (s)", &g_uiConfig.ambushHitstop, 0.0f, 0.25f, "%.3f", 0);
        changed |= api.checkbox("Ambush Slash VFX (ssex)", &g_uiConfig.ambushSlashVfx);
        changed |= api.checkbox("Blink Behind Target", &g_uiConfig.shadowDashBehindTarget);
      }

      if (api.collapsingHeader("Visual Overlay", 0)) {
        changed |= api.checkbox("Enable Renderer", &g_uiConfig.enableRenderer);
        api.text("Renderer Mode: %s", g_uiConfig.rendererMode.c_str());
        if (api.button("Cycle Renderer (Auto / D3D11 / ImGui)", SMF::ImVec2{0.0f, 0.0f})) {
          if (g_uiConfig.rendererMode == "auto") g_uiConfig.rendererMode = "d3d11";
          else if (g_uiConfig.rendererMode == "d3d11") g_uiConfig.rendererMode = "imgui";
          else g_uiConfig.rendererMode = "auto";
          changed = true;
        }
        changed |= api.checkbox("Enable Stealth Vision (Desat / Cool Grade)", &g_uiConfig.enableShadowWorld);
        changed |= api.sliderFloat("Desaturation", &g_uiConfig.shadowWorldDesaturation, 0.0f, 1.0f, "%.2f", 0);
        changed |= api.sliderFloat("Subtle Dimming", &g_uiConfig.shadowWorldDarken, 0.0f, 0.85f, "%.2f", 0);
        changed |= api.colorEdit4("Cool Grade (RGB) + Strength (A)", g_uiConfig.shadowWorldTintRGBA.data(), 0);
        changed |= api.sliderFloat("Ground Illumination", &g_uiConfig.circleLightIntensity, 0.0f, 1.5f, "%.2f", 0);
        changed |= api.checkbox("Enable Radial Vignette", &g_uiConfig.enableVignette);
        changed |= api.sliderFloat("Vignette Strength", &g_uiConfig.vignetteStrength, 0.0f, 1.0f, "%.2f", 0);
        changed |= api.checkbox("Enable Ambush Target Mark", &g_uiConfig.enableAmbushMark);
        changed |= api.checkbox("Enable Off-screen Threat Arcs", &g_uiConfig.enableOffscreenIndicators);
        changed |= api.checkbox("Enable HUD Timer", &g_uiConfig.enableHudTimer);

        int segs = static_cast<int>(g_uiConfig.circleSegments);
        if (api.sliderInt("Circle Segments", &segs, 16, 96, "%d", 0)) {
          g_uiConfig.circleSegments = static_cast<std::uint32_t>(segs);
          changed                   = true;
        }
        int samples = static_cast<int>(g_uiConfig.groundSamplePoints);
        if (api.sliderInt("Ground Sample Points", &samples, 0, 24, "%d", 0)) {
          g_uiConfig.groundSamplePoints = static_cast<std::uint32_t>(samples);
          changed                       = true;
        }

        changed |= api.colorEdit4("Circle Color", g_uiConfig.circleColorRGBA.data(), 0);
        changed |= api.colorEdit4("High Alert Circle Color", g_uiConfig.highAlertCircleColorRGBA.data(), 0);
        changed |= api.colorEdit4("Alert Cone Color", g_uiConfig.coneColorRGBA.data(), 0);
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
