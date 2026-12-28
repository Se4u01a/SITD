#pragma once

#include "domain/OpenStealthController.h"

#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace RE
{
  class Actor;
  class bhkWorld;
  class PlayerCharacter;
}

namespace SITD::Engine
{
  class EnemySensor
  {
  public:
    // Geometric line-of-sight check via Havok bhkWorld::PickObject (RE::COL_LAYER::kLOS).
    // Ignores self-hits on source/target colliders and returns true if no solid geometry blocks the ray.
    [[nodiscard]] static bool HasGeometricLOS(RE::bhkWorld* world, RE::Actor* source, RE::Actor* target);

    // Scans nearby living non-ally NPCs from ProcessLists::highActorHandles with throttled LOS raycasts.
    void Scan(
      RE::PlayerCharacter*              player,
      float                             dt,
      float                             scanRadius,
      std::vector<Domain::EnemySample>& outSamples,
      float                             highGroundMaxDrop = 0.0f);

    // Samples native Skyrim awareness (ActorKnowledge + CombatGroup) while outside Shroud for Detection Eye & entry gate.
    [[nodiscard]] Domain::WorldDetectionSample SampleWorldDetection(
      RE::PlayerCharacter*                         player,
      float                                        dt,
      float                                        scanRadius,
      std::span<const Domain::DarkMistCloudVisual> mistClouds,
      float                                        closeVisionRadius = 155.0f);

    // Finds a valid target in the player's crosshair (CrosshairPickData first, then tight camera-ray fallback up to maxDistance).
    [[nodiscard]] static Domain::CrosshairTargetSample QueryCrosshairTarget(
      RE::PlayerCharacter* player,
      float                maxDistance,
      bool                 allowPartialCover = true);

    // Lightweight proximity check for hostile/in-combat living non-ally actors (no raycasts).
    [[nodiscard]] static bool HasNearbyCombatEnemy(RE::PlayerCharacter* player, float radius);

    void Reset() noexcept;

  private:
    struct LosCacheEntry
    {
      bool         hasLOS{false};
      float        age{0.0f};
      bool         seen{false};
      float        overlookDrop{0.0f};
      float        overlookAge{99.0f};
      Domain::Vec3 lastOverlookPos{};
      float        lastOverlookYaw{0.0f};
    };

    static constexpr float         kLosRefreshIntervalSec     = 0.10f;
    static constexpr float         kOverlookRefreshIntervalSec = 0.65f;
    static constexpr std::uint32_t kMaxRaycastsPerFrame       = 10u;
    static constexpr std::uint32_t kMaxOverlookActorsPerFrame = 3u;

    std::unordered_map<std::uint32_t, LosCacheEntry> losCache_{};
  };
}  // namespace SITD::Engine
