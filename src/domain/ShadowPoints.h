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

  // Computes dynamic Shadow Points pool and shard count scaled from PlayerSneak (3..8 shards by default).
  [[nodiscard]] float ComputeDynamicShadowPool(
    float                    playerSneak,
    const OpenStealthConfig& config,
    std::uint32_t&           outShardCount) noexcept;

  // Pure domain tracker for the aggressive Shadow Points economy (dynamic 3..8 shards by default).
  // Passive regen runs outside combat while Shroud is inactive; combat points come from hits & kills.
  class ShadowPointsTracker
  {
  public:
    void Reset(const OpenStealthConfig& config) noexcept;
    void OnConfigChanged(const OpenStealthConfig& config) noexcept;
    void SyncMaxForSneak(float playerSneak, const OpenStealthConfig& config) noexcept;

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
    [[nodiscard]] std::uint32_t     GetShardCount() const noexcept { return shardCount_; }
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

    float         current_{60.0f};
    float         max_{60.0f};
    std::uint32_t shardCount_{3u};
    float         lastSyncedSneak_{0.0f};
    bool          hasSyncedSneak_{false};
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
