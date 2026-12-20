#pragma once

// Public DLL ABI boundary for ShadowsInTheDarkness.dll (SITD).
// Requires no CommonLibSSE headers, no import library, and no shared STL/CRT.
// Obtain at SKSE kPostLoad or later via:
//   - SITDAPI::RequestPluginAPI() (V1: Open Stealth control, queries, and extensible Ambush callbacks)

#include <cstdint>

namespace SITDAPI
{
  enum class InterfaceVersion : std::uint32_t
  {
    V1 = 1
  };

  enum class TriggerSource : std::uint32_t
  {
    Unknown   = 0,
    Hotkey    = 1,
    Papyrus   = 2,
    NativeAPI = 3
  };

  enum class ActivateResult : std::uint32_t
  {
    Accepted       = 0,
    NotReady       = 1,
    MissingSOF9    = 2,
    OnCooldown     = 3,
    PlayerInvalid  = 4
  };

  struct OpenStealthOptions
  {
    // > 0.0f = timed open stealth in seconds; <= 0.0f = unlimited until Stop / EarlyBreak / DetectedByCone.
    // NaN or -1.0f sentinel? Use durationOverride >= 0.0f:
    //   useDefaultDuration == true  -> use INI Duration
    //   useDefaultDuration == false -> durationSeconds (> 0 = timed, <= 0 = unlimited)
    bool          useDefaultDuration{true};
    float         durationSeconds{0.0f};
    bool          ignoreCooldown{false};
    bool          spawnPhantom{false};
    TriggerSource source{TriggerSource::NativeAPI};
  };

  // Mutable context passed to registered Ambush handlers when the player lands an ambush hit.
  struct AmbushContext
  {
    std::uint32_t targetFormId{0};
    std::uint32_t weaponFormId{0};
    float         baseDamage{0.0f};
    float         bonusDamage{0.0f};
    float         damageMultiplier{1.0f};
    bool          isRanged{false};
    // Initialized from INI [Ambush] ApplySneakAttack (default true).
    // Handlers may set this to false to replace vanilla/Requiem kSneakAttack with a custom effect.
    bool          applySneakAttack{true};
  };

  using AmbushCallback = void (*)(AmbushContext* context, void* userData);

  class IVSITD_1
  {
  public:
    // All methods are thread-safe. State mutations execute on the game main thread.
    virtual ActivateResult RequestStartOpenStealth(const OpenStealthOptions* options) = 0;
    virtual void           RequestStopOpenStealth()                                   = 0;

    virtual bool  IsOpenStealthActive() const   = 0;
    virtual float GetRemainingDuration() const  = 0;
    virtual float GetRemainingCooldown() const  = 0;
    virtual float GetMaxThreatProgress() const  = 0;

    // Extensible Ambush pipeline: returns non-zero registration handle, or 0 on failure.
    virtual std::uint64_t RegisterAmbushCallback(AmbushCallback callback, void* userData) = 0;
    virtual void          UnregisterAmbushCallback(std::uint64_t handle)                  = 0;

  protected:
    ~IVSITD_1() = default;
  };

  using RequestPluginAPIFunction = void* (*)(InterfaceVersion);
}  // namespace SITDAPI

#ifndef SITD_NO_WINDOWS_HELPER
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

namespace SITDAPI
{
  [[nodiscard]] inline IVSITD_1* RequestPluginAPI()
  {
    const auto dll = GetModuleHandleW(L"ShadowsInTheDarkness.dll");
    if (!dll) return nullptr;
    const auto request = reinterpret_cast<RequestPluginAPIFunction>(GetProcAddress(dll, "RequestPluginAPI"));
    return request ? static_cast<IVSITD_1*>(request(InterfaceVersion::V1)) : nullptr;
  }
}  // namespace SITDAPI
#endif
