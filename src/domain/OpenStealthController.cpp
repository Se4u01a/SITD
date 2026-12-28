#include "domain/OpenStealthController.h"
#include "domain/NightBlade.h"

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

    bool QualifiesForAmbush(WeaponKind weapon, const OpenStealthConfig& config) noexcept
    {
      if (weapon == WeaponKind::Dagger) {
        return true;
      }
      if (weapon == WeaponKind::Sword) {
        return config.enableSwordNightBlade && config.allowSwordsInShroud;
      }
      if (!config.requireDagger && weapon == WeaponKind::OtherMelee) {
        return true;
      }
      return false;
    }
  }  // namespace

  Vec3 ComputeDirectionalDashVector(float moveRight, float moveForward, float yawRad) noexcept
  {
    const float safeYaw = std::isfinite(yawRad) ? yawRad : 0.0f;
    const float fwdX    = std::sin(safeYaw);
    const float fwdY    = std::cos(safeYaw);
    const float rightX  = std::cos(safeYaw);
    const float rightY  = -std::sin(safeYaw);

    const float safeR = std::isfinite(moveRight) ? moveRight : 0.0f;
    const float safeF = std::isfinite(moveForward) ? moveForward : 0.0f;
    const float lenSq = safeR * safeR + safeF * safeF;
    if (lenSq < 0.01f) {
      return Vec3{fwdX, fwdY, 0.0f};
    }

    const float dx   = fwdX * safeF + rightX * safeR;
    const float dy   = fwdY * safeF + rightY * safeR;
    const float dLen = std::hypot(dx, dy);
    if (!std::isfinite(dLen) || dLen < 1e-4f) {
      return Vec3{fwdX, fwdY, 0.0f};
    }
    return Vec3{dx / dLen, dy / dLen, 0.0f};
  }

  OpenStealthController::OpenStealthController(OpenStealthConfig config) : config_(std::move(config))
  {
    SanitizeConfig(config_);
    shadowPoints_.Reset(config_);
  }

  void OpenStealthController::SetConfig(OpenStealthConfig config) noexcept
  {
    SanitizeConfig(config);
    config_ = std::move(config);
    const float maxCd  = std::max(config_.cooldown, config_.combatCooldown);
    maxCooldown_       = std::min(maxCooldown_, maxCd);
    remainingCooldown_ = std::min(remainingCooldown_, maxCd);
    darkMistCastCooldownMax_       = std::min(darkMistCastCooldownMax_, config_.darkMistCastCooldownSec);
    darkMistCastCooldownRemaining_ = std::min(darkMistCastCooldownRemaining_, config_.darkMistCastCooldownSec);
    shadowPoints_.OnConfigChanged(config_);

    if (active_ && !explicitApiDuration_) {
      const float desiredDur = EffectiveDuration(lastKnownInCombat_);
      if (desiredDur <= 0.0f) {
        unlimited_         = true;
        maxDuration_       = 0.0f;
        remainingDuration_ = 0.0f;
      } else if (unlimited_) {
        unlimited_         = false;
        maxDuration_       = desiredDur;
        remainingDuration_ = desiredDur;
      } else {
        maxDuration_       = desiredDur;
        remainingDuration_ = std::min(remainingDuration_, desiredDur);
      }
    }
    SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
  }

  StartResult OpenStealthController::TryStart(const StartRequest& request, std::vector<Command>& outCommands)
  {
    if (active_) {
      return StartResult::AlreadyActive;
    }
    if (!request.ignoreCooldown && remainingCooldown_ > 0.0f) {
      return StartResult::OnCooldown;
    }
    if (!request.ignoreDetectionCheck && config_.requireLostSightToEnter &&
        detectionEye_.state == DetectionEyeState::Detected) {
      lastKnownInCombat_ = request.isInCombat;
      eyeBlockedFlash_   = 1.0f;
      SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
      return StartResult::DetectedByEnemy;
    }
    if (!shadowPoints_.CanEnterShroud(request.isInCombat, config_)) {
      lastKnownInCombat_ = request.isInCombat;
      shadowPoints_.TriggerInsufficientFlash();
      SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
      return StartResult::InsufficientShadowPoints;
    }

    if (nightBladeActive_) {
      EndNightBladeInternal(&outCommands);
    }
    eyeBlockedFlash_               = 0.0f;
    lostSightElapsed_              = 0.0f;
    lastKnownInCombat_             = request.isInCombat;
    active_                        = true;
    lastBlinkRollback_.valid       = false;
    closeActivationCheckArmed_      = true;
    closeActivationGraceRemaining_  = std::max(0.0f, config_.closeActivationGraceSeconds);
    autoShroudGraceRemaining_       = 0.0f;
    autoShroudAttackGraceRemaining_ = 0.0f;
    prevHoldRejected_              = false;
    ambushAvailable_               = true;
    ambushWindowRemaining_         = 0.0f;
    maxThreatProgress_             = 0.0f;
    dashHoldElapsed_               = 0.0f;
    dashHoldTargetId_              = 0u;
    ClearAutoFocusState();
    pendingFocusTriggerRemaining_  = 0.0f;
    pendingFocusHasValidWeapon_    = false;
    directionalDashPauseRemaining_ = 0.0f;
    darkMistHoldElapsed_           = 0.0f;
    darkMistHoldVisualProgress_    = 0.0f;
    darkMistHoldRejected_          = false;
    darkMistHoldConsumed_          = true;
    shroudCancelHoldElapsed_       = 0.0f;
    shroudCancelHoldVisualProgress_ = 0.0f;
    shroudCancelHoldConsumed_      = true;
    lastBreakReason_               = BreakReason::None;
    shadowPoints_.OnEnterShroud(request.isInCombat, config_);

    if (request.useDefaultDuration) {
      explicitApiDuration_   = false;
      const float desiredDur = EffectiveDuration(request.isInCombat);
      if (desiredDur <= 0.0f) {
        unlimited_         = true;
        maxDuration_       = 0.0f;
        remainingDuration_ = 0.0f;
      } else {
        unlimited_         = false;
        maxDuration_       = desiredDur;
        remainingDuration_ = desiredDur;
      }
    } else if (!std::isfinite(request.durationSeconds) || request.durationSeconds <= 0.0f) {
      explicitApiDuration_ = true;
      unlimited_           = true;
      maxDuration_         = 0.0f;
      remainingDuration_   = 0.0f;
    } else {
      explicitApiDuration_ = true;
      unlimited_           = false;
      maxDuration_         = std::clamp(request.durationSeconds, 0.05f, 3600.0f);
      remainingDuration_   = maxDuration_;
    }

    const float enterCd = EffectiveCooldown(request.isInCombat);
    maxCooldown_        = enterCd;
    if (!config_.pauseCooldownWhileActive) {
      remainingCooldown_ = enterCd;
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

  StartResult OpenStealthController::ToggleHotkey(std::vector<Command>& outCommands, bool isInCombat)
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
    req.isInCombat         = isInCombat;
    return TryStart(req, outCommands);
  }

  StartResult OpenStealthController::OnHotkeyPress(const HotkeyPressContext& ctx, std::vector<Command>& outCommands)
  {
    if (!active_) {
      const bool  isSwordFocus  = (focusedActionProfile_ == StealthWeaponProfile::Sword && config_.enableSwordNightBlade);
      const bool  allowOutFocus = isSwordFocus ? config_.nightBladeAllowOutOfShroud : config_.shadowBlinkAllowOutOfShroud;
      const bool  actionEnabled = isSwordFocus ? config_.enableSwordNightBlade : config_.enableShadowDash;
      const float actionCost    = isSwordFocus ? config_.nightBladeCost : config_.shadowBlinkCost;
      const bool  outOfShroudFocusReady =
        allowOutFocus && config_.enableAutoFocus && actionEnabled && ctx.hasValidAmbushWeapon && focusReady_ &&
        focusedTargetId_ != 0u && focusedDashPlan_.shouldDash && shadowPoints_.CanAfford(actionCost, config_);
      if (outOfShroudFocusReady) {
        dashDoubleTapRemaining_ = 0.0f;
        const float beforePts   = shadowPoints_.GetCurrent();
        (void)shadowPoints_.TrySpend(actionCost, config_);
        const float spentCost = std::max(0.0f, beforePts - shadowPoints_.GetCurrent());
        if (!isSwordFocus) {
          pendingBlinkRefundCost_ = spentCost;
          lastBlinkRollback_      = PreBlinkSnapshot{
            .valid           = true,
            .hadShroudActive = false,
            .spentCost       = spentCost,
          };
        }
        const float extraWindow = isSwordFocus
                                    ? EmitNightBladeCommand(focusedTargetId_, focusedTargetPos_, focusedDashPlan_, outCommands)
                                    : EmitShadowDashCommand(
                                        focusedTargetId_, focusedPlayerPos_, focusedTargetPos_, focusedDashPlan_, outCommands);
        ambushAvailable_            = true;
        ambushWindowRemaining_      = config_.ambushWindow + extraWindow;
        darkMistHoldElapsed_        = 0.0f;
        darkMistHoldVisualProgress_ = 0.0f;
        darkMistHoldRejected_       = false;
        darkMistHoldConsumed_       = true;
        shroudCancelHoldElapsed_        = 0.0f;
        shroudCancelHoldVisualProgress_ = 0.0f;
        shroudCancelHoldConsumed_       = true;
        ClearAutoFocusState();
        renderFrame_.ambushMarker = {};
        SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
        return StartResult::Accepted;
      }

      StartRequest req{};
      req.useDefaultDuration = true;
      req.ignoreCooldown     = false;
      req.isInCombat         = ctx.isInCombat;
      // Directional Shadow Dash is Shroud-only, so do not arm double-tap on entry press.
      dashDoubleTapRemaining_ = 0.0f;
      return TryStart(req, outCommands);
    }

    if (pendingFocusTriggerRemaining_ > 0.0f) {
      pendingFocusTriggerRemaining_ = 0.0f;
      pendingFocusHasValidWeapon_   = false;
      dashDoubleTapRemaining_       = 0.0f;
      return TryEmitDirectionalDash(ctx, outCommands);
    }

    const bool  isSwordFocus  = (focusedActionProfile_ == StealthWeaponProfile::Sword && config_.enableSwordNightBlade);
    const bool  actionEnabled = isSwordFocus ? config_.enableSwordNightBlade : config_.enableShadowDash;
    const float actionCost    = isSwordFocus ? config_.nightBladeCost : config_.shadowBlinkCost;
    const bool  focusTriggerReady =
      config_.enableAutoFocus && actionEnabled && ctx.hasValidAmbushWeapon && focusReady_ &&
      focusedTargetId_ != 0u && focusedDashPlan_.shouldDash;

    if (focusTriggerReady) {
      if (shadowPoints_.CanAfford(actionCost, config_)) {
        if (config_.dashInputMode == 0u) {
          dashDoubleTapRemaining_ = 0.0f;
          const float beforePts   = shadowPoints_.GetCurrent();
          (void)shadowPoints_.TrySpend(actionCost, config_);
          const float spentCost = std::max(0.0f, beforePts - shadowPoints_.GetCurrent());
          if (!isSwordFocus) {
            pendingBlinkRefundCost_ = spentCost;
            lastBlinkRollback_      = PreBlinkSnapshot{
              .valid             = true,
              .hadShroudActive   = true,
              .hadUnlimited      = unlimited_,
              .hadExplicitApiDur = explicitApiDuration_,
              .remDur            = remainingDuration_,
              .maxDur            = maxDuration_,
              .remCd             = remainingCooldown_,
              .maxCd             = maxCooldown_,
              .spentCost         = spentCost,
            };
          }
          const float extraWindow = isSwordFocus
                                      ? EmitNightBladeCommand(focusedTargetId_, focusedTargetPos_, focusedDashPlan_, outCommands)
                                      : EmitShadowDashCommand(
                                          focusedTargetId_, focusedPlayerPos_, focusedTargetPos_, focusedDashPlan_, outCommands);
          ambushWindowRemaining_      = config_.ambushWindow + extraWindow;
          darkMistHoldElapsed_        = 0.0f;
          darkMistHoldVisualProgress_ = 0.0f;
          darkMistHoldRejected_       = false;
          darkMistHoldConsumed_       = true;
          shroudCancelHoldElapsed_        = 0.0f;
          shroudCancelHoldVisualProgress_ = 0.0f;
          shroudCancelHoldConsumed_       = true;
          StopInternal(
            isSwordFocus ? BreakReason::NightBladeEntry : BreakReason::DaggerAttack,
            /*clearAmbush=*/false,
            /*triggerCooldown=*/true,
            outCommands,
            lastKnownInCombat_);
          return StartResult::Accepted;
        }
        pendingFocusTriggerRemaining_ = config_.dashBufferWindowSec;
        pendingFocusHasValidWeapon_   = ctx.hasValidAmbushWeapon;
        pendingFocusActionProfile_    = isSwordFocus ? StealthWeaponProfile::Sword : StealthWeaponProfile::Dagger;
        dashDoubleTapRemaining_       = config_.dashDoubleTapWindowSec;
        return StartResult::Accepted;
      }

      if (config_.enableDirectionalDash && dashDoubleTapRemaining_ > 0.0f) {
        dashDoubleTapRemaining_ = 0.0f;
        return TryEmitDirectionalDash(ctx, outCommands);
      }

      shadowPoints_.TriggerInsufficientFlash();
      if (config_.enableDirectionalDash) {
        dashDoubleTapRemaining_ = config_.dashDoubleTapWindowSec;
      }
      SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
      return StartResult::InsufficientShadowPoints;
    }

    if (config_.enableDirectionalDash && dashDoubleTapRemaining_ > 0.0f) {
      dashDoubleTapRemaining_ = 0.0f;
      return TryEmitDirectionalDash(ctx, outCommands);
    }

    if (config_.enableAutoFocus && renderFrame_.ambushMarker.valid && !renderFrame_.ambushMarker.hasEnoughPoints &&
        ctx.hasValidAmbushWeapon) {
      shadowPoints_.TriggerInsufficientFlash();
      if (config_.enableDirectionalDash) {
        dashDoubleTapRemaining_ = config_.dashDoubleTapWindowSec;
      }
      SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
      return StartResult::InsufficientShadowPoints;
    }

    if (config_.hotkeyCanCancelShroud) {
      Stop(BreakReason::ManualToggle, outCommands);
      return StartResult::Accepted;
    }

    if (config_.enableDirectionalDash) {
      dashDoubleTapRemaining_ = config_.dashDoubleTapWindowSec;
    }
    return StartResult::AlreadyActive;
  }

  StartResult OpenStealthController::TryEmitDirectionalDash(const HotkeyPressContext& ctx, std::vector<Command>& outCommands)
  {
    if (!active_ || !config_.enableDirectionalDash) {
      return StartResult::AlreadyActive;
    }
    if (directionalDashCooldownRemaining_ > 0.0f) {
      return StartResult::OnCooldown;
    }
    const float staminaCost = std::max(0.0f, config_.dashStaminaCost);
    if (staminaCost > 0.0f && ctx.currentStamina + 1e-4f < staminaCost) {
      return StartResult::InsufficientStamina;
    }
    if (config_.dashPointCost > 0.0f && !shadowPoints_.TrySpend(config_.dashPointCost, config_)) {
      SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
      return StartResult::InsufficientShadowPoints;
    }

    directionalDashCooldownRemaining_ = config_.dashCooldownSec;
    directionalDashPauseRemaining_    = config_.dashDurationSec;
    darkMistHoldElapsed_              = 0.0f;
    darkMistHoldVisualProgress_       = 0.0f;
    darkMistHoldRejected_             = false;
    darkMistHoldConsumed_             = true;
    shroudCancelHoldElapsed_          = 0.0f;
    shroudCancelHoldVisualProgress_   = 0.0f;
    shroudCancelHoldConsumed_         = true;

    Command cmd{};
    cmd.type                             = CommandType::ExecuteDirectionalDash;
    cmd.directionalDashDir               = ComputeDirectionalDashVector(ctx.moveRight, ctx.moveForward, ctx.cameraYawRad);
    cmd.directionalDashDistance          = config_.dashDistance;
    cmd.directionalDashDuration          = config_.dashDurationSec;
    cmd.directionalDashPassThroughActors = config_.dashPassThroughActors;
    cmd.directionalDashDissolveAlpha     = config_.dashDissolveAlpha;
    cmd.directionalDashStaminaCost       = staminaCost;
    outCommands.push_back(cmd);

    if (config_.enableDarkMist && config_.darkMistWeakOnDash &&
        (ctx.isInCombat || lastKnownInCombat_ || reflexActive_)) {
      const Vec3 origin     = ctx.hasPlayerPosition ? ctx.playerPosition : renderFrame_.playerPosition;
      const Vec3 mistCenter{origin.x, origin.y, origin.z + 55.0f};
      darkMist_.Spawn(mistCenter, config_, DarkMistTier::Weak);

      Command mistCmd{};
      mistCmd.type               = CommandType::SpawnDarkMist;
      mistCmd.mistPosition       = mistCenter;
      mistCmd.mistRadius         = config_.darkMistWeakRadius;
      mistCmd.mistFromManualCast = false;
      mistCmd.mistTier           = DarkMistTier::Weak;
      outCommands.push_back(mistCmd);
    }

    SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
    return StartResult::Accepted;
  }

  void OpenStealthController::ClearAutoFocusState() noexcept
  {
    focusedTargetId_          = 0u;
    focusedActionProfile_     = StealthWeaponProfile::Dagger;
    focusElapsed_             = 0.0f;
    focusHysteresisRemaining_ = 0.0f;
    focusReady_               = false;
    focusReadySoundPlayed_    = false;
    focusedPlayerPos_         = {};
    focusedTargetPos_         = {};
    focusedTargetTorso_       = {};
    focusedDashPlan_          = {};
  }

  void OpenStealthController::Stop(BreakReason reason, std::vector<Command>& outCommands)
  {
    if (!active_) {
      return;
    }
    lastBlinkRollback_.valid = false;
    StopInternal(reason, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, lastKnownInCombat_);
  }

  void OpenStealthController::Reset(std::vector<Command>& outCommands)
  {
    const bool wasActive = active_;
    if (reflexActive_) {
      CancelReflexWindow(&outCommands, ReflexOutcome::Canceled);
    }
    if (nightBladeActive_) {
      EndNightBladeInternal(&outCommands);
    }
    reflexCooldownRemaining_       = 0.0f;
    reflexElapsed_                 = 0.0f;
    reflexMaxDuration_             = 0.0f;
    reflexRevealCmd_               = {};
    lastBlinkRollback_.valid       = false;
    darkMist_.Clear();
    darkMistHoldElapsed_           = 0.0f;
    darkMistHoldVisualProgress_    = 0.0f;
    darkMistCastCooldownRemaining_ = 0.0f;
    darkMistCastCooldownMax_       = 0.0f;
    darkMistBurstEyeUnlockRemaining_ = 0.0f;
    darkMistKillEyeUnlockRemaining_  = 0.0f;
    darkMistHoldRejected_          = false;
    darkMistHoldConsumed_          = false;
    shroudCancelHoldElapsed_       = 0.0f;
    shroudCancelHoldVisualProgress_ = 0.0f;
    shroudCancelHoldConsumed_      = false;
    darkMistCastRejectReason_      = DarkMistCastRejectReason::None;
    strongMistAmbushCooldowns_.clear();
    active_                        = false;
    unlimited_                     = false;
    explicitApiDuration_           = false;
    closeActivationCheckArmed_      = false;
    closeActivationGraceRemaining_  = 0.0f;
    autoShroudGraceRemaining_       = 0.0f;
    autoShroudAttackGraceRemaining_ = 0.0f;
    lastKnownInCombat_             = false;
    prevHoldRejected_              = false;
    remainingDuration_             = 0.0f;
    maxDuration_                   = 0.0f;
    remainingCooldown_             = 0.0f;
    maxCooldown_                   = 0.0f;
    maxThreatProgress_             = 0.0f;
    dashHoldElapsed_                  = 0.0f;
    dashHoldTargetId_                 = 0u;
    ClearAutoFocusState();
    dashDoubleTapRemaining_           = 0.0f;
    pendingFocusTriggerRemaining_     = 0.0f;
    pendingFocusHasValidWeapon_       = false;
    directionalDashCooldownRemaining_ = 0.0f;
    directionalDashPauseRemaining_    = 0.0f;
    ambushAvailable_                  = false;
    ambushWindowRemaining_            = 0.0f;
    pendingBlinkRefundCost_           = 0.0f;
    lastBlinkRollback_.valid          = false;
    lastAmbushTargetFormId_           = 0u;
    lastAmbushKillWindowRemaining_    = 0.0f;
    lastAmbushOneShotWindowRemaining_ = 0.0f;
    lastAmbushAppliedMark_            = false;
    hasSmoothedLight_                 = false;
    smoothedLightLevel_               = 55.0f;
    lightRadiusMult_                  = 1.0f;
    lightFillMult_                    = 1.0f;
    lostSightElapsed_                 = 0.0f;
    eyeBlockedFlash_                  = 0.0f;
    detectionEye_                     = {};
    lastBreakReason_                  = BreakReason::LifecycleReset;
    shadowPoints_.Reset(config_);
    tracks_.clear();
    renderFrame_ = {};
    SyncRenderFrameMetadata({}, 0.0f);

    if (wasActive) {
      Command cmd{};
      cmd.type        = CommandType::DisableStealth;
      cmd.breakReason = BreakReason::LifecycleReset;
      outCommands.push_back(cmd);
    }
  }

  void OpenStealthController::Tick(const FrameInput& input, std::vector<Command>& outCommands)
  {
    lastBlinkRollback_.valid = false;
    const float dt     = SanitizeDelta(input.deltaSeconds);
    const float realDt = (std::isfinite(input.realDeltaSeconds) && input.realDeltaSeconds >= 0.0f)
                           ? SanitizeDelta(input.realDeltaSeconds)
                           : dt;
    shadowPoints_.SyncMaxForSneak(input.playerSneak, config_);

    if (directionalDashCooldownRemaining_ > 0.0f) {
      directionalDashCooldownRemaining_ = std::max(0.0f, directionalDashCooldownRemaining_ - dt);
    }
    if (dashDoubleTapRemaining_ > 0.0f) {
      dashDoubleTapRemaining_ = std::max(0.0f, dashDoubleTapRemaining_ - realDt);
    }
    if (reflexCooldownRemaining_ > 0.0f) {
      reflexCooldownRemaining_ = std::max(0.0f, reflexCooldownRemaining_ - dt);
    }
    if (darkMistCastCooldownRemaining_ > 0.0f) {
      darkMistCastCooldownRemaining_ = std::max(0.0f, darkMistCastCooldownRemaining_ - dt);
    }
    if (darkMistBurstEyeUnlockRemaining_ > 0.0f) {
      darkMistBurstEyeUnlockRemaining_ = std::max(0.0f, darkMistBurstEyeUnlockRemaining_ - dt);
    }
    if (darkMistKillEyeUnlockRemaining_ > 0.0f) {
      darkMistKillEyeUnlockRemaining_ = std::max(0.0f, darkMistKillEyeUnlockRemaining_ - dt);
    }
    darkMistCastRejectReason_ = DarkMistCastRejectReason::None;
    darkMist_.Tick(dt);
    if (!strongMistAmbushCooldowns_.empty()) {
      for (auto& [id, rem] : strongMistAmbushCooldowns_) {
        rem = std::max(0.0f, rem - dt);
      }
      std::erase_if(strongMistAmbushCooldowns_, [](const auto& pair) { return pair.second <= 0.0f; });
    }

    // Process manual hold-X Dark Mist BEFORE playerInMist / Reflex checks so a cast during
    // Reflex Window or under Detected immediately cuts LOS and resolves on the exact same frame.
    UpdateManualDarkMistHold(input, realDt, outCommands);

    if (config_.enableDynamicLighting && std::isfinite(input.playerLightLevel) && input.playerLightLevel >= 0.0f) {
      if (!hasSmoothedLight_) {
        smoothedLightLevel_ = input.playerLightLevel;
        hasSmoothedLight_   = true;
      } else {
        const float alpha   = 1.0f - std::exp(-config_.lightSmoothSpeed * dt);
        smoothedLightLevel_ += (input.playerLightLevel - smoothedLightLevel_) * alpha;
      }
      const auto lm    = ComputeLightMultipliers(smoothedLightLevel_, config_);
      lightRadiusMult_ = lm.radiusMult;
      lightFillMult_   = lm.fillSpeedMult;
    } else {
      lightRadiusMult_ = 1.0f;
      lightFillMult_   = 1.0f;
    }

    bool anyEnemyInCombat = false;
    for (const auto& enemy : input.enemies) {
      if (enemy.actorFormId != 0 && enemy.isInCombat) {
        const float dist = Distance3D(input.playerPosition, enemy.position);
        if (std::isfinite(dist) && dist <= config_.scanRadius) {
          anyEnemyInCombat = true;
          break;
        }
      }
    }
    const bool effectiveInCombat = input.isPlayerInCombat || anyEnemyInCombat;
    lastKnownInCombat_           = effectiveInCombat;

    const Vec3 playerHead{input.playerPosition.x, input.playerPosition.y, input.playerPosition.z + 110.0f};
    const bool playerInMist = darkMist_.IsPointInside(playerHead) || darkMist_.IsPointInside(input.playerPosition);

    // Active Reflex Window runs on real unscaled dt even if player swung/blinked (Shroud exited via DaggerAttack/NightBladeEntry).
    std::uint32_t reflexCanceledSpotterId = 0u;
    if (reflexActive_) {
      if (input.hasReflexSpotterPosition) {
        reflexSpotterPos_ = input.reflexSpotterPosition;
      } else {
        for (const auto& enemy : input.enemies) {
          if (enemy.actorFormId == reflexSpotterFormId_) {
            reflexSpotterPos_ = enemy.position;
            break;
          }
        }
      }
      const Vec3 spotterEye{reflexSpotterPos_.x, reflexSpotterPos_.y, reflexSpotterPos_.z + 110.0f};
      const bool mistCutSpotterLOS = darkMist_.DoesBlockSight(
        reflexSpotterPos_, spotterEye, input.playerPosition, playerHead, config_.darkMistCloseVisionRadius);
      reflexElapsed_ += realDt;
      if (!input.isReflexSpotterAlive) {
        reflexCanceledSpotterId = reflexSpotterFormId_;
        CancelReflexWindow(&outCommands, ReflexOutcome::Killed);
      } else if (input.isReflexSpotterStaggered) {
        reflexCanceledSpotterId = reflexSpotterFormId_;
        ResolveSpotterLocalDuel(reflexSpotterFormId_, input.playerPosition, outCommands);
      } else if (mistCutSpotterLOS) {
        reflexCanceledSpotterId = reflexSpotterFormId_;
        CancelReflexWindow(&outCommands, ReflexOutcome::Escaped);
      } else {
        // Check Outcome 2 (Escaped): player left spotter's vision cone, range, vertical band, or LOS.
        bool escapedSpotter = false;
        if (active_ && (!input.enemies.empty() || input.hasReflexSpotterPosition)) {
          const EnemySample* spotterSample = nullptr;
          for (const auto& enemy : input.enemies) {
            if (enemy.actorFormId == reflexSpotterFormId_) {
              spotterSample = &enemy;
              break;
            }
          }
          if (!spotterSample) {
            escapedSpotter = true;
          } else {
            const float      sDist2D = Distance2D(input.playerPosition, spotterSample->position);
            const VisionZone sZone   = ClassifyVisionZone(
              spotterSample->position, spotterSample->facingYawRad, input.playerPosition, config_);
            const bool       sCanSee = (sZone != VisionZone::Outside) || !config_.visionConeOnly;
            const auto       sRadii  = ComputeVisionDetectionRadius(
              input.playerSneak,
              spotterSample->level,
              sZone,
              IsEnemyHighAlert(spotterSample->actorFormId),
              config_,
              lightRadiusMult_,
              spotterSample->isRanged);
            const Vec3  sEye{spotterSample->position.x, spotterSample->position.y, spotterSample->position.z + 110.0f};
            const bool  sInMist = darkMist_.IsPointInsideStrong(spotterSample->position) || darkMist_.IsPointInsideStrong(sEye);
            float       effR    = sRadii.effectiveRadius * (sInMist ? config_.darkMistInsideRadiusMult : 1.0f);
            if (sInMist && config_.darkMistCloseVisionRadius > 0.0f) {
              effR = std::min(effR, config_.darkMistCloseVisionRadius);
            }
            const float sOverlook = (!config_.enableHighGroundVision || sInMist)
                                      ? 0.0f
                                      : std::clamp(spotterSample->overlookDrop, 0.0f, config_.highGroundMaxDrop);
            const float sBaseEffR     = effR;
            const float sExpandedEffR = ComputeHighGroundExpandedRadius(
              sBaseEffR, spotterSample->position.z, input.playerPosition.z, sOverlook, config_);
            const float sDeadZoneR = ComputeHighGroundDeadZoneRadius(
              spotterSample->position.z, input.playerPosition.z, sOverlook, config_);
            if (!sCanSee || sExpandedEffR <= 0.0f || sDist2D > sExpandedEffR * 1.05f ||
                (sDeadZoneR > 1.0f && sDist2D < sDeadZoneR * 0.95f) ||
                !IsWithinVerticalRange(spotterSample->position.z, input.playerPosition.z, sBaseEffR, config_, sOverlook) ||
                !spotterSample->hasLOS) {
              escapedSpotter = true;
            }
          }
        }

        if (escapedSpotter) {
          const std::uint32_t spotterId = reflexSpotterFormId_;
          reflexCanceledSpotterId       = spotterId;
          CancelReflexWindow(&outCommands, ReflexOutcome::Escaped);
          if (config_.reflexEscapePersonalHighAlert && config_.highAlertDuration > 0.0f) {
            auto& spotTrack                        = tracks_[spotterId];
            spotTrack.highAlertRemaining           = std::max(spotTrack.highAlertRemaining, config_.highAlertDuration);
            spotTrack.highAlertFromCloseActivation = false;
          }
        } else {
          if (!input.isExecutingReflexStrike) {
            reflexRemaining_ = std::max(0.0f, reflexRemaining_ - realDt);
          }
          if (reflexRemaining_ <= 0.0f) {
            const std::uint32_t spotterId = reflexSpotterFormId_;
            Command             exitCmd{};
            exitCmd.type                = CommandType::ExitReflexWindow;
            exitCmd.reflexSpotterFormId = spotterId;
            exitCmd.reflexCanceled      = false;
            exitCmd.reflexOutcome       = ReflexOutcome::Timeout;
            outCommands.push_back(exitCmd);

            ApplyGroupHighAlert(
              reflexRevealCmd_.detectorFormId,
              reflexRevealCmd_.combatGroupId,
              reflexRevealCmd_.isHostileOrInCombat,
              input.enemies);

            Command reveal        = reflexRevealCmd_;
            reveal.localDuelOnly  = false;
            reveal.revealPosition = input.playerPosition;
            outCommands.push_back(reveal);

            reflexActive_        = false;
            reflexRemaining_     = 0.0f;
            reflexElapsed_       = 0.0f;
            reflexSpotterFormId_ = 0u;
            reflexRevealCmd_     = {};

            if (active_) {
              StopInternal(BreakReason::DetectedByCone, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, effectiveInCombat);
            }
          }
        }
      }
    }

    if (nightBladeHitIcdRemaining_ > 0.0f) {
      nightBladeHitIcdRemaining_ = std::max(0.0f, nightBladeHitIcdRemaining_ - dt);
    }
    if (nightBladeActive_) {
      nightBladeRemaining_ = std::max(0.0f, nightBladeRemaining_ - dt);
      if (nightBladeRemaining_ <= 0.0f) {
        EndNightBladeInternal(&outCommands);
      }
    }

    if (lastAmbushKillWindowRemaining_ > 0.0f) {
      lastAmbushKillWindowRemaining_ = std::max(0.0f, lastAmbushKillWindowRemaining_ - dt);
      if (lastAmbushKillWindowRemaining_ <= 0.0f) {
        lastAmbushTargetFormId_ = 0u;
        lastAmbushAppliedMark_  = false;
      }
    }
    if (lastAmbushOneShotWindowRemaining_ > 0.0f) {
      lastAmbushOneShotWindowRemaining_ = std::max(0.0f, lastAmbushOneShotWindowRemaining_ - dt);
    }

    // 1. Always tick HighAlert timers on all tracked actors (persists across exit/re-entry).
    for (auto& [id, track] : tracks_) {
      track.seenThisTick = false;
      if (track.highAlertRemaining > 0.0f) {
        track.highAlertRemaining = std::max(0.0f, track.highAlertRemaining - dt);
        if (track.highAlertRemaining <= 0.0f) {
          track.highAlertFromCloseActivation = false;
        }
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

    // 3b. Tick mixed Shadow Points economy (regen while inactive, drain in combat while active after grace).
    const bool shadowDepleted = shadowPoints_.Tick(dt, active_, effectiveInCombat, config_);

    if (!active_) {
      shroudCancelHoldElapsed_        = 0.0f;
      shroudCancelHoldVisualProgress_ = 0.0f;
      if (!input.isHotkeyHeldForDash) {
        shroudCancelHoldConsumed_ = false;
      }
      for (auto& [id, track] : tracks_) {
        track.coneProgress = 0.0f;
      }
      PruneInactiveTracks();
      maxThreatProgress_ = 0.0f;
      renderFrame_.enemies.clear();
      UpdateCrosshairFocusAndBlink(input, dt, realDt, effectiveInCombat, outCommands);
      UpdateDetectionEye(input, dt, effectiveInCombat, playerInMist);
      SyncRenderFrameMetadata(input.playerPosition, input.playerYawRad);
      return;
    }

    if (shadowDepleted) {
      StopInternal(BreakReason::OutOfShadowPoints, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, effectiveInCombat);
      UpdateDetectionEye(input, dt, effectiveInCombat, playerInMist);
      SyncRenderFrameMetadata(input.playerPosition, input.playerYawRad);
      return;
    }

    // 4. Active session timer check (start combat timer if combat begins; reset to unlimited when combat ends).
    if (unlimited_ && effectiveInCombat && !explicitApiDuration_ && config_.combatDuration > 0.0f) {
      unlimited_         = false;
      maxDuration_       = config_.combatDuration;
      remainingDuration_ = config_.combatDuration;
    } else if (!unlimited_ && !effectiveInCombat && !explicitApiDuration_ && config_.duration <= 0.0f) {
      unlimited_         = true;
      maxDuration_       = 0.0f;
      remainingDuration_ = 0.0f;
    }
    if (!unlimited_) {
      remainingDuration_ = std::max(0.0f, remainingDuration_ - dt);
      if (remainingDuration_ <= 0.0f) {
        if (!config_.cooldownOnTimerExpired) {
          remainingCooldown_ = 0.0f;
        }
        StopInternal(
          BreakReason::TimerExpired,
          /*clearAmbush=*/true,
          /*triggerCooldown=*/config_.cooldownOnTimerExpired,
          outCommands,
          effectiveInCombat);
        UpdateDetectionEye(input, dt, effectiveInCombat, playerInMist);
        SyncRenderFrameMetadata(input.playerPosition, input.playerYawRad);
        return;
      }
    }

    // 5. Sprint break check (disabled by default when BreakOnSprint = false).
    if (input.isPlayerSprinting && config_.breakOnSprint) {
      StopInternal(BreakReason::Sprint, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, effectiveInCombat);
      UpdateDetectionEye(input, dt, effectiveInCombat, playerInMist);
      SyncRenderFrameMetadata(input.playerPosition, input.playerYawRad);
      return;
    }

    // 5a. Voluntary Shroud exit via holding X for ShroudCancelHoldDuration real seconds (default 1.0s).
    if (UpdateShroudCancelHold(input, realDt, effectiveInCombat, outCommands)) {
      UpdateDetectionEye(input, dt, effectiveInCombat, playerInMist);
      SyncRenderFrameMetadata(input.playerPosition, input.playerYawRad);
      return;
    }

    // 5b. Post-auto-Shroud grace windows & directional Shadow Dash AlertCone pause.
    const bool  inAutoShroudGrace = (autoShroudGraceRemaining_ > 0.0f);
    const float autoGraceDetectDt = std::max(0.0f, dt - autoShroudGraceRemaining_);
    const float detectDt          = std::max(0.0f, dt - std::max(autoShroudGraceRemaining_, directionalDashPauseRemaining_));
    if (autoShroudGraceRemaining_ > 0.0f) {
      autoShroudGraceRemaining_ = std::max(0.0f, autoShroudGraceRemaining_ - dt);
    }
    if (directionalDashPauseRemaining_ > 0.0f) {
      directionalDashPauseRemaining_ = std::max(0.0f, directionalDashPauseRemaining_ - dt);
    }
    if (autoShroudAttackGraceRemaining_ > 0.0f) {
      autoShroudAttackGraceRemaining_ = std::max(0.0f, autoShroudAttackGraceRemaining_ - dt);
    }

    // 5c. Variant B micro-buffer: fire deferred Auto-Focus action if no second X arrived in time.
    if (pendingFocusTriggerRemaining_ > 0.0f) {
      pendingFocusTriggerRemaining_ = std::max(0.0f, pendingFocusTriggerRemaining_ - realDt);
      if (pendingFocusTriggerRemaining_ <= 0.0f) {
        const bool                 hadWeapon  = pendingFocusHasValidWeapon_;
        const StealthWeaponProfile pendProf   = pendingFocusActionProfile_;
        const bool                 isSword    = (pendProf == StealthWeaponProfile::Sword && config_.enableSwordNightBlade);
        const bool                 enabled    = isSword ? config_.enableSwordNightBlade : config_.enableShadowDash;
        const float                actionCost = isSword ? config_.nightBladeCost : config_.shadowBlinkCost;
        pendingFocusHasValidWeapon_           = false;
        if (hadWeapon && config_.enableAutoFocus && enabled && focusedTargetId_ != 0u &&
            focusedDashPlan_.shouldDash) {
          const float beforePts = shadowPoints_.GetCurrent();
          if (shadowPoints_.TrySpend(actionCost, config_)) {
            const float spentCost = std::max(0.0f, beforePts - shadowPoints_.GetCurrent());
            if (!isSword) {
              pendingBlinkRefundCost_ = spentCost;
              lastBlinkRollback_      = PreBlinkSnapshot{
                .valid             = true,
                .hadShroudActive   = true,
                .hadUnlimited      = unlimited_,
                .hadExplicitApiDur = explicitApiDuration_,
                .remDur            = remainingDuration_,
                .maxDur            = maxDuration_,
                .remCd             = remainingCooldown_,
                .maxCd             = maxCooldown_,
                .spentCost         = spentCost,
              };
            }
            const float extraWindow = isSword
                                        ? EmitNightBladeCommand(focusedTargetId_, focusedTargetPos_, focusedDashPlan_, outCommands)
                                        : EmitShadowDashCommand(
                                            focusedTargetId_, focusedPlayerPos_, focusedTargetPos_, focusedDashPlan_, outCommands);
            ambushWindowRemaining_      = config_.ambushWindow + extraWindow;
            darkMistHoldElapsed_        = 0.0f;
            darkMistHoldVisualProgress_ = 0.0f;
            darkMistHoldRejected_       = false;
            darkMistHoldConsumed_       = true;
            shroudCancelHoldElapsed_        = 0.0f;
            shroudCancelHoldVisualProgress_ = 0.0f;
            shroudCancelHoldConsumed_       = true;
            StopInternal(
              isSword ? BreakReason::NightBladeEntry : BreakReason::DaggerAttack,
              /*clearAmbush=*/false,
              /*triggerCooldown=*/true,
              outCommands,
              effectiveInCombat);
            UpdateDetectionEye(input, dt, effectiveInCombat, playerInMist);
            SyncRenderFrameMetadata(input.playerPosition, input.playerYawRad);
            return;
          }
        }
      }
    }

    // 6. Update tracked enemies, alert cones, close-activation HighAlert (after grace buffer), and render frame.
    bool runCloseCheck = false;
    if (closeActivationCheckArmed_ && (!inAutoShroudGrace || autoGraceDetectDt > 0.0f)) {
      closeActivationGraceRemaining_ = std::max(0.0f, closeActivationGraceRemaining_ - autoGraceDetectDt);
      if (closeActivationGraceRemaining_ <= 0.0f) {
        runCloseCheck              = true;
        closeActivationCheckArmed_ = false;
      }
    }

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

      const float      dist2D        = Distance2D(input.playerPosition, enemy.position);
      const bool       isBehind      = IsPlayerBehindEnemy(enemy.position, enemy.facingYawRad, input.playerPosition);
      const VisionZone zone          = ClassifyVisionZone(enemy.position, enemy.facingYawRad, input.playerPosition, config_);
      const bool       canSeeZone    = (zone != VisionZone::Outside) || !config_.visionConeOnly;
      const Vec3       enemyEye{enemy.position.x, enemy.position.y, enemy.position.z + 110.0f};
      const bool       enemyInMist   = darkMist_.IsPointInsideStrong(enemy.position) || darkMist_.IsPointInsideStrong(enemyEye);
      const bool       mistBlocksLOS = darkMist_.DoesBlockSight(
        enemy.position, enemyEye, input.playerPosition, playerHead, config_.darkMistCloseVisionRadius);
      const bool       effectiveLOS  = enemy.hasLOS && !mistBlocksLOS;
      const float      mistRadMult   = enemyInMist ? config_.darkMistInsideRadiusMult : 1.0f;

      // Close-activation HighAlert check on first tick after entering Shroud of Shadow (only when enemy can see player).
      if (runCloseCheck && canSeeZone && effectiveLOS && config_.highAlertDuration > 0.0f &&
          config_.closeActivationRatio > 0.0f) {
        const auto baseRadii = ComputeVisionDetectionRadius(
          input.playerSneak, enemy.level, zone, track.highAlertRemaining > 0.0f, config_, lightRadiusMult_, enemy.isRanged);
        float closeRadius = baseRadii.effectiveRadius * mistRadMult * config_.closeActivationRatio;
        if (enemyInMist && config_.darkMistCloseVisionRadius > 0.0f) {
          closeRadius = std::min(closeRadius, config_.darkMistCloseVisionRadius);
        }
        if (closeRadius > 0.0f && dist2D <= closeRadius &&
            IsWithinVerticalRange(enemy.position.z, input.playerPosition.z, closeRadius, config_)) {
          if (track.highAlertRemaining <= 0.0f) {
            track.highAlertFromCloseActivation = true;
          }
          track.highAlertRemaining = std::max(track.highAlertRemaining, config_.highAlertDuration);
        }
      }

      const bool isHighAlert = track.highAlertRemaining > 0.0f;
      auto       radii       = ComputeVisionDetectionRadius(
        input.playerSneak, enemy.level, zone, isHighAlert, config_, lightRadiusMult_, enemy.isRanged);
      radii.visualRadius *= mistRadMult;
      radii.effectiveRadius *= mistRadMult;
      if (enemyInMist && config_.darkMistCloseVisionRadius > 0.0f) {
        radii.visualRadius    = std::min(radii.visualRadius, config_.darkMistCloseVisionRadius);
        radii.effectiveRadius = std::min(radii.effectiveRadius, config_.darkMistCloseVisionRadius);
      }

      const float effOverlook = (!config_.enableHighGroundVision || enemyInMist)
                                  ? 0.0f
                                  : std::clamp(enemy.overlookDrop, 0.0f, config_.highGroundMaxDrop);
      const float baseEffR     = radii.effectiveRadius;
      const float expandedEffR = ComputeHighGroundExpandedRadius(
        baseEffR, enemy.position.z, input.playerPosition.z, effOverlook, config_);
      const float deadZoneR = ComputeHighGroundDeadZoneRadius(
        enemy.position.z, input.playerPosition.z, effOverlook, config_);

      if (mistBlocksLOS || enemy.actorFormId == reflexCanceledSpotterId) {
        track.coneProgress = 0.0f;
      } else if (reflexActive_ && config_.reflexFreezeOtherCones) {
        // Freeze cone growth/decay during Last-Chance Reflex Window.
      } else if (
        detectDt > 0.0f && canSeeZone && expandedEffR > 0.0f && dist2D <= expandedEffR &&
        dist2D >= deadZoneR &&
        IsWithinVerticalRange(enemy.position.z, input.playerPosition.z, baseEffR, config_, effOverlook) &&
        effectiveLOS) {
        track.coneYawRad = ComputeHeadingYaw(enemy.position, input.playerPosition);
        float rate       = ComputeVisionConeFillRate(
          input.playerSneak, dist2D, expandedEffR, zone, isHighAlert, config_, lightFillMult_);
        if (expandedEffR > baseEffR + 1.0f && dist2D > baseEffR) {
          rate *= config_.highGroundFarSpeedMult;
        }
        track.coneProgress = std::min(1.0f, track.coneProgress + rate * detectDt);
        if (track.coneProgress >= 1.0f && !detector) {
          detector                       = &enemy;
          detectorDist                   = dist2D;
          detectorRadii                  = radii;
          detectorRadii.effectiveRadius  = expandedEffR;
          detectorHighAlert              = isHighAlert;
          detectorBehind                 = isBehind;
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
        .effectiveRadius     = expandedEffR,
        .coneProgress        = track.coneProgress,
        .coneYawRad          = track.coneYawRad,
        .coneHalfAngleDeg    = config_.coneHalfAngleDeg,
        .hasLOS              = effectiveLOS,
        .isHighAlert         = isHighAlert,
        .isHighLevel         = radii.isHighLevel,
        .isHostileOrInCombat = enemy.isHostileOrInCombat,
        .isInCombat          = enemy.isInCombat,
        .isBehindEnemy       = isBehind,
        .isReflexSpotter     = (reflexActive_ && enemy.actorFormId == reflexSpotterFormId_),
        .overlookDrop        = effOverlook,
        .isRanged            = enemy.isRanged,
      });
    }

    // Decay cones for enemies not seen this tick and prune stale entries.
    if (!(reflexActive_ && config_.reflexFreezeOtherCones)) {
      for (auto& [id, track] : tracks_) {
        if (!track.seenThisTick && track.coneProgress > 0.0f) {
          track.coneProgress = std::max(0.0f, track.coneProgress - config_.decaySpeed * dt);
        }
      }
    }
    PruneInactiveTracks();

    maxThreatProgress_ = frameMaxThreat;

    // 7. Handle full cone detection (opens Reflex Window when eligible, otherwise immediate reveal).
    if (detector != nullptr && !reflexActive_) {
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

      bool groupInAlarmHighAlert = IsEnemyAlarmHighAlert(detector->actorFormId);
      if (!groupInAlarmHighAlert && detector->combatGroupId != 0u) {
        for (const auto& ally : input.enemies) {
          if (ally.actorFormId != 0u && ally.combatGroupId == detector->combatGroupId &&
              IsEnemyAlarmHighAlert(ally.actorFormId)) {
            groupInAlarmHighAlert = true;
            break;
          }
        }
      }

      ReflexSkipReason skipReason = ReflexSkipReason::None;
      if (!config_.enableReflexWindow) {
        skipReason = ReflexSkipReason::Disabled;
      } else if (!detector->isHostileOrInCombat) {
        skipReason = ReflexSkipReason::NeutralNpc;
      } else if (!config_.reflexAllowInCombat && detector->isInCombat) {
        skipReason = ReflexSkipReason::InCombat;
      } else if (groupInAlarmHighAlert) {
        skipReason = ReflexSkipReason::HighAlert;
      } else if (reflexCooldownRemaining_ > 0.0f) {
        skipReason = ReflexSkipReason::OnCooldown;
      }

      if (skipReason == ReflexSkipReason::None) {
        reflexActive_            = true;
        reflexMaxDuration_       = config_.reflexDurationRealSec;
        reflexRemaining_         = config_.reflexDurationRealSec;
        reflexElapsed_           = 0.0f;
        reflexCooldownRemaining_ = config_.reflexCooldownSec;
        reflexSpotterFormId_     = detector->actorFormId;
        reflexSpotterPos_        = detector->position;
        reflexRevealCmd_         = reveal;

        for (auto& er : renderFrame_.enemies) {
          if (er.actorFormId == detector->actorFormId) {
            er.isReflexSpotter = true;
            break;
          }
        }

        Command enterCmd{};
        enterCmd.type                  = CommandType::EnterReflexWindow;
        enterCmd.reflexWorldTimeScale  = config_.reflexWorldTimeScale;
        enterCmd.reflexPlayerTimeScale = config_.reflexPlayerTimeScale;
        enterCmd.reflexSpotterFormId   = detector->actorFormId;
        outCommands.push_back(enterCmd);
      } else {
        reveal.reflexSkipReason = skipReason;
        ApplyGroupHighAlert(
          detector->actorFormId, detector->combatGroupId, detector->isHostileOrInCombat, input.enemies);
        outCommands.push_back(reveal);
        StopInternal(BreakReason::DetectedByCone, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, effectiveInCombat);
      }
    }

    // 8. Live crosshair target, Auto-Focus (point-gated), and legacy hold-X Shadow Blink charge ring.
    if (active_) {
      UpdateCrosshairFocusAndBlink(input, dt, realDt, effectiveInCombat, outCommands);
    }

    // 9. Skyrim-style Detection Eye state machine (gates manual Shroud entry when RequireLostSightToEnter=1).
    UpdateDetectionEye(input, dt, effectiveInCombat, playerInMist);
    SyncRenderFrameMetadata(input.playerPosition, input.playerYawRad);
  }

  void OpenStealthController::UpdateCrosshairFocusAndBlink(
    const FrameInput&     input,
    float                 /*dt*/,
    float                 realDt,
    bool                  effectiveInCombat,
    std::vector<Command>& outCommands)
  {
    const bool                 isSwordProfile = (input.weaponProfile == StealthWeaponProfile::Sword && config_.enableSwordNightBlade);
    const StealthWeaponProfile activeProfile  = isSwordProfile ? StealthWeaponProfile::Sword : StealthWeaponProfile::Dagger;
    const bool                 allowAction    = active_ || (isSwordProfile ? config_.nightBladeAllowOutOfShroud : config_.shadowBlinkAllowOutOfShroud);
    const bool                 actionEnabled  = isSwordProfile ? config_.enableSwordNightBlade : config_.enableShadowDash;
    const float                actionCost     = isSwordProfile ? config_.nightBladeCost : config_.shadowBlinkCost;
    const bool                 canAfford      = shadowPoints_.CanAfford(actionCost, config_);

    renderFrame_.ambushMarker = {};
    ShadowDashPlan activeDashPlan{};
    if (allowAction && actionEnabled && input.hasCrosshairTarget && input.crosshairTarget.isValidTarget &&
        input.crosshairTarget.actorFormId != 0u && (!config_.enableAutoFocus || input.hasValidAmbushWeapon)) {
      if (isSwordProfile) {
        activeDashPlan = ComputeNightBladeStepPlan(
          input.playerPosition,
          input.crosshairTarget.position,
          input.crosshairTarget.facingYawRad,
          input.crosshairTarget.hasLOS,
          config_);
      } else {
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
                                 lightRadiusMult_)
                                 .visualRadius;
        }

        activeDashPlan = ComputeShadowDashPlan(
          input.playerPosition,
          input.crosshairTarget.position,
          input.crosshairTarget.facingYawRad,
          input.crosshairTarget.hasLOS,
          config_,
          targetVisualRadius,
          input.playerSneak);
      }

      if (activeDashPlan.shouldDash) {
        const Vec3 torso = (input.crosshairTarget.torsoPosition.x != 0.0f || input.crosshairTarget.torsoPosition.y != 0.0f ||
                            input.crosshairTarget.torsoPosition.z != 0.0f)
                             ? input.crosshairTarget.torsoPosition
                             : Vec3{input.crosshairTarget.position.x, input.crosshairTarget.position.y, input.crosshairTarget.position.z + 85.0f};
        renderFrame_.ambushMarker = AmbushTargetMarker{
          .valid           = true,
          .hasEnoughPoints = canAfford,
          .actionProfile   = activeProfile,
          .actorFormId     = input.crosshairTarget.actorFormId,
          .worldPos        = torso,
          .distance        = Distance3D(input.playerPosition, input.crosshairTarget.position),
          .chargeProgress  = 0.0f,
        };
      }
    }

    if (!input.isHotkeyHeldForDash) {
      prevHoldRejected_ = false;
    }

    if (allowAction && actionEnabled && config_.enableAutoFocus) {
      dashHoldElapsed_  = 0.0f;
      dashHoldTargetId_ = 0u;
      if (!input.hasValidAmbushWeapon) {
        renderFrame_.ambushMarker = {};
        ClearAutoFocusState();
        return;
      }
      if (!canAfford) {
        ClearAutoFocusState();
        if (renderFrame_.ambushMarker.valid) {
          renderFrame_.ambushMarker.hasEnoughPoints = false;
          renderFrame_.ambushMarker.chargeProgress  = 0.0f;
          renderFrame_.ambushMarker.focusReady      = false;
          renderFrame_.ambushMarker.focusJustReady  = false;
        }
        return;
      }
      if (renderFrame_.ambushMarker.valid && activeDashPlan.shouldDash) {
        focusedPlayerPos_     = input.playerPosition;
        focusedTargetPos_     = input.crosshairTarget.position;
        focusedTargetTorso_   = renderFrame_.ambushMarker.worldPos;
        focusedDashPlan_      = activeDashPlan;
        focusedActionProfile_ = activeProfile;
        if (focusedTargetId_ != renderFrame_.ambushMarker.actorFormId) {
          focusedTargetId_       = renderFrame_.ambushMarker.actorFormId;
          focusElapsed_          = 0.0f;
          focusReady_            = false;
          focusReadySoundPlayed_ = false;
        }
        focusHysteresisRemaining_ = config_.autoFocusHysteresisSec;
        const float focusDur      = std::max(0.05f, config_.autoFocusDuration);
        const bool  instantReflex =
          reflexActive_ && config_.reflexInstantFocusOnDetector && renderFrame_.ambushMarker.actorFormId == reflexSpotterFormId_;
        focusElapsed_ = instantReflex ? focusDur : std::min(focusDur, focusElapsed_ + realDt);
        const float prog                         = std::clamp(focusElapsed_ / focusDur, 0.0f, 1.0f);
        renderFrame_.ambushMarker.chargeProgress = prog;
        if (prog >= 1.0f) {
          focusReady_                          = true;
          renderFrame_.ambushMarker.focusReady = true;
          if (!focusReadySoundPlayed_) {
            focusReadySoundPlayed_                   = true;
            renderFrame_.ambushMarker.focusJustReady = true;
          }
        }
      } else if (focusedTargetId_ != 0u && focusedActionProfile_ == activeProfile && focusHysteresisRemaining_ > 0.0f) {
        focusHysteresisRemaining_ = std::max(0.0f, focusHysteresisRemaining_ - realDt);
        if (focusHysteresisRemaining_ > 0.0f) {
          const float focusDur                      = std::max(0.05f, config_.autoFocusDuration);
          const float prog                          = std::clamp(focusElapsed_ / focusDur, 0.0f, 1.0f);
          renderFrame_.ambushMarker.valid           = true;
          renderFrame_.ambushMarker.hasEnoughPoints = true;
          renderFrame_.ambushMarker.actionProfile   = focusedActionProfile_;
          renderFrame_.ambushMarker.actorFormId     = focusedTargetId_;
          renderFrame_.ambushMarker.worldPos        = focusedTargetTorso_;
          renderFrame_.ambushMarker.distance        = Distance3D(input.playerPosition, focusedTargetPos_);
          renderFrame_.ambushMarker.chargeProgress  = prog;
          renderFrame_.ambushMarker.focusReady      = focusReady_;
          renderFrame_.ambushMarker.focusJustReady  = false;
        } else {
          ClearAutoFocusState();
        }
      } else {
        ClearAutoFocusState();
      }
    } else if (
      allowAction && actionEnabled && config_.shadowDashOnHoldHotkey && input.isHotkeyHeldForDash &&
      input.hasValidAmbushWeapon && renderFrame_.ambushMarker.valid && activeDashPlan.shouldDash) {
      ClearAutoFocusState();
      if (!renderFrame_.ambushMarker.hasEnoughPoints) {
        dashHoldElapsed_                         = 0.0f;
        dashHoldTargetId_                        = 0u;
        renderFrame_.ambushMarker.chargeProgress = 0.0f;
        if (!prevHoldRejected_) {
          shadowPoints_.TriggerInsufficientFlash();
          prevHoldRejected_ = true;
        }
      } else {
        if (dashHoldTargetId_ != renderFrame_.ambushMarker.actorFormId) {
          dashHoldElapsed_  = 0.0f;
          dashHoldTargetId_ = renderFrame_.ambushMarker.actorFormId;
        }
        dashHoldElapsed_ += realDt;
        const float holdDur                      = std::max(0.05f, config_.shadowDashHoldDuration);
        const float prog                         = std::clamp(dashHoldElapsed_ / holdDur, 0.0f, 1.0f);
        renderFrame_.ambushMarker.chargeProgress = prog;
        if (prog >= 1.0f) {
          const float beforePts = shadowPoints_.GetCurrent();
          (void)shadowPoints_.TrySpend(actionCost, config_);
          const float spentCost = std::max(0.0f, beforePts - shadowPoints_.GetCurrent());
          if (!isSwordProfile) {
            pendingBlinkRefundCost_ = spentCost;
            lastBlinkRollback_      = PreBlinkSnapshot{
              .valid             = true,
              .hadShroudActive   = active_,
              .hadUnlimited      = unlimited_,
              .hadExplicitApiDur = explicitApiDuration_,
              .remDur            = remainingDuration_,
              .maxDur            = maxDuration_,
              .remCd             = remainingCooldown_,
              .maxCd             = maxCooldown_,
              .spentCost         = spentCost,
            };
          }
          const float extraWindow = isSwordProfile
                                      ? EmitNightBladeCommand(
                                          input.crosshairTarget.actorFormId,
                                          input.crosshairTarget.position,
                                          activeDashPlan,
                                          outCommands)
                                      : EmitShadowDashCommand(
                                          input.crosshairTarget.actorFormId,
                                          input.playerPosition,
                                          input.crosshairTarget.position,
                                          activeDashPlan,
                                          outCommands);
          ambushWindowRemaining_ = config_.ambushWindow + extraWindow;
          dashHoldElapsed_       = 0.0f;
          dashHoldTargetId_      = 0u;
          if (active_) {
            StopInternal(
              isSwordProfile ? BreakReason::NightBladeEntry : BreakReason::DaggerAttack,
              /*clearAmbush=*/false,
              /*triggerCooldown=*/true,
              outCommands,
              effectiveInCombat);
          } else {
            ambushAvailable_          = true;
            renderFrame_.ambushMarker = {};
          }
        }
      }
    } else {
      ClearAutoFocusState();
      dashHoldElapsed_                         = 0.0f;
      dashHoldTargetId_                        = 0u;
      renderFrame_.ambushMarker.chargeProgress = 0.0f;
    }
  }

  bool OpenStealthController::CanCastDarkMist() const noexcept
  {
    return config_.enableDarkMist &&
           (config_.darkMistCastOnHoldHotkey || config_.darkMistHotkeyScanCode != 0u) &&
           (active_ || config_.darkMistCastAllowOutOfShroud) &&
           darkMistCastCooldownRemaining_ <= 0.0f &&
           shadowPoints_.CanAfford(config_.darkMistCastCost, config_);
  }

  void OpenStealthController::UpdateManualDarkMistHold(
    const FrameInput&     input,
    float                 realDt,
    std::vector<Command>& outCommands)
  {
    if (!input.isHotkeyHeldForDash) {
      darkMistHoldElapsed_        = 0.0f;
      darkMistHoldVisualProgress_ = 0.0f;
      darkMistHoldRejected_       = false;
      darkMistHoldConsumed_       = false;
      return;
    }

    if (darkMistHoldConsumed_ || pendingFocusTriggerRemaining_ > 0.0f) {
      darkMistHoldVisualProgress_ = 0.0f;
      return;
    }

    // Preserve legacy hold-X Shadow Blink priority when EnableAutoFocus=0 and aiming at a valid target.
    const bool legacyHoldBlinkActive =
      !config_.enableAutoFocus && config_.shadowDashOnHoldHotkey && config_.enableShadowDash &&
      (active_ || config_.shadowBlinkAllowOutOfShroud) && input.hasValidAmbushWeapon &&
      input.hasCrosshairTarget && input.crosshairTarget.isValidTarget && input.crosshairTarget.actorFormId != 0u;
    if (legacyHoldBlinkActive) {
      darkMistHoldElapsed_        = 0.0f;
      darkMistHoldVisualProgress_ = 0.0f;
      return;
    }

    if (!config_.enableDarkMist || !config_.darkMistCastOnHoldHotkey ||
        (!active_ && !config_.darkMistCastAllowOutOfShroud)) {
      darkMistHoldElapsed_        = 0.0f;
      darkMistHoldVisualProgress_ = 0.0f;
      return;
    }

    darkMistHoldElapsed_ += realDt;
    const float holdDur    = std::max(0.10f, config_.darkMistHoldDuration);
    const float startDelay = std::min(0.12f, holdDur * 0.35f);
    if (darkMistHoldElapsed_ < startDelay) {
      darkMistHoldVisualProgress_ = 0.0f;
      return;
    }

    if (darkMistCastCooldownRemaining_ > 0.0f) {
      darkMistHoldVisualProgress_ = 0.0f;
      if (!darkMistHoldRejected_) {
        darkMistHoldRejected_     = true;
        darkMistCastRejectReason_ = DarkMistCastRejectReason::OnCooldown;
      }
      return;
    }

    if (!shadowPoints_.CanAfford(config_.darkMistCastCost, config_)) {
      darkMistHoldVisualProgress_ = 0.0f;
      if (!darkMistHoldRejected_) {
        darkMistHoldRejected_     = true;
        darkMistCastRejectReason_ = DarkMistCastRejectReason::InsufficientShadowPoints;
        shadowPoints_.TriggerInsufficientFlash();
      }
      return;
    }

    const float denom           = std::max(0.01f, holdDur - startDelay);
    darkMistHoldVisualProgress_ = std::clamp((darkMistHoldElapsed_ - startDelay) / denom, 0.0f, 1.0f);

    if (darkMistHoldElapsed_ >= holdDur) {
      (void)shadowPoints_.TrySpend(config_.darkMistCastCost, config_);
      darkMistCastCooldownRemaining_ = config_.darkMistCastCooldownSec;
      darkMistCastCooldownMax_       = config_.darkMistCastCooldownSec;
      darkMistHoldElapsed_           = 0.0f;
      darkMistHoldVisualProgress_    = 0.0f;
      darkMistHoldConsumed_          = true;
      dashDoubleTapRemaining_        = 0.0f;

      const Vec3 mistCenter{input.playerPosition.x, input.playerPosition.y, input.playerPosition.z + 55.0f};
      darkMist_.Spawn(mistCenter, config_, DarkMistTier::Strong);
      darkMistBurstEyeUnlockRemaining_ = 0.80f;

      Command mistCmd{};
      mistCmd.type               = CommandType::SpawnDarkMist;
      mistCmd.mistPosition       = mistCenter;
      mistCmd.mistRadius         = config_.darkMistRadius;
      mistCmd.mistFromManualCast = true;
      mistCmd.mistTier           = DarkMistTier::Strong;
      outCommands.push_back(mistCmd);

      if (reflexActive_) {
        CancelReflexWindow(&outCommands, ReflexOutcome::Escaped);
      }
    }
  }

  bool OpenStealthController::UpdateShroudCancelHold(
    const FrameInput&     input,
    float                 realDt,
    bool                  effectiveInCombat,
    std::vector<Command>& outCommands)
  {
    if (!input.isHotkeyHeldForDash) {
      shroudCancelHoldElapsed_        = 0.0f;
      shroudCancelHoldVisualProgress_ = 0.0f;
      shroudCancelHoldConsumed_       = false;
      return false;
    }

    if (!active_ || config_.shroudCancelHoldDuration <= 0.0f || shroudCancelHoldConsumed_ ||
        pendingFocusTriggerRemaining_ > 0.0f) {
      shroudCancelHoldElapsed_        = 0.0f;
      shroudCancelHoldVisualProgress_ = 0.0f;
      return false;
    }

    if (config_.enableDarkMist && config_.darkMistCastOnHoldHotkey) {
      shroudCancelHoldElapsed_        = 0.0f;
      shroudCancelHoldVisualProgress_ = 0.0f;
      return false;
    }

    const bool legacyHoldBlinkActive =
      !config_.enableAutoFocus && config_.shadowDashOnHoldHotkey && config_.enableShadowDash &&
      input.hasValidAmbushWeapon && input.hasCrosshairTarget && input.crosshairTarget.isValidTarget &&
      input.crosshairTarget.actorFormId != 0u;
    if (legacyHoldBlinkActive) {
      shroudCancelHoldElapsed_        = 0.0f;
      shroudCancelHoldVisualProgress_ = 0.0f;
      return false;
    }

    shroudCancelHoldElapsed_ += realDt;
    const float holdDur    = std::max(0.05f, config_.shroudCancelHoldDuration);
    const float startDelay = std::min(0.18f, holdDur * 0.35f);
    if (shroudCancelHoldElapsed_ < startDelay) {
      shroudCancelHoldVisualProgress_ = 0.0f;
      return false;
    }

    const float denom               = std::max(0.01f, holdDur - startDelay);
    shroudCancelHoldVisualProgress_ = std::clamp((shroudCancelHoldElapsed_ - startDelay) / denom, 0.0f, 1.0f);

    if (shroudCancelHoldElapsed_ >= holdDur) {
      shroudCancelHoldElapsed_        = 0.0f;
      shroudCancelHoldVisualProgress_ = 0.0f;
      shroudCancelHoldConsumed_       = true;
      darkMistHoldConsumed_           = true;
      dashDoubleTapRemaining_         = 0.0f;
      lastBlinkRollback_.valid        = false;
      StopInternal(BreakReason::ManualToggle, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, effectiveInCombat);
      return true;
    }
    return false;
  }

  DarkMistCastRejectReason OpenStealthController::TryCastDarkMistImmediate(
    Vec3                  playerPos,
    std::vector<Command>& outCommands)
  {
    darkMistCastRejectReason_ = DarkMistCastRejectReason::None;
    if (!config_.enableDarkMist || (!active_ && !config_.darkMistCastAllowOutOfShroud)) {
      return DarkMistCastRejectReason::None;
    }
    if (darkMistCastCooldownRemaining_ > 0.0f) {
      darkMistCastRejectReason_ = DarkMistCastRejectReason::OnCooldown;
      return DarkMistCastRejectReason::OnCooldown;
    }
    if (!shadowPoints_.CanAfford(config_.darkMistCastCost, config_)) {
      darkMistCastRejectReason_ = DarkMistCastRejectReason::InsufficientShadowPoints;
      shadowPoints_.TriggerInsufficientFlash();
      return DarkMistCastRejectReason::InsufficientShadowPoints;
    }

    (void)shadowPoints_.TrySpend(config_.darkMistCastCost, config_);
    darkMistCastCooldownRemaining_ = config_.darkMistCastCooldownSec;
    darkMistCastCooldownMax_       = config_.darkMistCastCooldownSec;
    darkMistHoldElapsed_           = 0.0f;
    darkMistHoldVisualProgress_    = 0.0f;
    darkMistHoldRejected_          = false;
    darkMistHoldConsumed_          = true;
    dashDoubleTapRemaining_        = 0.0f;

    const Vec3 mistCenter{playerPos.x, playerPos.y, playerPos.z + 55.0f};
    darkMist_.Spawn(mistCenter, config_, DarkMistTier::Strong);
    darkMistBurstEyeUnlockRemaining_ = 0.80f;

    Command mistCmd{};
    mistCmd.type               = CommandType::SpawnDarkMist;
    mistCmd.mistPosition       = mistCenter;
    mistCmd.mistRadius         = config_.darkMistRadius;
    mistCmd.mistFromManualCast = true;
    mistCmd.mistTier           = DarkMistTier::Strong;
    outCommands.push_back(mistCmd);

    if (reflexActive_) {
      CancelReflexWindow(&outCommands, ReflexOutcome::Escaped);
    }
    SyncRenderFrameMetadata(playerPos, renderFrame_.playerYawRad);
    return DarkMistCastRejectReason::None;
  }

  void OpenStealthController::UpdateDetectionEye(
    const FrameInput& input,
    float             dt,
    bool              effectiveInCombat,
    bool              playerInMist) noexcept
  {
    if (eyeBlockedFlash_ > 0.0f) {
      eyeBlockedFlash_ = std::max(0.0f, eyeBlockedFlash_ - dt / 0.55f);
    }

    DetectionEyeState rawState       = DetectionEyeState::Hidden;
    std::uint32_t     seeingCount    = 0u;
    std::uint32_t     searchingCount = 0u;

    if (active_) {
      lostSightElapsed_ = 0.0f;
      if (reflexActive_) {
        rawState    = DetectionEyeState::Detected;
        seeingCount = 1u;
      } else {
        for (const auto& er : renderFrame_.enemies) {
          if (er.coneProgress > 0.05f || er.isHighAlert) {
            ++searchingCount;
          }
        }
        rawState = (maxThreatProgress_ > 0.05f || searchingCount > 0u)
                     ? DetectionEyeState::LostSight
                     : DetectionEyeState::Hidden;
      }
    } else if (input.worldDetection.valid) {
      const bool mistEyeUnlock =
        (darkMistBurstEyeUnlockRemaining_ > 0.0f) ||
        (playerInMist && config_.darkMistCloseVisionRadius <= 0.0f);
      const bool instantUnlock =
        mistEyeUnlock || playerInMist || (input.worldDetection.highestDetectLevel <= 0);
      if (!mistEyeUnlock && input.worldDetection.anyEnemySeesPlayer) {
        rawState          = DetectionEyeState::Detected;
        seeingCount       = std::max(1u, input.worldDetection.seeingEnemyCount);
        searchingCount    = input.worldDetection.searchingEnemyCount;
        lostSightElapsed_ = 0.0f;
      } else {
        const DetectionEyeState settledState =
          (input.worldDetection.anyEnemySearching || effectiveInCombat) ? DetectionEyeState::LostSight : DetectionEyeState::Hidden;
        searchingCount = input.worldDetection.searchingEnemyCount;
        if (instantUnlock || config_.lostSightDelaySec <= 0.0f) {
          lostSightElapsed_ = config_.lostSightDelaySec;
          rawState          = settledState;
        } else if (detectionEye_.state == DetectionEyeState::Detected && lostSightElapsed_ < config_.lostSightDelaySec) {
          lostSightElapsed_ = std::min(config_.lostSightDelaySec, lostSightElapsed_ + dt);
          rawState          = (lostSightElapsed_ < config_.lostSightDelaySec) ? DetectionEyeState::Detected : settledState;
        } else {
          rawState = settledState;
        }
      }
    } else {
      lostSightElapsed_ = 0.0f;
      rawState          = effectiveInCombat ? DetectionEyeState::LostSight : DetectionEyeState::Hidden;
    }

    const float targetOpen =
      (rawState == DetectionEyeState::Detected) ? 1.0f : ((rawState == DetectionEyeState::LostSight) ? 0.5f : 0.0f);
    if (dt > 0.0f) {
      const float alpha      = 1.0f - std::exp(-10.0f * dt);
      detectionEye_.openness = std::clamp(detectionEye_.openness + (targetOpen - detectionEye_.openness) * alpha, 0.0f, 1.0f);
    } else {
      detectionEye_.openness = targetOpen;
    }
    detectionEye_.state               = rawState;
    detectionEye_.blockedFlash        = eyeBlockedFlash_;
    detectionEye_.canEnterShroud      = !config_.requireLostSightToEnter || (rawState != DetectionEyeState::Detected);
    detectionEye_.seeingEnemyCount    = seeingCount;
    detectionEye_.searchingEnemyCount = searchingCount;
  }

  bool OpenStealthController::OnPlayerAttack(const AttackIntent& intent, std::vector<Command>& outCommands)
  {
    if (!active_) {
      return false;
    }

    if (QualifiesForAmbush(intent.weapon, config_)) {
      if (autoShroudAttackGraceRemaining_ > 0.0f) {
        return false;
      }
      float extraDashWindow = 0.0f;
      bool  launchedDash    = false;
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
                                 lightRadiusMult_)
                                 .visualRadius;
        }

        const auto plan = ComputeShadowDashPlan(
          intent.playerPosition,
          intent.crosshairTarget.position,
          intent.crosshairTarget.facingYawRad,
          intent.crosshairTarget.hasLOS,
          config_,
          targetVisualRadius,
          intent.playerSneak);
        if (plan.shouldDash) {
          if (shadowPoints_.CanAfford(config_.shadowBlinkCost, config_)) {
            const float beforePts = shadowPoints_.GetCurrent();
            (void)shadowPoints_.TrySpend(config_.shadowBlinkCost, config_);
            const float spentCost = std::max(0.0f, beforePts - shadowPoints_.GetCurrent());
            pendingBlinkRefundCost_ = spentCost;
            lastBlinkRollback_      = PreBlinkSnapshot{
              .valid             = true,
              .hadShroudActive   = true,
              .hadUnlimited      = unlimited_,
              .hadExplicitApiDur = explicitApiDuration_,
              .remDur            = remainingDuration_,
              .maxDur            = maxDuration_,
              .remCd             = remainingCooldown_,
              .maxCd             = maxCooldown_,
              .spentCost         = spentCost,
            };
            extraDashWindow = EmitShadowDashCommand(
              intent.crosshairTarget.actorFormId,
              intent.playerPosition,
              intent.crosshairTarget.position,
              plan,
              outCommands);
            launchedDash = true;
          } else {
            shadowPoints_.TriggerInsufficientFlash();
          }
        }
      }

      if (!launchedDash && !config_.breakOnAirDaggerSwing) {
        return false;
      }

      ambushWindowRemaining_ = config_.ambushWindow + extraDashWindow;
      StopInternal(BreakReason::DaggerAttack, /*clearAmbush=*/false, /*triggerCooldown=*/true, outCommands, lastKnownInCombat_);
      return true;
    }

    if (config_.breakOnNonDaggerAttack) {
      StopInternal(BreakReason::NonDaggerAttack, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, lastKnownInCombat_);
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

    ambushAvailable_        = false;
    ambushWindowRemaining_  = 0.0f;
    pendingBlinkRefundCost_ = 0.0f;

    if (active_) {
      StopInternal(BreakReason::DaggerAttack, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, lastKnownInCombat_);
    }
    return true;
  }

  bool OpenStealthController::TryConsumeStrongMistAmbush(
    std::uint32_t targetFormId,
    Vec3          playerPos,
    Vec3          targetPos) noexcept
  {
    if (!config_.enableDarkMist || !config_.darkMistStrongEnableAmbush) {
      return false;
    }
    const Vec3 playerHead{playerPos.x, playerPos.y, playerPos.z + 110.0f};
    const Vec3 targetHead{targetPos.x, targetPos.y, targetPos.z + 110.0f};
    const bool inStrong = darkMist_.IsPointInsideStrong(playerPos) || darkMist_.IsPointInsideStrong(playerHead) ||
                          darkMist_.IsPointInsideStrong(targetPos) || darkMist_.IsPointInsideStrong(targetHead);
    if (!inStrong) {
      return false;
    }
    if (targetFormId != 0u) {
      if (const auto it = strongMistAmbushCooldowns_.find(targetFormId);
          it != strongMistAmbushCooldowns_.end() && it->second > 0.0f) {
        return false;
      }
      if (config_.darkMistStrongAmbushIcdSec > 0.0f) {
        strongMistAmbushCooldowns_[targetFormId] = config_.darkMistStrongAmbushIcdSec;
      }
    }
    return true;
  }

  void OpenStealthController::OnSpellCast(std::vector<Command>& outCommands)
  {
    if (active_ && config_.breakOnSpellCast) {
      StopInternal(BreakReason::SpellCast, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, lastKnownInCombat_);
    }
  }

  void OpenStealthController::OnActivateObject(std::vector<Command>& outCommands)
  {
    if (active_ && config_.breakOnActivate) {
      StopInternal(BreakReason::Activate, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, lastKnownInCombat_);
    }
  }

  void OpenStealthController::OnDamageTaken(std::vector<Command>& outCommands)
  {
    if (active_ && config_.breakOnDamageTaken) {
      StopInternal(BreakReason::DamageTaken, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, lastKnownInCombat_);
    }
  }

  void OpenStealthController::OnEquipNonDagger(std::vector<Command>& outCommands)
  {
    if (active_ && config_.breakOnEquipNonDagger) {
      StopInternal(BreakReason::NonDaggerEquip, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, lastKnownInCombat_);
    }
  }

  void OpenStealthController::OnAmbushHit(std::uint32_t targetFormId, bool appliedShadowMark) noexcept
  {
    pendingBlinkRefundCost_           = 0.0f;
    lastAmbushTargetFormId_           = targetFormId;
    lastAmbushKillWindowRemaining_    = 1.5f;
    lastAmbushOneShotWindowRemaining_ = 0.30f;
    lastAmbushAppliedMark_            = appliedShadowMark;
  }

  bool OpenStealthController::OnPlayerKill(
    std::uint32_t         victimFormId,
    bool                  targetWasMarked,
    Vec3                  victimPos,
    bool                  hasVictimPos,
    std::vector<Command>* outCommands) noexcept
  {
    const bool isAmbushKill =
      (lastAmbushKillWindowRemaining_ > 0.0f) &&
      (victimFormId == 0u || lastAmbushTargetFormId_ == 0u || victimFormId == lastAmbushTargetFormId_);
    const bool isAmbushOneShot  = isAmbushKill && (lastAmbushOneShotWindowRemaining_ > 0.0f);
    const bool markedKill       = targetWasMarked || (isAmbushKill && lastAmbushAppliedMark_);
    bool nightBladeVanishTriggered = false;
    if (nightBladeActive_) {
      ++nightBladeKills_;
      if (config_.nightBladeVanishKillsRequired > 0u && nightBladeKills_ >= config_.nightBladeVanishKillsRequired) {
        nightBladeVanishTriggered = true;
        EndNightBladeInternal(outCommands);
      }
    }

    const bool grantsFreeShroud =
      (config_.freeShroudOnMarkedKill && markedKill) || (config_.freeShroudOnAmbushOneShot && isAmbushOneShot) ||
      nightBladeVanishTriggered;
    if (isAmbushKill) {
      lastAmbushTargetFormId_           = 0u;
      lastAmbushKillWindowRemaining_    = 0.0f;
      lastAmbushOneShotWindowRemaining_ = 0.0f;
      lastAmbushAppliedMark_            = false;
    }

    if (reflexActive_ && victimFormId != 0u && victimFormId == reflexSpotterFormId_) {
      CancelReflexWindow(outCommands, ReflexOutcome::Killed);
    }

    const bool willAutoEnterShroud =
      grantsFreeShroud && config_.enableShadowPoints && !active_ && config_.autoEnterShroudOnMarkedKill;
    if (config_.enableDarkMist && config_.darkMistWeakOnKill && hasVictimPos &&
        (!willAutoEnterShroud || nightBladeVanishTriggered)) {
      const Vec3 mistCenter{victimPos.x, victimPos.y, victimPos.z + 55.0f};
      darkMist_.Spawn(mistCenter, config_, DarkMistTier::Weak);
      const Vec3 pPos = renderFrame_.playerPosition;
      const Vec3 pHead{pPos.x, pPos.y, pPos.z + 110.0f};
      const bool playerInNewMist =
        IsPointInSphere(pPos, mistCenter, config_.darkMistWeakRadius) ||
        IsPointInSphere(pHead, mistCenter, config_.darkMistWeakRadius);
      if (playerInNewMist) {
        lostSightElapsed_ = config_.lostSightDelaySec;
        if (!active_ && config_.darkMistCloseVisionRadius <= 0.0f && detectionEye_.state == DetectionEyeState::Detected) {
          detectionEye_.state            = DetectionEyeState::LostSight;
          detectionEye_.canEnterShroud   = true;
          detectionEye_.seeingEnemyCount = 0u;
        }
      }
      if (outCommands) {
        Command mistCmd{};
        mistCmd.type               = CommandType::SpawnDarkMist;
        mistCmd.mistPosition       = mistCenter;
        mistCmd.mistRadius         = config_.darkMistWeakRadius;
        mistCmd.mistFromManualCast = false;
        mistCmd.mistTier           = DarkMistTier::Weak;
        outCommands->push_back(mistCmd);
      }
    }

    (void)shadowPoints_.OnPlayerKill(isAmbushKill, config_);

    bool hadCooldown = false;
    if (grantsFreeShroud && config_.enableShadowPoints) {
      shadowPoints_.GrantFreeShroud(config_);
      hadCooldown                    = (remainingCooldown_ > 0.0f);
      remainingCooldown_             = 0.0f;
      renderFrame_.remainingCooldown = 0.0f;
    } else if (config_.resetCooldownOnKill) {
      hadCooldown                    = (remainingCooldown_ > 0.0f);
      remainingCooldown_             = 0.0f;
      renderFrame_.remainingCooldown = 0.0f;
    }
    SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
    return hadCooldown;
  }

  bool OpenStealthController::TryAutoEnterFreeShroud(
    bool                  isInCombat,
    std::vector<Command>& outCommands,
    bool                  fromNightBladeVanish)
  {
    const bool allowEntry = config_.autoEnterShroudOnMarkedKill || (fromNightBladeVanish && config_.nightBladeAutoVanish);
    if (active_ || !config_.enableShadowPoints ||
        (!config_.freeShroudOnMarkedKill && !config_.freeShroudOnAmbushOneShot && config_.nightBladeVanishKillsRequired == 0u) ||
        !allowEntry || !shadowPoints_.HasFreeShroud()) {
      return false;
    }

    StartRequest req{};
    req.useDefaultDuration   = true;
    req.ignoreCooldown       = true;
    req.isInCombat           = isInCombat;
    req.ignoreDetectionCheck = true;
    if (TryStart(req, outCommands) != StartResult::Accepted) {
      return false;
    }

    autoShroudGraceRemaining_       = std::max(0.0f, config_.autoShroudGraceSec);
    autoShroudAttackGraceRemaining_ = std::max(0.0f, config_.autoShroudAttackGraceSec);

    // TryStart->OnEnterShroud already consumed the charge in combat; consume it for OOC auto-entry too
    // so a dangling FREE SHROUD badge is not left after already receiving the free auto-Shroud.
    if (!isInCombat && shadowPoints_.HasFreeShroud()) {
      shadowPoints_.ConsumeFreeShroud();
      SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
    }
    return true;
  }

  float OpenStealthController::OnCombatHit(bool isBehind, bool isMarked) noexcept
  {
    lastAmbushOneShotWindowRemaining_ = 0.0f;
    const auto res = shadowPoints_.OnCombatMeleeHit(isBehind, isMarked, config_);
    if (res.cooldownReduced > 0.0f && remainingCooldown_ > 0.0f) {
      remainingCooldown_ = std::max(0.0f, remainingCooldown_ - res.cooldownReduced);
    }
    SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
    return res.pointsGranted;
  }

  float OpenStealthController::OnCombatMeleeHit(bool isBehind, bool isMarked) noexcept
  {
    return OnCombatHit(isBehind, isMarked);
  }

  float OpenStealthController::OnPlayerDodge() noexcept
  {
    const float gained = shadowPoints_.OnPlayerDodge(config_);
    SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
    return gained;
  }

  bool OpenStealthController::CanAffordFocusAction(StealthWeaponProfile profile) const noexcept
  {
    if (profile == StealthWeaponProfile::Sword && config_.enableSwordNightBlade) {
      return shadowPoints_.CanAfford(config_.nightBladeCost, config_);
    }
    if (profile == StealthWeaponProfile::Dagger) {
      return shadowPoints_.CanAfford(config_.shadowBlinkCost, config_);
    }
    return false;
  }

  void OpenStealthController::OnSpotterNonLethalHit(std::uint32_t targetFormId, std::vector<Command>& outCommands)
  {
    if (!reflexActive_ || (targetFormId != 0u && targetFormId != reflexSpotterFormId_)) {
      return;
    }
    ResolveSpotterLocalDuel(reflexSpotterFormId_, renderFrame_.playerPosition, outCommands);
  }

  bool OpenStealthController::AbortFailedShadowBlink() noexcept
  {
    if (!lastBlinkRollback_.valid) {
      return false;
    }
    if (lastBlinkRollback_.spentCost > 0.0f) {
      (void)shadowPoints_.Grant(lastBlinkRollback_.spentCost);
    }
    if (lastBlinkRollback_.hadShroudActive && !active_) {
      active_                = true;
      unlimited_             = lastBlinkRollback_.hadUnlimited;
      explicitApiDuration_   = lastBlinkRollback_.hadExplicitApiDur;
      remainingDuration_     = lastBlinkRollback_.remDur;
      maxDuration_           = lastBlinkRollback_.maxDur;
      remainingCooldown_     = lastBlinkRollback_.remCd;
      maxCooldown_           = lastBlinkRollback_.maxCd;
      lastBreakReason_       = BreakReason::None;
      ambushAvailable_       = true;
      ambushWindowRemaining_ = 0.0f;
    } else if (!lastBlinkRollback_.hadShroudActive) {
      ambushAvailable_       = false;
      ambushWindowRemaining_ = 0.0f;
    }
    lastBlinkRollback_.valid = false;
    pendingBlinkRefundCost_  = 0.0f;
    SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
    return true;
  }

  void OpenStealthController::MarkShadowBlinkArrived() noexcept
  {
    pendingBlinkRefundCost_ = 0.0f;
  }

  bool OpenStealthController::RefundLateAbortedShadowBlink() noexcept
  {
    if (pendingBlinkRefundCost_ <= 0.0f) {
      return false;
    }
    (void)shadowPoints_.Grant(pendingBlinkRefundCost_);
    pendingBlinkRefundCost_ = 0.0f;
    ambushAvailable_        = false;
    ambushWindowRemaining_  = 0.0f;
    SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
    return true;
  }

  OpenStealthController::NightBladeHitResult OpenStealthController::OnNightBladeCleaveHit(bool targetWasAlreadyMarked) noexcept
  {
    NightBladeHitResult res{};
    if (!nightBladeActive_ || nightBladeHitIcdRemaining_ > 0.0f) {
      return res;
    }
    nightBladeHitIcdRemaining_ = 0.35f;
    res.triggered              = true;
    res.staminaRestore         = std::max(0.0f, config_.nightBladeStaminaOnHit);
    if (targetWasAlreadyMarked && config_.nightBladeExtendOnMarkedSec > 0.0f) {
      const float maxDur = std::max(config_.nightBladeDurationSec, config_.nightBladeMaxDurationSec);
      const float prev   = nightBladeRemaining_;
      nightBladeRemaining_ = std::min(maxDur, nightBladeRemaining_ + config_.nightBladeExtendOnMarkedSec);
      nightBladeMaxDuration_ = std::max(nightBladeMaxDuration_, nightBladeRemaining_);
      res.extendedSeconds    = nightBladeRemaining_ - prev;
    }
    if (config_.nightBladeCdReduceOnHitSec > 0.0f && remainingCooldown_ > 0.0f) {
      const float prev   = remainingCooldown_;
      remainingCooldown_ = std::max(0.0f, remainingCooldown_ - config_.nightBladeCdReduceOnHitSec);
      res.cooldownReduced = prev - remainingCooldown_;
    }
    SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
    return res;
  }

  void OpenStealthController::SetMarkedEnemies(std::span<const TurnSlowMarkVisual> marks)
  {
    renderFrame_.markedEnemies.assign(marks.begin(), marks.end());
  }

  void OpenStealthController::SetNightBladeSlashes(std::span<const NightBladeSlashVisual> slashes)
  {
    renderFrame_.nightBladeSlashes.assign(slashes.begin(), slashes.end());
  }

  float OpenStealthController::EmitNightBladeCommand(
    std::uint32_t         targetFormId,
    Vec3                  targetPos,
    const ShadowDashPlan& plan,
    std::vector<Command>& outCommands) noexcept
  {
    nightBladeActive_          = true;
    nightBladeRemaining_       = config_.nightBladeDurationSec;
    nightBladeMaxDuration_     = config_.nightBladeDurationSec;
    nightBladeKills_           = 0u;
    nightBladeHitIcdRemaining_ = 0.0f;

    Command cmd{};
    cmd.type                       = CommandType::ActivateNightBlade;
    cmd.dashTargetFormId           = targetFormId;
    cmd.dashTargetPosition         = targetPos;
    cmd.dashPlan                   = plan;
    cmd.nightBladeDuration         = config_.nightBladeDurationSec;
    cmd.nightBladeAttackSpeedBonus = config_.nightBladeAttackSpeedBonus;
    cmd.nightBladeStepDuration     = config_.nightBladeStepDurationSec;
    outCommands.push_back(cmd);
    return config_.nightBladeStepDurationSec + 0.35f;
  }

  void OpenStealthController::EndNightBladeInternal(std::vector<Command>* outCommands) noexcept
  {
    if (!nightBladeActive_) {
      return;
    }
    nightBladeActive_          = false;
    nightBladeRemaining_       = 0.0f;
    nightBladeMaxDuration_     = 0.0f;
    nightBladeKills_           = 0u;
    nightBladeHitIcdRemaining_ = 0.0f;
    if (outCommands) {
      Command cmd{};
      cmd.type = CommandType::EndNightBlade;
      outCommands->push_back(cmd);
    }
  }

  void OpenStealthController::ResolveSpotterLocalDuel(
    std::uint32_t         spotterId,
    Vec3                  playerPos,
    std::vector<Command>& outCommands)
  {
    if (!reflexActive_) {
      return;
    }
    if (!config_.reflexLocalDuelOnNonLethalHit) {
      CancelReflexWindow(&outCommands, ReflexOutcome::Killed);
      return;
    }
    if (auto it = tracks_.find(spotterId); it != tracks_.end()) {
      it->second.coneProgress = 0.0f;
    }
    Command exitCmd{};
    exitCmd.type                = CommandType::ExitReflexWindow;
    exitCmd.reflexSpotterFormId = spotterId;
    exitCmd.reflexCanceled      = true;
    exitCmd.reflexOutcome       = ReflexOutcome::LocalDuel;
    outCommands.push_back(exitCmd);

    Command reveal        = reflexRevealCmd_;
    reveal.combatGroupId  = 0u;
    reveal.localDuelOnly  = true;
    reveal.revealPosition = playerPos;
    outCommands.push_back(reveal);

    reflexActive_        = false;
    reflexRemaining_     = 0.0f;
    reflexElapsed_       = 0.0f;
    reflexSpotterFormId_ = 0u;
    reflexRevealCmd_     = {};

    if (active_) {
      StopInternal(BreakReason::DetectedByCone, /*clearAmbush=*/true, /*triggerCooldown=*/true, outCommands, true);
    } else {
      SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
    }
  }

  bool OpenStealthController::IsEnemyHighAlert(std::uint32_t actorFormId) const noexcept
  {
    return GetEnemyHighAlertRemaining(actorFormId) > 0.0f;
  }

  bool OpenStealthController::IsEnemyAlarmHighAlert(std::uint32_t actorFormId) const noexcept
  {
    const auto it = tracks_.find(actorFormId);
    return (it != tracks_.end()) && (it->second.highAlertRemaining > 0.0f) && !it->second.highAlertFromCloseActivation;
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

  float OpenStealthController::EffectiveDuration(bool isInCombat) const noexcept
  {
    if (isInCombat && config_.combatDuration > 0.0f) {
      return config_.combatDuration;
    }
    return config_.duration;
  }

  float OpenStealthController::EffectiveCooldown(bool isInCombat) const noexcept
  {
    return isInCombat ? std::max(config_.cooldown, config_.combatCooldown) : config_.cooldown;
  }

  void OpenStealthController::CancelReflexWindow(std::vector<Command>* outCommands, ReflexOutcome outcome) noexcept
  {
    if (!reflexActive_) {
      return;
    }
    const std::uint32_t spotterId = reflexSpotterFormId_;
    if (auto it = tracks_.find(spotterId); it != tracks_.end()) {
      it->second.coneProgress = 0.0f;
    }
    reflexActive_        = false;
    reflexRemaining_     = 0.0f;
    reflexElapsed_       = 0.0f;
    reflexSpotterFormId_ = 0u;
    reflexRevealCmd_     = {};
    if (outCommands) {
      Command cmd{};
      cmd.type                = CommandType::ExitReflexWindow;
      cmd.reflexSpotterFormId = spotterId;
      cmd.reflexCanceled      = true;
      cmd.reflexOutcome       = outcome;
      outCommands->push_back(cmd);
    }
    SyncRenderFrameMetadata(renderFrame_.playerPosition, renderFrame_.playerYawRad);
  }

  void OpenStealthController::ApplyGroupHighAlert(
    std::uint32_t                detectorFormId,
    std::uint32_t                combatGroupId,
    bool                         isHostileOrInCombat,
    std::span<const EnemySample> enemies)
  {
    if (config_.highAlertDuration <= 0.0f) {
      return;
    }
    auto& detTrack                         = tracks_[detectorFormId];
    detTrack.highAlertRemaining            = std::max(detTrack.highAlertRemaining, config_.highAlertDuration);
    detTrack.highAlertFromCloseActivation  = false;

    if (isHostileOrInCombat && combatGroupId != 0u) {
      for (const auto& ally : enemies) {
        if (ally.actorFormId != 0u && ally.combatGroupId == combatGroupId) {
          auto& allyTrack                        = tracks_[ally.actorFormId];
          allyTrack.highAlertRemaining           = std::max(allyTrack.highAlertRemaining, config_.highAlertDuration);
          allyTrack.highAlertFromCloseActivation = false;
        }
      }
    }
  }

  void OpenStealthController::StopInternal(
    BreakReason           reason,
    bool                  clearAmbush,
    bool                  triggerCooldown,
    std::vector<Command>& outCommands,
    bool                  isInCombat)
  {
    if (reflexActive_ && reason != BreakReason::DaggerAttack && reason != BreakReason::NightBladeEntry &&
        reason != BreakReason::TimerExpired && reason != BreakReason::OutOfShadowPoints) {
      CancelReflexWindow(&outCommands, ReflexOutcome::Canceled);
    }
    active_                        = false;
    unlimited_                     = false;
    explicitApiDuration_           = false;
    closeActivationCheckArmed_      = false;
    closeActivationGraceRemaining_  = 0.0f;
    autoShroudGraceRemaining_       = 0.0f;
    autoShroudAttackGraceRemaining_ = 0.0f;
    prevHoldRejected_              = false;
    remainingDuration_             = 0.0f;
    maxThreatProgress_             = 0.0f;
    dashHoldElapsed_               = 0.0f;
    dashHoldTargetId_              = 0u;
    ClearAutoFocusState();
    dashDoubleTapRemaining_        = 0.0f;
    pendingFocusTriggerRemaining_  = 0.0f;
    pendingFocusHasValidWeapon_    = false;
    directionalDashPauseRemaining_ = 0.0f;
    shroudCancelHoldElapsed_        = 0.0f;
    shroudCancelHoldVisualProgress_ = 0.0f;
    lastBreakReason_               = reason;

    if (clearAmbush) {
      ambushAvailable_       = false;
      ambushWindowRemaining_ = 0.0f;
    }

    if (triggerCooldown && config_.pauseCooldownWhileActive) {
      const float cd     = EffectiveCooldown(isInCombat);
      remainingCooldown_ = cd;
      maxCooldown_       = cd;
    }

    for (auto& [id, track] : tracks_) {
      track.coneProgress = 0.0f;
    }
    renderFrame_.ambushMarker = {};
    renderFrame_.enemies.clear();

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
    renderFrame_.maxThreatProgress                = maxThreatProgress_;
    renderFrame_.directionalDashCooldownRemaining = directionalDashCooldownRemaining_;
    renderFrame_.isDirectionalDashing             = (directionalDashPauseRemaining_ > 0.0f);
    renderFrame_.reflexActive                     = reflexActive_;
    renderFrame_.reflexRemaining                  = reflexRemaining_;
    renderFrame_.reflexMaxDuration                = reflexMaxDuration_;
    renderFrame_.reflexCooldownRemaining          = reflexCooldownRemaining_;
    renderFrame_.reflexSpotterFormId              = reflexSpotterFormId_;
    renderFrame_.reflexSpotterWorldPos            = reflexSpotterPos_;
    renderFrame_.playerPosition                   = playerPos;
    renderFrame_.playerYawRad                     = playerYawRad;
    renderFrame_.shadowPoints                     = shadowPoints_.BuildState(lastKnownInCombat_, active_, config_);
    detectionEye_.blockedFlash                    = eyeBlockedFlash_;
    detectionEye_.canEnterShroud                  = !config_.requireLostSightToEnter || (detectionEye_.state != DetectionEyeState::Detected);
    renderFrame_.detectionEye                     = detectionEye_;
    renderFrame_.nightBlade                       = NightBladeState{
      .active              = nightBladeActive_,
      .remainingSeconds    = nightBladeRemaining_,
      .maxDuration         = nightBladeMaxDuration_,
      .attackSpeedBonus    = config_.nightBladeAttackSpeedBonus,
      .killsDuringWindow   = nightBladeKills_,
      .vanishKillsRequired = config_.nightBladeVanishKillsRequired,
    };
    renderFrame_.darkMistClouds.clear();
    const auto clouds = darkMist_.GetClouds();
    renderFrame_.darkMistClouds.reserve(clouds.size());
    for (const auto& cloud : clouds) {
      renderFrame_.darkMistClouds.push_back(DarkMistCloudVisual{
        .center           = cloud.center,
        .radius           = cloud.radius,
        .remainingSeconds = cloud.remainingSeconds,
        .maxDuration      = cloud.maxDuration,
        .tier             = cloud.tier,
      });
    }
    renderFrame_.darkMistHoldProgress          = darkMistHoldVisualProgress_;
    renderFrame_.shroudCancelHoldProgress      = shroudCancelHoldVisualProgress_;
    renderFrame_.darkMistCastCooldownRemaining = darkMistCastCooldownRemaining_;
    renderFrame_.darkMistCastCooldownMax       = darkMistCastCooldownMax_;
    renderFrame_.darkMistCastRejectReason      = darkMistCastRejectReason_;
  }

  void OpenStealthController::PruneInactiveTracks()
  {
    std::erase_if(tracks_, [](const auto& pair) {
      return pair.second.coneProgress <= 0.0f && pair.second.highAlertRemaining <= 0.0f;
    });
  }
}  // namespace SITD::Domain
