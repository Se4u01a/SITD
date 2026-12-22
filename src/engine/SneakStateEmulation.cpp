#include "PCH.h"
#include "engine/SneakStateEmulation.h"

#include <atomic>
#include <cstdint>
#include <vector>

namespace SITD::Engine
{
  namespace
  {
    constexpr std::uint32_t kMoveModeSneakingBit = 0x200u;

    std::atomic<bool> g_active{false};
    bool              g_installed{false};

    using DoGetMoveModeBitsFn = bool (*)(RE::ActorState*, std::uint32_t);

    template <int Slot>
    struct MoveModeBitsHook
    {
      static inline REL::Relocation<DoGetMoveModeBitsFn> original{};

      static bool Thunk(RE::ActorState* a_state, std::uint32_t a_bits)
      {
        if (a_bits == kMoveModeSneakingBit && g_active.load(std::memory_order_acquire)) {
          auto* player = RE::PlayerCharacter::GetSingleton();
          // Pointer equality ONLY — never dereference a_state! GameFunc__native::IsSneaking (ID 21118)
          // passes (ActorState*)0xB8 when a condition runs on a null or non-Actor subject.
          if (player && a_state != nullptr && a_state == player->AsActorState()) {
            return true;
          }
        }
        return original(a_state, a_bits);
      }
    };

    template <int Slot>
    bool PatchCall5(std::uintptr_t site, const char* label)
    {
      const auto opcode = *reinterpret_cast<const std::uint8_t*>(site);
      if (opcode != 0xE8u) {
        logger::warn(
          "SneakStateEmulation hook '{}' skipped: expected 0xE8 at {:X}, got {:02X}",
          label,
          site,
          opcode);
        return false;
      }
      MoveModeBitsHook<Slot>::original = SKSE::GetTrampoline().write_call<5>(site, &MoveModeBitsHook<Slot>::Thunk);
      return true;
    }

    void RefreshPlayerSneakEffects(RE::PlayerCharacter* player)
    {
      if (!player) {
        return;
      }

      if (auto* mt = player->AsMagicTarget()) {
        if (auto* list = mt->GetActiveEffectList()) {
          std::vector<RE::ActiveEffect*> toRefresh;
          for (auto* effect : *list) {
            if (!effect) {
              continue;
            }
            if (effect->flags.any(RE::ActiveEffect::Flag::kHasConditions) &&
                !effect->flags.any(RE::ActiveEffect::Flag::kDispelled)) {
              toRefresh.push_back(effect);
            }
          }
          for (auto* effect : toRefresh) {
            if (!effect->flags.any(RE::ActiveEffect::Flag::kDispelled)) {
              effect->EvaluateConditions(0.0f, true);
            }
          }
        }
      }

      // Zero-net temporary CarryWeight nudge forces immediate recalculation of cached walk/run speed
      // so BGSEntryPoint::kModMovementSpeed perks conditioned on IsSneaking flip immediately.
      if (auto* avOwner = player->AsActorValueOwner()) {
        avOwner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight, 0.01f);
        avOwner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight, -0.01f);
      }
    }
  }  // namespace

  bool SneakStateEmulation::InstallHooks()
  {
    if (g_installed) {
      return true;
    }
    if (!REL::Module::IsSE()) {
      logger::warn("SneakStateEmulation: hook offsets are verified for Skyrim SE 1.5.97 only");
      return false;
    }

    int count = 0;
    // All 3 sites are binary-verified SE 1.5.97 E8 calls to ActorState::DoGetMoveModeBits (ID 38030, edx=0x200).
    // Slot 0: GameFunc__native::IsSneaking (ID 21118 + 0x30) — TESCondition perks/spells/effects/console.
    count += PatchCall5<0>(REL::ID(21118).address() + 0x30, "GameFunc::IsSneaking") ? 1 : 0;
    // Slot 1: papyrus__Actor::IsSneaking (ID 54156 + 0x19) — Papyrus Actor.IsSneaking().
    count += PatchCall5<1>(REL::ID(54156).address() + 0x19, "Papyrus::Actor::IsSneaking") ? 1 : 0;
    // Slot 2: Actor::IsSneaking (ID 19632 + 0x19) — pickpocket, sneak attacks, VATS, crime stealth, LOS.
    count += PatchCall5<2>(REL::ID(19632).address() + 0x19, "Actor::IsSneaking") ? 1 : 0;

    g_installed = (count > 0);
    logger::info("Installed {}/3 SneakStateEmulation hooks (SE)", count);
    return g_installed;
  }

  void SneakStateEmulation::SetActive(bool active, RE::PlayerCharacter* player)
  {
    const bool prev = g_active.exchange(active, std::memory_order_acq_rel);
    if (prev != active && player) {
      RefreshPlayerSneakEffects(player);
      logger::debug("SneakStateEmulation set active={} (effects refreshed)", active);
    }
  }

  void SneakStateEmulation::Reset() noexcept
  {
    g_active.store(false, std::memory_order_release);
  }

  bool SneakStateEmulation::IsActive() noexcept
  {
    return g_active.load(std::memory_order_acquire);
  }
}  // namespace SITD::Engine
