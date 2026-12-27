#pragma once

#include "domain/DarkMist.h"
#include "domain/VolumetricMistLayout.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace SITD::Domain
{
  struct MistDisturbanceEvent
  {
    Vec3          start{};
    Vec3          end{};
    float         radius{0.0f};
    float         strength{0.0f};
    float         lifetimeSeconds{0.0f};
    std::uint32_t streamId{0u};
  };

  // Pure domain tracker for dynamic parting/swirl disturbances in volumetric Dark Mist
  // (adapted from FogManager FogDisturbances).
  class MistDisturbanceTracker
  {
  public:
    bool Add(const MistDisturbanceEvent& event, std::span<const DarkMistCloudVisual> clouds) noexcept;
    void Tick(float deltaSeconds) noexcept;
    void Reset() noexcept;

    [[nodiscard]] std::size_t              ActiveCount() const noexcept { return count_; }
    [[nodiscard]] GpuMistDisturbanceBuffer BuildGpuBuffer() const noexcept;

  private:
    struct ActiveDisturbance
    {
      MistDisturbanceEvent shape{};
      float                ageSeconds{0.0f};
    };

    std::array<ActiveDisturbance, kMaxGpuMistDisturbances> active_{};
    std::size_t                                            count_{0u};
  };
}  // namespace SITD::Domain
