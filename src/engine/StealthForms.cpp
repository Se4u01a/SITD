#include "PCH.h"
#include "engine/StealthForms.h"

namespace SITD::Engine
{
  namespace
  {
    StealthFormCache g_forms{};
  }

  void StealthForms::Initialize() noexcept
  {
    if (g_forms.initialized) {
      return;
    }

    g_forms.actorTypeNpcKeyword  = RE::TESForm::LookupByID<RE::BGSKeyword>(StealthFormCache::kActorTypeNpcKeywordId);
    g_forms.pairedBackstabIdle   = RE::TESForm::LookupByID<RE::TESIdleForm>(StealthFormCache::kPairedBackstabIdleId);
    g_forms.shroudShadowShader   = RE::TESForm::LookupByID<RE::TESEffectShader>(StealthFormCache::kShroudShadowShaderId);
    g_forms.shroudEnterSound     = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(StealthFormCache::kShroudEnterSoundId);
    g_forms.blinkFallbackSound   = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(StealthFormCache::kBlinkFallbackSoundId);
    g_forms.ambushSneakHitSound  = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(StealthFormCache::kAmbushSneakHitSoundId);
    g_forms.vanillaSlashSound    = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(StealthFormCache::kVanillaSlashSoundId);
    g_forms.slowMoSound          = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(StealthFormCache::kSlowMoSoundId);
    g_forms.vanillaTeleportArt   = RE::TESForm::LookupByID<RE::BGSArtObject>(StealthFormCache::kVanillaTeleportArtId);
    g_forms.vanillaFadeInShader  = RE::TESForm::LookupByID<RE::TESEffectShader>(StealthFormCache::kVanillaFadeInShaderId);
    g_forms.vanillaFadeOutShader = RE::TESForm::LookupByID<RE::TESEffectShader>(StealthFormCache::kVanillaFadeOutShaderId);
    g_forms.vanillaShadowBurst   = RE::TESForm::LookupByID<RE::TESEffectShader>(StealthFormCache::kVanillaShadowBurstId);
    g_forms.audioCatAmb          = RE::TESForm::LookupByID<RE::BGSSoundCategory>(StealthFormCache::kAudioCatAmbId);
    g_forms.audioCatAmbr         = RE::TESForm::LookupByID<RE::BGSSoundCategory>(StealthFormCache::kAudioCatAmbrId);
    g_forms.audioCatKillMove     = RE::TESForm::LookupByID<RE::BGSSoundCategory>(StealthFormCache::kAudioCatKillMoveId);

    if (auto* data = RE::TESDataHandler::GetSingleton()) {
      g_forms.ssexSlashSound = data->LookupForm<RE::BGSSoundDescriptorForm>(0x000802u, "separated Slash Effects X.esp");
      g_forms.stbStealthPointsGlobal = data->LookupForm<RE::TESGlobal>(0x017AA9u, "STB.esp");

      g_forms.blinkSummonArt = data->LookupForm<RE::BGSArtObject>(
        StealthFormCache::kBlinkSummonArtLocalId, StealthFormCache::kInternalPluginName);
      g_forms.blinkWarpInImod = data->LookupForm<RE::TESImageSpaceModifier>(
        StealthFormCache::kBlinkWarpInImodLocalId, StealthFormCache::kInternalPluginName);
      g_forms.blinkWarpOutImod = data->LookupForm<RE::TESImageSpaceModifier>(
        StealthFormCache::kBlinkWarpOutImodLocalId, StealthFormCache::kInternalPluginName);
    }

    g_forms.hasInternalBlinkVfx =
      (g_forms.blinkSummonArt != nullptr) && (g_forms.blinkWarpInImod != nullptr) && (g_forms.blinkWarpOutImod != nullptr);
    g_forms.initialized = true;

    if (g_forms.hasInternalBlinkVfx) {
      logger::info(
        "Loaded internal Shadow Blink VFX from '{}' (ARTO=0x{:08X}, IMAD_In=0x{:08X}, IMAD_Out=0x{:08X})",
        StealthFormCache::kInternalPluginName,
        g_forms.blinkSummonArt->GetFormID(),
        g_forms.blinkWarpInImod->GetFormID(),
        g_forms.blinkWarpOutImod->GetFormID());
    } else {
      logger::warn(
        "Internal plugin '{}' is not active in load order; Shadow Blink VFX will use vanilla dark-smoke fallback",
        StealthFormCache::kInternalPluginName);
    }
  }

  const StealthFormCache& StealthForms::Get() noexcept
  {
    return g_forms;
  }

  float StealthForms::ReadStbStealthPoints() noexcept
  {
    return g_forms.stbStealthPointsGlobal ? g_forms.stbStealthPointsGlobal->value : -1.0f;
  }
}  // namespace SITD::Engine
