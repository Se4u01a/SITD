#pragma once

#include "domain/OpenStealthConfig.h"

#include <chrono>

namespace RE
{
  class Actor;
  class BGSSoundCategory;
  class NiPoint3;
  class PlayerCharacter;
  class TESObjectREFR;
}

namespace SITD::Engine
{
  class StealthAudio
  {
  public:
    void Initialize() noexcept;

    void PlayShroudEnterSound(RE::PlayerCharacter* player, const Domain::OpenStealthConfig& config) noexcept;
    void PlayBlinkOriginSound(const RE::NiPoint3& originPos, const Domain::OpenStealthConfig& config) noexcept;
    void PlayBlinkArrivalSound(const RE::NiPoint3& arrivalPos, const Domain::OpenStealthConfig& config) noexcept;
    void PlayAmbushImpactSounds(RE::Actor* target, const Domain::OpenStealthConfig& config, bool isPairedActive) noexcept;
    void PlaySlowMoSound(RE::TESObjectREFR* at) noexcept;
    void PlayFocusReadySound(const Domain::OpenStealthConfig& config) noexcept;
    void PlayDirectionalDashSound(const RE::NiPoint3& pos, const Domain::OpenStealthConfig& config) noexcept;
    void PlayDarkMistSound(const RE::NiPoint3& pos, const Domain::OpenStealthConfig& config) noexcept;
    void PlayNightBladeActivateSound(RE::PlayerCharacter* player, const Domain::OpenStealthConfig& config) noexcept;
    void PlayNightBladeSwingSound(const RE::NiPoint3& pos, const Domain::OpenStealthConfig& config) noexcept;

    void ArmAmbushDuckTail(float seconds = 0.65f) noexcept;
    void UpdateDucking(
      float                            dt,
      const Domain::OpenStealthConfig& config,
      bool                             isShroudActive,
      bool                             inAmbushMotion,
      bool                             inPairedOrPendingStrike) noexcept;
    void RestoreAllNow() noexcept;

  private:
    using Clock = std::chrono::steady_clock;

    struct TrackedSoundHandle
    {
      RE::BSSoundHandle handle{};
      Clock::time_point startedAt{};
      float             maxDurationSec{0.0f};

      void StopAndClear() noexcept;
      void RecordPlay(float maxDurSec) noexcept;
    };

    struct CategoryDuckState
    {
      bool  captured{false};
      float savedVolume{1.0f};
      float currentMult{1.0f};
    };

    void PlayEmbeddedBlinkWav(
      const RE::BSResource::ID& wavId,
      const char*               wavPath,
      TrackedSoundHandle&       slot,
      float                     maxDurationSec,
      const RE::NiPoint3&       pos,
      bool                      allowVanillaFallback) noexcept;

    RE::BSResource::ID blinkInWavId_{};
    RE::BSResource::ID blinkOutWavId_{};
    bool               blinkWavsInitialized_{false};
    bool               loggedMissingBlinkWav_{false};

    TrackedSoundHandle shroudEnterHandle_{};
    TrackedSoundHandle blinkInHandle_{};
    TrackedSoundHandle blinkOutHandle_{};

    CategoryDuckState duckAmb_{};
    CategoryDuckState duckAmbr_{};
    CategoryDuckState duckKillMove_{};
    float             ambushAudioDuckTimer_{0.0f};
  };
}  // namespace SITD::Engine
