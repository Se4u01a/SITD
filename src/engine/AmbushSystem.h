#pragma once

#include "ShadowsInTheDarknessAPI.h"
#include "domain/OpenStealthConfig.h"

#include <functional>

namespace SITD::Engine
{
  struct AmbushSystemHooks
  {
    const Domain::OpenStealthConfig*             config{nullptr};
    std::function<bool()>                        isAmbushWindowOpen;
    std::function<bool()>                        tryConsumeAmbushHit;
    std::function<void(SITDAPI::AmbushContext&)> invokeCallbacks;
  };

  class AmbushSystem
  {
  public:
    static bool Install(AmbushSystemHooks hooks);
    [[nodiscard]] static bool IsInstalled() noexcept;
  };
}  // namespace SITD::Engine
