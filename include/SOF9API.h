#pragma once

// Public DLL ABI boundary for SOF9.dll.
// Requires no CommonLibSSE headers, no import library, and no shared STL/CRT.
// Obtain at SKSE kPostLoad or later via:
//   - SOF9API::RequestPluginAPI()    (V1: Layer 1 combined ability)
//   - SOF9API::RequestPluginAPI_V2() (V2: Layer 1 + Layer 2 independent primitives)
//   - SOF9API::RequestPluginAPI_V3() (V3: Layer 1 + Layer 2 + Layer 3 RDF Perfect Dodge stealth rule)

#include <cstdint>

namespace SOF9API
{
  enum class InterfaceVersion : std::uint32_t
  {
    V1 = 1,
    V2 = 2,
    V3 = 3
  };

  enum class TriggerSource : std::uint32_t
  {
    Unknown        = 0,
    Hotkey         = 1,
    MagicEffect    = 2,
    AnimationEvent = 3,
    Papyrus        = 4,
    NativeAPI      = 5,
    PerfectDodge   = 6
  };

  enum class ActivateResult : std::uint32_t
  {
    Accepted      = 0,
    NotReady      = 1,
    OnCooldown    = 2,
    NotInCombat   = 3,
    PlayerInvalid = 4
  };

  // --- Layer 1: Combined Combat Stealth + Phantom Ability (with cooldown) ---
  struct ActivateOptions
  {
    // Non-positive values fall back to live globals / SOF9.ini defaults.
    float         phantomDuration{0.0f};
    float         stealthDuration{0.0f};
    float         cooldown{-1.0f};  // < 0.0f falls back to live global / INI default.
    bool          ignoreCooldown{false};
    bool          ignoreCombatRequirement{false};
    TriggerSource source{TriggerSource::NativeAPI};
  };

  class IVSOF9_1
  {
  public:
    // All methods are thread-safe. Requests execute on the game main thread.
    virtual ActivateResult RequestActivate(const ActivateOptions* options) = 0;
    virtual void           RequestCancel()                                 = 0;
    virtual bool           IsStealthActive() const                         = 0;
    virtual bool           IsPhantomActive() const                         = 0;
    virtual float          GetRemainingStealth() const                     = 0;
    virtual float          GetRemainingCooldown() const                    = 0;

  protected:
    ~IVSOF9_1() = default;
  };

  // --- Layer 2: Independent Effect Primitives (Timed or Unlimited Stealth, Cancel Stealth, Timed Phantom) ---
  struct StealthOptions
  {
    // > 0.0f = timed stealth in seconds; <= 0.0f (e.g. 0.0f or -1.0f) = unlimited until StopStealth / Cancel / EarlyBreak.
    float         durationSeconds{-1.0f};
    // < 0.0f = use live SOF9_SpeedBonus global / INI default; 0.0f = disable speed bonus; > 0.0f = explicit % bonus.
    float         speedBonus{-1.0f};
    // < 0.0f = use INI PlayerStealthAlpha; [0.0f, 1.0f] = explicit player alpha.
    float         alpha{-1.0f};
    // < 0 = use INI ShadowEffectShader; 0 = disable DA02ArmorShadow; > 0 = enable DA02ArmorShadow.
    std::int32_t  shadowEffectShader{-1};
    // true = attacks, spell casts, activations (and DamageTaken if enabled) break stealth; false = unbreakable until StopStealth/Cancel/Reset.
    bool          allowEarlyBreak{true};
    TriggerSource source{TriggerSource::NativeAPI};
  };

  struct PhantomOptions
  {
    // > 0.0f = explicit phantom duration in seconds; <= 0.0f = use live SOF9_PhantomDuration global / INI default.
    float         durationSeconds{0.0f};
    // true = deploy incorporeal logical decoy & redirect nearby hostile combatants; false = visual silhouette only.
    bool          redirectEnemies{true};
    TriggerSource source{TriggerSource::NativeAPI};
  };

  class IVSOF9_2 : public IVSOF9_1
  {
  public:
    // Independent stealth control (does not spawn a phantom and does not touch Layer 1 cooldown).
    // Pass nullptr or options->durationSeconds <= 0.0f for unlimited stealth.
    virtual ActivateResult RequestStartStealth(const StealthOptions* options) = 0;
    // Ends stealth only (preserves an independently spawned phantom if active).
    virtual void           RequestStopStealth()                               = 0;

    // Independent phantom control (does not enable stealth and does not touch Layer 1 cooldown).
    virtual ActivateResult RequestSpawnPhantom(const PhantomOptions* options) = 0;
    // Ends active phantom early (preserves active stealth if active).
    virtual void           RequestStopPhantom(bool startEnemySearch)          = 0;

    // Extended queries & runtime BreakOnDamageTaken toggle (synced with SOF9_BreakOnDamageTaken global).
    virtual bool           IsStealthUnlimited() const                         = 0;
    virtual float          GetRemainingPhantom() const                        = 0;
    virtual bool           GetBreakOnDamageTaken() const                      = 0;
    virtual void           SetBreakOnDamageTaken(bool enabled)                = 0;

  protected:
    ~IVSOF9_2() = default;
  };

  // --- Layer 3: ReactiveDodgeFramework (RDF) Perfect Dodge -> Combat Stealth Rule ---
  struct PerfectDodgeStealthOptions
  {
    // > 0.0f = timed stealth in seconds [0.05..3600] (default 2.0f); <= 0.0f = unlimited until StopStealth / Cancel / EarlyBreak.
    float        durationSeconds{2.0f};
    // Minimum seconds between Perfect Dodge stealth activations [0.0..300.0]; 0.0f = no cooldown.
    float        cooldownSeconds{0.0f};
    // < 0.0f = use live SOF9_SpeedBonus global / INI default; 0.0f = disable speed bonus; > 0.0f = explicit % bonus.
    float        speedBonus{-1.0f};
    // < 0.0f = use INI PlayerStealthAlpha; [0.05f, 1.0f] = explicit player alpha.
    float        alpha{-1.0f};
    // < 0 = use INI ShadowEffectShader; 0 = disable DA02ArmorShadow; > 0 = enable DA02ArmorShadow.
    std::int32_t shadowEffectShader{-1};
    // true = obey SOF9 early-break flags (Attack, DamageDealt, SpellCast, ActivateObject, and BreakOnDamageTaken if enabled).
    bool         allowEarlyBreak{true};
    // true = wait until RDF slow-motion (VATS::magicTimeSlowdown) finishes before activating stealth; false = activate immediately.
    bool         waitForSlowMotion{true};
  };

  class IVSOF9_3 : public IVSOF9_2
  {
  public:
    // Enables or updates automatic combat stealth after a player RDF Perfect Dodge (e.g. for a "Shadow Dance" perk).
    // Works via RDF's SKSE ModCallbackEvent even when RDF [CastOn] bCastOn=0. Pass nullptr to enable with default options.
    virtual ActivateResult ConfigurePerfectDodgeStealth(const PerfectDodgeStealthOptions* options) = 0;
    // Disables automatic stealth on RDF Perfect Dodge and cancels any pending post-slow-motion trigger.
    virtual void           DisablePerfectDodgeStealth()                                            = 0;

    // Thread-safe queries for the RDF Perfect Dodge stealth rule.
    virtual bool           IsPerfectDodgeStealthEnabled() const                                    = 0;
    virtual float          GetRemainingPerfectDodgeCooldown() const                                = 0;

  protected:
    ~IVSOF9_3() = default;
  };

  using RequestPluginAPIFunction = void* (*)(InterfaceVersion);
}  // namespace SOF9API

#ifndef SOF9_NO_WINDOWS_HELPER
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

namespace SOF9API
{
  [[nodiscard]] inline IVSOF9_1* RequestPluginAPI()
  {
    const auto dll = GetModuleHandleW(L"SOF9.dll");
    if (!dll) return nullptr;
    const auto request = reinterpret_cast<RequestPluginAPIFunction>(GetProcAddress(dll, "RequestPluginAPI"));
    return request ? static_cast<IVSOF9_1*>(request(InterfaceVersion::V1)) : nullptr;
  }

  [[nodiscard]] inline IVSOF9_2* RequestPluginAPI_V2()
  {
    const auto dll = GetModuleHandleW(L"SOF9.dll");
    if (!dll) return nullptr;
    const auto request = reinterpret_cast<RequestPluginAPIFunction>(GetProcAddress(dll, "RequestPluginAPI"));
    return request ? static_cast<IVSOF9_2*>(request(InterfaceVersion::V2)) : nullptr;
  }

  [[nodiscard]] inline IVSOF9_3* RequestPluginAPI_V3()
  {
    const auto dll = GetModuleHandleW(L"SOF9.dll");
    if (!dll) return nullptr;
    const auto request = reinterpret_cast<RequestPluginAPIFunction>(GetProcAddress(dll, "RequestPluginAPI"));
    return request ? static_cast<IVSOF9_3*>(request(InterfaceVersion::V3)) : nullptr;
  }
}  // namespace SOF9API
#endif
