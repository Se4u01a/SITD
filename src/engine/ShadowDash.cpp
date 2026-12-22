#include "PCH.h"
#include "engine/ShadowDash.h"

#include "domain/DetectionFormula.h"
#include "engine/PhantomVisualAdapter.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <numbers>

namespace SITD::Engine
{
  namespace
  {
    constexpr float        kFovDecayDurationSec    = 0.22f;
    constexpr float        kHitstopScale           = 0.03f;
    constexpr float        kRecoveryExitDelaySec   = 0.18f;
    constexpr float        kBlinkSmokeFadeCutSec   = 0.25f;  // Stop ShadowmereTransFXS / TimeFade emitters quickly so smoke dissipates within ~1.0s
    constexpr float        kAmbushAudioDuckTailSec = 0.65f;  // Keep ambient wind muted briefly across teleport & paired exit before smooth fade-in
    constexpr float        kBackstabTimeoutSec     = 0.85f;
    constexpr float        kPairedTimeoutSec       = 4.20f;
    constexpr float        kFaceTrackDurationSec   = 0.14f;
    constexpr float        kGuaranteedHitDelaySec  = 0.14f;
    constexpr RE::FormID   kPairedBackstabIdleId   = 0x000F465Au;  // Skyrim.esm pa_1HMKillMoveBackStab (zero CTDA conditions)
    constexpr RE::FormID   kActorTypeNpcKeywordId  = 0x00013794u;  // Skyrim.esm ActorTypeNPC
    constexpr auto         kShadowAmbushGraphVar   = "bSITD_ShadowAmbush";
    constexpr RE::FormID   kShroudEnterSoundId     = 0x0010F720u;  // Skyrim.esm MAGPerkShadowWarriorFire2D (classic Shroud of Shadow entry sound)
    constexpr RE::FormID   kBlinkFallbackSoundId   = 0x0003F3D7u;  // Skyrim.esm VOCShoutFXSprintFireSD (fallback if embedded WAVs are missing)
    constexpr RE::FormID   kAmbushSneakHitSoundId  = 0x000C06CEu;  // Skyrim.esm UISneakAttack (2D crisp sneak-attack impact stinger)
    constexpr auto         kBlinkInWavPath         = "Sound\\fx\\ShadowsInTheDarkness\\ShadowBlinkIn.wav";
    constexpr auto         kBlinkOutWavPath        = "Sound\\fx\\ShadowsInTheDarkness\\ShadowBlinkOut.wav";
    constexpr RE::FormID   kVanillaTeleportArtId   = 0x000EC353u;  // Skyrim.esm TimeTeleportTargetFX
    constexpr RE::FormID   kVanillaFadeInShaderId  = 0x000EC354u;  // Skyrim.esm TimeFadeIn01FXS
    constexpr RE::FormID   kVanillaFadeOutShaderId = 0x000EC355u;  // Skyrim.esm TimeFadeOut01FXS
    constexpr RE::FormID   kVanillaShadowBurstId   = 0x000F4575u;  // Skyrim.esm ShadowmereTransFXS (dark inky smoke, ambientSound=0)
    constexpr RE::FormID   kStbStealthPointsGlobal = 0x00017AA9u;  // STB.esp aaMZgv_StealthPoints

    // --- SE 1.5.97 KillActorHandler hook (suppresses instant-kill during our paired backstab, triggers real MeleeHit instead) ---
    using KillActorExecuteFn = bool (*)(void* self, RE::Actor* victim, const RE::BSFixedString& event);
    REL::Relocation<KillActorExecuteFn>  g_origKillActorExecute;
    bool                                 g_killActorHookInstalled{false};
    std::atomic<RE::FormID>              g_pairedVictimFormId{0u};
    std::function<void(RE::ActorHandle)> g_onPairedStabFrame{};

    // --- SE 1.5.97 ModifyAnimationUpdateData (vtable slot 0x79) hooks for synchronized 2x paired animation speed ---
    // Verified: PlayerCharacter::ModifyAnimationUpdateData calls Actor::ModifyAnimationUpdateData directly (not via Character vtable),
    // so hooking VTABLE_PlayerCharacter[0] slot 0x79 and VTABLE_Character[0] slot 0x79 scales both participants in lockstep without double-scaling.
    using ModifyAnimUpdateFn = void (*)(RE::Actor* self, RE::BSAnimationUpdateData& data);
    REL::Relocation<ModifyAnimUpdateFn> g_origPlayerModifyAnimUpdate;
    REL::Relocation<ModifyAnimUpdateFn> g_origCharModifyAnimUpdate;
    bool                                g_animSpeedHooksInstalled{false};
    std::atomic<RE::FormID>             g_speedBoostVictimFormId{0u};
    std::atomic<float>                  g_speedBoostMult{1.0f};
    std::atomic<bool>                   g_localHitstopActive{false};
    std::atomic<RE::FormID>             g_localHitstopTargetId{0u};
    RE::BSSoundHandle                   g_shroudEnterSoundHandle{};
    RE::BSSoundHandle                   g_blinkInSoundHandle{};
    RE::BSSoundHandle                   g_blinkOutSoundHandle{};
    RE::BSResource::ID                  g_blinkInWavId{};
    RE::BSResource::ID                  g_blinkOutWavId{};
    bool                                g_blinkWavsInitialized{false};
    bool                                g_loggedMissingBlinkWav{false};

    void PlayerModifyAnimUpdateThunk(RE::Actor* self, RE::BSAnimationUpdateData& data)
    {
      g_origPlayerModifyAnimUpdate(self, data);
      if (g_localHitstopActive.load(std::memory_order_acquire)) {
        data.deltaTime *= kHitstopScale;
        return;
      }
      if (g_speedBoostVictimFormId.load(std::memory_order_acquire) != 0u) {
        const float mult = g_speedBoostMult.load(std::memory_order_relaxed);
        if (std::isfinite(mult) && std::fabs(mult - 1.0f) > 1e-2f) {
          data.deltaTime *= mult;
        }
      }
    }

    void CharModifyAnimUpdateThunk(RE::Actor* self, RE::BSAnimationUpdateData& data)
    {
      g_origCharModifyAnimUpdate(self, data);
      if (g_localHitstopActive.load(std::memory_order_acquire)) {
        const RE::FormID hsTarget = g_localHitstopTargetId.load(std::memory_order_acquire);
        if (hsTarget != 0u && self && self->GetFormID() == hsTarget) {
          data.deltaTime *= kHitstopScale;
          return;
        }
      }
      const RE::FormID targetId = g_speedBoostVictimFormId.load(std::memory_order_acquire);
      if (targetId != 0u && self && self->GetFormID() == targetId) {
        const float mult = g_speedBoostMult.load(std::memory_order_relaxed);
        if (std::isfinite(mult) && std::fabs(mult - 1.0f) > 1e-2f) {
          data.deltaTime *= mult;
        }
      }
    }

    void NeutralizeKillMoveDeathState(RE::Actor* victim) noexcept
    {
      if (!victim) return;
      victim->GetActorRuntimeData().myKiller.reset();
      if (auto* proc = victim->GetActorRuntimeData().currentProcess; proc && proc->middleHigh) {
        proc->middleHigh->unk2F8            = 0;
        proc->middleHigh->deferredKillTimer = 0.0f;
        proc->middleHigh->inDeferredKill    = false;
      }
    }

    void ForceExitPairedIdle(RE::PlayerCharacter* player, RE::Actor* victim, bool staggerVictim)
    {
      if (player) {
        player->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);
        if (auto* proc = player->GetActorRuntimeData().currentProcess) {
          if (proc->middleHigh) {
            proc->middleHigh->killMoveTimer = 0.0f;
          }
          proc->StopCurrentIdle(player, true);
        }
        (void)player->NotifyAnimationGraph("IdleStop");
      }

      if (victim) {
        NeutralizeKillMoveDeathState(victim);
        victim->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);
        if (auto* proc = victim->GetActorRuntimeData().currentProcess) {
          if (proc->middleHigh) {
            proc->middleHigh->killMoveTimer = 0.0f;
          }
          proc->StopCurrentIdle(victim, true);
        }
        (void)victim->NotifyAnimationGraph("IdleStop");
        if (staggerVictim && !victim->IsDead()) {
          (void)victim->SetGraphVariableFloat("staggerMagnitude", 0.80f);
          (void)victim->NotifyAnimationGraph("staggerStart");
        }
      }
    }

    bool KillActorExecuteThunk(void* self, RE::Actor* victim, const RE::BSFixedString& event)
    {
      const RE::FormID expected = g_pairedVictimFormId.load(std::memory_order_acquire);
      if (expected != 0u && victim && victim->GetFormID() == expected) {
        if (g_pairedVictimFormId.exchange(0u, std::memory_order_acq_rel) == expected) {
          // Immediately clear myKiller & deferredKill flags so neither KillActor nor KillMoveEnd (SE ID 37660) kills!
          NeutralizeKillMoveDeathState(victim);
          const auto victimHandle = victim->GetHandle();
          if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask([victimHandle]() {
              if (g_onPairedStabFrame) {
                g_onPairedStabFrame(victimHandle);
              }
            });
          }
          return true;
        }
      }
      return g_origKillActorExecute(self, victim, event);
    }

    // Invokes SkyrimSE.exe's native melee hit function (REL::ID(37673), identical to IssenFramework::RealHit).
    // Routes through HitData::Populate (our AmbushSystem), STB.dll Crit::ProcessPhysCrit (+0x3C0), and Actor::ProcessHit!
    void TriggerRealMeleeHit(RE::PlayerCharacter* player, RE::Actor* target)
    {
      if (!player || !target || target->IsDead()) return;
      if (!REL::Module::IsSE()) return;

      using MeleeHitFn = void (*)(RE::Actor* attacker, RE::Actor* target, RE::Projectile* projectile, bool leftHand);
      static REL::Relocation<MeleeHitFn> meleeHit{REL::ID(37673)};
      meleeHit(player, target, nullptr, false);
    }

    float ReadStbStealthPoints() noexcept
    {
      auto* data = RE::TESDataHandler::GetSingleton();
      if (!data) return -1.0f;
      if (const auto* glob = data->LookupForm<RE::TESGlobal>(kStbStealthPointsGlobal, "STB.esp")) {
        return glob->value;
      }
      return -1.0f;
    }

    bool IsHumanoidNpc(RE::Actor* actor) noexcept
    {
      if (!actor) return false;
      auto* kw = RE::TESForm::LookupByID<RE::BGSKeyword>(kActorTypeNpcKeywordId);
      return kw ? actor->HasKeyword(kw) : false;
    }

    struct SlashVfxEntry
    {
      const char* model;
      float       scale;
      float       rollDeg;
      float       pitchDeg;
    };

    // Proven separated Slash Effects X .nif burst (same set used by IssenFramework); no-ops cleanly if uninstalled.
    constexpr std::array<SlashVfxEntry, 6> kSlashVfxEntries = {{
      {"effects\\impacteffects\\AP05\\ssex_StandardSlash.nif", 1.00f, 0.0f, 90.0f},
      {"effects\\impacteffects\\AP05\\ssex_specialslash.nif", 1.00f, 0.0f, 90.0f},
      {"effects\\impacteffects\\AP05\\ssex_SparksSlash.nif", 1.00f, 0.0f, 0.0f},
      {"effects\\impacteffects\\AP05\\ssex_SlashImpact.nif", 0.95f, 0.0f, 0.0f},
      {"effects\\impacteffects\\AP05\\ssex_Sparks.nif", 0.95f, 0.0f, 0.0f},
      {"effects\\impacteffects\\AP05\\ssex_Glow.nif", 0.90f, 0.0f, 0.0f},
    }};

    float SmoothStep(float x) noexcept
    {
      x = std::clamp(x, 0.0f, 1.0f);
      return x * x * (3.0f - 2.0f * x);
    }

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

    void PlaySoundDescriptorAtPos(RE::BGSSoundDescriptorForm* sound, const RE::NiPoint3* pos)
    {
      auto* audio = RE::BSAudioManager::GetSingleton();
      if (!audio || !sound) return;

      RE::BSSoundHandle handle{};
      if (!audio->GetSoundHandle(handle, sound)) {
        return;
      }
      if (pos) {
        handle.SetPosition(*pos);
      }
      (void)handle.Play();
    }

    void PlaySoundByFormId(RE::FormID fid, const RE::NiPoint3* pos = nullptr)
    {
      if (auto* sound = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(fid)) {
        PlaySoundDescriptorAtPos(sound, pos);
      }
    }

    void PlaySoundDescriptorAt(RE::BGSSoundDescriptorForm* sound, RE::TESObjectREFR* at)
    {
      auto* audio = RE::BSAudioManager::GetSingleton();
      if (!audio || !sound) return;

      RE::BSSoundHandle handle{};
      if (!audio->GetSoundHandle(handle, sound)) {
        return;
      }
      if (at) {
        handle.SetPosition(at->GetPosition());
        if (auto* node = at->Get3D()) {
          handle.SetObjectToFollow(node);
        }
      }
      (void)handle.Play();
    }

    void StopBlinkSmokeShaders(RE::PlayerCharacter* player) noexcept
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
        if (fid == kVanillaShadowBurstId || fid == kVanillaFadeInShaderId || fid == kVanillaFadeOutShaderId) {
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

    void PlayEmbeddedBlinkWav(
      const RE::BSResource::ID& wavId,
      const char*               wavPath,
      RE::BSSoundHandle&        handleSlot,
      const RE::NiPoint3&       pos,
      bool                      allowVanillaFallback)
    {
      auto* audio = RE::BSAudioManager::GetSingleton();
      if (!audio) return;

      if (handleSlot.IsPlaying()) {
        (void)handleSlot.Stop();
      }

      if (g_blinkWavsInitialized) {
        audio->GetSoundHandleByFile(handleSlot, wavId, 0x1Au, 100u);
        if (handleSlot.IsValid()) {
          handleSlot.SetVolume(1.0f);
          handleSlot.SetPosition(pos);
          (void)handleSlot.Play();
          return;
        }
        if (!g_loggedMissingBlinkWav) {
          g_loggedMissingBlinkWav = true;
          logger::warn("ShadowBlink embedded WAV '{}' failed to load (expected under Data\\Sound); using vanilla fallback", wavPath);
        }
      }

      if (allowVanillaFallback) {
        PlaySoundByFormId(kBlinkFallbackSoundId, &pos);
      }
    }

    void PlayBlinkOriginEffects(RE::PlayerCharacter* player, const RE::NiPoint3& originPos, bool playSound)
    {
      if (!player) return;

      // Built-in standalone vanilla Skyrim.esm dark shadow-smoke teleport vanish VFX (zero external mod dependencies).
      StopBlinkSmokeShaders(player);
      if (auto* shadowBurst = RE::TESForm::LookupByID<RE::TESEffectShader>(kVanillaShadowBurstId)) {
        player->ApplyEffectShader(shadowBurst, 0.35f);
      }
      if (auto* fadeOut = RE::TESForm::LookupByID<RE::TESEffectShader>(kVanillaFadeOutShaderId)) {
        player->ApplyEffectShader(fadeOut, 0.25f);
      }
      if (auto* tpArt = RE::TESForm::LookupByID<RE::BGSArtObject>(kVanillaTeleportArtId)) {
        player->ApplyArtObject(tpArt, 0.40f);
      }

      if (playSound) {
        PlayEmbeddedBlinkWav(g_blinkInWavId, kBlinkInWavPath, g_blinkInSoundHandle, originPos, true);
      }
    }

    void PlayBlinkArrivalEffects(RE::PlayerCharacter* player, const RE::NiPoint3& arrivalPos, bool playSound)
    {
      if (!player) return;

      // Short dark shadow-smoke arrival burst; emitters are cut after kBlinkSmokeFadeCutSec (0.25s) so smoke clears in <= 1.0s.
      StopBlinkSmokeShaders(player);
      if (auto* shadowBurst = RE::TESForm::LookupByID<RE::TESEffectShader>(kVanillaShadowBurstId)) {
        player->ApplyEffectShader(shadowBurst, 0.25f);
      }
      if (auto* fadeIn = RE::TESForm::LookupByID<RE::TESEffectShader>(kVanillaFadeInShaderId)) {
        player->ApplyEffectShader(fadeIn, 0.22f);
      }
      if (auto* tpArt = RE::TESForm::LookupByID<RE::BGSArtObject>(kVanillaTeleportArtId)) {
        player->ApplyArtObject(tpArt, 0.30f);
      }

      if (playSound) {
        PlayEmbeddedBlinkWav(g_blinkOutWavId, kBlinkOutWavPath, g_blinkOutSoundHandle, arrivalPos, false);
      }
    }

    void PlaySlashSoundAt(RE::TESObjectREFR* at)
    {
      auto* data = RE::TESDataHandler::GetSingleton();
      if (!data) return;

      // Prefer separated Slash Effects X slash sound, fall back to vanilla NPCKillSlash.
      auto* sound = data->LookupForm<RE::BGSSoundDescriptorForm>(0x000802, "separated Slash Effects X.esp");
      if (!sound) {
        sound = data->LookupForm<RE::BGSSoundDescriptorForm>(0x0DAB81, "Skyrim.esm");
      }
      PlaySoundDescriptorAt(sound, at);
    }

    void PlaySlowMoSoundAt(RE::TESObjectREFR* at)
    {
      auto* data = RE::TESDataHandler::GetSingleton();
      if (!data) return;

      // Vanilla VOCShoutFXSlowTimeIn.
      if (auto* sound = data->LookupForm<RE::BGSSoundDescriptorForm>(0x0ADE24, "Skyrim.esm")) {
        PlaySoundDescriptorAt(sound, at);
      }
    }

    void SpawnSlashVfx(RE::PlayerCharacter* player, RE::Actor* target)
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

    bool CastClearRay(
      RE::bhkWorld*       world,
      const RE::NiPoint3& fromWorld,
      const RE::NiPoint3& toWorld,
      RE::Actor*          ignoreA,
      RE::Actor*          ignoreB,
      float&              outHitFraction)
    {
      outHitFraction = 1.0f;
      if (!world) {
        return true;
      }

      const float worldScale = RE::bhkWorld::GetWorldScale();

      RE::bhkPickData pick{};
      pick.rayInput.from = RE::hkVector4(fromWorld.x * worldScale, fromWorld.y * worldScale, fromWorld.z * worldScale, 0.0f);
      pick.rayInput.to   = RE::hkVector4(toWorld.x * worldScale, toWorld.y * worldScale, toWorld.z * worldScale, 0.0f);
      pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
      pick.ray = pick.rayInput.to - pick.rayInput.from;

      {
        RE::BSReadLockGuard lock(world->worldLock);
        world->PickObject(pick);
      }

      if (!pick.rayOutput.HasHit() || !pick.rayOutput.rootCollidable) {
        return true;
      }

      if (const auto* hitRef = RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable)) {
        if (hitRef == ignoreA || hitRef == ignoreB) {
          return true;
        }
      }

      outHitFraction = std::clamp(pick.rayOutput.hitFraction, 0.0f, 1.0f);
      return false;
    }

    bool HasClearSegment(
      RE::bhkWorld*       world,
      const RE::NiPoint3& fromWorld,
      const RE::NiPoint3& toWorld,
      RE::Actor*          ignoreA,
      RE::Actor*          ignoreB)
    {
      float hitFrac = 1.0f;
      return CastClearRay(world, fromWorld, toWorld, ignoreA, ignoreB, hitFrac);
    }

    bool SampleGroundForDash(
      RE::bhkWorld* world,
      float         x,
      float         y,
      float         refZ,
      float&        outZ)
    {
      if (!world) {
        outZ = refZ;
        return true;
      }

      const float worldScale = RE::bhkWorld::GetWorldScale();
      const float fromZ      = refZ + 70.0f;
      const float toZ        = refZ - 90.0f;

      RE::bhkPickData pick{};
      pick.rayInput.from = RE::hkVector4(x * worldScale, y * worldScale, fromZ * worldScale, 0.0f);
      pick.rayInput.to   = RE::hkVector4(x * worldScale, y * worldScale, toZ * worldScale, 0.0f);
      pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
      pick.ray = pick.rayInput.to - pick.rayInput.from;

      {
        RE::BSReadLockGuard lock(world->worldLock);
        world->PickObject(pick);
      }

      if (!pick.rayOutput.HasHit()) {
        return false;
      }

      const float hitZ = fromZ + (toZ - fromZ) * pick.rayOutput.hitFraction;
      if (!std::isfinite(hitZ) || std::fabs(hitZ - refZ) > 75.0f) {
        return false;
      }

      outZ = hitZ + 2.0f;
      return true;
    }

    bool ProbeSafeDestination(
      RE::bhkWorld*       world,
      const RE::NiPoint3& playerPos,
      const RE::NiPoint3& targetPos,
      const Domain::Vec3& candidate,
      RE::Actor*          player,
      RE::Actor*          target,
      RE::NiPoint3&       outPos)
    {
      if (!std::isfinite(candidate.x) || !std::isfinite(candidate.y) || !std::isfinite(candidate.z)) {
        return false;
      }

      const RE::NiPoint3 targetWaist{targetPos.x, targetPos.y, targetPos.z + 45.0f};
      const RE::NiPoint3 candWaist{candidate.x, candidate.y, targetPos.z + 45.0f};
      if (!HasClearSegment(world, targetWaist, candWaist, player, target)) {
        return false;
      }

      const RE::NiPoint3 targetChest{targetPos.x, targetPos.y, targetPos.z + 90.0f};
      const RE::NiPoint3 candChest{candidate.x, candidate.y, targetPos.z + 90.0f};
      if (!HasClearSegment(world, targetChest, candChest, player, target)) {
        return false;
      }

      const RE::NiPoint3 playerChest{playerPos.x, playerPos.y, playerPos.z + 70.0f};
      if (!HasClearSegment(world, playerChest, candChest, player, target)) {
        return false;
      }

      float groundZ = targetPos.z;
      if (!SampleGroundForDash(world, candidate.x, candidate.y, targetPos.z, groundZ)) {
        return false;
      }

      const RE::NiPoint3 lowPt{candidate.x, candidate.y, groundZ + 25.0f};
      const RE::NiPoint3 highPt{candidate.x, candidate.y, groundZ + 120.0f};
      if (!HasClearSegment(world, lowPt, highPt, player, target)) {
        return false;
      }

      outPos = RE::NiPoint3{candidate.x, candidate.y, groundZ};
      return true;
    }

    void ApplyPlayerYawAndCamera(RE::PlayerCharacter* player, float yawRad)
    {
      player->SetAngle(RE::NiPoint3{player->GetAngleX(), 0.0f, yawRad});
      if (auto* cam = RE::PlayerCamera::GetSingleton(); cam && cam->IsInThirdPerson()) {
        if (auto* tps = static_cast<RE::ThirdPersonState*>(cam->currentState.get()); tps && !tps->freeRotationEnabled) {
          tps->freeRotation.x = 0.0f;
        }
        cam->UpdateYaw();
      }
    }
  }  // namespace

  bool ShadowDash::InstallHooks()
  {
    if (g_killActorHookInstalled) {
      return true;
    }
    if (!REL::Module::IsSE()) {
      logger::warn("ShadowDash: KillActorHandler vtable hook is currently verified for Skyrim SE 1.5.97 only");
      return false;
    }

    // Verified directly from SkyrimSE.exe 1.5.97:
    //   KillActorHandler vtable = REL::ID(263323) (+0x1672170), slot 1 ExecuteHandler = REL::ID(41757) (+0x07217B0).
    REL::Relocation<std::uintptr_t> vtbl{REL::ID(263323)};
    const std::uintptr_t            expectedSlot1 = REL::ID(41757).address();
    const std::uintptr_t            actualSlot1   = *reinterpret_cast<const std::uintptr_t*>(vtbl.address() + sizeof(std::uintptr_t));
    if (actualSlot1 != expectedSlot1) {
      logger::error(
        "ShadowDash: KillActorHandler vtable slot 1 mismatch (expected {:X}, got {:X}); non-lethal paired backstab disabled",
        expectedSlot1,
        actualSlot1);
      return false;
    }

    g_origKillActorExecute   = vtbl.write_vfunc(1, KillActorExecuteThunk);
    g_killActorHookInstalled = true;
    logger::info("Installed non-lethal paired backstab hook on KillActorHandler (SE ID 263323/41757)");

    if (!g_animSpeedHooksInstalled) {
      REL::Relocation<std::uintptr_t> playerVtbl{RE::VTABLE_PlayerCharacter[0]};
      REL::Relocation<std::uintptr_t> charVtbl{RE::VTABLE_Character[0]};
      g_origPlayerModifyAnimUpdate = playerVtbl.write_vfunc(0x79, PlayerModifyAnimUpdateThunk);
      g_origCharModifyAnimUpdate   = charVtbl.write_vfunc(0x79, CharModifyAnimUpdateThunk);
      g_animSpeedHooksInstalled    = true;
      logger::info("Installed synchronized paired animation speed hooks on ModifyAnimationUpdateData (slot 0x79)");
    }

    if (!g_blinkWavsInitialized) {
      g_blinkInWavId.GenerateFromPath(kBlinkInWavPath);
      g_blinkOutWavId.GenerateFromPath(kBlinkOutWavPath);
      g_blinkWavsInitialized = true;
      logger::info("ShadowBlink standalone VFX + embedded WAV audio initialized ('{}', '{}')", kBlinkInWavPath, kBlinkOutWavPath);
    }
    return true;
  }

  void ShadowDash::PlayShroudEnterSound(RE::PlayerCharacter* player, const Domain::OpenStealthConfig& config) noexcept
  {
    if (!config.shroudEnterSound || !player) {
      return;
    }
    if (g_shroudEnterSoundHandle.IsPlaying()) {
      (void)g_shroudEnterSoundHandle.Stop();
    }
    auto* audio = RE::BSAudioManager::GetSingleton();
    auto* sound = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(kShroudEnterSoundId);
    if (!audio || !sound) {
      return;
    }
    // MAGPerkShadowWarriorFire2D (0x0010F720) uses ONAM=SOMStereoRad02100_verb (3D radial output model!),
    // so it MUST be positioned at the player and follow player's 3D node (identical to ShaderReferenceEffect::Init at 0x55EFD8).
    if (audio->GetSoundHandle(g_shroudEnterSoundHandle, sound, 0x10u)) {
      g_shroudEnterSoundHandle.SetPosition(player->GetPosition());
      if (auto* node = player->Get3D()) {
        g_shroudEnterSoundHandle.SetObjectToFollow(node);
      }
      (void)g_shroudEnterSoundHandle.Play();
    }
  }

  void ShadowDash::SetCollisions(RE::PlayerCharacter* player, bool off) noexcept
  {
    if (off == collisionsOff_ || !player) {
      return;
    }
    auto* controller = player->GetCharController();
    if (!controller) {
      return;
    }

    if (off) {
      hadNoCharCollisions_ = controller->flags.all(RE::CHARACTER_FLAGS::kNoCharacterCollisions);
      hadNotPushable_      = controller->flags.all(RE::CHARACTER_FLAGS::kNotPushable);
      controller->flags.set(RE::CHARACTER_FLAGS::kNoCharacterCollisions);
      controller->flags.set(RE::CHARACTER_FLAGS::kNotPushable);
    } else {
      if (!hadNoCharCollisions_) {
        controller->flags.reset(RE::CHARACTER_FLAGS::kNoCharacterCollisions);
      }
      if (!hadNotPushable_) {
        controller->flags.reset(RE::CHARACTER_FLAGS::kNotPushable);
      }
    }
    collisionsOff_ = off;
  }

  void ShadowDash::SetFade(RE::PlayerCharacter* player, float fade) noexcept
  {
    if (!player) return;
    for (const bool fp : {false, true}) {
      if (auto* root = player->Get3D(fp)) {
        if (auto* node = root->AsFadeNode()) {
          node->GetRuntimeData().currentFade = fade;
        }
      }
    }
  }

  void ShadowDash::SetFovOffset(float desiredOffset) noexcept
  {
    const float safeDesired = std::isfinite(desiredOffset) ? std::clamp(desiredOffset, 0.0f, 30.0f) : 0.0f;
    const float delta       = safeDesired - fovApplied_;
    if (std::fabs(delta) < 1e-4f) {
      return;
    }

    if (auto* cam = RE::PlayerCamera::GetSingleton()) {
      auto& rd2 = cam->GetRuntimeData2();
      rd2.worldFOV += delta;
      rd2.firstPersonFOV += delta;
    }
    fovApplied_ = safeDesired;
  }

  void ShadowDash::RestoreFovOffset() noexcept
  {
    SetFovOffset(0.0f);
    fovPeak_         = 0.0f;
    fovDecaying_     = false;
    fovDecayStart_   = 0.0f;
    fovDecayElapsed_ = 0.0f;
  }

  void ShadowDash::ApplyWeaponSpeed(RE::PlayerCharacter* player, float mult) noexcept
  {
    RestoreWeaponSpeed(player);
    if (!player || !std::isfinite(mult) || std::fabs(mult - 1.0f) < 0.01f) {
      return;
    }

    auto* av = player->AsActorValueOwner();
    if (!av) return;

    const float current  = av->GetActorValue(RE::ActorValue::kWeaponSpeedMult);
    const float normal   = (std::isfinite(current) && current > 0.0f) ? current : 1.0f;
    const float target   = normal * std::clamp(mult, 0.5f, 3.5f);
    weaponSpeedDelta_    = target - current;
    weaponSpeedGraphVal_ = target;
    weaponSpeedTimer_    = 0.70f;

    av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kWeaponSpeedMult, weaponSpeedDelta_);
    (void)player->SetGraphVariableFloat("weaponSpeedMult", target);
  }

  void ShadowDash::RestoreWeaponSpeed(RE::PlayerCharacter* player) noexcept
  {
    weaponSpeedTimer_ = 0.0f;
    if (std::fabs(weaponSpeedDelta_) < 1e-4f) {
      weaponSpeedDelta_ = 0.0f;
      return;
    }

    auto* targetPlayer = player ? player : RE::PlayerCharacter::GetSingleton();
    if (targetPlayer) {
      if (auto* av = targetPlayer->AsActorValueOwner()) {
        av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kWeaponSpeedMult, -weaponSpeedDelta_);
        const float restored = av->GetActorValue(RE::ActorValue::kWeaponSpeedMult);
        (void)targetPlayer->SetGraphVariableFloat("weaponSpeedMult", restored > 0.0f ? restored : 1.0f);
      }
    }
    weaponSpeedDelta_    = 0.0f;
    weaponSpeedGraphVal_ = 1.0f;
  }

  void ShadowDash::SendBackstabEvent(RE::PlayerCharacter* player, const std::string& eventName) noexcept
  {
    if (!player) return;

    if (std::fabs(weaponSpeedDelta_) > 1e-4f) {
      (void)player->SetGraphVariableFloat("weaponSpeedMult", weaponSpeedGraphVal_);
    }

    bool started = false;
    if (!eventName.empty()) {
      started = player->NotifyAnimationGraph(RE::BSFixedString(eventName));
    }
    if (!started && eventName != "attackStart") {
      started = player->NotifyAnimationGraph("attackStart");
    }

    if (std::fabs(weaponSpeedDelta_) > 1e-4f) {
      (void)player->SetGraphVariableFloat("weaponSpeedMult", weaponSpeedGraphVal_);
    }

    logger::debug("ShadowDash fallback strike event '{}' {}", eventName, started ? "started" : "rejected");
  }

  void ShadowDash::StartSlowMo(RE::PlayerCharacter* player, const Domain::OpenStealthConfig& config) noexcept
  {
    if (!config.ambushSlowMo || config.ambushSlowWorld >= 0.99f) {
      return;
    }
    auto* vats = RE::VATS::GetSingleton();
    if (!vats || vats->mode != RE::VATS::VATS_MODE::kNone) {
      return;
    }

    slowActive_       = true;
    slowWorldTarget_  = std::clamp(config.ambushSlowWorld, 0.05f, 1.0f);
    slowPlayerTarget_ = std::clamp(config.ambushSlowPlayer, 0.20f, 2.0f);
    slowHoldSec_      = std::clamp(config.ambushSlowHold, 0.0f, 2.0f);
    slowEaseOutSec_   = std::clamp(config.ambushSlowEaseOut, 0.0f, 2.0f);
    slowReleaseStart_ = Clock::now();
    slowLastWorld_    = slowWorldTarget_;

    vats->SetMagicTimeSlowdown(slowWorldTarget_, slowPlayerTarget_);

    if (config.shadowDashSound) {
      PlaySlowMoSoundAt(player);
    }
  }

  void ShadowDash::UpdateSlowMo(bool holding) noexcept
  {
    auto*      vats = RE::VATS::GetSingleton();
    const auto now  = Clock::now();

    if (hitstopActive_) {
      if (now >= hitstopUntil_) {
        hitstopActive_ = false;
        g_localHitstopActive.store(false, std::memory_order_release);
        g_localHitstopTargetId.store(0u, std::memory_order_release);
        if (hitstopUsesVats_) {
          hitstopUsesVats_ = false;
          if (!slowActive_ && vats && std::fabs(vats->magicTimeSlowdown - kHitstopScale) < 1e-3f) {
            vats->SetMagicTimeSlowdown(0.0f, 1.0f);
          }
        }
      } else {
        if (hitstopUsesVats_ && vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
          vats->SetMagicTimeSlowdown(kHitstopScale, kHitstopScale);
          slowLastWorld_ = kHitstopScale;
        }
        if (slowActive_) {
          slowReleaseStart_ = now;
        }
        return;
      }
    }

    if (!slowActive_) {
      return;
    }

    if (!vats || vats->mode != RE::VATS::VATS_MODE::kNone) {
      slowActive_ = false;
      return;
    }

    if (std::fabs(vats->magicTimeSlowdown - slowLastWorld_) > 2e-3f && !holding) {
      slowActive_ = false;
      return;
    }

    if (holding) {
      slowReleaseStart_ = now;
      vats->SetMagicTimeSlowdown(slowWorldTarget_, slowPlayerTarget_);
      slowLastWorld_ = slowWorldTarget_;
      return;
    }

    const float elapsed = std::chrono::duration<float>(now - slowReleaseStart_).count();
    const float total   = slowHoldSec_ + slowEaseOutSec_;
    if (elapsed >= total) {
      EndSlowMoAndHitstop();
      return;
    }

    float k = 1.0f;
    if (elapsed >= slowHoldSec_) {
      k = (slowEaseOutSec_ > 1e-4f) ? (1.0f - SmoothStep((elapsed - slowHoldSec_) / slowEaseOutSec_)) : 0.0f;
    }

    const float worldScale  = std::lerp(1.0f, slowWorldTarget_, k);
    const float playerScale = std::lerp(1.0f, slowPlayerTarget_, k);
    vats->SetMagicTimeSlowdown(worldScale, playerScale);
    slowLastWorld_ = worldScale;
  }

  void ShadowDash::EndSlowMoAndHitstop() noexcept
  {
    const bool hadVats = slowActive_ || hitstopUsesVats_;
    slowActive_        = false;
    hitstopActive_     = false;
    hitstopUsesVats_   = false;
    g_localHitstopActive.store(false, std::memory_order_release);
    g_localHitstopTargetId.store(0u, std::memory_order_release);
    if (!hadVats) {
      return;
    }

    if (auto* vats = RE::VATS::GetSingleton(); vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
      if (std::fabs(vats->magicTimeSlowdown - slowLastWorld_) < 2e-3f ||
          std::fabs(vats->magicTimeSlowdown - kHitstopScale) < 2e-3f) {
        vats->SetMagicTimeSlowdown(0.0f, 1.0f);
      }
    }
    slowLastWorld_ = 0.0f;
  }

  void ShadowDash::UpdateAudioDucking(float dt, const Domain::OpenStealthConfig& config, bool isShroudActive) noexcept
  {
    if (ambushAudioDuckTimer_ > 0.0f) {
      ambushAudioDuckTimer_ = std::max(0.0f, ambushAudioDuckTimer_ - dt);
    }

    const bool inAmbushMotion =
      blinkDelayActive_ || active_ || pendingArrivalStrike_ || pairedActive_ || ambushAudioDuckTimer_ > 0.0f;

    float targetAmb = 1.0f;
    if (inAmbushMotion && config.ambushMuteAmbient) {
      targetAmb = 0.0f;
    } else if (isShroudActive) {
      targetAmb = std::clamp(config.shroudAmbientVolume, 0.0f, 1.0f);
    }

    const float targetKm = ((pairedActive_ || pendingArrivalStrike_) && config.ambushMuteKillMoveSound) ? 0.0f : 1.0f;

    bool anyChanged = false;
    auto stepCategory = [dt, &anyChanged](CategoryDuckState& st, float targetMult) {
      const float clampedTarget = std::clamp(targetMult, 0.0f, 1.0f);
      if (!st.captured && clampedTarget >= 0.999f) {
        st.currentMult = 1.0f;
        return;
      }

      const float speed = (clampedTarget < st.currentMult) ? 16.0f : 3.0f;
      const float step  = speed * dt;
      float       next  = st.currentMult;
      if (clampedTarget < st.currentMult) {
        next = std::max(clampedTarget, st.currentMult - step);
      } else if (clampedTarget > st.currentMult) {
        next = std::min(clampedTarget, st.currentMult + step);
      }

      if (std::fabs(next - st.currentMult) < 1e-4f && st.captured) {
        return;
      }

      auto* cat = RE::TESForm::LookupByID<RE::BGSSoundCategory>(st.formId);
      if (!cat) {
        return;
      }

      if (!st.captured) {
        st.savedVolume = std::isfinite(cat->volumeMult) ? cat->volumeMult : 1.0f;
        st.captured    = true;
      }

      st.currentMult = next;
      if (st.currentMult >= 0.999f) {
        st.currentMult = 1.0f;
        cat->SetCategoryVolume(st.savedVolume);
        st.captured = false;
      } else {
        cat->SetCategoryVolume(st.savedVolume * st.currentMult);
      }
      anyChanged = true;
    };

    stepCategory(duckAmb_, targetAmb);
    stepCategory(duckAmbr_, targetAmb);
    stepCategory(duckKillMove_, targetKm);

    if (anyChanged) {
      if (auto* audio = RE::BSAudioManager::GetSingleton()) {
        audio->ComposeMessage(RE::SOUND_MSG::VolumeChanged);
      }
    }
  }

  void ShadowDash::RestoreAudioDuckingNow() noexcept
  {
    if (g_shroudEnterSoundHandle.IsPlaying()) {
      (void)g_shroudEnterSoundHandle.Stop();
    }
    if (g_blinkInSoundHandle.IsPlaying()) {
      (void)g_blinkInSoundHandle.Stop();
    }
    if (g_blinkOutSoundHandle.IsPlaying()) {
      (void)g_blinkOutSoundHandle.Stop();
    }
    ambushAudioDuckTimer_ = 0.0f;
    bool anyRestored      = false;
    auto restoreOne       = [&anyRestored](CategoryDuckState& st) {
      if (!st.captured) {
        st.currentMult = 1.0f;
        return;
      }
      if (auto* cat = RE::TESForm::LookupByID<RE::BGSSoundCategory>(st.formId)) {
        cat->SetCategoryVolume(st.savedVolume);
        anyRestored = true;
      }
      st.captured    = false;
      st.currentMult = 1.0f;
    };

    restoreOne(duckAmb_);
    restoreOne(duckAmbr_);
    restoreOne(duckKillMove_);

    if (anyRestored) {
      if (auto* audio = RE::BSAudioManager::GetSingleton()) {
        audio->ComposeMessage(RE::SOUND_MSG::VolumeChanged);
      }
    }
  }

  void ShadowDash::Reset(RE::PlayerCharacter* player, bool restoreAudio) noexcept
  {
    g_speedBoostVictimFormId.store(0u, std::memory_order_release);
    g_speedBoostMult.store(1.0f, std::memory_order_relaxed);
    const RE::FormID prevPaired = g_pairedVictimFormId.exchange(0u, std::memory_order_acq_rel);
    if (prevPaired != 0u) {
      if (auto* prevTarget = RE::TESForm::LookupByID<RE::Actor>(prevPaired)) {
        NeutralizeKillMoveDeathState(prevTarget);
      }
    }
    g_onPairedStabFrame = {};

    active_               = false;
    blinkDelayActive_     = false;
    blinkDelayElapsed_    = 0.0f;
    blinkDelayDuration_   = 0.22f;
    suppressMidDashHit_   = false;
    pendingArrivalStrike_ = false;
    targetFormId_         = 0u;
    startPos_             = {};
    prevPos_              = {};
    offsetFromTarget_     = {};
    elapsed_              = 0.0f;
    duration_             = 0.14f;
    pairedActive_         = false;
    pairedDamageDealt_    = false;
    pairedBeforeHP_       = 0.0f;
    pairedBeforeStbPts_   = -1.0f;
    pendingBackstab_      = false;
    deferredBackstabEvent_.clear();
    guaranteedHitTimer_ = -1.0f;
    impactLanded_       = false;
    faceTrackTimer_         = 0.0f;
    recoveryExitTimer_      = -1.0f;
    blinkSmokeCleanupTimer_ = -1.0f;

    StopBlinkSmokeShaders(player);
    EndSlowMoAndHitstop();
    if (restoreAudio) {
      RestoreAudioDuckingNow();
    }
    RestoreWeaponSpeed(player);
    RestoreFovOffset();
    if (vanished_) {
      SetFade(player, 1.0f);
      vanished_ = false;
    }
    SetCollisions(player, false);

    if (graphVarActive_ && player) {
      (void)player->SetGraphVariableBool(kShadowAmbushGraphVar, false);
    }
    graphVarActive_ = false;
  }

  void ShadowDash::ResolvePairedBackstabStab(RE::ActorHandle victimHandle, const Domain::OpenStealthConfig& config)
  {
    auto* player    = RE::PlayerCharacter::GetSingleton();
    auto  victimPtr = victimHandle.get();
    auto* victim    = victimPtr.get();

    g_speedBoostVictimFormId.store(0u, std::memory_order_release);
    pairedActive_      = false;
    pairedDamageDealt_ = true;
    pendingBackstab_   = false;

    if (!player || !victim) {
      return;
    }

    NeutralizeKillMoveDeathState(victim);
    // Critical (SkyrimSE.exe+0x5D6336): Actor::DoDamage returns false (0 HP damage) whenever target has kIsInKillMove!
    // Clearing kIsInKillMove on victim while keeping it on player prevents 10x killmove mult AND allows full real HP damage.
    victim->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);

    auto*       av         = victim->AsActorValueOwner();
    const float currentHP  = av ? av->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
    const float beforeHP   = (pairedBeforeHP_ > 0.0f) ? pairedBeforeHP_ : currentHP;
    const float stbBefore  = (pairedBeforeStbPts_ >= 0.0f) ? pairedBeforeStbPts_ : ReadStbStealthPoints();

    // If pa_1HMKillMoveBackStab's own HitFrame didn't already land real damage on the stab, deliver real MeleeHit now!
    if (!impactLanded_ || (currentHP >= beforeHP - 0.5f && !victim->IsDead())) {
      TriggerRealMeleeHit(player, victim);
    }

    const float afterHP  = av ? av->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
    const float dealt    = std::max(0.0f, beforeHP - afterHP);
    const float stbAfter = ReadStbStealthPoints();
    const bool  lethal   = victim->IsDead() || afterHP <= 0.0f;

    if (lethal) {
      if (!victim->IsDead() && !victim->IsEssential()) {
        victim->KillImpl(player, std::max(1.0f, dealt), true, false);
      }
      logger::info(
        "Paired backstab LETHAL on '{}' (0x{:08X}): HP {:.0f} -> {:.0f} (dealt {:.1f}, stbStealthPts={:.1f}->{:.1f})",
        victim->GetName(),
        victim->GetFormID(),
        beforeHP,
        afterHP,
        dealt,
        stbBefore,
        stbAfter);
    } else {
      // Survived! Cleanly release both actors from the paired killmove BEFORE Ragdoll fires, and stagger the victim!
      ForceExitPairedIdle(player, victim, /*staggerVictim=*/true);
      logger::info(
        "Paired backstab NON-LETHAL on '{}' (0x{:08X}): HP {:.0f} -> {:.0f} (dealt {:.1f}, stbStealthPts={:.1f}->{:.1f})",
        victim->GetName(),
        victim->GetFormID(),
        beforeHP,
        afterHP,
        dealt,
        stbBefore,
        stbAfter);
    }

    if (!impactLanded_) {
      OnAmbushImpact(player, victim, config);
    }
  }

  bool ShadowDash::TryStartPairedBackstab(
    RE::PlayerCharacter*             player,
    RE::Actor*                       target,
    const Domain::OpenStealthConfig& config)
  {
    if (!config.ambushPairedBackstab || !g_killActorHookInstalled || !player || !target) {
      return false;
    }
    if (!IsHumanoidNpc(target) || target->IsDead() || target->IsInKillMove() || player->IsInKillMove()) {
      return false;
    }
    const auto* state = player->AsActorState();
    if (!state || !state->IsWeaponDrawn()) {
      return false;
    }

    auto* proc = player->GetActorRuntimeData().currentProcess;
    auto* idle = RE::TESForm::LookupByID<RE::TESIdleForm>(kPairedBackstabIdleId);
    if (!proc || !idle) {
      return false;
    }

    if (target->GetOccupiedFurniture()) {
      target->StopInteractingQuick(true);
      target->EvaluatePackage(true, true);
    }

    const Domain::OpenStealthConfig configCopy = config;
    g_onPairedStabFrame                        = [this, configCopy](RE::ActorHandle h) {
      ResolvePairedBackstabStab(h, configCopy);
    };
    g_pairedVictimFormId.store(target->GetFormID(), std::memory_order_release);

    const bool started = proc->PlayIdle(player, idle, target);
    if (!started) {
      g_pairedVictimFormId.store(0u, std::memory_order_release);
      g_onPairedStabFrame = {};
      logger::debug(
        "Paired backstab (0x{:08X}) refused by Havok graph for '{}' (0x{:08X}); using fallback strike",
        kPairedBackstabIdleId,
        target->GetName(),
        target->GetFormID());
      return false;
    }

    pairedActive_       = true;
    pairedDamageDealt_  = false;
    pairedBeforeHP_     = target->AsActorValueOwner() ? target->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
    pairedBeforeStbPts_ = ReadStbStealthPoints();
    pairedStartedAt_    = Clock::now();
    pairedDeadline_     = pairedStartedAt_ + std::chrono::duration_cast<Clock::duration>(
                                               std::chrono::duration<float>(kPairedTimeoutSec));
    pendingBackstab_    = true;
    backstabDeadline_   = pairedDeadline_;

    // Unlock real HP damage on victim right away (clear kIsInKillMove & failsafe kill state on victim while
    // keeping kIsInKillMove SET on player so nested killcams & hit-stagger stay suppressed during the stab!).
    // This makes the animation's own HitFrame deal real non-10x damage + STB.dll 3.2x+ Stealth Strike on contact!
    NeutralizeKillMoveDeathState(target);
    target->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);

    // Engage synchronized animation speed boost (default 2.0x) for BOTH player and target via ModifyAnimationUpdateData.
    g_speedBoostMult.store(std::clamp(config.ambushPairedSpeed, 0.5f, 4.0f), std::memory_order_relaxed);
    g_speedBoostVictimFormId.store(target->GetFormID(), std::memory_order_release);

    if (config.ambushSlowMo) {
      StartSlowMo(player, config);
    }

    logger::info(
      "Paired dagger backstab (pa_1HMKillMoveBackStab) started on '{}' (0x{:08X}) at {:.2f}x speed (HP={:.0f}, stbStealthPts={:.1f})",
      target->GetName(),
      target->GetFormID(),
      config.ambushPairedSpeed,
      pairedBeforeHP_,
      pairedBeforeStbPts_);
    return true;
  }

  void ShadowDash::StartFallbackMeleeStrike(
    RE::PlayerCharacter*             player,
    RE::Actor*                       target,
    const Domain::OpenStealthConfig& config)
  {
    if (!player || !target) return;

    if (config.ambushSlowMo) {
      StartSlowMo(player, config);
    }

    if (config.ambushBackstabAnim) {
      ApplyWeaponSpeed(player, config.ambushAnimSpeed);
      pendingBackstab_    = true;
      backstabDeadline_   = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                             std::chrono::duration<float>(kBackstabTimeoutSec));
      faceTrackTimer_     = kFaceTrackDurationSec;
      guaranteedHitTimer_ = kGuaranteedHitDelaySec;

      const auto* state     = player->AsActorState();
      const bool  attacking = state && state->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone;
      if (attacking && player->NotifyAnimationGraph("attackStop")) {
        deferredBackstabEvent_ = config.ambushAnimEvent;
      } else {
        SendBackstabEvent(player, config.ambushAnimEvent);
      }
    } else {
      guaranteedHitTimer_ = 0.05f;
      if (const auto* state = player->AsActorState()) {
        const auto atkState = state->GetAttackState();
        if (atkState == RE::ATTACK_STATE_ENUM::kNone || atkState == RE::ATTACK_STATE_ENUM::kFollowThrough) {
          (void)player->NotifyAnimationGraph("attackStart");
        }
      }
    }
  }

  void ShadowDash::ExecuteArrival(
    RE::PlayerCharacter*             player,
    RE::Actor*                       target,
    const RE::NiPoint3&              arrivalPos,
    const Domain::OpenStealthConfig& config)
  {
    if (!player || !target) return;

    const auto targetPos = target->GetPosition();
    const float facingYaw = Domain::ComputeHeadingYaw(
      Domain::Vec3{arrivalPos.x, arrivalPos.y, arrivalPos.z}, Domain::Vec3{targetPos.x, targetPos.y, targetPos.z});
    ApplyPlayerYawAndCamera(player, facingYaw);

    SetCollisions(player, false);
    if (vanished_) {
      SetFade(player, 1.0f);
      vanished_ = false;
    }

    PlayBlinkArrivalEffects(player, arrivalPos, config.shadowDashSound);
    blinkSmokeCleanupTimer_ = kBlinkSmokeFadeCutSec;
    if (config.ambushMuteAmbient) {
      ambushAudioDuckTimer_ = kAmbushAudioDuckTailSec;
    }
    RE::ShakeCamera(0.12f, arrivalPos, 0.12f);

    if (fovPeak_ > 0.01f) {
      SetFovOffset(fovPeak_);
      fovDecaying_     = true;
      fovDecayStart_   = fovApplied_;
      fovDecayElapsed_ = 0.0f;
    }

    // Defer paired backstab / fallback strike by 1 frame so Havok & 3D transforms reflect the new behind-the-back pose
    // and attackStop from Start() has cleanly finished.
    pendingArrivalStrike_ = true;
  }

  bool ShadowDash::Start(
    RE::PlayerCharacter*             player,
    const Domain::Command&           cmd,
    const Domain::OpenStealthConfig& config,
    PhantomVisualAdapter*            phantom)
  {
    Reset(player, /*restoreAudio=*/false);

    if (!config.enableShadowDash || !player || player->IsDead() || cmd.dashTargetFormId == 0u || !cmd.dashPlan.shouldDash) {
      return false;
    }

    auto* target = RE::TESForm::LookupByID<RE::Actor>(cmd.dashTargetFormId);
    if (!target || target == player || target->IsDead() || target->IsDisabled() || !target->Is3DLoaded()) {
      return false;
    }

    auto* playerCell = player->GetParentCell();
    auto* targetCell = target->GetParentCell();
    if (!playerCell || !targetCell) {
      return false;
    }
    if (playerCell->IsInteriorCell() && playerCell != targetCell) {
      return false;
    }
    if (!playerCell->IsInteriorCell() && player->GetWorldspace() != target->GetWorldspace()) {
      return false;
    }

    const RE::NiPoint3 playerPos = player->GetPosition();
    const RE::NiPoint3 targetPos = target->GetPosition();
    const float        liveDist  = playerPos.GetDistance(targetPos);
    const float        maxDist   = std::max(config.shadowDashMaxDistance, cmd.dashPlan.effectiveMaxDistance);
    if (!std::isfinite(liveDist) || liveDist > maxDist * 1.15f || liveDist <= config.shadowDashStopOffset * 0.85f) {
      return false;
    }

    const float shiftX = targetPos.x - cmd.dashTargetPosition.x;
    const float shiftY = targetPos.y - cmd.dashTargetPosition.y;
    const float shiftZ = targetPos.z - cmd.dashTargetPosition.z;

    const Domain::Vec3 primary{
      cmd.dashPlan.primaryDestination.x + shiftX,
      cmd.dashPlan.primaryDestination.y + shiftY,
      cmd.dashPlan.primaryDestination.z + shiftZ,
    };
    const Domain::Vec3 fallback{
      cmd.dashPlan.fallbackDestination.x + shiftX,
      cmd.dashPlan.fallbackDestination.y + shiftY,
      cmd.dashPlan.fallbackDestination.z + shiftZ,
    };

    RE::bhkWorld* world = playerCell->GetbhkWorld();

    RE::NiPoint3 dest{};
    bool         usedPrimary = false;
    bool         foundSafe   = ProbeSafeDestination(world, playerPos, targetPos, primary, player, target, dest);
    if (foundSafe) {
      usedPrimary = true;
    } else {
      foundSafe = ProbeSafeDestination(world, playerPos, targetPos, fallback, player, target, dest);
    }

    if (!foundSafe) {
      logger::debug(
        "ShadowDash skipped: neither primary nor fallback destination was clear around '{}' (0x{:08X})",
        target->GetName(),
        target->GetFormID());
      return false;
    }

    const float dashDist = playerPos.GetDistance(dest);
    const float safeSpd  = std::max(400.0f, config.shadowDashSpeed);

    targetFormId_       = cmd.dashTargetFormId;
    startPos_           = playerPos;
    prevPos_            = playerPos;
    offsetFromTarget_   = RE::NiPoint3{dest.x - targetPos.x, dest.y - targetPos.y, dest.z - targetPos.z};
    elapsed_            = 0.0f;
    duration_           = std::clamp(dashDist / safeSpd, 0.09f, 0.22f);
    fovPeak_            = config.shadowDashFovBoost;
    fovDecaying_        = false;
    impactLanded_       = false;
    suppressMidDashHit_ = (config.ambushPairedBackstab || config.ambushBackstabAnim);

    // 1. Cancel premature far-away swing immediately so we don't clip mid-flight or trigger power-attack rejection in STB.
    if (suppressMidDashHit_) {
      (void)player->NotifyAnimationGraph("attackStop");
    }

    // 2. Expose OAR-ready graph variable for custom ambush animations.
    (void)player->SetGraphVariableBool(kShadowAmbushGraphVar, true);
    graphVarActive_ = true;

    // 3. Origin blink VFX & sound (vanilla dark shadow-smoke by default, or Flash Apparation when WizardingTraversal.esl is enabled).
    if (config.ambushMuteAmbient) {
      ambushAudioDuckTimer_ = kAmbushAudioDuckTailSec;
    }
    PlayBlinkOriginEffects(player, playerPos, config.shadowDashSound);

    if (config.shadowBlink) {
      active_ = false;
      if (config.shadowBlinkDelay > 0.01f) {
        // Pre-blink vanish anticipation beat: player stays visible for a split second as Flash Apparation smoke
        // wraps around them, vanishes into shadow, and then blinks behind the enemy's live position!
        blinkDelayActive_   = true;
        blinkDelayElapsed_  = 0.0f;
        blinkDelayDuration_ = std::clamp(config.shadowBlinkDelay, 0.02f, 0.80f);
        SetCollisions(player, true);
        RE::ShakeCamera(0.10f, playerPos, 0.12f);

        logger::info(
          "ShadowBlink vanish started toward '{}' (0x{:08X}): dist={:.0f}, delay={:.2f}s, usedPrimary={}, pairedBackstab={}",
          target->GetName(),
          target->GetFormID(),
          dashDist,
          blinkDelayDuration_,
          usedPrimary,
          config.ambushPairedBackstab);
        return true;
      }

      // Zero-delay instant Shadow Blink behind target's back.
      player->SetPosition(dest, true);
      prevPos_ = dest;
      ExecuteArrival(player, target, dest, config);

      logger::info(
        "ShadowBlink behind '{}' (0x{:08X}): dist={:.0f}, usedPrimary={}, pairedBackstab={}",
        target->GetName(),
        target->GetFormID(),
        dashDist,
        usedPrimary,
        config.ambushPairedBackstab);
      return true;
    }

    // Classic rapid through-rush mode (ShadowBlink=0).
    active_ = true;
    SetCollisions(player, true);
    if (phantom && config.enableDashGhosts) {
      phantom->SpawnDashTrail(player, config);
    }
    if (config.shadowDashDissolveAlpha < 0.99f) {
      vanished_ = true;
      SetFade(player, config.shadowDashDissolveAlpha <= 0.05f ? 0.0f : config.shadowDashDissolveAlpha);
    }

    logger::info(
      "ShadowDash through-rush started toward '{}' (0x{:08X}): dist={:.0f}, duration={:.2f}s, usedPrimary={}, pairedBackstab={}",
      target->GetName(),
      target->GetFormID(),
      dashDist,
      duration_,
      usedPrimary,
      config.ambushPairedBackstab);
    return true;
  }

  void ShadowDash::OnAmbushImpact(
    RE::PlayerCharacter*             player,
    RE::Actor*                       target,
    const Domain::OpenStealthConfig& config)
  {
    if (!player || !target) return;

    impactLanded_       = true;
    guaranteedHitTimer_ = -1.0f;
    pendingBackstab_    = false;
    faceTrackTimer_     = 0.0f;

    // 1. Optional separated Slash Effects X burst (disabled when AmbushSlashVfx=0).
    if (config.ambushSlashVfx) {
      SpawnSlashVfx(player, target);
    }

    // 2. Crisp sneak-attack stinger (2D UISneakAttack) + blade slash on non-paired strikes.
    if (config.ambushHitSound) {
      PlaySoundByFormId(kAmbushSneakHitSoundId, nullptr);
      if (!pairedActive_ || config.ambushSlashVfx) {
        PlaySlashSoundAt(target);
      }
    }

    // 3. Visceral impact camera shake.
    RE::ShakeCamera(0.22f, target->GetPosition(), 0.16f);

    // 4. Local animation-only hitstop micro-freeze on impact (via ModifyAnimationUpdateData slot 0x79)
    // so global time & XAudio2 cave-wind/audio streams are never disturbed when AmbushSlowMo=0.
    if (config.ambushHitstop > 0.005f) {
      hitstopActive_ = true;
      hitstopUntil_  = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                       std::chrono::duration<float>(config.ambushHitstop));
      if (slowActive_) {
        if (auto* vats = RE::VATS::GetSingleton(); vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
          hitstopUsesVats_ = true;
          vats->SetMagicTimeSlowdown(kHitstopScale, kHitstopScale);
          slowLastWorld_    = kHitstopScale;
          slowReleaseStart_ = Clock::now();
        }
      } else {
        hitstopUsesVats_ = false;
        g_localHitstopTargetId.store(target->GetFormID(), std::memory_order_release);
        g_localHitstopActive.store(true, std::memory_order_release);
      }
    } else if (slowActive_) {
      slowReleaseStart_ = Clock::now();
    }

    // 5. Trim trailing swing recovery on non-paired strikes.
    if (!pairedActive_) {
      recoveryExitTimer_ = kRecoveryExitDelaySec;
    }
  }

  void ShadowDash::Tick(
    RE::PlayerCharacter*             player,
    float                            dt,
    const Domain::OpenStealthConfig& config,
    PhantomVisualAdapter*            /*phantom*/,
    bool                             isAmbushWindowOpen,
    bool                             isShroudActive)
  {
    const auto now = Clock::now();

    // Failsafe watchdog for active paired backstab (if animation exits early or KillActor never arrives).
    if (pairedActive_) {
      auto*      target    = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
      const float elapsedP = std::chrono::duration<float>(now - pairedStartedAt_).count();
      const bool  timedOut = now >= pairedDeadline_;
      const bool  exitedEarly =
        (elapsedP > 0.45f) && player && !player->IsInKillMove() && (!target || !target->IsInKillMove());

      if (timedOut || exitedEarly || !target) {
        g_speedBoostVictimFormId.store(0u, std::memory_order_release);
        const RE::FormID prev = g_pairedVictimFormId.exchange(0u, std::memory_order_acq_rel);
        g_onPairedStabFrame   = {};
        pairedActive_         = false;
        pendingBackstab_      = false;

        if (target) {
          NeutralizeKillMoveDeathState(target);
          target->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);
        }
        if (timedOut && player && target) {
          ForceExitPairedIdle(player, target, /*staggerVictim=*/false);
        }
        // If paired animation ended without landing stab damage, deliver fallback hit now!
        if (!pairedDamageDealt_ && !impactLanded_ && prev != 0u && player && target && !target->IsDead()) {
          logger::debug("Paired backstab ended before HitFrame/KillActor; applying fallback MeleeHit on '{}' (0x{:08X})",
            target->GetName(), target->GetFormID());
          TriggerRealMeleeHit(player, target);
          pairedDamageDealt_ = true;
        }
      }
    }

    if (pendingBackstab_ && !pairedActive_ && (now >= backstabDeadline_ || !isAmbushWindowOpen)) {
      pendingBackstab_ = false;
    }

    // Real-time VATS slow-motion & hitstop envelope MUST run on steady_clock regardless of tiny game dt!
    UpdateSlowMo(/*holding=*/pendingBackstab_ || pairedActive_);

    if (!std::isfinite(dt) || dt <= 0.0f) {
      return;
    }

    // Smooth ambient & optional killmove category ducking MUST run before blinkDelayActive_ early return
    // so ambient wind fades to 0.0 BEFORE player->SetPosition teleport fires!
    UpdateAudioDucking(dt, config, isShroudActive);

    // Pre-blink Flash Apparation vanish anticipation beat (smoke wraps player -> vanishes -> teleports behind target).
    if (blinkDelayActive_) {
      if (!player || player->IsDead()) {
        Reset(player);
        return;
      }
      auto* target = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
      if (!target || target->IsDead() || target->IsDisabled() || !target->Is3DLoaded()) {
        Reset(player);
        return;
      }
      auto* playerCell = player->GetParentCell();
      auto* targetCell = target->GetParentCell();
      if (!playerCell || !targetCell || (playerCell->IsInteriorCell() && playerCell != targetCell)) {
        Reset(player);
        return;
      }

      blinkDelayElapsed_ += dt;
      const float u = std::clamp(blinkDelayElapsed_ / std::max(0.02f, blinkDelayDuration_), 0.0f, 1.0f);

      if (fovPeak_ > 0.01f) {
        SetFovOffset(fovPeak_ * std::sin(std::numbers::pi_v<float> * 0.5f * u));
      }

      // Let the Apparation smoke wrap the player for the first ~30% (~0.06s), then vanish body into shadow!
      if (u >= 0.30f && config.shadowDashDissolveAlpha < 0.99f) {
        vanished_ = true;
        SetFade(player, config.shadowDashDissolveAlpha <= 0.05f ? 0.0f : config.shadowDashDissolveAlpha);
      }

      if (u >= 1.0f) {
        blinkDelayActive_ = false;

        // Re-probe target's LIVE behind-the-back spot in case they walked during the vanish beat.
        const RE::NiPoint3 livePlayerPos = player->GetPosition();
        const RE::NiPoint3 liveTargetPos = target->GetPosition();
        const float        targetYaw     = target->GetAngleZ();
        const float        fwdX          = std::sin(targetYaw);
        const float        fwdY          = std::cos(targetYaw);

        const Domain::Vec3 liveBehind{
          liveTargetPos.x - fwdX * config.shadowDashStopOffset,
          liveTargetPos.y - fwdY * config.shadowDashStopOffset,
          liveTargetPos.z,
        };
        const Domain::Vec3 liveFallback{
          liveTargetPos.x + offsetFromTarget_.x,
          liveTargetPos.y + offsetFromTarget_.y,
          liveTargetPos.z + offsetFromTarget_.z,
        };

        RE::bhkWorld* world = playerCell->GetbhkWorld();
        RE::NiPoint3  dest  = RE::NiPoint3{liveFallback.x, liveFallback.y, liveFallback.z};
        if (config.shadowDashBehindTarget) {
          if (!ProbeSafeDestination(world, livePlayerPos, liveTargetPos, liveBehind, player, target, dest)) {
            (void)ProbeSafeDestination(world, livePlayerPos, liveTargetPos, liveFallback, player, target, dest);
          }
        } else {
          (void)ProbeSafeDestination(world, livePlayerPos, liveTargetPos, liveFallback, player, target, dest);
        }

        player->SetPosition(dest, true);
        prevPos_ = dest;
        ExecuteArrival(player, target, dest, config);
      }
      return;
    }

    // 1-frame deferred arrival strike (paired backstab on NPCs -> automatic non-power melee fallback on creatures).
    if (pendingArrivalStrike_ && player) {
      pendingArrivalStrike_ = false;
      suppressMidDashHit_   = false;
      auto* target          = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
      if (target && !target->IsDead() && target->Is3DLoaded()) {
        // Re-align facing cleanly onto the target's back right before starting paired idle / strike.
        const auto p = player->GetPosition();
        const auto t = target->GetPosition();
        ApplyPlayerYawAndCamera(
          player, Domain::ComputeHeadingYaw(Domain::Vec3{p.x, p.y, p.z}, Domain::Vec3{t.x, t.y, t.z}));

        if (!TryStartPairedBackstab(player, target, config)) {
          StartFallbackMeleeStrike(player, target, config);
        }
      }
    }

    // Dispatch a fallback animation event deferred 1 frame past attackStop.
    if (!deferredBackstabEvent_.empty() && player) {
      const std::string ev = std::move(deferredBackstabEvent_);
      deferredBackstabEvent_.clear();
      SendBackstabEvent(player, ev);
    }

    // Guaranteed-hit safety net for non-paired strikes: if Precision/vanilla swing missed at apex, land real MeleeHit!
    if (guaranteedHitTimer_ >= 0.0f) {
      guaranteedHitTimer_ -= dt;
      if (guaranteedHitTimer_ <= 0.0f) {
        guaranteedHitTimer_ = -1.0f;
        if (!impactLanded_ && player) {
          if (auto* target = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
              target && !target->IsDead() && target->Is3DLoaded() &&
              player->GetPosition().GetDistance(target->GetPosition()) <= 185.0f) {
            auto*       av       = target->AsActorValueOwner();
            const float beforeHP = av ? av->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
            TriggerRealMeleeHit(player, target);
            const float afterHP = av ? av->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
            logger::info(
              "Fallback Ambush MeleeHit on '{}' (0x{:08X}): HP {:.0f} -> {:.0f} (dealt {:.1f}, stbStealthPts={:.1f})",
              target->GetName(),
              target->GetFormID(),
              beforeHP,
              afterHP,
              std::max(0.0f, beforeHP - afterHP),
              ReadStbStealthPoints());
          }
        }
      }
    }

    // Keep temporary WeaponSpeedMult active only for the arrival fallback animation.
    if (weaponSpeedTimer_ > 0.0f) {
      weaponSpeedTimer_ -= dt;
      if (weaponSpeedTimer_ <= 0.0f) {
        RestoreWeaponSpeed(player);
      }
    }

    // Brief target-facing lock during non-paired backstab windup.
    if (faceTrackTimer_ > 0.0f && player && !active_ && !pairedActive_) {
      faceTrackTimer_ -= dt;
      if (auto* target = RE::TESForm::LookupByID<RE::Actor>(targetFormId_); target && !target->IsDead() && target->Is3DLoaded()) {
        const auto p = player->GetPosition();
        const auto t = target->GetPosition();
        ApplyPlayerYawAndCamera(
          player, Domain::ComputeHeadingYaw(Domain::Vec3{p.x, p.y, p.z}, Domain::Vec3{t.x, t.y, t.z}));
      }
    }

    // Stop vanilla ShadowmereTransFXS / TimeFade emitters shortly after teleport so residual smoke dissipates in <= 1.0s.
    if (blinkSmokeCleanupTimer_ >= 0.0f) {
      blinkSmokeCleanupTimer_ -= dt;
      if (blinkSmokeCleanupTimer_ <= 0.0f) {
        blinkSmokeCleanupTimer_ = -1.0f;
        StopBlinkSmokeShaders(player);
      }
    }

    // Fast post-ambush recovery cut so control returns crisply to the player.
    if (recoveryExitTimer_ >= 0.0f) {
      recoveryExitTimer_ -= dt;
      if (recoveryExitTimer_ <= 0.0f) {
        recoveryExitTimer_ = -1.0f;
        RestoreWeaponSpeed(player);
        if (player && !pairedActive_) {
          if (const auto* state = player->AsActorState();
              state && state->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone) {
            (void)player->NotifyAnimationGraph("attackStop");
          }
        }
      }
    }

    // Smooth post-arrival FOV ease-back and OAR graph variable cleanup.
    if (!active_) {
      if (fovDecaying_) {
        fovDecayElapsed_ += dt;
        const float u     = std::clamp(fovDecayElapsed_ / kFovDecayDurationSec, 0.0f, 1.0f);
        const float inv   = 1.0f - u;
        const float eased = inv * inv * inv;
        SetFovOffset(fovDecayStart_ * eased);
        if (u >= 1.0f) {
          RestoreFovOffset();
        }
      }
      if (graphVarActive_ && !isAmbushWindowOpen && !pendingBackstab_ && !pairedActive_ && player) {
        (void)player->SetGraphVariableBool(kShadowAmbushGraphVar, false);
        graphVarActive_ = false;
      }
      return;
    }

    if (!player || player->IsDead()) {
      Reset(player);
      return;
    }

    auto* target = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
    if (!target || target->IsDead() || target->IsDisabled() || !target->Is3DLoaded()) {
      Reset(player);
      return;
    }

    auto* playerCell = player->GetParentCell();
    auto* targetCell = target->GetParentCell();
    if (!playerCell || !targetCell || (playerCell->IsInteriorCell() && playerCell != targetCell)) {
      Reset(player);
      return;
    }

    elapsed_ += dt;
    const float t     = std::clamp(elapsed_ / std::max(0.05f, duration_), 0.0f, 1.0f);
    const float inv   = 1.0f - t;
    const float eased = 1.0f - (inv * inv * inv);

    if (vanished_) {
      SetFade(player, config.shadowDashDissolveAlpha <= 0.05f ? 0.0f : config.shadowDashDissolveAlpha);
    }

    if (fovPeak_ > 0.01f) {
      const float fovRamp = std::sin(std::numbers::pi_v<float> * 0.5f * t);
      SetFovOffset(fovPeak_ * fovRamp);
    }

    const RE::NiPoint3 targetPos = target->GetPosition();
    const RE::NiPoint3 endPos{
      targetPos.x + offsetFromTarget_.x,
      targetPos.y + offsetFromTarget_.y,
      targetPos.z + offsetFromTarget_.z,
    };

    float desX = startPos_.x + (endPos.x - startPos_.x) * eased;
    float desY = startPos_.y + (endPos.y - startPos_.y) * eased;
    float desZ = startPos_.z + (endPos.z - startPos_.z) * eased;

    RE::bhkWorld*      world       = playerCell->GetbhkWorld();
    bool               hitObstacle = false;
    float              hitFraction = 1.0f;
    const RE::NiPoint3 rayFrom{prevPos_.x, prevPos_.y, prevPos_.z + 65.0f};
    const RE::NiPoint3 rayTo{desX, desY, desZ + 65.0f};
    if (!CastClearRay(world, rayFrom, rayTo, player, target, hitFraction)) {
      const float safeFrac = std::max(0.0f, hitFraction * 0.80f);
      desX                 = prevPos_.x + (desX - prevPos_.x) * safeFrac;
      desY                 = prevPos_.y + (desY - prevPos_.y) * safeFrac;
      hitObstacle          = true;
    }

    float snappedZ = desZ;
    if (SampleGroundForDash(world, desX, desY, desZ, snappedZ)) {
      desZ = snappedZ;
    }

    const RE::NiPoint3 stepPos{desX, desY, desZ};
    player->SetPosition(stepPos, true);
    prevPos_ = stepPos;

    const bool finished = (t >= 1.0f) || hitObstacle;
    if (finished) {
      active_ = false;
      ExecuteArrival(player, target, stepPos, config);
    }
  }
}  // namespace SITD::Engine
