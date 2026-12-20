#include "PCH.h"

#include "ShadowsInTheDarknessAPI.h"
#include "domain/OpenStealthConfig.h"

#include <spdlog/sinks/basic_file_sink.h>

namespace
{
  using namespace SITD;

  struct RegisteredAmbushHandler
  {
    std::uint64_t           handle{0};
    SITDAPI::AmbushCallback callback{nullptr};
    void*                   userData{nullptr};
  };

  struct RuntimeState
  {
    Domain::OpenStealthConfig config{};
    bool                      dataLoaded{false};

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

  // Stage 0 standalone bootstrap API implementation (wired to OpenStealthController in Stages 1-2).
  class SITDPluginAPI final : public SITDAPI::IVSITD_1
  {
  public:
    static SITDPluginAPI& GetSingleton()
    {
      static SITDPluginAPI instance;
      return instance;
    }

    SITDAPI::ActivateResult RequestStartOpenStealth(const SITDAPI::OpenStealthOptions*) override
    {
      if (!g_runtime || !g_runtime->dataLoaded) {
        return SITDAPI::ActivateResult::NotReady;
      }
      // Full controller & engine stealth wiring lands in Stages 1-2.
      return SITDAPI::ActivateResult::NotReady;
    }

    void RequestStopOpenStealth() override
    {
      if (!g_runtime) return;
      if (auto* tasks = SKSE::GetTaskInterface()) {
        tasks->AddTask([]() {
          if (g_runtime) {
            g_runtime->isActive.store(false, std::memory_order_release);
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

  void OnSKSEMessage(SKSE::MessagingInterface::Message* message)
  {
    if (!message || !g_runtime) return;

    switch (message->type) {
      case SKSE::MessagingInterface::kDataLoaded: {
        g_runtime->dataLoaded = true;
        logger::info(
          "ShadowsInTheDarkness data loaded (standalone, Hotkey={}, Duration={:.1f}s, SpeedBonus={:.0f}%, MinRadius={:.0f}, MaxRadius={:.0f}, "
          "RequireDagger={}, ShadowDash={})",
          g_runtime->config.hotkeyScanCode,
          g_runtime->config.duration,
          g_runtime->config.speedBonus,
          g_runtime->config.minRadius,
          g_runtime->config.maxRadius,
          g_runtime->config.requireDagger,
          g_runtime->config.enableShadowDash);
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
  SKSE::Init(skse);
  (void)SetupLog();

  g_runtime = std::make_unique<RuntimeState>();

  const auto iniPath = std::filesystem::path{"Data/SKSE/Plugins/ShadowsInTheDarkness.ini"};
  g_runtime->config  = Domain::LoadConfigFromFile(iniPath);
  if (auto* log = spdlog::default_logger_raw()) {
    log->set_level(ParseLogLevel(g_runtime->config.logLevel));
  }

  logger::info("ShadowsInTheDarkness v0.1.0 initializing (standalone Stage 0.2 bootstrap)");

  if (auto* messaging = SKSE::GetMessagingInterface()) {
    messaging->RegisterListener(OnSKSEMessage);
  }

  return true;
}
