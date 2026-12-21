#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"

#include <cstdint>

namespace SITD::Engine
{
  class PhantomVisualAdapter;

  // Shadow-Dissolve Dash: vanishes player into dark shadow mist + GhostTrails afterimages + FOV kick +
  // Shadow Warrior sound, sweeps rapidly around target's flank, and sharply materializes behind them mid-strike.
  class ShadowDash
  {
  public:
    bool Start(
      RE::PlayerCharacter*             player,
      const Domain::Command&           cmd,
      const Domain::OpenStealthConfig& config,
      PhantomVisualAdapter*            phantom);

    void Tick(
      RE::PlayerCharacter*             player,
      float                            dt,
      const Domain::OpenStealthConfig& config,
      PhantomVisualAdapter*            phantom,
      bool                             isAmbushWindowOpen);

    void Reset(RE::PlayerCharacter* player = nullptr) noexcept;

    [[nodiscard]] bool IsActive() const noexcept { return active_; }

  private:
    void SetFovOffset(float desiredOffset) noexcept;
    void RestoreFovOffset() noexcept;

    bool          active_{false};
    std::uint32_t targetFormId_{0};
    RE::NiPoint3  startPos_{};
    RE::NiPoint3  prevPos_{};
    RE::NiPoint3  offsetFromTarget_{};
    RE::NiPoint3  flankVec_{};
    float         elapsed_{0.0f};
    float         duration_{0.16f};
    float         trailTimer_{0.0f};

    // Delta-tracked FOV punch (never overwrites user's base FOV / SmoothCam).
    float         fovPeak_{0.0f};
    float         fovApplied_{0.0f};
    bool          fovDecaying_{false};
    float         fovDecayStart_{0.0f};
    float         fovDecayElapsed_{0.0f};
    bool          graphVarActive_{false};
  };
}  // namespace SITD::Engine
