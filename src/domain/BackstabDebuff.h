#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthRenderData.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace SITD::Domain
{
  inline constexpr std::size_t kMaxActiveTurnSlowMarks = 8u;

  struct ActiveTurnSlowMark
  {
    std::uint32_t actorFormId{0};
    float         remainingSeconds{0.0f};
    float         maxDuration{0.0f};
    float         turnSpeedMult{0.70f};
    float         maxTurnDegPerSec{0.0f};
    float         armorShredFraction{0.0f};
    float         incomingStaggerMult{1.0f};
  };

  [[nodiscard]] float ComputeScaledMarkDuration(float playerSneak, const OpenStealthConfig& cfg) noexcept;
  [[nodiscard]] float ComputeScaledMarkArmorShred(float playerSneak, const OpenStealthConfig& cfg) noexcept;
  [[nodiscard]] float ComputeArmorShredDamageMult(
    float targetArmorRating,
    float shredFraction,
    float armorToDrScale = 0.0012f,
    float maxDrCap       = 0.80f) noexcept;

  // Scales a frame's yaw delta (radians) by turnSpeedMult [0..1] and optionally clamps angular velocity (deg/s).
  [[nodiscard]] float ComputeClampedTurnDeltaRad(
    float rawDeltaAngleRad,
    float deltaSeconds,
    float turnSpeedMult,
    float maxTurnDegPerSec) noexcept;

  // Normalized staggerDirection in [0.0, 1.0) matching Skyrim SE 1.5.97 Actor::Stagger (0.0 = front/backstep, 0.5 = behind/forward).
  [[nodiscard]] float ComputeStaggerDirectionNormalized(
    Vec3  victimPos,
    float victimYawRad,
    Vec3  attackerPos,
    bool  forceBehind) noexcept;

  // Determines whether a qualifying Ambush hit should trigger backstab stagger and turn-slow mark.
  [[nodiscard]] bool ShouldApplyBackstabEffects(
    bool  isPairedBackstab,
    bool  dashedBehindTarget,
    Vec3  victimPos,
    float victimYawRad,
    Vec3  playerPos,
    bool  onlyFromBehind) noexcept;

  // Pure domain tracker for active Shadow Turn-Slow Marks (fixed capacity kMaxActiveTurnSlowMarks).
  class TurnSlowMarkTracker
  {
  public:
    bool ApplyOrRefresh(
      std::uint32_t actorFormId,
      float         duration,
      float         turnSpeedMult,
      float         maxTurnDegPerSec,
      float         armorShredFraction  = 0.0f,
      float         incomingStaggerMult = 1.0f) noexcept;

    void Tick(float dt) noexcept;
    void Remove(std::uint32_t actorFormId) noexcept;
    void Clear() noexcept;
    void UpdateLiveTuning(
      float turnSpeedMult,
      float maxTurnDegPerSec,
      float incomingStaggerMult = -1.0f) noexcept;

    [[nodiscard]] bool                          IsMarked(std::uint32_t actorFormId) const noexcept;
    [[nodiscard]] const ActiveTurnSlowMark*     Find(std::uint32_t actorFormId) const noexcept;
    [[nodiscard]] std::span<const ActiveTurnSlowMark> GetActiveMarks() const noexcept { return marks_; }

  private:
    std::vector<ActiveTurnSlowMark> marks_{};
  };
}  // namespace SITD::Domain
