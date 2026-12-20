#pragma once

#include <functional>

namespace RE
{
  class PlayerCharacter;
}

namespace SITD::Engine
{
  using FrameTickCallback = std::function<void(RE::PlayerCharacter*, float)>;

  bool InstallFrameHook(FrameTickCallback callback);
}  // namespace SITD::Engine
