#include "PCH.h"
#include "engine/ImGuiOpenStealthRenderer.h"

#include "engine/HavokRayQueries.h"
#include "engine/SMFBridge.h"
#include "engine/VolumetricMistPass.h"
#include "engine/WidgetIconAtlas.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>

namespace SITD::Engine
{
  namespace
  {
    std::atomic<ImGuiOpenStealthRenderer*> g_activeRenderer{nullptr};

    using DrawUIFn = void (*)(void*);
    REL::Relocation<DrawUIFn> g_origDrawUI{};
    bool                      g_preUiHookInstalled{false};

    constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;
    constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;

    float ComputeClipW(const float m[4][4], const Domain::Vec3& p) noexcept
    {
      return m[3][0] * p.x + m[3][1] * p.y + m[3][2] * p.z + m[3][3];
    }

    bool ProjectClippedPoint(
      const float              m[4][4],
      const RE::NiRect<float>& port,
      const SMF::ImVec2&       vpPos,
      const SMF::ImVec2&       vpSize,
      const Domain::Vec3&      p,
      SMF::ImVec2&             outScreen) noexcept
    {
      float xOut = 0.0f;
      float yOut = 0.0f;
      float zOut = 0.0f;
      const RE::NiPoint3 pt{p.x, p.y, p.z};
      if (!RE::NiCamera::WorldPtToScreenPt3(m, port, pt, xOut, yOut, zOut, 1e-5f)) {
        return false;
      }
      if (!std::isfinite(xOut) || !std::isfinite(yOut)) {
        return false;
      }
      outScreen.x = vpPos.x + xOut * vpSize.x;
      outScreen.y = vpPos.y + (1.0f - yOut) * vpSize.y;
      return true;
    }

    void DrawClippedTriangle3D(
      const SMF::Api&          api,
      SMF::ImDrawList*         drawList,
      const float              m[4][4],
      const RE::NiRect<float>& port,
      float                    minW,
      const SMF::ImVec2&       vpPos,
      const SMF::ImVec2&       vpSize,
      const Domain::Vec3&      p0,
      const Domain::Vec3&      p1,
      const Domain::Vec3&      p2,
      SMF::ImU32               color)
    {
      // Sutherland-Hodgman clipping against near plane w >= minW (produces 0, 3, or 4 vertices).
      const std::array<Domain::Vec3, 3> input{p0, p1, p2};
      std::array<Domain::Vec3, 4>       clipped{};
      std::size_t                       outCount = 0;

      Domain::Vec3 prev   = input[2];
      float        prevW  = ComputeClipW(m, prev);
      bool         prevIn = (prevW >= minW);

      for (std::size_t i = 0; i < 3; ++i) {
        const Domain::Vec3 curr   = input[i];
        const float        currW  = ComputeClipW(m, curr);
        const bool         currIn = (currW >= minW);

        if (currIn != prevIn) {
          const float denom = currW - prevW;
          if (std::fabs(denom) >= 1e-6f && outCount < 4) {
            const float t = (minW - prevW) / denom;
            clipped[outCount++] = Domain::Vec3{
              prev.x + (curr.x - prev.x) * t,
              prev.y + (curr.y - prev.y) * t,
              prev.z + (curr.z - prev.z) * t,
            };
          }
        }
        if (currIn && outCount < 4) {
          clipped[outCount++] = curr;
        }

        prev   = curr;
        prevW  = currW;
        prevIn = currIn;
      }

      if (outCount < 3) {
        return;
      }

      std::array<SMF::ImVec2, 4> screen{};
      for (std::size_t i = 0; i < outCount; ++i) {
        if (!ProjectClippedPoint(m, port, vpPos, vpSize, clipped[i], screen[i])) {
          return;
        }
      }

      api.addTriangleFilled(drawList, screen[0], screen[1], screen[2], color);
      if (outCount == 4) {
        api.addTriangleFilled(drawList, screen[0], screen[2], screen[3], color);
      }
    }

    float ComputeEnemyVisualAlpha(
      const Domain::EnemyRenderTrack&       enemy,
      const Domain::OpenStealthRenderFrame& frame,
      const Domain::OpenStealthConfig&      config) noexcept
    {
      const bool isCrosshair = frame.ambushMarker.valid && (frame.ambushMarker.actorFormId == enemy.actorFormId);
      if (enemy.isHostileOrInCombat || enemy.isInCombat || enemy.isHighAlert || enemy.coneProgress > 0.01f || isCrosshair) {
        return 1.0f;
      }
      return std::clamp(config.neutralNpcConeAlpha, 0.0f, 1.0f);
    }

    void DrawShardFilled(
      const SMF::Api&  api,
      SMF::ImDrawList* dl,
      float            px,
      float            py,
      float            hw,
      float            hh,
      float            frac,
      SMF::ImU32       col)
    {
      const float f = std::clamp(frac, 0.0f, 1.0f);
      if (f <= 0.005f) {
        return;
      }
      const SMF::ImVec2 B{px, py + hh};
      const SMF::ImVec2 R{px + hw, py};
      const SMF::ImVec2 T{px, py - hh};
      const SMF::ImVec2 L{px - hw, py};

      if (f >= 0.999f) {
        api.addTriangleFilled(dl, B, L, T, col);
        api.addTriangleFilled(dl, B, T, R, col);
      } else if (f <= 0.5f) {
        const float       t  = f * 2.0f;
        const float       yF = py + hh * (1.0f - t);
        const SMF::ImVec2 LP{px - hw * t, yF};
        const SMF::ImVec2 RP{px + hw * t, yF};
        api.addTriangleFilled(dl, B, LP, RP, col);
      } else {
        const float       t  = (1.0f - f) * 2.0f;
        const float       yF = py - hh * (1.0f - t);
        const SMF::ImVec2 LP{px - hw * t, yF};
        const SMF::ImVec2 RP{px + hw * t, yF};
        api.addTriangleFilled(dl, B, L, LP, col);
        api.addTriangleFilled(dl, B, LP, RP, col);
        api.addTriangleFilled(dl, B, RP, R, col);
      }
    }

    void DrawClippedSegment3D(
      const SMF::Api&          api,
      SMF::ImDrawList*         drawList,
      const float              m[4][4],
      const RE::NiRect<float>& port,
      float                    minW,
      const SMF::ImVec2&       vpPos,
      const SMF::ImVec2&       vpSize,
      const Domain::Vec3&      p0,
      const Domain::Vec3&      p1,
      SMF::ImU32               color,
      float                    thickness)
    {
      Domain::Vec3 a   = p0;
      Domain::Vec3 b   = p1;
      float        wa  = ComputeClipW(m, a);
      float        wb  = ComputeClipW(m, b);
      const bool   inA = (wa >= minW);
      const bool   inB = (wb >= minW);
      if (!inA && !inB) {
        return;
      }
      if (inA != inB) {
        const float denom = wb - wa;
        if (std::fabs(denom) < 1e-6f) {
          return;
        }
        const float        t = (minW - wa) / denom;
        const Domain::Vec3 clipped{
          a.x + (b.x - a.x) * t,
          a.y + (b.y - a.y) * t,
          a.z + (b.z - a.z) * t,
        };
        if (!inA) {
          a = clipped;
        } else {
          b = clipped;
        }
      }
      SMF::ImVec2 sa{};
      SMF::ImVec2 sb{};
      if (ProjectClippedPoint(m, port, vpPos, vpSize, a, sa) && ProjectClippedPoint(m, port, vpPos, vpSize, b, sb)) {
        api.addLine(drawList, sa, sb, color, thickness);
      }
    }

    SMF::ImVec2 MeasureText(const SMF::Api& api, const char* text) noexcept
    {
      if (!text || text[0] == '\0') {
        return SMF::ImVec2{0.0f, 0.0f};
      }
      if (api.calcTextSize) {
        SMF::ImVec2 sz{};
        api.calcTextSize(&sz, text, nullptr, false, -1.0f);
        if (std::isfinite(sz.x) && std::isfinite(sz.y) && sz.y > 0.0f) {
          return sz;
        }
      }
      const float fontSize = (api.getFontSize && api.getFontSize() > 1.0f) ? api.getFontSize() : 14.0f;
      return SMF::ImVec2{static_cast<float>(std::strlen(text)) * fontSize * 0.52f, fontSize};
    }

    void DrawCenteredText(
      const SMF::Api&  api,
      SMF::ImDrawList* dl,
      float            centerX,
      float            topY,
      SMF::ImU32       shadowCol,
      SMF::ImU32       textCol,
      const char*      text)
    {
      if (!text || text[0] == '\0') {
        return;
      }
      const SMF::ImVec2 sz = MeasureText(api, text);
      const SMF::ImVec2 pos{std::floor(centerX - sz.x * 0.5f), std::floor(topY)};
      api.addText(dl, {pos.x + 1.0f, pos.y + 1.0f}, shadowCol, text, nullptr);
      api.addText(dl, pos, textCol, text, nullptr);
    }

    void DrawCenteredIcon(
      const SMF::Api&  api,
      SMF::ImDrawList* dl,
      void*            texId,
      float            cx,
      float            cy,
      float            halfW,
      float            halfH,
      SMF::ImU32       tintCol,
      bool             applyTint,
      float            alpha,
      SMF::ImVec2      uvMin = {0.0f, 0.0f},
      SMF::ImVec2      uvMax = {1.0f, 1.0f})
    {
      if (!api.addImage || !texId) {
        return;
      }
      const SMF::ImVec2 pMin{cx - halfW, cy - halfH};
      const SMF::ImVec2 pMax{cx + halfW, cy + halfH};
      const SMF::ImU32  shadowCol = SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.55f * std::clamp(alpha, 0.0f, 1.0f));
      api.addImage(dl, texId, {pMin.x + 1.5f, pMin.y + 1.5f}, {pMax.x + 1.5f, pMax.y + 1.5f}, uvMin, uvMax, shadowCol);
      const SMF::ImU32 finalCol = applyTint ? tintCol : SMF::PackRGBA(1.0f, 1.0f, 1.0f, alpha);
      api.addImage(dl, texId, pMin, pMax, uvMin, uvMax, finalCol);
    }

    void DrawInfinitySymbol(
      const SMF::Api&  api,
      SMF::ImDrawList* dl,
      float            cx,
      float            cy,
      float            halfW,
      float            halfH,
      SMF::ImU32       col,
      float            thickness)
    {
      constexpr int                         kSegs = 28;
      std::array<SMF::ImVec2, kSegs + 1>    pts{};
      const float                           yScale = halfH * 2.828f;
      for (int s = 0; s <= kSegs; ++s) {
        const float t     = kTwoPi * (static_cast<float>(s) / static_cast<float>(kSegs));
        const float sinT  = std::sin(t);
        const float cosT  = std::cos(t);
        const float denom = 1.0f + sinT * sinT;
        pts[static_cast<std::size_t>(s)] = SMF::ImVec2{cx + halfW * cosT / denom, cy + yScale * sinT * cosT / denom};
      }
      api.addPolyline(dl, pts.data(), kSegs + 1, SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.85f), SMF::kDrawFlagsNone, thickness + 2.2f);
      api.addPolyline(dl, pts.data(), kSegs + 1, col, SMF::kDrawFlagsNone, thickness);
    }

    bool ShouldSuppressHud()
    {
      auto* ui = RE::UI::GetSingleton();
      if (!ui) return true;
      if (ui->IsMenuOpen(RE::MainMenu::MENU_NAME) || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) ||
          ui->IsMenuOpen(RE::MapMenu::MENU_NAME) || ui->IsMenuOpen(RE::JournalMenu::MENU_NAME) ||
          ui->IsMenuOpen(RE::BookMenu::MENU_NAME) || ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) ||
          ui->IsMenuOpen(RE::MagicMenu::MENU_NAME) || ui->IsMenuOpen(RE::StatsMenu::MENU_NAME)) {
        return true;
      }
      return false;
    }
  }  // namespace

  ImGuiOpenStealthRenderer::~ImGuiOpenStealthRenderer()
  {
    Shutdown();
  }

  bool ImGuiOpenStealthRenderer::Initialize()
  {
    if (initialized_) {
      return true;
    }
    if (!SMF::Initialize()) {
      return false;
    }

    const auto& api = SMF::GetApi();
    if (!api.available || !api.registerHudElement) {
      return false;
    }

    // Initialize D3D11 pass and publish active pointer BEFORE installing render hooks / HUD callback.
    (void)d3d11Pass_.Initialize();
    g_activeRenderer.store(this, std::memory_order_release);
    if (d3d11Pass_.IsReady()) {
      preUiHookActive_ = InstallPreUIHook();
    }
    hudHandle_   = api.registerHudElement(&ImGuiOpenStealthRenderer::OnHudRenderThunk);
    initialized_ = (hudHandle_ >= 0);
    if (initialized_) {
      logger::info(
        "Registered ImGuiOpenStealthRenderer HUD element (handle={}, d3d11Decals={}, preUiHook={})",
        hudHandle_,
        d3d11Pass_.IsReady(),
        preUiHookActive_);
    } else {
      g_activeRenderer.store(nullptr, std::memory_order_release);
      d3d11Pass_.Shutdown();
      logger::warn("SKSEMenuFramework::RegisterHudElement returned invalid handle {}", hudHandle_);
    }
    return initialized_;
  }

  void ImGuiOpenStealthRenderer::Shutdown()
  {
    if (!initialized_) {
      return;
    }
    const auto& api = SMF::GetApi();
    if (api.available && api.unregisterHudElement && hudHandle_ >= 0) {
      api.unregisterHudElement(static_cast<std::uint64_t>(hudHandle_));
    }
    d3d11Pass_.Shutdown();
    WidgetIconAtlas::GetSingleton().Shutdown();
    hudHandle_   = -1;
    initialized_ = false;
    ImGuiOpenStealthRenderer* expected = this;
    (void)g_activeRenderer.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);
    Reset();
  }

  void ImGuiOpenStealthRenderer::Reset()
  {
    groundCache_.clear();
    shadowFade_        = 0.0f;
    shadowWidgetAlpha_ = 0.0f;
    detectionEyeAlpha_ = 0.0f;
    std::scoped_lock lock(snapshotMutex_);
    snapshot_ = {};
  }

  float ImGuiOpenStealthRenderer::SampleGroundHeight(RE::bhkWorld* world, float x, float y, float baseZ) const
  {
    float hitZ = baseZ;
    if (!HavokRayQueries::SampleGroundZ(world, x, y, baseZ, 55.0f, 75.0f, 1000.0f, hitZ)) {
      return baseZ;
    }
    return std::clamp(hitZ, baseZ - 65.0f, baseZ + 50.0f);
  }

  float ImGuiOpenStealthRenderer::InterpolateSampledZ(
    const std::vector<float>& sampleZ,
    float                     baseZ,
    float                     angleFraction) const noexcept
  {
    if (sampleZ.empty()) {
      return baseZ + kGroundLift;
    }
    const std::size_t n = sampleZ.size();
    if (n == 1) {
      return sampleZ[0] + kGroundLift;
    }

    float wrapped = std::fmod(angleFraction, 1.0f);
    if (wrapped < 0.0f) {
      wrapped += 1.0f;
    }

    const float       scaled = wrapped * static_cast<float>(n);
    const std::size_t idx0   = static_cast<std::size_t>(scaled) % n;
    const std::size_t idx1   = (idx0 + 1) % n;
    const float       t      = scaled - std::floor(scaled);
    // Smooth cosine interpolation eliminates piecewise-linear kinks between terrain samples.
    const float       smooth = 0.5f - 0.5f * std::cos(t * std::numbers::pi_v<float>);
    const float       z      = sampleZ[idx0] + (sampleZ[idx1] - sampleZ[idx0]) * smooth;
    return z + kGroundLift;
  }

  void ImGuiOpenStealthRenderer::UpdateFrame(
    const Domain::OpenStealthRenderFrame& frame,
    const Domain::OpenStealthConfig&      config,
    RE::PlayerCharacter*                  player,
    float                                 dt,
    float                                 realDt)
  {
    if (!initialized_) {
      return;
    }

    const float safeDt     = (std::isfinite(dt) && dt > 0.0f) ? dt : 0.0f;
    const float safeRealDt = (std::isfinite(realDt) && realDt > 0.0f) ? realDt : safeDt;
    if (config.enableRenderer && frame.isActive) {
      shadowFade_ = std::min(1.0f, shadowFade_ + safeDt / 0.25f);
    } else {
      shadowFade_ = std::max(0.0f, shadowFade_ - safeDt / 0.20f);
    }

    const bool spEnabled = config.enableRenderer && config.enableShadowPointsWidget && frame.shadowPoints.enabled;
    const bool hasFlash =
      frame.shadowPoints.gainFlash > 0.01f || frame.shadowPoints.spendFlash > 0.01f ||
      frame.shadowPoints.insufficientFlash > 0.01f;
    const bool isRegen  = frame.shadowPoints.isRegenerating;
    const bool hasCd       = frame.remainingCooldown > 0.01f;
    const bool hasFree     = frame.shadowPoints.freeShroudReady;
    const bool holdingMist = frame.darkMistHoldProgress > 0.005f;
    const bool wantWidget =
      spEnabled &&
      (!config.shadowWidgetAutoHide || frame.isActive || frame.shadowPoints.isInCombat || isRegen || hasCd || hasFlash || hasFree || holdingMist);
    if (wantWidget) {
      shadowWidgetAlpha_ = std::min(1.0f, shadowWidgetAlpha_ + safeDt / 0.18f);
    } else {
      shadowWidgetAlpha_ = std::max(0.0f, shadowWidgetAlpha_ - safeDt / 0.45f);
    }

    const bool eyeEnabled = config.enableRenderer && config.enableDetectionEyeWidget;
    const bool wantEye    = eyeEnabled &&
                         (!config.detectionEyeAutoHide || frame.isActive ||
                          frame.detectionEye.state != Domain::DetectionEyeState::Hidden ||
                          frame.detectionEye.blockedFlash > 0.01f);
    if (wantEye) {
      detectionEyeAlpha_ = std::min(1.0f, detectionEyeAlpha_ + safeDt / 0.14f);
    } else {
      detectionEyeAlpha_ = std::max(0.0f, detectionEyeAlpha_ - safeDt / 0.35f);
    }

    RenderSnapshot next{};
    next.hasFrame          = true;
    next.suppressHud       = ShouldSuppressHud();
    next.isActive          = frame.isActive;
    next.isUnlimited       = frame.isUnlimited;
    next.remainingDuration = frame.remainingDuration;
    next.maxDuration       = frame.maxDuration;
    next.remainingCooldown = frame.remainingCooldown;
    next.maxCooldown       = frame.maxCooldown;
    next.maxThreatProgress = frame.maxThreatProgress;
    next.shadowFade        = shadowFade_;
    next.shadowWidgetAlpha = shadowWidgetAlpha_;
    next.detectionEyeAlpha = detectionEyeAlpha_;
    next.timeSeconds       = elapsedTime_;
    next.ambushMarker          = frame.ambushMarker;
    next.shadowPoints          = frame.shadowPoints;
    next.detectionEye          = frame.detectionEye;
    next.markedEnemies         = frame.markedEnemies;
    next.darkMistClouds        = frame.darkMistClouds;
    next.darkMistHoldProgress          = frame.darkMistHoldProgress;
    next.shroudCancelHoldProgress      = frame.shroudCancelHoldProgress;
    next.darkMistCastCooldownRemaining = frame.darkMistCastCooldownRemaining;
    next.darkMistCastCooldownMax       = frame.darkMistCastCooldownMax;
    next.nightBlade            = frame.nightBlade;
    next.nightBladeSlashes     = frame.nightBladeSlashes;
    next.reflexActive          = frame.reflexActive;
    next.reflexRemaining       = frame.reflexRemaining;
    next.reflexMaxDuration     = frame.reflexMaxDuration;
    next.reflexSpotterWorldPos = frame.reflexSpotterWorldPos;
    next.config                = config;

    const bool hasVisibleMarks = config.enableMarkVisual && !frame.markedEnemies.empty();
    const bool hasMistOrReflex = !frame.darkMistClouds.empty() || frame.reflexActive || holdingMist;
    const bool hasAmbushMark   = config.enableAmbushMark && frame.ambushMarker.valid;
    const bool hasNightBlade   = frame.nightBlade.active || !frame.nightBladeSlashes.empty();
    const bool needsTime       = config.enableRenderer &&
                                 (frame.isActive || shadowFade_ > 0.002f || hasVisibleMarks || hasMistOrReflex ||
                                  hasAmbushMark || hasNightBlade || shadowWidgetAlpha_ > 0.005f || detectionEyeAlpha_ > 0.005f) &&
                                 player;
    if (needsTime) {
      elapsedTime_ += frame.reflexActive ? safeRealDt : safeDt;
      next.timeSeconds = elapsedTime_;
    }

    Domain::Vec3 camPos{};
    if (config.enableRenderer &&
        (frame.isActive || shadowFade_ > 0.002f || hasVisibleMarks || hasMistOrReflex || hasAmbushMark || hasNightBlade) &&
        player) {
      if (auto* cam = RE::Main::WorldRootCamera()) {
        std::memcpy(next.camera.worldToCam, cam->GetRuntimeData().worldToCam, sizeof(next.camera.worldToCam));
        next.camera.port      = cam->GetRuntimeData2().port;
        next.camera.nearPlane = std::max(2.0f, cam->GetNearPlane());
        next.camera.valid     = true;
        camPos                = Domain::Vec3{cam->world.translate.x, cam->world.translate.y, cam->world.translate.z};
      }
    }

    const bool volumetricMistActive     = config.darkMistVolumetric && VolumetricMistPass::GetSingleton().IsActive();
    next.volumetricMistActive           = volumetricMistActive;
    const bool needsAnalyticMistInDecal = !frame.darkMistClouds.empty() && !volumetricMistActive;
    const bool needsD3D11Decal = frame.isActive || shadowFade_ > 0.002f || frame.reflexActive || needsAnalyticMistInDecal;
    if (config.enableRenderer && needsD3D11Decal && player) {
      const bool wantD3D11 = (config.rendererMode != "imgui") && d3d11Pass_.IsReady() && next.camera.valid;
      if (wantD3D11) {
        if (D3D11DecalPass::BuildCameraRelativeInvViewProj(
              next.camera.worldToCam, camPos, next.d3d11Frame.invViewProjCamRel)) {
          const auto pPos                              = player->GetPosition();
          next.useD3D11                                = true;
          next.d3d11Frame.valid                        = true;
          next.d3d11Frame.timeSeconds                  = elapsedTime_;
          next.d3d11Frame.playerRelPosX                = pPos.x - camPos.x;
          next.d3d11Frame.playerRelPosY                = pPos.y - camPos.y;
          next.d3d11Frame.playerRelPosZ                = pPos.z - camPos.z;
          next.d3d11Frame.playerWorldPos               = Domain::Vec3{pPos.x, pPos.y, pPos.z};
          next.d3d11Frame.shadowFade                   = shadowFade_;
          next.d3d11Frame.shadowWorldDesaturation      = config.enableShadowWorld ? config.shadowWorldDesaturation : 0.0f;
          next.d3d11Frame.shadowWorldDarken            = config.enableShadowWorld ? config.shadowWorldDarken : 0.0f;
          next.d3d11Frame.circleLightIntensity         = config.circleLightIntensity;
          next.d3d11Frame.vignetteStrength             = config.enableVignette ? config.vignetteStrength : 0.0f;
          next.d3d11Frame.maxThreatProgress            = frame.maxThreatProgress;
          next.d3d11Frame.shadowWorldTintRGBA          = config.enableShadowWorld ? config.shadowWorldTintRGBA : std::array<float, 4>{1.0f, 1.0f, 1.0f, 0.0f};
          next.d3d11Frame.circleColorRGBA              = config.circleColorRGBA;
          next.d3d11Frame.highAlertCircleColorRGBA     = config.highAlertCircleColorRGBA;
          next.d3d11Frame.coneColorRGBA                = config.coneColorRGBA;

          float dynX = 1.0f;
          float dynY = 1.0f;
          if (const auto* bsState = RE::BSGraphics::State::GetSingleton()) {
            const auto& rd = bsState->GetRuntimeData();
            if (std::isfinite(rd.dynamicResolutionWidthRatio) && rd.dynamicResolutionWidthRatio > 0.1f &&
                rd.dynamicResolutionWidthRatio <= 1.0f) {
              dynX = rd.dynamicResolutionWidthRatio;
            }
            if (std::isfinite(rd.dynamicResolutionHeightRatio) && rd.dynamicResolutionHeightRatio > 0.1f &&
                rd.dynamicResolutionHeightRatio <= 1.0f) {
              dynY = rd.dynamicResolutionHeightRatio;
            }
          }
          const float mainHalfDeg  = std::clamp(config.mainVisionAngleDeg, 15.0f, 180.0f) * 0.5f;
          const float totalHalfDeg = std::min(180.0f, mainHalfDeg + std::max(0.0f, config.peripheralAngleDeg));
          next.d3d11Frame.visionMainHalfRad          = mainHalfDeg * kDegToRad;
          next.d3d11Frame.visionTotalHalfRad         = totalHalfDeg * kDegToRad;
          next.d3d11Frame.visionPeripheralRadiusMult = config.peripheralRadiusMult;
          next.d3d11Frame.visionConeOnly             = config.visionConeOnly;
          next.d3d11Frame.verticalUpRatio            = config.verticalUpRatio;
          next.d3d11Frame.verticalDownRatio          = config.verticalDownRatio;
          next.d3d11Frame.enableHighGroundVision     = config.enableHighGroundVision;
          next.d3d11Frame.highGroundRangePerDrop     = config.highGroundRangePerDrop;
          next.d3d11Frame.highGroundMaxRangeMult     = config.highGroundMaxRangeMult;
          next.d3d11Frame.highGroundDeadZoneSlope    = config.highGroundDeadZoneSlope;
          next.d3d11Frame.darkMistCloseVisionRadius  = config.darkMistCloseVisionRadius;
          next.d3d11Frame.dynResScaleX               = dynX;
          next.d3d11Frame.dynResScaleY               = dynY;

          std::uint32_t gpuIdx = 0u;
          for (const auto& enemy : frame.enemies) {
            if (gpuIdx >= D3D11DecalFrameData::kMaxEnemies) break;
            const float npcAlpha = ComputeEnemyVisualAlpha(enemy, frame, config);
            if (npcAlpha <= 0.005f) continue;

            std::uint32_t bits = 0u;
            if (enemy.hasLOS) bits |= 1u;
            if (enemy.isHighAlert) bits |= 2u;
            if (enemy.isHighLevel) bits |= 4u;
            if (enemy.isReflexSpotter) bits |= 8u;

            next.d3d11Frame.enemyWorldPos[gpuIdx] = enemy.position;
            next.d3d11Frame.enemies[gpuIdx++]     = DecalEnemyGpuData{
              .relPosX          = enemy.position.x - camPos.x,
              .relPosY          = enemy.position.y - camPos.y,
              .relPosZ          = enemy.position.z - camPos.z,
              .visualRadius     = enemy.visualRadius,
              .coneProgress     = enemy.coneProgress,
              .coneYawRad       = enemy.coneYawRad,
              .coneHalfAngleRad = enemy.coneHalfAngleDeg * kDegToRad,
              .flags            = static_cast<float>(bits),
              .facingYawRad     = enemy.facingYawRad,
              .visualAlphaScale = npcAlpha,
              .overlookDrop     = enemy.overlookDrop,
            };
          }
          next.d3d11Frame.enemyCount = gpuIdx;

          std::uint32_t mistIdx = 0u;
          for (const auto& cloud : frame.darkMistClouds) {
            if (mistIdx >= D3D11DecalFrameData::kMaxMistClouds) break;
            const float fadeIn  = std::clamp((cloud.maxDuration - cloud.remainingSeconds) / 0.25f, 0.0f, 1.0f);
            const float fadeOut = std::clamp(cloud.remainingSeconds / 0.65f, 0.0f, 1.0f);
            next.d3d11Frame.mistWorldPos[mistIdx] = cloud.center;
            next.d3d11Frame.mistRelX[mistIdx]     = cloud.center.x - camPos.x;
            next.d3d11Frame.mistRelY[mistIdx]     = cloud.center.y - camPos.y;
            next.d3d11Frame.mistRelZ[mistIdx]     = cloud.center.z - camPos.z;
            next.d3d11Frame.mistRadius[mistIdx]   = cloud.radius;
            const float tierAlpha = (cloud.tier == Domain::DarkMistTier::Weak) ? 0.75f : 1.0f;
            next.d3d11Frame.mistFade[mistIdx]     = std::min(fadeIn, fadeOut) * tierAlpha;
            ++mistIdx;
          }
          next.d3d11Frame.mistCount        = mistIdx;
          next.d3d11Frame.skipAnalyticMist = volumetricMistActive;
          next.d3d11Frame.reflexActive     = frame.reflexActive;
          next.d3d11Frame.reflexFrac =
            (frame.reflexActive && frame.reflexMaxDuration > 1e-3f)
              ? std::clamp(frame.reflexRemaining / frame.reflexMaxDuration, 0.0f, 1.0f)
              : 0.0f;
        }
      }

      if (next.useD3D11) {
        // Lightweight metadata only for 2D off-screen threat arcs (zero ground raycasts!).
        next.enemies.reserve(frame.enemies.size());
        for (const auto& enemy : frame.enemies) {
          PreparedEnemyVisual vis{};
          vis.center       = Domain::Vec3{enemy.position.x, enemy.position.y, enemy.position.z + kGroundLift};
          vis.coneProgress = enemy.coneProgress;
          next.enemies.push_back(std::move(vis));
        }
        groundCache_.clear();
      } else {
        for (auto& [id, entry] : groundCache_) {
          entry.age += safeDt;
          entry.seen = false;
        }

        auto*         parentCell    = player->GetParentCell();
        RE::bhkWorld* world         = parentCell ? parentCell->GetbhkWorld() : nullptr;
        const auto    sampleCount   = config.groundSamplePoints;
        const auto    circleSegs    = std::clamp(config.circleSegments, 16u, 96u);
        std::uint32_t raycastsSpent = 0u;

        next.enemies.reserve(frame.enemies.size());

        for (const auto& enemy : frame.enemies) {
          const float npcAlpha = ComputeEnemyVisualAlpha(enemy, frame, config);
          if (npcAlpha <= 0.005f) {
            continue;
          }
          auto [cacheIt, isNew] = groundCache_.try_emplace(enemy.actorFormId, GroundCacheEntry{});
          auto& entry           = cacheIt->second;
          entry.seen            = true;

          const float dx          = enemy.position.x - entry.lastPos.x;
          const float dy          = enemy.position.y - entry.lastPos.y;
          const float dz          = enemy.position.z - entry.lastPos.z;
          const bool  movedFar    = (dx * dx + dy * dy + dz * dz) > kGroundMoveThresholdSq;
          const bool  radiusDelta = std::fabs(enemy.visualRadius - entry.lastRadius) > 10.0f;
          const bool  sizeChanged = entry.sampleZ.size() != sampleCount;

          if (sampleCount == 0) {
            entry.sampleZ.clear();
          } else if (
            (isNew || entry.age >= kGroundRefreshIntervalSec || movedFar || radiusDelta || sizeChanged) &&
            (raycastsSpent + sampleCount <= kMaxGroundRaycastsPerFrame)) {
            entry.sampleZ.resize(sampleCount);
            for (std::uint32_t i = 0; i < sampleCount; ++i) {
              const float angle = kTwoPi * (static_cast<float>(i) / static_cast<float>(sampleCount));
              const float sx    = enemy.position.x + std::sin(angle) * enemy.visualRadius;
              const float sy    = enemy.position.y + std::cos(angle) * enemy.visualRadius;
              entry.sampleZ[i]  = SampleGroundHeight(world, sx, sy, enemy.position.z);
            }
            if (sampleCount >= 3) {
              std::vector<float> tmp(sampleCount);
              for (int pass = 0; pass < 3; ++pass) {
                for (std::uint32_t i = 0; i < sampleCount; ++i) {
                  const auto prevIdx = (i == 0) ? (sampleCount - 1) : (i - 1);
                  const auto nextIdx = (i + 1) % sampleCount;
                  tmp[i]             = 0.25f * entry.sampleZ[prevIdx] + 0.50f * entry.sampleZ[i] + 0.25f * entry.sampleZ[nextIdx];
                }
                entry.sampleZ.swap(tmp);
              }
            }
            raycastsSpent += sampleCount;
            entry.lastPos    = enemy.position;
            entry.lastRadius = enemy.visualRadius;
            entry.age        = 0.0f;
          }

          PreparedEnemyVisual vis{};
          vis.center           = Domain::Vec3{enemy.position.x, enemy.position.y, enemy.position.z + kGroundLift};
          vis.visualRadius     = enemy.visualRadius;
          vis.facingYawRad     = enemy.facingYawRad;
          vis.coneProgress     = enemy.coneProgress;
          vis.coneYawRad       = enemy.coneYawRad;
          vis.coneHalfAngleDeg = enemy.coneHalfAngleDeg;
          vis.hasLOS           = enemy.hasLOS;
          vis.isHighAlert      = enemy.isHighAlert;
          vis.isHighLevel      = enemy.isHighLevel;
          vis.visualAlphaScale = npcAlpha;

          auto buildArc = [&](float startYaw, float endYaw, float rad, std::uint32_t steps, std::vector<Domain::Vec3>& outPts) {
            if (endYaw - startYaw <= 1e-3f || steps == 0u) {
              return;
            }
            outPts.resize(steps + 1u);
            for (std::uint32_t i = 0; i <= steps; ++i) {
              const float t   = static_cast<float>(i) / static_cast<float>(steps);
              const float yaw = startYaw + (endYaw - startYaw) * t;
              const float px  = enemy.position.x + std::sin(yaw) * rad;
              const float py  = enemy.position.y + std::cos(yaw) * rad;
              const float pz  = InterpolateSampledZ(entry.sampleZ, enemy.position.z, yaw / kTwoPi);
              outPts[i]       = Domain::Vec3{px, py, pz};
            }
          };

          const float mainHalfRad  = std::clamp(config.mainVisionAngleDeg, 15.0f, 180.0f) * 0.5f * kDegToRad;
          const float totalHalfRad = std::min(std::numbers::pi_v<float>, mainHalfRad + std::max(0.0f, config.peripheralAngleDeg) * kDegToRad);
          const float periphRadius = enemy.visualRadius * config.peripheralRadiusMult;
          const auto  mainSteps    = std::max(6u, circleSegs / 3u);
          const auto  wingSteps    = std::max(4u, circleSegs / 6u);

          buildArc(enemy.facingYawRad - mainHalfRad, enemy.facingYawRad + mainHalfRad, enemy.visualRadius, mainSteps, vis.mainArcPoints);
          if (totalHalfRad > mainHalfRad + 1e-3f) {
            buildArc(enemy.facingYawRad - totalHalfRad, enemy.facingYawRad - mainHalfRad, periphRadius, wingSteps, vis.leftPeriphArcPoints);
            buildArc(enemy.facingYawRad + mainHalfRad, enemy.facingYawRad + totalHalfRad, periphRadius, wingSteps, vis.rightPeriphArcPoints);
          }
          if (!config.visionConeOnly && totalHalfRad < std::numbers::pi_v<float> - 1e-3f) {
            buildArc(
              enemy.facingYawRad + totalHalfRad,
              enemy.facingYawRad + kTwoPi - totalHalfRad,
              enemy.visualRadius,
              std::max(6u, circleSegs / 2u),
              vis.backArcPoints);
          }

          // Directional gaze sightline + forward chevron on ground plane.
          const float fx        = std::sin(enemy.facingYawRad);
          const float fy        = std::cos(enemy.facingYawRad);
          const float rx        = fy;
          const float ry        = -fx;
          const float tipDist   = std::clamp(enemy.visualRadius * 0.30f, 55.0f, 125.0f);
          const float startDist = 26.0f;
          const float chevHalfW = std::clamp(enemy.visualRadius * 0.09f, 18.0f, 32.0f);
          const float gazeZ     = vis.center.z + 1.5f;
          vis.hasGazeIndicator  = true;
          vis.gazeStart         = Domain::Vec3{enemy.position.x + fx * startDist, enemy.position.y + fy * startDist, gazeZ};
          vis.gazeTip           = Domain::Vec3{enemy.position.x + fx * tipDist, enemy.position.y + fy * tipDist, gazeZ};
          vis.chevLeft          = Domain::Vec3{
            vis.gazeTip.x - fx * chevHalfW - rx * chevHalfW, vis.gazeTip.y - fy * chevHalfW - ry * chevHalfW, gazeZ};
          vis.chevRight = Domain::Vec3{
            vis.gazeTip.x - fx * chevHalfW + rx * chevHalfW, vis.gazeTip.y - fy * chevHalfW + ry * chevHalfW, gazeZ};

          if (enemy.coneProgress > 0.01f) {
            const float coneLen = enemy.visualRadius * std::clamp(enemy.coneProgress, 0.0f, 1.0f);
            const float halfRad = enemy.coneHalfAngleDeg * kDegToRad;
            vis.coneArcPoints.resize(kConeWedgeSteps + 1);
            for (std::uint32_t i = 0; i <= kConeWedgeSteps; ++i) {
              const float t        = static_cast<float>(i) / static_cast<float>(kConeWedgeSteps);
              const float yaw      = enemy.coneYawRad - halfRad + (2.0f * halfRad * t);
              const float frac     = yaw / kTwoPi;
              const float px       = enemy.position.x + std::sin(yaw) * coneLen;
              const float py       = enemy.position.y + std::cos(yaw) * coneLen;
              const float rimZ     = InterpolateSampledZ(entry.sampleZ, enemy.position.z, frac);
              const float pz       = vis.center.z + (rimZ - vis.center.z) * std::clamp(enemy.coneProgress, 0.0f, 1.0f) + 1.0f;
              vis.coneArcPoints[i] = Domain::Vec3{px, py, pz};
            }
          }

          next.enemies.push_back(std::move(vis));
        }

        std::erase_if(groundCache_, [](const auto& pair) { return !pair.second.seen; });
      }
    } else if (!frame.isActive) {
      groundCache_.clear();
    }

    std::scoped_lock lock(snapshotMutex_);
    snapshot_ = std::move(next);
  }

  bool ImGuiOpenStealthRenderer::InstallPreUIHook()
  {
    if (g_preUiHookInstalled) {
      return true;
    }
    if (!REL::Module::IsSE()) {
      logger::warn("Pre-UI D3D11 hook skipped on non-SE runtime; using SMF callback fallback");
      return false;
    }

    // Skyrim SE 1.5.97 Main::Draw (SE ID 35556) + 0x3AB calls MenuManager::DrawInterfaceStart (SE ID 79947).
    // Runs after Upscaling::Upscale/UpscaleDepth and Effects11 (enbeffect.fx), strictly before
    // Community Shaders' SetUIBuffer redirects kFRAMEBUFFER to the transparent FrameGen uiBuffer.
    const std::uintptr_t site = REL::ID(35556).address() + 0x3AB;
    if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8) {
      logger::warn(
        "Pre-UI D3D11 hook skipped: expected 0xE8 at {:X}, got {:02X}; using SMF callback fallback",
        site,
        *reinterpret_cast<const std::uint8_t*>(site));
      return false;
    }

    g_origDrawUI         = SKSE::GetTrampoline().write_call<5>(site, &ImGuiOpenStealthRenderer::OnPreUIDrawThunk);
    g_preUiHookInstalled = true;
    logger::info("Installed Pre-UI D3D11 hook at {:X} (Main::Draw -> DrawInterfaceStart)", site);
    return true;
  }

  void ImGuiOpenStealthRenderer::OnHudRenderThunk()
  {
    if (auto* renderer = g_activeRenderer.load(std::memory_order_acquire)) {
      renderer->RenderHud();
    }
  }

  void ImGuiOpenStealthRenderer::OnPreUIDrawThunk(void* a_ui)
  {
    if (auto* renderer = g_activeRenderer.load(std::memory_order_acquire)) {
      renderer->RenderPreUI();
    }
    if (g_origDrawUI.address() != 0) {
      g_origDrawUI(a_ui);
    }
  }

  void ImGuiOpenStealthRenderer::RenderPreUI()
  {
    D3D11DecalFrameData frame{};
    {
      std::scoped_lock lock(snapshotMutex_);
      if (!snapshot_.hasFrame || snapshot_.suppressHud || !snapshot_.config.enableRenderer || !snapshot_.useD3D11 ||
          (snapshot_.shadowFade <= 0.002f && snapshot_.darkMistClouds.empty() && !snapshot_.reflexActive)) {
        return;
      }
      frame = snapshot_.d3d11Frame;
    }

    // Refresh camera-relative matrix and positions from the live world camera right before UI redirection.
    if (auto* cam = RE::Main::WorldRootCamera()) {
      const Domain::Vec3 liveCamPos{cam->world.translate.x, cam->world.translate.y, cam->world.translate.z};
      float              liveInvViewProj[4][4]{};
      if (D3D11DecalPass::BuildCameraRelativeInvViewProj(
            cam->GetRuntimeData().worldToCam, liveCamPos, liveInvViewProj)) {
        std::memcpy(frame.invViewProjCamRel, liveInvViewProj, sizeof(frame.invViewProjCamRel));
        frame.playerRelPosX = frame.playerWorldPos.x - liveCamPos.x;
        frame.playerRelPosY = frame.playerWorldPos.y - liveCamPos.y;
        frame.playerRelPosZ = frame.playerWorldPos.z - liveCamPos.z;
        const auto count    = std::min(frame.enemyCount, D3D11DecalFrameData::kMaxEnemies);
        for (std::uint32_t i = 0u; i < count; ++i) {
          frame.enemies[i].relPosX = frame.enemyWorldPos[i].x - liveCamPos.x;
          frame.enemies[i].relPosY = frame.enemyWorldPos[i].y - liveCamPos.y;
          frame.enemies[i].relPosZ = frame.enemyWorldPos[i].z - liveCamPos.z;
        }
        const auto mCount = std::min(frame.mistCount, D3D11DecalFrameData::kMaxMistClouds);
        for (std::uint32_t m = 0u; m < mCount; ++m) {
          frame.mistRelX[m] = frame.mistWorldPos[m].x - liveCamPos.x;
          frame.mistRelY[m] = frame.mistWorldPos[m].y - liveCamPos.y;
          frame.mistRelZ[m] = frame.mistWorldPos[m].z - liveCamPos.z;
        }
      }
    }

    d3d11Pass_.Render(frame, 0.0f, 0.0f, 0.0f, 0.0f, true);
  }

  void ImGuiOpenStealthRenderer::OnD3D11CallbackThunk(const SMF::ImDrawList*, const void*)
  {
    if (auto* renderer = g_activeRenderer.load(std::memory_order_acquire)) {
      renderer->RenderD3D11Callback();
    }
  }

  void ImGuiOpenStealthRenderer::RenderD3D11Callback()
  {
    d3d11Pass_.Render(
      pendingD3D11Frame_,
      pendingViewportPos_.x,
      pendingViewportPos_.y,
      pendingViewportSize_.x,
      pendingViewportSize_.y);
  }

  void ImGuiOpenStealthRenderer::RenderHud()
  {
    const auto& api = SMF::GetApi();
    if (!api.available) {
      return;
    }

    RenderSnapshot snap{};
    {
      std::scoped_lock lock(snapshotMutex_);
      snap = snapshot_;
    }

    if (!snap.hasFrame || snap.suppressHud || !snap.config.enableRenderer) {
      return;
    }

    auto* vp = api.getMainViewport ? api.getMainViewport() : nullptr;
    auto* bg = api.getBackgroundDrawList ? api.getBackgroundDrawList() : nullptr;
    auto* fg = api.getForegroundDrawList ? api.getForegroundDrawList() : nullptr;
    if (!vp || !bg || !fg || vp->size.x <= 1.0f || vp->size.y <= 1.0f) {
      return;
    }

    const SMF::ImVec2 vpPos  = vp->pos;
    const SMF::ImVec2 vpSize = vp->size;
    const float       dpiScale =
      snap.config.enableHudDpiScale ? std::clamp(vpSize.y / 1080.0f, 0.75f, 2.0f) : 1.0f;

    auto& iconAtlas = WidgetIconAtlas::GetSingleton();
    if (snap.config.useCustomWidgetIcons && api.addImage) {
      iconAtlas.SyncOnRenderThread();
    }
    const bool  useIcons   = snap.config.useCustomWidgetIcons && (api.addImage != nullptr);
    const bool  tintIcons  = snap.config.tintCustomIcons;
    auto        getIcon    = [&](WidgetIconId id) -> WidgetIconEntry {
      return useIcons ? iconAtlas.Get(id) : WidgetIconEntry{};
    };

    // 1. ImGui fallback vignette only when D3D11 radial vignette is not active.
    if (!snap.useD3D11 && snap.shadowFade > 0.002f && snap.config.enableVignette) {
      const float threat = std::clamp(snap.maxThreatProgress, 0.0f, 1.0f);
      const float edgeR  = 0.04f + 0.34f * threat;
      const float edgeG  = 0.04f * (1.0f - threat);
      const float edgeB  = 0.12f * (1.0f - threat);
      const float edgeA  = (0.36f + 0.24f * threat) * snap.shadowFade * snap.config.vignetteStrength;

      const SMF::ImU32 colEdge  = SMF::PackRGBA(edgeR, edgeG, edgeB, edgeA);
      const SMF::ImU32 colClear = SMF::PackRGBA(edgeR, edgeG, edgeB, 0.0f);

      const float bandY = vpSize.y * 0.14f;
      const float bandX = vpSize.x * 0.10f;

      // Top
      api.addRectFilledMultiColor(bg, vpPos, {vpPos.x + vpSize.x, vpPos.y + bandY}, colEdge, colEdge, colClear, colClear);
      // Bottom
      api.addRectFilledMultiColor(
        bg, {vpPos.x, vpPos.y + vpSize.y - bandY}, {vpPos.x + vpSize.x, vpPos.y + vpSize.y}, colClear, colClear, colEdge, colEdge);
      // Left
      api.addRectFilledMultiColor(bg, vpPos, {vpPos.x + bandX, vpPos.y + vpSize.y}, colEdge, colClear, colClear, colEdge);
      // Right
      api.addRectFilledMultiColor(
        bg, {vpPos.x + vpSize.x - bandX, vpPos.y}, {vpPos.x + vpSize.x, vpPos.y + vpSize.y}, colClear, colEdge, colEdge, colClear);
    }

    // 2. Stealth Vision (desaturation + radial vignette), Dark Mist, Reflex pulse & 3D ground detection lighting.
    if ((snap.isActive || snap.shadowFade > 0.002f || !snap.darkMistClouds.empty() || snap.reflexActive) &&
        snap.camera.valid) {
      const bool d3d11HasWork =
        snap.d3d11Frame.shadowWorldDesaturation > 0.002f || snap.d3d11Frame.shadowWorldDarken > 0.002f ||
        snap.d3d11Frame.vignetteStrength > 0.002f || snap.d3d11Frame.enemyCount > 0u ||
        snap.d3d11Frame.mistCount > 0u || snap.d3d11Frame.reflexActive;
      if (!preUiHookActive_ && snap.useD3D11 && api.addCallback && d3d11HasWork) {
        pendingD3D11Frame_   = snap.d3d11Frame;
        pendingViewportPos_  = vpPos;
        pendingViewportSize_ = vpSize;
        api.addCallback(bg, &ImGuiOpenStealthRenderer::OnD3D11CallbackThunk, nullptr);
      }

      const auto& m    = snap.camera.worldToCam;
      const auto& port = snap.camera.port;
      const float minW = snap.camera.nearPlane;

      for (const auto& enemy : snap.enemies) {
        if (!snap.useD3D11) {
          const auto& baseRgba = enemy.isHighAlert ? snap.config.highAlertCircleColorRGBA : snap.config.circleColorRGBA;
          const float fillMult = enemy.isHighLevel ? 0.58f : (enemy.isHighAlert ? 0.52f : 0.46f);
          const float losScale = (enemy.hasLOS ? 1.0f : 0.34f) * std::clamp(enemy.visualAlphaScale, 0.0f, 1.0f);

          auto drawFan = [&](const std::vector<Domain::Vec3>& arc, float mult) {
            if (arc.size() < 2) return;
            const auto col = SMF::PackColor(baseRgba, mult * losScale);
            for (std::size_t i = 0; i + 1 < arc.size(); ++i) {
              DrawClippedTriangle3D(api, bg, m, port, minW, vpPos, vpSize, enemy.center, arc[i], arc[i + 1], col);
            }
          };

          drawFan(enemy.backArcPoints, fillMult * 0.22f);
          drawFan(enemy.leftPeriphArcPoints, fillMult * 0.40f);
          drawFan(enemy.rightPeriphArcPoints, fillMult * 0.40f);
          drawFan(enemy.mainArcPoints, fillMult);

          // Main/peripheral dividers & forward gaze indicator.
          const auto lineCol = SMF::PackColor(baseRgba, 0.78f * losScale);
          if (enemy.mainArcPoints.size() >= 2 && !enemy.leftPeriphArcPoints.empty()) {
            DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, enemy.center, enemy.mainArcPoints.front(), lineCol, 1.5f);
            DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, enemy.center, enemy.mainArcPoints.back(), lineCol, 1.5f);
          }
          if (enemy.hasGazeIndicator) {
            const auto gazeCol = SMF::PackColor(baseRgba, 0.95f * losScale);
            DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, enemy.gazeStart, enemy.gazeTip, gazeCol, 2.0f);
            DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, enemy.chevLeft, enemy.gazeTip, gazeCol, 2.2f);
            DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, enemy.chevRight, enemy.gazeTip, gazeCol, 2.2f);
          }

          if (enemy.coneProgress > 0.01f && enemy.coneArcPoints.size() >= 2) {
            const auto coneFillCol = SMF::PackColor(snap.config.coneColorRGBA, enemy.hasLOS ? 1.0f : 0.42f);
            for (std::size_t i = 0; i + 1 < enemy.coneArcPoints.size(); ++i) {
              DrawClippedTriangle3D(
                api, bg, m, port, minW, vpPos, vpSize, enemy.center, enemy.coneArcPoints[i], enemy.coneArcPoints[i + 1], coneFillCol);
            }
          }
        }

        // Off-screen directional red threat arc for enemies behind camera or outside viewport whose cone is filling.
        if (snap.config.enableOffscreenIndicators && enemy.coneProgress > 0.05f) {
          const float clipX = m[0][0] * enemy.center.x + m[0][1] * enemy.center.y + m[0][2] * enemy.center.z + m[0][3];
          const float clipY = m[1][0] * enemy.center.x + m[1][1] * enemy.center.y + m[1][2] * enemy.center.z + m[1][3];
          const float clipW = ComputeClipW(m, enemy.center);

          bool        isOffscreen = (clipW <= minW);
          SMF::ImVec2 proj{};
          if (!isOffscreen) {
            if (!ProjectClippedPoint(m, port, vpPos, vpSize, enemy.center, proj)) {
              isOffscreen = true;
            } else if (
              proj.x < vpPos.x || proj.x > vpPos.x + vpSize.x || proj.y < vpPos.y || proj.y > vpPos.y + vpSize.y) {
              isOffscreen = true;
            }
          }

          if (isOffscreen) {
            float dirX = clipX;
            float dirY = -clipY;  // screen Y grows downward
            if (clipW <= minW) {
              // Enemy is behind the camera: always bias the arc toward the bottom half so "behind" is unmistakable.
              dirY = std::max(std::fabs(dirY), 0.45f * std::max(1.0f, std::fabs(dirX)));
            }
            const float centerAngle = std::atan2(dirY, dirX);
            const float arcHalfRad  = (14.0f + 16.0f * enemy.coneProgress) * kDegToRad;
            const float cx          = vpPos.x + vpSize.x * 0.5f;
            const float cy          = vpPos.y + vpSize.y * 0.5f;
            const float rx          = vpSize.x * 0.36f;
            const float ry          = vpSize.y * 0.36f;

            const auto  arcCol = SMF::PackRGBA(0.72f, 0.08f, 0.08f, 0.50f + 0.50f * enemy.coneProgress);
            const float arcW   = 3.5f + 4.5f * enemy.coneProgress;

            constexpr int                    kArcSegs = 12;
            std::array<SMF::ImVec2, kArcSegs + 1> pts{};
            for (int s = 0; s <= kArcSegs; ++s) {
              const float t = static_cast<float>(s) / static_cast<float>(kArcSegs);
              const float a = centerAngle - arcHalfRad + (2.0f * arcHalfRad * t);
              pts[static_cast<std::size_t>(s)] = SMF::ImVec2{cx + std::cos(a) * rx, cy + std::sin(a) * ry};
            }
            api.addPolyline(fg, pts.data(), kArcSegs + 1, arcCol, SMF::kDrawFlagsNone, arcW);
          }
        }
      }
    }

    // 2a. Sekiro / Shadow-of-Mordor minimalist assassin lock-on mark (PNG icon with vector fallback).
    if (snap.config.enableAmbushMark && snap.ambushMarker.valid && snap.camera.valid) {
      const auto& m    = snap.camera.worldToCam;
      const auto& port = snap.camera.port;
      const float minW = snap.camera.nearPlane;
      if (ComputeClipW(m, snap.ambushMarker.worldPos) > minW) {
        SMF::ImVec2 pt{};
        if (ProjectClippedPoint(m, port, vpPos, vpSize, snap.ambushMarker.worldPos, pt)) {
          const float      amScale        = std::clamp(snap.config.ambushMarkScale, 0.5f, 2.5f) * dpiScale;
          const float      pulse          = 1.0f + 0.10f * std::sin(snap.timeSeconds * 6.5f);
          const bool       canBlink       = snap.ambushMarker.hasEnoughPoints;
          const bool       isSwordProfile = (snap.ambushMarker.actionProfile == Domain::StealthWeaponProfile::Sword);
          const float      markAlpha      = canBlink ? 0.96f : 0.74f;
          const SMF::ImU32 ringCol        = canBlink
                                              ? (isSwordProfile ? SMF::PackRGBA(0.68f, 0.44f, 1.00f, 0.96f)
                                                                : SMF::PackRGBA(0.96f, 0.22f, 0.22f, 0.94f))
                                              : (isSwordProfile ? SMF::PackRGBA(0.44f, 0.34f, 0.56f, 0.72f)
                                                                : SMF::PackRGBA(0.54f, 0.34f, 0.36f, 0.72f));
          const SMF::ImU32 coreCol        = canBlink
                                              ? (isSwordProfile ? SMF::PackRGBA(0.92f, 0.86f, 1.00f, 0.96f)
                                                                : SMF::PackRGBA(1.00f, 0.88f, 0.84f, 0.96f))
                                              : (isSwordProfile ? SMF::PackRGBA(0.64f, 0.58f, 0.72f, 0.78f)
                                                                : SMF::PackRGBA(0.68f, 0.58f, 0.60f, 0.78f));

          const auto ambushIcon = getIcon(WidgetIconId::AmbushMark);
          if (ambushIcon.IsValid()) {
            const float half = 18.0f * amScale * pulse;
            DrawCenteredIcon(api, fg, ambushIcon.textureId, pt.x, pt.y, half, half, ringCol, tintIcons, markAlpha);
          } else {
            const float      outer    = 11.5f * amScale * pulse;
            const float      inner    = 5.2f * amScale * pulse;
            const float      tick     = 16.5f * amScale * pulse;
            const SMF::ImU32 darkBack = SMF::PackRGBA(0.02f, 0.02f, 0.03f, 0.78f);

            const std::array<SMF::ImVec2, 5> outerDia{
              SMF::ImVec2{pt.x, pt.y - outer},
              SMF::ImVec2{pt.x + outer, pt.y},
              SMF::ImVec2{pt.x, pt.y + outer},
              SMF::ImVec2{pt.x - outer, pt.y},
              SMF::ImVec2{pt.x, pt.y - outer},
            };
            const std::array<SMF::ImVec2, 4> innerDia{
              SMF::ImVec2{pt.x, pt.y - inner},
              SMF::ImVec2{pt.x + inner, pt.y},
              SMF::ImVec2{pt.x, pt.y + inner},
              SMF::ImVec2{pt.x - inner, pt.y},
            };
            api.addPolyline(fg, outerDia.data(), 5, darkBack, SMF::kDrawFlagsNone, 4.0f * amScale);
            api.addPolyline(fg, outerDia.data(), 5, ringCol, SMF::kDrawFlagsNone, 1.8f * amScale);
            api.addTriangleFilled(fg, innerDia[0], innerDia[1], innerDia[2], coreCol);
            api.addTriangleFilled(fg, innerDia[0], innerDia[2], innerDia[3], coreCol);
            api.addLine(fg, {pt.x - tick, pt.y}, {pt.x - outer - 2.0f * amScale, pt.y}, ringCol, 1.6f * amScale);
            api.addLine(fg, {pt.x + outer + 2.0f * amScale, pt.y}, {pt.x + tick, pt.y}, ringCol, 1.6f * amScale);
            api.addLine(fg, {pt.x, pt.y - tick}, {pt.x, pt.y - outer - 2.0f * amScale}, ringCol, 1.6f * amScale);
            api.addLine(fg, {pt.x, pt.y + outer + 2.0f * amScale}, {pt.x, pt.y + tick}, ringCol, 1.6f * amScale);
          }

          // Auto-Focus / legacy Hold-X circular ring around the lock-on mark.
          if (snap.config.enableAutoFocus || snap.config.shadowDashOnHoldHotkey) {
            constexpr int   kRingSegs   = 28;
            const float     kRingRadius = 21.5f * amScale;
            constexpr float kStartAng   = -std::numbers::pi_v<float> * 0.5f;
            const float     charge      = std::clamp(snap.ambushMarker.chargeProgress, 0.0f, 1.0f);
            const bool      isReady     = snap.ambushMarker.focusReady;

            std::array<SMF::ImVec2, kRingSegs + 1> trackPts{};
            for (int s = 0; s <= kRingSegs; ++s) {
              const float a = kStartAng + kTwoPi * (static_cast<float>(s) / static_cast<float>(kRingSegs));
              trackPts[static_cast<std::size_t>(s)] =
                SMF::ImVec2{pt.x + std::cos(a) * kRingRadius, pt.y + std::sin(a) * kRingRadius};
            }

            if (isReady) {
              const float      readyPulse = 0.5f + 0.5f * std::sin(snap.timeSeconds * 11.0f);
              const SMF::ImU32 glowCol    = canBlink
                                              ? (isSwordProfile ? SMF::PackRGBA(0.76f, 0.50f, 1.00f, 0.44f + 0.26f * readyPulse)
                                                                : SMF::PackRGBA(1.00f, 0.80f, 0.24f, 0.40f + 0.26f * readyPulse))
                                              : SMF::PackRGBA(0.68f, 0.34f, 0.36f, 0.30f + 0.16f * readyPulse);
              const SMF::ImU32 rimReady   = canBlink
                                              ? (isSwordProfile ? SMF::PackRGBA(0.92f, 0.82f, 1.00f, 0.98f)
                                                                : SMF::PackRGBA(1.00f, 0.90f, 0.45f, 0.98f))
                                              : SMF::PackRGBA(0.76f, 0.46f, 0.46f, 0.82f);
              api.addPolyline(fg, trackPts.data(), kRingSegs + 1, glowCol, SMF::kDrawFlagsNone, (7.2f + 1.8f * readyPulse) * dpiScale);
              api.addPolyline(fg, trackPts.data(), kRingSegs + 1, rimReady, SMF::kDrawFlagsNone, 3.2f * dpiScale);
            } else if (charge > 0.005f) {
              api.addPolyline(
                fg, trackPts.data(), kRingSegs + 1, SMF::PackRGBA(0.02f, 0.02f, 0.03f, 0.68f), SMF::kDrawFlagsNone, 5.2f * dpiScale);
              api.addPolyline(
                fg, trackPts.data(), kRingSegs + 1, SMF::PackRGBA(0.95f, 0.85f, 0.85f, 0.22f), SMF::kDrawFlagsNone, 1.4f * dpiScale);

              const int activeSegs = std::max(1, static_cast<int>(std::ceil(charge * static_cast<float>(kRingSegs))));
              std::array<SMF::ImVec2, kRingSegs + 1> arcPts{};
              for (int s = 0; s <= activeSegs; ++s) {
                const float t = (static_cast<float>(s) / static_cast<float>(activeSegs)) * charge;
                const float a = kStartAng + kTwoPi * t;
                arcPts[static_cast<std::size_t>(s)] =
                  SMF::ImVec2{pt.x + std::cos(a) * kRingRadius, pt.y + std::sin(a) * kRingRadius};
              }

              const float      arcR     = isSwordProfile ? (0.58f + 0.34f * charge) : (0.96f + 0.04f * charge);
              const float      arcG     = isSwordProfile ? (0.32f + 0.48f * charge) : (0.22f + 0.62f * charge);
              const float      arcB     = isSwordProfile ? 1.00f : (0.22f + 0.08f * charge);
              const SMF::ImU32 glowCol  = SMF::PackRGBA(arcR, arcG, arcB, 0.36f + 0.24f * charge);
              const SMF::ImU32 fillCol  = SMF::PackRGBA(arcR, arcG, arcB, 0.96f);
              api.addPolyline(fg, arcPts.data(), activeSegs + 1, glowCol, SMF::kDrawFlagsNone, 6.2f * dpiScale);
              api.addPolyline(fg, arcPts.data(), activeSegs + 1, fillCol, SMF::kDrawFlagsNone, 3.0f * dpiScale);
            } else {
              api.addPolyline(
                fg, trackPts.data(), kRingSegs + 1, SMF::PackRGBA(0.02f, 0.02f, 0.03f, 0.40f), SMF::kDrawFlagsNone, 3.2f * dpiScale);
              api.addPolyline(
                fg, trackPts.data(), kRingSegs + 1, SMF::PackRGBA(0.95f, 0.90f, 0.85f, 0.28f), SMF::kDrawFlagsNone, 1.3f * dpiScale);
            }
          }
        }
      }
    }

    // 2b. ImGui fallback ground circle for Dark Mist (ONLY when both D3D11 decal pass and 3D VolumetricMistPass are inactive).
    if (!snap.useD3D11 && !snap.volumetricMistActive && !snap.darkMistClouds.empty() && snap.camera.valid) {
      const auto& m    = snap.camera.worldToCam;
      const auto& port = snap.camera.port;
      const float minW = snap.camera.nearPlane;
      constexpr int kMistSegs = 48;
      for (const auto& cloud : snap.darkMistClouds) {
        const float fadeOut = std::clamp(cloud.remainingSeconds / 0.65f, 0.0f, 1.0f);
        const auto  fillCol = SMF::PackRGBA(0.08f, 0.09f, 0.11f, 0.32f * fadeOut);
        const auto  rimCol  = SMF::PackRGBA(0.22f, 0.24f, 0.28f, 0.28f * fadeOut);
        const Domain::Vec3 center{cloud.center.x, cloud.center.y, cloud.center.z - 50.0f};
        for (int s = 0; s < kMistSegs; ++s) {
          const float a0 = kTwoPi * (static_cast<float>(s) / static_cast<float>(kMistSegs));
          const float a1 = kTwoPi * (static_cast<float>(s + 1) / static_cast<float>(kMistSegs));
          const Domain::Vec3 p0{center.x + std::sin(a0) * cloud.radius, center.y + std::cos(a0) * cloud.radius, center.z};
          const Domain::Vec3 p1{center.x + std::sin(a1) * cloud.radius, center.y + std::cos(a1) * cloud.radius, center.z};
          DrawClippedTriangle3D(api, bg, m, port, minW, vpPos, vpSize, center, p0, p1, fillCol);
          DrawClippedSegment3D(api, bg, m, port, minW, vpPos, vpSize, p0, p1, rimCol, 1.8f);
        }
      }
    }

    if (snap.reflexActive && snap.reflexMaxDuration > 1e-3f && snap.camera.valid) {
      const auto&        m    = snap.camera.worldToCam;
      const auto&        port = snap.camera.port;
      const float        minW = snap.camera.nearPlane;
      const float        frac = std::clamp(snap.reflexRemaining / snap.reflexMaxDuration, 0.0f, 1.0f);
      const Domain::Vec3 spotPos{
        snap.reflexSpotterWorldPos.x, snap.reflexSpotterWorldPos.y, snap.reflexSpotterWorldPos.z + 95.0f};
      const float clipW = ComputeClipW(m, spotPos);
      SMF::ImVec2 pt{};
      const bool  onScreen = (clipW > minW) && ProjectClippedPoint(m, port, vpPos, vpSize, spotPos, pt) &&
                             pt.x >= vpPos.x + 16.0f && pt.x <= vpPos.x + vpSize.x - 16.0f &&
                             pt.y >= vpPos.y + 16.0f && pt.y <= vpPos.y + vpSize.y - 16.0f;
      if (onScreen) {
        constexpr int                      kSegs     = 28;
        const float                        kRad      = 24.0f * dpiScale;
        constexpr float                    kStartAng = -std::numbers::pi_v<float> * 0.5f;
        const int                          actSegs   = std::max(1, static_cast<int>(std::ceil(frac * static_cast<float>(kSegs))));
        std::array<SMF::ImVec2, kSegs + 1> fullPts{};
        std::array<SMF::ImVec2, kSegs + 1> arcPts{};
        for (int s = 0; s <= kSegs; ++s) {
          const float a = kStartAng + kTwoPi * (static_cast<float>(s) / static_cast<float>(kSegs));
          fullPts[static_cast<std::size_t>(s)] = SMF::ImVec2{pt.x + std::cos(a) * kRad, pt.y + std::sin(a) * kRad};
        }
        for (int s = 0; s <= actSegs; ++s) {
          const float t = (static_cast<float>(s) / static_cast<float>(actSegs)) * frac;
          const float a = kStartAng + kTwoPi * t;
          arcPts[static_cast<std::size_t>(s)] = SMF::ImVec2{pt.x + std::cos(a) * kRad, pt.y + std::sin(a) * kRad};
        }
        api.addPolyline(fg, fullPts.data(), kSegs + 1, SMF::PackRGBA(0.08f, 0.02f, 0.02f, 0.72f), SMF::kDrawFlagsNone, 5.5f * dpiScale);
        api.addPolyline(fg, arcPts.data(), actSegs + 1, SMF::PackRGBA(1.0f, 0.52f, 0.14f, 0.96f), SMF::kDrawFlagsNone, 3.2f * dpiScale);
        const auto reflexIcon = getIcon(WidgetIconId::Reflex);
        if (reflexIcon.IsValid()) {
          const float half = 17.0f * dpiScale;
          DrawCenteredIcon(api, fg, reflexIcon.textureId, pt.x, pt.y, half, half, SMF::PackRGBA(1.0f, 0.72f, 0.28f, 0.96f), tintIcons, 0.96f);
        }
        const char*       label = "REFLEX";
        const SMF::ImVec2 sz    = MeasureText(api, label);
        DrawCenteredText(
          api,
          fg,
          pt.x,
          pt.y - kRad - sz.y - 4.0f * dpiScale,
          SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.90f),
          SMF::PackRGBA(1.0f, 0.80f, 0.35f, 0.98f),
          label);
      } else {
        const float clipX = m[0][0] * spotPos.x + m[0][1] * spotPos.y + m[0][2] * spotPos.z + m[0][3];
        const float clipY = m[1][0] * spotPos.x + m[1][1] * spotPos.y + m[1][2] * spotPos.z + m[1][3];
        float       dirX  = clipX;
        float       dirY  = -clipY;
        if (clipW <= minW) {
          dirY = std::max(std::fabs(dirY), 0.45f * std::max(1.0f, std::fabs(dirX)));
        }
        const float centerAngle = std::atan2(dirY, dirX);
        const float arcHalfRad  = (20.0f + 10.0f * frac) * kDegToRad;
        const float cx          = vpPos.x + vpSize.x * 0.5f;
        const float cy          = vpPos.y + vpSize.y * 0.5f;
        const float rx          = vpSize.x * 0.36f;
        const float ry          = vpSize.y * 0.36f;
        constexpr int                      kArcSegs = 14;
        std::array<SMF::ImVec2, kArcSegs + 1> pts{};
        for (int s = 0; s <= kArcSegs; ++s) {
          const float t = static_cast<float>(s) / static_cast<float>(kArcSegs);
          const float a = centerAngle - arcHalfRad + (2.0f * arcHalfRad * t);
          pts[static_cast<std::size_t>(s)] = SMF::ImVec2{cx + std::cos(a) * rx, cy + std::sin(a) * ry};
        }
        const float pulse = 0.72f + 0.28f * std::sin(snap.timeSeconds * 16.0f);
        api.addPolyline(fg, pts.data(), kArcSegs + 1, SMF::PackRGBA(0.08f, 0.02f, 0.02f, 0.78f), SMF::kDrawFlagsNone, 8.5f);
        api.addPolyline(fg, pts.data(), kArcSegs + 1, SMF::PackRGBA(1.00f, 0.46f, 0.14f, 0.96f * pulse), SMF::kDrawFlagsNone, 4.8f);
        const float midX = cx + std::cos(centerAngle) * (rx + 14.0f);
        const float midY = cy + std::sin(centerAngle) * (ry + 14.0f);
        const float nx   = std::cos(centerAngle);
        const float ny   = std::sin(centerAngle);
        const float tx   = -ny;
        const float ty   = nx;
        api.addTriangleFilled(
          fg,
          {midX, midY},
          {midX - nx * 11.0f + tx * 8.0f, midY - ny * 11.0f + ty * 8.0f},
          {midX - nx * 11.0f - tx * 8.0f, midY - ny * 11.0f - ty * 8.0f},
          SMF::PackRGBA(1.00f, 0.80f, 0.30f, 0.98f));
        const char*       label = "REFLEX";
        const SMF::ImVec2 sz    = MeasureText(api, label);
        const float       lblX  = cx + nx * (rx - 32.0f * dpiScale);
        const float       lblY  = cy + ny * (ry - 32.0f * dpiScale);
        DrawCenteredText(
          api,
          fg,
          lblX,
          lblY - sz.y * 0.5f,
          SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.90f),
          SMF::PackRGBA(1.00f, 0.82f, 0.36f, 0.98f),
          label);
      }
    }

    if (snap.config.enableMarkVisual && !snap.markedEnemies.empty() && snap.camera.valid) {
      const auto& m    = snap.camera.worldToCam;
      const auto& port = snap.camera.port;
      const float minW = snap.camera.nearPlane;

      constexpr int   kArcSegs   = 24;
      const float     smScale    = std::clamp(snap.config.shadowMarkScale, 0.5f, 2.5f) * dpiScale;
      const float     kArcRadius = 18.0f * smScale;
      constexpr float kStartAng  = -std::numbers::pi_v<float> * 0.5f;
      const auto      shadowIcon = getIcon(WidgetIconId::ShadowMark);

      for (const auto& mark : snap.markedEnemies) {
        if (mark.remainingSeconds <= 0.0f || mark.maxDuration <= 1e-3f) {
          continue;
        }
        if (ComputeClipW(m, mark.worldPos) <= minW) {
          continue;
        }
        SMF::ImVec2 pt{};
        if (!ProjectClippedPoint(m, port, vpPos, vpSize, mark.worldPos, pt)) {
          continue;
        }

        const float frac  = std::clamp(mark.remainingSeconds / mark.maxDuration, 0.0f, 1.0f);
        const float fade  = std::clamp(mark.remainingSeconds / 0.30f, 0.0f, 1.0f);
        const float pulse = 1.0f + 0.06f * std::sin(snap.timeSeconds * 5.0f);

        const SMF::ImU32 backRingCol = SMF::PackRGBA(0.06f, 0.03f, 0.10f, 0.62f * fade);
        const SMF::ImU32 arcGlowCol  = SMF::PackRGBA(0.76f, 0.32f, 0.98f, 0.94f * fade);
        const SMF::ImU32 coreCol     = SMF::PackRGBA(0.95f, 0.85f, 1.00f, 0.92f * fade);
        const SMF::ImU32 rimCol      = SMF::PackRGBA(0.88f, 0.24f, 0.68f, 0.90f * fade);

        // Full dark backing ring for readability against bright snow/torches.
        std::array<SMF::ImVec2, kArcSegs + 1> fullRing{};
        for (int s = 0; s <= kArcSegs; ++s) {
          const float a = kStartAng + kTwoPi * (static_cast<float>(s) / static_cast<float>(kArcSegs));
          fullRing[static_cast<std::size_t>(s)] = SMF::ImVec2{pt.x + std::cos(a) * kArcRadius, pt.y + std::sin(a) * kArcRadius};
        }
        api.addPolyline(fg, fullRing.data(), kArcSegs + 1, backRingCol, SMF::kDrawFlagsNone, 5.2f * dpiScale);

        // Clockwise remaining-duration arc from 12 o'clock.
        const int activeSegs = std::max(1, static_cast<int>(std::ceil(frac * static_cast<float>(kArcSegs))));
        std::array<SMF::ImVec2, kArcSegs + 1> arcPts{};
        for (int s = 0; s <= activeSegs; ++s) {
          const float t = (static_cast<float>(s) / static_cast<float>(activeSegs)) * frac;
          const float a = kStartAng + kTwoPi * t;
          arcPts[static_cast<std::size_t>(s)] = SMF::ImVec2{pt.x + std::cos(a) * kArcRadius, pt.y + std::sin(a) * kArcRadius};
        }
        api.addPolyline(fg, arcPts.data(), activeSegs + 1, arcGlowCol, SMF::kDrawFlagsNone, 2.8f * dpiScale);

        if (shadowIcon.IsValid()) {
          const float half = 13.5f * smScale * pulse;
          DrawCenteredIcon(api, fg, shadowIcon.textureId, pt.x, pt.y, half, half, arcGlowCol, tintIcons, fade);
        } else {
          // Distinct crescent-brand vector fallback (visually distinct from AmbushMark crosshair).
          const float outer = 7.8f * smScale * pulse;
          const float inner = 3.2f * smScale * pulse;
          api.addLine(fg, {pt.x, pt.y - outer * 1.15f}, {pt.x, pt.y + outer * 1.15f}, coreCol, 2.0f * smScale);
          api.addLine(fg, {pt.x - outer, pt.y - outer * 0.45f}, {pt.x - inner * 1.2f, pt.y + outer * 0.65f}, rimCol, 1.9f * smScale);
          api.addLine(fg, {pt.x + outer, pt.y - outer * 0.45f}, {pt.x + inner * 1.2f, pt.y + outer * 0.65f}, rimCol, 1.9f * smScale);
          DrawShardFilled(api, fg, pt.x, pt.y, inner, inner * 1.3f, 1.0f, coreCol);
        }
      }
    }

    // 2c. Skyrim-style Detection Eye widget (PNG icons with smooth blend & vector fallback).
    const float eyeScale = std::clamp(snap.config.detectionEyeScale, 0.5f, 2.0f) * dpiScale;
    const float eyeCx    = vpPos.x + vpSize.x * std::clamp(snap.config.detectionEyePosX, 0.05f, 0.95f);
    const float eyeCy    = vpPos.y + vpSize.y * std::clamp(snap.config.detectionEyePosY, 0.05f, 0.95f);

    if (snap.config.enableDetectionEyeWidget && snap.detectionEyeAlpha > 0.01f) {
      const auto& eye   = snap.detectionEye;
      const float alpha = std::clamp(snap.detectionEyeAlpha, 0.0f, 1.0f);
      const float blk   = std::clamp(eye.blockedFlash, 0.0f, 1.0f);
      const float scale = eyeScale * (1.0f + 0.12f * blk);
      const float cx    = eyeCx;
      const float cy    = eyeCy;
      const float open  = std::clamp(eye.openness, 0.0f, 1.0f);
      const float halfW = 24.0f * scale;
      const float halfH = (1.6f + 10.2f * open) * scale;

      float       baseR = 0.72f, baseG = 0.76f, baseB = 0.84f;
      const char* label = "HIDDEN";
      if (snap.reflexActive) {
        baseR = 1.00f;
        baseG = 0.52f;
        baseB = 0.14f;
        label = "REFLEX";
      } else if (eye.state == Domain::DetectionEyeState::Detected) {
        baseR = 0.98f;
        baseG = 0.24f;
        baseB = 0.20f;
        label = "DETECTED";
      } else if (eye.state == Domain::DetectionEyeState::LostSight) {
        baseR = 1.00f;
        baseG = 0.78f;
        baseB = 0.28f;
        label = "LOST SIGHT";
      } else if (snap.isActive) {
        baseR = 0.54f;
        baseG = 0.74f;
        baseB = 1.00f;
        label = "SHROUD";
      }

      const float rimR = std::clamp(baseR * (1.0f - blk) + 1.00f * blk, 0.0f, 1.0f);
      const float rimG = std::clamp(baseG * (1.0f - blk) + 0.14f * blk, 0.0f, 1.0f);
      const float rimB = std::clamp(baseB * (1.0f - blk) + 0.14f * blk, 0.0f, 1.0f);

      const auto eyeClosedIcon = getIcon(WidgetIconId::DetectionEyeClosed);
      const auto eyeOpenIcon   = getIcon(WidgetIconId::DetectionEyeOpen);
      float      labelOffsetY  = halfH + 5.0f * scale;
      if (eyeClosedIcon.IsValid() && eyeOpenIcon.IsValid()) {
        const float      iconHalf = 28.0f * scale;
        const float      openA    = std::clamp(open * alpha, 0.0f, 1.0f);
        const float      closedA  = std::clamp((1.0f - open) * alpha, 0.0f, 1.0f);
        const SMF::ImU32 closedCol = SMF::PackRGBA(rimR, rimG, rimB, (0.85f + 0.15f * blk) * closedA);
        const SMF::ImU32 openCol   = SMF::PackRGBA(rimR, rimG, rimB, (0.90f + 0.10f * blk) * openA);
        if (closedA > 0.02f) {
          DrawCenteredIcon(api, fg, eyeClosedIcon.textureId, cx, cy, iconHalf, iconHalf, closedCol, tintIcons, closedA);
        }
        if (openA > 0.02f) {
          DrawCenteredIcon(api, fg, eyeOpenIcon.textureId, cx, cy, iconHalf, iconHalf, openCol, tintIcons, openA);
        }
        labelOffsetY = (5.0f + 13.0f * open) * scale;
      } else {
        constexpr int                         kLidSegs = 16;
        std::array<SMF::ImVec2, kLidSegs + 1> upper{};
        std::array<SMF::ImVec2, kLidSegs + 1> lower{};
        for (int s = 0; s <= kLidSegs; ++s) {
          const float u  = -1.0f + 2.0f * (static_cast<float>(s) / static_cast<float>(kLidSegs));
          const float px = cx + u * halfW;
          const float dy = halfH * std::cos(u * std::numbers::pi_v<float> * 0.5f);
          upper[static_cast<std::size_t>(s)] = SMF::ImVec2{px, cy - dy};
          lower[static_cast<std::size_t>(s)] = SMF::ImVec2{px, cy + dy};
        }

        const SMF::ImU32 fillCol = SMF::PackRGBA(0.03f, 0.03f, 0.06f, (0.48f + 0.30f * open) * alpha);
        if (open > 0.04f) {
          for (int s = 0; s < kLidSegs; ++s) {
            const auto i0 = static_cast<std::size_t>(s);
            const auto i1 = static_cast<std::size_t>(s + 1);
            api.addTriangleFilled(fg, upper[i0], upper[i1], lower[i1], fillCol);
            api.addTriangleFilled(fg, upper[i0], lower[i1], lower[i0], fillCol);
          }
        }

        const SMF::ImU32 shadowCol = SMF::PackRGBA(0.01f, 0.01f, 0.02f, 0.72f * alpha);
        const SMF::ImU32 rimCol    = SMF::PackRGBA(rimR, rimG, rimB, (0.72f + 0.26f * std::max(open, blk)) * alpha);
        api.addPolyline(fg, upper.data(), kLidSegs + 1, shadowCol, SMF::kDrawFlagsNone, 4.0f * scale);
        api.addPolyline(fg, lower.data(), kLidSegs + 1, shadowCol, SMF::kDrawFlagsNone, 4.0f * scale);
        if (blk > 0.05f) {
          const SMF::ImU32 glowCol = SMF::PackRGBA(1.00f, 0.16f, 0.16f, 0.48f * blk * alpha);
          api.addPolyline(fg, upper.data(), kLidSegs + 1, glowCol, SMF::kDrawFlagsNone, 6.2f * scale);
          api.addPolyline(fg, lower.data(), kLidSegs + 1, glowCol, SMF::kDrawFlagsNone, 6.2f * scale);
        }
        api.addPolyline(fg, upper.data(), kLidSegs + 1, rimCol, SMF::kDrawFlagsNone, 1.8f * scale);
        api.addPolyline(fg, lower.data(), kLidSegs + 1, rimCol, SMF::kDrawFlagsNone, 1.8f * scale);

        if (open > 0.15f) {
          const float      pupilFrac = std::clamp((open - 0.15f) / 0.85f, 0.0f, 1.0f);
          const float      pupilW    = (1.4f + 2.8f * pupilFrac) * scale;
          const float      pupilH    = (halfH * 0.74f) * pupilFrac;
          const SMF::ImU32 irisCol   = SMF::PackRGBA(rimR, rimG, rimB, (0.85f * pupilFrac) * alpha);
          api.addTriangleFilled(fg, {cx, cy - pupilH}, {cx + pupilW, cy}, {cx, cy + pupilH}, irisCol);
          api.addTriangleFilled(fg, {cx, cy - pupilH}, {cx, cy + pupilH}, {cx - pupilW, cy}, irisCol);
        }
      }

      // Suppress eye caption while the hold-X DARK MIST or EXIT SHROUD charge ring is visible to eliminate overlap.
      if (snap.darkMistHoldProgress <= 0.005f && snap.shroudCancelHoldProgress <= 0.005f) {
        DrawCenteredText(
          api,
          fg,
          cx,
          cy + labelOffsetY,
          SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.82f * alpha),
          SMF::PackRGBA(rimR, rimG, rimB, 0.92f * alpha),
          label);
      }
    }

    // 2d. Hold-X manual Dark Mist radial charge ring around the Detection Eye anchor.
    if (snap.darkMistHoldProgress > 0.005f) {
      const float prog  = std::clamp(snap.darkMistHoldProgress, 0.0f, 1.0f);
      const float scale = eyeScale;
      const float cx    = eyeCx;
      const float cy    = eyeCy;
      const float rad   = 34.0f * scale;

      constexpr int                              kMistRingSegs = 28;
      constexpr float                            kStartAng     = -std::numbers::pi_v<float> * 0.5f;
      std::array<SMF::ImVec2, kMistRingSegs + 1> trackPts{};
      for (int s = 0; s <= kMistRingSegs; ++s) {
        const float a = kStartAng + kTwoPi * (static_cast<float>(s) / static_cast<float>(kMistRingSegs));
        trackPts[static_cast<std::size_t>(s)] = SMF::ImVec2{cx + std::cos(a) * rad, cy + std::sin(a) * rad};
      }
      api.addPolyline(fg, trackPts.data(), kMistRingSegs + 1, SMF::PackRGBA(0.03f, 0.02f, 0.06f, 0.72f), SMF::kDrawFlagsNone, 5.6f * scale);
      api.addPolyline(fg, trackPts.data(), kMistRingSegs + 1, SMF::PackRGBA(0.46f, 0.36f, 0.74f, 0.30f), SMF::kDrawFlagsNone, 1.6f * scale);

      const int activeSegs = std::max(1, static_cast<int>(std::ceil(prog * static_cast<float>(kMistRingSegs))));
      std::array<SMF::ImVec2, kMistRingSegs + 1> arcPts{};
      for (int s = 0; s <= activeSegs; ++s) {
        const float t = (static_cast<float>(s) / static_cast<float>(activeSegs)) * prog;
        const float a = kStartAng + kTwoPi * t;
        arcPts[static_cast<std::size_t>(s)] = SMF::ImVec2{cx + std::cos(a) * rad, cy + std::sin(a) * rad};
      }
      const float glowR = 0.46f + 0.36f * prog;
      const float glowG = 0.32f + 0.36f * prog;
      const float glowB = 0.86f + 0.14f * prog;
      api.addPolyline(fg, arcPts.data(), activeSegs + 1, SMF::PackRGBA(glowR, glowG, glowB, 0.42f + 0.30f * prog), SMF::kDrawFlagsNone, 6.8f * scale);
      api.addPolyline(fg, arcPts.data(), activeSegs + 1, SMF::PackRGBA(0.84f, 0.78f, 1.00f, 0.96f), SMF::kDrawFlagsNone, 2.8f * scale);

      const auto mistIcon = getIcon(WidgetIconId::DarkMist);
      if (mistIcon.IsValid()) {
        const float half = 15.0f * scale;
        DrawCenteredIcon(
          api, fg, mistIcon.textureId, cx, cy + rad + half + 2.0f * scale, half, half, SMF::PackRGBA(0.84f, 0.74f, 1.00f, 0.92f), tintIcons, 0.92f);
      }
      const char*       mistLabel = "DARK MIST";
      const SMF::ImVec2 sz        = MeasureText(api, mistLabel);
      DrawCenteredText(
        api,
        fg,
        cx,
        cy - rad - sz.y - 5.0f * scale,
        SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.88f),
        SMF::PackRGBA(0.86f, 0.78f, 1.00f, 0.96f),
        mistLabel);
    }

    // 2e. Hold-X voluntary Shroud exit radial charge ring around the Detection Eye anchor.
    if (snap.isActive && snap.shroudCancelHoldProgress > 0.005f && snap.darkMistHoldProgress <= 0.005f) {
      const float prog  = std::clamp(snap.shroudCancelHoldProgress, 0.0f, 1.0f);
      const float scale = eyeScale;
      const float cx    = eyeCx;
      const float cy    = eyeCy;
      const float rad   = 34.0f * scale;

      constexpr int                                kCancelRingSegs = 28;
      constexpr float                              kStartAng       = -std::numbers::pi_v<float> * 0.5f;
      std::array<SMF::ImVec2, kCancelRingSegs + 1> trackPts{};
      for (int s = 0; s <= kCancelRingSegs; ++s) {
        const float a = kStartAng + kTwoPi * (static_cast<float>(s) / static_cast<float>(kCancelRingSegs));
        trackPts[static_cast<std::size_t>(s)] = SMF::ImVec2{cx + std::cos(a) * rad, cy + std::sin(a) * rad};
      }
      api.addPolyline(fg, trackPts.data(), kCancelRingSegs + 1, SMF::PackRGBA(0.03f, 0.04f, 0.07f, 0.72f), SMF::kDrawFlagsNone, 5.6f * scale);
      api.addPolyline(fg, trackPts.data(), kCancelRingSegs + 1, SMF::PackRGBA(0.56f, 0.68f, 0.86f, 0.30f), SMF::kDrawFlagsNone, 1.6f * scale);

      const int activeSegs = std::max(1, static_cast<int>(std::ceil(prog * static_cast<float>(kCancelRingSegs))));
      std::array<SMF::ImVec2, kCancelRingSegs + 1> arcPts{};
      for (int s = 0; s <= activeSegs; ++s) {
        const float t = (static_cast<float>(s) / static_cast<float>(activeSegs)) * prog;
        const float a = kStartAng + kTwoPi * t;
        arcPts[static_cast<std::size_t>(s)] = SMF::ImVec2{cx + std::cos(a) * rad, cy + std::sin(a) * rad};
      }
      const float glowR = 0.62f + 0.34f * prog;
      const float glowG = 0.78f + 0.08f * prog;
      const float glowB = 0.96f - 0.34f * prog;
      api.addPolyline(fg, arcPts.data(), activeSegs + 1, SMF::PackRGBA(glowR, glowG, glowB, 0.42f + 0.30f * prog), SMF::kDrawFlagsNone, 6.8f * scale);
      api.addPolyline(fg, arcPts.data(), activeSegs + 1, SMF::PackRGBA(0.92f, 0.95f, 1.00f, 0.96f), SMF::kDrawFlagsNone, 2.8f * scale);

      const char*       exitLabel = "EXIT SHROUD";
      const SMF::ImVec2 sz        = MeasureText(api, exitLabel);
      DrawCenteredText(
        api,
        fg,
        cx,
        cy - rad - sz.y - 5.0f * scale,
        SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.88f),
        SMF::PackRGBA(0.92f, 0.95f, 1.00f, 0.96f),
        exitLabel);
    }

    // 3. Dynamic "Shadow Shards" vector/PNG HUD widget (3..8 shards scaled with Sneak by default).
    const bool showShards =
      snap.config.enableShadowPointsWidget && snap.shadowPoints.enabled && snap.shadowWidgetAlpha > 0.01f;
    const float wScale   = std::clamp(snap.config.shadowWidgetScale, 0.5f, 2.0f) * dpiScale;
    const float wCenterX = vpPos.x + vpSize.x * std::clamp(snap.config.shadowWidgetPosX, 0.05f, 0.95f);
    const float wCenterY = vpPos.y + vpSize.y * std::clamp(snap.config.shadowWidgetPosY, 0.05f, 0.95f);
    float       shardEndCapX = 0.0f;

    if (showShards) {
      const auto& sp         = snap.shadowPoints;
      const int   shardCount = static_cast<int>(std::clamp(sp.shardCount, 1u, 12u));
      const float baseStep   = (shardCount <= 5) ? 30.0f : ((shardCount == 6) ? 27.5f : ((shardCount == 7) ? 25.0f : 23.0f));
      const float spacing    = baseStep * wScale;
      const float halfIdx    = (static_cast<float>(shardCount) - 1.0f) * 0.5f;
      const float halfSpan   = halfIdx * spacing;
      const float endCapX    = halfSpan + 28.0f * wScale;
      shardEndCapX           = endCapX;
      const float alpha      = std::clamp(snap.shadowWidgetAlpha, 0.0f, 1.0f);
      const auto  shardEmpty = getIcon(WidgetIconId::ShadowShardEmpty);
      const auto  shardFull  = getIcon(WidgetIconId::ShadowShardFull);
      const bool  useShardPng = shardEmpty.IsValid() && shardFull.IsValid();

      auto shardLayout = [&](int i, float& outPx, float& outPy, float& outHw, float& outHh) {
        const float u  = (shardCount > 1) ? ((static_cast<float>(i) - halfIdx) / halfIdx) : 0.0f;
        const float au = std::fabs(u);
        outPx          = wCenterX + (static_cast<float>(i) - halfIdx) * spacing;
        outPy          = wCenterY + (-1.5f + 4.0f * u * u) * wScale;
        outHw          = (10.4f - 1.9f * au) * wScale;
        outHh          = (17.2f - 3.7f * au) * wScale;
      };

      const float maxPts     = std::max(1.0f, sp.maxPoints);
      const float perShard   = maxPts / static_cast<float>(shardCount);
      const float gainF      = std::clamp(sp.gainFlash, 0.0f, 1.0f);
      const float spendF     = std::clamp(sp.spendFlash, 0.0f, 1.0f);
      const float insF       = std::clamp(sp.insufficientFlash, 0.0f, 1.0f);
      const float drainPulse = sp.isDraining ? (0.5f + 0.5f * std::sin(snap.timeSeconds * 7.5f)) : 0.0f;
      const bool  freeReady  = !snap.isActive && sp.freeShroudReady;
      const float freePulse  = freeReady ? (0.5f + 0.5f * std::sin(snap.timeSeconds * 5.2f)) : 0.0f;

      // Obsidian-silver filigree rail connecting the shards (stack buffer, zero heap allocation).
      const SMF::ImU32 railShadow = SMF::PackRGBA(0.01f, 0.01f, 0.03f, 0.62f * alpha);
      const SMF::ImU32 railCol    = SMF::PackRGBA(
        std::clamp(0.58f + 0.36f * insF + 0.22f * gainF + 0.26f * freePulse, 0.0f, 1.0f),
        std::clamp(0.62f * (1.0f - insF) + 0.14f * insF + 0.10f * gainF + 0.26f * freePulse, 0.0f, 1.0f),
        std::clamp(0.82f * (1.0f - insF) + 0.18f * insF + 0.14f * gainF + 0.18f * freePulse, 0.0f, 1.0f),
        std::clamp((0.55f + 0.30f * freePulse) * alpha, 0.0f, 1.0f));

      std::array<SMF::ImVec2, 14> railPts{};
      const int                   railCount = shardCount + 2;
      railPts[0]                            = SMF::ImVec2{wCenterX - endCapX, wCenterY + 3.0f * wScale};
      for (int i = 0; i < shardCount; ++i) {
        float px = 0.0f, py = 0.0f, hw = 0.0f, hh = 0.0f;
        shardLayout(i, px, py, hw, hh);
        railPts[static_cast<std::size_t>(i + 1)] = SMF::ImVec2{px, py};
      }
      railPts[static_cast<std::size_t>(shardCount + 1)] = SMF::ImVec2{wCenterX + endCapX, wCenterY + 3.0f * wScale};
      api.addPolyline(fg, railPts.data(), railCount, railShadow, SMF::kDrawFlagsNone, 3.8f * wScale);
      api.addPolyline(fg, railPts.data(), railCount, railCol, SMF::kDrawFlagsNone, 1.3f * wScale);

      // Tiny diamond end-caps on the rail.
      for (float side : {-1.0f, 1.0f}) {
        const float ex = wCenterX + side * endCapX;
        const float ey = wCenterY + 3.0f * wScale;
        DrawShardFilled(api, fg, ex, ey, 3.2f * wScale, 3.2f * wScale, 1.0f, railCol);
      }

      for (int i = 0; i < shardCount; ++i) {
        const float idxF = static_cast<float>(i);
        float       px = 0.0f, py = 0.0f, hw = 0.0f, hh = 0.0f;
        shardLayout(i, px, py, hw, hh);

        const float frac          = std::clamp((sp.currentPoints - idxF * perShard) / perShard, 0.0f, 1.0f);
        const float breath        = 0.5f + 0.5f * std::sin(snap.timeSeconds * 2.4f + idxF * 0.65f);
        const bool  isCenterShard = (shardCount % 2 == 1)
                                      ? (i == shardCount / 2)
                                      : (i == shardCount / 2 - 1 || i == shardCount / 2);

        if (useShardPng) {
          const float      iconHalf = hh * 1.24f;
          const SMF::ImU32 sockCol  = SMF::PackRGBA(
            std::clamp(0.46f + 0.28f * ((frac >= 0.999f) ? 1.0f : 0.0f) + 0.50f * insF, 0.0f, 1.0f),
            std::clamp(0.48f + 0.28f * ((frac >= 0.999f) ? 1.0f : 0.0f) - 0.34f * insF, 0.0f, 1.0f),
            std::clamp(0.62f + 0.34f * ((frac >= 0.999f) ? 1.0f : 0.0f) - 0.42f * insF, 0.0f, 1.0f),
            (0.78f + 0.22f * insF) * alpha);
          DrawCenteredIcon(api, fg, shardEmpty.textureId, px, py, iconHalf, iconHalf, sockCol, tintIcons, alpha);

          if (frac > 0.005f) {
            const float      r        = std::clamp(0.40f + 0.08f * breath + 0.44f * gainF + 0.24f * drainPulse + 0.54f * insF, 0.0f, 1.0f);
            const float      g        = std::clamp(0.46f + 0.08f * breath + 0.24f * gainF + 0.08f * spendF - 0.26f * insF, 0.0f, 1.0f);
            const float      b        = std::clamp(0.88f + 0.10f * breath + 0.14f * gainF - 0.16f * drainPulse - 0.60f * insF, 0.0f, 1.0f);
            const float      a        = (0.88f + 0.12f * gainF) * alpha;
            const float      topY     = (py + iconHalf) - (2.0f * iconHalf) * frac;
            const float      uvTop    = 1.0f - frac;
            const SMF::ImU32 fillTint = tintIcons ? SMF::PackRGBA(r, g, b, a) : SMF::PackRGBA(1.0f, 1.0f, 1.0f, a);
            api.addImage(
              fg, shardFull.textureId, {px - iconHalf, topY}, {px + iconHalf, py + iconHalf}, {0.0f, uvTop}, {1.0f, 1.0f}, fillTint);
          }
          if (freeReady && isCenterShard) {
            const SMF::ImU32 haloCol = SMF::PackRGBA(0.84f, 0.92f, 1.00f, (0.36f + 0.34f * freePulse) * alpha);
            const float      hHalf   = iconHalf * 1.12f;
            api.addRect(fg, {px - hHalf * 0.55f, py - hHalf * 0.85f}, {px + hHalf * 0.55f, py + hHalf * 0.85f}, haloCol, 4.0f * wScale, SMF::kDrawFlagsNone, 1.5f * wScale);
          }
          continue;
        }

        // Vector fallback when custom shard PNGs are disabled or missing.
        DrawShardFilled(api, fg, px, py, hw + 2.2f * wScale, hh + 2.6f * wScale, 1.0f, SMF::PackRGBA(0.01f, 0.01f, 0.03f, 0.68f * alpha));
        DrawShardFilled(api, fg, px, py, hw, hh, 1.0f, SMF::PackRGBA(0.05f, 0.05f, 0.09f, 0.78f * alpha));

        if (frac > 0.005f) {
          const float r = std::clamp(0.38f + 0.08f * breath + 0.44f * gainF + 0.24f * drainPulse + 0.54f * insF, 0.0f, 1.0f);
          const float g = std::clamp(0.44f + 0.08f * breath + 0.24f * gainF + 0.08f * spendF - 0.26f * insF, 0.0f, 1.0f);
          const float b = std::clamp(0.84f + 0.10f * breath + 0.16f * gainF - 0.16f * drainPulse - 0.60f * insF, 0.0f, 1.0f);
          const float a = (0.86f + 0.12f * gainF) * alpha;
          DrawShardFilled(api, fg, px, py, hw - 1.0f * wScale, hh - 1.2f * wScale, frac, SMF::PackRGBA(r, g, b, a));

          if (frac >= 0.999f) {
            const SMF::ImVec2 T{px, py - hh + 1.4f * wScale};
            const SMF::ImVec2 L{px - hw + 1.2f * wScale, py};
            const SMF::ImVec2 C{px, py};
            api.addTriangleFilled(
              fg, T, L, C, SMF::PackRGBA(0.88f, 0.92f, 1.00f, (0.20f + 0.26f * gainF + 0.06f * breath) * alpha));
          } else {
            const float fHw = (frac <= 0.5f) ? (hw * (frac * 2.0f)) : (hw * ((1.0f - frac) * 2.0f));
            const float yF  = (frac <= 0.5f) ? (py + hh * (1.0f - frac * 2.0f)) : (py - hh * (1.0f - (1.0f - frac) * 2.0f));
            api.addLine(
              fg,
              {px - fHw, yF},
              {px + fHw, yF},
              SMF::PackRGBA(0.92f, 0.94f, 1.00f, 0.92f * alpha),
              1.6f * wScale);
          }
        }

        const float rimFull = (frac >= 0.999f) ? 1.0f : 0.0f;
        const float rimR    = std::clamp(0.46f + 0.28f * rimFull + 0.24f * gainF + 0.50f * insF, 0.0f, 1.0f);
        const float rimG    = std::clamp(0.48f + 0.28f * rimFull + 0.16f * gainF - 0.34f * insF, 0.0f, 1.0f);
        const float rimB    = std::clamp(0.62f + 0.34f * rimFull + 0.12f * gainF - 0.42f * insF, 0.0f, 1.0f);
        const float rimA    = (0.48f + 0.40f * rimFull + 0.12f * gainF + 0.40f * insF) * alpha;
        const std::array<SMF::ImVec2, 5> outline{
          SMF::ImVec2{px, py - hh},
          SMF::ImVec2{px + hw, py},
          SMF::ImVec2{px, py + hh},
          SMF::ImVec2{px - hw, py},
          SMF::ImVec2{px, py - hh},
        };
        if (gainF > 0.05f || insF > 0.05f) {
          const SMF::ImU32 bloomCol =
            (insF >= gainF) ? SMF::PackRGBA(0.96f, 0.16f, 0.22f, 0.36f * insF * alpha)
                            : SMF::PackRGBA(0.76f, 0.42f, 1.00f, 0.38f * gainF * alpha);
          api.addPolyline(fg, outline.data(), 5, bloomCol, SMF::kDrawFlagsNone, 4.4f * wScale);
        }
        if (freeReady && isCenterShard) {
          const SMF::ImU32 haloCol = SMF::PackRGBA(0.82f, 0.90f, 1.00f, (0.34f + 0.32f * freePulse) * alpha);
          api.addPolyline(fg, outline.data(), 5, haloCol, SMF::kDrawFlagsNone, (5.2f + 2.2f * freePulse) * wScale);
        }
        api.addPolyline(fg, outline.data(), 5, SMF::PackRGBA(rimR, rimG, rimB, rimA), SMF::kDrawFlagsNone, (1.35f + 0.35f * rimFull) * wScale);
      }

      // Free Shroud badge (adaptive width & exact text centering) or cooldown micro-bar tucked underneath the rail.
      if (freeReady) {
        const char*       freeLabel = "FREE SHROUD";
        const SMF::ImVec2 sz        = MeasureText(api, freeLabel);
        const float       badgeW    = std::max(96.0f * wScale, sz.x + 18.0f * wScale);
        const float       badgeH    = std::max(18.0f * wScale, sz.y + 6.0f * wScale);
        const float       badgeX    = wCenterX - badgeW * 0.5f;
        const float       badgeY    = wCenterY + 23.0f * wScale;
        const SMF::ImU32  badgeBg   = SMF::PackRGBA(0.06f, 0.06f, 0.13f, 0.82f * alpha);
        const SMF::ImU32  badgeRim  = SMF::PackRGBA(0.82f, 0.90f, 1.00f, (0.62f + 0.34f * freePulse) * alpha);
        api.addRectFilled(fg, {badgeX, badgeY}, {badgeX + badgeW, badgeY + badgeH}, badgeBg, 4.0f * wScale, SMF::kDrawFlagsNone);
        api.addRect(fg, {badgeX, badgeY}, {badgeX + badgeW, badgeY + badgeH}, badgeRim, 4.0f * wScale, SMF::kDrawFlagsNone, 1.2f * wScale);
        DrawCenteredText(
          api,
          fg,
          wCenterX,
          badgeY + (badgeH - sz.y) * 0.5f,
          SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.85f * alpha),
          SMF::PackRGBA(0.92f, 0.96f, 1.00f, (0.85f + 0.15f * freePulse) * alpha),
          freeLabel);
      } else if (!snap.isActive && snap.remainingCooldown > 0.01f && snap.maxCooldown > 1e-3f) {
        const float cdFrac = std::clamp(snap.remainingCooldown / snap.maxCooldown, 0.0f, 1.0f);
        const float cdW    = 124.0f * wScale;
        const float cdH    = 3.5f * wScale;
        const float cdX    = wCenterX - cdW * 0.5f;
        const float cdY    = wCenterY + 24.0f * wScale;
        api.addRectFilled(fg, {cdX, cdY}, {cdX + cdW, cdY + cdH}, SMF::PackRGBA(0.03f, 0.03f, 0.06f, 0.72f * alpha), 2.0f * wScale, SMF::kDrawFlagsNone);
        api.addRectFilled(fg, {cdX, cdY}, {cdX + cdW * cdFrac, cdY + cdH}, SMF::PackRGBA(0.68f, 0.52f, 0.96f, 0.88f * alpha), 2.0f * wScale, SMF::kDrawFlagsNone);
      }
    }

    // 3b. Compact manual Dark Mist cooldown indicator (icon + radial remaining arc + centered seconds).
    if (snap.config.enableDarkMistCooldownWidget && snap.darkMistCastCooldownRemaining > 0.05f &&
        snap.darkMistCastCooldownMax > 1e-3f && snap.darkMistHoldProgress <= 0.005f) {
      const float frac   = std::clamp(snap.darkMistCastCooldownRemaining / snap.darkMistCastCooldownMax, 0.0f, 1.0f);
      const float cdRad  = 16.0f * dpiScale;
      const float anchorX = showShards ? (wCenterX + shardEndCapX + 34.0f * dpiScale) : (eyeCx + 62.0f * eyeScale);
      const float anchorY = showShards ? wCenterY : eyeCy;

      constexpr int                         kCdSegs   = 24;
      constexpr float                       kStartAng = -std::numbers::pi_v<float> * 0.5f;
      std::array<SMF::ImVec2, kCdSegs + 1>  bgPts{};
      for (int s = 0; s <= kCdSegs; ++s) {
        const float a = kStartAng + kTwoPi * (static_cast<float>(s) / static_cast<float>(kCdSegs));
        bgPts[static_cast<std::size_t>(s)] = SMF::ImVec2{anchorX + std::cos(a) * cdRad, anchorY + std::sin(a) * cdRad};
      }
      api.addPolyline(fg, bgPts.data(), kCdSegs + 1, SMF::PackRGBA(0.03f, 0.02f, 0.06f, 0.72f), SMF::kDrawFlagsNone, 4.2f * dpiScale);

      const int activeSegs = std::max(1, static_cast<int>(std::ceil(frac * static_cast<float>(kCdSegs))));
      std::array<SMF::ImVec2, kCdSegs + 1> arcPts{};
      for (int s = 0; s <= activeSegs; ++s) {
        const float t = (static_cast<float>(s) / static_cast<float>(activeSegs)) * frac;
        const float a = kStartAng + kTwoPi * t;
        arcPts[static_cast<std::size_t>(s)] = SMF::ImVec2{anchorX + std::cos(a) * cdRad, anchorY + std::sin(a) * cdRad};
      }
      api.addPolyline(fg, arcPts.data(), activeSegs + 1, SMF::PackRGBA(0.68f, 0.50f, 0.96f, 0.92f), SMF::kDrawFlagsNone, 2.2f * dpiScale);

      const auto mistIcon = getIcon(WidgetIconId::DarkMist);
      if (mistIcon.IsValid()) {
        const float half = 11.5f * dpiScale;
        DrawCenteredIcon(api, fg, mistIcon.textureId, anchorX, anchorY, half, half, SMF::PackRGBA(0.76f, 0.66f, 0.96f, 0.72f), tintIcons, 0.72f);
      } else {
        DrawShardFilled(api, fg, anchorX, anchorY, 6.0f * dpiScale, 6.0f * dpiScale, 1.0f, SMF::PackRGBA(0.68f, 0.50f, 0.96f, 0.78f));
      }

      char cdText[24]{};
      std::snprintf(cdText, sizeof(cdText), "%.1fs", snap.darkMistCastCooldownRemaining);
      DrawCenteredText(
        api,
        fg,
        anchorX,
        anchorY + cdRad + 2.0f * dpiScale,
        SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.85f),
        SMF::PackRGBA(0.86f, 0.78f, 1.00f, 0.92f),
        cdText);
    }

    // 4. Compact HUD timer / cooldown bar (shifted above Shadow Shards; centered title & aligned infinity glyph).
    const bool  timerHasWork = snap.isActive || (!showShards && snap.remainingCooldown > 0.01f);
    const bool  showTimerBar = snap.config.enableHudTimer && timerHasWork;
    const float timerBarY    = showShards ? (wCenterY - 34.0f * wScale) : (vpPos.y + vpSize.y * 0.87f);
    if (showTimerBar) {
      const float barW       = 220.0f * dpiScale;
      const float barH       = 10.0f * dpiScale;
      const float barX       = vpPos.x + (vpSize.x - barW) * 0.5f;
      const float barCenterX = barX + barW * 0.5f;
      const float barY       = timerBarY;

      const SMF::ImU32 bgCol     = SMF::PackRGBA(0.05f, 0.05f, 0.08f, 0.72f);
      const SMF::ImU32 borderCol = SMF::PackRGBA(0.75f, 0.80f, 0.90f, 0.55f);

      float      fillFrac = 0.0f;
      SMF::ImU32 fillCol  = SMF::PackRGBA(0.55f, 0.65f, 0.95f, 0.85f);
      char       label[64]{};
      bool       drawInfIcon = false;

      if (snap.isActive) {
        const float threat = std::clamp(snap.maxThreatProgress, 0.0f, 1.0f);
        fillFrac           = snap.isUnlimited ? 1.0f
                                              : ((snap.maxDuration > 1e-3f)
                                                   ? std::clamp(snap.remainingDuration / snap.maxDuration, 0.0f, 1.0f)
                                                   : 0.0f);
        fillCol = SMF::PackRGBA(0.45f + 0.55f * threat, 0.62f * (1.0f - threat) + 0.16f * threat, 0.95f * (1.0f - threat) + 0.16f * threat, 0.90f);
        if (snap.isUnlimited) {
          std::snprintf(label, sizeof(label), "Shroud of Shadow");
          drawInfIcon = true;
        } else {
          std::snprintf(label, sizeof(label), "Shroud of Shadow  %.1fs", snap.remainingDuration);
        }
      } else {
        fillFrac = (snap.maxCooldown > 1e-3f) ? std::clamp(snap.remainingCooldown / snap.maxCooldown, 0.0f, 1.0f) : 0.0f;
        fillCol  = SMF::PackRGBA(0.55f, 0.58f, 0.65f, 0.70f);
        std::snprintf(label, sizeof(label), "Shroud Cooldown  %.1fs", snap.remainingCooldown);
      }

      api.addRectFilled(fg, {barX, barY}, {barX + barW, barY + barH}, bgCol, 3.0f * dpiScale, SMF::kDrawFlagsNone);
      if (fillFrac > 0.005f) {
        api.addRectFilled(fg, {barX, barY}, {barX + barW * fillFrac, barY + barH}, fillCol, 3.0f * dpiScale, SMF::kDrawFlagsNone);
      }
      api.addRect(fg, {barX, barY}, {barX + barW, barY + barH}, borderCol, 3.0f * dpiScale, SMF::kDrawFlagsNone, 1.0f * dpiScale);

      const SMF::ImVec2 sz       = MeasureText(api, label);
      const float       textTopY = barY - sz.y - 4.0f * dpiScale;
      if (drawInfIcon) {
        const float gap      = 8.0f * dpiScale;
        const float infHalfW = 9.0f * dpiScale;
        const float infHalfH = 4.2f * dpiScale;
        const float totalW   = sz.x + gap + infHalfW * 2.0f;
        const float startX   = std::floor(barCenterX - totalW * 0.5f);
        api.addText(fg, {startX + 1.0f, textTopY + 1.0f}, SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.85f), label, nullptr);
        api.addText(fg, {startX, textTopY}, SMF::PackRGBA(0.92f, 0.95f, 1.0f, 0.95f), label, nullptr);
        DrawInfinitySymbol(
          api,
          fg,
          startX + sz.x + gap + infHalfW,
          textTopY + sz.y * 0.5f,
          infHalfW,
          infHalfH,
          SMF::PackRGBA(0.92f, 0.95f, 1.0f, 0.95f),
          1.7f * dpiScale);
      } else {
        DrawCenteredText(
          api,
          fg,
          barCenterX,
          textTopY,
          SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.85f),
          SMF::PackRGBA(0.92f, 0.95f, 1.0f, 0.95f),
          label);
      }
    }

    // 5. Compact NightBlade HUD micro-bar (violet-indigo timer + aligned Vanish kill pips).
    if (snap.config.enableSwordNightBlade && snap.nightBlade.active && snap.nightBlade.maxDuration > 1e-3f) {
      const float nbW    = 184.0f * dpiScale;
      const float nbH    = 7.0f * dpiScale;
      const float nbX    = vpPos.x + (vpSize.x - nbW) * 0.5f;
      const float nbY    = showTimerBar ? (timerBarY - 36.0f * dpiScale) : (showShards ? (wCenterY - 34.0f * wScale) : (vpPos.y + vpSize.y * 0.84f));
      const float nbFrac = std::clamp(snap.nightBlade.remainingSeconds / snap.nightBlade.maxDuration, 0.0f, 1.0f);

      api.addRectFilled(fg, {nbX, nbY}, {nbX + nbW, nbY + nbH}, SMF::PackRGBA(0.05f, 0.03f, 0.10f, 0.78f), 3.0f * dpiScale, SMF::kDrawFlagsNone);
      if (nbFrac > 0.005f) {
        api.addRectFilled(fg, {nbX, nbY}, {nbX + nbW * nbFrac, nbY + nbH}, SMF::PackRGBA(0.68f, 0.42f, 1.00f, 0.92f), 3.0f * dpiScale, SMF::kDrawFlagsNone);
      }
      api.addRect(fg, {nbX, nbY}, {nbX + nbW, nbY + nbH}, SMF::PackRGBA(0.84f, 0.74f, 1.00f, 0.65f), 3.0f * dpiScale, SMF::kDrawFlagsNone, 1.0f * dpiScale);

      char nbLabel[48]{};
      std::snprintf(nbLabel, sizeof(nbLabel), "NIGHTBLADE  %.1fs", snap.nightBlade.remainingSeconds);
      const SMF::ImVec2 sz       = MeasureText(api, nbLabel);
      const float       textTopY = nbY - sz.y - 3.0f * dpiScale;
      const int         reqKills = static_cast<int>(std::clamp(snap.nightBlade.vanishKillsRequired, 0u, 6u));
      const float       pipAreaW = (reqKills > 0) ? (static_cast<float>(reqKills) * 14.0f * dpiScale + 6.0f * dpiScale) : 0.0f;
      const float       totalW   = sz.x + pipAreaW;
      const float       startX   = std::floor(nbX + (nbW - totalW) * 0.5f);
      api.addText(fg, {startX + 1.0f, textTopY + 1.0f}, SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.88f), nbLabel, nullptr);
      api.addText(fg, {startX, textTopY}, SMF::PackRGBA(0.88f, 0.76f, 1.00f, 0.96f), nbLabel, nullptr);

      for (int i = 0; i < reqKills; ++i) {
        const bool       filled = (static_cast<std::uint32_t>(i) < snap.nightBlade.killsDuringWindow);
        const float      pipX   = startX + sz.x + 11.0f * dpiScale + static_cast<float>(i) * 14.0f * dpiScale;
        const float      pipY   = textTopY + sz.y * 0.5f;
        const SMF::ImU32 pipCol = filled ? SMF::PackRGBA(0.88f, 0.62f, 1.00f, 0.98f)
                                         : SMF::PackRGBA(0.14f, 0.10f, 0.22f, 0.72f);
        DrawShardFilled(api, fg, pipX, pipY, 5.2f * dpiScale, 5.2f * dpiScale, 1.0f, SMF::PackRGBA(0.0f, 0.0f, 0.0f, 0.72f));
        DrawShardFilled(api, fg, pipX, pipY, 4.0f * dpiScale, 4.0f * dpiScale, 1.0f, pipCol);
      }
    }
  }
}  // namespace SITD::Engine
