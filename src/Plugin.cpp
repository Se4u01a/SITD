#include "PCH.h"

#include "ShadowsInTheDarknessAPI.h"
#include "domain/DetectionFormula.h"
#include "domain/DetectionSnapshot.h"
#include "domain/MistDisturbances.h"
#include "domain/NightBlade.h"
#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"
#include "engine/AmbushSystem.h"
#include "engine/BackstabDebuffController.h"
#include "engine/DebugMenu.h"
#include "engine/DetectionOverrides.h"
#include "engine/DetectionReveal.h"
#include "engine/DirectionalDash.h"
#include "engine/EnemySensor.h"
#include "engine/FrameHook.h"
#include "engine/GameEvents.h"
#include "engine/IOpenStealthRenderer.h"
#include "engine/ImGuiOpenStealthRenderer.h"
#include "engine/NightBladeController.h"
#include "engine/PhantomVisualAdapter.h"
#include "engine/PlayerVisualController.h"
#include "engine/ShadowDash.h"
#include "engine/SneakStateEmulation.h"
#include "engine/StealthAudio.h"
#include "engine/StealthForms.h"
#include "engine/VolumetricMistPass.h"

#include <chrono>
#include <spdlog/sinks/basic_file_sink.h>

namespace
{
  using namespace SITD;

  constexpr std::uint32_t kSerUniqueId       = 0x53495444;  // 'SITD'
  constexpr std::uint32_t kSerSpeedRecord    = 0x53504442;  // 'SPDB'
  constexpr std::uint32_t kSerWeaponSpdRec   = 0x57535044;  // 'WSPD'
  constexpr std::uint32_t kSerFovDeltaRecord = 0x464F5644;  // 'FOVD'
  constexpr std::uint32_t kSerShadowShaderRc = 0x53484457;  // 'SHDW'
  constexpr std::uint32_t kSerReflexSlowRec  = 0x52464C58;  // 'RFLX'
  constexpr std::uint32_t kSerKillMoveRec    = 0x4B4C4D56;  // 'KLMV'
  constexpr std::uint32_t kSerRecordVersion  = 1;

  struct RegisteredAmbushHandler
  {
    std::uint64_t           handle{0};
    SITDAPI::AmbushCallback callback{nullptr};
    void*                   userData{nullptr};
  };

  struct RuntimeState
  {
    Domain::OpenStealthConfig                  config{};
    Domain::OpenStealthController              controller{};
    Domain::DetectionSnapshot                  snapshot{};
    Domain::AnchorPose                         activeAnchor{};
    Engine::EnemySensor                           sensor{};
    Engine::PhantomVisualAdapter                  phantom{};
    Engine::StealthAudio                          audio{};
    Engine::BackstabDebuffController              debuffs{};
    Engine::ShadowDash                            dash{};
    Engine::DirectionalDash                       directionalDash{};
    Engine::NightBladeController                  nightBlade{};
    Domain::MistDisturbanceTracker                mistDisturbances{};
    float                                         mistSimTime_{0.0f};
    bool                                          mistSnapshotActive_{false};
    std::chrono::steady_clock::time_point         lastRealTick_{};
    bool                                          hasLastRealTick_{false};
    bool                                          reflexSlowMoActive_{false};
    bool                                          reflexUsedSymmetricTimer_{false};
    bool                                          pendingTimeScaleCleanup{false};
    bool                                          pendingKillMoveCleanup{false};
    float                                         reflexWorldScale_{0.28f};
    float                                         reflexPlayerScale_{0.75f};
    std::unique_ptr<Engine::IOpenStealthRenderer> renderer{};
    std::vector<Domain::EnemySample>              scratchSamples{};
    std::vector<Domain::Command>                  scratchCommands{};
    std::vector<Domain::TurnSlowMarkVisual>       scratchMarks{};
    std::vector<Domain::NightBladeSlashVisual>    scratchSlashes{};
    std::uint64_t                              nextSessionId{1};
    std::uint64_t                              activeSessionId{0};
    bool                                       stealthSnapshotActive{false};
    bool                                       hooksInstalled{false};
    bool                                       dataLoaded{false};
    bool                                       pendingSnapshotClear{false};
    bool                                       pendingShaderCleanup{false};
    std::uint32_t                              pendingShaderCleanupId{0};

    std::atomic<bool>          isActive{false};
    std::atomic<float>         remainingDuration{0.0f};
    std::atomic<float>         remainingCooldown{0.0f};
    std::atomic<float>         maxThreatProgress{0.0f};
    std::atomic<float>         shadowPoints{80.0f};
    std::atomic<float>         maxShadowPoints{80.0f};
    std::atomic<std::uint32_t> shadowShardCount{4u};
    std::atomic<float>         lightLevel{55.0f};
    std::atomic<float>         lightRadiusMult{1.0f};
    std::atomic<bool>          reflexActive{false};
    std::atomic<float>         reflexCooldown{0.0f};
    std::atomic<std::uint32_t> activeMistCount{0u};
    std::atomic<std::uint8_t>  detectionEyeState{0u};
    std::atomic<bool>          nightBladeActive{false};
    std::atomic<float>         nightBladeRemaining{0.0f};
    std::atomic<std::uint32_t> nightBladeKills{0u};
    std::atomic<bool>          freeShroudReady{false};
    std::atomic<bool>          ambushWindowOpen{false};
    std::atomic<std::uint32_t> trackedEnemyCount{0};

    std::mutex                           ambushMutex;
    std::uint64_t                        nextAmbushHandle{1};
    std::vector<RegisteredAmbushHandler> ambushHandlers;
  };

  // Intentionally leaked heap allocation so DLL_PROCESS_DETACH never executes cross-DLL SMF/D3D11/NiPointer destructors.
  RuntimeState* g_runtime{nullptr};

  void PublishDetectionSnapshot() noexcept
  {
    if (!g_runtime) return;
    Domain::DetectionStateView view{};
    view.stealthActive = g_runtime->stealthSnapshotActive;
    view.sessionId     = g_runtime->activeSessionId;
    view.anchor        = g_runtime->activeAnchor;

    const auto& clouds = g_runtime->controller.GetRenderFrame().darkMistClouds;
    std::uint32_t outCount = 0u;
    for (const auto& c : clouds) {
      if (outCount >= view.mistClouds.size()) break;
      view.mistClouds[outCount++] = Domain::MistSphereSnapshot{
        .x        = c.center.x,
        .y        = c.center.y,
        .z        = c.center.z,
        .radius   = c.radius,
        .isStrong = (c.tier == Domain::DarkMistTier::Strong),
      };
    }
    view.mistCount             = outCount;
    view.mistCloseVisionRadius = g_runtime->config.darkMistCloseVisionRadius;
    g_runtime->snapshot.Publish(view);
  }

  spdlog::level::level_enum ParseLogLevel(std::string_view lvl) noexcept
  {
    if (lvl == "debug") return spdlog::level::debug;
    if (lvl == "warn") return spdlog::level::warn;
    if (lvl == "error") return spdlog::level::err;
    return spdlog::level::info;
  }

  const char* BreakReasonName(Domain::BreakReason reason) noexcept
  {
    switch (reason) {
      case Domain::BreakReason::None: return "None";
      case Domain::BreakReason::ManualToggle: return "ManualToggle";
      case Domain::BreakReason::TimerExpired: return "TimerExpired";
      case Domain::BreakReason::DetectedByCone: return "DetectedByCone";
      case Domain::BreakReason::DaggerAttack: return "DaggerAttack";
      case Domain::BreakReason::NonDaggerAttack: return "NonDaggerAttack";
      case Domain::BreakReason::SpellCast: return "SpellCast";
      case Domain::BreakReason::Sprint: return "Sprint";
      case Domain::BreakReason::Activate: return "Activate";
      case Domain::BreakReason::DamageTaken: return "DamageTaken";
      case Domain::BreakReason::LifecycleReset: return "LifecycleReset";
      case Domain::BreakReason::NonDaggerEquip: return "NonDaggerEquip";
      case Domain::BreakReason::OutOfShadowPoints: return "OutOfShadowPoints";
      case Domain::BreakReason::NightBladeEntry: return "NightBladeEntry";
    }
    return "Unknown";
  }

  float ComputeLiveCameraYaw(const RE::PlayerCharacter* player) noexcept
  {
    if (auto* cam = RE::Main::WorldRootCamera()) {
      const auto& m    = cam->GetRuntimeData().worldToCam;
      const float fwdX = m[3][0];
      const float fwdY = m[3][1];
      if (std::isfinite(fwdX) && std::isfinite(fwdY) && (fwdX * fwdX + fwdY * fwdY) > 1e-6f) {
        return std::atan2(fwdX, fwdY);
      }
    }
    return player ? player->GetAngleZ() : 0.0f;
  }

  bool SetupLog()
  {
    const auto directory = SKSE::log::log_directory();
    if (!directory) {
      return false;
    }
    try {
      const auto path = *directory / "ShadowsInTheDarkness.log";
#ifdef SPDLOG_WCHAR_FILENAMES
      auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path.native(), true);
#else
      auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path.string(), true);
#endif
      auto log = std::make_shared<spdlog::logger>("ShadowsInTheDarkness", std::move(sink));
      log->set_pattern("[%Y-%m-%d %T.%e] [%l] %v");
      log->set_level(spdlog::level::info);
      log->flush_on(spdlog::level::info);
      spdlog::set_default_logger(std::move(log));
      return true;
    } catch (const spdlog::spdlog_ex&) {
      return false;
    }
  }

  void SyncMirrors() noexcept
  {
    if (!g_runtime) return;
    g_runtime->isActive.store(g_runtime->controller.IsActive(), std::memory_order_release);
    g_runtime->remainingDuration.store(g_runtime->controller.GetRemainingDuration(), std::memory_order_release);
    g_runtime->remainingCooldown.store(g_runtime->controller.GetRemainingCooldown(), std::memory_order_release);
    g_runtime->maxThreatProgress.store(g_runtime->controller.GetMaxThreatProgress(), std::memory_order_release);
    g_runtime->shadowPoints.store(g_runtime->controller.GetShadowPoints(), std::memory_order_release);
    g_runtime->maxShadowPoints.store(g_runtime->controller.GetMaxShadowPoints(), std::memory_order_release);
    g_runtime->shadowShardCount.store(g_runtime->controller.GetShadowShardCount(), std::memory_order_release);
    g_runtime->lightLevel.store(g_runtime->controller.GetSmoothedLightLevel(), std::memory_order_release);
    g_runtime->lightRadiusMult.store(g_runtime->controller.GetLightRadiusMult(), std::memory_order_release);
    g_runtime->reflexActive.store(g_runtime->controller.IsReflexActive(), std::memory_order_release);
    g_runtime->reflexCooldown.store(g_runtime->controller.GetReflexCooldownRemaining(), std::memory_order_release);
    g_runtime->activeMistCount.store(
      static_cast<std::uint32_t>(g_runtime->controller.GetActiveDarkMistCount()), std::memory_order_release);
    g_runtime->detectionEyeState.store(
      static_cast<std::uint8_t>(g_runtime->controller.GetDetectionEyeState()), std::memory_order_release);
    g_runtime->nightBladeActive.store(g_runtime->controller.IsNightBladeActive(), std::memory_order_release);
    g_runtime->nightBladeRemaining.store(g_runtime->controller.GetNightBladeRemaining(), std::memory_order_release);
    g_runtime->nightBladeKills.store(g_runtime->controller.GetNightBladeKills(), std::memory_order_release);
    g_runtime->freeShroudReady.store(g_runtime->controller.HasFreeShroud(), std::memory_order_release);
    g_runtime->ambushWindowOpen.store(g_runtime->controller.IsAmbushWindowOpen(), std::memory_order_release);
    g_runtime->trackedEnemyCount.store(
      static_cast<std::uint32_t>(g_runtime->controller.GetRenderFrame().enemies.size()),
      std::memory_order_release);
  }

  void SyncSneakEmulation(RE::PlayerCharacter* player)
  {
    if (!g_runtime) return;
    const bool wantSneak =
      g_runtime->config.countAsSneaking &&
      (g_runtime->controller.IsActive() ||
       (g_runtime->config.applySneakAttack && g_runtime->controller.IsAmbushWindowOpen()));
    Engine::SneakStateEmulation::SetActive(wantSneak, player);
  }

  void ExecuteCommands(const std::vector<Domain::Command>& commands, RE::PlayerCharacter* player)
  {
    if (!g_runtime) return;

    auto& visuals           = Engine::GetPlayerVisualController();
    bool  abortedFailedBlink = false;

    for (const auto& cmd : commands) {
      switch (cmd.type) {
        case Domain::CommandType::EnableStealth: {
          g_runtime->pendingSnapshotClear  = false;
          const auto sessionId             = g_runtime->nextSessionId++;
          g_runtime->activeSessionId       = sessionId;
          g_runtime->stealthSnapshotActive = true;
          g_runtime->activeAnchor          = Engine::DetectionOverrides::CaptureAnchorPose(player);
          PublishDetectionSnapshot();

          Engine::DetectionOverrides::SuppressNearbyDetection(
            player, g_runtime->activeAnchor, g_runtime->config.scanRadius);

          if (cmd.spawnEntryPhantom) {
            g_runtime->phantom.SpawnEntryPhantom(sessionId, player, cmd.entryPhantomDuration, g_runtime->config);
          }

          // Keep DA02ArmorShadow infinite while active so a combat Shroud that resets back to unlimited (infinity)
          // when combat ends never loses its shadow visual; RestoreVisuals and cosave cleanup always stop it on exit.
          constexpr float shaderDuration = -1.0f;
          g_runtime->audio.PlayShroudEnterSound(player, g_runtime->config);
          visuals.ApplyStealthVisuals(player, cmd.playerStealthAlpha, cmd.shadowEffectShader, shaderDuration);
          visuals.ApplySpeedBonus(player, cmd.speedBonus);
          logger::info(
            "Shroud of Shadow activated (duration={}, speed=+{:.0f}%, alpha={:.2f}, entryPhantom={})",
            cmd.isUnlimited ? std::string{"unlimited"} : std::format("{:.1f}s", cmd.durationSeconds),
            cmd.speedBonus,
            cmd.playerStealthAlpha,
            cmd.spawnEntryPhantom);
          break;
        }
        case Domain::CommandType::RevealToEnemy: {
          // Clear detection suppression BEFORE revealing so StartCombat / DoDetect immediately sees the player.
          g_runtime->pendingSnapshotClear  = false;
          g_runtime->stealthSnapshotActive = false;
          g_runtime->activeSessionId       = 0u;
          PublishDetectionSnapshot();
          Engine::DetectionReveal::RevealPlayerToEnemy(player, cmd);
          break;
        }
        case Domain::CommandType::DisableStealth: {
          if (abortedFailedBlink && cmd.breakReason == Domain::BreakReason::DaggerAttack) {
            break;
          }
          if (cmd.breakReason == Domain::BreakReason::ManualToggle) {
            Engine::GameEvents::BlockHoldUntilReleaseIfHeld();
          }
          // Keep DetectionSnapshot suppression alive across ShadowBlinkDelay/transit and active Reflex Window
          // so enemies don't spot or stagger the player and drain STB Stealth Points before arrival or resolution!
          if ((cmd.breakReason == Domain::BreakReason::DaggerAttack && g_runtime->dash.IsInPreStrikeTransit()) ||
              g_runtime->controller.IsReflexActive()) {
            g_runtime->pendingSnapshotClear = true;
          } else {
            g_runtime->pendingSnapshotClear  = false;
            g_runtime->stealthSnapshotActive = false;
            g_runtime->activeSessionId       = 0u;
            PublishDetectionSnapshot();
          }
          visuals.RestoreVisuals(player);
          visuals.RemoveSpeedBonus(player);
          logger::info("Shroud of Shadow ended (reason={})", BreakReasonName(cmd.breakReason));
          break;
        }
        case Domain::CommandType::ExecuteShadowDash: {
          g_runtime->directionalDash.Reset(player);
          if (!g_runtime->dash.Start(
                player, cmd, g_runtime->config, &g_runtime->phantom, &g_runtime->audio, &g_runtime->debuffs)) {
            if (g_runtime->controller.AbortFailedShadowBlink()) {
              abortedFailedBlink = true;
              RE::SendHUDMessage::ShowHUDMessage("Shadow Blink path blocked");
              logger::debug("ShadowBlink failed to start; refunded points and preserved Shroud state");
            }
          } else if (g_runtime->config.darkMistVolumetric && g_runtime->controller.GetActiveDarkMistCount() > 0) {
            const auto         pPos = player->GetPosition();
            const Domain::Vec3 pCenter{pPos.x, pPos.y, pPos.z + 55.0f};
            g_runtime->mistDisturbances.Add(
              Domain::MistDisturbanceEvent{
                .start           = pCenter,
                .end             = Domain::Vec3{pCenter.x, pCenter.y, pCenter.z + 20.0f},
                .radius          = 120.0f,
                .strength        = 1.20f,
                .lifetimeSeconds = 1.20f,
                .streamId        = 0u,
              },
              g_runtime->controller.GetRenderFrame().darkMistClouds);
          }
          break;
        }
        case Domain::CommandType::ExecuteDirectionalDash: {
          if (!g_runtime->dash.IsBusyWithAmbush() &&
              g_runtime->directionalDash.Start(player, cmd, g_runtime->config, &g_runtime->audio)) {
            // Only disturb Strong domes, starting ahead of the departure point so the dash trail never erases our fresh Weak puff.
            if (g_runtime->config.darkMistVolumetric && g_runtime->controller.HasActiveStrongDarkMist()) {
              const auto         pPos        = player->GetPosition();
              const float        dist        = std::max(60.0f, cmd.directionalDashDistance);
              const float        startOffset = std::min(115.0f, dist * 0.45f);
              const Domain::Vec3 startPos{
                pPos.x + cmd.directionalDashDir.x * startOffset,
                pPos.y + cmd.directionalDashDir.y * startOffset,
                pPos.z + 55.0f,
              };
              const Domain::Vec3 endPos{
                pPos.x + cmd.directionalDashDir.x * dist,
                pPos.y + cmd.directionalDashDir.y * dist,
                pPos.z + 55.0f,
              };
              g_runtime->mistDisturbances.Add(
                Domain::MistDisturbanceEvent{
                  .start           = startPos,
                  .end             = endPos,
                  .radius          = 110.0f,
                  .strength        = 1.15f,
                  .lifetimeSeconds = 1.10f,
                  .streamId        = 0u,
                },
                g_runtime->controller.GetRenderFrame().darkMistClouds);
            }
          }
          break;
        }
        case Domain::CommandType::EnterReflexWindow: {
          g_runtime->reflexSlowMoActive_       = true;
          g_runtime->reflexUsedSymmetricTimer_ = false;
          g_runtime->reflexWorldScale_         = std::clamp(cmd.reflexWorldTimeScale, 0.05f, 0.90f);
          g_runtime->reflexPlayerScale_        = std::clamp(cmd.reflexPlayerTimeScale, 0.20f, 1.50f);
          if (!g_runtime->dash.IsSlowMoActive() && !g_runtime->dash.NeedsVatsClearedForPaired()) {
            if (auto* vats = RE::VATS::GetSingleton(); vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
              vats->SetMagicTimeSlowdown(g_runtime->reflexWorldScale_, g_runtime->reflexPlayerScale_);
            }
          }
          g_runtime->audio.PlaySlowMoSound(player);
          logger::info(
            "Reflex Window started (spotter=0x{:08X}, world={:.2f}x, player={:.2f}x, dur={:.2f}s)",
            cmd.reflexSpotterFormId,
            g_runtime->reflexWorldScale_,
            g_runtime->reflexPlayerScale_,
            g_runtime->config.reflexDurationRealSec);
          break;
        }
        case Domain::CommandType::ExitReflexWindow: {
          if (g_runtime->reflexSlowMoActive_) {
            g_runtime->reflexSlowMoActive_       = false;
            const bool usedSym                   = g_runtime->reflexUsedSymmetricTimer_;
            g_runtime->reflexUsedSymmetricTimer_ = false;
            if (!g_runtime->dash.IsSlowMoActive()) {
              if (auto* vats = RE::VATS::GetSingleton(); vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
                if (vats->magicTimeSlowdown > 0.0f &&
                    std::fabs(vats->magicTimeSlowdown - g_runtime->reflexWorldScale_) < 0.05f) {
                  vats->SetMagicTimeSlowdown(0.0f, 1.0f);
                }
              }
              if (auto* timer = RE::BSTimer::GetSingleton()) {
                const float curGtm = RE::BSTimer::QGlobalTimeMultiplier();
                if (usedSym || (std::isfinite(curGtm) && std::fabs(curGtm - g_runtime->reflexWorldScale_) < 0.05f)) {
                  timer->SetGlobalTimeMultiplier(1.0f, false);
                }
              }
            }
          }
          const char* outcomeName = "None";
          switch (cmd.reflexOutcome) {
            case Domain::ReflexOutcome::Killed: outcomeName = "Killed"; break;
            case Domain::ReflexOutcome::Escaped: outcomeName = "Escaped"; break;
            case Domain::ReflexOutcome::LocalDuel: outcomeName = "LocalDuel"; break;
            case Domain::ReflexOutcome::Timeout: outcomeName = "Timeout"; break;
            case Domain::ReflexOutcome::Canceled: outcomeName = "Canceled"; break;
            case Domain::ReflexOutcome::None:
            default: break;
          }
          logger::info(
            "Reflex Window ended (spotter=0x{:08X}, canceled={}, outcome={})",
            cmd.reflexSpotterFormId,
            cmd.reflexCanceled,
            outcomeName);
          break;
        }
        case Domain::CommandType::ActivateNightBlade: {
          (void)g_runtime->nightBlade.Start(player, cmd, g_runtime->config, &g_runtime->audio);
          break;
        }
        case Domain::CommandType::EndNightBlade: {
          g_runtime->nightBlade.End(player);
          break;
        }
        case Domain::CommandType::SpawnDarkMist: {
          g_runtime->audio.PlayDarkMistSound(
            RE::NiPoint3{cmd.mistPosition.x, cmd.mistPosition.y, cmd.mistPosition.z}, g_runtime->config);
          if (cmd.mistFromManualCast) {
            Engine::GameEvents::BlockHoldUntilReleaseIfHeld();
          }
          Engine::DetectionOverrides::BreakMistLOS(
            player,
            cmd.mistPosition,
            cmd.mistRadius,
            g_runtime->config.scanRadius,
            g_runtime->config.darkMistCloseVisionRadius);

          if (cmd.mistTier == Domain::DarkMistTier::Strong && g_runtime->config.darkMistStrongBurstStagger) {
            if (auto* processLists = RE::ProcessLists::GetSingleton()) {
              for (const auto& actorHandle : processLists->highActorHandles) {
                auto  actorPtr = actorHandle.get();
                auto* actor    = actorPtr.get();
                if (!actor || actor->IsPlayerRef() || actor->IsDead() || actor->IsDisabled()) continue;
                if (!actor->IsInCombat() && !actor->IsHostileToActor(player)) continue;
                const auto         aPos = actor->GetPosition();
                const Domain::Vec3 aFoot{aPos.x, aPos.y, aPos.z};
                const Domain::Vec3 aHead{aPos.x, aPos.y, aPos.z + 110.0f};
                if (Domain::IsPointInSphere(aFoot, cmd.mistPosition, cmd.mistRadius) ||
                    Domain::IsPointInSphere(aHead, cmd.mistPosition, cmd.mistRadius)) {
                  g_runtime->debuffs.QueueMistBurstStagger(
                    player,
                    actor,
                    g_runtime->config.darkMistStrongBurstStaggerMag,
                    g_runtime->config.ambushStaggerBypassImmunity);
                }
              }
            }
          }

          PublishDetectionSnapshot();

          const char* tierLabel = (cmd.mistTier == Domain::DarkMistTier::Strong) ? "Strong" : "Weak";
          logger::info(
            "Dark Mist ({}) spawned at ({:.0f},{:.0f},{:.0f}), radius={:.0f}, manual={}",
            tierLabel,
            cmd.mistPosition.x,
            cmd.mistPosition.y,
            cmd.mistPosition.z,
            cmd.mistRadius,
            cmd.mistFromManualCast);
          break;
        }
      }
    }

    SyncMirrors();
    SyncSneakEmulation(player);
  }

  void ResetSession(RE::PlayerCharacter* player, const char* reason)
  {
    if (!g_runtime) return;
    std::vector<Domain::Command> cmds;
    g_runtime->controller.Reset(cmds);
    g_runtime->pendingSnapshotClear  = false;
    g_runtime->stealthSnapshotActive = false;
    g_runtime->activeSessionId       = 0u;
    g_runtime->snapshot.Clear();
    Engine::SneakStateEmulation::Reset();
    g_runtime->sensor.Reset();
    Engine::GameEvents::ResetHotkeyState();
    g_runtime->phantom.Reset();
    g_runtime->debuffs.Reset();
    g_runtime->dash.Reset(player, &g_runtime->audio);
    g_runtime->directionalDash.Reset(player);
    g_runtime->nightBlade.Reset(player);
    g_runtime->mistDisturbances.Reset();
    g_runtime->mistSnapshotActive_ = false;
    Engine::VolumetricMistPass::GetSingleton().ClearSnapshot();
    if (g_runtime->reflexSlowMoActive_) {
      g_runtime->reflexSlowMoActive_       = false;
      g_runtime->reflexUsedSymmetricTimer_ = false;
      if (auto* vats = RE::VATS::GetSingleton(); vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
        if (vats->magicTimeSlowdown > 0.0f &&
            std::fabs(vats->magicTimeSlowdown - g_runtime->reflexWorldScale_) < 0.05f) {
          vats->SetMagicTimeSlowdown(0.0f, 1.0f);
        }
      }
    }
    if (auto* timer = RE::BSTimer::GetSingleton()) {
      const float gt = RE::BSTimer::QGlobalTimeMultiplier();
      if (std::isfinite(gt) && gt > 0.0f && gt < 0.99f && !g_runtime->dash.IsSlowMoActive()) {
        timer->SetGlobalTimeMultiplier(1.0f, true);
      }
    }
    g_runtime->hasLastRealTick_ = false;
    g_runtime->lastRealTick_    = {};
    if (g_runtime->renderer) {
      g_runtime->renderer->Reset();
    }
    Engine::GetPlayerVisualController().Reset(player);
    SyncMirrors();
    logger::debug("Shroud of Shadow reset (reason={})", reason ? reason : "Unknown");
  }

  void OnFrameTick(RE::PlayerCharacter* player, float dt)
  {
    if (!g_runtime || !g_runtime->dataLoaded || !player) {
      return;
    }

    Engine::GameEvents::EnsurePlayerAnimSinkAttached(player);

    if (dt <= 0.0f) {
      g_runtime->hasLastRealTick_ = false;
      return;
    }

    const auto nowReal = std::chrono::steady_clock::now();
    float      realDt  = dt;
    if (g_runtime->hasLastRealTick_) {
      realDt = std::clamp(std::chrono::duration<float>(nowReal - g_runtime->lastRealTick_).count(), 0.0f, 0.25f);
    }
    g_runtime->lastRealTick_    = nowReal;
    g_runtime->hasLastRealTick_ = true;

    const bool allowGhostWarmup = g_runtime->config.enableEntryPhantom || g_runtime->config.enableDashGhosts;
    g_runtime->phantom.Tick(dt, player, allowGhostWarmup);
    Engine::ShadowBlinkTickEvent blinkEvent = Engine::ShadowBlinkTickEvent::None;
    g_runtime->dash.Tick(
      player,
      dt,
      realDt,
      g_runtime->config,
      &g_runtime->phantom,
      &g_runtime->audio,
      &g_runtime->debuffs,
      g_runtime->controller.IsAmbushWindowOpen(),
      &blinkEvent);
    if (blinkEvent == Engine::ShadowBlinkTickEvent::Arrived) {
      g_runtime->controller.MarkShadowBlinkArrived();
      if (g_runtime->config.darkMistVolumetric && g_runtime->controller.GetActiveDarkMistCount() > 0) {
        const auto         arrPos = player->GetPosition();
        const Domain::Vec3 arrCenter{arrPos.x, arrPos.y, arrPos.z + 55.0f};
        g_runtime->mistDisturbances.Add(
          Domain::MistDisturbanceEvent{
            .start           = arrCenter,
            .end             = Domain::Vec3{arrCenter.x, arrCenter.y, arrCenter.z + 20.0f},
            .radius          = 130.0f,
            .strength        = 1.25f,
            .lifetimeSeconds = 1.25f,
            .streamId        = 0u,
          },
          g_runtime->controller.GetRenderFrame().darkMistClouds);
      }
    } else if (
      blinkEvent == Engine::ShadowBlinkTickEvent::AbortedPathBlocked ||
      blinkEvent == Engine::ShadowBlinkTickEvent::AbortedTargetLost) {
      if (g_runtime->controller.RefundLateAbortedShadowBlink()) {
        SyncMirrors();
        const bool blocked = (blinkEvent == Engine::ShadowBlinkTickEvent::AbortedPathBlocked);
        RE::SendHUDMessage::ShowHUDMessage(blocked ? "Shadow Blink path blocked" : "Shadow Blink cancelled");
        logger::debug("ShadowBlink late abort ({}); refunded Shadow Points", blocked ? "path blocked" : "target lost");
      }
    }
    g_runtime->directionalDash.Tick(player, realDt, g_runtime->config, g_runtime->controller.IsActive());
    g_runtime->nightBlade.Tick(player, dt, g_runtime->config, &g_runtime->debuffs, g_runtime->controller);
    if (g_runtime->reflexSlowMoActive_ && !g_runtime->dash.IsSlowMoActive()) {
      if (g_runtime->dash.NeedsVatsClearedForPaired()) {
        if (auto* vats = RE::VATS::GetSingleton(); vats && vats->mode == RE::VATS::VATS_MODE::kNone &&
            vats->magicTimeSlowdown > 0.0f) {
          vats->SetMagicTimeSlowdown(0.0f, 1.0f);
        }
        if (auto* timer = RE::BSTimer::GetSingleton()) {
          timer->SetGlobalTimeMultiplier(g_runtime->reflexWorldScale_, false);
        }
        g_runtime->reflexUsedSymmetricTimer_ = true;
      } else if (auto* vats = RE::VATS::GetSingleton(); vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
        if (g_runtime->reflexUsedSymmetricTimer_) {
          if (auto* timer = RE::BSTimer::GetSingleton()) {
            timer->SetGlobalTimeMultiplier(1.0f, false);
          }
          g_runtime->reflexUsedSymmetricTimer_ = false;
        }
        vats->SetMagicTimeSlowdown(g_runtime->reflexWorldScale_, g_runtime->reflexPlayerScale_);
      }
    }
    g_runtime->debuffs.Tick(player, dt, g_runtime->dash.IsHitstopActive(), g_runtime->config);
    if (g_runtime->pendingSnapshotClear && !g_runtime->controller.IsActive() &&
        !g_runtime->controller.IsReflexActive() && !g_runtime->dash.IsInPreStrikeTransit()) {
      g_runtime->pendingSnapshotClear  = false;
      g_runtime->stealthSnapshotActive = false;
      g_runtime->activeSessionId       = 0u;
      PublishDetectionSnapshot();
    }
    g_runtime->audio.UpdateDucking(
      dt,
      g_runtime->config,
      g_runtime->controller.IsActive(),
      g_runtime->dash.IsInPreStrikeTransit() || g_runtime->dash.IsPairedOrPendingStrike(),
      g_runtime->dash.IsPairedOrPendingStrike());

    const auto  pos       = player->GetPosition();
    const auto* avOwner   = player->AsActorValueOwner();
    const auto* state     = player->AsActorState();
    const float sneakVal   = avOwner ? avOwner->GetActorValue(RE::ActorValue::kSneak) : 15.0f;
    const bool  sprinting  = state ? state->IsSprinting() : false;
    float       lightLevel = -1.0f;
    if (const auto* high = player->GetHighProcess()) {
      if (std::isfinite(high->lightLevel) && high->lightLevel >= 0.0f) {
        lightLevel = high->lightLevel;
      }
    }

    const auto weaponProfile = Engine::GameEvents::GetEquippedStealthProfile(player, &g_runtime->config);
    const bool hasValidAmbushWeapon =
      g_runtime->config.requireDagger
        ? (weaponProfile != Domain::StealthWeaponProfile::None)
        : true;
    Domain::CrosshairTargetSample liveCrosshair{};
    Domain::WorldDetectionSample  worldDetection{};
    if (g_runtime->controller.IsActive() || g_runtime->controller.IsReflexActive()) {
      Engine::DetectionOverrides::SuppressNearbyDetection(
        player, g_runtime->activeAnchor, g_runtime->config.scanRadius);
    }
    if (g_runtime->controller.IsActive()) {
      const float maxDrop =
        g_runtime->config.enableHighGroundVision ? g_runtime->config.highGroundMaxDrop : 0.0f;
      g_runtime->sensor.Scan(player, dt, g_runtime->config.scanRadius, g_runtime->scratchSamples, maxDrop);
    } else {
      g_runtime->scratchSamples.clear();
      worldDetection = g_runtime->sensor.SampleWorldDetection(
        player,
        dt,
        g_runtime->config.scanRadius,
        g_runtime->controller.GetRenderFrame().darkMistClouds,
        g_runtime->config);
    }

    const bool isSwordProfile =
      (weaponProfile == Domain::StealthWeaponProfile::Sword && g_runtime->config.enableSwordNightBlade);
    const bool allowFocusQuery =
      g_runtime->controller.IsActive() ||
      (isSwordProfile ? g_runtime->config.nightBladeAllowOutOfShroud : g_runtime->config.shadowBlinkAllowOutOfShroud);
    const bool focusFeatureEnabled =
      isSwordProfile ? g_runtime->config.enableSwordNightBlade : g_runtime->config.enableShadowDash;
    if (allowFocusQuery && hasValidAmbushWeapon && focusFeatureEnabled &&
        (g_runtime->config.enableAmbushMark || g_runtime->config.enableAutoFocus || g_runtime->config.shadowDashOnHoldHotkey)) {
      const float queryMaxDist = isSwordProfile
                                   ? Domain::ComputeNightBladeStepRangeUnits(g_runtime->config)
                                   : Domain::ComputeMaxCrosshairQueryDistance(g_runtime->config, sneakVal);
      liveCrosshair = Engine::EnemySensor::QueryCrosshairTarget(
        player, queryMaxDist, g_runtime->config.shadowBlinkAllowPartialCover);
    }

    Domain::FrameInput input{};
    input.deltaSeconds         = dt;
    input.realDeltaSeconds     = realDt;
    input.playerPosition       = Domain::Vec3{pos.x, pos.y, pos.z};
    input.playerYawRad         = player->GetAngleZ();
    input.playerSneak          = sneakVal;
    input.playerLightLevel     = lightLevel;
    input.isPlayerSprinting    = sprinting;
    input.isPlayerInCombat     = player->IsInCombat();
    input.isHotkeyHeldForDash  = Engine::GameEvents::IsHotkeyHeldForDash() &&
                                 !g_runtime->dash.IsBusyWithAmbush() &&
                                 !g_runtime->nightBlade.IsStepping() &&
                                 !g_runtime->directionalDash.IsActive();
    input.hasValidAmbushWeapon = hasValidAmbushWeapon;
    input.weaponProfile        = weaponProfile;
    if (g_runtime->controller.IsReflexActive()) {
      auto* spotter = RE::TESForm::LookupByID<RE::Actor>(g_runtime->controller.GetReflexSpotterFormId());
      input.isReflexSpotterAlive     = (spotter != nullptr && !spotter->IsDead());
      input.isReflexSpotterStaggered = (spotter != nullptr && spotter->IsStaggering());
      input.isExecutingReflexStrike  = g_runtime->dash.IsBusyWithAmbush() &&
                                       (g_runtime->dash.TargetFormId() == g_runtime->controller.GetReflexSpotterFormId());
      if (spotter) {
        const auto sPos                = spotter->GetPosition();
        input.hasReflexSpotterPosition = true;
        input.reflexSpotterPosition    = Domain::Vec3{sPos.x, sPos.y, sPos.z};
      }
    }
    input.hasCrosshairTarget   = liveCrosshair.isValidTarget;
    input.crosshairTarget      = liveCrosshair;
    input.worldDetection       = worldDetection;
    input.enemies              = g_runtime->scratchSamples;

    g_runtime->scratchCommands.clear();
    g_runtime->controller.Tick(input, g_runtime->scratchCommands);
    if (!g_runtime->scratchCommands.empty()) {
      ExecuteCommands(g_runtime->scratchCommands, player);
    } else {
      SyncMirrors();
      SyncSneakEmulation(player);
    }

    // One-shot soft ready click when passive Auto-Focus hits 100% (works both in and outside Shroud).
    if (g_runtime->controller.GetRenderFrame().ambushMarker.focusJustReady) {
      g_runtime->audio.PlayFocusReadySound(g_runtime->config);
    }

    // One-shot HUD feedback when a manual hold-X Dark Mist attempt is blocked by cooldown or points.
    const auto mistReject = g_runtime->controller.GetRenderFrame().darkMistCastRejectReason;
    if (mistReject == Domain::DarkMistCastRejectReason::OnCooldown) {
      const auto msg = std::format(
        "Dark Mist on cooldown ({:.1f}s)",
        g_runtime->controller.GetDarkMistCastCooldownRemaining());
      RE::SendHUDMessage::ShowHUDMessage(msg.c_str());
    } else if (mistReject == Domain::DarkMistCastRejectReason::InsufficientShadowPoints) {
      RE::SendHUDMessage::ShowHUDMessage("Not enough Shadow Points");
    }

    // Draw dagger smoothly while holding X in legacy mode (Auto-Focus draws only on X trigger inside ShadowDash::Start).
    if (!g_runtime->config.enableAutoFocus &&
        (g_runtime->controller.IsActive() || g_runtime->config.shadowBlinkAllowOutOfShroud) &&
        g_runtime->controller.GetRenderFrame().ambushMarker.chargeProgress > 0.01f) {
      if (state && !state->IsWeaponDrawn()) {
        player->DrawWeaponMagicHands(true);
      }
    }

    if (g_runtime->config.enableMarkVisual) {
      g_runtime->debuffs.FillRenderMarks(g_runtime->scratchMarks);
    } else {
      g_runtime->scratchMarks.clear();
    }
    g_runtime->controller.SetMarkedEnemies(g_runtime->scratchMarks);
    g_runtime->nightBlade.FillSlashVisuals(g_runtime->scratchSlashes);
    g_runtime->controller.SetNightBladeSlashes(g_runtime->scratchSlashes);

    g_runtime->mistSimTime_ += dt;
    g_runtime->mistDisturbances.Tick(dt);
    const auto& mistClouds = g_runtime->controller.GetRenderFrame().darkMistClouds;
    if (!mistClouds.empty()) {
      PublishDetectionSnapshot();
    } else if (g_runtime->mistSnapshotActive_) {
      PublishDetectionSnapshot();
    }

    if (g_runtime->controller.HasActiveStrongDarkMist() && g_runtime->config.darkMistStrongTurnSpeedMult < 0.999f) {
      std::array<std::uint32_t, 16> slowedIds{};
      std::size_t                   slowedCount = 0u;
      if (auto* processLists = RE::ProcessLists::GetSingleton()) {
        for (const auto& actorHandle : processLists->highActorHandles) {
          if (slowedCount >= slowedIds.size()) break;
          auto  actorPtr = actorHandle.get();
          auto* actor    = actorPtr.get();
          if (!actor || actor->IsPlayerRef() || actor->IsDead() || actor->IsDisabled()) continue;
          const auto         aPos = actor->GetPosition();
          const Domain::Vec3 aFoot{aPos.x, aPos.y, aPos.z};
          const Domain::Vec3 aHead{aPos.x, aPos.y, aPos.z + 110.0f};
          for (const auto& mc : mistClouds) {
            if (mc.tier != Domain::DarkMistTier::Strong) continue;
            if (Domain::IsPointInSphere(aFoot, mc.center, mc.radius) ||
                Domain::IsPointInSphere(aHead, mc.center, mc.radius)) {
              slowedIds[slowedCount++] = actor->GetFormID();
              break;
            }
          }
        }
      }
      g_runtime->debuffs.SetMistSlowedActors(
        std::span<const std::uint32_t>(slowedIds.data(), slowedCount),
        g_runtime->config.darkMistStrongTurnSpeedMult);
    } else {
      g_runtime->debuffs.SetMistSlowedActors({}, 1.0f);
    }

    if (g_runtime->config.darkMistVolumetric && !mistClouds.empty()) {
      const auto mistBuf = Domain::BuildGpuMistBuffer(mistClouds, g_runtime->config, g_runtime->mistSimTime_);
      const auto distBuf = g_runtime->mistDisturbances.BuildGpuBuffer();
      Engine::VolumetricMistPass::GetSingleton().PublishSnapshot(mistBuf, distBuf);
      g_runtime->mistSnapshotActive_ = true;
    } else if (g_runtime->mistSnapshotActive_) {
      Engine::VolumetricMistPass::GetSingleton().ClearSnapshot();
      g_runtime->mistSnapshotActive_ = false;
    }

    if (g_runtime->renderer) {
      g_runtime->renderer->UpdateFrame(g_runtime->controller.GetRenderFrame(), g_runtime->config, player, dt, realDt);
    }
  }

  class SITDPluginAPI final : public SITDAPI::IVSITD_1
  {
  public:
    static SITDPluginAPI& GetSingleton()
    {
      static SITDPluginAPI instance;
      return instance;
    }

    SITDAPI::ActivateResult RequestStartOpenStealth(const SITDAPI::OpenStealthOptions* options) override
    {
      if (!g_runtime || !g_runtime->dataLoaded || !g_runtime->hooksInstalled) {
        return SITDAPI::ActivateResult::NotReady;
      }
      if (g_runtime->isActive.load(std::memory_order_acquire)) {
        // IVSITD_1 ActivateResult is ABI-frozen (no AlreadyActive enumerator in V1); treat as idempotent no-op.
        return SITDAPI::ActivateResult::Accepted;
      }

      const SITDAPI::OpenStealthOptions opts = options ? *options : SITDAPI::OpenStealthOptions{};
      if (!opts.ignoreCooldown && g_runtime->remainingCooldown.load(std::memory_order_acquire) > 0.0f) {
        return SITDAPI::ActivateResult::OnCooldown;
      }

      auto* tasks = SKSE::GetTaskInterface();
      if (!tasks) {
        return SITDAPI::ActivateResult::NotReady;
      }

      tasks->AddTask([opts]() {
        if (!g_runtime || !g_runtime->dataLoaded) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead()) return;

        Domain::StartRequest req{};
        req.useDefaultDuration   = opts.useDefaultDuration;
        req.durationSeconds      = opts.durationSeconds;
        req.ignoreCooldown       = opts.ignoreCooldown;
        req.isInCombat           = player->IsInCombat();
        req.ignoreDetectionCheck = true;

        std::vector<Domain::Command> cmds;
        const auto                   res = g_runtime->controller.TryStart(req, cmds);
        if (res == Domain::StartResult::Accepted) {
          ExecuteCommands(cmds, player);
        } else if (res == Domain::StartResult::InsufficientShadowPoints) {
          SyncMirrors();
          logger::debug("API StartOpenStealth rejected: insufficient Shadow Points");
        }
      });

      return SITDAPI::ActivateResult::Accepted;
    }

    void RequestStopOpenStealth() override
    {
      if (!g_runtime) return;
      if (auto* tasks = SKSE::GetTaskInterface()) {
        tasks->AddTask([]() {
          if (!g_runtime) return;
          std::vector<Domain::Command> cmds;
          g_runtime->controller.Stop(Domain::BreakReason::ManualToggle, cmds);
          if (!cmds.empty()) {
            ExecuteCommands(cmds, RE::PlayerCharacter::GetSingleton());
          }
        });
      }
    }

    bool IsOpenStealthActive() const override
    {
      return g_runtime && g_runtime->isActive.load(std::memory_order_acquire);
    }

    float GetRemainingDuration() const override
    {
      return g_runtime ? g_runtime->remainingDuration.load(std::memory_order_acquire) : 0.0f;
    }

    float GetRemainingCooldown() const override
    {
      return g_runtime ? g_runtime->remainingCooldown.load(std::memory_order_acquire) : 0.0f;
    }

    float GetMaxThreatProgress() const override
    {
      return g_runtime ? g_runtime->maxThreatProgress.load(std::memory_order_acquire) : 0.0f;
    }

    std::uint64_t RegisterAmbushCallback(SITDAPI::AmbushCallback callback, void* userData) override
    {
      if (!g_runtime || !callback) {
        return 0;
      }
      std::scoped_lock lock(g_runtime->ambushMutex);
      const auto       handle = g_runtime->nextAmbushHandle++;
      g_runtime->ambushHandlers.push_back(RegisteredAmbushHandler{handle, callback, userData});
      return handle;
    }

    void UnregisterAmbushCallback(std::uint64_t handle) override
    {
      if (!g_runtime || handle == 0) return;
      std::scoped_lock lock(g_runtime->ambushMutex);
      auto&            vec = g_runtime->ambushHandlers;
      std::erase_if(vec, [handle](const RegisteredAmbushHandler& h) { return h.handle == handle; });
    }
  };

  // --- Papyrus Native Bindings (ShadowsInTheDarkness.psc) ---
  bool Papyrus_StartOpenStealth(RE::StaticFunctionTag*, float afDuration, bool abIgnoreCooldown)
  {
    SITDAPI::OpenStealthOptions opts{};
    opts.useDefaultDuration = (afDuration < 0.0f);
    opts.durationSeconds    = (afDuration >= 0.0f) ? afDuration : 0.0f;
    opts.ignoreCooldown     = abIgnoreCooldown;
    opts.source             = SITDAPI::TriggerSource::Papyrus;
    return SITDPluginAPI::GetSingleton().RequestStartOpenStealth(&opts) == SITDAPI::ActivateResult::Accepted;
  }

  void Papyrus_StopOpenStealth(RE::StaticFunctionTag*)
  {
    SITDPluginAPI::GetSingleton().RequestStopOpenStealth();
  }

  bool Papyrus_ToggleOpenStealth(RE::StaticFunctionTag*)
  {
    auto& api = SITDPluginAPI::GetSingleton();
    if (api.IsOpenStealthActive()) {
      api.RequestStopOpenStealth();
      return true;
    }
    SITDAPI::OpenStealthOptions opts{};
    opts.useDefaultDuration = true;
    opts.ignoreCooldown     = false;
    opts.source             = SITDAPI::TriggerSource::Papyrus;
    return api.RequestStartOpenStealth(&opts) == SITDAPI::ActivateResult::Accepted;
  }

  bool Papyrus_IsOpenStealthActive(RE::StaticFunctionTag*)
  {
    return SITDPluginAPI::GetSingleton().IsOpenStealthActive();
  }

  float Papyrus_GetRemainingDuration(RE::StaticFunctionTag*)
  {
    return SITDPluginAPI::GetSingleton().GetRemainingDuration();
  }

  float Papyrus_GetRemainingCooldown(RE::StaticFunctionTag*)
  {
    return SITDPluginAPI::GetSingleton().GetRemainingCooldown();
  }

  float Papyrus_GetMaxThreatProgress(RE::StaticFunctionTag*)
  {
    return SITDPluginAPI::GetSingleton().GetMaxThreatProgress();
  }

  bool Papyrus_IsAmbushWindowOpen(RE::StaticFunctionTag*)
  {
    return g_runtime && g_runtime->ambushWindowOpen.load(std::memory_order_acquire);
  }

  bool RegisterPapyrusFunctions(RE::BSScript::IVirtualMachine* vm)
  {
    if (!vm) return false;
    vm->RegisterFunction("StartOpenStealth", "ShadowsInTheDarkness", Papyrus_StartOpenStealth);
    vm->RegisterFunction("StopOpenStealth", "ShadowsInTheDarkness", Papyrus_StopOpenStealth);
    vm->RegisterFunction("ToggleOpenStealth", "ShadowsInTheDarkness", Papyrus_ToggleOpenStealth);
    vm->RegisterFunction("IsOpenStealthActive", "ShadowsInTheDarkness", Papyrus_IsOpenStealthActive);
    vm->RegisterFunction("GetRemainingDuration", "ShadowsInTheDarkness", Papyrus_GetRemainingDuration);
    vm->RegisterFunction("GetRemainingCooldown", "ShadowsInTheDarkness", Papyrus_GetRemainingCooldown);
    vm->RegisterFunction("GetMaxThreatProgress", "ShadowsInTheDarkness", Papyrus_GetMaxThreatProgress);
    vm->RegisterFunction("IsAmbushWindowOpen", "ShadowsInTheDarkness", Papyrus_IsAmbushWindowOpen);
    logger::info("Registered 8 Papyrus native functions on script 'ShadowsInTheDarkness'");
    return true;
  }

  void OnSave(SKSE::SerializationInterface* a_intfc)
  {
    if (!a_intfc) return;
    // Never mutate live game objects inside OnSave (.ess is already serialized before SKSE cosave runs).
    // Record any active temporary modifiers so OnLoad/kPostLoadGame cleanly reverses them on reload.
    const auto& visuals     = Engine::GetPlayerVisualController();
    const float activeSpeed = visuals.AppliedSpeedBonus();
    if (activeSpeed > 0.0f && a_intfc->OpenRecord(kSerSpeedRecord, kSerRecordVersion)) {
      a_intfc->WriteRecordData(activeSpeed);
    }
    if (g_runtime) {
      const float weapSpdDelta =
        g_runtime->dash.AppliedWeaponSpeedDelta() + g_runtime->nightBlade.AppliedWeaponSpeedDelta();
      if (std::fabs(weapSpdDelta) > 1e-4f && a_intfc->OpenRecord(kSerWeaponSpdRec, kSerRecordVersion)) {
        a_intfc->WriteRecordData(weapSpdDelta);
      }
      const float fovDelta =
        g_runtime->dash.AppliedFovOffset() + g_runtime->directionalDash.AppliedFovOffset() +
        g_runtime->nightBlade.AppliedFovOffset();
      if (std::fabs(fovDelta) > 1e-4f && a_intfc->OpenRecord(kSerFovDeltaRecord, kSerRecordVersion)) {
        a_intfc->WriteRecordData(fovDelta);
      }
    }
    if (visuals.HasAppliedShadowShader() && a_intfc->OpenRecord(kSerShadowShaderRc, kSerRecordVersion)) {
      const std::uint32_t shaderId = visuals.TrackedShadowShaderId();
      a_intfc->WriteRecordData(shaderId);
    }
    if (g_runtime && (g_runtime->reflexSlowMoActive_ || g_runtime->dash.IsSlowMoActive()) &&
        a_intfc->OpenRecord(kSerReflexSlowRec, kSerRecordVersion)) {
      const std::uint8_t flag = 1u;
      a_intfc->WriteRecordData(flag);
    }
    if (g_runtime && g_runtime->dash.OwnsPlayerKillMove() &&
        a_intfc->OpenRecord(kSerKillMoveRec, kSerRecordVersion)) {
      const std::uint8_t flag = 1u;
      a_intfc->WriteRecordData(flag);
    }
  }

  void OnLoad(SKSE::SerializationInterface* a_intfc)
  {
    if (!a_intfc) return;
    auto*         player = RE::PlayerCharacter::GetSingleton();
    std::uint32_t type{};
    std::uint32_t version{};
    std::uint32_t length{};
    while (a_intfc->GetNextRecordInfo(type, version, length)) {
      if (version != kSerRecordVersion) {
        continue;
      }
      if (type == kSerSpeedRecord && length == sizeof(float)) {
        float leakedSpeed = 0.0f;
        if (a_intfc->ReadRecordData(leakedSpeed) && leakedSpeed > 0.0f) {
          Engine::GetPlayerVisualController().CleanupLeakedSpeedBonus(player, leakedSpeed);
        }
      } else if (type == kSerWeaponSpdRec && length == sizeof(float)) {
        float leakedWeapSpd = 0.0f;
        if (a_intfc->ReadRecordData(leakedWeapSpd)) {
          Engine::ShadowDash::CleanupLeakedWeaponSpeed(player, leakedWeapSpd);
        }
      } else if (type == kSerFovDeltaRecord && length == sizeof(float)) {
        float leakedFov = 0.0f;
        if (a_intfc->ReadRecordData(leakedFov)) {
          Engine::ShadowDash::CleanupLeakedFovOffset(leakedFov);
        }
      } else if (type == kSerShadowShaderRc && length == sizeof(std::uint32_t)) {
        std::uint32_t savedShaderId = 0u;
        if (a_intfc->ReadRecordData(savedShaderId)) {
          if (g_runtime) {
            g_runtime->pendingShaderCleanup   = true;
            g_runtime->pendingShaderCleanupId = savedShaderId;
          }
          Engine::PlayerVisualController::CleanupLeakedShadowShader(player, savedShaderId);
        }
      } else if (type == kSerReflexSlowRec && length == sizeof(std::uint8_t)) {
        std::uint8_t flag = 0u;
        if (a_intfc->ReadRecordData(flag) && flag != 0u && g_runtime) {
          g_runtime->pendingTimeScaleCleanup = true;
        }
      } else if (type == kSerKillMoveRec && length == sizeof(std::uint8_t)) {
        std::uint8_t flag = 0u;
        if (a_intfc->ReadRecordData(flag) && flag != 0u && g_runtime) {
          g_runtime->pendingKillMoveCleanup = true;
        }
      }
    }
  }

  void OnRevert(SKSE::SerializationInterface*)
  {
    Engine::GameEvents::ResetAnimSinkTracking();
    ResetSession(nullptr, "Revert");
  }

  void OnSKSEMessage(SKSE::MessagingInterface::Message* message)
  {
    if (!message || !g_runtime) return;

    switch (message->type) {
      case SKSE::MessagingInterface::kPostLoad: {
        if (g_runtime->config.enableEntryPhantom || g_runtime->config.enableDashGhosts) {
          g_runtime->phantom.AcquireAPI();
        }
        break;
      }
      case SKSE::MessagingInterface::kDataLoaded: {
        Engine::StealthForms::Initialize();
        g_runtime->audio.Initialize();
        if (g_runtime->config.enableEntryPhantom || g_runtime->config.enableDashGhosts) {
          g_runtime->phantom.AcquireAPI();
        }
        if (!g_runtime->hooksInstalled) {
          const bool detOk   = Engine::DetectionOverrides::Install(&g_runtime->snapshot);
          const bool visOk   = Engine::PlayerVisualController::InstallHooks();
          const bool frameOk = Engine::InstallFrameHook(
            OnFrameTick,
            []() { ResetSession(RE::PlayerCharacter::GetSingleton(), "MainMenu"); });
          (void)Engine::ShadowDash::InstallHooks();
          (void)Engine::BackstabDebuffController::InstallHooks();
          (void)Engine::SneakStateEmulation::InstallHooks();
          const bool ambOk    = Engine::AmbushSystem::Install(Engine::AmbushSystemHooks{
              .config            = &g_runtime->config,
              .detectionSnapshot = &g_runtime->snapshot,
              .isAmbushWindowOpen = []() -> bool {
                return g_runtime && g_runtime->controller.IsAmbushWindowOpen();
              },
              .isSuppressingMidDashHit = []() -> bool {
                return g_runtime && g_runtime->dash.IsSuppressingMidDashHit();
              },
              .isNightBladeCleaveHit = []() -> bool {
                return g_runtime && g_runtime->nightBlade.IsInCleaveHit();
              },
              .onNightBladePhysicalHit = [](RE::Actor* hitTarget, bool targetWasMarked) {
                if (!g_runtime || !hitTarget || !g_runtime->nightBlade.IsActive()) return;
                g_runtime->nightBlade.RecordPhysicalHit(hitTarget->GetFormID());
                g_runtime->nightBlade.ApplyHitEffects(
                  RE::PlayerCharacter::GetSingleton(),
                  hitTarget,
                  targetWasMarked,
                  g_runtime->config,
                  &g_runtime->debuffs,
                  g_runtime->controller);
                SyncMirrors();
              },
              .tryConsumeAmbushHit = []() -> bool {
                if (!g_runtime) return false;
                std::vector<Domain::Command> cmds;
                const bool                   consumed          = g_runtime->controller.TryConsumeAmbushHit(cmds);
                const std::uint64_t          expectedSessionId = g_runtime->activeSessionId;
                SyncMirrors();
                if (!cmds.empty()) {
                  if (auto* tasks = SKSE::GetTaskInterface()) {
                    tasks->AddTask([cmds = std::move(cmds), expectedSessionId]() {
                      if (!g_runtime || g_runtime->controller.IsActive() ||
                          g_runtime->activeSessionId != expectedSessionId) {
                        return;
                      }
                      ExecuteCommands(cmds, RE::PlayerCharacter::GetSingleton());
                    });
                  } else {
                    ExecuteCommands(cmds, RE::PlayerCharacter::GetSingleton());
                  }
                }
                return consumed;
              },
              .tryConsumeStrongMistAmbush = [](std::uint32_t targetId, const Domain::Vec3& pPos, const Domain::Vec3& tPos) -> bool {
                if (!g_runtime) return false;
                const bool ok = g_runtime->controller.TryConsumeStrongMistAmbush(targetId, pPos, tPos);
                if (ok) {
                  logger::debug("Strong Dark Mist Ambush triggered on target 0x{:08X}", targetId);
                }
                return ok;
              },
              .invokeCallbacks = [](SITDAPI::AmbushContext& ctx) {
                if (!g_runtime) return;
                std::vector<RegisteredAmbushHandler> snapshotHandlers;
                {
                  std::scoped_lock lock(g_runtime->ambushMutex);
                  snapshotHandlers = g_runtime->ambushHandlers;
                }
                for (const auto& entry : snapshotHandlers) {
                  if (entry.callback) {
                    entry.callback(&ctx, entry.userData);
                  }
                }
              },
              .isBehindDashTarget = [](const RE::Actor* target) -> bool {
                return g_runtime && g_runtime->dash.IsBehindDashTarget(target);
              },
              .onAmbushImpact = [](RE::PlayerCharacter* impactPlayer, RE::Actor* impactTarget, bool isBackstab) {
                if (!g_runtime) return;
                if (impactTarget) {
                  const bool appliedMark =
                    g_runtime->config.enableTurnSlowMark && (!g_runtime->config.markOnlyFromBehind || isBackstab);
                  g_runtime->controller.OnAmbushHit(impactTarget->GetFormID(), appliedMark);
                  // Reflex Outcome 3: deferred 1-frame check for non-lethal hit on spotter -> local 1v1 duel.
                  if (g_runtime->controller.IsReflexActive() &&
                      impactTarget->GetFormID() == g_runtime->controller.GetReflexSpotterFormId()) {
                    const std::uint32_t spotterId = impactTarget->GetFormID();
                    if (auto* tasks = SKSE::GetTaskInterface()) {
                      tasks->AddTask([spotterId]() {
                        if (!g_runtime || !g_runtime->controller.IsReflexActive()) return;
                        auto* spotter = RE::TESForm::LookupByID<RE::Actor>(spotterId);
                        if (spotter && !spotter->IsDead()) {
                          std::vector<Domain::Command> cmds;
                          g_runtime->controller.OnSpotterNonLethalHit(spotterId, cmds);
                          if (!cmds.empty()) {
                            ExecuteCommands(cmds, RE::PlayerCharacter::GetSingleton());
                          }
                        }
                      });
                    }
                  }
                }
                g_runtime->dash.OnAmbushImpact(
                  impactPlayer, impactTarget, g_runtime->config, &g_runtime->audio, &g_runtime->debuffs, isBackstab);
              },
              .isTargetMarked = [](std::uint32_t targetFormId) -> bool {
                return g_runtime && g_runtime->debuffs.IsMarked(targetFormId);
              },
              .getTargetArmorShred = [](std::uint32_t targetFormId) -> float {
                return g_runtime ? g_runtime->debuffs.GetArmorShred(targetFormId) : 0.0f;
              },
              .getTargetStaggerMult = [](std::uint32_t targetFormId) -> float {
                return g_runtime ? g_runtime->debuffs.GetIncomingStaggerMult(targetFormId) : 1.0f;
              },
              .onCombatMeleeHit = [](std::uint32_t targetFormId, bool isBehind, bool isMarked) {
                if (!g_runtime) return;
                const float gained = g_runtime->controller.OnCombatHit(isBehind, isMarked);
                if (g_runtime->controller.IsReflexActive() && targetFormId != 0u &&
                    targetFormId == g_runtime->controller.GetReflexSpotterFormId()) {
                  if (auto* tasks = SKSE::GetTaskInterface()) {
                    tasks->AddTask([targetFormId]() {
                      if (!g_runtime || !g_runtime->controller.IsReflexActive()) return;
                      auto* spotter = RE::TESForm::LookupByID<RE::Actor>(targetFormId);
                      if (spotter && !spotter->IsDead()) {
                        std::vector<Domain::Command> cmds;
                        g_runtime->controller.OnSpotterNonLethalHit(targetFormId, cmds);
                        if (!cmds.empty()) {
                          ExecuteCommands(cmds, RE::PlayerCharacter::GetSingleton());
                        }
                      }
                    });
                  }
                }
                SyncMirrors();
                if (gained > 0.01f) {
                  logger::debug("Shadow Points +{:.1f} from combat hit (behind={}, marked={})", gained, isBehind, isMarked);
                }
              },
          });
          g_runtime->hooksInstalled = detOk && visOk && frameOk;
          if (!ambOk) {
            logger::warn("AmbushSystem hook inactive on this runtime; Shroud of Shadow core remains enabled");
          }
          (void)Engine::VolumetricMistPass::GetSingleton().Install();
        }
        Engine::GameEvents::InitializeDataSinks();

        if (!g_runtime->renderer) {
          auto imguiRenderer = std::make_unique<Engine::ImGuiOpenStealthRenderer>();
          if (imguiRenderer->Initialize()) {
            g_runtime->renderer = std::move(imguiRenderer);
          }
        }

        (void)Engine::DebugMenu::Initialize(
          g_runtime->config,
          [](const Domain::OpenStealthConfig& updated) {
            if (auto* tasks = SKSE::GetTaskInterface()) {
              tasks->AddTask([updated]() {
                if (!g_runtime) return;
                const auto prevConfig = g_runtime->config;
                g_runtime->config     = updated;
                g_runtime->controller.SetConfig(g_runtime->config);
                g_runtime->debuffs.OnConfigChanged(g_runtime->config);

                // Apply live Shroud visual & speed changes immediately if Shroud of Shadow is currently active.
                if (g_runtime->controller.IsActive()) {
                  if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                    auto& visuals = Engine::GetPlayerVisualController();
                    if (prevConfig.shadowEffectShader != updated.shadowEffectShader) {
                      const float dur = g_runtime->controller.IsUnlimited()
                                          ? -1.0f
                                          : std::max(0.1f, g_runtime->controller.GetRemainingDuration());
                      visuals.ApplyStealthVisuals(player, updated.playerStealthAlpha, updated.shadowEffectShader, dur);
                    } else if (std::fabs(prevConfig.playerStealthAlpha - updated.playerStealthAlpha) > 1e-4f) {
                      visuals.UpdateLiveAlpha(player, updated.playerStealthAlpha);
                    }
                    if (std::fabs(prevConfig.speedBonus - updated.speedBonus) > 1e-3f) {
                      visuals.ApplySpeedBonus(player, updated.speedBonus);
                    }
                  }
                }
                SyncMirrors();
                SyncSneakEmulation(RE::PlayerCharacter::GetSingleton());
              });
            }
          },
          []() -> Engine::DebugMenuStatus {
            if (!g_runtime) return {};
            return Engine::DebugMenuStatus{
              .isActive          = g_runtime->isActive.load(std::memory_order_acquire),
              .remainingDuration = g_runtime->remainingDuration.load(std::memory_order_acquire),
              .remainingCooldown = g_runtime->remainingCooldown.load(std::memory_order_acquire),
              .maxThreatProgress = g_runtime->maxThreatProgress.load(std::memory_order_acquire),
              .shadowPoints      = g_runtime->shadowPoints.load(std::memory_order_acquire),
              .maxShadowPoints   = g_runtime->maxShadowPoints.load(std::memory_order_acquire),
              .shadowShardCount  = g_runtime->shadowShardCount.load(std::memory_order_acquire),
              .freeShroudReady   = g_runtime->freeShroudReady.load(std::memory_order_acquire),
              .lightLevel        = g_runtime->lightLevel.load(std::memory_order_acquire),
              .lightRadiusMult   = g_runtime->lightRadiusMult.load(std::memory_order_acquire),
              .reflexActive      = g_runtime->reflexActive.load(std::memory_order_acquire),
              .reflexCooldown    = g_runtime->reflexCooldown.load(std::memory_order_acquire),
              .activeMistCount   = g_runtime->activeMistCount.load(std::memory_order_acquire),
              .trackedEnemyCount   = g_runtime->trackedEnemyCount.load(std::memory_order_acquire),
              .detectionEyeState   = g_runtime->detectionEyeState.load(std::memory_order_acquire),
              .nightBladeActive    = g_runtime->nightBladeActive.load(std::memory_order_acquire),
              .nightBladeRemaining = g_runtime->nightBladeRemaining.load(std::memory_order_acquire),
              .nightBladeKills     = g_runtime->nightBladeKills.load(std::memory_order_acquire),
            };
          });

        g_runtime->dataLoaded = true;
        logger::info(
          "ShadowsInTheDarkness data loaded (hooks={}, Hotkey=0x{:X}, Duration={:.1f}s, SpeedBonus=+{:.0f}%, "
          "Alpha={:.2f}, ShadowFX={}, MinRadius={:.0f}, MaxRadius={:.0f}, RequireDagger={}, ShadowDash={})",
          g_runtime->hooksInstalled,
          g_runtime->config.hotkeyScanCode,
          g_runtime->config.duration,
          g_runtime->config.speedBonus,
          g_runtime->config.playerStealthAlpha,
          g_runtime->config.shadowEffectShader,
          g_runtime->config.minRadius,
          g_runtime->config.maxRadius,
          g_runtime->config.requireDagger,
          g_runtime->config.enableShadowDash);
        break;
      }
      case SKSE::MessagingInterface::kInputLoaded: {
        Engine::GameEvents::InitializeInputSink();
        break;
      }
      case SKSE::MessagingInterface::kPreLoadGame: {
        ResetSession(RE::PlayerCharacter::GetSingleton(), "PreLoadGame");
        break;
      }
      case SKSE::MessagingInterface::kPostLoadGame:
      case SKSE::MessagingInterface::kNewGame: {
        Engine::GameEvents::ResetAnimSinkTracking();
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
          Engine::GameEvents::EnsurePlayerAnimSinkAttached(player);
          if (g_runtime->pendingShaderCleanup) {
            g_runtime->pendingShaderCleanup = false;
            Engine::PlayerVisualController::CleanupLeakedShadowShader(player, g_runtime->pendingShaderCleanupId);
            g_runtime->pendingShaderCleanupId = 0u;
          }
        }
        if (g_runtime->pendingTimeScaleCleanup) {
          g_runtime->pendingTimeScaleCleanup = false;
          if (auto* vats = RE::VATS::GetSingleton()) {
            vats->SetMagicTimeSlowdown(0.0f, 1.0f);
          }
          if (auto* timer = RE::BSTimer::GetSingleton()) {
            timer->SetGlobalTimeMultiplier(1.0f, true);
          }
          logger::info("Cleaned up leaked SITD slow-mo time scale from loaded save");
        }
        if (g_runtime->pendingKillMoveCleanup) {
          g_runtime->pendingKillMoveCleanup = false;
          if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            player->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kIsInKillMove);
            if (auto* proc = player->GetActorRuntimeData().currentProcess; proc && proc->middleHigh) {
              proc->middleHigh->killMoveTimer = 0.0f;
            }
          }
          logger::info("Cleaned up leaked SITD kIsInKillMove flag from loaded save");
        }
        break;
      }
      default:
        break;
    }
  }
}  // namespace

extern "C" __declspec(dllexport) void* RequestPluginAPI(SITDAPI::InterfaceVersion version)
{
  if (version == SITDAPI::InterfaceVersion::V1) {
    return &SITDPluginAPI::GetSingleton();
  }
  return nullptr;
}

SKSEPluginLoad(const SKSE::LoadInterface* skse)
{
  (void)SetupLog();
  SKSE::Init(skse, SKSE::InitInfo{.log = false, .trampoline = true, .trampolineSize = 1024});

  if (!REL::Module::IsSE()) {
    logger::error(
      "ShadowsInTheDarkness requires Skyrim SE 1.5.97 (detected runtime {}); aborting load",
      skse->RuntimeVersion().string());
    return false;
  }

  g_runtime = new RuntimeState();

  const auto iniPath = std::filesystem::path{"Data/SKSE/Plugins/ShadowsInTheDarkness.ini"};
  g_runtime->config  = Domain::LoadConfigFromFile(iniPath);
  g_runtime->controller.SetConfig(g_runtime->config);
  SyncMirrors();

  if (auto* log = spdlog::default_logger_raw()) {
    const auto lvl = ParseLogLevel(g_runtime->config.logLevel);
    log->set_level(lvl);
    log->flush_on(lvl);
  }

  logger::info("ShadowsInTheDarkness v0.1.0 initializing (runtime {})", skse->RuntimeVersion().string());

  Engine::GameEvents::Configure(
    &g_runtime->config,
    Engine::GameEventCallbacks{
      .onToggleHotkey = []() {
        if (!g_runtime || !g_runtime->dataLoaded || !g_runtime->hooksInstalled) return;
        if (g_runtime->dash.IsBusyWithAmbush() || g_runtime->nightBlade.IsStepping()) {
          return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead()) return;

        const auto focusedProfile = g_runtime->controller.GetFocusedActionProfile();
        const bool outOfShroudFocusPossible =
          g_runtime->controller.IsFocusReady() &&
          ((focusedProfile == Domain::StealthWeaponProfile::Sword && g_runtime->config.nightBladeAllowOutOfShroud) ||
           (focusedProfile != Domain::StealthWeaponProfile::Sword && g_runtime->config.shadowBlinkAllowOutOfShroud));
        if (!g_runtime->controller.IsActive() && g_runtime->config.requireDaggerToEnter &&
            !outOfShroudFocusPossible && !Engine::GameEvents::HasValidStealthLoadout(player, &g_runtime->config)) {
          RE::SendHUDMessage::ShowHUDMessage(
            g_runtime->config.enableSwordNightBlade && g_runtime->config.allowSwordsInShroud
              ? "Shroud of Shadow requires a dagger or sword"
              : "Shroud of Shadow requires a dagger");
          logger::debug("Shroud of Shadow entry rejected: disallowed weapon equipped (RequireDaggerToEnter=1)");
          return;
        }

        const auto weaponProfile = Engine::GameEvents::GetEquippedStealthProfile(player, &g_runtime->config);
        Domain::HotkeyPressContext ctx{};
        const auto                 pPos = player->GetPosition();
        ctx.isInCombat           = player->IsInCombat();
        ctx.hasValidAmbushWeapon = g_runtime->config.requireDagger
                                     ? (weaponProfile != Domain::StealthWeaponProfile::None)
                                     : true;
        ctx.weaponProfile        = weaponProfile;
        ctx.cameraYawRad         = ComputeLiveCameraYaw(player);
        ctx.playerPosition       = Domain::Vec3{pPos.x, pPos.y, pPos.z};
        ctx.hasPlayerPosition    = true;
        if (const auto* av = player->AsActorValueOwner()) {
          ctx.currentStamina = av->GetActorValue(RE::ActorValue::kStamina);
        }
        if (const auto* controls = RE::PlayerControls::GetSingleton()) {
          ctx.moveRight   = controls->data.moveInputVec.x;
          ctx.moveForward = controls->data.moveInputVec.y;
        }

        std::vector<Domain::Command> cmds;
        const auto                   res = g_runtime->controller.OnHotkeyPress(ctx, cmds);
        if (res == Domain::StartResult::Accepted && !cmds.empty()) {
          Engine::GameEvents::BlockHoldUntilReleaseIfHeld();
          ExecuteCommands(cmds, player);
        } else if (res == Domain::StartResult::OnCooldown) {
          logger::debug("Shroud of Shadow / Shadow Dash on cooldown ({:.2f}s remaining)", g_runtime->controller.GetRemainingCooldown());
        } else if (res == Domain::StartResult::DetectedByEnemy) {
          SyncMirrors();
          const auto dmKey = g_runtime->config.darkMistHotkeyScanCode;
          const char* hint = "Enemies can see you";
          if (g_runtime->controller.CanCastDarkMist()) {
            if (dmKey == 46u) {
              hint = "Enemies can see you (Press C for Dark Mist)";
            } else if (dmKey != 0u) {
              hint = "Enemies can see you (Cast Dark Mist)";
            } else {
              hint = "Enemies can see you (Hold X for Dark Mist)";
            }
          }
          RE::SendHUDMessage::ShowHUDMessage(hint);
          logger::debug("Shroud of Shadow entry rejected: player is currently detected by an enemy");
        } else if (res == Domain::StartResult::InsufficientStamina) {
          RE::FlashHUDMeter(RE::ActorValue::kStamina);
          logger::debug("Directional Shadow Dash rejected: insufficient Stamina");
        } else if (res == Domain::StartResult::InsufficientShadowPoints) {
          SyncMirrors();
          RE::SendHUDMessage::ShowHUDMessage("Not enough Shadow Points");
          logger::debug(
            "Shroud/Blink/Dash rejected: insufficient Shadow Points ({:.1f}/{:.1f})",
            g_runtime->controller.GetShadowPoints(),
            g_runtime->controller.GetMaxShadowPoints());
        }
      },
      .onDarkMistHotkey = []() {
        if (!g_runtime || !g_runtime->dataLoaded || !g_runtime->hooksInstalled) return;
        if (g_runtime->dash.IsBusyWithAmbush() || g_runtime->nightBlade.IsStepping()) {
          return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead()) return;
        if (g_runtime->config.requireDaggerToEnter &&
            !Engine::GameEvents::HasValidStealthLoadout(player, &g_runtime->config)) {
          RE::SendHUDMessage::ShowHUDMessage(
            g_runtime->config.enableSwordNightBlade && g_runtime->config.allowSwordsInShroud
              ? "Dark Mist requires a dagger or sword"
              : "Dark Mist requires a dagger");
          logger::debug("Dark Mist cast rejected: disallowed weapon equipped (RequireDaggerToEnter=1)");
          return;
        }
        const auto                   pos = player->GetPosition();
        std::vector<Domain::Command> cmds;
        const auto                   rej = g_runtime->controller.TryCastDarkMistImmediate(
          Domain::Vec3{pos.x, pos.y, pos.z}, cmds);
        if (!cmds.empty()) {
          ExecuteCommands(cmds, player);
        } else if (rej == Domain::DarkMistCastRejectReason::OnCooldown) {
          const auto msg = std::format(
            "Dark Mist on cooldown ({:.1f}s)",
            g_runtime->controller.GetDarkMistCastCooldownRemaining());
          RE::SendHUDMessage::ShowHUDMessage(msg.c_str());
        } else if (rej == Domain::DarkMistCastRejectReason::InsufficientShadowPoints) {
          SyncMirrors();
          RE::SendHUDMessage::ShowHUDMessage("Not enough Shadow Points");
        }
      },
      .onPlayerAttack = [](Domain::WeaponKind weapon) {
        if (!g_runtime || !g_runtime->controller.IsActive()) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return;

        const auto  pos      = player->GetPosition();
        const auto* avOwner  = player->AsActorValueOwner();
        const float sneakVal = avOwner ? avOwner->GetActorValue(RE::ActorValue::kSneak) : 15.0f;

        Domain::AttackIntent intent{};
        intent.weapon         = weapon;
        intent.playerPosition = Domain::Vec3{pos.x, pos.y, pos.z};
        intent.playerSneak    = sneakVal;
        if (g_runtime->config.enableShadowDash && g_runtime->config.shadowDashOnAttack) {
          const float queryMaxDist  = Domain::ComputeMaxCrosshairQueryDistance(g_runtime->config, sneakVal);
          intent.crosshairTarget    = Engine::EnemySensor::QueryCrosshairTarget(
            player, queryMaxDist, g_runtime->config.shadowBlinkAllowPartialCover);
          intent.hasCrosshairTarget = intent.crosshairTarget.isValidTarget;
        }

        std::vector<Domain::Command> cmds;
        const bool                   openedAmbush = g_runtime->controller.OnPlayerAttack(intent, cmds);
        if (!cmds.empty()) {
          ExecuteCommands(cmds, player);
        }
        if (openedAmbush) {
          logger::debug("AmbushWindow opened ({:.2f}s)", g_runtime->config.ambushWindow);
        }
      },
      .onWeaponSwing = []() {
        if (!g_runtime || !g_runtime->config.darkMistVolumetric || g_runtime->controller.GetActiveDarkMistCount() == 0) {
          return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead()) return;
        const auto         pPos = player->GetPosition();
        const float        yaw  = player->GetAngleZ();
        const float        fwdX = std::sin(yaw);
        const float        fwdY = std::cos(yaw);
        const Domain::Vec3 center{pPos.x + fwdX * 70.0f, pPos.y + fwdY * 70.0f, pPos.z + 75.0f};
        g_runtime->mistDisturbances.Add(
          Domain::MistDisturbanceEvent{
            .start           = Domain::Vec3{center.x - fwdX * 25.0f, center.y - fwdY * 25.0f, center.z},
            .end             = Domain::Vec3{center.x + fwdX * 25.0f, center.y + fwdY * 25.0f, center.z},
            .radius          = 95.0f,
            .strength        = 1.0f,
            .lifetimeSeconds = 0.95f,
            .streamId        = 0u,
          },
          g_runtime->controller.GetRenderFrame().darkMistClouds);
      },
      .onNightBladeSwing = [](bool leftHand) {
        if (!g_runtime || !g_runtime->nightBlade.IsActive()) return;
        g_runtime->nightBlade.OnSwordSwing(
          RE::PlayerCharacter::GetSingleton(), leftHand, g_runtime->config, &g_runtime->audio);
      },
      .onSpellCast = []() {
        if (!g_runtime || !g_runtime->controller.IsActive()) return;
        std::vector<Domain::Command> cmds;
        g_runtime->controller.OnSpellCast(cmds);
        if (!cmds.empty()) {
          ExecuteCommands(cmds, RE::PlayerCharacter::GetSingleton());
        }
      },
      .onActivateObject = []() {
        if (!g_runtime || !g_runtime->controller.IsActive()) return;
        std::vector<Domain::Command> cmds;
        g_runtime->controller.OnActivateObject(cmds);
        if (!cmds.empty()) {
          ExecuteCommands(cmds, RE::PlayerCharacter::GetSingleton());
        }
      },
      .onDamageTaken = []() {
        if (!g_runtime || !g_runtime->controller.IsActive()) return;
        std::vector<Domain::Command> cmds;
        g_runtime->controller.OnDamageTaken(cmds);
        if (!cmds.empty()) {
          ExecuteCommands(cmds, RE::PlayerCharacter::GetSingleton());
        }
      },
      .onEquipNonDagger = []() {
        if (!g_runtime || !g_runtime->controller.IsActive()) return;
        std::vector<Domain::Command> cmds;
        g_runtime->controller.OnEquipNonDagger(cmds);
        if (!cmds.empty()) {
          ExecuteCommands(cmds, RE::PlayerCharacter::GetSingleton());
        }
      },
      .onPlayerKill = [](std::uint32_t victimFormId, Domain::Vec3 victimPos) {
        if (!g_runtime) return;
        auto*      player     = RE::PlayerCharacter::GetSingleton();
        const bool wasMarked  = g_runtime->debuffs.ConsumeMarkedForKill(victimFormId);
        const bool hadFree    = g_runtime->controller.HasFreeShroud();
        const bool wasNightBladeActive = g_runtime->nightBlade.IsActive();
        std::vector<Domain::Command> killCmds;
        const bool clearedCd  = g_runtime->controller.OnPlayerKill(victimFormId, wasMarked, victimPos, true, &killCmds);
        bool nightBladeEndedByKill = false;
        for (const auto& cmd : killCmds) {
          if (cmd.type == Domain::CommandType::EndNightBlade) {
            nightBladeEndedByKill = true;
          }
        }
        if (!killCmds.empty()) {
          ExecuteCommands(killCmds, player);
        }
        const bool gainedFree = !hadFree && g_runtime->controller.HasFreeShroud();

        const bool fromNightBladeVanish =
          wasNightBladeActive && nightBladeEndedByKill && g_runtime->config.nightBladeAutoVanish;
        const bool allowAutoEnter = g_runtime->config.autoEnterShroudOnMarkedKill || fromNightBladeVanish;
        bool autoEntered = false;
        if (g_runtime->controller.HasFreeShroud() && allowAutoEnter &&
            !g_runtime->controller.IsActive()) {
          if (player && !player->IsDead()) {
            const bool loadoutOk =
              !g_runtime->config.requireDaggerToEnter ||
              Engine::GameEvents::HasValidStealthLoadout(player, &g_runtime->config);
            if (loadoutOk) {
              std::vector<Domain::Command> cmds;
              if (g_runtime->controller.TryAutoEnterFreeShroud(player->IsInCombat(), cmds, fromNightBladeVanish) &&
                  !cmds.empty()) {
                Engine::GameEvents::BlockHoldUntilReleaseIfHeld();
                ExecuteCommands(cmds, player);
                autoEntered = true;
              }
            }
          }
        }

        if (!autoEntered) {
          SyncMirrors();
        }
        if (autoEntered) {
          logger::info("Auto-entered free Shroud of Shadow on kill (0x{:08X}, marked={})", victimFormId, wasMarked);
        } else if (gainedFree) {
          logger::info("Free Shroud of Shadow charge granted on kill (0x{:08X}, marked={})", victimFormId, wasMarked);
        } else if (clearedCd) {
          logger::info("Shroud of Shadow cooldown reset on kill");
        }
      },
      .onPlayerDodge = []() {
        if (!g_runtime || !g_runtime->dataLoaded) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead() || !player->IsInCombat()) return;
        if (!Engine::EnemySensor::HasNearbyCombatEnemy(player, g_runtime->config.shadowDodgeEnemyRadius)) return;
        const float gained = g_runtime->controller.OnPlayerDodge();
        SyncMirrors();
        if (gained > 0.01f) {
          logger::debug("Shadow Points +{:.1f} from combat dodge", gained);
        }
      },
      .onLifecycleReset = [](const char* reason) {
        ResetSession(RE::PlayerCharacter::GetSingleton(), reason);
      },
      .isStealthActive = []() {
        return g_runtime && g_runtime->isActive.load(std::memory_order_acquire);
      },
      .isNightBladeActive = []() {
        return g_runtime && g_runtime->nightBladeActive.load(std::memory_order_acquire);
      },
      .getActiveAnchor = []() {
        return g_runtime ? g_runtime->activeAnchor : Domain::AnchorPose{};
      },
    });

  if (auto* messaging = SKSE::GetMessagingInterface()) {
    messaging->RegisterListener(OnSKSEMessage);
  } else {
    logger::error("SKSE messaging interface unavailable");
    return false;
  }

  if (auto* serialization = SKSE::GetSerializationInterface()) {
    serialization->SetUniqueID(kSerUniqueId);
    serialization->SetSaveCallback(OnSave);
    serialization->SetLoadCallback(OnLoad);
    serialization->SetRevertCallback(OnRevert);
  } else {
    logger::error("SKSE serialization interface unavailable");
    return false;
  }

  if (auto* papyrus = SKSE::GetPapyrusInterface()) {
    papyrus->Register(RegisterPapyrusFunctions);
  } else {
    logger::warn("SKSE papyrus interface unavailable; Papyrus API disabled");
  }

  return true;
}
