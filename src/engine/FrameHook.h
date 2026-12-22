#pragma once

#include <functional>

namespace RE
{
  class PlayerCharacter;
}

namespace SITD::Engine
{
  using FrameTickCallback = std::function<void(RE::PlayerCharacter*, float)>;
  using MainMenuCallback  = std::function<void()>;

  bool InstallFrameHook(FrameTickCallback callback, MainMenuCallback onMainMenuOpen = {});
}  // namespace SITD::Engine
