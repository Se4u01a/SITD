#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"
#include "domain/OpenStealthRenderData.h"

#include <cstdint>
#include <vector>

namespace RE
{
  class Actor;
  class PlayerCharacter;
}

namespace SITD::Engine
{
  class BackstabDebuffController;
  class StealthAudio;

  // Sword "NightBlade" («Клинок ночи») archetype controller:
  //   - Delta-tracked temporary +WeaponSpeedMult attack speed buff (saved in 'WSPD' cosave).
  //   - Ease-out front-facing Shadow Step lunge toward the focused target (step-wise Havok raycasts + ground snap).
  //   - Delayed 0.06s crescent cleave waves on weaponSwing/weaponLeftSwing skipping targets already struck physically.
  //   - 3D violet-obsidian shadow slash arc visuals exported to ImGuiOpenStealthRenderer.
  class NightBladeController
  {
  public:
    bool Start(
      RE::PlayerCharacter*             player,
      const Domain::Command&           cmd,
      const Domain::OpenStealthConfig& config,
      StealthAudio*                    audio);

    void OnSwordSwing(
      RE::PlayerCharacter*             player,
      bool                             leftHand,
      const Domain::OpenStealthConfig& config,
      StealthAudio*                    audio);

    void RecordPhysicalHit(std::uint32_t targetFormId) noexcept;

    void ApplyHitEffects(
      RE::PlayerCharacter*             player,
      RE::Actor*                       target,
      bool                             targetWasAlreadyMarked,
      const Domain::OpenStealthConfig& config,
      BackstabDebuffController*        debuffs,
      Domain::OpenStealthController&   controller) noexcept;

    void Tick(
      RE::PlayerCharacter*             player,
      float                            dt,
      const Domain::OpenStealthConfig& config,
      BackstabDebuffController*        debuffs,
      Domain::OpenStealthController&   controller);

    void End(RE::PlayerCharacter* player = nullptr) noexcept;
    void Reset(RE::PlayerCharacter* player = nullptr) noexcept;

    void FillSlashVisuals(std::vector<Domain::NightBladeSlashVisual>& outSlashes) const;

    [[nodiscard]] bool  IsActive() const noexcept { return active_; }
    [[nodiscard]] bool  IsStepping() const noexcept { return stepActive_; }
    [[nodiscard]] bool  IsInCleaveHit() const noexcept { return inCleaveHit_; }
    [[nodiscard]] float AppliedWeaponSpeedDelta() const noexcept { return weaponSpeedDelta_; }
    [[nodiscard]] float AppliedFovOffset() const noexcept { return fovApplied_; }

  private:
    struct PendingCleaveWave
    {
      Domain::Vec3  origin{};
      float         yawRad{0.0f};
      float         rangeUnits{245.0f};
      float         angleDeg{115.0f};
      float         delayRemaining{0.06f};
      bool          leftHand{false};
    };

    struct ActiveSlashArc
    {
      Domain::Vec3  origin{};
      float         yawRad{0.0f};
      float         rangeUnits{245.0f};
      float         angleDeg{115.0f};
      float         elapsed{0.0f};
      float         duration{0.28f};
      bool          leftHand{false};
      std::uint32_t variant{0u};
    };

    struct RecentPhysicalHit
    {
      std::uint32_t targetFormId{0u};
      float         ttl{0.22f};
    };

    [[nodiscard]] bool WasRecentlyHitPhysically(std::uint32_t targetFormId) const noexcept;
    void               ApplyWeaponSpeed(RE::PlayerCharacter* player, float bonusFraction) noexcept;
    void               RestoreWeaponSpeed(RE::PlayerCharacter* player) noexcept;
    void               SetCollisions(RE::PlayerCharacter* player, bool off) noexcept;
    void               SetFovOffset(float desiredOffset) noexcept;
    void               RestoreFovOffset() noexcept;
    void               FinishStep(RE::PlayerCharacter* player) noexcept;

    static constexpr float kFovPeakDeg       = 6.0f;
    static constexpr float kFovDecaySec      = 0.22f;
    static constexpr float kSwingDebounceSec = 0.12f;
    static constexpr float kWaveDelaySec     = 0.14f;
    static constexpr float kSlashDurationSec = 0.36f;
    static constexpr float kPhysHitTtlSec    = 0.28f;

    bool          active_{false};
    bool          inCleaveHit_{false};
    std::uint32_t entryTargetId_{0u};
    float         swingDebounce_{0.0f};
    std::uint32_t slashCounter_{0u};

    // Attack speed buff (applied via ShadowDash::SetPlayerAttackSpeedMult slot 0x79; delta stays 0.0f).
    float weaponSpeedDelta_{0.0f};

    // Front-facing Shadow Step lunge state.
    bool         stepActive_{false};
    bool         stepVanished_{false};
    RE::NiPoint3 stepStartPos_{};
    RE::NiPoint3 stepPrevPos_{};
    RE::NiPoint3 stepEndPos_{};
    RE::NiPoint3 stepOffsetFromTarget_{};
    float        stepElapsed_{0.0f};
    float        stepDuration_{0.16f};
    float        stepFaceYaw_{0.0f};
    bool         collisionsOff_{false};
    bool         hadNoCharCollisions_{false};
    bool         hadNotPushable_{false};
    bool         alphaApplied_{false};
    float        savedAlpha_{1.0f};

    // Delta-tracked FOV impulse (included in 'FOVD' cosave).
    float fovApplied_{0.0f};
    bool  fovDecaying_{false};
    float fovDecayStart_{0.0f};
    float fovDecayElapsed_{0.0f};

    std::vector<PendingCleaveWave> pendingWaves_{};
    std::vector<ActiveSlashArc>    activeSlashes_{};
    std::vector<RecentPhysicalHit> recentPhysicalHits_{};
  };
}  // namespace SITD::Engine
