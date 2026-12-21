#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"

#include <chrono>
#include <cstdint>
#include <string>

namespace SITD::Engine
{
  class PhantomVisualAdapter;

  // Cinematic Issen-inspired Shadow Through-Rush, Slow-Motion Backstab & Ambush Impact controller:
  //   1. Cancels premature far-away swing (when AmbushBackstabAnim=1), disables actor collisions, spawns a visible
  //      GhostTrails silhouette streak along the flight path, vanishes via BSFadeNode::currentFade = 0.0f.
  //   2. On arrival behind the target: snaps facing onto their back, rematerializes, engages real-time VATS slow-motion
  //      (world slow / player full speed), and triggers a sped-up backstab strike animation (no instant killmove!).
  //   3. On Ambush impact: crisp real-time hitstop, separated Slash Effects X multi-layer slash VFX, slash sound,
  //      smooth slow-mo hold & ease-out, WeaponSpeedMult restore, and clean attackStop recovery exit.
  class ShadowDash
  {
  public:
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
      bool                             isAmbushWindowOpen);

    void RestoreWeaponSpeed(RE::PlayerCharacter* player) noexcept;
    void Reset(RE::PlayerCharacter* player = nullptr) noexcept;

    [[nodiscard]] bool IsActive() const noexcept { return active_; }
    [[nodiscard]] bool IsSuppressingMidDashHit() const noexcept { return active_ && suppressMidDashHit_; }

  private:
    using Clock = std::chrono::steady_clock;

    void SetCollisions(RE::PlayerCharacter* player, bool off) noexcept;
    void SetFade(RE::PlayerCharacter* player, float fade) noexcept;
    void SetFovOffset(float desiredOffset) noexcept;
    void RestoreFovOffset() noexcept;
    void ApplyWeaponSpeed(RE::PlayerCharacter* player, float mult) noexcept;
    void SendBackstabEvent(RE::PlayerCharacter* player, const std::string& eventName) noexcept;
    void StartSlowMo(RE::PlayerCharacter* player, const Domain::OpenStealthConfig& config) noexcept;
    void UpdateSlowMo(bool holding) noexcept;
    void EndSlowMoAndHitstop() noexcept;

    bool          active_{false};
    bool          suppressMidDashHit_{false};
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

    // Cinematic arrival backstab strike & delta-tracked temporary WeaponSpeedMult.
    bool              pendingBackstab_{false};
    Clock::time_point backstabDeadline_{};
    std::string       deferredBackstabEvent_{};
    float             faceTrackTimer_{0.0f};
    float             weaponSpeedDelta_{0.0f};
    float             weaponSpeedGraphVal_{1.0f};
    float             weaponSpeedTimer_{0.0f};
    float             recoveryExitTimer_{-1.0f};

    // Real-time VATS slow-motion & hitstop envelope (steady_clock so slow-mo never stretches itself).
    bool              slowActive_{false};
    Clock::time_point slowReleaseStart_{};
    float             slowLastWorld_{0.0f};
    float             slowWorldTarget_{0.22f};
    float             slowPlayerTarget_{1.0f};
    float             slowHoldSec_{0.26f};
    float             slowEaseOutSec_{0.24f};
    bool              hitstopActive_{false};
    Clock::time_point hitstopUntil_{};
  };
}  // namespace SITD::Engine
