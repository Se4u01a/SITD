#include "domain/OpenStealthController.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace SITD::Domain
{
  namespace
  {
    float SanitizeDelta(float dt) noexcept
    {
      if (!std::isfinite(dt) || dt <= 0.0f) {
        return 0.0f;
      }
      return std::min(dt, 1.0f);
    }

    bool QualifiesForAmbush(WeaponKind weapon, bool requireDagger) noexcept
    {
      if (weapon == WeaponKind::Dagger) {
        return true;
      }
      if (!requireDagger && weapon == WeaponKind::OtherMelee) {
        return true;
      }
      return false;
    }
  }  // namespace

  OpenStealthController::OpenStealthController(OpenStealthConfig config) : config_(std::move(config))
  {
    SanitizeConfig(config_);
  }

  void OpenStealthController::SetConfig(OpenStealthConfig config) noexcept
  {
    SanitizeConfig(config);
    config_            = std::move(config);
    maxCooldown_       = config_.cooldown;
    remainingCooldown_ = std::min(remainingCooldown_, config_.cooldown);

    if (active_) {
      if (config_.duration <= 0.0f) {
        unlimited_         = true;
        maxDuration_       = 0.0f;
        remainingDuration_ = 0.0f;
      } else if (unlimited_) {
        unlimited_         = false;
        maxDuration_       = config_.duration;
        remainingDuration_ = config_.duration;
      } else {
        maxDuration_       = config_.duration;
        remainingDuration_ = std::min(remainingDuration_, config_.duration);
      }
      SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
    }
  }

  StartResult OpenStealthController::TryStart(const StartRequest& request, std::vector<Command>& outCommands)
  {
    if (active_) {
      return StartResult::AlreadyActive;
    }
    if (!request.ignoreCooldown && remainingCooldown_ > 0.0f) {
      return StartResult::OnCooldown;
    }

    active_                        = true;
    pendingCloseActivationCheck_   = true;
    ambushAvailable_               = true;
    ambushWindowRemaining_         = 0.0f;
    maxThreatProgress_             = 0.0f;
    dashHoldElapsed_               = 0.0f;
    dashHoldTargetId_              = 0u;
    lightExposureTimer_            = 0.0f;
    lastBreakReason_               = BreakReason::None;

    if (request.useDefaultDuration) {
      if (config_.duration <= 0.0f) {
        unlimited_         = true;
        maxDuration_       = 0.0f;
        remainingDuration_ = 0.0f;
      } else {
        unlimited_         = false;
        maxDuration_       = config_.duration;
        remainingDuration_ = config_.duration;
      }
    } else if (!std::isfinite(request.durationSeconds) || request.durationSeconds <= 0.0f) {
      unlimited_         = true;
      maxDuration_       = 0.0f;
      remainingDuration_ = 0.0f;
    } else {
      unlimited_         = false;
      maxDuration_       = std::clamp(request.durationSeconds, 0.05f, 3600.0f);
      remainingDuration_ = maxDuration_;
    }

    maxCooldown_ = config_.cooldown;
    if (!config_.pauseCooldownWhileActive) {
      remainingCooldown_ = config_.cooldown;
    }

    for (auto& [id, track] : tracks_) {
      track.coneProgress = 0.0f;
    }

    Command cmd{};
    cmd.type                 = CommandType::EnableStealth;
    cmd.speedBonus           = config_.speedBonus;
    cmd.playerStealthAlpha   = config_.playerStealthAlpha;
    cmd.shadowEffectShader   = config_.shadowEffectShader;
    cmd.isUnlimited          = unlimited_;
    cmd.durationSeconds      = remainingDuration_;
    cmd.spawnEntryPhantom    = config_.enableEntryPhantom;
    cmd.entryPhantomDuration = config_.entryPhantomDuration;
    outCommands.push_back(cmd);

    SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
    return StartResult::Accepted;
  }

  StartResult OpenStealthController::ToggleHotkey(std::vector<Command>& outCommands)
  {
    if (active_) {
      if (!config_.hotkeyCanCancelShroud) {
        return StartResult::AlreadyActive;
      }
      Stop(BreakReason::ManualToggle, outCommands);
      return StartResult::Accepted;
    }
    StartRequest req{};
    req.useDefaultDuration = true;
    req.ignoreCooldown     = false;
    return TryStart(req, outCommands);
  }

  void OpenStealthController::Stop(BreakReason reason, std::vector<Command>& outCommands)
  {
    if (!active_) {
      return;
    }
    StopInternal(reason, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands);
  }

  void OpenStealthController::Reset(std::vector<Command>& outCommands)
  {
    const bool wasActive = active_;
    active_                        = false;
    unlimited_                     = false;
    pendingCloseActivationCheck_   = false;
    remainingDuration_             = 0.0f;
    maxDuration_                   = 0.0f;
    remainingCooldown_             = 0.0f;
    maxCooldown_                   = 0.0f;
    maxThreatProgress_             = 0.0f;
    dashHoldElapsed_               = 0.0f;
    dashHoldTargetId_              = 0u;
    lightExposureTimer_            = 0.0f;
    ambushAvailable_               = false;
    ambushWindowRemaining_         = 0.0f;
    lastBreakReason_               = BreakReason::LifecycleReset;
    tracks_.clear();
    renderFrame_ = {};

    if (wasActive) {
      Command cmd{};
      cmd.type        = CommandType::DisableStealth;
      cmd.breakReason = BreakReason::LifecycleReset;
      outCommands.push_back(cmd);
    }
  }

  void OpenStealthController::Tick(const FrameInput& input, std::vector<Command>& outCommands)
  {
    const float dt = SanitizeDelta(input.deltaSeconds);

    // 1. Always tick HighAlert timers on all tracked actors (persists across exit/re-entry).
    for (auto& [id, track] : tracks_) {
      track.seenThisTick = false;
      if (track.highAlertRemaining > 0.0f) {
        track.highAlertRemaining = std::max(0.0f, track.highAlertRemaining - dt);
      }
    }

    // 2. Tick cooldown (either always when !pauseCooldownWhileActive, or only while inactive).
    if (remainingCooldown_ > 0.0f && (!active_ || !config_.pauseCooldownWhileActive)) {
      remainingCooldown_ = std::max(0.0f, remainingCooldown_ - dt);
    }

    // 3. Tick AmbushWindow while inactive.
    if (!active_ && ambushWindowRemaining_ > 0.0f) {
      ambushWindowRemaining_ = std::max(0.0f, ambushWindowRemaining_ - dt);
      if (ambushWindowRemaining_ <= 0.0f) {
        ambushAvailable_ = false;
      }
    }

    if (!active_) {
      for (auto& [id, track] : tracks_) {
        track.coneProgress = 0.0f;
      }
      PruneInactiveTracks();
      maxThreatProgress_                = 0.0f;
      dashHoldElapsed_                  = 0.0f;
      dashHoldTargetId_                 = 0u;
      lightExposureTimer_               = 0.0f;
      renderFrame_.ambushMarker         = {};
      renderFrame_.lightExposureProgress = 0.0f;
      renderFrame_.enemies.clear();
      renderFrame_.lightZones.clear();
      SyncRenderFrameMetadata(input.playerPosition, input.playerYawRad);
      return;
    }

    // 4. Active session timer check.
    if (!unlimited_) {
      remainingDuration_ = std::max(0.0f, remainingDuration_ - dt);
      if (remainingDuration_ <= 0.0f) {
        StopInternal(BreakReason::TimerExpired, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands);
        SyncRenderFrameMetadata(input.playerPosition, input.playerYawRad);
        return;
      }
    }

    // 5. Sprint break check (disabled by default when BreakOnSprint = false).
    if (input.isPlayerSprinting && config_.breakOnSprint) {
      StopInternal(BreakReason::Sprint, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands);
      SyncRenderFrameMetadata(input.playerPosition, input.playerYawRad);
      return;
    }

    // 6. Update tracked enemies, alert cones, close-activation HighAlert, and render frame.
    const bool runCloseCheck     = pendingCloseActivationCheck_;
    pendingCloseActivationCheck_ = false;

    renderFrame_.enemies.clear();
    renderFrame_.enemies.reserve(input.enemies.size());

    float                 frameMaxThreat = 0.0f;
    const EnemySample*    detector       = nullptr;
    float                 detectorDist   = 0.0f;
    DetectionRadiusResult detectorRadii{};
    bool                  detectorHighAlert = false;
    bool                  detectorBehind    = false;

    for (const auto& enemy : input.enemies) {
      if (enemy.actorFormId == 0) {
        continue;
      }
      const float dist = Distance3D(input.playerPosition, enemy.position);
      if (!std::isfinite(dist) || dist > config_.scanRadius) {
        continue;
      }

      auto& track        = tracks_[enemy.actorFormId];
      track.seenThisTick = true;

      const float      dist2D     = Distance2D(input.playerPosition, enemy.position);
      const bool       isBehind   = IsPlayerBehindEnemy(enemy.position, enemy.facingYawRad, input.playerPosition);
      const VisionZone zone       = ClassifyVisionZone(enemy.position, enemy.facingYawRad, input.playerPosition, config_);
      const bool       canSeeZone = (zone != VisionZone::Outside) || !config_.visionConeOnly;

      // Close-activation HighAlert check on first tick after entering Shroud of Shadow (only when enemy can see player).
      if (runCloseCheck && canSeeZone && enemy.hasLOS && config_.highAlertDuration > 0.0f &&
          config_.closeActivationRatio > 0.0f) {
        const auto baseRadii = ComputeVisionDetectionRadius(
          input.playerSneak, enemy.level, zone, track.highAlertRemaining > 0.0f, config_, enemy.isInCombat);
        const float closeRadius = baseRadii.effectiveRadius * config_.closeActivationRatio;
        if (closeRadius > 0.0f && dist2D <= closeRadius &&
            IsWithinVerticalRange(enemy.position.z, input.playerPosition.z, closeRadius, config_)) {
          track.highAlertRemaining = std::max(track.highAlertRemaining, config_.highAlertDuration);
        }
      }

      const bool isHighAlert = track.highAlertRemaining > 0.0f;
      const auto radii =
        ComputeVisionDetectionRadius(input.playerSneak, enemy.level, zone, isHighAlert, config_, enemy.isInCombat);

      if (canSeeZone && radii.effectiveRadius > 0.0f && dist2D <= radii.effectiveRadius &&
          IsWithinVerticalRange(enemy.position.z, input.playerPosition.z, radii.effectiveRadius, config_) &&
          enemy.hasLOS) {
        track.coneYawRad = ComputeHeadingYaw(enemy.position, input.playerPosition);
        const float rate = ComputeVisionConeFillRate(
          input.playerSneak, dist2D, radii.effectiveRadius, zone, isHighAlert, config_);
        track.coneProgress = std::min(1.0f, track.coneProgress + rate * dt);
        if (track.coneProgress >= 1.0f && !detector) {
          detector          = &enemy;
          detectorDist      = dist2D;
          detectorRadii     = radii;
          detectorHighAlert = isHighAlert;
          detectorBehind    = isBehind;
        }
      } else {
        // Freeze coneYawRad and smoothly decay coneProgress (also covers slipping behind enemy into blind spot).
        track.coneProgress = std::max(0.0f, track.coneProgress - config_.decaySpeed * dt);
      }

      frameMaxThreat = std::max(frameMaxThreat, track.coneProgress);

      renderFrame_.enemies.push_back(EnemyRenderTrack{
        .actorFormId         = enemy.actorFormId,
        .position            = enemy.position,
        .facingYawRad        = enemy.facingYawRad,
        .visualRadius        = radii.visualRadius,
        .effectiveRadius     = radii.effectiveRadius,
        .coneProgress        = track.coneProgress,
        .coneYawRad          = track.coneYawRad,
        .coneHalfAngleDeg    = config_.coneHalfAngleDeg,
        .hasLOS              = enemy.hasLOS,
        .isHighAlert         = isHighAlert,
        .isHighLevel         = radii.isHighLevel,
        .isHostileOrInCombat = enemy.isHostileOrInCombat,
        .isInCombat          = enemy.isInCombat,
        .isBehindEnemy       = isBehind,
      });
    }

    // Decay cones for enemies not seen this tick and prune stale entries.
    for (auto& [id, track] : tracks_) {
      if (!track.seenThisTick && track.coneProgress > 0.0f) {
        track.coneProgress = std::max(0.0f, track.coneProgress - config_.decaySpeed * dt);
      }
    }
    PruneInactiveTracks();

    maxThreatProgress_ = frameMaxThreat;

    // 6b. Evaluate live crosshair target for the Sekiro-style Shadow Dash readiness mark.
    renderFrame_.ambushMarker = {};
    ShadowDashPlan activeDashPlan{};
    if (config_.enableShadowDash && input.hasCrosshairTarget && input.crosshairTarget.isValidTarget &&
        input.crosshairTarget.actorFormId != 0u) {
      float targetVisualRadius = 0.0f;
      for (const auto& tracked : renderFrame_.enemies) {
        if (tracked.actorFormId == input.crosshairTarget.actorFormId) {
          targetVisualRadius = tracked.visualRadius;
          break;
        }
      }
      if (targetVisualRadius <= 0.0f) {
        targetVisualRadius = ComputeDetectionRadius(
                               input.playerSneak,
                               input.crosshairTarget.level,
                               false,
                               IsEnemyHighAlert(input.crosshairTarget.actorFormId),
                               config_,
                               input.crosshairTarget.isInCombat)
                               .visualRadius;
      }

      activeDashPlan = ComputeShadowDashPlan(
        input.playerPosition,
        input.crosshairTarget.position,
        input.crosshairTarget.facingYawRad,
        input.crosshairTarget.hasLOS,
        config_,
        targetVisualRadius);
      if (activeDashPlan.shouldDash) {
        const Vec3 torso = (input.crosshairTarget.torsoPosition.x != 0.0f || input.crosshairTarget.torsoPosition.y != 0.0f ||
                            input.crosshairTarget.torsoPosition.z != 0.0f)
                             ? input.crosshairTarget.torsoPosition
                             : Vec3{input.crosshairTarget.position.x, input.crosshairTarget.position.y, input.crosshairTarget.position.z + 85.0f};
        renderFrame_.ambushMarker = AmbushTargetMarker{
          .valid          = true,
          .actorFormId    = input.crosshairTarget.actorFormId,
          .worldPos       = torso,
          .distance       = Distance3D(input.playerPosition, input.crosshairTarget.position),
          .chargeProgress = 0.0f,
        };
      }
    }

    // 6c. Bright light zones: populate render list and dispel Shroud of Shadow after LightDispelDelay.
    renderFrame_.lightZones.clear();
    renderFrame_.lightZones.reserve(input.lightZones.size());
    bool anyLightInside = false;
    for (const auto& light : input.lightZones) {
      const bool inside =
        light.hasLOS && light.radius > 0.0f && Distance3D(input.playerPosition, light.position) <= light.radius;
      if (inside) {
        anyLightInside = true;
      }
      renderFrame_.lightZones.push_back(LightZoneRenderData{
        .position     = light.position,
        .radius       = light.radius,
        .intensity    = light.intensity,
        .hasLOS       = light.hasLOS,
        .playerInside = inside,
      });
    }

    if (config_.breakOnLightZones) {
      const bool exposedNow = input.isPlayerHoldingTorch || anyLightInside;
      if (exposedNow) {
        if (input.isPlayerHoldingTorch || config_.lightDispelDelay <= 1e-4f) {
          lightExposureTimer_ = config_.lightDispelDelay;
        } else {
          lightExposureTimer_ += dt;
        }
        renderFrame_.lightExposureProgress =
          (config_.lightDispelDelay > 1e-4f) ? std::clamp(lightExposureTimer_ / config_.lightDispelDelay, 0.0f, 1.0f) : 1.0f;
        if (lightExposureTimer_ >= config_.lightDispelDelay) {
          StopInternal(BreakReason::ExposedToLight, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands);
          SyncRenderFrameMetadata(input.playerPosition, input.playerYawRad);
          return;
        }
      } else {
        lightExposureTimer_ = std::max(0.0f, lightExposureTimer_ - dt * 2.0f);
        renderFrame_.lightExposureProgress =
          (config_.lightDispelDelay > 1e-4f) ? std::clamp(lightExposureTimer_ / config_.lightDispelDelay, 0.0f, 1.0f) : 0.0f;
      }
    } else {
      lightExposureTimer_                = 0.0f;
      renderFrame_.lightExposureProgress = 0.0f;
    }

    // 7. Handle full cone detection.
    if (detector != nullptr) {
      if (config_.highAlertDuration > 0.0f) {
        tracks_[detector->actorFormId].highAlertRemaining =
          std::max(tracks_[detector->actorFormId].highAlertRemaining, config_.highAlertDuration);

        // Spread HighAlert to all members of the same CombatGroup for hostile/combat enemies.
        if (detector->isHostileOrInCombat && detector->combatGroupId != 0) {
          for (const auto& ally : input.enemies) {
            if (ally.actorFormId != 0 && ally.combatGroupId == detector->combatGroupId) {
              auto& allyTrack              = tracks_[ally.actorFormId];
              allyTrack.highAlertRemaining = std::max(allyTrack.highAlertRemaining, config_.highAlertDuration);
            }
          }
        }
      }

      Command reveal{};
      reveal.type                    = CommandType::RevealToEnemy;
      reveal.detectorFormId          = detector->actorFormId;
      reveal.combatGroupId           = detector->combatGroupId;
      reveal.isHostileOrInCombat     = detector->isHostileOrInCombat;
      reveal.revealPosition          = input.playerPosition;
      reveal.detectorDistance        = detectorDist;
      reveal.detectorVisualRadius    = detectorRadii.visualRadius;
      reveal.detectorEffectiveRadius = detectorRadii.effectiveRadius;
      reveal.detectorLevel           = detector->level;
      reveal.playerSneak             = input.playerSneak;
      reveal.wasHighAlert            = detectorHighAlert;
      reveal.wasBehindEnemy          = detectorBehind;
      outCommands.push_back(reveal);

      StopInternal(BreakReason::DetectedByCone, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands);
    }

    // 8. Hold-hotkey (X) Shadow Blink charge ring around the focused assassin diamond.
    if (active_ && config_.enableShadowDash && config_.shadowDashOnHoldHotkey && input.isHotkeyHeldForDash &&
        input.hasValidAmbushWeapon && renderFrame_.ambushMarker.valid && activeDashPlan.shouldDash) {
      if (dashHoldTargetId_ != renderFrame_.ambushMarker.actorFormId) {
        dashHoldElapsed_  = 0.0f;
        dashHoldTargetId_ = renderFrame_.ambushMarker.actorFormId;
      }
      dashHoldElapsed_ += dt;
      const float holdDur = std::max(0.05f, config_.shadowDashHoldDuration);
      const float prog    = std::clamp(dashHoldElapsed_ / holdDur, 0.0f, 1.0f);
      renderFrame_.ambushMarker.chargeProgress = prog;
      if (prog >= 1.0f) {
        const float extraDashWindow = EmitShadowDashCommand(
          input.crosshairTarget.actorFormId,
          input.playerPosition,
          input.crosshairTarget.position,
          activeDashPlan,
          outCommands);
        ambushWindowRemaining_ = config_.ambushWindow + extraDashWindow;
        StopInternal(BreakReason::DaggerAttack, /*clearAmbush=*/false, /*triggerCooldown=*/true, outCommands);
      }
    } else {
      dashHoldElapsed_                         = 0.0f;
      dashHoldTargetId_                        = 0u;
      renderFrame_.ambushMarker.chargeProgress = 0.0f;
    }

    SyncRenderFrameMetadata(input.playerPosition, input.playerYawRad);
  }

  bool OpenStealthController::OnPlayerAttack(const AttackIntent& intent, std::vector<Command>& outCommands)
  {
    if (!active_) {
      return false;
    }

    if (QualifiesForAmbush(intent.weapon, config_.requireDagger)) {
      float extraDashWindow = 0.0f;
      if (config_.enableShadowDash && config_.shadowDashOnAttack && intent.hasCrosshairTarget &&
          intent.crosshairTarget.isValidTarget && intent.crosshairTarget.actorFormId != 0) {
        float targetVisualRadius = 0.0f;
        for (const auto& tracked : renderFrame_.enemies) {
          if (tracked.actorFormId == intent.crosshairTarget.actorFormId) {
            targetVisualRadius = tracked.visualRadius;
            break;
          }
        }
        if (targetVisualRadius <= 0.0f) {
          targetVisualRadius = ComputeDetectionRadius(
                                 intent.playerSneak,
                                 intent.crosshairTarget.level,
                                 false,
                                 IsEnemyHighAlert(intent.crosshairTarget.actorFormId),
                                 config_,
                                 intent.crosshairTarget.isInCombat)
                                 .visualRadius;
        }

        const auto plan = ComputeShadowDashPlan(
          intent.playerPosition,
          intent.crosshairTarget.position,
          intent.crosshairTarget.facingYawRad,
          intent.crosshairTarget.hasLOS,
          config_,
          targetVisualRadius);
        if (plan.shouldDash) {
          extraDashWindow = EmitShadowDashCommand(
            intent.crosshairTarget.actorFormId,
            intent.playerPosition,
            intent.crosshairTarget.position,
            plan,
            outCommands);
        }
      }

      ambushWindowRemaining_ = config_.ambushWindow + extraDashWindow;
      StopInternal(BreakReason::DaggerAttack, /*clearAmbush=*/false, /*triggerCooldown=*/true, outCommands);
      return true;
    }

    if (config_.breakOnNonDaggerAttack) {
      StopInternal(BreakReason::NonDaggerAttack, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands);
    }
    return false;
  }

  bool OpenStealthController::TryConsumeAmbushHit(std::vector<Command>& outCommands)
  {
    if (!ambushAvailable_) {
      return false;
    }
    if (!active_ && ambushWindowRemaining_ <= 0.0f) {
      ambushAvailable_ = false;
      return false;
    }

    ambushAvailable_       = false;
    ambushWindowRemaining_ = 0.0f;

    if (active_) {
      StopInternal(BreakReason::DaggerAttack, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands);
    }
    return true;
  }

  void OpenStealthController::OnSpellCast(std::vector<Command>& outCommands)
  {
    if (active_ && config_.breakOnSpellCast) {
      StopInternal(BreakReason::SpellCast, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands);
    }
  }

  void OpenStealthController::OnActivateObject(std::vector<Command>& outCommands)
  {
    if (active_ && config_.breakOnActivate) {
      StopInternal(BreakReason::Activate, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands);
    }
  }

  void OpenStealthController::OnDamageTaken(std::vector<Command>& outCommands)
  {
    if (active_ && config_.breakOnDamageTaken) {
      StopInternal(BreakReason::DamageTaken, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands);
    }
  }

  void OpenStealthController::OnEquipNonDagger(std::vector<Command>& outCommands)
  {
    if (active_ && config_.breakOnEquipNonDagger) {
      StopInternal(BreakReason::NonDaggerEquip, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands);
    }
  }

  bool OpenStealthController::OnPlayerKill() noexcept
  {
    if (!config_.resetCooldownOnKill) {
      return false;
    }
    const bool hadCooldown = (remainingCooldown_ > 0.0f);
    remainingCooldown_     = 0.0f;
    renderFrame_.remainingCooldown = 0.0f;
    return hadCooldown;
  }

  void OpenStealthController::SetMarkedEnemies(std::span<const TurnSlowMarkVisual> marks)
  {
    renderFrame_.markedEnemies.assign(marks.begin(), marks.end());
  }

  bool OpenStealthController::IsEnemyHighAlert(std::uint32_t actorFormId) const noexcept
  {
    return GetEnemyHighAlertRemaining(actorFormId) > 0.0f;
  }

  float OpenStealthController::GetEnemyHighAlertRemaining(std::uint32_t actorFormId) const noexcept
  {
    const auto it = tracks_.find(actorFormId);
    return (it != tracks_.end()) ? it->second.highAlertRemaining : 0.0f;
  }

  float OpenStealthController::GetEnemyConeProgress(std::uint32_t actorFormId) const noexcept
  {
    const auto it = tracks_.find(actorFormId);
    return (it != tracks_.end()) ? it->second.coneProgress : 0.0f;
  }

  float OpenStealthController::EmitShadowDashCommand(
    std::uint32_t         targetFormId,
    Vec3                  playerPos,
    Vec3                  targetPos,
    const ShadowDashPlan& plan,
    std::vector<Command>& outCommands) const
  {
    const float dashDist = Distance3D(playerPos, plan.primaryDestination);
    const float safeSpd  = std::max(400.0f, config_.shadowDashSpeed);
    float       extraDashWindow =
      config_.shadowBlink ? (config_.shadowBlinkDelay + 0.12f) : std::clamp(dashDist / safeSpd, 0.09f, 0.34f);
    if (config_.ambushPairedBackstab) {
      // Paired dagger backstab reaches its KillActor stab frame ~1.0-2.5s into the animation.
      extraDashWindow += 3.5f;
    } else if (config_.ambushBackstabAnim) {
      // Give the arrival backstab animation ample headroom (even under slow-mo) so AmbushWindow stays open until impact.
      extraDashWindow += 0.65f;
    }

    Command dash{};
    dash.type               = CommandType::ExecuteShadowDash;
    dash.dashTargetFormId   = targetFormId;
    dash.dashTargetPosition = targetPos;
    dash.dashPlan           = plan;
    outCommands.push_back(dash);
    return extraDashWindow;
  }

  void OpenStealthController::StopInternal(
    BreakReason           reason,
    bool                  clearAmbush,
    bool                  triggerCooldown,
    std::vector<Command>& outCommands)
  {
    active_                      = false;
    unlimited_                   = false;
    pendingCloseActivationCheck_ = false;
    remainingDuration_           = 0.0f;
    maxThreatProgress_           = 0.0f;
    dashHoldElapsed_             = 0.0f;
    dashHoldTargetId_            = 0u;
    lightExposureTimer_          = 0.0f;
    lastBreakReason_             = reason;

    if (clearAmbush) {
      ambushAvailable_       = false;
      ambushWindowRemaining_ = 0.0f;
    }

    if (triggerCooldown && config_.pauseCooldownWhileActive) {
      remainingCooldown_ = config_.cooldown;
      maxCooldown_       = config_.cooldown;
    }

    for (auto& [id, track] : tracks_) {
      track.coneProgress = 0.0f;
    }
    renderFrame_.ambushMarker         = {};
    renderFrame_.lightExposureProgress = 0.0f;
    renderFrame_.enemies.clear();
    renderFrame_.lightZones.clear();

    Command cmd{};
    cmd.type        = CommandType::DisableStealth;
    cmd.breakReason = reason;
    outCommands.push_back(cmd);

    SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
  }

  void OpenStealthController::SyncRenderFrameMetadata(Vec3 playerPos, float playerYawRad) noexcept
  {
    renderFrame_.isActive          = active_;
    renderFrame_.isUnlimited       = unlimited_;
    renderFrame_.remainingDuration = remainingDuration_;
    renderFrame_.maxDuration       = maxDuration_;
    renderFrame_.remainingCooldown = remainingCooldown_;
    renderFrame_.maxCooldown       = maxCooldown_;
    renderFrame_.maxThreatProgress = maxThreatProgress_;
    renderFrame_.playerPosition    = playerPos;
    renderFrame_.playerYawRad      = playerYawRad;
  }

  void OpenStealthController::PruneInactiveTracks()
  {
    std::erase_if(tracks_, [](const auto& pair) {
      return pair.second.coneProgress <= 0.0f && pair.second.highAlertRemaining <= 0.0f;
    });
  }
}  // namespace SITD::Domain
