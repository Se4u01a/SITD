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
    float flags{0.0f};  // bit0=hasLOS, bit1=isHighAlert, bit2=isHighLevel
  };
  static_assert(sizeof(DecalEnemyGpuData) == 32);

  struct D3D11DecalFrameData
  {
    static constexpr std::uint32_t kMaxEnemies = 32u;

    bool                                       valid{false};
    float                                      invViewProjCamRel[4][4]{};
    float                                      dynResScaleX{1.0f};
    float                                      dynResScaleY{1.0f};
    float                                      timeSeconds{0.0f};
    std::uint32_t                              enemyCount{0};
    float                                      shadowWorldDarken{0.0f};
    float                                      shadowFade{0.0f};
    float                                      circleLightIntensity{0.22f};
    std::array<float, 4>                       shadowWorldTintRGBA{0.02f, 0.03f, 0.08f, 1.0f};
    std::array<float, 4>                       circleColorRGBA{0.85f, 0.92f, 1.0f, 0.45f};
    std::array<float, 4>                       highAlertCircleColorRGBA{1.0f, 0.58f, 0.18f, 0.68f};
    std::array<float, 4>                       coneColorRGBA{0.58f, 0.05f, 0.05f, 0.62f};
    std::array<DecalEnemyGpuData, kMaxEnemies> enemies{};
  };

  // Native Direct3D 11 screen-space depth renderer:
  //   Pass 1 (Alpha Blend): Shadow Realm world darkening with carved-out ground light pools & dark crimson alert cones.
  //   Pass 2 (Additive Blend): Soft ground-only illumination inside detection circles (excludes actor bodies & walls).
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

    // Executes the fullscreen Shadow World + ground lighting passes on the render thread.
    // Fully saves and restores all modified D3D11 pipeline state.
    void Render(const D3D11DecalFrameData& frame, float viewportX, float viewportY, float viewportW, float viewportH);

  private:
    struct Impl;
    Impl* impl_{nullptr};
    bool  ready_{false};
    bool  initAttempted_{false};
  };
}  // namespace SITD::Engine
