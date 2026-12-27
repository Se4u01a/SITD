#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthRenderData.h"

namespace RE
{
  class PlayerCharacter;
}

namespace SITD::Engine
{
  // Pluggable renderer boundary: Phase 1 uses SKSE Menu Framework (ImGui);
  // Phase 2 (Stage 7) can swap in native D3D11 Screen-Space Depth Decals without modifying domain or ABI.
  class IOpenStealthRenderer
  {
  public:
    virtual ~IOpenStealthRenderer() = default;

    virtual bool Initialize() = 0;
    virtual void Shutdown()   = 0;

    // Called on the game main thread each frame to snapshot camera, ground heights, and render frame.
    virtual void UpdateFrame(
      const Domain::OpenStealthRenderFrame& frame,
      const Domain::OpenStealthConfig&      config,
      RE::PlayerCharacter*                  player,
      float                                 dt,
      float                                 realDt = -1.0f) = 0;

    // Clears cached ground samples and render state on load / cell change / death.
    virtual void Reset() = 0;
  };
}  // namespace SITD::Engine
