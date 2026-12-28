#include "PCH.h"
#include "engine/AmbushSystem.h"

#include "domain/BackstabDebuff.h"
#include "domain/DetectionFormula.h"
#include "engine/SneakStateEmulation.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace SITD::Engine
{
  namespace
  {
    using CalculateSneakAttackFn = void (*)(RE::HitData*);

    REL::Relocation<CalculateSneakAttackFn> g_origCalculateSneakAttack;
    AmbushSystemHooks                       g_hooks{};
    bool                                    g_installed{false};

    class ScopedAmbushSneakContext
    {
    public:
      ScopedAmbushSneakContext(
        RE::PlayerCharacter*       player,
        RE::Actor*                 target,
        Domain::DetectionSnapshot* snapshot) noexcept
        : player_(player), state_(player ? player->AsActorState() : nullptr), target_(target), snapshot_(snapshot)
      {
        if (state_) {
          prevSneaking_                = state_->actorState1.sneaking;
          state_->actorState1.sneaking = 1u;
        }
        if (player_) {
          hadGraphVar_ = player_->GetGraphVariableInt("iIsInSneak", prevGraphSneak_);
          if (hadGraphVar_) {
            (void)player_->SetGraphVariableInt("iIsInSneak", 1);
          }
        }

        // Temporarily suppress detection for target -> player during BGSEntryPoint::kModSneakAttackMult
        // so Requiem perk conditions checking GetDetected == 0 evaluate identically to undetected crouched backstabs
        // while keeping all Requiem undead/automaton/dragon immunities 100% intact.
        // Note: ActorKnowledge & CombatGroup are cleared below; we do NOT publish to the single-writer
        // DetectionSnapshot seqlock here to avoid multi-writer races with the main thread.
        (void)snapshot_;

        const auto playerHandle = player_ ? player_->GetHandle() : RE::ActorHandle{};
        if (target_ && playerHandle) {
          if (auto* proc = target_->GetActorRuntimeData().currentProcess; proc && proc->high) {
            RE::BSWriteLockGuard lock(proc->high->knowledgeLock);
            for (auto& entry : proc->high->knowledgeArray) {
              auto* know = entry.second.get();
              if (!know || know->target != playerHandle) continue;
              if (auto* det = know->detectionState.get()) {
                savedDetState_.reset(det);
                prevDetLevel_  = det->level;
                prevDetHasLOS_ = det->hasLOS;
                det->level     = -100;
                det->hasLOS    = 0;
                break;
              }
            }
          }

          if (auto* group = target_->GetCombatGroup()) {
            RE::BSWriteLockGuard lock(group->lock);
            for (auto& ct : group->targets) {
              if (ct.targetHandle == playerHandle) {
                savedGroup_           = group;
                savedPlayerHandle_    = playerHandle;
                prevGroupDetectLevel_ = ct.detectLevel;
                prevGroupFlags_       = ct.flags.underlying();
                ct.detectLevel        = -100;
                ct.flags.reset(RE::CombatTarget::Flags::kTargetKnown);
                break;
              }
            }
          }
        }
      }

      ~ScopedAmbushSneakContext()
      {
        if (savedGroup_ && savedPlayerHandle_ && target_) {
          auto* curGroup = target_->GetCombatGroup();
          if (curGroup && curGroup == savedGroup_) {
            RE::BSWriteLockGuard lock(curGroup->lock);
            for (auto& ct : curGroup->targets) {
              if (ct.targetHandle == savedPlayerHandle_) {
                ct.detectLevel = prevGroupDetectLevel_;
                ct.flags       = static_cast<RE::CombatTarget::Flags>(prevGroupFlags_);
                break;
              }
            }
          }
        }
        if (savedDetState_ && target_) {
          if (auto* proc = target_->GetActorRuntimeData().currentProcess; proc && proc->high) {
            RE::BSWriteLockGuard lock(proc->high->knowledgeLock);
            savedDetState_->level  = prevDetLevel_;
            savedDetState_->hasLOS = prevDetHasLOS_;
          }
        }
        if (hadGraphVar_ && player_) {
          (void)player_->SetGraphVariableInt("iIsInSneak", prevGraphSneak_);
        }
        if (state_) {
          state_->actorState1.sneaking = prevSneaking_;
        }
      }

      ScopedAmbushSneakContext(const ScopedAmbushSneakContext&)            = delete;
      ScopedAmbushSneakContext& operator=(const ScopedAmbushSneakContext&) = delete;

    private:
      RE::PlayerCharacter*       player_{nullptr};
      RE::ActorState*            state_{nullptr};
      RE::Actor*                 target_{nullptr};
      Domain::DetectionSnapshot* snapshot_{nullptr};
      std::uint32_t              prevSneaking_{0u};
      bool                           hadGraphVar_{false};
      std::int32_t                   prevGraphSneak_{0};
      RE::NiPointer<RE::DetectionState> savedDetState_{};
      std::int32_t                   prevDetLevel_{0};
      std::uint8_t               prevDetHasLOS_{0};
      RE::CombatGroup*           savedGroup_{nullptr};
      RE::ActorHandle            savedPlayerHandle_{};
      std::int32_t               prevGroupDetectLevel_{0};
      std::uint32_t              prevGroupFlags_{0};
    };

    std::string_view TrimSv(std::string_view sv) noexcept
    {
      while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) {
        sv.remove_prefix(1);
      }
      while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) {
        sv.remove_suffix(1);
      }
      return sv;
    }

    float GetBaseWeaponSneakMult(RE::TESObjectWEAP* weapon) noexcept
    {
      if (!weapon) {
        return 1.0f;
      }

      if (REL::Module::IsSE()) {
        // Verified in SkyrimSE.exe 1.5.97 (0x140235200): indexes the 10-entry weapon-type sneak GMST table.
        using GetWeaponSneakMultFn = float (*)(RE::TESObjectWEAP*);
        static REL::Relocation<GetWeaponSneakMultFn> fn{REL::Offset(0x235200)};
        const float                                  mult = fn(weapon);
        if (std::isfinite(mult) && mult > 0.0f) {
          return mult;
        }
      }

      if (auto* gmst = RE::GameSettingCollection::GetSingleton()) {
        const char* settingName = weapon->IsOneHandedDagger() ? "fCombatSneakAttackBonusDagger" : "fCombatSneakAttackBonus";
        if (auto* s = gmst->GetSetting(settingName); s && std::isfinite(s->data.f) && s->data.f > 0.0f) {
          return s->data.f;
        }
      }
      return weapon->IsOneHandedDagger() ? 3.0f : 2.0f;
    }

    RE::SpellItem* ResolveAmbushSpell(std::string_view spec)
    {
      const auto trimmed = TrimSv(spec);
      if (trimmed.empty()) {
        return nullptr;
      }

      const auto sep = trimmed.find('|');
      if (sep == std::string_view::npos) {
        return nullptr;
      }

      const auto modName = TrimSv(trimmed.substr(0, sep));
      auto       idToken = TrimSv(trimmed.substr(sep + 1));
      if (modName.empty() || idToken.empty()) {
        return nullptr;
      }

      if (idToken.size() > 2 && idToken[0] == '0' && (idToken[1] == 'x' || idToken[1] == 'X')) {
        idToken.remove_prefix(2);
      }

      std::uint32_t localId = 0u;
      const auto    [ptr, ec] = std::from_chars(idToken.data(), idToken.data() + idToken.size(), localId, 16);
      if (ec != std::errc{} || ptr != idToken.data() + idToken.size() || localId == 0u) {
        return nullptr;
      }

      auto* dataHandler = RE::TESDataHandler::GetSingleton();
      return dataHandler ? dataHandler->LookupForm<RE::SpellItem>(localId, modName) : nullptr;
    }

    void QueueAmbushSpellCast(RE::Actor* target, RE::SpellItem* spell)
    {
      if (!target || !spell) {
        return;
      }
      auto* tasks = SKSE::GetTaskInterface();
      if (!tasks) {
        return;
      }

      const auto targetHandle = target->GetHandle();
      const auto spellFormId  = spell->GetFormID();
      tasks->AddTask([targetHandle, spellFormId]() {
        auto* player      = RE::PlayerCharacter::GetSingleton();
        auto  targetPtr   = targetHandle.get();
        auto* targetActor = targetPtr.get();
        auto* spellForm   = RE::TESForm::LookupByID<RE::SpellItem>(spellFormId);
        if (!player || !targetActor || !spellForm) {
          return;
        }
        if (auto* caster = player->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant)) {
          caster->CastSpellImmediate(spellForm, false, targetActor, 1.0f, false, 0.0f, player);
        }
      });
    }

    void CallOrigCalculateSneakAttack(RE::HitData* hitData, bool bypassEmulation)
    {
      if (g_origCalculateSneakAttack.address() == 0) {
        return;
      }
      if (bypassEmulation) {
        SneakStateEmulation::ScopedBypass bypass{};
        g_origCalculateSneakAttack(hitData);
      } else {
        g_origCalculateSneakAttack(hitData);
      }
    }

    void ApplyShadowMarkHitDebuffs(RE::HitData* hitData, RE::Actor* target, std::uint32_t targetId)
    {
      const float armorShred = g_hooks.getTargetArmorShred ? g_hooks.getTargetArmorShred(targetId) : 0.0f;
      if (armorShred > 0.001f) {
        const auto* avOwner = target->AsActorValueOwner();
        const float armor   = avOwner ? avOwner->GetActorValue(RE::ActorValue::kDamageResist) : 0.0f;
        const float mult    = Domain::ComputeArmorShredDamageMult(armor, armorShred);
        if (mult > 1.001f) {
          hitData->totalDamage *= mult;
        }
      }
      const float stagMult = g_hooks.getTargetStaggerMult ? g_hooks.getTargetStaggerMult(targetId) : 1.0f;
      if (stagMult > 1.001f && hitData->stagger > 0.0f) {
        hitData->stagger *= stagMult;
      }
    }

    void CalculateSneakAttackThunk(RE::HitData* hitData)
    {
      if (!hitData || !g_hooks.config) {
        CallOrigCalculateSneakAttack(hitData, /*bypassEmulation=*/false);
        return;
      }

      // While rushing behind the enemy for a cinematic backstab animation, ignore any stray mid-flight collision
      // so the AmbushWindow and VFX/hitstop fire cleanly on the actual backstab strike behind them.
      if (g_hooks.isSuppressingMidDashHit && g_hooks.isSuppressingMidDashHit()) {
        CallOrigCalculateSneakAttack(hitData, /*bypassEmulation=*/true);
        return;
      }

      auto* player = RE::PlayerCharacter::GetSingleton();
      if (!player) {
        CallOrigCalculateSneakAttack(hitData, /*bypassEmulation=*/false);
        return;
      }

      const auto aggressorPtr = hitData->aggressor.get();
      const auto targetPtr    = hitData->target.get();
      auto*      aggressor    = aggressorPtr.get();
      auto*      target       = targetPtr.get();
      if (aggressor != player || !target || target == player || target->IsDead()) {
        CallOrigCalculateSneakAttack(hitData, /*bypassEmulation=*/false);
        return;
      }

      auto*      weapon  = hitData->weapon;
      const bool isRanged = (weapon && weapon->IsRanged());
      const bool isSword = weapon && !isRanged &&
                           (weapon->IsOneHandedSword() ||
                            (g_hooks.config->allowTwoHandedSwords && weapon->IsTwoHandedSword()));
      const bool weaponQualifiesAmbush =
        weapon && !isRanged &&
        (g_hooks.config->requireDagger
           ? (weapon->IsOneHandedDagger() ||
              (g_hooks.config->enableSwordNightBlade && g_hooks.config->allowSwordsInShroud && isSword))
           : weapon->IsMelee());

      if (hitData->flags.any(RE::HitData::Flag::kPredictDamage)) {
        CallOrigCalculateSneakAttack(hitData, /*bypassEmulation=*/!weaponQualifiesAmbush);
        return;
      }

      const std::uint32_t targetId     = target->GetFormID();
      const bool          targetMarked = g_hooks.isTargetMarked && g_hooks.isTargetMarked(targetId);

      const float rawHeading = target->GetHeading(false);
      const float targetYaw  = std::isfinite(rawHeading) ? rawHeading : target->GetAngleZ();
      const auto  targetPos  = target->GetPosition();
      const auto  playerPos  = player->GetPosition();
      const Domain::Vec3 targetVec{targetPos.x, targetPos.y, targetPos.z};
      const Domain::Vec3 playerVec{playerPos.x, playerPos.y, playerPos.z};

      // 1. Secondary NightBlade shadow crescent cleave wave: bypass emulated sneak crits, apply mark shred/stagger,
      //    scale by NightBladeCleaveDamageMult, grant combat Shadow Points via ICD, do NOT consume AmbushWindow.
      if (g_hooks.isNightBladeCleaveHit && g_hooks.isNightBladeCleaveHit()) {
        CallOrigCalculateSneakAttack(hitData, /*bypassEmulation=*/true);
        if (targetMarked) {
          ApplyShadowMarkHitDebuffs(hitData, target, targetId);
        }
        const float cleaveMult = std::clamp(g_hooks.config->nightBladeCleaveDamageMult, 0.10f, 2.0f);
        hitData->totalDamage *= cleaveMult;
        const bool isBehind = Domain::IsPlayerBehindEnemy(targetVec, targetYaw, playerVec);
        if (g_hooks.onCombatMeleeHit) {
          g_hooks.onCombatMeleeHit(targetId, isBehind, targetMarked);
        }
        return;
      }

      // 2. Decide Ambush consumption BEFORE invoking original sneak-attack calculation so non-qualifying hits
      //    and multi-target secondary hits bypass emulated sneak crits while real crouch (Ctrl) stays untouched.
      const bool ambushOpen     = g_hooks.isAmbushWindowOpen && g_hooks.isAmbushWindowOpen();
      const bool isCombatTarget = target->IsInCombat() || target->IsHostileToActor(player);
      bool       consumedAmbush = false;
      if (weaponQualifiesAmbush) {
        if (ambushOpen && g_hooks.tryConsumeAmbushHit) {
          consumedAmbush = g_hooks.tryConsumeAmbushHit();
        } else if (!ambushOpen && isCombatTarget && g_hooks.tryConsumeStrongMistAmbush) {
          consumedAmbush = g_hooks.tryConsumeStrongMistAmbush(targetId, playerVec, targetVec);
        }
      }

      if (!consumedAmbush) {
        CallOrigCalculateSneakAttack(hitData, /*bypassEmulation=*/true);
        if (targetMarked) {
          ApplyShadowMarkHitDebuffs(hitData, target, targetId);
        }
        if (isSword && g_hooks.onNightBladePhysicalHit) {
          g_hooks.onNightBladePhysicalHit(target, targetMarked);
        }
        if (!isCombatTarget) {
          return;
        }
        const bool isBehind = Domain::IsPlayerBehindEnemy(targetVec, targetYaw, playerVec);
        if (weaponQualifiesAmbush && targetMarked && isBehind && g_hooks.config->markBackstabDamageMult > 1.0f) {
          hitData->totalDamage *= g_hooks.config->markBackstabDamageMult;
        }
        if (g_hooks.onCombatMeleeHit) {
          g_hooks.onCombatMeleeHit(targetId, isBehind, targetMarked);
        }
        return;
      }

      SITDAPI::AmbushContext ctx{};
      ctx.targetFormId     = target->GetFormID();
      ctx.weaponFormId     = weapon->GetFormID();
      ctx.baseDamage       = hitData->totalDamage;
      ctx.bonusDamage      = 0.0f;
      ctx.damageMultiplier = 1.0f;
      ctx.isRanged         = false;
      ctx.applySneakAttack = g_hooks.config->applySneakAttack;

      if (g_hooks.invokeCallbacks) {
        g_hooks.invokeCallbacks(ctx);
      }

      // Run original sneak-attack calculation (vanilla + STB.dll) AND fallback BGSEntryPoint::kModSneakAttackMult
      // inside ScopedAmbushSneakContext while SneakStateEmulation is still intact (teardown is deferred via AddTask).
      float loggedBaseMult = hitData->bonusHealthDamageMult;
      if (ctx.applySneakAttack) {
        ScopedAmbushSneakContext sneakCtx(player, target, g_hooks.detectionSnapshot);
        CallOrigCalculateSneakAttack(hitData, /*bypassEmulation=*/false);
        loggedBaseMult = hitData->bonusHealthDamageMult;

        if (!hitData->flags.any(RE::HitData::Flag::kSneakAttack)) {
          const float baseMult           = GetBaseWeaponSneakMult(weapon);
          loggedBaseMult                 = baseMult;
          hitData->bonusHealthDamageMult = baseMult;

          RE::BGSEntryPoint::HandleEntryPoint(
            RE::BGSEntryPoint::ENTRY_POINT::kModSneakAttackMult,
            player,
            weapon,
            target,
            &hitData->bonusHealthDamageMult);

          const float finalMult = hitData->bonusHealthDamageMult;
          if (std::isfinite(finalMult) && finalMult > 1.0f) {
            hitData->totalDamage *= finalMult;
            hitData->flags.set(RE::HitData::Flag::kSneakAttack);
          }
        }
      } else {
        CallOrigCalculateSneakAttack(hitData, /*bypassEmulation=*/true);
      }

      if (targetMarked) {
        ApplyShadowMarkHitDebuffs(hitData, target, targetId);
      }

      const float cfgMult   = (std::isfinite(g_hooks.config->ambushDamageMult) && g_hooks.config->ambushDamageMult > 0.0f)
                                ? g_hooks.config->ambushDamageMult
                                : 1.0f;
      const float safeBonus = std::isfinite(ctx.bonusDamage) ? ctx.bonusDamage : 0.0f;
      const float safeMult  = (std::isfinite(ctx.damageMultiplier) && ctx.damageMultiplier >= 0.0f) ? ctx.damageMultiplier : 1.0f;
      if (safeBonus != 0.0f || safeMult != 1.0f || std::fabs(cfgMult - 1.0f) > 1e-3f) {
        hitData->totalDamage = std::max(0.0f, (hitData->totalDamage + safeBonus) * safeMult * cfgMult);
      }

      const bool dashBehind = g_hooks.isBehindDashTarget && g_hooks.isBehindDashTarget(target);
      const bool isBackstab = Domain::ShouldApplyBackstabEffects(
        /*isPairedBackstab=*/false,
        dashBehind,
        targetVec,
        targetYaw,
        playerVec,
        g_hooks.config->markOnlyFromBehind);

      // Tactical backstab bonus against sneak-crit-immune targets (does NOT set kSneakAttack flag).
      if (ctx.applySneakAttack && !hitData->flags.any(RE::HitData::Flag::kSneakAttack) && isBackstab &&
          g_hooks.config->immuneBackstabMult > 1.0f) {
        hitData->totalDamage *= g_hooks.config->immuneBackstabMult;
      }

      // Clear weak vanilla hit stagger when our reliable backstab stagger will take over on the next frame.
      if (g_hooks.config->ambushBackstabStagger && isBackstab) {
        hitData->stagger = 0.0f;
      }

      if (isSword && g_hooks.onNightBladePhysicalHit) {
        g_hooks.onNightBladePhysicalHit(target, targetMarked);
      }
      if (g_hooks.onAmbushImpact) {
        g_hooks.onAmbushImpact(player, target, isBackstab);
      }

      if (auto* modEvents = SKSE::GetModCallbackEventSource()) {
        SKSE::ModCallbackEvent ev{
          .eventName = "SITD_AmbushHit",
          .strArg    = "",
          .numArg    = hitData->bonusHealthDamageMult,
          .sender    = target,
        };
        modEvents->SendEvent(&ev);
      }

      if (!g_hooks.config->ambushSpell.empty()) {
        if (auto* spell = ResolveAmbushSpell(g_hooks.config->ambushSpell)) {
          QueueAmbushSpellCast(target, spell);
        } else {
          logger::warn("AmbushSystem: failed to resolve AmbushSpell '{}'", g_hooks.config->ambushSpell);
        }
      }

      logger::info(
        "Ambush hit on '{}' (0x{:08X}) with '{}' (0x{:08X}): baseMult={:.2f}x -> sneakMult={:.2f}x, totalDamage={:.1f}, sneakFlag={}",
        target->GetName(),
        target->GetFormID(),
        weapon->GetName(),
        weapon->GetFormID(),
        loggedBaseMult,
        hitData->bonusHealthDamageMult,
        hitData->totalDamage,
        hitData->flags.any(RE::HitData::Flag::kSneakAttack));
    }
  }  // namespace

  bool AmbushSystem::Install(AmbushSystemHooks hooks)
  {
    g_hooks = std::move(hooks);
    if (g_installed) {
      return true;
    }

    if (!REL::Module::IsSE()) {
      logger::warn("AmbushSystem: HitData::Populate sneak-attack hook offset is currently verified for Skyrim SE 1.5.97 only");
      return false;
    }

    // Verified in SkyrimSE.exe 1.5.97: REL::ID(42832) (HitData::Populate, RVA 0x742850) + 0x372
    // is `E8 29 17 00 00 call FUN_1407442F0` (CalculateCriticalAndSneakAttack), invoked by both vanilla melee and Precision.
    const std::uintptr_t callSite = REL::ID(42832).address() + 0x372;
    const auto           opcode   = *reinterpret_cast<const std::uint8_t*>(callSite);
    if (opcode != 0xE8u) {
      logger::error("AmbushSystem: unexpected opcode 0x{:02X} at HitData::Populate+0x372; hook skipped", opcode);
      return false;
    }

    auto& trampoline          = SKSE::GetTrampoline();
    g_origCalculateSneakAttack = trampoline.write_call<5>(callSite, CalculateSneakAttackThunk);
    g_installed                = true;
    logger::info("Installed AmbushSystem hook at HitData::Populate+0x372 (SE ID 42832)");
    return true;
  }

  bool AmbushSystem::IsInstalled() noexcept
  {
    return g_installed;
  }
}  // namespace SITD::Engine
