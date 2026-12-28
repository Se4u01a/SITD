#pragma once

#include "domain/DarkMist.h"
#include "domain/DetectionFormula.h"
#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthRenderData.h"
#include "domain/ShadowPoints.h"

#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace SITD::Domain
{
  enum class StartResult : std::uint8_t
  {
    Accepted                 = 0,
    AlreadyActive            = 1,
    OnCooldown               = 2,
    InsufficientShadowPoints = 3,
    DetectedByEnemy          = 4,
    InsufficientStamina      = 5
  };

  enum class BreakReason : std::uint8_t
  {
    None              = 0,
    ManualToggle      = 1,
    TimerExpired      = 2,
    DetectedByCone    = 3,
    DaggerAttack      = 4,
    NonDaggerAttack   = 5,
    SpellCast         = 6,
    Sprint            = 7,
    Activate          = 8,
    DamageTaken       = 9,
    LifecycleReset    = 10,
    NonDaggerEquip    = 11,
    OutOfShadowPoints = 12,
    NightBladeEntry   = 13
  };

  enum class WeaponKind : std::uint8_t
  {
    Dagger        = 0,
    OtherMelee    = 1,
    BowOrCrossbow = 2,
    Unarmed       = 3,
    StaffOrSpell  = 4,
    ShieldBash    = 5,
    Sword         = 6
  };

  enum class ReflexOutcome : std::uint8_t
  {
    None      = 0,
    Killed    = 1,
    Escaped   = 2,
    LocalDuel = 3,
    Timeout   = 4,
    Canceled  = 5
  };

  enum class ReflexSkipReason : std::uint8_t
  {
    None       = 0,
    Disabled   = 1,
    NeutralNpc = 2,
    InCombat   = 3,
    HighAlert  = 4,
    OnCooldown = 5
  };

  enum class CommandType : std::uint8_t
  {
    EnableStealth          = 0,
    DisableStealth         = 1,
    RevealToEnemy          = 2,
    ExecuteShadowDash      = 3,
    ExecuteDirectionalDash = 4,
    EnterReflexWindow      = 5,
    ExitReflexWindow       = 6,
    SpawnDarkMist          = 7,
    ActivateNightBlade     = 8,
    EndNightBlade          = 9
  };

  struct Command
  {
    CommandType type{CommandType::DisableStealth};

    // EnableStealth payload
    float speedBonus{0.0f};
    float playerStealthAlpha{0.55f};
    bool  shadowEffectShader{true};
    bool  isUnlimited{false};
    float durationSeconds{0.0f};
    bool  spawnEntryPhantom{false};
    float entryPhantomDuration{0.5f};

    // DisableStealth payload
    BreakReason breakReason{BreakReason::None};

    // RevealToEnemy payload
    std::uint32_t detectorFormId{0};
    std::uint32_t combatGroupId{0};
    bool          isHostileOrInCombat{false};
    Vec3          revealPosition{};
    float         detectorDistance{0.0f};
    float         detectorVisualRadius{0.0f};
    float         detectorEffectiveRadius{0.0f};
    float         detectorLevel{0.0f};
    float         playerSneak{0.0f};
    bool          wasHighAlert{false};
    bool             wasBehindEnemy{false};
    bool             localDuelOnly{false};
    ReflexSkipReason reflexSkipReason{ReflexSkipReason::None};

    // ExecuteShadowDash payload
    std::uint32_t  dashTargetFormId{0};
    Vec3           dashTargetPosition{};
    ShadowDashPlan dashPlan{};

    // ExecuteDirectionalDash payload (X + X, Shroud-only)
    Vec3  directionalDashDir{};
    float directionalDashDistance{350.0f};
    float directionalDashDuration{0.22f};
    bool  directionalDashPassThroughActors{true};
    float directionalDashDissolveAlpha{0.05f};
    float directionalDashStaminaCost{20.0f};

    // EnterReflexWindow / ExitReflexWindow payload
    float         reflexWorldTimeScale{0.28f};
    float         reflexPlayerTimeScale{0.75f};
    std::uint32_t reflexSpotterFormId{0u};
    bool          reflexCanceled{false};
    ReflexOutcome reflexOutcome{ReflexOutcome::None};

    // SpawnDarkMist payload
    Vec3         mistPosition{};
    float        mistRadius{300.0f};
    bool         mistFromManualCast{false};
    DarkMistTier mistTier{DarkMistTier::Strong};

    // ActivateNightBlade payload
    float nightBladeDuration{5.0f};
    float nightBladeAttackSpeedBonus{0.20f};
    float nightBladeStepDuration{0.16f};
  };

  struct StartRequest
  {
    bool  useDefaultDuration{true};
    float durationSeconds{0.0f};
    bool  ignoreCooldown{false};
    bool  isInCombat{false};
    bool  ignoreDetectionCheck{false};
  };

  struct WorldDetectionSample
  {
    bool          valid{false};
    bool          anyEnemySeesPlayer{false};
    bool          anyEnemySearching{false};
    std::int32_t  highestDetectLevel{-1000};
    std::uint32_t seeingEnemyCount{0u};
    std::uint32_t searchingEnemyCount{0u};
  };

  struct EnemySample
  {
    std::uint32_t actorFormId{0};
    std::uint32_t combatGroupId{0};
    Vec3          position{};
    float         facingYawRad{0.0f};
    float         level{1.0f};
    bool          hasLOS{false};
    bool          isHostileOrInCombat{false};
    bool          isInCombat{false};
    bool          isRanged{false};
    float         overlookDrop{0.0f};
  };

  struct CrosshairTargetSample
  {
    std::uint32_t actorFormId{0};
    Vec3          position{};
    Vec3          torsoPosition{};
    float         facingYawRad{0.0f};
    float         level{1.0f};
    bool          hasLOS{false};
    bool          isInCombat{false};
    bool          isValidTarget{false};
  };

  struct FrameInput
  {
    float                        deltaSeconds{0.0f};
    float                        realDeltaSeconds{-1.0f};  // < 0 falls back to deltaSeconds
    Vec3                         playerPosition{};
    float                        playerYawRad{0.0f};
    float                        playerSneak{15.0f};
    float                        playerLightLevel{-1.0f};  // < 0 = unavailable (neutral 1.0x lighting)
    bool                         isPlayerSprinting{false};
    bool                         isPlayerInCombat{false};
    bool                         isHotkeyHeldForDash{false};
    bool                         hasValidAmbushWeapon{true};
    StealthWeaponProfile         weaponProfile{StealthWeaponProfile::Dagger};
    bool                         isReflexSpotterAlive{true};
    bool                         isReflexSpotterStaggered{false};
    bool                         isExecutingReflexStrike{false};
    bool                         hasReflexSpotterPosition{false};
    Vec3                         reflexSpotterPosition{};
    bool                         hasCrosshairTarget{false};
    CrosshairTargetSample        crosshairTarget{};
    WorldDetectionSample         worldDetection{};
    std::span<const EnemySample> enemies{};
  };

  struct AttackIntent
  {
    WeaponKind            weapon{WeaponKind::Dagger};
    Vec3                  playerPosition{};
    float                 playerSneak{15.0f};
    bool                  hasCrosshairTarget{false};
    CrosshairTargetSample crosshairTarget{};
  };

  struct HotkeyPressContext
  {
    bool                 isInCombat{false};
    bool                 hasValidAmbushWeapon{true};
    StealthWeaponProfile weaponProfile{StealthWeaponProfile::Dagger};
    float                moveRight{0.0f};
    float                moveForward{0.0f};
    float                cameraYawRad{0.0f};
    float                currentStamina{100.0f};
    Vec3                 playerPosition{};
    bool                 hasPlayerPosition{false};
  };

  // Computes unit XY dash direction in world space (Skyrim yaw: 0 = +Y North, +pi/2 = +X East).
  [[nodiscard]] Vec3 ComputeDirectionalDashVector(float moveRight, float moveForward, float yawRad) noexcept;

  class OpenStealthController
  {
  public:
    explicit OpenStealthController(OpenStealthConfig config = {});

    void SetConfig(OpenStealthConfig config) noexcept;
    [[nodiscard]] const OpenStealthConfig& GetConfig() const noexcept { return config_; }

    StartResult TryStart(const StartRequest& request, std::vector<Command>& outCommands);
    StartResult ToggleHotkey(std::vector<Command>& outCommands, bool isInCombat = false);
    StartResult OnHotkeyPress(const HotkeyPressContext& ctx, std::vector<Command>& outCommands);
    void        Stop(BreakReason reason, std::vector<Command>& outCommands);
    void        Reset(std::vector<Command>& outCommands);
    // Immediately casts manual Dark Mist around playerPos (used by optional dedicated DarkMistHotkeyScanCode).
    DarkMistCastRejectReason TryCastDarkMistImmediate(Vec3 playerPos, std::vector<Command>& outCommands);

    void Tick(const FrameInput& input, std::vector<Command>& outCommands);

    // Returns true if the attack qualified for Ambush and opened AmbushWindow.
    bool OnPlayerAttack(const AttackIntent& intent, std::vector<Command>& outCommands);
    // Consumes the single-use Ambush charge if active or within AmbushWindow.
    bool TryConsumeAmbushHit(std::vector<Command>& outCommands);
    // Grants out-of-Shroud dagger Ambush inside a Strong Dark Mist dome (respects per-target ICD).
    bool TryConsumeStrongMistAmbush(std::uint32_t targetFormId, Vec3 playerPos, Vec3 targetPos) noexcept;
    [[nodiscard]] bool HasActiveStrongDarkMist() const noexcept { return darkMist_.HasStrongCloud(); }

    void OnSpellCast(std::vector<Command>& outCommands);
    void OnActivateObject(std::vector<Command>& outCommands);
    void OnDamageTaken(std::vector<Command>& outCommands);
    void OnEquipNonDagger(std::vector<Command>& outCommands);
    // Records an Ambush hit target for bonus Shadow Points and optional Shadow Mark one-shot credit if killed shortly afterward.
    void OnAmbushHit(std::uint32_t targetFormId, bool appliedShadowMark = false) noexcept;
    // Grants Shadow Points (with Ambush bonus), resets remaining cooldown when ResetCooldownOnKill is enabled,
    // cancels an active Reflex Window if the spotter is killed, spawns Dark Mist when eligible,
    // and grants a free combat Shroud charge when killing a Shadow Marked / one-shot backstab target.
    // Returns true if a non-zero cooldown was cleared.
    bool OnPlayerKill(
      std::uint32_t         victimFormId    = 0u,
      bool                  targetWasMarked = false,
      Vec3                  victimPos       = {},
      bool                  hasVictimPos    = false,
      std::vector<Command>* outCommands     = nullptr) noexcept;
    // Immediately activates a free Shroud of Shadow when AutoEnterShroudOnMarkedKill is enabled
    // and a free Shroud charge is ready (consumes the charge both in combat and out of combat).
    bool TryAutoEnterFreeShroud(bool isInCombat, std::vector<Command>& outCommands, bool fromNightBladeVanish = false);
    // Grants combat hit Shadow Points (any attack with ShadowGainOnHit, plus optional legacy bonuses) and trims CD on marked backstab.
    float OnCombatHit(bool isBehind, bool isMarked) noexcept;
    float OnCombatMeleeHit(bool isBehind, bool isMarked) noexcept;
    // Resolves Reflex Outcome 3 (non-lethal hit on spotter -> local 1v1 duel without alerting CombatGroup).
    void OnSpotterNonLethalHit(std::uint32_t targetFormId, std::vector<Command>& outCommands);
    // Rolls back a Shadow Blink whose engine-side launch failed (e.g. blocked path): refunds spent points and restores Shroud state.
    bool AbortFailedShadowBlink() noexcept;
    // Clears pending late-abort blink refund once Shadow Blink has arrived at its destination.
    void MarkShadowBlinkArrived() noexcept;
    // Refunds spent Shadow Points when Shadow Blink aborts after the initial vanish delay (blocked path or target lost).
    bool RefundLateAbortedShadowBlink() noexcept;

    struct NightBladeHitResult
    {
      bool  triggered{false};
      float staminaRestore{0.0f};
      float extendedSeconds{0.0f};
      float cooldownReduced{0.0f};
    };
    // Grants Sword NightBlade on-hit stamina, optional duration extension on marked target, and CD trim (0.35s ICD).
    NightBladeHitResult OnNightBladeCleaveHit(bool targetWasAlreadyMarked) noexcept;
    // Grants Shadow Points on combat dodge (enforces internal cooldown).
    float OnPlayerDodge() noexcept;

    [[nodiscard]] bool        IsActive() const noexcept { return active_; }
    [[nodiscard]] bool        IsUnlimited() const noexcept { return unlimited_; }
    [[nodiscard]] float       GetRemainingDuration() const noexcept { return remainingDuration_; }
    [[nodiscard]] float       GetRemainingCooldown() const noexcept { return remainingCooldown_; }
    [[nodiscard]] float       GetDirectionalDashCooldownRemaining() const noexcept { return directionalDashCooldownRemaining_; }
    [[nodiscard]] bool        IsDirectionalDashPaused() const noexcept { return directionalDashPauseRemaining_ > 0.0f; }
    [[nodiscard]] bool                        IsFocusReady() const noexcept { return focusReady_; }
    [[nodiscard]] bool                        CanAffordShadowBlink() const noexcept { return shadowPoints_.CanAfford(config_.shadowBlinkCost, config_); }
    [[nodiscard]] bool                        CanAffordFocusAction(StealthWeaponProfile profile) const noexcept;
    [[nodiscard]] StealthWeaponProfile        GetFocusedActionProfile() const noexcept { return focusedActionProfile_; }
    [[nodiscard]] bool                        IsNightBladeActive() const noexcept { return nightBladeActive_; }
    [[nodiscard]] float                       GetNightBladeRemaining() const noexcept { return nightBladeRemaining_; }
    [[nodiscard]] std::uint32_t               GetNightBladeKills() const noexcept { return nightBladeKills_; }
    [[nodiscard]] DetectionEyeState           GetDetectionEyeState() const noexcept { return detectionEye_.state; }
    [[nodiscard]] const DetectionEyeSnapshot& GetDetectionEyeSnapshot() const noexcept { return detectionEye_; }
    [[nodiscard]] bool        IsReflexActive() const noexcept { return reflexActive_; }
    [[nodiscard]] float       GetReflexRemaining() const noexcept { return reflexRemaining_; }
    [[nodiscard]] float       GetReflexCooldownRemaining() const noexcept { return reflexCooldownRemaining_; }
    [[nodiscard]] std::uint32_t GetReflexSpotterFormId() const noexcept { return reflexSpotterFormId_; }
    [[nodiscard]] std::size_t GetActiveDarkMistCount() const noexcept { return darkMist_.Size(); }
    [[nodiscard]] float       GetDarkMistHoldProgress() const noexcept { return darkMistHoldVisualProgress_; }
    [[nodiscard]] float       GetShroudCancelHoldProgress() const noexcept { return shroudCancelHoldVisualProgress_; }
    [[nodiscard]] float       GetDarkMistCastCooldownRemaining() const noexcept { return darkMistCastCooldownRemaining_; }
    [[nodiscard]] bool        CanCastDarkMist() const noexcept;
    [[nodiscard]] float       GetAutoShroudGraceRemaining() const noexcept { return autoShroudGraceRemaining_; }
    [[nodiscard]] float       GetAutoShroudAttackGraceRemaining() const noexcept { return autoShroudAttackGraceRemaining_; }
    [[nodiscard]] float       GetMaxThreatProgress() const noexcept { return maxThreatProgress_; }
    [[nodiscard]] float         GetShadowPoints() const noexcept { return shadowPoints_.GetCurrent(); }
    [[nodiscard]] float         GetMaxShadowPoints() const noexcept { return shadowPoints_.GetMax(); }
    [[nodiscard]] std::uint32_t GetShadowShardCount() const noexcept { return shadowPoints_.GetShardCount(); }
    [[nodiscard]] float         GetLightRadiusMult() const noexcept { return lightRadiusMult_; }
    [[nodiscard]] float         GetLightFillMult() const noexcept { return lightFillMult_; }
    [[nodiscard]] float         GetSmoothedLightLevel() const noexcept { return smoothedLightLevel_; }
    [[nodiscard]] bool        HasFreeShroud() const noexcept { return shadowPoints_.HasFreeShroud(); }
    [[nodiscard]] bool        IsInCombat() const noexcept { return lastKnownInCombat_; }
    [[nodiscard]] bool        IsAmbushWindowOpen() const noexcept { return ambushAvailable_ && (active_ || ambushWindowRemaining_ > 0.0f); }
    [[nodiscard]] float       GetAmbushWindowRemaining() const noexcept { return ambushWindowRemaining_; }
    [[nodiscard]] BreakReason GetLastBreakReason() const noexcept { return lastBreakReason_; }
    [[nodiscard]] bool        IsEnemyHighAlert(std::uint32_t actorFormId) const noexcept;
    [[nodiscard]] float       GetEnemyHighAlertRemaining(std::uint32_t actorFormId) const noexcept;
    [[nodiscard]] float       GetEnemyConeProgress(std::uint32_t actorFormId) const noexcept;

    // Updates world-space Shadow Turn-Slow Mark visuals (persists even after Shroud ends).
    void SetMarkedEnemies(std::span<const TurnSlowMarkVisual> marks);
    void SetNightBladeSlashes(std::span<const NightBladeSlashVisual> slashes);

    [[nodiscard]] const OpenStealthRenderFrame& GetRenderFrame() const noexcept { return renderFrame_; }

  private:
    struct EnemyTrackState
    {
      float coneProgress{0.0f};
      float coneYawRad{0.0f};
      float highAlertRemaining{0.0f};
      bool  highAlertFromCloseActivation{false};
      bool  seenThisTick{false};
    };

    struct PreBlinkSnapshot
    {
      bool  valid{false};
      bool  hadShroudActive{false};
      bool  hadUnlimited{false};
      bool  hadExplicitApiDur{false};
      float remDur{0.0f};
      float maxDur{0.0f};
      float remCd{0.0f};
      float maxCd{0.0f};
      float spentCost{0.0f};
    };

    float EmitShadowDashCommand(
      std::uint32_t         targetFormId,
      Vec3                  playerPos,
      Vec3                  targetPos,
      const ShadowDashPlan& plan,
      std::vector<Command>& outCommands) const;
    float EmitNightBladeCommand(
      std::uint32_t         targetFormId,
      Vec3                  targetPos,
      const ShadowDashPlan& plan,
      std::vector<Command>& outCommands) noexcept;
    void EndNightBladeInternal(std::vector<Command>* outCommands) noexcept;
    void ResolveSpotterLocalDuel(
      std::uint32_t         spotterId,
      Vec3                  playerPos,
      std::vector<Command>& outCommands);
    StartResult TryEmitDirectionalDash(const HotkeyPressContext& ctx, std::vector<Command>& outCommands);
    void        UpdateCrosshairFocusAndBlink(
      const FrameInput&     input,
      float                 dt,
      float                 realDt,
      bool                  effectiveInCombat,
      std::vector<Command>& outCommands);
    void        UpdateManualDarkMistHold(
      const FrameInput&     input,
      float                 realDt,
      std::vector<Command>& outCommands);
    bool        UpdateShroudCancelHold(
      const FrameInput&     input,
      float                 realDt,
      bool                  effectiveInCombat,
      std::vector<Command>& outCommands);
    void        UpdateDetectionEye(
      const FrameInput& input,
      float             dt,
      bool              effectiveInCombat,
      bool              playerInMist) noexcept;
    void        ClearAutoFocusState() noexcept;
    void        CancelReflexWindow(std::vector<Command>* outCommands, ReflexOutcome outcome = ReflexOutcome::Killed) noexcept;
    [[nodiscard]] bool IsEnemyAlarmHighAlert(std::uint32_t actorFormId) const noexcept;
    void        ApplyGroupHighAlert(
      std::uint32_t                detectorFormId,
      std::uint32_t                combatGroupId,
      bool                         isHostileOrInCombat,
      std::span<const EnemySample> enemies);
    float       EffectiveDuration(bool isInCombat) const noexcept;
    float EffectiveCooldown(bool isInCombat) const noexcept;
    void  StopInternal(
       BreakReason           reason,
       bool                  clearAmbush,
       bool                  triggerCooldown,
       std::vector<Command>& outCommands,
       bool                  isInCombat);
    void SyncRenderFrameMetadata(Vec3 playerPos, float playerYawRad) noexcept;
    void PruneInactiveTracks();

    OpenStealthConfig config_{};

    bool          active_{false};
    bool          unlimited_{false};
    bool          explicitApiDuration_{false};
    bool          closeActivationCheckArmed_{false};
    float         closeActivationGraceRemaining_{0.0f};
    float         autoShroudGraceRemaining_{0.0f};
    float         autoShroudAttackGraceRemaining_{0.0f};
    bool          lastKnownInCombat_{false};
    bool          prevHoldRejected_{false};
    float         remainingDuration_{0.0f};
    float         maxDuration_{0.0f};
    float         remainingCooldown_{0.0f};
    float         maxCooldown_{0.0f};
    float         maxThreatProgress_{0.0f};
    float         dashHoldElapsed_{0.0f};
    std::uint32_t dashHoldTargetId_{0u};
    // Passive Auto-Focus & one-button X / directional Shadow Dash (X + X) state.
    std::uint32_t        focusedTargetId_{0u};
    StealthWeaponProfile focusedActionProfile_{StealthWeaponProfile::Dagger};
    float                focusElapsed_{0.0f};
    float                focusHysteresisRemaining_{0.0f};
    bool                 focusReady_{false};
    bool                 focusReadySoundPlayed_{false};
    Vec3                 focusedPlayerPos_{};
    Vec3                 focusedTargetPos_{};
    Vec3                 focusedTargetTorso_{};
    ShadowDashPlan       focusedDashPlan_{};
    float                dashDoubleTapRemaining_{0.0f};
    float                pendingFocusTriggerRemaining_{0.0f};
    bool                 pendingFocusHasValidWeapon_{false};
    StealthWeaponProfile pendingFocusActionProfile_{StealthWeaponProfile::Dagger};
    float                directionalDashCooldownRemaining_{0.0f};
    float                directionalDashPauseRemaining_{0.0f};
    // Sword NightBlade archetype state.
    bool          nightBladeActive_{false};
    float         nightBladeRemaining_{0.0f};
    float         nightBladeMaxDuration_{0.0f};
    float         nightBladeHitIcdRemaining_{0.0f};
    std::uint32_t nightBladeKills_{0u};
    // Reflex Window & Dark Mist state.
    bool             reflexActive_{false};
    float            reflexRemaining_{0.0f};
    float            reflexElapsed_{0.0f};
    float            reflexMaxDuration_{0.0f};
    float            reflexCooldownRemaining_{0.0f};
    std::uint32_t    reflexSpotterFormId_{0u};
    Vec3             reflexSpotterPos_{};
    Command          reflexRevealCmd_{};
    PreBlinkSnapshot lastBlinkRollback_{};
    float            pendingBlinkRefundCost_{0.0f};
    bool          ambushAvailable_{false};
    float         ambushWindowRemaining_{0.0f};
    std::uint32_t lastAmbushTargetFormId_{0u};
    float         lastAmbushKillWindowRemaining_{0.0f};
    float         lastAmbushOneShotWindowRemaining_{0.0f};
    bool          lastAmbushAppliedMark_{false};
    bool          hasSmoothedLight_{false};
    float         smoothedLightLevel_{55.0f};
    float         lightRadiusMult_{1.0f};
    float         lightFillMult_{1.0f};
    float                lostSightElapsed_{0.0f};
    float                eyeBlockedFlash_{0.0f};
    DetectionEyeSnapshot detectionEye_{};
    BreakReason          lastBreakReason_{BreakReason::None};

    ShadowPointsTracker                                shadowPoints_{};
    DarkMistTracker                                    darkMist_{};
    float                                              darkMistHoldElapsed_{0.0f};
    float                                              darkMistHoldVisualProgress_{0.0f};
    float                                              darkMistCastCooldownRemaining_{0.0f};
    float                                              darkMistCastCooldownMax_{0.0f};
    float                                              darkMistBurstEyeUnlockRemaining_{0.0f};
    float                                              darkMistKillEyeUnlockRemaining_{0.0f};
    bool                                               darkMistHoldRejected_{false};
    bool                                               darkMistHoldConsumed_{false};
    float                                              shroudCancelHoldElapsed_{0.0f};
    float                                              shroudCancelHoldVisualProgress_{0.0f};
    bool                                               shroudCancelHoldConsumed_{false};
    DarkMistCastRejectReason                           darkMistCastRejectReason_{DarkMistCastRejectReason::None};
    std::unordered_map<std::uint32_t, float>           strongMistAmbushCooldowns_{};
    std::unordered_map<std::uint32_t, EnemyTrackState> tracks_{};
    OpenStealthRenderFrame                             renderFrame_{};
  };
}  // namespace SITD::Domain
