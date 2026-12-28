#pragma once

#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthRenderData.h"

#include <array>
#include <cstdint>

namespace SITD::Engine
{
  struct DecalEnemyGpuData
  {
    // Relative to camera world position for full float32 precision anywhere in Skyrim.
    float relPosX{0.0f};
    float relPosY{0.0f};
    float relPosZ{0.0f};
    float visualRadius{0.0f};

    float coneProgress{0.0f};
    float coneYawRad{0.0f};
    float coneHalfAngleRad{0.384f};
    float flags{0.0f};  // bit0=hasLOS, bit1=isHighAlert, bit2=isHighLevel, bit3=isReflexSpotter

    float facingYawRad{0.0f};
    float visualAlphaScale{1.0f};
    float overlookDrop{0.0f};
    float pad2{0.0f};
  };
  static_assert(sizeof(DecalEnemyGpuData) == 48);

  struct D3D11DecalFrameData
  {
    static constexpr std::uint32_t kMaxEnemies    = 32u;
    static constexpr std::uint32_t kMaxMistClouds = 4u;

    bool                                       valid{false};
    float                                      invViewProjCamRel[4][4]{};
    float                                      dynResScaleX{1.0f};
    float                                      dynResScaleY{1.0f};
    float                                      timeSeconds{0.0f};
    std::uint32_t                              enemyCount{0};
    float                                      playerRelPosX{0.0f};
    float                                      playerRelPosY{0.0f};
    float                                      playerRelPosZ{0.0f};
    Domain::Vec3                               playerWorldPos{};
    float                                      shadowFade{0.0f};
    float                                      shadowWorldDesaturation{0.0f};
    float                                      shadowWorldDarken{0.0f};
    float                                      circleLightIntensity{0.50f};
    float                                      vignetteStrength{0.0f};
    float                                      maxThreatProgress{0.0f};
    float                                      visionMainHalfRad{0.785398f};   // 45 deg (90 deg full main cone)
    float                                      visionTotalHalfRad{1.308997f};  // 75 deg (+30 deg peripheral each side)
    float                                      visionPeripheralRadiusMult{1.0f};
    bool                                       visionConeOnly{true};
    float                                      verticalUpRatio{0.35f};
    float                                      verticalDownRatio{0.35f};
    bool                                       enableHighGroundVision{true};
    float                                      highGroundRangePerDrop{0.85f};
    float                                      highGroundMaxRangeMult{1.85f};
    float                                      highGroundDeadZoneSlope{0.55f};
    float                                      darkMistCloseVisionRadius{155.0f};
    std::array<float, 4>                       shadowWorldTintRGBA{0.68f, 0.82f, 1.00f, 0.65f};
    std::array<float, 4>                       circleColorRGBA{0.94f, 0.97f, 1.0f, 0.68f};
    std::array<float, 4>                       highAlertCircleColorRGBA{1.0f, 0.58f, 0.18f, 0.68f};
    std::array<float, 4>                       coneColorRGBA{0.58f, 0.05f, 0.05f, 0.62f};
    std::array<DecalEnemyGpuData, kMaxEnemies> enemies{};
    std::array<Domain::Vec3, kMaxEnemies>      enemyWorldPos{};
    std::uint32_t                              mistCount{0u};
    std::array<Domain::Vec3, kMaxMistClouds>   mistWorldPos{};
    std::array<float, kMaxMistClouds>          mistRelX{};
    std::array<float, kMaxMistClouds>          mistRelY{};
    std::array<float, kMaxMistClouds>          mistRelZ{};
    std::array<float, kMaxMistClouds>          mistRadius{};
    std::array<float, kMaxMistClouds>          mistFade{};
    bool                                       skipAnalyticMist{false};
    bool                                       reflexActive{false};
    float                                      reflexFrac{0.0f};
  };

  // Native Direct3D 11 single-pass post-process & ground lighting renderer:
  //   - Copies current backbuffer RTV into an internal SRV so true desaturation (Splinter Cell style),
  //     cool shadow grading, photographic radial edge vignette (TLOU/AC style), and physical multiplicative
  //     ground illumination inside enemy detection circles execute in one crisp fullscreen pass.
  //   - Excludes player body, 1st-person viewmodel, enemy bodies (wolves/NPCs), and vertical surfaces.
  class D3D11DecalPass
  {
  public:
    D3D11DecalPass() = default;
    ~D3D11DecalPass();

    D3D11DecalPass(const D3D11DecalPass&)            = delete;
    D3D11DecalPass& operator=(const D3D11DecalPass&) = delete;

    // Compiles embedded HLSL shaders and creates D3D11 states on Skyrim's active device.
    bool Initialize();
    void Shutdown();

    [[nodiscard]] bool IsReady() const noexcept { return ready_; }

    // Builds camera-relative double-precision inverse view-projection matrix on the game main thread.
    [[nodiscard]] static bool BuildCameraRelativeInvViewProj(
      const float         worldToCam[4][4],
      const Domain::Vec3& camPos,
      float               outInvViewProj[4][4]) noexcept;

    // Executes the fullscreen stealth vision + ground lighting pass on the render thread.
    // When targetSceneFramebuffer is true (Pre-UI 3D hook), targets kFRAMEBUFFER.RTV directly
    // before UI buffer redirection (Community Shaders FrameGen / HDRDisplay).
    // Fully saves and restores all modified D3D11 pipeline state.
    void Render(
      const D3D11DecalFrameData& frame,
      float                      viewportX,
      float                      viewportY,
      float                      viewportW,
      float                      viewportH,
      bool                       targetSceneFramebuffer = false);

  private:
    struct Impl;
    Impl* impl_{nullptr};
    bool  ready_{false};
    bool  initAttempted_{false};
  };
}  // namespace SITD::Engine
