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
    std::function<void(Domain::WeaponKind)>  onPlayerAttack;
    std::function<void()>                    onSpellCast;
    std::function<void()>                    onActivateObject;
    std::function<void()>                    onDamageTaken;
    std::function<void(const char* reason)>  onLifecycleReset;
    std::function<bool()>                    isStealthActive;
    std::function<Domain::AnchorPose()>      getActiveAnchor;
  };

  class GameEvents
  {
  public:
    static void Configure(const Domain::OpenStealthConfig* config, GameEventCallbacks callbacks);

    // Registers ScriptEventSourceHolder sinks (MagicEffect, Hit, Activate, CellLoaded, Death). Call on kDataLoaded.
    static void InitializeDataSinks();

    // Registers BSInputDeviceManager sink for toggle hotkey. Call on kInputLoaded.
    static void InitializeInputSink();

    // Attaches/reattaches BSAnimationGraphEvent sink when PlayerCharacter's animation graph changes.
    static void EnsurePlayerAnimSinkAttached(RE::PlayerCharacter* player);

    // Clears cached graph pointer on load / new game / revert.
    static void ResetAnimSinkTracking();
  };
}  // namespace SITD::Engine
