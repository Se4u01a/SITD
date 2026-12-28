#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"
#include "engine/BlinkVfx.h"

#include <chrono>
#include <cstdint>
#include <string>

namespace SITD::Engine
{
  class BackstabDebuffController;
  class PhantomVisualAdapter;
  class StealthAudio;

  enum class ShadowBlinkTickEvent : std::uint8_t
  {
    None = 0,
    Arrived,
    AbortedTargetLost,
    AbortedPathBlocked,
  };

  // Shadow Blink / Through-Rush & Non-Lethal Paired Backstab controller:
  //   1. Instant Shadow Blink behind target using internal ShadowsInTheDarkness.esl Flash Apparation VFX
  //      (graceful vanilla dark-smoke fallback if the internal ESL is disabled), OR rapid through-rush (ShadowBlink=0).
  //   2. On humanoid targets (ActorTypeNPC) when AmbushPairedBackstab=1: plays vanilla dagger-in-the-back paired
  //      killmove (0x000F465A pa_1HMKillMoveBackStab) with KillActorHandler intercepted so it NEVER instant-kills;
  //      instead delivers a real non-power MeleeHit (REL::ID(37673) -> STB.dll Stealth Strike + AmbushSystem) at the
  //      exact stab frame. If lethal -> natural death; if target survives -> exits paired idle cleanly + staggers.
  //   3. Automatic fallback for non-NPC creatures or busy targets: non-power attackStart + guaranteed MeleeHit.
  class ShadowDash
  {
  public:
    static bool InstallHooks();

    static void CleanupLeakedWeaponSpeed(RE::PlayerCharacter* player, float leakedDelta) noexcept;
    static void CleanupLeakedFovOffset(float leakedFov) noexcept;
    static void SetPlayerAttackSpeedMult(float mult) noexcept;

    bool Start(
      RE::PlayerCharacter*             player,
      const Domain::Command&           cmd,
      const Domain::OpenStealthConfig& config,
      PhantomVisualAdapter*            phantom,
      StealthAudio*                    audio,
      BackstabDebuffController*        debuffs);

    void OnAmbushImpact(
      RE::PlayerCharacter*             player,
      RE::Actor*                       target,
      const Domain::OpenStealthConfig& config,
      StealthAudio*                    audio,
      BackstabDebuffController*        debuffs,
      bool                             isBackstab);

    void Tick(
      RE::PlayerCharacter*             player,
      float                            dt,
      float                            realDt,
      const Domain::OpenStealthConfig& config,
      PhantomVisualAdapter*            phantom,
      StealthAudio*                    audio,
      BackstabDebuffController*        debuffs,
      bool                             isAmbushWindowOpen,
      ShadowBlinkTickEvent*            outBlinkEvent = nullptr);

    void RestoreWeaponSpeed(RE::PlayerCharacter* player) noexcept;
    void Reset(RE::PlayerCharacter* player = nullptr, StealthAudio* audio = nullptr) noexcept;

    [[nodiscard]] bool IsActive() const noexcept { return active_ || blinkDelayActive_; }
    [[nodiscard]] bool IsInPreStrikeTransit() const noexcept { return blinkDelayActive_ || active_ || pendingArrivalStrike_; }
    [[nodiscard]] bool          IsBusyWithAmbush() const noexcept { return IsInPreStrikeTransit() || pairedActive_; }
    [[nodiscard]] bool          IsPairedOrPendingStrike() const noexcept { return pairedActive_ || pendingArrivalStrike_; }
    [[nodiscard]] bool          OwnsPlayerKillMove() const noexcept { return ownsPlayerKillMove_ || pairedActive_; }
    [[nodiscard]] bool          NeedsVatsClearedForPaired() const noexcept { return pendingArrivalStrike_ || pairedActive_; }
    [[nodiscard]] std::uint32_t TargetFormId() const noexcept { return targetFormId_; }
    [[nodiscard]] bool IsHitstopActive() const noexcept { return hitstopActive_; }
    [[nodiscard]] bool IsSlowMoActive() const noexcept { return slowActive_ || hitstopUsesVats_; }
    [[nodiscard]] bool IsBehindDashTarget(const RE::Actor* target) const noexcept
    {
      return target && target->GetFormID() == targetFormId_ &&
             (pairedActive_ || lastDashWasPaired_ || lastDashWasBehind_);
    }
    [[nodiscard]] bool IsSuppressingMidDashHit() const noexcept
    {
      return IsInPreStrikeTransit() && suppressMidDashHit_;
    }

    [[nodiscard]] float AppliedWeaponSpeedDelta() const noexcept { return weaponSpeedDelta_; }
    [[nodiscard]] float AppliedFovOffset() const noexcept { return fovApplied_; }

  private:
    using Clock = std::chrono::steady_clock;

    void ExecuteArrival(
      RE::PlayerCharacter*             player,
      RE::Actor*                       target,
      const RE::NiPoint3&              arrivalPos,
      const Domain::OpenStealthConfig& config,
      StealthAudio*                    audio,
      BackstabDebuffController*        debuffs);
    bool TryStartPairedBackstab(
      RE::PlayerCharacter*             player,
      RE::Actor*                       target,
      const Domain::OpenStealthConfig& config,
      StealthAudio*                    audio,
      BackstabDebuffController*        debuffs);
    void StartFallbackMeleeStrike(
      RE::PlayerCharacter*             player,
      RE::Actor*                       target,
      const Domain::OpenStealthConfig& config,
      StealthAudio*                    audio);
    void ResolvePairedBackstabStab(
      std::uint64_t             generation,
      RE::ActorHandle           victimHandle,
      StealthAudio*             audio,
      BackstabDebuffController* debuffs);

    void SetCollisions(RE::PlayerCharacter* player, bool off) noexcept;
    void SetFade(RE::PlayerCharacter* player, float fade) noexcept;
    void SetFovOffset(float desiredOffset) noexcept;
    void RestoreFovOffset() noexcept;
    void ApplyWeaponSpeed(RE::PlayerCharacter* player, float mult) noexcept;
    void SendBackstabEvent(RE::PlayerCharacter* player, const std::string& eventName) noexcept;
    void StartSlowMo(RE::PlayerCharacter* player, const Domain::OpenStealthConfig& config, StealthAudio* audio) noexcept;
    void UpdateSlowMo(bool holding) noexcept;
    void EndSlowMoAndHitstop() noexcept;

    BlinkVfx      blinkVfx_{};
    bool          active_{false};
    bool          blinkDelayActive_{false};
    bool          waitingForWeaponDraw_{false};
    float         blinkDelayElapsed_{0.0f};
    float         blinkDelayDuration_{0.22f};
    bool          suppressMidDashHit_{false};
    bool          pendingArrivalStrike_{false};
    bool          lastDashWasBehind_{false};
    bool          lastDashWasPaired_{false};
    std::uint32_t targetFormId_{0};
    RE::NiPoint3  startPos_{};
    RE::NiPoint3  prevPos_{};
    RE::NiPoint3  offsetFromTarget_{};
    float         elapsed_{0.0f};
    float         duration_{0.14f};

    bool          collisionsOff_{false};
    bool          hadNoCharCollisions_{false};
    bool          hadNotPushable_{false};
    bool          vanished_{false};

    // Delta-tracked FOV punch (never overwrites user's base FOV / SmoothCam).
    float         fovPeak_{0.0f};
    float         fovApplied_{0.0f};
    bool          fovDecaying_{false};
    float         fovDecayStart_{0.0f};
    float         fovDecayElapsed_{0.0f};
    bool          graphVarActive_{false};

    // Paired backstab tracking & guaranteed-hit fallback.
    bool                      pairedActive_{false};
    bool                      pairedDamageDealt_{false};
    bool                      ownsPlayerKillMove_{false};
    std::uint64_t             activePairedGen_{0};
    Domain::OpenStealthConfig activePairedConfig_{};
    float                     pairedBeforeHP_{0.0f};
    float                     postLethalKillMoveWatchdog_{-1.0f};
    Clock::time_point         pairedStartedAt_{};
    Clock::time_point         pairedDeadline_{};

    bool              pendingBackstab_{false};
    Clock::time_point backstabDeadline_{};
    std::string       deferredBackstabEvent_{};
    float             guaranteedHitTimer_{-1.0f};
    bool              impactLanded_{false};
    float             faceTrackTimer_{0.0f};
    float             weaponSpeedDelta_{0.0f};
    float             weaponSpeedGraphVal_{1.0f};
    float             weaponSpeedTimer_{0.0f};
    float             recoveryExitTimer_{-1.0f};

    // Real-time VATS slow-motion & hitstop envelope (steady_clock so slow-mo never stretches itself).
    bool              slowActive_{false};
    Clock::time_point slowReleaseStart_{};
    float             slowLastWorld_{0.0f};
    float             slowWorldTarget_{0.35f};
    float             slowPlayerTarget_{1.0f};
    float             slowHoldSec_{0.22f};
    float             slowEaseOutSec_{0.22f};
    bool              hitstopActive_{false};
    bool              hitstopUsesVats_{false};
    Clock::time_point hitstopUntil_{};
  };
}  // namespace SITD::Engine
