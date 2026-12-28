#pragma once

#include "domain/DetectionSnapshot.h"
#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"

#include <functional>

namespace RE
{
  class PlayerCharacter;
}

namespace SITD::Engine
{
  struct GameEventCallbacks
  {
    std::function<void()>                    onToggleHotkey;
    std::function<void()>                    onDarkMistHotkey;
    std::function<void(Domain::WeaponKind)>  onPlayerAttack;
    std::function<void()>                    onWeaponSwing;
    std::function<void(bool)>                onNightBladeSwing;
    std::function<void()>                    onSpellCast;
    std::function<void()>                    onActivateObject;
    std::function<void()>                    onDamageTaken;
    std::function<void()>                    onEquipNonDagger;
    std::function<void(std::uint32_t, Domain::Vec3)> onPlayerKill;
    std::function<void()>                    onPlayerDodge;
    std::function<void(const char* reason)>  onLifecycleReset;
    std::function<bool()>                    isStealthActive;
    std::function<bool()>                    isNightBladeActive;
    std::function<Domain::AnchorPose()>      getActiveAnchor;
  };

  class GameEvents
  {
  public:
    // Suppresses PlayerAnimEventSink from interpreting synthetic ShadowDash attackStart/attackStop calls as player input.
    struct ScopedIgnoreSyntheticAnim
    {
      ScopedIgnoreSyntheticAnim() noexcept;
      ~ScopedIgnoreSyntheticAnim() noexcept;
      ScopedIgnoreSyntheticAnim(const ScopedIgnoreSyntheticAnim&)            = delete;
      ScopedIgnoreSyntheticAnim& operator=(const ScopedIgnoreSyntheticAnim&) = delete;
    };

    static void Configure(const Domain::OpenStealthConfig* config, GameEventCallbacks callbacks);

    // Returns true if the player has a dagger equipped and no disallowed non-dagger weapon (sword/axe/mace/2H/bow/staff).
    [[nodiscard]] static bool HasValidDaggerLoadout(const RE::PlayerCharacter* player) noexcept;
    // Returns equipped stealth profile (Dagger / Sword / None) honoring config flags.
    [[nodiscard]] static Domain::StealthWeaponProfile GetEquippedStealthProfile(
      const RE::PlayerCharacter*       player,
      const Domain::OpenStealthConfig* config) noexcept;
    // Returns true if the player's loadout is permitted to enter/stay in Shroud of Shadow.
    [[nodiscard]] static bool HasValidStealthLoadout(
      const RE::PlayerCharacter*       player,
      const Domain::OpenStealthConfig* config) noexcept;

    // Registers ScriptEventSourceHolder sinks (MagicEffect, Hit, Activate, CellLoaded, Death). Call on kDataLoaded.
    static void InitializeDataSinks();

    // Registers BSInputDeviceManager sink for toggle hotkey. Call on kInputLoaded.
    static void InitializeInputSink();

    // Attaches/reattaches BSAnimationGraphEvent sink when PlayerCharacter's animation graph changes.
    static void EnsurePlayerAnimSinkAttached(RE::PlayerCharacter* player);

    // Returns true while the configured hotkey is actively held after entering Shroud of Shadow
    // (blocks charging on the initial activation press until released once).
    [[nodiscard]] static bool IsHotkeyHeldForDash() noexcept;

    // Prevents an already-held hotkey from immediately charging Shadow Blink after auto-entering Shroud.
    static void BlockHoldUntilReleaseIfHeld() noexcept;

    // Clears cached hotkey hold state on lifecycle resets / loads.
    static void ResetHotkeyState() noexcept;

    // Clears cached graph pointer on load / new game / revert.
    static void ResetAnimSinkTracking();
  };
}  // namespace SITD::Engine
