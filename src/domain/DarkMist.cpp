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

  void DarkMistTracker::Spawn(Vec3 center, const OpenStealthConfig& config)
  {
    if (!config.enableDarkMist) {
      return;
    }
    const float       radius   = std::isfinite(config.darkMistRadius) ? std::max(80.0f, config.darkMistRadius) : 280.0f;
    const float       duration = std::isfinite(config.darkMistDurationSec) ? std::max(0.5f, config.darkMistDurationSec) : 4.0f;
    const std::size_t maxCount = static_cast<std::size_t>(std::clamp(config.darkMistMaxClouds, 1u, 4u));

    if (clouds_.size() >= maxCount) {
      auto oldest = std::min_element(clouds_.begin(), clouds_.end(), [](const DarkMistCloud& l, const DarkMistCloud& r) {
        return l.remainingSeconds < r.remainingSeconds;
      });
      if (oldest != clouds_.end()) {
        *oldest = DarkMistCloud{center, radius, duration, duration};
        return;
      }
    }
    clouds_.push_back(DarkMistCloud{center, radius, duration, duration});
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

  bool DarkMistTracker::DoesSegmentIntersect(Vec3 a, Vec3 b) const noexcept
  {
    for (const auto& cloud : clouds_) {
      if (DoesSegmentIntersectSphere(a, b, cloud.center, cloud.radius)) {
        return true;
      }
    }
    return false;
  }
}  // namespace SITD::Domain
