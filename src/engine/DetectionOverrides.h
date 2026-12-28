#pragma once

#include "domain/DetectionSnapshot.h"
#include "domain/OpenStealthRenderData.h"

namespace RE
{
  class PlayerCharacter;
}

namespace SITD::Engine
{
  class DetectionOverrides
  {
  public:
    static bool Install(const Domain::DetectionSnapshot* snapshot);

    [[nodiscard]] static Domain::AnchorPose CaptureAnchorPose(RE::PlayerCharacter* player);

    // Main-thread maintenance while Shroud of Shadow is active:
    // - clears bump-detection state on nearby NPCs around the moving player,
    // - suppresses per-actor ActorKnowledge targeting the player (both combat & non-combat NPCs),
    // - pins CombatGroup lastKnownLoc/searchLoc to the activation anchor under BSWriteLockGuard.
    static void SuppressNearbyDetection(
      RE::PlayerCharacter*      player,
      const Domain::AnchorPose& anchor,
      float                     radius);

    // One-shot LOS break when a manual Dark Mist cloud erupts (outside or inside Shroud):
    // clears hasLOS on nearby NPCs whose sightline hits the mist and switches CombatGroup target to kTargetLost
    // anchored at the mist cloud center so enemies search the smoke rather than tracking through it.
    static void BreakMistLOS(
      RE::PlayerCharacter* player,
      const Domain::Vec3&  mistCenter,
      float                mistRadius,
      float                scanRadius,
      float                closeVisionRadius = 155.0f);
  };
}  // namespace SITD::Engine
