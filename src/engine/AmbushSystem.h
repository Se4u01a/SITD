#pragma once

#include "ShadowsInTheDarknessAPI.h"
#include "domain/DetectionSnapshot.h"
#include "domain/OpenStealthConfig.h"

#include <functional>

namespace RE
{
  class Actor;
  class PlayerCharacter;
}

namespace SITD::Engine
{
  struct AmbushSystemHooks
  {
    const Domain::OpenStealthConfig*                      config{nullptr};
    Domain::DetectionSnapshot*                            detectionSnapshot{nullptr};
    std::function<bool()>                                 isAmbushWindowOpen;
    std::function<bool()>                                 isSuppressingMidDashHit;
    std::function<bool()>                                 tryConsumeAmbushHit;
    std::function<void(SITDAPI::AmbushContext&)>          invokeCallbacks;
    std::function<bool(const RE::Actor*)>                         isBehindDashTarget;
    std::function<void(RE::PlayerCharacter*, RE::Actor*, bool)>   onAmbushImpact;
  };

  class AmbushSystem
  {
  public:
    static bool Install(AmbushSystemHooks hooks);
    [[nodiscard]] static bool IsInstalled() noexcept;
  };
}  // namespace SITD::Engine
