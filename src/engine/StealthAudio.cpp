#include "PCH.h"
#include "engine/StealthAudio.h"

#include "engine/StealthForms.h"

#include <algorithm>
#include <cmath>

namespace SITD::Engine
{
  namespace
  {
    constexpr auto  kBlinkInWavPath        = "Sound\\fx\\ShadowsInTheDarkness\\ShadowBlinkIn.wav";
    constexpr auto  kBlinkOutWavPath       = "Sound\\fx\\ShadowsInTheDarkness\\ShadowBlinkOut.wav";
    constexpr float kShroudEnterMaxDurSec  = 5.0f;
    constexpr float kBlinkInMaxDurSec      = 2.0f;
    constexpr float kBlinkOutMaxDurSec     = 1.2f;

    void PlaySoundDescriptorAtPos(RE::BGSSoundDescriptorForm* sound, const RE::NiPoint3* pos) noexcept
    {
      auto* audio = RE::BSAudioManager::GetSingleton();
      if (!audio || !sound) return;

      RE::BSSoundHandle handle{};
      if (!audio->GetSoundHandle(handle, sound)) {
        return;
      }
      if (pos) {
        handle.SetPosition(*pos);
      }
      (void)handle.Play();
    }

    void PlaySoundDescriptorAt(RE::BGSSoundDescriptorForm* sound, RE::TESObjectREFR* at) noexcept
    {
      auto* audio = RE::BSAudioManager::GetSingleton();
      if (!audio || !sound) return;

      RE::BSSoundHandle handle{};
      if (!audio->GetSoundHandle(handle, sound)) {
        return;
      }
      if (at) {
        handle.SetPosition(at->GetPosition());
        if (auto* node = at->Get3D()) {
          handle.SetObjectToFollow(node);
        }
      }
      (void)handle.Play();
    }
  }  // namespace

  void StealthAudio::TrackedSoundHandle::StopAndClear() noexcept
  {
    if (maxDurationSec > 0.0f) {
      const float elapsed = std::chrono::duration<float>(Clock::now() - startedAt).count();
      if (elapsed >= 0.0f && elapsed < maxDurationSec && handle.IsPlaying()) {
        (void)handle.Stop();
      }
    }
    handle         = RE::BSSoundHandle{};
    startedAt      = {};
    maxDurationSec = 0.0f;
  }

  void StealthAudio::TrackedSoundHandle::RecordPlay(float maxDurSec) noexcept
  {
    startedAt      = Clock::now();
    maxDurationSec = maxDurSec;
  }

  void StealthAudio::Initialize() noexcept
  {
    if (blinkWavsInitialized_) {
      return;
    }
    blinkInWavId_.GenerateFromPath(kBlinkInWavPath);
    blinkOutWavId_.GenerateFromPath(kBlinkOutWavPath);
    blinkWavsInitialized_ = true;
    logger::info(
      "StealthAudio initialized embedded blink WAVs ('{}', '{}')",
      kBlinkInWavPath,
      kBlinkOutWavPath);
  }

  void StealthAudio::PlayEmbeddedBlinkWav(
    const RE::BSResource::ID& wavId,
    const char*               wavPath,
    TrackedSoundHandle&       slot,
    float                     maxDurationSec,
    const RE::NiPoint3&       pos,
    bool                      allowVanillaFallback) noexcept
  {
    auto* audio = RE::BSAudioManager::GetSingleton();
    if (!audio) return;

    slot.StopAndClear();

    if (blinkWavsInitialized_) {
      audio->GetSoundHandleByFile(slot.handle, wavId, 0x1Au, 100u);
      if (slot.handle.IsValid()) {
        slot.handle.SetVolume(1.0f);
        slot.handle.SetPosition(pos);
        if (slot.handle.Play()) {
          slot.RecordPlay(maxDurationSec);
        } else {
          slot.handle = RE::BSSoundHandle{};
        }
        return;
      }
      if (!loggedMissingBlinkWav_) {
        loggedMissingBlinkWav_ = true;
        logger::warn(
          "ShadowBlink embedded WAV '{}' failed to load (expected under Data\\Sound); using vanilla fallback",
          wavPath);
      }
    }

    if (allowVanillaFallback) {
      PlaySoundDescriptorAtPos(StealthForms::Get().blinkFallbackSound, &pos);
    }
  }

  void StealthAudio::PlayShroudEnterSound(RE::PlayerCharacter* player, const Domain::OpenStealthConfig& config) noexcept
  {
    if (!config.shroudEnterSound || !player) {
      return;
    }
    shroudEnterHandle_.StopAndClear();

    auto* audio = RE::BSAudioManager::GetSingleton();
    auto* sound = StealthForms::Get().shroudEnterSound;
    if (!audio || !sound) {
      return;
    }
    // MAGPerkShadowWarriorFire2D (0x0010F720) uses ONAM=SOMStereoRad02100_verb (3D radial output model),
    // so it MUST be positioned at the player and follow player's 3D node (identical to ShaderReferenceEffect::Init).
    if (audio->GetSoundHandle(shroudEnterHandle_.handle, sound, 0x10u)) {
      shroudEnterHandle_.handle.SetPosition(player->GetPosition());
      if (auto* node = player->Get3D()) {
        shroudEnterHandle_.handle.SetObjectToFollow(node);
      }
      if (shroudEnterHandle_.handle.Play()) {
        shroudEnterHandle_.RecordPlay(kShroudEnterMaxDurSec);
      } else {
        shroudEnterHandle_.handle = RE::BSSoundHandle{};
      }
    }
  }

  void StealthAudio::PlayBlinkOriginSound(const RE::NiPoint3& originPos, const Domain::OpenStealthConfig& config) noexcept
  {
    if (!config.shadowDashSound) {
      return;
    }
    PlayEmbeddedBlinkWav(blinkInWavId_, kBlinkInWavPath, blinkInHandle_, kBlinkInMaxDurSec, originPos, true);
  }

  void StealthAudio::PlayBlinkArrivalSound(const RE::NiPoint3& arrivalPos, const Domain::OpenStealthConfig& config) noexcept
  {
    if (!config.shadowDashSound) {
      return;
    }
    PlayEmbeddedBlinkWav(blinkOutWavId_, kBlinkOutWavPath, blinkOutHandle_, kBlinkOutMaxDurSec, arrivalPos, false);
  }

  void StealthAudio::PlayAmbushImpactSounds(
    RE::Actor*                       target,
    const Domain::OpenStealthConfig& config,
    bool                             isPairedActive) noexcept
  {
    if (!config.ambushHitSound) {
      return;
    }
    const auto& forms = StealthForms::Get();
    PlaySoundDescriptorAtPos(forms.ambushSneakHitSound, nullptr);
    if (!isPairedActive || config.ambushSlashVfx) {
      auto* slash = forms.ssexSlashSound ? forms.ssexSlashSound : forms.vanillaSlashSound;
      PlaySoundDescriptorAt(slash, target);
    }
  }

  void StealthAudio::PlaySlowMoSound(RE::TESObjectREFR* at) noexcept
  {
    PlaySoundDescriptorAt(StealthForms::Get().slowMoSound, at);
  }

  void StealthAudio::PlayFocusReadySound(const Domain::OpenStealthConfig& config) noexcept
  {
    if (!config.autoFocusReadySound) {
      return;
    }
    auto* audio = RE::BSAudioManager::GetSingleton();
    if (!audio) {
      return;
    }
    RE::BSSoundHandle handle{};
    audio->GetSoundHandleByName(handle, "UIMenuFocus", 0x10u);
    if (!handle.IsValid()) {
      audio->GetSoundHandleByName(handle, "UIMenuOK", 0x10u);
    }
    if (handle.IsValid()) {
      handle.SetVolume(0.55f);
      (void)handle.Play();
    }
  }

  void StealthAudio::PlayDirectionalDashSound(const RE::NiPoint3& pos, const Domain::OpenStealthConfig& config) noexcept
  {
    if (!config.shadowDashSound) {
      return;
    }
    PlayEmbeddedBlinkWav(blinkOutWavId_, kBlinkOutWavPath, blinkOutHandle_, kBlinkOutMaxDurSec, pos, true);
  }

  void StealthAudio::PlayDarkMistSound(const RE::NiPoint3& pos, const Domain::OpenStealthConfig& config) noexcept
  {
    if (!config.shadowDashSound) {
      return;
    }
    auto* audio = RE::BSAudioManager::GetSingleton();
    if (!audio || !blinkWavsInitialized_) {
      return;
    }
    RE::BSSoundHandle handle{};
    audio->GetSoundHandleByFile(handle, blinkInWavId_, 0x1Au, 90u);
    if (handle.IsValid()) {
      handle.SetVolume(0.45f);
      handle.SetPosition(pos);
      (void)handle.Play();
    }
  }

  void StealthAudio::PlayNightBladeActivateSound(
    RE::PlayerCharacter*             player,
    const Domain::OpenStealthConfig& config) noexcept
  {
    if (!config.shadowDashSound || !player) {
      return;
    }
    const auto pos = player->GetPosition();
    PlaySoundDescriptorAtPos(StealthForms::Get().blinkFallbackSound, &pos);
  }

  void StealthAudio::PlayNightBladeSwingSound(const RE::NiPoint3& pos, const Domain::OpenStealthConfig& config) noexcept
  {
    if (!config.ambushHitSound) {
      return;
    }
    PlaySoundDescriptorAtPos(StealthForms::Get().vanillaSlashSound, &pos);
  }

  void StealthAudio::ArmAmbushDuckTail(float seconds) noexcept
  {
    ambushAudioDuckTimer_ = std::max(ambushAudioDuckTimer_, seconds);
  }

  void StealthAudio::UpdateDucking(
    float                            dt,
    const Domain::OpenStealthConfig& config,
    bool                             isShroudActive,
    bool                             inAmbushMotion,
    bool                             inPairedOrPendingStrike) noexcept
  {
    if (ambushAudioDuckTimer_ > 0.0f) {
      ambushAudioDuckTimer_ = std::max(0.0f, ambushAudioDuckTimer_ - dt);
    }

    const bool activeAmbush = inAmbushMotion || ambushAudioDuckTimer_ > 0.0f;

    float targetAmb = 1.0f;
    if (activeAmbush && config.ambushMuteAmbient) {
      targetAmb = 0.0f;
    } else if (isShroudActive) {
      targetAmb = std::clamp(config.shroudAmbientVolume, 0.0f, 1.0f);
    }

    const float targetKm = (inPairedOrPendingStrike && config.ambushMuteKillMoveSound) ? 0.0f : 1.0f;

    bool anyChanged = false;
    auto stepCat    = [dt, &anyChanged](CategoryDuckState& st, RE::BGSSoundCategory* cat, float targetMult) {
      const float clampedTarget = std::clamp(targetMult, 0.0f, 1.0f);
      if (!st.captured && clampedTarget >= 0.999f) {
        st.currentMult = 1.0f;
        return;
      }

      const float speed = (clampedTarget < st.currentMult) ? 16.0f : 3.0f;
      const float step  = speed * dt;
      float       next  = st.currentMult;
      if (clampedTarget < st.currentMult) {
        next = std::max(clampedTarget, st.currentMult - step);
      } else if (clampedTarget > st.currentMult) {
        next = std::min(clampedTarget, st.currentMult + step);
      }

      if (std::fabs(next - st.currentMult) < 1e-4f && st.captured) {
        return;
      }
      if (!cat) {
        return;
      }

      if (!st.captured) {
        st.savedVolume = std::isfinite(cat->volumeMult) ? cat->volumeMult : 1.0f;
        st.captured    = true;
      }

      st.currentMult = next;
      if (st.currentMult >= 0.999f) {
        st.currentMult = 1.0f;
        cat->SetCategoryVolume(st.savedVolume);
        st.captured = false;
      } else {
        cat->SetCategoryVolume(st.savedVolume * st.currentMult);
      }
      anyChanged = true;
    };

    const auto& forms = StealthForms::Get();
    stepCat(duckAmb_, forms.audioCatAmb, targetAmb);
    stepCat(duckAmbr_, forms.audioCatAmbr, targetAmb);
    stepCat(duckKillMove_, forms.audioCatKillMove, targetKm);

    if (anyChanged) {
      if (auto* audio = RE::BSAudioManager::GetSingleton()) {
        audio->ComposeMessage(RE::SOUND_MSG::VolumeChanged);
      }
    }
  }

  void StealthAudio::RestoreAllNow() noexcept
  {
    shroudEnterHandle_.StopAndClear();
    blinkInHandle_.StopAndClear();
    blinkOutHandle_.StopAndClear();

    ambushAudioDuckTimer_ = 0.0f;
    bool anyRestored      = false;
    auto restoreOne       = [&anyRestored](CategoryDuckState& st, RE::BGSSoundCategory* cat) {
      if (!st.captured) {
        st.currentMult = 1.0f;
        return;
      }
      if (cat) {
        cat->SetCategoryVolume(st.savedVolume);
        anyRestored = true;
      }
      st.captured    = false;
      st.currentMult = 1.0f;
    };

    const auto& forms = StealthForms::Get();
    restoreOne(duckAmb_, forms.audioCatAmb);
    restoreOne(duckAmbr_, forms.audioCatAmbr);
    restoreOne(duckKillMove_, forms.audioCatKillMove);

    if (anyRestored) {
      if (auto* audio = RE::BSAudioManager::GetSingleton()) {
        audio->ComposeMessage(RE::SOUND_MSG::VolumeChanged);
      }
    }
  }
}  // namespace SITD::Engine
