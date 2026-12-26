#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"

namespace RE
{
  class PlayerCharacter;
}

namespace SITD::Engine
{
  class StealthAudio;

  // Free directional Shadow Dash (X + X) controller:
  //   - Moves the player smoothly over DashDurationSec (default 0.22s) along WASD (or camera forward).
  //   - Step-wise Havok raycasts at waist/chest height + ground snap prevent clipping through walls/doors.
  //   - Optional temporary kNoCharacterCollisions | kNotPushable pass-through for enemies.
  //   - Dissolves player opacity briefly during the burst and applies a delta-tracked FOV kick.
  class DirectionalDash
  {
  public:
    bool Start(
      RE::PlayerCharacter*             player,
      const Domain::Command&           cmd,
      const Domain::OpenStealthConfig& config,
      StealthAudio*                    audio);

    void Tick(
      RE::PlayerCharacter*             player,
      float                            dt,
      const Domain::OpenStealthConfig& config,
      bool                             isShroudActive);

    void Reset(RE::PlayerCharacter* player = nullptr) noexcept;

    [[nodiscard]] bool  IsActive() const noexcept { return active_; }
    [[nodiscard]] float AppliedFovOffset() const noexcept { return fovApplied_; }

  private:
    void SetCollisions(RE::PlayerCharacter* player, bool off) noexcept;
    void SetFovOffset(float desiredOffset) noexcept;
    void RestoreFovOffset() noexcept;

    static constexpr float kFovPeakDeg        = 5.0f;
    static constexpr float kFovDecaySec       = 0.20f;
    static constexpr float kWallMarginUnits   = 22.0f;

    bool         active_{false};
    RE::NiPoint3 startPos_{};
    float        dirX_{0.0f};
    float        dirY_{1.0f};
    float        totalDistance_{350.0f};
    float        distanceTraveled_{0.0f};
    float        duration_{0.22f};
    float        elapsed_{0.0f};
    float        dissolveAlpha_{0.05f};
    bool         passThroughActors_{true};

    bool collisionsOff_{false};
    bool hadNoCharCollisions_{false};
    bool hadNotPushable_{false};
    bool  alphaApplied_{false};
    float savedAlpha_{1.0f};

    float fovApplied_{0.0f};
    bool  fovDecaying_{false};
    float fovDecayStart_{0.0f};
    float fovDecayElapsed_{0.0f};
  };
}  // namespace SITD::Engine
