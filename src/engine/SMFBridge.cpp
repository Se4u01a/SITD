#include "PCH.h"
#include "engine/SMFBridge.h"

#include <Windows.h>

namespace SITD::Engine::SMF
{
  namespace
  {
    Api  g_api{};
    bool g_initialized{false};

    template <typename FnPtr>
    bool Resolve(HMODULE dll, const char* name, FnPtr& out)
    {
      const auto sym = GetProcAddress(dll, name);
      if (!sym) {
        logger::warn("SKSEMenuFramework.dll missing expected export '{}'", name);
        return false;
      }
      out = reinterpret_cast<FnPtr>(sym);
      return true;
    }
  }  // namespace

  bool Initialize()
  {
    if (g_initialized) {
      return g_api.available;
    }
    g_initialized = true;

    const HMODULE dll = GetModuleHandleW(L"SKSEMenuFramework.dll");
    if (!dll) {
      logger::warn("SKSEMenuFramework.dll not found; ImGui overlay and DebugMenu disabled");
      g_api.available = false;
      return false;
    }

    bool ok = true;
    ok &= Resolve(dll, "RegisterHudElement", g_api.registerHudElement);
    ok &= Resolve(dll, "UnregisterHudElement", g_api.unregisterHudElement);
    ok &= Resolve(dll, "AddSectionItem", g_api.addSectionItem);

    ok &= Resolve(dll, "igGetMainViewport", g_api.getMainViewport);
    ok &= Resolve(dll, "igGetBackgroundDrawList_Nil", g_api.getBackgroundDrawList);
    ok &= Resolve(dll, "igGetForegroundDrawList_Nil", g_api.getForegroundDrawList);

    ok &= Resolve(dll, "ImDrawList_AddLine", g_api.addLine);
    ok &= Resolve(dll, "ImDrawList_AddPolyline", g_api.addPolyline);
    ok &= Resolve(dll, "ImDrawList_AddConvexPolyFilled", g_api.addConvexPolyFilled);
    ok &= Resolve(dll, "ImDrawList_AddTriangleFilled", g_api.addTriangleFilled);
    ok &= Resolve(dll, "ImDrawList_AddRect", g_api.addRect);
    ok &= Resolve(dll, "ImDrawList_AddRectFilled", g_api.addRectFilled);
    ok &= Resolve(dll, "ImDrawList_AddRectFilledMultiColor", g_api.addRectFilledMultiColor);
    ok &= Resolve(dll, "ImDrawList_AddText_Vec2", g_api.addText);
    ok &= Resolve(dll, "ImDrawList_AddCallback", g_api.addCallback);

    // Optional exports: HUD gracefully falls back to estimates / vector icons if absent.
    (void)Resolve(dll, "ImDrawList_AddImage", g_api.addImage);
    (void)Resolve(dll, "igCalcTextSize", g_api.calcTextSize);
    (void)Resolve(dll, "igGetFontSize", g_api.getFontSize);

    ok &= Resolve(dll, "igText", g_api.text);
    ok &= Resolve(dll, "igSeparator", g_api.separator);
    ok &= Resolve(dll, "igCheckbox", g_api.checkbox);
    ok &= Resolve(dll, "igSliderFloat", g_api.sliderFloat);
    ok &= Resolve(dll, "igSliderInt", g_api.sliderInt);
    ok &= Resolve(dll, "igColorEdit4", g_api.colorEdit4);
    ok &= Resolve(dll, "igCollapsingHeader_TreeNodeFlags", g_api.collapsingHeader);
    ok &= Resolve(dll, "igButton", g_api.button);

    g_api.available = ok;
    if (ok) {
      logger::info("Connected to SKSEMenuFramework.dll (HUD + ImGui cimgui ABI verified)");
    } else {
      logger::warn("SKSEMenuFramework.dll found but ABI mismatch detected; ImGui overlay disabled");
    }
    return ok;
  }

  const Api& GetApi() noexcept
  {
    return g_api;
  }
}  // namespace SITD::Engine::SMF
