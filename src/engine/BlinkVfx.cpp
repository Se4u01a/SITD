#include "PCH.h"
#include "engine/BlinkVfx.h"

#include "engine/StealthForms.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace SITD::Engine
{
  namespace
  {
    struct SlashVfxEntry
    {
      const char* model;
      float       scale;
      float       rollDeg;
      float       pitchDeg;
    };

    // Proven separated Slash Effects X .nif burst (optional via AmbushSlashVfx=1); no-ops cleanly if uninstalled.
    constexpr std::array<SlashVfxEntry, 6> kSlashVfxEntries = {{
      {"effects\\impacteffects\\AP05\\ssex_StandardSlash.nif", 1.00f, 0.0f, 90.0f},
      {"effects\\impacteffects\\AP05\\ssex_specialslash.nif", 1.00f, 0.0f, 90.0f},
      {"effects\\impacteffects\\AP05\\ssex_SparksSlash.nif", 1.00f, 0.0f, 0.0f},
      {"effects\\impacteffects\\AP05\\ssex_SlashImpact.nif", 0.95f, 0.0f, 0.0f},
      {"effects\\impacteffects\\AP05\\ssex_Sparks.nif", 0.95f, 0.0f, 0.0f},
      {"effects\\impacteffects\\AP05\\ssex_Glow.nif", 0.90f, 0.0f, 0.0f},
    }};

    RE::NiMatrix3 SwingRotation(float yaw, float pitch, float roll) noexcept
    {
      RE::NiMatrix3 z{};
      RE::NiMatrix3 x{};
      RE::NiMatrix3 y{};
      const float   cz = std::cos(yaw);
      const float   sz = std::sin(yaw);
      z.entry[0][0]    = cz;
      z.entry[0][1]    = sz;
      z.entry[0][2]    = 0.0f;
      z.entry[1][0]    = -sz;
      z.entry[1][1]    = cz;
      z.entry[1][2]    = 0.0f;
      z.entry[2][0]    = 0.0f;
      z.entry[2][1]    = 0.0f;
      z.entry[2][2]    = 1.0f;

      const float cx = std::cos(pitch);
      const float sx = std::sin(pitch);
      x.entry[0][0]  = 1.0f;
      x.entry[0][1]  = 0.0f;
      x.entry[0][2]  = 0.0f;
      x.entry[1][0]  = 0.0f;
      x.entry[1][1]  = cx;
      x.entry[1][2]  = -sx;
      x.entry[2][0]  = 0.0f;
      x.entry[2][1]  = sx;
      x.entry[2][2]  = cx;

      const float cy = std::cos(roll);
      const float sy = std::sin(roll);
      y.entry[0][0]  = cy;
      y.entry[0][1]  = 0.0f;
      y.entry[0][2]  = sy;
      y.entry[1][0]  = 0.0f;
      y.entry[1][1]  = 1.0f;
      y.entry[1][2]  = 0.0f;
      y.entry[2][0]  = -sy;
      y.entry[2][1]  = 0.0f;
      y.entry[2][2]  = cy;

      return z * x * y;
    }
  }  // namespace

  void BlinkVfx::StopFallbackSmokeShaders(RE::PlayerCharacter* player) noexcept
  {
    auto* processLists = RE::ProcessLists::GetSingleton();
    if (!processLists || !player) return;

    const auto playerHandle = player->GetHandle();
    if (!playerHandle) return;

    processLists->ForEachShaderEffect([playerHandle](RE::ShaderReferenceEffect* effect) {
      if (!effect || effect->target != playerHandle || !effect->effectData) {
        return RE::BSContainer::ForEachResult::kContinue;
      }
      const RE::FormID fid = effect->effectData->GetFormID();
      if (fid == StealthFormCache::kVanillaShadowBurstId || fid == StealthFormCache::kVanillaFadeInShaderId ||
          fid == StealthFormCache::kVanillaFadeOutShaderId) {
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

  void BlinkVfx::PlayOriginVfx(RE::PlayerCharacter* player) noexcept
  {
    if (!player) return;
    const auto& forms = StealthForms::Get();

    if (forms.hasInternalBlinkVfx) {
      // Authentic internal Flash Apparation vanish vortex + warp (managed via ModelReferenceEffect so IdleOnLoad.hkx
      // auto-cleans cleanly in < 1.0s with zero frozen spirals).
      player->ApplyArtObject(forms.blinkSummonArt, 0.35f);
      (void)RE::ImageSpaceModifierInstanceForm::Trigger(forms.blinkWarpInImod, 0.85f, nullptr);
      fallbackSmokeCleanupTimer_ = -1.0f;
      return;
    }

    StopFallbackSmokeShaders(player);
    if (forms.vanillaShadowBurst) {
      player->ApplyEffectShader(forms.vanillaShadowBurst, 0.35f);
    }
    if (forms.vanillaFadeOutShader) {
      player->ApplyEffectShader(forms.vanillaFadeOutShader, 0.25f);
    }
    if (forms.vanillaTeleportArt) {
      player->ApplyArtObject(forms.vanillaTeleportArt, 0.40f);
    }
  }

  void BlinkVfx::PlayArrivalVfx(RE::PlayerCharacter* player) noexcept
  {
    if (!player) return;
    const auto& forms = StealthForms::Get();

    if (forms.hasInternalBlinkVfx) {
      // Clean Flash Apparation arrival screen warp (no lingering post-attack mist/smoke).
      (void)RE::ImageSpaceModifierInstanceForm::Trigger(forms.blinkWarpOutImod, 0.75f, nullptr);
      fallbackSmokeCleanupTimer_ = -1.0f;
      return;
    }

    StopFallbackSmokeShaders(player);
    if (forms.vanillaShadowBurst) {
      player->ApplyEffectShader(forms.vanillaShadowBurst, 0.25f);
    }
    if (forms.vanillaFadeInShader) {
      player->ApplyEffectShader(forms.vanillaFadeInShader, 0.22f);
    }
    if (forms.vanillaTeleportArt) {
      player->ApplyArtObject(forms.vanillaTeleportArt, 0.30f);
    }
    fallbackSmokeCleanupTimer_ = kBlinkSmokeFadeCutSec;
  }

  void BlinkVfx::Tick(RE::PlayerCharacter* player, float dt) noexcept
  {
    if (fallbackSmokeCleanupTimer_ >= 0.0f) {
      fallbackSmokeCleanupTimer_ -= dt;
      if (fallbackSmokeCleanupTimer_ <= 0.0f) {
        fallbackSmokeCleanupTimer_ = -1.0f;
        StopFallbackSmokeShaders(player);
      }
    }
  }

  void BlinkVfx::StopAll(RE::PlayerCharacter* player) noexcept
  {
    fallbackSmokeCleanupTimer_ = -1.0f;
    const auto& forms          = StealthForms::Get();
    if (forms.blinkWarpInImod) {
      RE::ImageSpaceModifierInstanceForm::Stop(forms.blinkWarpInImod);
    }
    if (forms.blinkWarpOutImod) {
      RE::ImageSpaceModifierInstanceForm::Stop(forms.blinkWarpOutImod);
    }
    StopFallbackSmokeShaders(player);
  }

  void BlinkVfx::SpawnSlashVfx(RE::PlayerCharacter* player, RE::Actor* target)
  {
    if (!player || !target) return;
    auto* cell = target->GetParentCell();
    if (!cell) return;

    RE::NiPoint3 at = target->GetPosition();
    at.z += 90.0f;
    if (auto* root = target->Get3D()) {
      if (auto* node = root->GetObjectByName("NPC Spine2 [Spn2]")) {
        at = node->world.translate;
      }
    }

    constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
    const float     yaw       = player->GetAngleZ();
    for (const auto& entry : kSlashVfxEntries) {
      const auto rot = SwingRotation(yaw, entry.pitchDeg * kDegToRad, entry.rollDeg * kDegToRad);
      (void)RE::BSTempEffectParticle::Spawn(cell, 1.35f, entry.model, rot, at, entry.scale, 7, nullptr);
    }
  }
}  // namespace SITD::Engine
