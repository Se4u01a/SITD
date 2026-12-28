#include "PCH.h"
#include "engine/PlayerVisualController.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace SITD::Engine
{
  namespace
  {
    PlayerVisualController g_visualController;

    void RefreshMovementSpeed(RE::ActorValueOwner* avOwner)
    {
      if (!avOwner) return;
      // Zero-net temporary CarryWeight nudge forces immediate recalculation of cached walk/run speed after SpeedMult changes.
      avOwner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight, 0.01f);
      avOwner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight, -0.01f);
    }

    bool IsPlayerShadowShader(
      const RE::ShaderReferenceEffect* effect,
      RE::ObjectRefHandle              playerHandle) noexcept
    {
      return effect && playerHandle && effect->target == playerHandle && effect->effectData &&
             effect->effectData->GetFormID() == PlayerVisualController::kVanillaShadowShaderFormId;
    }

    // DA02ArmorShadow (0x00081180) carries ambientSound = MAGPerkShadowWarriorFire2D (0x0010F720),
    // a 4.6s eerie shadow-whisper audio clip that otherwise fires synchronously inside ApplyEffectShader
    // on every Shroud activation and lingers past the ambush attack. Silence it ONLY during our call so
    // vanilla worn Ebony Mail behavior remains untouched.
    struct ScopedSilenceEffectShaderSound
    {
      RE::TESEffectShader*        shader{nullptr};
      RE::BGSSoundDescriptorForm* savedSound{nullptr};

      explicit ScopedSilenceEffectShaderSound(RE::TESEffectShader* a_shader) noexcept :
        shader(a_shader),
        savedSound(a_shader ? a_shader->data.ambientSound : nullptr)
      {
        if (shader) {
          shader->data.ambientSound = nullptr;
        }
      }

      ~ScopedSilenceEffectShaderSound() noexcept
      {
        if (shader) {
          shader->data.ambientSound = savedSound;
        }
      }

      ScopedSilenceEffectShaderSound(const ScopedSilenceEffectShaderSound&)            = delete;
      ScopedSilenceEffectShaderSound& operator=(const ScopedSilenceEffectShaderSound&) = delete;
    };

    thread_local bool g_bypassSetAlphaClamp{false};

    struct ScopedBypassSetAlphaClamp
    {
      bool prev{false};

      ScopedBypassSetAlphaClamp() noexcept : prev(g_bypassSetAlphaClamp) { g_bypassSetAlphaClamp = true; }
      ~ScopedBypassSetAlphaClamp() noexcept { g_bypassSetAlphaClamp = prev; }

      ScopedBypassSetAlphaClamp(const ScopedBypassSetAlphaClamp&)            = delete;
      ScopedBypassSetAlphaClamp& operator=(const ScopedBypassSetAlphaClamp&) = delete;
    };
  }  // namespace

  PlayerVisualController& GetPlayerVisualController() noexcept
  {
    return g_visualController;
  }

  bool PlayerVisualController::InstallHooks()
  {
    REL::Relocation<std::uintptr_t> vtbl{RE::VTABLE_PlayerCharacter[0]};
    originalUpdateAlpha_ = vtbl.write_vfunc(0x0E0, UpdateAlphaThunk);
    originalSetAlpha_    = vtbl.write_vfunc(0x0E1, SetAlphaThunk);
    logger::info("Installed PlayerCharacter::UpdateAlpha (0x0E0) and SetAlpha (0x0E1) vtable hooks");
    return true;
  }

  void PlayerVisualController::ApplyAlphaInternal(RE::PlayerCharacter* player, float alpha) noexcept
  {
    if (!player) return;
    const float               clamped = std::clamp(alpha, 0.01f, 1.0f);
    ScopedBypassSetAlphaClamp bypass;
    player->SetAlpha(clamped);
  }

  void PlayerVisualController::UpdateAlphaThunk(RE::PlayerCharacter* self)
  {
    originalUpdateAlpha_(self);
    if (!self) return;
    if (g_visualController.active_.load(std::memory_order_acquire)) {
      const float target = g_visualController.targetAlpha_.load(std::memory_order_acquire);
      if (self->GetAlpha() > target + 1e-4f) {
        ApplyAlphaInternal(self, target);
      }
    }
  }

  void PlayerVisualController::SetAlphaThunk(RE::PlayerCharacter* self, float a_alpha)
  {
    float effectiveAlpha = a_alpha;
    if (self && !g_bypassSetAlphaClamp && g_visualController.active_.load(std::memory_order_acquire)) {
      const float target = g_visualController.targetAlpha_.load(std::memory_order_acquire);
      if (!std::isfinite(effectiveAlpha) || effectiveAlpha > target) {
        effectiveAlpha = target;
      }
    }
    originalSetAlpha_(self, effectiveAlpha);
  }

  void PlayerVisualController::ApplyStealthVisuals(
    RE::PlayerCharacter* player,
    float                alpha,
    bool                 enableShadowShader,
    float                shadowDuration)
  {
    const float clamped = std::clamp(alpha, 0.05f, 1.0f);
    targetAlpha_.store(clamped, std::memory_order_release);
    active_.store(true, std::memory_order_release);

    if (!player) return;

    ApplyAlphaInternal(player, clamped);

    StopTrackedShadowShader(player);
    if (!enableShadowShader) return;

    auto* shader = RE::TESForm::LookupByID<RE::TESEffectShader>(kVanillaShadowShaderFormId);
    if (!shader) return;

    auto*      processLists = RE::ProcessLists::GetSingleton();
    const auto playerHandle = player->GetHandle();

    // Snapshot pre-existing DA02ArmorShadow effect IDs on the player (e.g., worn Ebony Mail)
    // so we only stop the ShaderReferenceEffect created by ShadowsInTheDarkness.
    std::vector<std::uint32_t> existingIds;
    if (processLists && playerHandle) {
      processLists->ForEachShaderEffect([&](RE::ShaderReferenceEffect* effect) {
        if (IsPlayerShadowShader(effect, playerHandle)) {
          existingIds.push_back(effect->effectID);
        }
        return RE::BSContainer::ForEachResult::kContinue;
      });
    }

    const float safeDuration =
      (shadowDuration < 0.0f) ? -1.0f : std::clamp(shadowDuration, 0.1f, 3600.0f);
    {
      ScopedSilenceEffectShaderSound silence{shader};
      (void)player->ApplyEffectShader(shader, safeDuration);
    }
    hasAppliedShadowShader_ = true;

    if (processLists && playerHandle) {
      processLists->ForEachShaderEffect([&](RE::ShaderReferenceEffect* effect) {
        if (!IsPlayerShadowShader(effect, playerHandle) || !effect->ownController || effect->finished) {
          return RE::BSContainer::ForEachResult::kContinue;
        }
        if (std::find(existingIds.begin(), existingIds.end(), effect->effectID) == existingIds.end()) {
          trackedShaderId_ = effect->effectID;
          return RE::BSContainer::ForEachResult::kStop;
        }
        return RE::BSContainer::ForEachResult::kContinue;
      });
    }
  }

  void PlayerVisualController::UpdateLiveAlpha(RE::PlayerCharacter* player, float alpha) noexcept
  {
    const float clamped = std::clamp(alpha, 0.05f, 1.0f);
    targetAlpha_.store(clamped, std::memory_order_release);
    if (player && active_.load(std::memory_order_acquire)) {
      ApplyAlphaInternal(player, clamped);
    }
  }

  void PlayerVisualController::StopTrackedShadowShader(RE::PlayerCharacter* player)
  {
    if (!hasAppliedShadowShader_ && trackedShaderId_ == 0) {
      return;
    }

    const std::uint32_t targetId = trackedShaderId_;
    const bool          hadAny   = hasAppliedShadowShader_;

    trackedShaderId_        = 0;
    hasAppliedShadowShader_ = false;

    auto* processLists = RE::ProcessLists::GetSingleton();
    if (!processLists) return;

    const auto playerHandle = player ? player->GetHandle() : RE::ObjectRefHandle{};
    processLists->ForEachShaderEffect([targetId, hadAny, playerHandle](RE::ShaderReferenceEffect* effect) {
      if (!IsPlayerShadowShader(effect, playerHandle)) {
        return RE::BSContainer::ForEachResult::kContinue;
      }

      const bool exactMatch = (targetId != 0 && effect->effectID == targetId);
      const bool ownedMatch = (targetId == 0 && hadAny && effect->ownController);
      if (exactMatch || ownedMatch) {
        if (effect->soundHandle.IsPlaying()) {
          (void)effect->soundHandle.Stop();
        }
        effect->finished        = true;
        effect->lifetime        = 0.0f;
        effect->age             = 1.0f;
        effect->effectShaderAge = 100.0f;
        effect->addonAlpha      = 0.0f;
        if (effect->effectShaderData) {
          effect->effectShaderData->fillColor.alpha = 0.0f;
          effect->effectShaderData->rimColor.alpha  = 0.0f;
          effect->effectShaderData->baseFillAlpha   = 0.0f;
          effect->effectShaderData->baseRimAlpha    = 0.0f;
        }
      }
      return RE::BSContainer::ForEachResult::kContinue;
    });
  }

  void PlayerVisualController::CleanupLeakedShadowShader(
    RE::PlayerCharacter* player,
    std::uint32_t        savedEffectId) noexcept
  {
    auto* targetPlayer = player ? player : RE::PlayerCharacter::GetSingleton();
    auto* processLists = RE::ProcessLists::GetSingleton();
    if (!targetPlayer || !processLists) return;

    const auto playerHandle = targetPlayer->GetHandle();
    if (!playerHandle) return;

    int stopped = 0;
    processLists->ForEachShaderEffect([savedEffectId, playerHandle, &stopped](RE::ShaderReferenceEffect* effect) {
      if (!IsPlayerShadowShader(effect, playerHandle)) {
        return RE::BSContainer::ForEachResult::kContinue;
      }
      const bool match = (savedEffectId != 0 && effect->effectID == savedEffectId) || effect->ownController;
      if (match) {
        if (effect->soundHandle.IsPlaying()) {
          (void)effect->soundHandle.Stop();
        }
        effect->finished        = true;
        effect->lifetime        = 0.0f;
        effect->age             = 1.0f;
        effect->effectShaderAge = 100.0f;
        effect->addonAlpha      = 0.0f;
        if (effect->effectShaderData) {
          effect->effectShaderData->fillColor.alpha = 0.0f;
          effect->effectShaderData->rimColor.alpha  = 0.0f;
          effect->effectShaderData->baseFillAlpha   = 0.0f;
          effect->effectShaderData->baseRimAlpha    = 0.0f;
        }
        ++stopped;
      }
      return RE::BSContainer::ForEachResult::kContinue;
    });

    if (stopped > 0) {
      logger::info("Cleaned up {} leaked DA02ArmorShadow effect(s) from loaded save", stopped);
    }
  }

  void PlayerVisualController::RestoreVisuals(RE::PlayerCharacter* player)
  {
    const bool wasActive = active_.exchange(false, std::memory_order_acq_rel);
    targetAlpha_.store(1.0f, std::memory_order_release);

    StopTrackedShadowShader(player);
    if (wasActive && player) {
      ApplyAlphaInternal(player, 1.0f);
      player->UpdateAlpha();
    }
  }

  void PlayerVisualController::ApplySpeedBonus(RE::PlayerCharacter* player, float speedBonus)
  {
    if (!player) return;
    RemoveSpeedBonus(player);

    if (!std::isfinite(speedBonus) || speedBonus <= 0.0f) {
      return;
    }

    const float clamped = std::clamp(speedBonus, 0.0f, 200.0f);
    if (auto* avOwner = player->AsActorValueOwner()) {
      avOwner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kSpeedMult, clamped);
      RefreshMovementSpeed(avOwner);
      appliedSpeedBonus_ = clamped;
    }
  }

  void PlayerVisualController::RemoveSpeedBonus(RE::PlayerCharacter* player)
  {
    if (appliedSpeedBonus_ == 0.0f) return;

    const float delta  = appliedSpeedBonus_;
    appliedSpeedBonus_ = 0.0f;

    auto* targetPlayer = player ? player : RE::PlayerCharacter::GetSingleton();
    if (targetPlayer) {
      if (auto* avOwner = targetPlayer->AsActorValueOwner()) {
        avOwner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kSpeedMult, -delta);
        RefreshMovementSpeed(avOwner);
      }
    }
  }

  void PlayerVisualController::CleanupLeakedSpeedBonus(RE::PlayerCharacter* player, float leakedBonus)
  {
    if (!player || !std::isfinite(leakedBonus) || leakedBonus <= 0.0f) return;

    const float clamped = std::clamp(leakedBonus, 0.0f, 200.0f);
    if (auto* avOwner = player->AsActorValueOwner()) {
      avOwner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kSpeedMult, -clamped);
      RefreshMovementSpeed(avOwner);
      logger::info("Cleaned up leaked SITD speed bonus ({:.1f}) from loaded save", clamped);
    }
  }

  void PlayerVisualController::Reset(RE::PlayerCharacter* player)
  {
    auto* targetPlayer = player ? player : RE::PlayerCharacter::GetSingleton();
    active_.store(false, std::memory_order_release);
    targetAlpha_.store(1.0f, std::memory_order_release);
    StopTrackedShadowShader(targetPlayer);
    RemoveSpeedBonus(targetPlayer);
    if (targetPlayer) {
      ApplyAlphaInternal(targetPlayer, 1.0f);
      targetPlayer->UpdateAlpha();
    }
  }
}  // namespace SITD::Engine
