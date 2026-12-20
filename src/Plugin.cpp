#include "PCH.h"

#include "ShadowsInTheDarknessAPI.h"
#include "domain/DetectionSnapshot.h"
#include "domain/OpenStealthConfig.h"
#include "domain/OpenStealthController.h"
#include "engine/DetectionOverrides.h"
#include "engine/PlayerVisualController.h"

#include <spdlog/sinks/basic_file_sink.h>

namespace
{
  using namespace SITD;

  constexpr std::uint32_t kSerUniqueId      = 0x53495444;  // 'SITD'
  constexpr std::uint32_t kSerSpeedRecord   = 0x53504442;  // 'SPDB'
  constexpr std::uint32_t kSerRecordVersion = 1;

  struct RegisteredAmbushHandler
  {
    std::uint64_t           handle{0};
    SITDAPI::AmbushCallback callback{nullptr};
    void*                   userData{nullptr};
  };

  struct RuntimeState
  {
    Domain::OpenStealthConfig     config{};
    Domain::OpenStealthController controller{};
    Domain::DetectionSnapshot     snapshot{};
    Domain::AnchorPose            activeAnchor{};
    std::uint64_t                 nextSessionId{1};
    bool                          hooksInstalled{false};
    bool                          dataLoaded{false};

    std::atomic<bool>  isActive{false};
    std::atomic<float> remainingDuration{0.0f};
    std::atomic<float> remainingCooldown{0.0f};
    std::atomic<float> maxThreatProgress{0.0f};

    std::mutex                           ambushMutex;
    std::uint64_t                        nextAmbushHandle{1};
    std::vector<RegisteredAmbushHandler> ambushHandlers;
  };

  std::unique_ptr<RuntimeState> g_runtime;

  spdlog::level::level_enum ParseLogLevel(std::string_view lvl) noexcept
  {
    if (lvl == "debug") return spdlog::level::debug;
    if (lvl == "warn") return spdlog::level::warn;
    if (lvl == "error") return spdlog::level::err;
    return spdlog::level::info;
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
  }

  void ExecuteCommands(const std::vector<Domain::Command>& commands, RE::PlayerCharacter* player)
  {
    if (!g_runtime) return;

    auto& visuals = Engine::GetPlayerVisualController();

    for (const auto& cmd : commands) {
      switch (cmd.type) {
        case Domain::CommandType::EnableStealth: {
          g_runtime->activeAnchor = Engine::DetectionOverrides::CaptureAnchorPose(player);
          Domain::DetectionStateView view{};
          view.stealthActive = true;
          view.sessionId     = g_runtime->nextSessionId++;
          view.anchor        = g_runtime->activeAnchor;
          g_runtime->snapshot.Publish(view);

          Engine::DetectionOverrides::SuppressNearbyDetection(
            player, g_runtime->activeAnchor, g_runtime->config.scanRadius);

          const float shaderDuration = cmd.isUnlimited ? -1.0f : cmd.durationSeconds;
          visuals.ApplyStealthVisuals(player, cmd.playerStealthAlpha, cmd.shadowEffectShader, shaderDuration);
          visuals.ApplySpeedBonus(player, cmd.speedBonus);
          break;
        }
        case Domain::CommandType::DisableStealth: {
          g_runtime->snapshot.Clear();
          visuals.RestoreVisuals(player);
          visuals.RemoveSpeedBonus(player);
          break;
        }
        case Domain::CommandType::RevealToEnemy: {
          logger::debug(
            "RevealToEnemy command pending Stage 2.2 wiring (detector=0x{:08X}, hostile={})",
            cmd.detectorFormId,
            cmd.isHostileOrInCombat);
          break;
        }
        case Domain::CommandType::ExecuteShadowDash: {
          logger::debug(
            "ExecuteShadowDash command pending Stage 4.1 wiring (target=0x{:08X})",
            cmd.dashTargetFormId);
          break;
        }
      }
    }

    SyncMirrors();
  }

  void ResetSession(RE::PlayerCharacter* player)
  {
    if (!g_runtime) return;
    std::vector<Domain::Command> cmds;
    g_runtime->controller.Reset(cmds);
    g_runtime->snapshot.Clear();
    Engine::GetPlayerVisualController().Reset(player);
    SyncMirrors();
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
        req.useDefaultDuration = opts.useDefaultDuration;
        req.durationSeconds    = opts.durationSeconds;
        req.ignoreCooldown     = opts.ignoreCooldown;

        std::vector<Domain::Command> cmds;
        if (g_runtime->controller.TryStart(req, cmds) == Domain::StartResult::Accepted) {
          ExecuteCommands(cmds, player);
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

  void OnSave(SKSE::SerializationInterface* a_intfc)
  {
    if (!a_intfc) return;
    const float activeSpeed = Engine::GetPlayerVisualController().AppliedSpeedBonus();
    if (activeSpeed > 0.0f && a_intfc->OpenRecord(kSerSpeedRecord, kSerRecordVersion)) {
      a_intfc->WriteRecordData(activeSpeed);
    }
  }

  void OnLoad(SKSE::SerializationInterface* a_intfc)
  {
    if (!a_intfc) return;
    std::uint32_t type{};
    std::uint32_t version{};
    std::uint32_t length{};
    while (a_intfc->GetNextRecordInfo(type, version, length)) {
      if (type == kSerSpeedRecord && version == kSerRecordVersion && length == sizeof(float)) {
        float leakedSpeed = 0.0f;
        if (a_intfc->ReadRecordData(leakedSpeed) && leakedSpeed > 0.0f) {
          Engine::GetPlayerVisualController().CleanupLeakedSpeedBonus(
            RE::PlayerCharacter::GetSingleton(), leakedSpeed);
        }
      }
    }
  }

  void OnRevert(SKSE::SerializationInterface*)
  {
    ResetSession(nullptr);
  }

  void OnSKSEMessage(SKSE::MessagingInterface::Message* message)
  {
    if (!message || !g_runtime) return;

    switch (message->type) {
      case SKSE::MessagingInterface::kDataLoaded: {
        if (!g_runtime->hooksInstalled) {
          const bool detOk = Engine::DetectionOverrides::Install(&g_runtime->snapshot);
          const bool visOk = Engine::PlayerVisualController::InstallHooks();
          g_runtime->hooksInstalled = detOk && visOk;
        }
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
      case SKSE::MessagingInterface::kPreLoadGame:
      case SKSE::MessagingInterface::kNewGame: {
        ResetSession(RE::PlayerCharacter::GetSingleton());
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
  SKSE::Init(skse, SKSE::InitInfo{.log = false, .trampoline = true, .trampolineSize = 256});

  g_runtime = std::make_unique<RuntimeState>();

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

  return true;
}
