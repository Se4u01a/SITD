#pragma once

#include <atomic>
#include <cstdint>

namespace RE
{
  class PlayerCharacter;
  class ShaderReferenceEffect;
}

namespace SITD::Engine
{
  class PlayerVisualController
  {
  public:
    // Vanilla Skyrim.esm DA02ArmorShadow (used by Ebony Mail and Shadow Warrior perk).
    static constexpr RE::FormID kVanillaShadowShaderFormId = 0x00081180;

    static bool InstallHooks();

    void ApplyStealthVisuals(
      RE::PlayerCharacter* player,
      float                alpha,
      bool                 enableShadowShader,
      float                shadowDuration);
    void UpdateLiveAlpha(RE::PlayerCharacter* player, float alpha) noexcept;
    void RestoreVisuals(RE::PlayerCharacter* player);

    // Temporary shadow-dissolve cloak during Shadow Dash flight (overrides RestoreVisuals until EndDashCloak).
    void BeginDashCloak(RE::PlayerCharacter* player, float dashAlpha, bool enableShadowShader);
    void EndDashCloak(RE::PlayerCharacter* player);

    void ApplySpeedBonus(RE::PlayerCharacter* player, float speedBonus);
    void RemoveSpeedBonus(RE::PlayerCharacter* player);
    void CleanupLeakedSpeedBonus(RE::PlayerCharacter* player, float leakedBonus);

    void Reset(RE::PlayerCharacter* player = nullptr);

    [[nodiscard]] bool  IsActive() const noexcept { return active_.load(std::memory_order_acquire); }
    [[nodiscard]] float TargetAlpha() const noexcept { return targetAlpha_.load(std::memory_order_acquire); }
    [[nodiscard]] float AppliedSpeedBonus() const noexcept { return appliedSpeedBonus_; }

  private:
    void StopTrackedShadowShader(RE::PlayerCharacter* player);

    static void UpdateAlphaThunk(RE::PlayerCharacter* self);
    static inline REL::Relocation<decltype(UpdateAlphaThunk)> originalUpdateAlpha_;

    std::atomic<bool>          active_{false};
    std::atomic<float>         targetAlpha_{1.0f};
    std::atomic<bool>          dashCloakActive_{false};
    std::atomic<float>         dashAlpha_{0.04f};
    RE::ShaderReferenceEffect* trackedShader_{nullptr};
    std::uint32_t              trackedShaderId_{0};
    bool                       hasAppliedShadowShader_{false};
    float                      appliedSpeedBonus_{0.0f};
  };

  PlayerVisualController& GetPlayerVisualController() noexcept;
}  // namespace SITD::Engine
