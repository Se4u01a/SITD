#pragma once

#include "domain/OpenStealthConfig.h"

#include <cstdint>
#include <functional>

namespace SITD::Engine
{
  struct DebugMenuStatus
  {
    bool          isActive{false};
    float         remainingDuration{0.0f};
    float         remainingCooldown{0.0f};
    float         maxThreatProgress{0.0f};
    float         shadowPoints{100.0f};
    float         maxShadowPoints{100.0f};
    bool          freeShroudReady{false};
    std::uint32_t trackedEnemyCount{0};
  };

  class DebugMenu
  {
  public:
    using OnConfigChangedFn = std::function<void(const Domain::OpenStealthConfig&)>;
    using GetStatusFn       = std::function<DebugMenuStatus()>;

    // Registers the live tuning tab in SKSE Menu Framework (safe no-op if SMF is absent).
    static bool Initialize(
      const Domain::OpenStealthConfig& initialConfig,
      OnConfigChangedFn                onConfigChanged,
      GetStatusFn                      getStatus);
  };
}  // namespace SITD::Engine
