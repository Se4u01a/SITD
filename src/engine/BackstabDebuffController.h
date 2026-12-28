#pragma once

#include "domain/BackstabDebuff.h"
#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthRenderData.h"

#include <cstdint>
#include <span>
#include <vector>

namespace RE
{
  class Actor;
  class PlayerCharacter;
}

namespace SITD::Engine
{
  // Manages two post-backstab mechanics tuned for dual-wield follow-up behind the enemy:
  //   1. Deferred reliable forward stagger (waits until bIsSynced / KillMove_State exits and optional hitstop ends).
  //   2. Shadow Turn-Slow Mark debuff via lock-free VTABLE_Character[0] slot 0x11A (ModifyMovementData, NPC-only).
  class BackstabDebuffController
  {
  public:
    static bool InstallHooks();

    void QueueBackstabStagger(
      RE::PlayerCharacter*             player,
      RE::Actor*                       victim,
      const Domain::OpenStealthConfig& config,
      bool                             forceBehindDir,
      bool                             waitForHitstop,
      int                              minFrames = 1);
    void QueueMistBurstStagger(
      RE::PlayerCharacter* player,
      RE::Actor*           victim,
      float                magnitude,
      bool                 bypassImmunity);

    void ApplyTurnSlowMark(RE::Actor* victim, const Domain::OpenStealthConfig& config, float playerSneak = 0.0f);
    void SetMistSlowedActors(std::span<const std::uint32_t> actorFormIds, float turnSpeedMult) noexcept;
    void OnConfigChanged(const Domain::OpenStealthConfig& config) noexcept;

    void Tick(
      RE::PlayerCharacter*             player,
      float                            dt,
      bool                             isHitstopActive,
      const Domain::OpenStealthConfig& config);

    void FillRenderMarks(std::vector<Domain::TurnSlowMarkVisual>& outMarks) const;
    void Reset() noexcept;

    [[nodiscard]] bool  IsMarked(std::uint32_t actorFormId) const noexcept { return tracker_.IsMarked(actorFormId); }
    [[nodiscard]] float GetArmorShred(std::uint32_t actorFormId) const noexcept;
    [[nodiscard]] float GetIncomingStaggerMult(std::uint32_t actorFormId) const noexcept;
    [[nodiscard]] bool  ConsumeMarkedForKill(std::uint32_t actorFormId) noexcept;

  private:
    struct PendingStagger
    {
      RE::FormID      victimFormId{0u};
      RE::ActorHandle victimHandle{};
      RE::ActorHandle aggressorHandle{};
      float           magnitude{0.85f};
      bool            forceBehindDir{true};
      bool            bypassImmunity{true};
      bool            waitForHitstop{false};
      int             minFramesRemaining{1};
      float           timeoutRemaining{0.40f};
    };

    struct RecentlyDeadMark
    {
      RE::FormID actorFormId{0u};
      float      graceRemaining{0.0f};
    };

    void SyncAtomicMarks() const noexcept;
    static void TryExecuteStagger(const PendingStagger& req);

    std::vector<PendingStagger>   pendingStaggers_{};
    std::vector<RecentlyDeadMark> recentlyDeadMarks_{};
    Domain::TurnSlowMarkTracker   tracker_{};
  };
}  // namespace SITD::Engine
