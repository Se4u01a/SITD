#pragma once

#include <cstdint>

namespace RE
{
  class BGSArtObject;
  class BGSKeyword;
  class BGSSoundCategory;
  class BGSSoundDescriptorForm;
  class TESEffectShader;
  class TESGlobal;
  class TESIdleForm;
  class TESImageSpaceModifier;
}

namespace SITD::Engine
{
  struct StealthFormCache
  {
    // Skyrim.esm form IDs used by runtime subsystems and save cleanup.
    static constexpr RE::FormID kShroudShadowShaderId   = 0x00081180u;  // DA02ArmorShadow
    static constexpr RE::FormID kPairedBackstabIdleId   = 0x000F465Au;  // pa_1HMKillMoveBackStab
    static constexpr RE::FormID kActorTypeNpcKeywordId  = 0x00013794u;  // ActorTypeNPC
    static constexpr RE::FormID kShroudEnterSoundId     = 0x0010F720u;  // MAGPerkShadowWarriorFire2D
    static constexpr RE::FormID kBlinkFallbackSoundId   = 0x0003F3D7u;  // VOCShoutFXSprintFireSD
    static constexpr RE::FormID kAmbushSneakHitSoundId  = 0x000C06CEu;  // UISneakAttack
    static constexpr RE::FormID kVanillaSlashSoundId    = 0x000DAB81u;  // NPCKillSlash
    static constexpr RE::FormID kSlowMoSoundId          = 0x000ADE24u;  // VOCShoutFXSlowTimeIn
    static constexpr RE::FormID kVanillaTeleportArtId   = 0x000EC353u;  // TimeTeleportTargetFX
    static constexpr RE::FormID kVanillaFadeInShaderId  = 0x000EC354u;  // TimeFadeIn01FXS
    static constexpr RE::FormID kVanillaFadeOutShaderId = 0x000EC355u;  // TimeFadeOut01FXS
    static constexpr RE::FormID kVanillaShadowBurstId   = 0x000F4575u;  // ShadowmereTransFXS
    static constexpr RE::FormID kAudioCatAmbId          = 0x0007F80Bu;  // AudioCategoryAMB
    static constexpr RE::FormID kAudioCatAmbrId         = 0x00071E63u;  // AudioCategoryAMBr
    static constexpr RE::FormID kAudioCatKillMoveId     = 0x000EA51Fu;  // AudioCategoryNPCKillMove

    // Internal minimal ESL plugin (ShadowsInTheDarkness.esl, master: Skyrim.esm only).
    static constexpr auto       kInternalPluginName     = "ShadowsInTheDarkness.esl";
    static constexpr RE::FormID kBlinkSummonArtLocalId  = 0x000800u;  // SITD_BlinkSummonArt
    static constexpr RE::FormID kBlinkWarpInImodLocalId = 0x000801u;  // SITD_BlinkWarpInImod
    static constexpr RE::FormID kBlinkWarpOutImodLocalId = 0x000802u; // SITD_BlinkWarpOutImod

    // Skyrim.esm cached pointers.
    RE::BGSKeyword*             actorTypeNpcKeyword{nullptr};
    RE::TESIdleForm*            pairedBackstabIdle{nullptr};
    RE::TESEffectShader*        shroudShadowShader{nullptr};
    RE::BGSSoundDescriptorForm* shroudEnterSound{nullptr};
    RE::BGSSoundDescriptorForm* blinkFallbackSound{nullptr};
    RE::BGSSoundDescriptorForm* ambushSneakHitSound{nullptr};
    RE::BGSSoundDescriptorForm* vanillaSlashSound{nullptr};
    RE::BGSSoundDescriptorForm* slowMoSound{nullptr};
    RE::BGSArtObject*           vanillaTeleportArt{nullptr};
    RE::TESEffectShader*        vanillaFadeInShader{nullptr};
    RE::TESEffectShader*        vanillaFadeOutShader{nullptr};
    RE::TESEffectShader*        vanillaShadowBurst{nullptr};
    RE::BGSSoundCategory*       audioCatAmb{nullptr};
    RE::BGSSoundCategory*       audioCatAmbr{nullptr};
    RE::BGSSoundCategory*       audioCatKillMove{nullptr};

    // Optional external mod forms.
    RE::BGSSoundDescriptorForm* ssexSlashSound{nullptr};
    RE::TESGlobal*              stbStealthPointsGlobal{nullptr};

    // Internal ShadowsInTheDarkness.esl Shadow Blink VFX forms.
    RE::BGSArtObject*           blinkSummonArt{nullptr};
    RE::TESImageSpaceModifier*  blinkWarpInImod{nullptr};
    RE::TESImageSpaceModifier*  blinkWarpOutImod{nullptr};
    bool                        hasInternalBlinkVfx{false};
    bool                        initialized{false};
  };

  class StealthForms
  {
  public:
    static void                    Initialize() noexcept;
    [[nodiscard]] static const StealthFormCache& Get() noexcept;
    [[nodiscard]] static float     ReadStbStealthPoints() noexcept;
  };
}  // namespace SITD::Engine
