#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"

#include <unordered_map>
#include <vector>

namespace RE
{
  class PlayerCharacter;
}

namespace SITD::Engine
{
  // Scans Skyrim's active ShadowSceneNode lights to identify bright local light pools
  // (torches, sconces, campfires, braziers, lanterns, Candlelight/Magelight) with throttled
  // Havok LOS checks so lights behind walls do not dispel Shroud of Shadow.
  class LightSensor
  {
  public:
    void Scan(
      RE::PlayerCharacter*                 player,
      float                                dt,
      const Domain::OpenStealthConfig&     config,
      std::vector<Domain::LightZoneSample>& outZones);

    void Reset();

    [[nodiscard]] static bool IsPlayerHoldingTorch(const RE::PlayerCharacter* player) noexcept;

  private:
    struct CachedLightLOS
    {
      Domain::Vec3 lastPlayerPos{};
      Domain::Vec3 lastLightPos{};
      float        age{0.0f};
      bool         hasLOS{true};
      bool         seen{false};
    };

    static constexpr float         kLosRefreshIntervalSec  = 0.10f;
    static constexpr float         kMoveRefreshDistSq      = 25.0f * 25.0f;
    static constexpr float         kMergeDistanceSq        = 40.0f * 40.0f;
    static constexpr float         kLosQueryExtraMargin    = 180.0f;
    static constexpr float         kSelfCollisionSkipDist  = 45.0f;
    static constexpr float         kBrazierLosHitFracFloor = 0.88f;
    static constexpr std::uint32_t kMaxLosRaycastsPerFrame = 12u;
    static constexpr std::size_t   kMaxOutputZones         = 24u;

    std::unordered_map<const void*, CachedLightLOS> losCache_{};
  };
}  // namespace SITD::Engine
