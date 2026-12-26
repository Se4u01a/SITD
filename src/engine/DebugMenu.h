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
    float         shadowPoints{60.0f};
    float         maxShadowPoints{60.0f};
    std::uint32_t shadowShardCount{3u};
    bool          freeShroudReady{false};
    float         lightLevel{55.0f};
    float         lightRadiusMult{1.0f};
    bool          reflexActive{false};
    float         reflexCooldown{0.0f};
    std::uint32_t activeMistCount{0u};
    std::uint32_t trackedEnemyCount{0};
    std::uint8_t  detectionEyeState{0u};  // 0=Hidden, 1=LostSight, 2=Detected
    bool          nightBladeActive{false};
    float         nightBladeRemaining{0.0f};
    std::uint32_t nightBladeKills{0u};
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
