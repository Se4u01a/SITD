#include "domain/ShadowPoints.h"

#include <algorithm>
#include <cmath>

namespace SITD::Domain
{
  namespace
  {
    float SanitizeMax(float v) noexcept
    {
      return (std::isfinite(v) && v >= 20.0f) ? v : 100.0f;
    }

    float SanitizePositive(float v) noexcept
    {
      return (std::isfinite(v) && v > 0.0f) ? v : 0.0f;
    }
  }  // namespace

  float ComputeDynamicShadowPool(
    float                    playerSneak,
    const OpenStealthConfig& config,
    std::uint32_t&           outShardCount) noexcept
  {
    const float perShard =
      (std::isfinite(config.shadowPointsPerShard) && config.shadowPointsPerShard >= 5.0f)
        ? config.shadowPointsPerShard
        : 20.0f;
    if (!config.shadowScaleMaxWithSneak) {
      const float maxPts = SanitizeMax(config.maxShadowPoints);
      const long  raw    = std::lround(maxPts / perShard);
      outShardCount      = static_cast<std::uint32_t>(std::clamp<long>(raw, 1, 12));
      return maxPts;
    }

    const float         safeSneak = std::isfinite(playerSneak) ? std::max(0.0f, playerSneak) : 0.0f;
    const float         step      = std::max(5.0f, SanitizePositive(config.shadowSneakPerShard));
    const std::uint32_t base      = std::clamp(config.shadowBaseShards, 1u, 12u);
    const std::uint32_t cap       = std::clamp(config.shadowMaxShards, base, 12u);
    const std::uint32_t extra     = static_cast<std::uint32_t>(std::floor(safeSneak / step));
    outShardCount                 = std::clamp(base + extra, base, cap);
    return static_cast<float>(outShardCount) * perShard;
  }

  void ShadowPointsTracker::Reset(const OpenStealthConfig& config) noexcept
  {
    lastSyncedSneak_       = 0.0f;
    hasSyncedSneak_        = false;
    max_                   = ComputeDynamicShadowPool(0.0f, config, shardCount_);
    current_               = max_;
    hitGainIcdRemaining_   = 0.0f;
    dodgeGainIcdRemaining_ = 0.0f;
    drainGraceRemaining_   = 0.0f;
    gainFlash_             = 0.0f;
    spendFlash_            = 0.0f;
    insufficientFlash_     = 0.0f;
    freeShroudReady_       = false;
    freeShroudRemaining_   = 0.0f;
  }

  void ShadowPointsTracker::SyncMaxForSneak(float playerSneak, const OpenStealthConfig& config) noexcept
  {
    const float   safeSneak = std::isfinite(playerSneak) ? std::max(0.0f, playerSneak) : 0.0f;
    std::uint32_t newShards = shardCount_;
    const float   newMax    = ComputeDynamicShadowPool(safeSneak, config, newShards);
    if (!hasSyncedSneak_ && std::fabs(current_ - max_) < 1e-3f) {
      current_ = newMax;
    } else {
      current_ = std::clamp(current_, 0.0f, newMax);
    }
    max_             = newMax;
    shardCount_      = newShards;
    lastSyncedSneak_ = safeSneak;
    hasSyncedSneak_  = true;
  }

  void ShadowPointsTracker::OnConfigChanged(const OpenStealthConfig& config) noexcept
  {
    max_     = ComputeDynamicShadowPool(lastSyncedSneak_, config, shardCount_);
    current_ = std::clamp(current_, 0.0f, max_);
    if (!config.enableShadowPoints || (!config.freeShroudOnMarkedKill && !config.freeShroudOnAmbushOneShot)) {
      freeShroudReady_     = false;
      freeShroudRemaining_ = 0.0f;
    } else if (freeShroudReady_ && config.freeShroudWindowSec > 0.0f) {
      if (freeShroudRemaining_ <= 0.0f) {
        freeShroudRemaining_ = config.freeShroudWindowSec;
      } else {
        freeShroudRemaining_ = std::min(freeShroudRemaining_, config.freeShroudWindowSec);
      }
    }
  }

  bool ShadowPointsTracker::Tick(
    float                    dt,
    bool                     shroudActive,
    bool                     isInCombat,
    const OpenStealthConfig& config) noexcept
  {
    const float safeDt = SanitizePositive(dt);

    gainFlash_             = std::max(0.0f, gainFlash_ - safeDt / kGainFlashDurationSec);
    spendFlash_            = std::max(0.0f, spendFlash_ - safeDt / kSpendFlashDurationSec);
    insufficientFlash_     = std::max(0.0f, insufficientFlash_ - safeDt / kInsufficientFlashDurationSec);
    hitGainIcdRemaining_   = std::max(0.0f, hitGainIcdRemaining_ - safeDt);
    dodgeGainIcdRemaining_ = std::max(0.0f, dodgeGainIcdRemaining_ - safeDt);

    if (!config.enableShadowPoints) {
      drainGraceRemaining_ = 0.0f;
      freeShroudReady_     = false;
      freeShroudRemaining_ = 0.0f;
      return false;
    }

    if (freeShroudReady_ && config.freeShroudWindowSec > 0.0f) {
      freeShroudRemaining_ = std::max(0.0f, freeShroudRemaining_ - safeDt);
      if (freeShroudRemaining_ <= 0.0f) {
        freeShroudReady_ = false;
      }
    }

    if (!isInCombat) {
      drainGraceRemaining_ = 0.0f;
      const float rate     = SanitizePositive(config.shadowRegenOutOfCombat);
      if (rate > 0.0f && current_ < max_) {
        current_ = std::min(max_, current_ + rate * safeDt);
      }
      return false;
    }

    if (!shroudActive) {
      drainGraceRemaining_ = 0.0f;
      const float rate     = SanitizePositive(config.shadowRegenInCombat);
      if (rate > 0.0f && current_ < max_) {
        current_ = std::min(max_, current_ + rate * safeDt);
      }
      return false;
    }

    const float drainRate = SanitizePositive(config.shroudDrainPerSecInCombat);
    if (drainRate <= 0.0f) {
      return false;
    }

    float drainDt = safeDt;
    if (drainGraceRemaining_ > 0.0f) {
      const float consumed = std::min(drainGraceRemaining_, drainDt);
      drainGraceRemaining_ -= consumed;
      drainDt -= consumed;
    }

    if (drainDt > 0.0f) {
      current_ = std::max(0.0f, current_ - drainRate * drainDt);
    }

    return current_ <= 0.0f;
  }

  bool ShadowPointsTracker::CanEnterShroud(bool isInCombat, const OpenStealthConfig& config) const noexcept
  {
    if (!config.enableShadowPoints || !isInCombat) {
      return true;
    }
    if (freeShroudReady_) {
      return true;
    }
    const float required = std::max(SanitizePositive(config.shroudMinPointsInCombat),
                                    SanitizePositive(config.shroudEnterCostInCombat));
    return current_ + 1e-4f >= required;
  }

  void ShadowPointsTracker::OnEnterShroud(bool isInCombat, const OpenStealthConfig& config) noexcept
  {
    drainGraceRemaining_ = SanitizePositive(config.shroudDrainGraceSec);
    if (!config.enableShadowPoints || !isInCombat) {
      return;
    }
    if (freeShroudReady_) {
      freeShroudReady_     = false;
      freeShroudRemaining_ = 0.0f;
      gainFlash_           = 0.65f;
      return;
    }
    const float enterCost = SanitizePositive(config.shroudEnterCostInCombat);
    if (enterCost > 0.0f) {
      current_    = std::max(0.0f, current_ - enterCost);
      spendFlash_ = 1.0f;
    }
  }

  bool ShadowPointsTracker::CanAfford(float cost, const OpenStealthConfig& config) const noexcept
  {
    if (!config.enableShadowPoints) {
      return true;
    }
    const float safeCost = SanitizePositive(cost);
    return current_ + 1e-4f >= safeCost;
  }

  bool ShadowPointsTracker::TrySpend(float cost, const OpenStealthConfig& config) noexcept
  {
    if (!config.enableShadowPoints) {
      return true;
    }
    const float safeCost = SanitizePositive(cost);
    if (safeCost <= 0.0f) {
      return true;
    }
    if (current_ + 1e-4f < safeCost) {
      TriggerInsufficientFlash();
      return false;
    }
    current_    = std::max(0.0f, current_ - safeCost);
    spendFlash_ = 1.0f;
    return true;
  }

  float ShadowPointsTracker::Grant(float amount) noexcept
  {
    const float safeAmt = SanitizePositive(amount);
    if (safeAmt <= 0.0f) {
      return 0.0f;
    }
    const float prev = current_;
    current_         = std::min(max_, current_ + safeAmt);
    const float gained = current_ - prev;
    if (gained > 1e-4f) {
      gainFlash_ = 1.0f;
    }
    return gained;
  }

  void ShadowPointsTracker::GrantFreeShroud(const OpenStealthConfig& config) noexcept
  {
    if (!config.enableShadowPoints || (!config.freeShroudOnMarkedKill && !config.freeShroudOnAmbushOneShot)) {
      return;
    }
    freeShroudReady_     = true;
    freeShroudRemaining_ = SanitizePositive(config.freeShroudWindowSec);
    gainFlash_           = 1.0f;
  }

  void ShadowPointsTracker::ConsumeFreeShroud() noexcept
  {
    if (!freeShroudReady_) {
      return;
    }
    freeShroudReady_     = false;
    freeShroudRemaining_ = 0.0f;
    gainFlash_           = 0.65f;
  }

  void ShadowPointsTracker::TriggerInsufficientFlash() noexcept
  {
    insufficientFlash_ = 1.0f;
  }

  MeleeShadowGainResult ShadowPointsTracker::OnCombatMeleeHit(
    bool                     isBehind,
    bool                     isMarked,
    const OpenStealthConfig& config) noexcept
  {
    MeleeShadowGainResult result{};
    if (!config.enableShadowPoints || (config.shadowGainOnHit <= 0.0f && !isBehind && !isMarked)) {
      return result;
    }
    if (hitGainIcdRemaining_ > 0.0f) {
      return result;
    }

    float amount = SanitizePositive(config.shadowGainOnHit);
    float cdTrim = 0.0f;
    if (isBehind && isMarked) {
      amount += SanitizePositive(config.shadowGainOnMarkedBackstabHit);
      cdTrim = SanitizePositive(config.markedBackstabCdReduceSec);
    } else if (isBehind) {
      amount += SanitizePositive(config.shadowGainOnBackstabHit);
    } else if (isMarked) {
      amount += SanitizePositive(config.shadowGainOnMarkedHit);
    }

    if (amount <= 0.0f && cdTrim <= 0.0f) {
      return result;
    }

    hitGainIcdRemaining_   = SanitizePositive(config.shadowHitGainIcdSec);
    result.pointsGranted   = Grant(amount);
    result.cooldownReduced = cdTrim;
    return result;
  }

  float ShadowPointsTracker::OnPlayerDodge(const OpenStealthConfig& config) noexcept
  {
    if (!config.enableShadowPoints || dodgeGainIcdRemaining_ > 0.0f) {
      return 0.0f;
    }
    dodgeGainIcdRemaining_ = std::max(0.1f, SanitizePositive(config.shadowDodgeGainIcdSec));
    return Grant(config.shadowGainOnDodge);
  }

  float ShadowPointsTracker::OnPlayerKill(bool isAmbushKill, const OpenStealthConfig& config) noexcept
  {
    if (!config.enableShadowPoints) {
      return 0.0f;
    }
    const float total = SanitizePositive(config.shadowGainOnKill) +
                        (isAmbushKill ? SanitizePositive(config.shadowGainAmbushKillBonus) : 0.0f);
    return Grant(total);
  }

  ShadowPointsState ShadowPointsTracker::BuildState(
    bool                     isInCombat,
    bool                     shroudActive,
    const OpenStealthConfig& config) const noexcept
  {
    const bool isDraining =
      config.enableShadowPoints && shroudActive && isInCombat && drainGraceRemaining_ <= 0.0f &&
      config.shroudDrainPerSecInCombat > 0.0f;
    const float passiveRate = isInCombat ? SanitizePositive(config.shadowRegenInCombat)
                                         : SanitizePositive(config.shadowRegenOutOfCombat);
    const bool  canPassiveRegen = !isInCombat || !shroudActive;
    const bool  isRegenerating  =
      config.enableShadowPoints && canPassiveRegen && passiveRate > 0.0f && (current_ + 0.05f < max_);

    return ShadowPointsState{
      .enabled           = config.enableShadowPoints,
      .isInCombat        = isInCombat,
      .isDraining        = isDraining,
      .isRegenerating      = isRegenerating,
      .freeShroudReady     = freeShroudReady_,
      .freeShroudRemaining = freeShroudRemaining_,
      .currentPoints       = current_,
      .maxPoints         = max_,
      .shardCount        = shardCount_,
      .gainFlash         = gainFlash_,
      .spendFlash        = spendFlash_,
      .insufficientFlash = insufficientFlash_,
    };
  }
}  // namespace SITD::Domain
