#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthRenderData.h"

#include <span>
#include <vector>

namespace SITD::Domain
{
  struct DarkMistCloud
  {
    Vec3  center{};
    float radius{280.0f};
    float remainingSeconds{0.0f};
    float maxDuration{4.0f};
  };

  [[nodiscard]] bool IsPointInSphere(Vec3 point, Vec3 center, float radius) noexcept;
  [[nodiscard]] bool DoesSegmentIntersectSphere(Vec3 a, Vec3 b, Vec3 center, float radius) noexcept;

  // Pure domain tracker for active Dark Mist clouds (caps count, replaces oldest, exact 3D LOS tests).
  class DarkMistTracker
  {
  public:
    void Spawn(Vec3 center, const OpenStealthConfig& config);
    void Tick(float dt) noexcept;
    void Clear() noexcept;

    [[nodiscard]] bool IsPointInside(Vec3 point) const noexcept;
    [[nodiscard]] bool DoesSegmentIntersect(Vec3 a, Vec3 b) const noexcept;
    [[nodiscard]] std::span<const DarkMistCloud> GetClouds() const noexcept { return clouds_; }
    [[nodiscard]] std::size_t Size() const noexcept { return clouds_.size(); }

  private:
    std::vector<DarkMistCloud> clouds_{};
  };
}  // namespace SITD::Domain
