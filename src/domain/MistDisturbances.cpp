#include "domain/MistDisturbances.h"

#include <algorithm>
#include <cmath>

namespace SITD::Domain
{
  namespace
  {
    constexpr float kRadiusGrowth         = 0.35f;
    constexpr float kRimOuterRadius       = 1.45f;
    constexpr float kMaxMergedTrailLength = 270.0f;
    constexpr float kMaxMergeAge          = 0.14f;
    constexpr float kMistCenterToFeetZ    = 55.0f;
    constexpr float kMistGroundSink       = 95.0f;
    constexpr float kMistHeightFalloff    = 2.25f;
    constexpr float kMistDomeHeightRatio  = 0.95f;
    constexpr float kMistEdgeSoftness     = 0.36f;

    [[nodiscard]] float ComputeMistDomeHeight(float radius) noexcept
    {
      return std::clamp(radius * kMistDomeHeightRatio, 80.0f, 600.0f);
    }
    constexpr float kMistNoiseScale       = 0.0155f;
    constexpr float kMistNoiseContrast    = 0.88f;
    constexpr float kMistWindX            = 32.0f;
    constexpr float kMistWindY            = 22.0f;
    constexpr float kMistFadeInSec        = 0.30f;
    constexpr float kMistFadeOutSec       = 0.85f;
    constexpr float kMistWeakFadeInSec    = 0.14f;
    constexpr float kMistWeakFadeOutSec   = 0.75f;

    [[nodiscard]] bool IsFinite(const Vec3& p) noexcept
    {
      return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    }

    [[nodiscard]] Vec3 Difference(const Vec3& end, const Vec3& start) noexcept
    {
      return Vec3{end.x - start.x, end.y - start.y, end.z - start.z};
    }

    [[nodiscard]] float Dot(const Vec3& a, const Vec3& b) noexcept
    {
      return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    [[nodiscard]] float SrgbToLinear(float c) noexcept
    {
      if (!std::isfinite(c) || c <= 0.0f) {
        return 0.0f;
      }
      return std::pow(std::clamp(c, 0.0f, 1.0f), 2.2f);
    }

    [[nodiscard]] bool ClipAxis(float start, float end, float minVal, float maxVal, float& enter, float& exit) noexcept
    {
      const float delta = end - start;
      if (std::fabs(delta) < 1e-5f) {
        return start >= minVal && start <= maxVal;
      }
      const auto ends = std::minmax({(minVal - start) / delta, (maxVal - start) / delta});
      enter           = std::max(enter, ends.first);
      exit            = std::min(exit, ends.second);
      return enter <= exit;
    }

    [[nodiscard]] bool IntersectsMistCloud(const MistDisturbanceEvent& shape, const DarkMistCloudVisual& cloud) noexcept
    {
      if (cloud.radius <= 1.0f || cloud.remainingSeconds <= 1e-4f) {
        return false;
      }
      const float padding    = shape.radius * (1.0f + kRadiusGrowth) * kRimOuterRadius;
      const float horizontal = cloud.radius * 1.18f + padding;
      const float domeHeight = ComputeMistDomeHeight(cloud.radius);
      const float baseZ      = cloud.center.z - kMistCenterToFeetZ;

      float enter = 0.0f;
      float exit  = 1.0f;
      return ClipAxis(shape.start.x, shape.end.x, cloud.center.x - horizontal, cloud.center.x + horizontal, enter, exit) &&
             ClipAxis(shape.start.y, shape.end.y, cloud.center.y - horizontal, cloud.center.y + horizontal, enter, exit) &&
             ClipAxis(
               shape.start.z,
               shape.end.z,
               baseZ - kMistGroundSink - padding,
               baseZ + domeHeight * 1.18f + padding,
               enter,
               exit);
    }

    [[nodiscard]] bool CanExtendTrail(const MistDisturbanceEvent& prev, const MistDisturbanceEvent& next) noexcept
    {
      const Vec3 gap        = Difference(next.start, prev.end);
      const Vec3 wholeTrail = Difference(next.end, prev.start);
      if (Dot(gap, gap) > 4.0f || Dot(wholeTrail, wholeTrail) > kMaxMergedTrailLength * kMaxMergedTrailLength) {
        return false;
      }
      const Vec3  prevStep  = Difference(prev.end, prev.start);
      const Vec3  nextStep  = Difference(next.end, next.start);
      const float alignment = Dot(prevStep, nextStep);
      return alignment > 0.0f && alignment * alignment > 0.96f * Dot(prevStep, prevStep) * Dot(nextStep, nextStep);
    }
  }  // namespace

  GpuMistBuffer BuildGpuMistBuffer(
    std::span<const DarkMistCloudVisual> clouds,
    const OpenStealthConfig&             config,
    float                                simTimeSec) noexcept
  {
    GpuMistBuffer buffer{};
    buffer.timeSeconds     = std::isfinite(simTimeSec) ? simTimeSec : 0.0f;
    buffer.globalIntensity = config.darkMistVolumetric ? 1.0f : 0.0f;
    buffer.maxOpacity      = std::clamp(config.darkMistMaxOpacity, 0.10f, 0.95f);
    if (!config.darkMistVolumetric || clouds.empty()) {
      return buffer;
    }

    const float linR    = SrgbToLinear(config.darkMistColorRGBA[0]);
    const float linG    = SrgbToLinear(config.darkMistColorRGBA[1]);
    const float linB    = SrgbToLinear(config.darkMistColorRGBA[2]);
    const float density = std::clamp(config.darkMistDensity, 0.001f, 0.060f);
    const float clearR  = std::max(0.0f, config.darkMistClearBubbleRadius);

    std::uint32_t outCount = 0u;
    for (const auto& cloud : clouds) {
      if (outCount >= kMaxGpuMistVolumes) {
        break;
      }
      if (cloud.radius <= 1.0f || cloud.remainingSeconds <= 1e-4f || !IsFinite(cloud.center)) {
        continue;
      }

      const bool  isWeak    = (cloud.tier == DarkMistTier::Weak);
      const float fadeInSec = isWeak ? kMistWeakFadeInSec : kMistFadeInSec;
      const float fadeOutSec = isWeak ? kMistWeakFadeOutSec : kMistFadeOutSec;
      const float fadeIn =
        (cloud.maxDuration > 1e-4f)
          ? std::clamp((cloud.maxDuration - cloud.remainingSeconds) / fadeInSec, 0.0f, 1.0f)
          : 1.0f;
      const float fadeOut      = std::clamp(cloud.remainingSeconds / fadeOutSec, 0.0f, 1.0f);
      const float weight       = std::min(fadeIn, fadeOut);
      const float domeHeight   = ComputeMistDomeHeight(cloud.radius);
      const float topWispiness = std::clamp(cloud.radius * 0.22f, 36.0f, 110.0f);

      if (weight <= 1e-4f) {
        continue;
      }

      const float cloudDensity =
        isWeak ? (density * std::clamp(config.darkMistWeakDensityMult, 0.15f, 1.0f)) : density;
      // Smaller clear bubble on Weak puffs so the 80u player bubble never erases a reactive 210u puff.
      const float cloudClearR = isWeak ? std::min(clearR, cloud.radius * 0.22f) : clearR;

      GpuMistVolume vol{};
      vol.centerAndRadius  = Float4{cloud.center.x, cloud.center.y, cloud.center.z - kMistCenterToFeetZ, cloud.radius};
      vol.heightAndDensity = Float4{domeHeight, kMistHeightFalloff, cloudDensity, kMistEdgeSoftness};
      vol.colorAndWeight   = Float4{linR, linG, linB, weight};
      vol.noiseAndDrift    = Float4{kMistNoiseScale, kMistNoiseContrast, kMistWindX, kMistWindY};
      vol.shapeAndMisc     = Float4{
        kMistGroundSink,
        topWispiness,
        cloudClearR,
        static_cast<float>(MistVolumeShape::Hemisphere),
      };
      buffer.volumes[outCount++] = vol;
    }

    buffer.volumeCount = outCount;
    return buffer;
  }

  bool MistDisturbanceTracker::Add(
    const MistDisturbanceEvent&          event,
    std::span<const DarkMistCloudVisual> clouds) noexcept
  {
    if (!IsFinite(event.start) || !IsFinite(event.end) ||
        !std::isfinite(event.radius) || event.radius <= 0.0f ||
        !std::isfinite(event.strength) || event.strength <= 0.0f ||
        !std::isfinite(event.lifetimeSeconds) || event.lifetimeSeconds <= 0.0f) {
      return false;
    }

    bool overlapsAny = false;
    for (const auto& cloud : clouds) {
      if (IntersectsMistCloud(event, cloud)) {
        overlapsAny = true;
        break;
      }
    }
    if (!overlapsAny) {
      return false;
    }

    if (event.streamId != 0u) {
      for (std::size_t i = count_; i > 0u; --i) {
        auto& latest = active_[i - 1u];
        if (latest.shape.streamId != event.streamId) {
          continue;
        }
        if (latest.ageSeconds <= kMaxMergeAge && CanExtendTrail(latest.shape, event)) {
          latest.shape.end = event.end;
          return true;
        }
        break;
      }
    }

    if (count_ == active_.size()) {
      std::move(active_.begin() + 1, active_.end(), active_.begin());
      --count_;
    }
    active_[count_++] = ActiveDisturbance{event, 0.0f};
    return true;
  }

  void MistDisturbanceTracker::Tick(float deltaSeconds) noexcept
  {
    if (!std::isfinite(deltaSeconds) || deltaSeconds <= 0.0f) {
      return;
    }
    std::size_t kept = 0u;
    for (std::size_t i = 0u; i < count_; ++i) {
      auto& entry = active_[i];
      entry.ageSeconds += deltaSeconds;
      if (entry.ageSeconds < entry.shape.lifetimeSeconds) {
        active_[kept++] = entry;
      }
    }
    count_ = kept;
  }

  void MistDisturbanceTracker::Reset() noexcept
  {
    count_ = 0u;
  }

  GpuMistDisturbanceBuffer MistDisturbanceTracker::BuildGpuBuffer() const noexcept
  {
    GpuMistDisturbanceBuffer buffer{};
    buffer.disturbanceCount = static_cast<std::uint32_t>(count_);
    for (std::size_t i = 0u; i < count_; ++i) {
      const auto& entry    = active_[i];
      const auto& shape    = entry.shape;
      const float age      = std::clamp(entry.ageSeconds / shape.lifetimeSeconds, 0.0f, 1.0f);
      const float fade     = 1.0f - age * age * (3.0f - 2.0f * age);
      const float radius   = shape.radius * (1.0f + kRadiusGrowth * age);
      const float strength = std::min(shape.strength, 1.0f) * fade;
      buffer.disturbances[i] = GpuMistDisturbance{
        Float4{shape.start.x, shape.start.y, shape.start.z, radius},
        Float4{shape.end.x, shape.end.y, shape.end.z, strength},
      };
    }
    return buffer;
  }
}  // namespace SITD::Domain
