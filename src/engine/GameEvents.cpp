#include "PCH.h"
#include "engine/GameEvents.h"

#include <array>
#include <atomic>
#include <cctype>

namespace SITD::Engine
{
  namespace
  {
    const Domain::OpenStealthConfig* g_config{nullptr};
    GameEventCallbacks               g_callbacks{};
    bool                             g_dataSinksRegistered{false};
    bool                             g_inputSinkRegistered{false};
    void*                            g_attachedGraphMgr{nullptr};
    std::atomic<int>                 g_ignoreSyntheticAnimDepth{0};
    std::atomic<bool>                g_hotkeyHeld{false};
    std::atomic<bool>                g_hotkeyBlockHoldUntilRelease{false};

    bool EqualsIgnoreCase(std::string_view a, std::string_view b) noexcept
    {
      if (a.size() != b.size()) return false;
      for (std::size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) return false;
      }
      return true;
    }

    bool IsGameplayInputAllowed()
    {
      auto* ui = RE::UI::GetSingleton();
      if (!ui || ui->GameIsPaused() || ui->IsApplicationMenuOpen() || ui->IsItemMenuOpen() || ui->IsModalMenuOpen()) {
        return false;
      }

      static constexpr std::array<std::string_view, 9> kBlockingMenus = {
        RE::Console::MENU_NAME,
        RE::DialogueMenu::MENU_NAME,
        RE::BookMenu::MENU_NAME,
        RE::MapMenu::MENU_NAME,
        RE::TweenMenu::MENU_NAME,
        RE::FavoritesMenu::MENU_NAME,
        RE::JournalMenu::MENU_NAME,
        RE::SleepWaitMenu::MENU_NAME,
        RE::MainMenu::MENU_NAME,
      };
      for (const auto menu : kBlockingMenus) {
        if (ui->IsMenuOpen(menu)) {
          return false;
        }
      }

      if (auto* cm = RE::ControlMap::GetSingleton()) {
        if (cm->GetRuntimeData().textEntryCount > 0) {
          return false;
        }
      }
      return true;
    }

    void QueueOnMainThread(std::function<void()> fn)
    {
      if (auto* tasks = SKSE::GetTaskInterface()) {
        tasks->AddTask(std::move(fn));
      }
    }

    // Returns true ONLY when the player is manually casting via LeftHand (0), RightHand (1), or Voice/Power (2).
    // Explicitly ignores magicCasters[3] (kInstant), used by perk/armor/combat mods for on-hit procs.
    bool IsPlayerHandOrVoiceCastingEffect(const RE::Actor* player, RE::FormID effectFormId) noexcept
    {
      if (!player || effectFormId == 0) return false;

      const auto& rt = player->GetActorRuntimeData();
      for (int slot = 0; slot < 3; ++slot) {
        const auto* caster = rt.magicCasters[slot];
        if (!caster || !caster->currentSpell) continue;
        if (caster->state.get() == RE::MagicCaster::State::kNone) continue;

        for (const auto* eff : caster->currentSpell->effects) {
          if (eff && eff->baseEffect && eff->baseEffect->GetFormID() == effectFormId) {
            return true;
          }
        }
      }
      return false;
    }

    bool IsAllowedSword(const RE::TESObjectWEAP* weap, const Domain::OpenStealthConfig* cfg) noexcept
    {
      if (!weap || !cfg || !cfg->enableSwordNightBlade || !cfg->allowSwordsInShroud) {
        return false;
      }
      return weap->IsOneHandedSword() || (cfg->allowTwoHandedSwords && weap->IsTwoHandedSword());
    }

    bool IsAllowedStealthWeapon(const RE::TESObjectWEAP* weap, const Domain::OpenStealthConfig* cfg) noexcept
    {
      if (!weap) {
        return false;
      }
      if (weap->IsOneHandedDagger() || weap->IsHandToHandMelee()) {
        return true;
      }
      return IsAllowedSword(weap, cfg);
    }

    Domain::WeaponKind ClassifyWeaponForm(const RE::TESForm* form) noexcept
    {
      if (!form) {
        return Domain::WeaponKind::Unarmed;
      }
      if (const auto* weap = form->As<RE::TESObjectWEAP>()) {
        if (weap->IsOneHandedDagger()) return Domain::WeaponKind::Dagger;
        if (IsAllowedSword(weap, g_config)) return Domain::WeaponKind::Sword;
        if (weap->IsBow() || weap->IsCrossbow()) return Domain::WeaponKind::BowOrCrossbow;
        if (weap->IsStaff()) return Domain::WeaponKind::StaffOrSpell;
        if (weap->IsHandToHandMelee()) return Domain::WeaponKind::Unarmed;
        return Domain::WeaponKind::OtherMelee;
      }
      if (form->Is(RE::FormType::Spell)) {
        return Domain::WeaponKind::StaffOrSpell;
      }
      return Domain::WeaponKind::Unarmed;
    }

    Domain::WeaponKind ClassifyEquippedAttackWeapon(const RE::PlayerCharacter* player, bool preferLeftHand) noexcept
    {
      if (!player) {
        return Domain::WeaponKind::Unarmed;
      }
      const auto* primary = player->GetEquippedObject(preferLeftHand);
      if (primary) {
        return ClassifyWeaponForm(primary);
      }
      const auto* secondary = player->GetEquippedObject(!preferLeftHand);
      return ClassifyWeaponForm(secondary);
    }

    bool IsSpellFireAnimTag(std::string_view tag) noexcept
    {
      static constexpr std::array<std::string_view, 3> kSpellTags = {
        "MRh_SpellFire_Event",
        "MLh_SpellFire_Event",
        "Voice_SpellFire_Event",
      };
      for (const auto candidate : kSpellTags) {
        if (EqualsIgnoreCase(tag, candidate)) {
          return true;
        }
      }
      return false;
    }

    bool IsDodgeAnimTag(std::string_view tag) noexcept
    {
      // RollTrigger & SidestepTrigger verified in STB's The Ultimate Dodge Mod (UDActivationScript.psc).
      static constexpr std::array<std::string_view, 11> kDodgeTags = {
        "RollTrigger",
        "SidestepTrigger",
        "TKDodgeForward",
        "TKDodgeBack",
        "TKDodgeLeft",
        "TKDodgeRight",
        "TKDR_DodgeStart",
        "TKDodgeStart",
        "Dodge",
        "MCO_DodgeOpen",
        "SneakSprintStartRoll",
      };
      for (const auto candidate : kDodgeTags) {
        if (EqualsIgnoreCase(tag, candidate)) {
          return true;
        }
      }
      return false;
    }

    class InputEventSink final : public RE::BSTEventSink<RE::InputEvent*>
    {
    public:
      static InputEventSink& GetSingleton()
      {
        static InputEventSink instance;
        return instance;
      }

      RE::BSEventNotifyControl ProcessEvent(
        RE::InputEvent* const*              a_event,
        RE::BSTEventSource<RE::InputEvent*>*) override
      {
        if (!a_event || !g_config ||
            (g_config->hotkeyScanCode == 0u && g_config->darkMistHotkeyScanCode == 0u)) {
          return RE::BSEventNotifyControl::kContinue;
        }

        for (auto* ev = *a_event; ev; ev = ev->next) {
          if (ev->GetEventType() != RE::INPUT_EVENT_TYPE::kButton) continue;
          const auto* btn = ev->AsButtonEvent();
          if (!btn) continue;
          if (btn->GetDevice() != RE::INPUT_DEVICE::kKeyboard) continue;

          const auto code = btn->GetIDCode();
          if (g_config->darkMistHotkeyScanCode != 0u && code == g_config->darkMistHotkeyScanCode) {
            if (btn->IsDown() && IsGameplayInputAllowed()) {
              QueueOnMainThread([]() {
                if (g_callbacks.onDarkMistHotkey) {
                  g_callbacks.onDarkMistHotkey();
                }
              });
            }
            continue;
          }

          if (g_config->hotkeyScanCode == 0u || code != g_config->hotkeyScanCode) continue;

          // Always clear held state on key release even when a menu is open so the key never gets stuck.
          if (btn->IsUp() || !btn->IsPressed()) {
            g_hotkeyHeld.store(false, std::memory_order_release);
            g_hotkeyBlockHoldUntilRelease.store(false, std::memory_order_release);
            continue;
          }

          if (!IsGameplayInputAllowed()) {
            g_hotkeyHeld.store(false, std::memory_order_release);
            continue;
          }

          if (btn->IsDown()) {
            g_hotkeyHeld.store(true, std::memory_order_release);
            QueueOnMainThread([]() {
              if (g_callbacks.onToggleHotkey) {
                g_callbacks.onToggleHotkey();
              }
            });
          } else if (btn->IsPressed()) {
            g_hotkeyHeld.store(true, std::memory_order_release);
          }
        }
        return RE::BSEventNotifyControl::kContinue;
      }
    };

    class MagicEffectApplySink final : public RE::BSTEventSink<RE::TESMagicEffectApplyEvent>
    {
    public:
      static MagicEffectApplySink& GetSingleton()
      {
        static MagicEffectApplySink instance;
        return instance;
      }

      RE::BSEventNotifyControl ProcessEvent(
        const RE::TESMagicEffectApplyEvent*              a_event,
        RE::BSTEventSource<RE::TESMagicEffectApplyEvent>*) override
      {
        if (!a_event || !g_callbacks.isStealthActive || !g_callbacks.isStealthActive()) {
          return RE::BSEventNotifyControl::kContinue;
        }

        if (a_event->caster && a_event->caster->IsPlayerRef()) {
          const auto* casterActor = a_event->caster->As<RE::Actor>();
          if (IsPlayerHandOrVoiceCastingEffect(casterActor, a_event->magicEffect)) {
            if (const auto* mgef = RE::TESForm::LookupByID<RE::EffectSetting>(a_event->magicEffect)) {
              const bool isConstant = (mgef->data.castingType == RE::MagicSystem::CastingType::kConstantEffect);
              const bool isHidden   = mgef->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kHideInUI);
              if (!isConstant && !isHidden) {
                QueueOnMainThread([]() {
                  if (g_callbacks.onSpellCast) {
                    g_callbacks.onSpellCast();
                  }
                });
              }
            }
          }
        }
        return RE::BSEventNotifyControl::kContinue;
      }
    };

    class HitBreakSink final : public RE::BSTEventSink<RE::TESHitEvent>
    {
    public:
      static HitBreakSink& GetSingleton()
      {
        static HitBreakSink instance;
        return instance;
      }

      RE::BSEventNotifyControl ProcessEvent(
        const RE::TESHitEvent*              a_event,
        RE::BSTEventSource<RE::TESHitEvent>*) override
      {
        if (!a_event || !g_callbacks.isStealthActive || !g_callbacks.isStealthActive()) {
          return RE::BSEventNotifyControl::kContinue;
        }

        if (a_event->target && a_event->target->IsPlayerRef()) {
          // Ignore null/self hits and non-hostile magic items (buffs, potions, passive cloaks).
          if (!a_event->cause || a_event->cause->IsPlayerRef()) {
            return RE::BSEventNotifyControl::kContinue;
          }
          if (a_event->source != 0u) {
            if (const auto* srcForm = RE::TESForm::LookupByID(a_event->source)) {
              if (const auto* magic = srcForm->As<RE::MagicItem>(); magic && !magic->IsHostile()) {
                return RE::BSEventNotifyControl::kContinue;
              }
            }
          }
          QueueOnMainThread([]() {
            if (g_callbacks.onDamageTaken) {
              g_callbacks.onDamageTaken();
            }
          });
        }
        return RE::BSEventNotifyControl::kContinue;
      }
    };

    class ActivateBreakSink final : public RE::BSTEventSink<RE::TESActivateEvent>
    {
    public:
      static ActivateBreakSink& GetSingleton()
      {
        static ActivateBreakSink instance;
        return instance;
      }

      RE::BSEventNotifyControl ProcessEvent(
        const RE::TESActivateEvent*              a_event,
        RE::BSTEventSource<RE::TESActivateEvent>*) override
      {
        if (!a_event || !g_callbacks.isStealthActive || !g_callbacks.isStealthActive()) {
          return RE::BSEventNotifyControl::kContinue;
        }
        if (a_event->actionRef && a_event->actionRef->IsPlayerRef()) {
          QueueOnMainThread([]() {
            if (g_callbacks.onActivateObject) {
              g_callbacks.onActivateObject();
            }
          });
        }
        return RE::BSEventNotifyControl::kContinue;
      }
    };

    class CellLoadedSink final : public RE::BSTEventSink<RE::TESCellFullyLoadedEvent>
    {
    public:
      static CellLoadedSink& GetSingleton()
      {
        static CellLoadedSink instance;
        return instance;
      }

      RE::BSEventNotifyControl ProcessEvent(
        const RE::TESCellFullyLoadedEvent*              a_event,
        RE::BSTEventSource<RE::TESCellFullyLoadedEvent>*) override
      {
        if (!a_event || !a_event->cell || !g_callbacks.isStealthActive || !g_callbacks.isStealthActive()) {
          return RE::BSEventNotifyControl::kContinue;
        }
        if (!g_callbacks.getActiveAnchor) {
          return RE::BSEventNotifyControl::kContinue;
        }

        QueueOnMainThread([]() {
          if (!g_callbacks.isStealthActive || !g_callbacks.isStealthActive() || !g_callbacks.getActiveAnchor) {
            return;
          }
          auto* player = RE::PlayerCharacter::GetSingleton();
          if (!player) {
            return;
          }
          const auto  anchor     = g_callbacks.getActiveAnchor();
          const auto* parentCell = player->GetParentCell();
          const auto* worldspace = player->GetWorldspace();
          const auto  curCellId  = parentCell ? parentCell->GetFormID() : 0u;
          const auto  curWorldId = worldspace ? worldspace->GetFormID() : 0u;

          // Ignore exterior grid streaming within the same worldspace; reset only on real interior/worldspace transitions.
          const bool worldChanged    = (curWorldId != anchor.worldspaceFormId);
          const bool interiorChanged = (parentCell && parentCell->IsInteriorCell() && curCellId != anchor.cellFormId);
          if ((worldChanged || interiorChanged) && g_callbacks.onLifecycleReset) {
            g_callbacks.onLifecycleReset("CellChanged");
          }
        });
        return RE::BSEventNotifyControl::kContinue;
      }
    };

    class EquipBreakSink final : public RE::BSTEventSink<RE::TESEquipEvent>
    {
    public:
      static EquipBreakSink& GetSingleton()
      {
        static EquipBreakSink instance;
        return instance;
      }

      RE::BSEventNotifyControl ProcessEvent(
        const RE::TESEquipEvent*              a_event,
        RE::BSTEventSource<RE::TESEquipEvent>*) override
      {
        if (!a_event || !a_event->equipped || !g_callbacks.isStealthActive || !g_callbacks.isStealthActive()) {
          return RE::BSEventNotifyControl::kContinue;
        }
        if (!a_event->actor || !a_event->actor->IsPlayerRef()) {
          return RE::BSEventNotifyControl::kContinue;
        }
        if (const auto* form = RE::TESForm::LookupByID(a_event->baseObject)) {
          if (const auto* weap = form->As<RE::TESObjectWEAP>()) {
            if (!IsAllowedStealthWeapon(weap, g_config)) {
              QueueOnMainThread([]() {
                if (g_callbacks.onEquipNonDagger) {
                  g_callbacks.onEquipNonDagger();
                }
              });
            }
          }
        }
        return RE::BSEventNotifyControl::kContinue;
      }
    };

    class DeathSink final : public RE::BSTEventSink<RE::TESDeathEvent>
    {
    public:
      static DeathSink& GetSingleton()
      {
        static DeathSink instance;
        return instance;
      }

      RE::BSEventNotifyControl ProcessEvent(
        const RE::TESDeathEvent*              a_event,
        RE::BSTEventSource<RE::TESDeathEvent>*) override
      {
        if (!a_event || !a_event->actorDying) {
          return RE::BSEventNotifyControl::kContinue;
        }

        if (a_event->actorDying->IsPlayerRef()) {
          QueueOnMainThread([]() {
            if (g_callbacks.onLifecycleReset) {
              g_callbacks.onLifecycleReset("PlayerDied");
            }
          });
          return RE::BSEventNotifyControl::kContinue;
        }

        // Non-player killed by player -> trigger Shadow Points kill gain, Reflex cancel, Dark Mist & ResetCooldownOnKill once on initial dying edge (!dead).
        if (!a_event->dead && a_event->actorKiller && a_event->actorKiller->IsPlayerRef()) {
          const std::uint32_t victimId  = a_event->actorDying->GetFormID();
          const auto          vPos      = a_event->actorDying->GetPosition();
          const Domain::Vec3  victimPos{vPos.x, vPos.y, vPos.z};
          QueueOnMainThread([victimId, victimPos]() {
            if (g_callbacks.onPlayerKill) {
              g_callbacks.onPlayerKill(victimId, victimPos);
            }
          });
        }
        return RE::BSEventNotifyControl::kContinue;
      }
    };

    class PlayerAnimEventSink final : public RE::BSTEventSink<RE::BSAnimationGraphEvent>
    {
    public:
      static PlayerAnimEventSink& GetSingleton()
      {
        static PlayerAnimEventSink instance;
        return instance;
      }

      RE::BSEventNotifyControl ProcessEvent(
        const RE::BSAnimationGraphEvent*              a_event,
        RE::BSTEventSource<RE::BSAnimationGraphEvent>*) override
      {
        if (!a_event || !a_event->holder || !a_event->holder->IsPlayerRef()) {
          return RE::BSEventNotifyControl::kContinue;
        }

        const std::string_view tag = a_event->tag.c_str();
        if (tag.empty()) {
          return RE::BSEventNotifyControl::kContinue;
        }

        if (IsDodgeAnimTag(tag)) {
          QueueOnMainThread([]() {
            if (g_callbacks.onPlayerDodge) {
              g_callbacks.onPlayerDodge();
            }
          });
          return RE::BSEventNotifyControl::kContinue;
        }

        if (g_ignoreSyntheticAnimDepth.load(std::memory_order_acquire) == 0 &&
            (EqualsIgnoreCase(tag, "weaponSwing") || EqualsIgnoreCase(tag, "weaponLeftSwing"))) {
          const bool leftHand = EqualsIgnoreCase(tag, "weaponLeftSwing");
          if (g_callbacks.onWeaponSwing) {
            QueueOnMainThread([]() {
              if (g_callbacks.onWeaponSwing) {
                g_callbacks.onWeaponSwing();
              }
            });
          }
          if (g_callbacks.isNightBladeActive && g_callbacks.isNightBladeActive()) {
            QueueOnMainThread([leftHand]() {
              if (g_callbacks.onNightBladeSwing) {
                g_callbacks.onNightBladeSwing(leftHand);
              }
            });
          }
        }

        if (!g_callbacks.isStealthActive || !g_callbacks.isStealthActive()) {
          return RE::BSEventNotifyControl::kContinue;
        }

        if (IsSpellFireAnimTag(tag)) {
          QueueOnMainThread([]() {
            if (g_callbacks.onSpellCast) {
              g_callbacks.onSpellCast();
            }
          });
          return RE::BSEventNotifyControl::kContinue;
        }

        if (g_ignoreSyntheticAnimDepth.load(std::memory_order_acquire) > 0) {
          return RE::BSEventNotifyControl::kContinue;
        }

        auto dispatchAttack = [](Domain::WeaponKind weapon) {
          QueueOnMainThread([weapon]() {
            if (g_callbacks.onPlayerAttack) {
              g_callbacks.onPlayerAttack(weapon);
            }
          });
        };

        auto dispatchEquippedAttack = [](bool preferLeftHand) {
          QueueOnMainThread([preferLeftHand]() {
            if (g_callbacks.onPlayerAttack) {
              const auto weapon = ClassifyEquippedAttackWeapon(RE::PlayerCharacter::GetSingleton(), preferLeftHand);
              g_callbacks.onPlayerAttack(weapon);
            }
          });
        };

        if (EqualsIgnoreCase(tag, "bashRelease")) {
          dispatchAttack(Domain::WeaponKind::ShieldBash);
        } else if (EqualsIgnoreCase(tag, "bowRelease") || EqualsIgnoreCase(tag, "arrowRelease")) {
          dispatchAttack(Domain::WeaponKind::BowOrCrossbow);
        } else if (EqualsIgnoreCase(tag, "SoundPlay.WPNSwingUnarmed")) {
          dispatchAttack(Domain::WeaponKind::Unarmed);
        } else if (EqualsIgnoreCase(tag, "attackStartLeft") || EqualsIgnoreCase(tag, "weaponLeftSwing")) {
          dispatchEquippedAttack(true);
        } else if (
          EqualsIgnoreCase(tag, "attackStart") || EqualsIgnoreCase(tag, "weaponSwing") ||
          EqualsIgnoreCase(tag, "PowerAttack_Start")) {
          dispatchEquippedAttack(false);
        }

        return RE::BSEventNotifyControl::kContinue;
      }
    };
  }  // namespace

  GameEvents::ScopedIgnoreSyntheticAnim::ScopedIgnoreSyntheticAnim() noexcept
  {
    g_ignoreSyntheticAnimDepth.fetch_add(1, std::memory_order_acq_rel);
  }

  GameEvents::ScopedIgnoreSyntheticAnim::~ScopedIgnoreSyntheticAnim() noexcept
  {
    g_ignoreSyntheticAnimDepth.fetch_sub(1, std::memory_order_acq_rel);
  }

  void GameEvents::Configure(const Domain::OpenStealthConfig* config, GameEventCallbacks callbacks)
  {
    g_config    = config;
    g_callbacks = std::move(callbacks);
  }

  bool GameEvents::HasValidDaggerLoadout(const RE::PlayerCharacter* player) noexcept
  {
    if (!player) return false;

    const auto* rightForm = player->GetEquippedObject(false);
    const auto* leftForm  = player->GetEquippedObject(true);

    bool hasDagger     = false;
    bool hasDisallowed = false;

    auto inspect = [&](const RE::TESForm* form) {
      if (!form) return;
      if (const auto* weap = form->As<RE::TESObjectWEAP>()) {
        if (weap->IsOneHandedDagger()) {
          hasDagger = true;
        } else if (!weap->IsHandToHandMelee()) {
          hasDisallowed = true;
        }
      }
    };

    inspect(rightForm);
    inspect(leftForm);
    return hasDagger && !hasDisallowed;
  }

  Domain::StealthWeaponProfile GameEvents::GetEquippedStealthProfile(
    const RE::PlayerCharacter*       player,
    const Domain::OpenStealthConfig* config) noexcept
  {
    if (!player) {
      return Domain::StealthWeaponProfile::None;
    }

    const auto* rightForm = player->GetEquippedObject(false);
    const auto* leftForm  = player->GetEquippedObject(true);

    bool hasDagger     = false;
    bool hasSword      = false;
    bool hasDisallowed = false;

    auto inspect = [&](const RE::TESForm* form) {
      if (!form) return;
      if (const auto* weap = form->As<RE::TESObjectWEAP>()) {
        if (weap->IsOneHandedDagger()) {
          hasDagger = true;
        } else if (IsAllowedSword(weap, config)) {
          hasSword = true;
        } else if (!weap->IsHandToHandMelee()) {
          hasDisallowed = true;
        }
      }
    };

    inspect(rightForm);
    inspect(leftForm);
    if (hasDisallowed && (!config || config->requireDaggerToEnter)) {
      return Domain::StealthWeaponProfile::None;
    }
    if (const auto* rw = rightForm ? rightForm->As<RE::TESObjectWEAP>() : nullptr) {
      if (rw->IsOneHandedDagger()) return Domain::StealthWeaponProfile::Dagger;
      if (IsAllowedSword(rw, config)) return Domain::StealthWeaponProfile::Sword;
    }
    if (hasDagger) return Domain::StealthWeaponProfile::Dagger;
    if (hasSword) return Domain::StealthWeaponProfile::Sword;
    return Domain::StealthWeaponProfile::None;
  }

  bool GameEvents::HasValidStealthLoadout(
    const RE::PlayerCharacter*       player,
    const Domain::OpenStealthConfig* config) noexcept
  {
    if (!config || !config->requireDaggerToEnter) {
      return true;
    }
    return GetEquippedStealthProfile(player, config) != Domain::StealthWeaponProfile::None;
  }

  void GameEvents::InitializeDataSinks()
  {
    if (g_dataSinksRegistered) return;

    if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
      holder->AddEventSink(&MagicEffectApplySink::GetSingleton());
      holder->AddEventSink(&HitBreakSink::GetSingleton());
      holder->AddEventSink(&ActivateBreakSink::GetSingleton());
      holder->AddEventSink(&EquipBreakSink::GetSingleton());
      holder->AddEventSink(&CellLoadedSink::GetSingleton());
      holder->AddEventSink(&DeathSink::GetSingleton());
      g_dataSinksRegistered = true;
      logger::info("Registered ScriptEventSourceHolder sinks (MagicEffect, Hit, Activate, Equip, CellLoaded, Death)");
    }
  }

  void GameEvents::InitializeInputSink()
  {
    if (g_inputSinkRegistered) return;
    if (auto* inputMgr = RE::BSInputDeviceManager::GetSingleton()) {
      inputMgr->AddEventSink(&InputEventSink::GetSingleton());
      g_inputSinkRegistered = true;
      logger::info(
        "Registered InputEvent sink (toggle hotkey scanCode=0x{:X})",
        g_config ? g_config->hotkeyScanCode : 0u);
    }
  }

  void GameEvents::EnsurePlayerAnimSinkAttached(RE::PlayerCharacter* player)
  {
    if (!player) return;

    RE::BSTSmartPointer<RE::BSAnimationGraphManager> mgr;
    if (!player->GetAnimationGraphManager(mgr) || !mgr) {
      return;
    }

    if (mgr.get() == g_attachedGraphMgr) {
      return;
    }

    if (player->AddAnimationGraphEventSink(&PlayerAnimEventSink::GetSingleton())) {
      g_attachedGraphMgr = mgr.get();
      logger::debug("Attached PlayerAnimationGraphEvent sink (mgr={:p})", g_attachedGraphMgr);
    }
  }

  bool GameEvents::IsHotkeyHeldForDash() noexcept
  {
    return g_hotkeyHeld.load(std::memory_order_acquire) &&
           !g_hotkeyBlockHoldUntilRelease.load(std::memory_order_acquire) && IsGameplayInputAllowed();
  }

  void GameEvents::BlockHoldUntilReleaseIfHeld() noexcept
  {
    if (g_hotkeyHeld.load(std::memory_order_acquire)) {
      g_hotkeyBlockHoldUntilRelease.store(true, std::memory_order_release);
    }
  }

  void GameEvents::ResetHotkeyState() noexcept
  {
    g_hotkeyHeld.store(false, std::memory_order_release);
    g_hotkeyBlockHoldUntilRelease.store(false, std::memory_order_release);
  }

  void GameEvents::ResetAnimSinkTracking()
  {
    g_attachedGraphMgr = nullptr;
  }
}  // namespace SITD::Engine
