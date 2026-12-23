#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthRenderData.h"

namespace SITD::Domain
{
  struct MeleeShadowGainResult
  {
    float pointsGranted{0.0f};
    float cooldownReduced{0.0f};
  };

  // Pure domain tracker for the mixed Shadow Points economy (0..MaxShadowPoints, 5 shards).
  // Passive regen runs while Shroud is inactive; active combat Shroud drains after a brief grace window.
  class ShadowPointsTracker
  {
  public:
    void Reset(const OpenStealthConfig& config) noexcept;
    void OnConfigChanged(const OpenStealthConfig& config) noexcept;

    // Returns true if active combat Shroud depleted Shadow Points to 0 (should trigger BreakReason::OutOfShadowPoints).
    [[nodiscard]] bool Tick(
      float                    dt,
      bool                     shroudActive,
      bool                     isInCombat,
      const OpenStealthConfig& config) noexcept;

    [[nodiscard]] bool CanEnterShroud(bool isInCombat, const OpenStealthConfig& config) const noexcept;
    void               OnEnterShroud(bool isInCombat, const OpenStealthConfig& config) noexcept;

    [[nodiscard]] bool CanAfford(float cost, const OpenStealthConfig& config) const noexcept;
    bool               TrySpend(float cost, const OpenStealthConfig& config) noexcept;
    float              Grant(float amount) noexcept;
    void               GrantFreeShroud(const OpenStealthConfig& config) noexcept;
    void               ConsumeFreeShroud() noexcept;
    void               TriggerInsufficientFlash() noexcept;

    MeleeShadowGainResult OnCombatMeleeHit(
      bool                     isBehind,
      bool                     isMarked,
      const OpenStealthConfig& config) noexcept;
    float OnPlayerDodge(const OpenStealthConfig& config) noexcept;
    float OnPlayerKill(bool isAmbushKill, const OpenStealthConfig& config) noexcept;

    [[nodiscard]] float             GetCurrent() const noexcept { return current_; }
    [[nodiscard]] float             GetMax() const noexcept { return max_; }
    [[nodiscard]] bool              HasFreeShroud() const noexcept { return freeShroudReady_; }
    [[nodiscard]] float             GetFreeShroudRemaining() const noexcept { return freeShroudRemaining_; }
    [[nodiscard]] ShadowPointsState BuildState(
      bool                     isInCombat,
      bool                     shroudActive,
      const OpenStealthConfig& config) const noexcept;

  private:
    static constexpr float kGainFlashDurationSec         = 0.40f;
    static constexpr float kSpendFlashDurationSec        = 0.30f;
    static constexpr float kInsufficientFlashDurationSec = 0.45f;

    float current_{100.0f};
    float max_{100.0f};
    float hitGainIcdRemaining_{0.0f};
    float dodgeGainIcdRemaining_{0.0f};
    float drainGraceRemaining_{0.0f};
    float gainFlash_{0.0f};
    float spendFlash_{0.0f};
    float insufficientFlash_{0.0f};
    bool  freeShroudReady_{false};
    float freeShroudRemaining_{0.0f};
  };
}  // namespace SITD::Domain
