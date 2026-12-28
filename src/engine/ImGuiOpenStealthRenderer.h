#pragma once

#include "engine/D3D11DecalPass.h"
#include "engine/IOpenStealthRenderer.h"
#include "engine/SMFBridge.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace SITD::Engine
{
  class ImGuiOpenStealthRenderer final : public IOpenStealthRenderer
  {
  public:
    ImGuiOpenStealthRenderer() = default;
    ~ImGuiOpenStealthRenderer() override;

    bool Initialize() override;
    void Shutdown() override;

    void UpdateFrame(
      const Domain::OpenStealthRenderFrame& frame,
      const Domain::OpenStealthConfig&      config,
      RE::PlayerCharacter*                  player,
      float                                 dt,
      float                                 realDt = -1.0f) override;

    void Reset() override;

  private:
    struct GroundCacheEntry
    {
      Domain::Vec3       lastPos{};
      float              lastRadius{0.0f};
      float              age{0.0f};
      bool               seen{false};
      std::vector<float> sampleZ{};
    };

    struct CameraSnapshot
    {
      bool              valid{false};
      float             worldToCam[4][4]{};
      RE::NiRect<float> port{0.0f, 1.0f, 1.0f, 0.0f};
      float             nearPlane{5.0f};
    };

    struct PreparedEnemyVisual
    {
      Domain::Vec3              center{};
      float                     visualRadius{0.0f};
      float                     facingYawRad{0.0f};
      float                     coneProgress{0.0f};
      float                     coneYawRad{0.0f};
      float                     coneHalfAngleDeg{22.0f};
      bool                      hasLOS{false};
      bool                      isHighAlert{false};
      bool                      isHighLevel{false};
      float                     visualAlphaScale{1.0f};
      bool                      hasGazeIndicator{false};
      Domain::Vec3              gazeStart{};
      Domain::Vec3              gazeTip{};
      Domain::Vec3              chevLeft{};
      Domain::Vec3              chevRight{};
      std::vector<Domain::Vec3> mainArcPoints{};
      std::vector<Domain::Vec3> leftPeriphArcPoints{};
      std::vector<Domain::Vec3> rightPeriphArcPoints{};
      std::vector<Domain::Vec3> backArcPoints{};
      std::vector<Domain::Vec3> coneArcPoints{};
    };

    struct RenderSnapshot
    {
      bool                             hasFrame{false};
      bool                             suppressHud{false};
      bool                             isActive{false};
      bool                             isUnlimited{false};
      float                            remainingDuration{0.0f};
      float                            maxDuration{0.0f};
      float                            remainingCooldown{0.0f};
      float                            maxCooldown{0.0f};
      float                            maxThreatProgress{0.0f};
      float                            shadowFade{0.0f};
      float                            shadowWidgetAlpha{0.0f};
      float                            detectionEyeAlpha{0.0f};
      float                            timeSeconds{0.0f};
      Domain::AmbushTargetMarker                    ambushMarker{};
      Domain::ShadowPointsState                     shadowPoints{};
      Domain::DetectionEyeSnapshot                  detectionEye{};
      Domain::NightBladeState                       nightBlade{};
      std::vector<Domain::NightBladeSlashVisual>    nightBladeSlashes{};
      Domain::OpenStealthConfig               config{};
      CameraSnapshot                          camera{};
      D3D11DecalFrameData                     d3d11Frame{};
      bool                                    useD3D11{false};
      bool                                    volumetricMistActive{false};
      std::vector<PreparedEnemyVisual>         enemies{};
      std::vector<Domain::TurnSlowMarkVisual>  markedEnemies{};
      std::vector<Domain::DarkMistCloudVisual> darkMistClouds{};
      float                                    darkMistHoldProgress{0.0f};
      float                                    shroudCancelHoldProgress{0.0f};
      float                                    darkMistCastCooldownRemaining{0.0f};
      float                                    darkMistCastCooldownMax{0.0f};
      bool                                     reflexActive{false};
      float                                    reflexRemaining{0.0f};
      float                                    reflexMaxDuration{0.0f};
      Domain::Vec3                             reflexSpotterWorldPos{};
    };

    static void OnHudRenderThunk();
    static void OnPreUIDrawThunk(void* a_ui);
    static void OnD3D11CallbackThunk(const SMF::ImDrawList* list, const void* cmd);
    void        RenderHud();
    void        RenderPreUI();
    void        RenderD3D11Callback();
    bool        InstallPreUIHook();

    float SampleGroundHeight(RE::bhkWorld* world, float x, float y, float baseZ) const;
    float InterpolateSampledZ(const std::vector<float>& sampleZ, float baseZ, float angleFraction) const noexcept;

    static constexpr float         kGroundRefreshIntervalSec  = 0.15f;
    static constexpr float         kGroundMoveThresholdSq     = 20.0f * 20.0f;
    static constexpr float         kGroundLift                = 4.0f;
    static constexpr std::uint32_t kMaxGroundRaycastsPerFrame = 48u;
    static constexpr std::uint32_t kConeWedgeSteps            = 10u;

    std::int64_t                                        hudHandle_{-1};
    bool                                                initialized_{false};
    bool                                                preUiHookActive_{false};
    float                                               elapsedTime_{0.0f};
    float                                               shadowFade_{0.0f};
    float                                               shadowWidgetAlpha_{0.0f};
    float                                               detectionEyeAlpha_{0.0f};
    D3D11DecalPass                                      d3d11Pass_{};
    std::unordered_map<std::uint32_t, GroundCacheEntry> groundCache_{};

    std::mutex     snapshotMutex_{};
    RenderSnapshot snapshot_{};

    // Render-thread-only staging data passed from RenderHud() into OnD3D11CallbackThunk().
    D3D11DecalFrameData pendingD3D11Frame_{};
    SMF::ImVec2         pendingViewportPos_{};
    SMF::ImVec2         pendingViewportSize_{};
  };
}  // namespace SITD::Engine
