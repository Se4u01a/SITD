#pragma once

#include "ShadowsInTheDarknessAPI.h"
#include "domain/DetectionSnapshot.h"
#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthRenderData.h"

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
    std::function<bool()>                                 isNightBladeCleaveHit;
    std::function<void(RE::Actor*, bool)>                 onNightBladePhysicalHit;
    std::function<bool()>                                                         tryConsumeAmbushHit;
    std::function<bool(std::uint32_t, const Domain::Vec3&, const Domain::Vec3&)>  tryConsumeStrongMistAmbush;
    std::function<void(SITDAPI::AmbushContext&)>                invokeCallbacks;
    std::function<bool(const RE::Actor*)>                       isBehindDashTarget;
    std::function<void(RE::PlayerCharacter*, RE::Actor*, bool)> onAmbushImpact;
    std::function<bool(std::uint32_t)>                          isTargetMarked;
    std::function<float(std::uint32_t)>                         getTargetArmorShred;
    std::function<float(std::uint32_t)>                         getTargetStaggerMult;
    std::function<void(std::uint32_t, bool, bool)>              onCombatMeleeHit;
  };

  class AmbushSystem
  {
  public:
    static bool Install(AmbushSystemHooks hooks);
    [[nodiscard]] static bool IsInstalled() noexcept;
  };
}  // namespace SITD::Engine
