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
  }  // namespace

  PlayerVisualController& GetPlayerVisualController() noexcept
  {
    return g_visualController;
  }

  bool PlayerVisualController::InstallHooks()
  {
    REL::Relocation<std::uintptr_t> vtbl{RE::VTABLE_PlayerCharacter[0]};
    originalUpdateAlpha_ = vtbl.write_vfunc(0x0E0, UpdateAlphaThunk);
    logger::info("Installed PlayerCharacter::UpdateAlpha vtable hook (slot 0x0E0)");
    return true;
  }

  void PlayerVisualController::UpdateAlphaThunk(RE::PlayerCharacter* self)
  {
    originalUpdateAlpha_(self);
    if (!self) return;
    if (g_visualController.dashCloakActive_.load(std::memory_order_acquire)) {
      self->SetAlpha(g_visualController.dashAlpha_.load(std::memory_order_acquire));
    } else if (g_visualController.active_.load(std::memory_order_acquire)) {
      self->SetAlpha(g_visualController.targetAlpha_.load(std::memory_order_acquire));
    }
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

    player->SetAlpha(clamped);

    StopTrackedShadowShader(player);
    if (!enableShadowShader) return;

    auto* shader = RE::TESForm::LookupByID<RE::TESEffectShader>(kVanillaShadowShaderFormId);
    if (!shader) return;

    auto*      processLists = RE::ProcessLists::GetSingleton();
    const auto playerHandle = player->GetHandle();

    // Snapshot pre-existing DA02ArmorShadow effects on the player (e.g., worn Ebony Mail)
    // so we only stop the ShaderReferenceEffect created by ShadowsInTheDarkness.
    std::vector<RE::ShaderReferenceEffect*> existing;
    if (processLists && playerHandle) {
      processLists->ForEachShaderEffect([&](RE::ShaderReferenceEffect* effect) {
        if (IsPlayerShadowShader(effect, playerHandle)) {
          existing.push_back(effect);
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
        if (std::find(existing.begin(), existing.end(), effect) == existing.end()) {
          trackedShader_   = effect;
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
    if (player && active_.load(std::memory_order_acquire) && !dashCloakActive_.load(std::memory_order_acquire)) {
      player->SetAlpha(clamped);
    }
  }

  void PlayerVisualController::StopTrackedShadowShader(RE::PlayerCharacter* player)
  {
    if (!hasAppliedShadowShader_ && !trackedShader_ && trackedShaderId_ == 0) {
      return;
    }

    auto*               targetPtr = trackedShader_;
    const std::uint32_t targetId  = trackedShaderId_;
    const bool          hadAny    = hasAppliedShadowShader_;

    trackedShader_          = nullptr;
    trackedShaderId_        = 0;
    hasAppliedShadowShader_ = false;

    auto* processLists = RE::ProcessLists::GetSingleton();
    if (!processLists) return;

    const auto playerHandle = player ? player->GetHandle() : RE::ObjectRefHandle{};
    processLists->ForEachShaderEffect([targetPtr, targetId, hadAny, playerHandle](RE::ShaderReferenceEffect* effect) {
      if (!IsPlayerShadowShader(effect, playerHandle)) {
        return RE::BSContainer::ForEachResult::kContinue;
      }

      const bool exactMatch = (targetPtr && effect == targetPtr) || (targetId != 0 && effect->effectID == targetId);
      const bool ownedMatch = hadAny && effect->ownController;
      if (exactMatch || ownedMatch) {
        if (effect->soundHandle.IsPlaying()) {
          (void)effect->soundHandle.Stop();
        }
        effect->finished        = true;
        effect->lifetime        = 0.0f;
        effect->age             = 1.0f;
        effect->effectShaderAge = 100.0f;
      }
      return RE::BSContainer::ForEachResult::kContinue;
    });
  }

  void PlayerVisualController::RestoreVisuals(RE::PlayerCharacter* player)
  {
    const bool wasActive = active_.exchange(false, std::memory_order_acq_rel);
    targetAlpha_.store(1.0f, std::memory_order_release);

    // If Shadow Dash dissolve cloak is active, defer visual restoration until EndDashCloak().
    if (dashCloakActive_.load(std::memory_order_acquire)) {
      return;
    }

    StopTrackedShadowShader(player);
    if (wasActive && player) {
      player->SetAlpha(1.0f);
      player->UpdateAlpha();
    }
  }

  void PlayerVisualController::BeginDashCloak(RE::PlayerCharacter* player, float dashAlpha, bool enableShadowShader)
  {
    const float clamped = std::clamp(dashAlpha, 0.02f, 1.0f);
    dashAlpha_.store(clamped, std::memory_order_release);
    dashCloakActive_.store(true, std::memory_order_release);

    if (!player) return;

    player->SetAlpha(clamped);

    if (enableShadowShader && !hasAppliedShadowShader_) {
      if (auto* shader = RE::TESForm::LookupByID<RE::TESEffectShader>(kVanillaShadowShaderFormId)) {
        ScopedSilenceEffectShaderSound silence{shader};
        (void)player->ApplyEffectShader(shader, 0.5f);
        hasAppliedShadowShader_ = true;
      }
    }
  }

  void PlayerVisualController::EndDashCloak(RE::PlayerCharacter* player)
  {
    const bool wasCloaked = dashCloakActive_.exchange(false, std::memory_order_acq_rel);
    dashAlpha_.store(1.0f, std::memory_order_release);
    if (!wasCloaked) {
      return;
    }

    if (active_.load(std::memory_order_acquire)) {
      if (player) {
        player->SetAlpha(targetAlpha_.load(std::memory_order_acquire));
      }
      return;
    }

    StopTrackedShadowShader(player);
    if (player) {
      player->SetAlpha(1.0f);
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

    if (player) {
      if (auto* avOwner = player->AsActorValueOwner()) {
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
    active_.store(false, std::memory_order_release);
    targetAlpha_.store(1.0f, std::memory_order_release);
    dashCloakActive_.store(false, std::memory_order_release);
    dashAlpha_.store(1.0f, std::memory_order_release);
    StopTrackedShadowShader(player);
    RemoveSpeedBonus(player);
    if (player) {
      player->SetAlpha(1.0f);
      player->UpdateAlpha();
    }
  }
}  // namespace SITD::Engine
