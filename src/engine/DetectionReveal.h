#pragma once

#include "domain/OpenStealthController.h"

namespace RE
{
  class PlayerCharacter;
}

namespace SITD::Engine
{
  class DetectionReveal
  {
  public:
    // Reveals player position upon full Alert Cone detection:
    // - Hostile / in-combat enemies: sets detectLevel = 100 and updates CombatGroup + group members.
    // - Neutral NPCs outside combat: sets detectLevel = 100 in ActorKnowledge WITHOUT forcing aggro/combat.
    static void RevealPlayerToEnemy(RE::PlayerCharacter* player, const Domain::Command& revealCmd);
  };
}  // namespace SITD::Engine
