#pragma once

namespace RE
{
  class PlayerCharacter;
}

namespace SITD::Engine
{
  // Emulates crouched sneaking state for Skyrim SE 1.5.97 perks, magic effect conditions,
  // spells, Papyrus scripts, and combat sneak-attack checks while keeping actorState1.sneaking = 0
  // so upright animations, standing speed, OAR, and STB.dll (sprinting, TKDodge, blocking, alpha)
  // remain unaffected.
  // Pickpocket/stealing checks stay bound to real crouched sneaking, and TESIdleForm condition
  // evaluation bypasses emulation so the player can physically crouch/stand normally with Ctrl.
  class SneakStateEmulation
  {
  public:
    struct ScopedBypass
    {
      ScopedBypass() noexcept;
      ~ScopedBypass() noexcept;

      ScopedBypass(const ScopedBypass&)            = delete;
      ScopedBypass& operator=(const ScopedBypass&) = delete;
    };

    static bool InstallHooks();
    static void SetActive(bool active, RE::PlayerCharacter* player);
    static void Reset() noexcept;
    [[nodiscard]] static bool IsActive() noexcept;
  };
}  // namespace SITD::Engine
