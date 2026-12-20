#pragma once

#include "engine/IOpenStealthRenderer.h"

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
      float                                 dt) override;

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
      float                     coneProgress{0.0f};
      float                     coneYawRad{0.0f};
      float                     coneHalfAngleDeg{22.0f};
      bool                      hasLOS{false};
      bool                      isHighAlert{false};
      bool                      isHighLevel{false};
      std::vector<Domain::Vec3> ringPoints{};
      std::vector<Domain::Vec3> coneArcPoints{};
    };

    struct RenderSnapshot
    {
      bool                             hasFrame{false};
      bool                             isActive{false};
      bool                             isUnlimited{false};
      float                            remainingDuration{0.0f};
      float                            maxDuration{0.0f};
      float                            remainingCooldown{0.0f};
      float                            maxCooldown{0.0f};
      float                            maxThreatProgress{0.0f};
      Domain::OpenStealthConfig        config{};
      CameraSnapshot                   camera{};
      std::vector<PreparedEnemyVisual> enemies{};
    };

    static void OnHudRenderThunk();
    void        RenderHud();

    float SampleGroundHeight(RE::bhkWorld* world, float x, float y, float baseZ) const;
    float InterpolateSampledZ(const std::vector<float>& sampleZ, float baseZ, float angleFraction) const noexcept;

    static constexpr float         kGroundRefreshIntervalSec  = 0.15f;
    static constexpr float         kGroundMoveThresholdSq     = 20.0f * 20.0f;
    static constexpr float         kGroundLift                = 4.0f;
    static constexpr std::uint32_t kMaxGroundRaycastsPerFrame = 48u;
    static constexpr std::uint32_t kConeWedgeSteps            = 10u;

    std::int64_t                                        hudHandle_{-1};
    bool                                                initialized_{false};
    std::unordered_map<std::uint32_t, GroundCacheEntry> groundCache_{};

    std::mutex     snapshotMutex_{};
    RenderSnapshot snapshot_{};
  };
}  // namespace SITD::Engine
