#pragma once

#include "domain/VolumetricMistLayout.h"

#include <array>

namespace SITD::Domain
{
  struct MistCameraMatrixResult
  {
    std::array<float, 16> invViewProj{};
    bool                  valid{false};
    bool                  transposedInput{false};
    float                 forwardDot{0.0f};
    float                 testNdcZ{0.0f};
  };

  // Converts a raw 4x4 ViewProj matrix from Skyrim's ViewData into an HLSL row_major
  // inverse ViewProj suitable for `mul(InvViewProj, float4(ndc, rawDepth, 1.0f))`.
  // Automatically detects row-vector vs column-vector orientation via forward-vector self-verification.
  [[nodiscard]] MistCameraMatrixResult BuildValidatedRowMajorInvViewProj(
    const std::array<float, 16>& viewProjRaw,
    const Float4&                viewForward) noexcept;
}  // namespace SITD::Domain
