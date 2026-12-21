#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"

#include <chrono>
#include <cstdint>

namespace SITD::Engine
{
  class PhantomVisualAdapter;

  // Issen-inspired Shadow Through-Rush & Ambush Impact controller:
  //   - Disables actor-to-actor collisions during the rush (passes cleanly through the target to behind them)
  //   - Vanishes player via BSFadeNode::currentFade = 0.0f while GhostTrails spawns a 6-silhouette shadow streak
  //   - Smooth delta-tracked FOV pulse, Shadow Warrior vanish sound, arrival micro-shake & follow-through strike
  //   - On Ambush hit: crisp VATS hitstop, separated Slash Effects X .nif slash VFX, slash sound, and fast recovery exit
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

    void Reset(RE::PlayerCharacter* player = nullptr) noexcept;

    [[nodiscard]] bool IsActive() const noexcept { return active_; }

  private:
    using Clock = std::chrono::steady_clock;

    void SetCollisions(RE::PlayerCharacter* player, bool off) noexcept;
    void SetFade(RE::PlayerCharacter* player, float fade) noexcept;
    void SetFovOffset(float desiredOffset) noexcept;
    void RestoreFovOffset() noexcept;
    void EndHitstop() noexcept;

    bool          active_{false};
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

    // Issen-style hitstop & fast post-hit recovery exit.
    bool              hitstopActive_{false};
    Clock::time_point hitstopUntil_{};
    float             recoveryExitTimer_{-1.0f};
  };
}  // namespace SITD::Engine
