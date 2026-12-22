#include "PCH.h"
#include "engine/FrameHook.h"

namespace SITD::Engine
{
  namespace
  {
    FrameTickCallback                                      g_callback;
    MainMenuCallback                                       g_onMainMenuOpen;
    bool                                                   g_wasInMainMenu{false};
    REL::Relocation<void (*)(RE::PlayerCharacter*, float)> g_originalUpdate;

    void PlayerUpdateThunk(RE::PlayerCharacter* self, float a_delta)
    {
      g_originalUpdate(self, a_delta);

      if (!self || !g_callback) return;

      auto* ui = RE::UI::GetSingleton();
      if (!ui) {
        return;
      }
      const bool inMainMenu = ui->IsMenuOpen(RE::MainMenu::MENU_NAME);
      if (inMainMenu) {
        if (!g_wasInMainMenu) {
          g_wasInMainMenu = true;
          if (g_onMainMenuOpen) {
            g_onMainMenuOpen();
          }
        }
        return;
      }
      g_wasInMainMenu = false;

      if (ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) {
        return;
      }

      const bool  paused = ui->GameIsPaused();
      const float dt     = paused ? 0.0f : RE::Main::QFrameAnimTime();
      g_callback(self, dt);
    }
  }  // namespace

  bool InstallFrameHook(FrameTickCallback callback, MainMenuCallback onMainMenuOpen)
  {
    g_callback       = std::move(callback);
    g_onMainMenuOpen = std::move(onMainMenuOpen);
    g_wasInMainMenu  = false;
    REL::Relocation<std::uintptr_t> vtbl{RE::VTABLE_PlayerCharacter[0]};
    g_originalUpdate = vtbl.write_vfunc(0x0AD, PlayerUpdateThunk);
    logger::info("Installed PlayerCharacter::Update vtable hook (slot 0x0AD)");
    return true;
  }
}  // namespace SITD::Engine
