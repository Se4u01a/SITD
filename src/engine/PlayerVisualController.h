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

    void ApplySpeedBonus(RE::PlayerCharacter* player, float speedBonus);
    void RemoveSpeedBonus(RE::PlayerCharacter* player);
    void CleanupLeakedSpeedBonus(RE::PlayerCharacter* player, float leakedBonus);
    static void CleanupLeakedShadowShader(RE::PlayerCharacter* player, std::uint32_t savedEffectId) noexcept;

    void Reset(RE::PlayerCharacter* player = nullptr);

    [[nodiscard]] bool          IsActive() const noexcept { return active_.load(std::memory_order_acquire); }
    [[nodiscard]] float         TargetAlpha() const noexcept { return targetAlpha_.load(std::memory_order_acquire); }
    [[nodiscard]] float         AppliedSpeedBonus() const noexcept { return appliedSpeedBonus_; }
    [[nodiscard]] bool          HasAppliedShadowShader() const noexcept { return hasAppliedShadowShader_; }
    [[nodiscard]] std::uint32_t TrackedShadowShaderId() const noexcept { return trackedShaderId_; }

  private:
    void StopTrackedShadowShader(RE::PlayerCharacter* player);

    static void ApplyAlphaInternal(RE::PlayerCharacter* player, float alpha) noexcept;
    static void UpdateAlphaThunk(RE::PlayerCharacter* self);
    static void SetAlphaThunk(RE::PlayerCharacter* self, float a_alpha);
    static inline REL::Relocation<decltype(UpdateAlphaThunk)> originalUpdateAlpha_;
    static inline REL::Relocation<decltype(SetAlphaThunk)>    originalSetAlpha_;

    std::atomic<bool>  active_{false};
    std::atomic<float> targetAlpha_{1.0f};
    std::uint32_t      trackedShaderId_{0};
    bool               hasAppliedShadowShader_{false};
    float              appliedSpeedBonus_{0.0f};
  };

  PlayerVisualController& GetPlayerVisualController() noexcept;
}  // namespace SITD::Engine
