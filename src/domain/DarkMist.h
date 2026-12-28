#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthRenderData.h"

#include <span>
#include <vector>

namespace SITD::Domain
{
  struct DarkMistCloud
  {
    Vec3         center{};
    float        radius{300.0f};
    float        remainingSeconds{0.0f};
    float        maxDuration{6.0f};
    DarkMistTier tier{DarkMistTier::Strong};
  };

  [[nodiscard]] bool IsPointInSphere(Vec3 point, Vec3 center, float radius) noexcept;
  [[nodiscard]] bool DoesSegmentIntersectSphere(Vec3 a, Vec3 b, Vec3 center, float radius) noexcept;

  // Pure domain tracker for active two-tier Dark Mist clouds (caps count, protects Strong domes from Weak eviction, exact 3D LOS tests).
  class DarkMistTracker
  {
  public:
    void Spawn(Vec3 center, const OpenStealthConfig& config, DarkMistTier tier = DarkMistTier::Strong);
    void Tick(float dt) noexcept;
    void Clear() noexcept;

    [[nodiscard]] bool IsPointInside(Vec3 point) const noexcept;
    [[nodiscard]] bool IsPointInsideStrong(Vec3 point) const noexcept;
    [[nodiscard]] bool HasStrongCloud() const noexcept;
    [[nodiscard]] bool DoesSegmentIntersect(Vec3 a, Vec3 b) const noexcept;
    // Returns true if active mist blocks visual sight between observer and target,
    // respecting minimal face-to-face vision distance (closeVisionRadius).
    [[nodiscard]] bool DoesBlockSight(
      Vec3  observerPos,
      Vec3  observerEye,
      Vec3  targetPos,
      Vec3  targetHead,
      float closeVisionRadius) const noexcept;
    [[nodiscard]] std::span<const DarkMistCloud> GetClouds() const noexcept { return clouds_; }
    [[nodiscard]] std::size_t Size() const noexcept { return clouds_.size(); }

  private:
    std::vector<DarkMistCloud> clouds_{};
  };
}  // namespace SITD::Domain
