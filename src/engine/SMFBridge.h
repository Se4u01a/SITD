#pragma once

#include <array>
#include <cstdint>

namespace SITD::Engine::SMF
{
  struct ImVec2
  {
    float x{0.0f};
    float y{0.0f};
  };
  static_assert(sizeof(ImVec2) == 8);

  using ImU32             = std::uint32_t;
  using ImDrawFlags       = int;
  using ImGuiSliderFlags  = int;
  using ImGuiColorEditFlags = int;
  using ImGuiTreeNodeFlags  = int;
  using ImTextureID         = void*;

  struct ImDrawList;

  // Binary-verified layout from SKSEMenuFramework.dll v2.1 (ImGuiViewport_GetCenter reads Pos@+0x08, Size@+0x10).
  struct ImGuiViewport
  {
    std::uint32_t id;
    std::uint32_t flags;
    ImVec2        pos;
    ImVec2        size;
  };
  static_assert(offsetof(ImGuiViewport, pos) == 0x08);
  static_assert(offsetof(ImGuiViewport, size) == 0x10);

  using RenderCallback = void (*)();
  using DrawCallback   = void (*)(const ImDrawList*, const void*);

  constexpr ImDrawFlags        kDrawFlagsNone          = 0;
  constexpr ImDrawFlags        kDrawFlagsClosed        = 1 << 0;
  constexpr ImGuiTreeNodeFlags kTreeNodeDefaultOpen    = 1 << 5;
  constexpr ImGuiColorEditFlags kColorEditNoInputs     = 1 << 5;

  [[nodiscard]] constexpr ImU32 PackRGBA(float r, float g, float b, float a) noexcept
  {
    auto toByte = [](float v) constexpr noexcept -> std::uint32_t {
      const float clamped = (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
      return static_cast<std::uint32_t>(clamped * 255.0f + 0.5f);
    };
    return (toByte(a) << 24) | (toByte(b) << 16) | (toByte(g) << 8) | toByte(r);
  }

  [[nodiscard]] constexpr ImU32 PackColor(const std::array<float, 4>& rgba, float alphaScale = 1.0f) noexcept
  {
    return PackRGBA(rgba[0], rgba[1], rgba[2], rgba[3] * alphaScale);
  }

  struct Api
  {
    bool available{false};

    // SKSEMenuFramework v2.1 registration API
    std::int64_t (*registerHudElement)(RenderCallback){nullptr};
    void         (*unregisterHudElement)(std::uint64_t){nullptr};
    void         (*addSectionItem)(const char*, RenderCallback){nullptr};

    // Viewport & draw lists
    ImGuiViewport* (*getMainViewport)(){nullptr};
    ImDrawList*    (*getBackgroundDrawList)(){nullptr};
    ImDrawList*    (*getForegroundDrawList)(){nullptr};

    // ImDrawList primitives (cimgui ABI verified against SKSEMenuFramework.dll v2.1)
    void (*addLine)(ImDrawList*, ImVec2, ImVec2, ImU32, float){nullptr};
    void (*addPolyline)(ImDrawList*, const ImVec2*, int, ImU32, ImDrawFlags, float){nullptr};
    void (*addConvexPolyFilled)(ImDrawList*, const ImVec2*, int, ImU32){nullptr};
    void (*addTriangleFilled)(ImDrawList*, ImVec2, ImVec2, ImVec2, ImU32){nullptr};
    void (*addRect)(ImDrawList*, ImVec2, ImVec2, ImU32, float, ImDrawFlags, float){nullptr};
    void (*addRectFilled)(ImDrawList*, ImVec2, ImVec2, ImU32, float, ImDrawFlags){nullptr};
    void (*addRectFilledMultiColor)(ImDrawList*, ImVec2, ImVec2, ImU32, ImU32, ImU32, ImU32){nullptr};
    void (*addText)(ImDrawList*, ImVec2, ImU32, const char*, const char*){nullptr};
    void (*addImage)(ImDrawList*, ImTextureID, ImVec2, ImVec2, ImVec2, ImVec2, ImU32){nullptr};
    void (*addCallback)(ImDrawList*, DrawCallback, void*){nullptr};

    // Font metrics (optional; binary-verified against SKSEMenuFramework.dll v2.1)
    void  (*calcTextSize)(ImVec2*, const char*, const char*, bool, float){nullptr};
    float (*getFontSize)(){nullptr};

    // ImGui widgets for DebugMenu
    void (*text)(const char*, ...){nullptr};
    void (*separator)(){nullptr};
    bool (*checkbox)(const char*, bool*){nullptr};
    bool (*sliderFloat)(const char*, float*, float, float, const char*, ImGuiSliderFlags){nullptr};
    bool (*sliderInt)(const char*, int*, int, int, const char*, ImGuiSliderFlags){nullptr};
    bool (*colorEdit4)(const char*, float[4], ImGuiColorEditFlags){nullptr};
    bool (*collapsingHeader)(const char*, ImGuiTreeNodeFlags){nullptr};
    bool (*button)(const char*, ImVec2){nullptr};
  };

  // Resolves exports from SKSEMenuFramework.dll if loaded. Safe to call on kPostLoad or kDataLoaded.
  bool       Initialize();
  const Api& GetApi() noexcept;
}  // namespace SITD::Engine::SMF
