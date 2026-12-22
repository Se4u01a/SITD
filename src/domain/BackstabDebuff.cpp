#include "domain/BackstabDebuff.h"

#include "domain/DetectionFormula.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SITD::Domain
{
  namespace
  {
    constexpr float kTwoPi   = 2.0f * std::numbers::pi_v<float>;
    constexpr float kDeg2Rad = std::numbers::pi_v<float> / 180.0f;

    float SanitizeTurnMult(float mult) noexcept
    {
      if (!std::isfinite(mult)) {
        return 1.0f;
      }
      return std::clamp(mult, 0.0f, 1.0f);
    }

    float SanitizeMaxDeg(float maxDeg) noexcept
    {
      if (!std::isfinite(maxDeg) || maxDeg <= 0.0f) {
        return 0.0f;
      }
      return std::clamp(maxDeg, 0.0f, 360.0f);
    }
  }  // namespace

  float ComputeClampedTurnDeltaRad(
    float rawDeltaAngleRad,
    float deltaSeconds,
    float turnSpeedMult,
    float maxTurnDegPerSec) noexcept
  {
    if (!std::isfinite(rawDeltaAngleRad)) {
      return 0.0f;
    }

    float delta = rawDeltaAngleRad * SanitizeTurnMult(turnSpeedMult);

    const float safeMaxDeg = SanitizeMaxDeg(maxTurnDegPerSec);
    if (safeMaxDeg > 0.0f && std::isfinite(deltaSeconds) && deltaSeconds > 1e-5f) {
      const float maxRad = safeMaxDeg * kDeg2Rad * deltaSeconds;
      delta              = std::clamp(delta, -maxRad, maxRad);
    }
    return delta;
  }

  float ComputeStaggerDirectionNormalized(
    Vec3  victimPos,
    float victimYawRad,
    Vec3  attackerPos,
    bool  forceBehind) noexcept
  {
    if (forceBehind) {
      return 0.5f;
    }

    const float dx = attackerPos.x - victimPos.x;
    const float dy = attackerPos.y - victimPos.y;
    if ((dx * dx + dy * dy) < 1e-6f || !std::isfinite(victimYawRad)) {
      return 0.0f;
    }

    const float angleToAttacker = ComputeHeadingYaw(victimPos, attackerPos);
    float       diff            = std::fmod(victimYawRad - angleToAttacker, kTwoPi);
    if (diff < 0.0f) {
      diff += kTwoPi;
    }
    return std::clamp(diff / kTwoPi, 0.0f, 1.0f);
  }

  bool ShouldApplyBackstabEffects(
    bool  isPairedBackstab,
    bool  dashedBehindTarget,
    Vec3  victimPos,
    float victimYawRad,
    Vec3  playerPos,
    bool  onlyFromBehind) noexcept
  {
    if (!onlyFromBehind || isPairedBackstab || dashedBehindTarget) {
      return true;
    }
    return IsPlayerBehindEnemy(victimPos, victimYawRad, playerPos);
  }

  bool TurnSlowMarkTracker::ApplyOrRefresh(
    std::uint32_t actorFormId,
    float         duration,
    float         turnSpeedMult,
    float         maxTurnDegPerSec) noexcept
  {
    if (actorFormId == 0u || !std::isfinite(duration) || duration <= 0.0f) {
      return false;
    }

    const float safeDur  = std::clamp(duration, 0.1f, 60.0f);
    const float safeMult = SanitizeTurnMult(turnSpeedMult);
    const float safeDeg  = SanitizeMaxDeg(maxTurnDegPerSec);

    for (auto& mark : marks_) {
      if (mark.actorFormId == actorFormId) {
        mark.remainingSeconds = safeDur;
        mark.maxDuration      = safeDur;
        mark.turnSpeedMult    = safeMult;
        mark.maxTurnDegPerSec = safeDeg;
        return true;
      }
    }

    const ActiveTurnSlowMark entry{
      .actorFormId      = actorFormId,
      .remainingSeconds = safeDur,
      .maxDuration      = safeDur,
      .turnSpeedMult    = safeMult,
      .maxTurnDegPerSec = safeDeg,
    };

    if (marks_.size() >= kMaxActiveTurnSlowMarks) {
      auto minIt = std::min_element(
        marks_.begin(), marks_.end(), [](const ActiveTurnSlowMark& a, const ActiveTurnSlowMark& b) {
          return a.remainingSeconds < b.remainingSeconds;
        });
      if (minIt != marks_.end()) {
        *minIt = entry;
        return true;
      }
    }

    marks_.push_back(entry);
    return true;
  }

  void TurnSlowMarkTracker::Tick(float dt) noexcept
  {
    if (!std::isfinite(dt) || dt <= 0.0f) {
      return;
    }
    const float safeDt = std::min(dt, 1.0f);
    for (auto& mark : marks_) {
      mark.remainingSeconds -= safeDt;
    }
    std::erase_if(marks_, [](const ActiveTurnSlowMark& m) { return m.remainingSeconds <= 0.0f; });
  }

  void TurnSlowMarkTracker::Remove(std::uint32_t actorFormId) noexcept
  {
    std::erase_if(marks_, [actorFormId](const ActiveTurnSlowMark& m) { return m.actorFormId == actorFormId; });
  }

  void TurnSlowMarkTracker::Clear() noexcept
  {
    marks_.clear();
  }

  void TurnSlowMarkTracker::UpdateLiveTuning(float turnSpeedMult, float maxTurnDegPerSec) noexcept
  {
    const float safeMult = SanitizeTurnMult(turnSpeedMult);
    const float safeDeg  = SanitizeMaxDeg(maxTurnDegPerSec);
    for (auto& mark : marks_) {
      mark.turnSpeedMult    = safeMult;
      mark.maxTurnDegPerSec = safeDeg;
    }
  }

  bool TurnSlowMarkTracker::IsMarked(std::uint32_t actorFormId) const noexcept
  {
    return Find(actorFormId) != nullptr;
  }

  const ActiveTurnSlowMark* TurnSlowMarkTracker::Find(std::uint32_t actorFormId) const noexcept
  {
    for (const auto& mark : marks_) {
      if (mark.actorFormId == actorFormId) {
        return &mark;
      }
    }
    return nullptr;
  }
}  // namespace SITD::Domain
