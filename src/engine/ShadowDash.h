#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"

namespace SITD::Engine
{
  class ShadowDash
  {
  public:
    static bool Execute(
      RE::PlayerCharacter*             player,
      const Domain::Command&           cmd,
      const Domain::OpenStealthConfig& config);
  };
}  // namespace SITD::Engine
