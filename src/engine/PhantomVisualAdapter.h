#pragma once

#include "GhostTrailsAPI.h"
#include "domain/OpenStealthConfig.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace RE
{
  class NiSourceTexture;
  class PlayerCharacter;
}

namespace SITD::Engine
{
  // Spawns a dark shadow silhouette via GhostTrails.dll at the activation pose when entering Shroud of Shadow.
  class PhantomVisualAdapter
  {
  public:
    void               AcquireAPI();
    [[nodiscard]] bool IsAvailable() const noexcept { return api_ != nullptr; }

    void SpawnEntryPhantom(
      std::uint64_t                    sessionId,
      RE::PlayerCharacter*             player,
      float                            lifetime,
      const Domain::OpenStealthConfig& config);

    void SpawnDashTrail(
      RE::PlayerCharacter*             player,
      const Domain::OpenStealthConfig& config);

    void Tick(float deltaSeconds, RE::PlayerCharacter* player, bool allowWarmup);
    void Reset();

  private:
    struct ActiveRequest
    {
      std::uint64_t             sessionId{};
      GhostTrailsAPI::RequestID requestId{};
      float                     releaseCountdown{0.0f};
      bool                      ended{false};
      bool                      darkSilhouette{false};
      bool                      darkApplied{false};
      bool                      multiCloneTrail{false};
      float                     anchorX{0.0f};
      float                     anchorY{0.0f};
      float                     anchorZ{0.0f};
    };

    void PollWarmup();
    void ApplyDarkSilhouetteOverrides(RE::PlayerCharacter* player);

    GhostTrailsAPI::IVGhostTrails1*          api_{nullptr};
    bool                                     warnedUnavailable_{false};
    std::vector<ActiveRequest>               requests_{};
    std::optional<GhostTrailsAPI::RequestID> warmupRequest_{};
    float                                    warmupCooldown_{0.0f};
    bool                                     wasInCombat_{false};
    RE::NiPointer<RE::NiSourceTexture>       blackTexture_{};
    bool                                     triedLoadBlackTexture_{false};
  };
}  // namespace SITD::Engine
