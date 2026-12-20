#pragma once

#include "domain/DetectionSnapshot.h"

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
  };
}  // namespace SITD::Engine
