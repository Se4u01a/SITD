#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"

#include <chrono>
#include <cstdint>
#include <string>

namespace SITD::Engine
{
  class PhantomVisualAdapter;

  // Shadow Blink / Through-Rush & Non-Lethal Paired Backstab controller:
  //   1. Instant Shadow Blink behind target (WizardingTraversal.esl Flash Apparation VFX + sounds if installed,
  //      graceful vanilla fallback) OR classic rapid through-rush when ShadowBlink=0.
  //   2. On humanoid targets (ActorTypeNPC) when AmbushPairedBackstab=1: plays vanilla dagger-in-the-back paired
  //      killmove (0x000F465A pa_1HMKillMoveBackStab) with KillActorHandler intercepted so it NEVER instant-kills;
  //      instead delivers a real non-power MeleeHit (REL::ID(37673) -> STB.dll Stealth Strike + AmbushSystem) at the
  //      exact stab frame! If lethal -> natural death; if target survives -> exits paired idle cleanly + staggers.
  //   3. Automatic rock-solid fallback for non-NPC creatures (wolves/spiders/dragons) or busy targets: crisp
  //      non-power attackStart + guaranteed MeleeHit fallback so Ambush damage never whiffs.
  class ShadowDash
  {
  public:
    static bool InstallHooks();
    static void PlayShroudEnterSound(RE::PlayerCharacter* player, const Domain::OpenStealthConfig& config) noexcept;

    bool Start(
      RE::PlayerCharacter*             player,
      const Domain::Command&           cmd,
      const Domain::OpenStealthConfig& config,
      PhantomVisualAdapter*            phantom);

    void OnAmbushImpact(
      RE::PlayerCharacter*             player,
      RE::Actor*                       target,
      const Domain::OpenStealthConfig& config);

    void Tick(
      RE::PlayerCharacter*             player,
      float                            dt,
      const Domain::OpenStealthConfig& config,
      PhantomVisualAdapter*            phantom,
      bool                             isAmbushWindowOpen,
      bool                             isShroudActive);

    void RestoreWeaponSpeed(RE::PlayerCharacter* player) noexcept;
    void Reset(RE::PlayerCharacter* player = nullptr, bool restoreAudio = true) noexcept;

    [[nodiscard]] bool IsActive() const noexcept { return active_ || blinkDelayActive_; }
    [[nodiscard]] bool IsSuppressingMidDashHit() const noexcept
    {
      return (active_ || blinkDelayActive_ || pendingArrivalStrike_) && suppressMidDashHit_;
    }

  private:
    using Clock = std::chrono::steady_clock;

    void ExecuteArrival(RE::PlayerCharacter* player, RE::Actor* target, const RE::NiPoint3& arrivalPos, const Domain::OpenStealthConfig& config);
    bool TryStartPairedBackstab(RE::PlayerCharacter* player, RE::Actor* target, const Domain::OpenStealthConfig& config);
    void StartFallbackMeleeStrike(RE::PlayerCharacter* player, RE::Actor* target, const Domain::OpenStealthConfig& config);
    void ResolvePairedBackstabStab(RE::ActorHandle victimHandle, const Domain::OpenStealthConfig& config);

    void SetCollisions(RE::PlayerCharacter* player, bool off) noexcept;
    void SetFade(RE::PlayerCharacter* player, float fade) noexcept;
    void SetFovOffset(float desiredOffset) noexcept;
    void RestoreFovOffset() noexcept;
    void ApplyWeaponSpeed(RE::PlayerCharacter* player, float mult) noexcept;
    void SendBackstabEvent(RE::PlayerCharacter* player, const std::string& eventName) noexcept;
    void StartSlowMo(RE::PlayerCharacter* player, const Domain::OpenStealthConfig& config) noexcept;
    void UpdateSlowMo(bool holding) noexcept;
    void EndSlowMoAndHitstop() noexcept;
    void UpdateAudioDucking(float dt, const Domain::OpenStealthConfig& config, bool isShroudActive) noexcept;
    void RestoreAudioDuckingNow() noexcept;

    bool          active_{false};
    bool          blinkDelayActive_{false};
    float         blinkDelayElapsed_{0.0f};
    float         blinkDelayDuration_{0.22f};
    bool          suppressMidDashHit_{false};
    bool          pendingArrivalStrike_{false};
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
    bool              pairedActive_{false};
    bool              pairedDamageDealt_{false};
    float             pairedBeforeHP_{0.0f};
    float             pairedBeforeStbPts_{-1.0f};
    Clock::time_point pairedStartedAt_{};
    Clock::time_point pairedDeadline_{};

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
    float             blinkSmokeCleanupTimer_{-1.0f};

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

    // Smooth native BGSSoundCategory ducking (AMB / AMBr / optional NPCKillMove) with guaranteed restore.
    struct CategoryDuckState
    {
      RE::FormID formId{0u};
      bool       captured{false};
      float      savedVolume{1.0f};
      float      currentMult{1.0f};
    };

    CategoryDuckState duckAmb_{0x0007F80Bu};       // AudioCategoryAMB
    CategoryDuckState duckAmbr_{0x00071E63u};      // AudioCategoryAMBr
    CategoryDuckState duckKillMove_{0x000EA51Fu};  // AudioCategoryNPCKillMove
    float             ambushAudioDuckTimer_{0.0f};
  };
}  // namespace SITD::Engine
