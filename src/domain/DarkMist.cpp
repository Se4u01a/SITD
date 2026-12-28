#include "domain/DarkMist.h"

#include <algorithm>
#include <cmath>

namespace SITD::Domain
{
  bool IsPointInSphere(Vec3 point, Vec3 center, float radius) noexcept
  {
    if (!std::isfinite(radius) || radius <= 0.0f) {
      return false;
    }
    const float dx = point.x - center.x;
    const float dy = point.y - center.y;
    const float dz = point.z - center.z;
    return (dx * dx + dy * dy + dz * dz) <= (radius * radius);
  }

  bool DoesSegmentIntersectSphere(Vec3 a, Vec3 b, Vec3 center, float radius) noexcept
  {
    if (!std::isfinite(radius) || radius <= 0.0f) {
      return false;
    }
    const float abx   = b.x - a.x;
    const float aby   = b.y - a.y;
    const float abz   = b.z - a.z;
    const float lenSq = abx * abx + aby * aby + abz * abz;
    if (!std::isfinite(lenSq) || lenSq <= 1e-6f) {
      return IsPointInSphere(a, center, radius);
    }

    const float acx = center.x - a.x;
    const float acy = center.y - a.y;
    const float acz = center.z - a.z;
    const float t   = std::clamp((acx * abx + acy * aby + acz * abz) / lenSq, 0.0f, 1.0f);

    const float cx = a.x + abx * t - center.x;
    const float cy = a.y + aby * t - center.y;
    const float cz = a.z + abz * t - center.z;
    return (cx * cx + cy * cy + cz * cz) <= (radius * radius);
  }

  void DarkMistTracker::Spawn(Vec3 center, const OpenStealthConfig& config, DarkMistTier tier)
  {
    if (!config.enableDarkMist) {
      return;
    }
    const bool        isStrong = (tier == DarkMistTier::Strong);
    const float       rawRad   = isStrong ? config.darkMistRadius : config.darkMistWeakRadius;
    const float       rawDur   = isStrong ? config.darkMistDurationSec : config.darkMistWeakDurationSec;
    const float       radius   = std::isfinite(rawRad) ? std::max(80.0f, rawRad) : (isStrong ? 360.0f : 210.0f);
    const float       duration = std::isfinite(rawDur) ? std::max(0.5f, rawDur) : (isStrong ? 6.0f : 3.2f);
    const std::size_t maxCount = static_cast<std::size_t>(std::clamp(config.darkMistMaxClouds, 1u, 4u));

    const DarkMistCloud next{center, radius, duration, duration, tier};
    if (clouds_.size() >= maxCount) {
      auto findOldestByTier = [this](DarkMistTier targetTier) {
        auto best = clouds_.end();
        for (auto it = clouds_.begin(); it != clouds_.end(); ++it) {
          if (it->tier == targetTier && (best == clouds_.end() || it->remainingSeconds < best->remainingSeconds)) {
            best = it;
          }
        }
        return best;
      };

      const auto oldestWeak = findOldestByTier(DarkMistTier::Weak);
      if (oldestWeak != clouds_.end()) {
        *oldestWeak = next;
        return;
      }
      if (!isStrong) {
        // Never allow a reactive Weak mist cloud to evict an active Strong dome.
        return;
      }
      const auto oldestStrong = findOldestByTier(DarkMistTier::Strong);
      if (oldestStrong != clouds_.end()) {
        *oldestStrong = next;
      }
      return;
    }
    clouds_.push_back(next);
  }

  void DarkMistTracker::Tick(float dt) noexcept
  {
    if (!std::isfinite(dt) || dt <= 0.0f || clouds_.empty()) {
      return;
    }
    for (auto& cloud : clouds_) {
      cloud.remainingSeconds = std::max(0.0f, cloud.remainingSeconds - dt);
    }
    std::erase_if(clouds_, [](const DarkMistCloud& c) { return c.remainingSeconds <= 0.0f; });
  }

  void DarkMistTracker::Clear() noexcept
  {
    clouds_.clear();
  }

  bool DarkMistTracker::IsPointInside(Vec3 point) const noexcept
  {
    for (const auto& cloud : clouds_) {
      if (IsPointInSphere(point, cloud.center, cloud.radius)) {
        return true;
      }
    }
    return false;
  }

  bool DarkMistTracker::IsPointInsideStrong(Vec3 point) const noexcept
  {
    for (const auto& cloud : clouds_) {
      if (cloud.tier == DarkMistTier::Strong && IsPointInSphere(point, cloud.center, cloud.radius)) {
        return true;
      }
    }
    return false;
  }

  bool DarkMistTracker::HasStrongCloud() const noexcept
  {
    for (const auto& cloud : clouds_) {
      if (cloud.tier == DarkMistTier::Strong) {
        return true;
      }
    }
    return false;
  }

  bool DarkMistTracker::DoesSegmentIntersect(Vec3 a, Vec3 b) const noexcept
  {
    for (const auto& cloud : clouds_) {
      if (DoesSegmentIntersectSphere(a, b, cloud.center, cloud.radius)) {
        return true;
      }
    }
    return false;
  }

  bool DarkMistTracker::DoesBlockSight(
    Vec3  observerPos,
    Vec3  observerEye,
    Vec3  targetPos,
    Vec3  targetHead,
    float closeVisionRadius) const noexcept
  {
    if (clouds_.empty()) {
      return false;
    }
    if (std::isfinite(closeVisionRadius) && closeVisionRadius > 0.0f) {
      const float dx = observerEye.x - targetHead.x;
      const float dy = observerEye.y - targetHead.y;
      const float dz = observerEye.z - targetHead.z;
      if (dx * dx + dy * dy + dz * dz <= closeVisionRadius * closeVisionRadius) {
        return false;
      }
    }
    return IsPointInside(targetPos) || IsPointInside(targetHead) || IsPointInside(observerPos) ||
           IsPointInside(observerEye) || DoesSegmentIntersect(observerEye, targetHead);
  }
}  // namespace SITD::Domain
