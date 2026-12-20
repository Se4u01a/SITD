#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"

#include <cstdint>

namespace SITD::Engine
{
  class PhantomVisualAdapter;

  // Smooth, rapid Whirlwind-Sprint-like rushing dash toward/behind a crosshair target with
  // dynamic target tracking, Havok collision/ground-snap, flank arc, and shadow afterimages.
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

    void Reset() noexcept;

    [[nodiscard]] bool IsActive() const noexcept { return active_; }

  private:
    bool          active_{false};
    std::uint32_t targetFormId_{0};
    RE::NiPoint3  startPos_{};
    RE::NiPoint3  prevPos_{};
    RE::NiPoint3  offsetFromTarget_{};
    RE::NiPoint3  flankVec_{};
    float         elapsed_{0.0f};
    float         duration_{0.16f};
    float         trailTimer_{0.0f};
  };
}  // namespace SITD::Engine
