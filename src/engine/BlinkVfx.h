#pragma once

namespace RE
{
  class Actor;
  class PlayerCharacter;
}

namespace SITD::Engine
{
  class BlinkVfx
  {
  public:
    void PlayOriginVfx(RE::PlayerCharacter* player) noexcept;
    void PlayArrivalVfx(RE::PlayerCharacter* player) noexcept;
    void Tick(RE::PlayerCharacter* player, float dt) noexcept;
    void StopAll(RE::PlayerCharacter* player) noexcept;

    static void SpawnSlashVfx(RE::PlayerCharacter* player, RE::Actor* target);

  private:
    static constexpr float kBlinkSmokeFadeCutSec = 0.25f;

    static void StopFallbackSmokeShaders(RE::PlayerCharacter* player) noexcept;

    float fallbackSmokeCleanupTimer_{-1.0f};
  };
}  // namespace SITD::Engine
