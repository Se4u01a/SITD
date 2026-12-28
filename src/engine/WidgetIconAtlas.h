#pragma once

#include <cstddef>
#include <cstdint>

namespace SITD::Engine
{
  enum class WidgetIconId : std::size_t
  {
    AmbushMark = 0u,
    ShadowMark,
    ShadowShardEmpty,
    ShadowShardFull,
    DetectionEyeClosed,
    DetectionEyeOpen,
    DarkMist,
    Reflex,
    Count
  };

  struct WidgetIconEntry
  {
    void* textureId{nullptr};
    float width{0.0f};
    float height{0.0f};

    [[nodiscard]] bool IsValid() const noexcept { return textureId != nullptr && width > 0.0f && height > 0.0f; }
  };

  // Loads customizable PNG HUD icons from Data\SKSE\Plugins\ShadowsInTheDarkness\Icons\
  // via Windows WIC into D3D11 SRVs for SKSEMenuFramework ImGui (AddImage).
  // Supports thread-safe hot reload with 1-frame deferred SRV retirement.
  class WidgetIconAtlas
  {
  public:
    static WidgetIconAtlas& GetSingleton() noexcept;

    // Requests reload on the next RenderHud() frame (safe to call from DebugMenu / any thread).
    void RequestReload() noexcept;

    // Must be called on the ImGui render thread before querying icons for the current frame.
    void SyncOnRenderThread() noexcept;

    [[nodiscard]] WidgetIconEntry Get(WidgetIconId id) const noexcept;
    [[nodiscard]] std::uint32_t   GetLoadedCount() const noexcept;

    void Shutdown() noexcept;

  private:
    WidgetIconAtlas();
    ~WidgetIconAtlas() = default;
    WidgetIconAtlas(const WidgetIconAtlas&)            = delete;
    WidgetIconAtlas& operator=(const WidgetIconAtlas&) = delete;

    struct Impl;
    Impl* impl_{nullptr};
  };
}  // namespace SITD::Engine
