#pragma once

#include "domain/DarkMist.h"
#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthRenderData.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace SITD::Domain
{
  // GPU constant-buffer ABI for the embedded volumetric black Dark Mist compute shader
  // (adapted from FogManager FogGpuLayout.h; zero runtime dependency on external mods).
  inline constexpr std::uint32_t kGpuMistVolumesSlot      = 0u;
  inline constexpr std::uint32_t kGpuMistFrameSlot        = 1u;
  inline constexpr std::uint32_t kGpuMistDisturbancesSlot = 2u;
  inline constexpr std::uint32_t kMaxGpuMistVolumes       = 16u;
  inline constexpr std::uint32_t kMaxGpuPointLights       = 8u;
  inline constexpr std::uint32_t kMaxGpuMistDisturbances  = 16u;

  struct alignas(16) Float4
  {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
    float w{0.0f};
  };
  static_assert(sizeof(Float4) == 16);
  static_assert(alignof(Float4) == 16);

  enum class MistVolumeShape : std::uint32_t
  {
    CreepingCylinder = 0u,
    CreepingBox      = 1u,
    Hemisphere       = 2u
  };

  // Packed per-volume GPU payload (5 x float4 = 80 bytes).
  struct alignas(16) GpuMistVolume
  {
    // xyz = world-space center (z = ground/feet base height), w = horizontal radius (game units)
    Float4 centerAndRadius{};
    // x = cloud height above baseZ, y = vertical falloff sharpness,
    // z = peak extinction density, w = horizontal edge softness [0.05..1.0]
    Float4 heightAndDensity{};
    // rgb = linear mist albedo color, w = active fade weight [0..1]
    Float4 colorAndWeight{};
    // x = 3D noise frequency scale, y = noise clump contrast [0..1],
    // z = wind drift speed X, w = wind drift speed Y
    Float4 noiseAndDrift{};
    // x = ground sink depth below baseZ, y = top surface billow wispiness (game units),
    // z = clear inner visibility radius around camera (game units), w = shape enum: 0=cyl, 1=box, 2=hemisphere
    Float4 shapeAndMisc{};
  };
  static_assert(sizeof(GpuMistVolume) == 80);
  static_assert(alignof(GpuMistVolume) == 16);
  static_assert(offsetof(GpuMistVolume, centerAndRadius) == 0);
  static_assert(offsetof(GpuMistVolume, heightAndDensity) == 16);
  static_assert(offsetof(GpuMistVolume, colorAndWeight) == 32);
  static_assert(offsetof(GpuMistVolume, noiseAndDrift) == 48);
  static_assert(offsetof(GpuMistVolume, shapeAndMisc) == 64);

  // Full mist-volumes constant buffer uploaded to CS slot b0 (16 + 16 * 80 = 1296 bytes).
  struct alignas(16) GpuMistBuffer
  {
    std::uint32_t                             volumeCount{0u};
    float                                     timeSeconds{0.0f};
    float                                     globalIntensity{1.0f};
    float                                     maxOpacity{0.88f};
    std::array<GpuMistVolume, kMaxGpuMistVolumes> volumes{};
  };
  static_assert(sizeof(GpuMistBuffer) == 1296);
  static_assert(alignof(GpuMistBuffer) == 16);
  static_assert(offsetof(GpuMistBuffer, volumes) == 16);

  // Dynamic parting/swirl disturbance segment (weapon swing, Shadow Dash, Shadow Blink) (32 bytes).
  struct alignas(16) GpuMistDisturbance
  {
    Float4 startAndRadius{};
    Float4 endAndStrength{};
  };
  static_assert(sizeof(GpuMistDisturbance) == 32);
  static_assert(offsetof(GpuMistDisturbance, endAndStrength) == 16);

  struct alignas(16) GpuMistDisturbanceBuffer
  {
    std::uint32_t                                      disturbanceCount{0u};
    std::array<std::uint32_t, 3>                       padding{};
    std::array<GpuMistDisturbance, kMaxGpuMistDisturbances> disturbances{};
  };
  static_assert(sizeof(GpuMistDisturbanceBuffer) == 528);
  static_assert(offsetof(GpuMistDisturbanceBuffer, disturbances) == 16);

  // Nearby Skyrim point light (torch, campfire, spell) catching outer wisps of Dark Mist (32 bytes).
  struct alignas(16) GpuPointLight
  {
    Float4 posAndRadius{};
    Float4 colorAndIntensity{};
  };
  static_assert(sizeof(GpuPointLight) == 32);
  static_assert(alignof(GpuPointLight) == 16);

  // Per-frame camera and lighting constants uploaded to CS slot b1 (432 bytes).
  struct alignas(16) GpuMistFrameConstants
  {
    std::array<Float4, 4>                      invViewProj{};
    Float4                                     cameraPosAndFrame{};
    Float4                                     screenAndDr{};
    Float4                                     halfResAndNearFar{};
    Float4                                     sunDirAndAnisotropy{};
    Float4                                     sunColorAndInterior{};
    Float4                                     ambientAndLightCount{};
    Float4                                     skyColorAndMisc{};
    Float4                                     playerPosAndMisc{};
    std::array<GpuPointLight, kMaxGpuPointLights> pointLights{};
  };
  static_assert(sizeof(GpuMistFrameConstants) == 448);
  static_assert(alignof(GpuMistFrameConstants) == 16);
  static_assert(offsetof(GpuMistFrameConstants, playerPosAndMisc) == 176);
  static_assert(offsetof(GpuMistFrameConstants, pointLights) == 192);

  // Packs active Dark Mist clouds into the GPU constant-buffer representation.
  [[nodiscard]] GpuMistBuffer BuildGpuMistBuffer(
    std::span<const DarkMistCloudVisual> clouds,
    const OpenStealthConfig&             config,
    float                                simTimeSec) noexcept;
}  // namespace SITD::Domain
