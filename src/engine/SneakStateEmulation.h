#pragma once

namespace RE
{
  class PlayerCharacter;
}

namespace SITD::Engine
{
  // Emulates crouched sneaking state for Skyrim SE 1.5.97 perks, magic effect conditions,
  // Papyrus scripts, and engine sneak checks (pickpocket, sneak attacks, crime stealth) while
  // keeping actorState1.sneaking = 0 so upright animations, standing speed, OAR, and STB.dll
  // (sprinting, TKDodge, blocking, alpha) remain unaffected.
  class SneakStateEmulation
  {
  public:
    static bool InstallHooks();
    static void SetActive(bool active, RE::PlayerCharacter* player);
    static void Reset() noexcept;
    [[nodiscard]] static bool IsActive() noexcept;
  };
}  // namespace SITD::Engine
