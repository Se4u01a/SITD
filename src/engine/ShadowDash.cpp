#include "PCH.h"
#include "engine/ShadowDash.h"

#include "domain/DetectionFormula.h"
#include "engine/PhantomVisualAdapter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace SITD::Engine
{
  namespace
  {
    constexpr float kFovDecayDurationSec  = 0.22f;
    constexpr float kHitstopScale         = 0.03f;
    constexpr float kRecoveryExitDelaySec = 0.18f;
    constexpr float kBackstabTimeoutSec   = 0.85f;
    constexpr float kFaceTrackDurationSec = 0.14f;
    constexpr auto  kShadowAmbushGraphVar = "bSITD_ShadowAmbush";
    constexpr auto  kShadowDashSoundEdid  = "MAGPerkShadowWarriorFire2D";

    struct SlashVfxEntry
    {
      const char* model;
      float       scale;
      float       rollDeg;
      float       pitchDeg;
    };

    // Proven separated Slash Effects X .nif burst (same set used by IssenFramework); no-ops cleanly if uninstalled.
    constexpr std::array<SlashVfxEntry, 6> kSlashVfxEntries = {{
      {"effects\\impacteffects\\AP05\\ssex_StandardSlash.nif", 1.00f, 0.0f, 90.0f},
      {"effects\\impacteffects\\AP05\\ssex_specialslash.nif", 1.00f, 0.0f, 90.0f},
      {"effects\\impacteffects\\AP05\\ssex_SparksSlash.nif", 1.00f, 0.0f, 0.0f},
      {"effects\\impacteffects\\AP05\\ssex_SlashImpact.nif", 0.95f, 0.0f, 0.0f},
      {"effects\\impacteffects\\AP05\\ssex_Sparks.nif", 0.95f, 0.0f, 0.0f},
      {"effects\\impacteffects\\AP05\\ssex_Glow.nif", 0.90f, 0.0f, 0.0f},
    }};

    float SmoothStep(float x) noexcept
    {
      x = std::clamp(x, 0.0f, 1.0f);
      return x * x * (3.0f - 2.0f * x);
    }

    RE::NiMatrix3 SwingRotation(float yaw, float pitch, float roll) noexcept
    {
      RE::NiMatrix3 z{};
      RE::NiMatrix3 x{};
      RE::NiMatrix3 y{};
      const float   cz = std::cos(yaw);
      const float   sz = std::sin(yaw);
      z.entry[0][0]    = cz;
      z.entry[0][1]    = sz;
      z.entry[0][2]    = 0.0f;
      z.entry[1][0]    = -sz;
      z.entry[1][1]    = cz;
      z.entry[1][2]    = 0.0f;
      z.entry[2][0]    = 0.0f;
      z.entry[2][1]    = 0.0f;
      z.entry[2][2]    = 1.0f;

      const float cx = std::cos(pitch);
      const float sx = std::sin(pitch);
      x.entry[0][0]  = 1.0f;
      x.entry[0][1]  = 0.0f;
      x.entry[0][2]  = 0.0f;
      x.entry[1][0]  = 0.0f;
      x.entry[1][1]  = cx;
      x.entry[1][2]  = -sx;
      x.entry[2][0]  = 0.0f;
      x.entry[2][1]  = sx;
      x.entry[2][2]  = cx;

      const float cy = std::cos(roll);
      const float sy = std::sin(roll);
      y.entry[0][0]  = cy;
      y.entry[0][1]  = 0.0f;
      y.entry[0][2]  = sy;
      y.entry[1][0]  = 0.0f;
      y.entry[1][1]  = 1.0f;
      y.entry[1][2]  = 0.0f;
      y.entry[2][0]  = -sy;
      y.entry[2][1]  = 0.0f;
      y.entry[2][2]  = cy;

      return z * x * y;
    }

    void PlaySoundDescriptorAt(RE::BGSSoundDescriptorForm* sound, RE::TESObjectREFR* at)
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

    void PlaySlashSoundAt(RE::TESObjectREFR* at)
    {
      auto* data = RE::TESDataHandler::GetSingleton();
      if (!data) return;

      // Prefer separated Slash Effects X slash sound, fall back to vanilla NPCKillSlash.
      auto* sound = data->LookupForm<RE::BGSSoundDescriptorForm>(0x000802, "separated Slash Effects X.esp");
      if (!sound) {
        sound = data->LookupForm<RE::BGSSoundDescriptorForm>(0x0DAB81, "Skyrim.esm");
      }
      PlaySoundDescriptorAt(sound, at);
    }

    void PlaySlowMoSoundAt(RE::TESObjectREFR* at)
    {
      auto* data = RE::TESDataHandler::GetSingleton();
      if (!data) return;

      // Vanilla VOCShoutFXSlowTimeIn (subtle bass slow-time dip, same sound used by IssenFramework).
      if (auto* sound = data->LookupForm<RE::BGSSoundDescriptorForm>(0x0ADE24, "Skyrim.esm")) {
        PlaySoundDescriptorAt(sound, at);
      }
    }

    void SpawnSlashVfx(RE::PlayerCharacter* player, RE::Actor* target)
    {
      if (!player || !target) return;
      auto* cell = target->GetParentCell();
      if (!cell) return;

      RE::NiPoint3 at = target->GetPosition();
      at.z += 90.0f;
      if (auto* root = target->Get3D()) {
        if (auto* node = root->GetObjectByName("NPC Spine2 [Spn2]")) {
          at = node->world.translate;
        }
      }

      constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
      const float     yaw       = player->GetAngleZ();
      for (const auto& entry : kSlashVfxEntries) {
        const auto rot = SwingRotation(yaw, entry.pitchDeg * kDegToRad, entry.rollDeg * kDegToRad);
        (void)RE::BSTempEffectParticle::Spawn(cell, 1.35f, entry.model, rot, at, entry.scale, 7, nullptr);
      }
    }

    bool CastClearRay(
      RE::bhkWorld*       world,
      const RE::NiPoint3& fromWorld,
      const RE::NiPoint3& toWorld,
      RE::Actor*          ignoreA,
      RE::Actor*          ignoreB,
      float&              outHitFraction)
    {
      outHitFraction = 1.0f;
      if (!world) {
        return true;
      }

      const float worldScale = RE::bhkWorld::GetWorldScale();

      RE::bhkPickData pick{};
      pick.rayInput.from = RE::hkVector4(fromWorld.x * worldScale, fromWorld.y * worldScale, fromWorld.z * worldScale, 0.0f);
      pick.rayInput.to   = RE::hkVector4(toWorld.x * worldScale, toWorld.y * worldScale, toWorld.z * worldScale, 0.0f);
      pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
      pick.ray = pick.rayInput.to - pick.rayInput.from;

      {
        RE::BSReadLockGuard lock(world->worldLock);
        world->PickObject(pick);
      }

      if (!pick.rayOutput.HasHit() || !pick.rayOutput.rootCollidable) {
        return true;
      }

      if (const auto* hitRef = RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable)) {
        if (hitRef == ignoreA || hitRef == ignoreB) {
          return true;
        }
      }

      outHitFraction = std::clamp(pick.rayOutput.hitFraction, 0.0f, 1.0f);
      return false;
    }

    bool HasClearSegment(
      RE::bhkWorld*       world,
      const RE::NiPoint3& fromWorld,
      const RE::NiPoint3& toWorld,
      RE::Actor*          ignoreA,
      RE::Actor*          ignoreB)
    {
      float hitFrac = 1.0f;
      return CastClearRay(world, fromWorld, toWorld, ignoreA, ignoreB, hitFrac);
    }

    bool SampleGroundForDash(
      RE::bhkWorld* world,
      float         x,
      float         y,
      float         refZ,
      float&        outZ)
    {
      if (!world) {
        outZ = refZ;
        return true;
      }

      const float worldScale = RE::bhkWorld::GetWorldScale();
      const float fromZ      = refZ + 70.0f;
      const float toZ        = refZ - 90.0f;

      RE::bhkPickData pick{};
      pick.rayInput.from = RE::hkVector4(x * worldScale, y * worldScale, fromZ * worldScale, 0.0f);
      pick.rayInput.to   = RE::hkVector4(x * worldScale, y * worldScale, toZ * worldScale, 0.0f);
      pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
      pick.ray = pick.rayInput.to - pick.rayInput.from;

      {
        RE::BSReadLockGuard lock(world->worldLock);
        world->PickObject(pick);
      }

      if (!pick.rayOutput.HasHit()) {
        return false;
      }

      const float hitZ = fromZ + (toZ - fromZ) * pick.rayOutput.hitFraction;
      if (!std::isfinite(hitZ) || std::fabs(hitZ - refZ) > 75.0f) {
        return false;
      }

      outZ = hitZ + 2.0f;
      return true;
    }

    bool ProbeSafeDestination(
      RE::bhkWorld*       world,
      const RE::NiPoint3& playerPos,
      const RE::NiPoint3& targetPos,
      const Domain::Vec3& candidate,
      RE::Actor*          player,
      RE::Actor*          target,
      RE::NiPoint3&       outPos)
    {
      if (!std::isfinite(candidate.x) || !std::isfinite(candidate.y) || !std::isfinite(candidate.z)) {
        return false;
      }

      const RE::NiPoint3 targetWaist{targetPos.x, targetPos.y, targetPos.z + 45.0f};
      const RE::NiPoint3 candWaist{candidate.x, candidate.y, targetPos.z + 45.0f};
      if (!HasClearSegment(world, targetWaist, candWaist, player, target)) {
        return false;
      }

      const RE::NiPoint3 targetChest{targetPos.x, targetPos.y, targetPos.z + 90.0f};
      const RE::NiPoint3 candChest{candidate.x, candidate.y, targetPos.z + 90.0f};
      if (!HasClearSegment(world, targetChest, candChest, player, target)) {
        return false;
      }

      const RE::NiPoint3 playerChest{playerPos.x, playerPos.y, playerPos.z + 70.0f};
      if (!HasClearSegment(world, playerChest, candChest, player, target)) {
        return false;
      }

      float groundZ = targetPos.z;
      if (!SampleGroundForDash(world, candidate.x, candidate.y, targetPos.z, groundZ)) {
        return false;
      }

      const RE::NiPoint3 lowPt{candidate.x, candidate.y, groundZ + 25.0f};
      const RE::NiPoint3 highPt{candidate.x, candidate.y, groundZ + 120.0f};
      if (!HasClearSegment(world, lowPt, highPt, player, target)) {
        return false;
      }

      outPos = RE::NiPoint3{candidate.x, candidate.y, groundZ};
      return true;
    }

    void ApplyPlayerYawAndCamera(RE::PlayerCharacter* player, float yawRad)
    {
      player->SetAngle(RE::NiPoint3{player->GetAngleX(), 0.0f, yawRad});
      if (auto* cam = RE::PlayerCamera::GetSingleton(); cam && cam->IsInThirdPerson()) {
        if (auto* tps = static_cast<RE::ThirdPersonState*>(cam->currentState.get()); tps && !tps->freeRotationEnabled) {
          tps->freeRotation.x = 0.0f;
        }
        cam->UpdateYaw();
      }
    }
  }  // namespace

  void ShadowDash::SetCollisions(RE::PlayerCharacter* player, bool off) noexcept
  {
    if (off == collisionsOff_ || !player) {
      return;
    }
    auto* controller = player->GetCharController();
    if (!controller) {
      return;
    }

    if (off) {
      hadNoCharCollisions_ = controller->flags.all(RE::CHARACTER_FLAGS::kNoCharacterCollisions);
      hadNotPushable_      = controller->flags.all(RE::CHARACTER_FLAGS::kNotPushable);
      controller->flags.set(RE::CHARACTER_FLAGS::kNoCharacterCollisions);
      controller->flags.set(RE::CHARACTER_FLAGS::kNotPushable);
    } else {
      if (!hadNoCharCollisions_) {
        controller->flags.reset(RE::CHARACTER_FLAGS::kNoCharacterCollisions);
      }
      if (!hadNotPushable_) {
        controller->flags.reset(RE::CHARACTER_FLAGS::kNotPushable);
      }
    }
    collisionsOff_ = off;
  }

  void ShadowDash::SetFade(RE::PlayerCharacter* player, float fade) noexcept
  {
    if (!player) return;
    for (const bool fp : {false, true}) {
      if (auto* root = player->Get3D(fp)) {
        if (auto* node = root->AsFadeNode()) {
          node->GetRuntimeData().currentFade = fade;
        }
      }
    }
  }

  void ShadowDash::SetFovOffset(float desiredOffset) noexcept
  {
    const float safeDesired = std::isfinite(desiredOffset) ? std::clamp(desiredOffset, 0.0f, 30.0f) : 0.0f;
    const float delta       = safeDesired - fovApplied_;
    if (std::fabs(delta) < 1e-4f) {
      return;
    }

    if (auto* cam = RE::PlayerCamera::GetSingleton()) {
      auto& rd2 = cam->GetRuntimeData2();
      rd2.worldFOV += delta;
      rd2.firstPersonFOV += delta;
    }
    fovApplied_ = safeDesired;
  }

  void ShadowDash::RestoreFovOffset() noexcept
  {
    SetFovOffset(0.0f);
    fovPeak_         = 0.0f;
    fovDecaying_     = false;
    fovDecayStart_   = 0.0f;
    fovDecayElapsed_ = 0.0f;
  }

  void ShadowDash::ApplyWeaponSpeed(RE::PlayerCharacter* player, float mult) noexcept
  {
    RestoreWeaponSpeed(player);
    if (!player || !std::isfinite(mult) || std::fabs(mult - 1.0f) < 0.01f) {
      return;
    }

    auto* av = player->AsActorValueOwner();
    if (!av) return;

    const float current  = av->GetActorValue(RE::ActorValue::kWeaponSpeedMult);
    const float normal   = (std::isfinite(current) && current > 0.0f) ? current : 1.0f;
    const float target   = normal * std::clamp(mult, 0.5f, 3.5f);
    weaponSpeedDelta_    = target - current;
    weaponSpeedGraphVal_ = target;
    weaponSpeedTimer_    = 0.70f;

    av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kWeaponSpeedMult, weaponSpeedDelta_);
    (void)player->SetGraphVariableFloat("weaponSpeedMult", target);
  }

  void ShadowDash::RestoreWeaponSpeed(RE::PlayerCharacter* player) noexcept
  {
    weaponSpeedTimer_ = 0.0f;
    if (std::fabs(weaponSpeedDelta_) < 1e-4f) {
      weaponSpeedDelta_ = 0.0f;
      return;
    }

    auto* targetPlayer = player ? player : RE::PlayerCharacter::GetSingleton();
    if (targetPlayer) {
      if (auto* av = targetPlayer->AsActorValueOwner()) {
        av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kWeaponSpeedMult, -weaponSpeedDelta_);
        const float restored = av->GetActorValue(RE::ActorValue::kWeaponSpeedMult);
        (void)targetPlayer->SetGraphVariableFloat("weaponSpeedMult", restored > 0.0f ? restored : 1.0f);
      }
    }
    weaponSpeedDelta_    = 0.0f;
    weaponSpeedGraphVal_ = 1.0f;
  }

  void ShadowDash::SendBackstabEvent(RE::PlayerCharacter* player, const std::string& eventName) noexcept
  {
    if (!player) return;

    if (std::fabs(weaponSpeedDelta_) > 1e-4f) {
      (void)player->SetGraphVariableFloat("weaponSpeedMult", weaponSpeedGraphVal_);
    }

    bool started = false;
    if (!eventName.empty()) {
      started = player->NotifyAnimationGraph(RE::BSFixedString(eventName));
    }
    if (!started && eventName != "attackStart") {
      started = player->NotifyAnimationGraph("attackStart");
    }

    if (std::fabs(weaponSpeedDelta_) > 1e-4f) {
      (void)player->SetGraphVariableFloat("weaponSpeedMult", weaponSpeedGraphVal_);
    }

    logger::debug("ShadowDash backstab strike event '{}' {}", eventName, started ? "started" : "rejected");
  }

  void ShadowDash::StartSlowMo(RE::PlayerCharacter* player, const Domain::OpenStealthConfig& config) noexcept
  {
    if (!config.ambushSlowMo || config.ambushSlowWorld >= 0.99f) {
      return;
    }
    auto* vats = RE::VATS::GetSingleton();
    if (!vats || vats->mode != RE::VATS::VATS_MODE::kNone) {
      return;
    }

    slowActive_       = true;
    slowWorldTarget_  = std::clamp(config.ambushSlowWorld, 0.05f, 1.0f);
    slowPlayerTarget_ = std::clamp(config.ambushSlowPlayer, 0.20f, 2.0f);
    slowHoldSec_      = std::clamp(config.ambushSlowHold, 0.0f, 2.0f);
    slowEaseOutSec_   = std::clamp(config.ambushSlowEaseOut, 0.0f, 2.0f);
    slowReleaseStart_ = Clock::now();
    slowLastWorld_    = slowWorldTarget_;

    vats->SetMagicTimeSlowdown(slowWorldTarget_, slowPlayerTarget_);

    if (config.shadowDashSound) {
      PlaySlowMoSoundAt(player);
    }
    logger::debug(
      "ShadowDash cinematic slow-mo started (world={:.2f}x, player={:.2f}x, hold={:.2f}s, easeOut={:.2f}s)",
      slowWorldTarget_,
      slowPlayerTarget_,
      slowHoldSec_,
      slowEaseOutSec_);
  }

  void ShadowDash::UpdateSlowMo(bool holding) noexcept
  {
    auto* vats = RE::VATS::GetSingleton();
    const auto now = Clock::now();

    if (hitstopActive_) {
      if (now >= hitstopUntil_) {
        hitstopActive_ = false;
        if (!slowActive_ && vats && std::fabs(vats->magicTimeSlowdown - kHitstopScale) < 1e-3f) {
          vats->SetMagicTimeSlowdown(0.0f, 1.0f);
        }
      } else {
        if (vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
          vats->SetMagicTimeSlowdown(kHitstopScale, kHitstopScale);
          slowLastWorld_ = kHitstopScale;
        }
        if (slowActive_) {
          slowReleaseStart_ = now;
        }
        return;
      }
    }

    if (!slowActive_) {
      return;
    }

    if (!vats || vats->mode != RE::VATS::VATS_MODE::kNone) {
      slowActive_ = false;
      return;
    }

    if (std::fabs(vats->magicTimeSlowdown - slowLastWorld_) > 2e-3f) {
      if (!holding) {
        slowActive_ = false;
        return;
      }
    }

    if (holding) {
      slowReleaseStart_ = now;
      vats->SetMagicTimeSlowdown(slowWorldTarget_, slowPlayerTarget_);
      slowLastWorld_ = slowWorldTarget_;
      return;
    }

    const float elapsed = std::chrono::duration<float>(now - slowReleaseStart_).count();
    const float total   = slowHoldSec_ + slowEaseOutSec_;
    if (elapsed >= total) {
      EndSlowMoAndHitstop();
      return;
    }

    float k = 1.0f;
    if (elapsed >= slowHoldSec_) {
      k = (slowEaseOutSec_ > 1e-4f) ? (1.0f - SmoothStep((elapsed - slowHoldSec_) / slowEaseOutSec_)) : 0.0f;
    }

    const float worldScale  = std::lerp(1.0f, slowWorldTarget_, k);
    const float playerScale = std::lerp(1.0f, slowPlayerTarget_, k);
    vats->SetMagicTimeSlowdown(worldScale, playerScale);
    slowLastWorld_ = worldScale;
  }

  void ShadowDash::EndSlowMoAndHitstop() noexcept
  {
    const bool hadAny = slowActive_ || hitstopActive_;
    slowActive_       = false;
    hitstopActive_    = false;
    if (!hadAny) {
      return;
    }

    if (auto* vats = RE::VATS::GetSingleton(); vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
      if (std::fabs(vats->magicTimeSlowdown - slowLastWorld_) < 2e-3f ||
          std::fabs(vats->magicTimeSlowdown - kHitstopScale) < 2e-3f) {
        vats->SetMagicTimeSlowdown(0.0f, 1.0f);
      }
    }
    slowLastWorld_ = 0.0f;
  }

  void ShadowDash::Reset(RE::PlayerCharacter* player) noexcept
  {
    active_             = false;
    suppressMidDashHit_ = false;
    targetFormId_       = 0u;
    startPos_           = {};
    prevPos_            = {};
    offsetFromTarget_   = {};
    elapsed_            = 0.0f;
    duration_           = 0.14f;
    pendingBackstab_    = false;
    deferredBackstabEvent_.clear();
    faceTrackTimer_    = 0.0f;
    recoveryExitTimer_ = -1.0f;

    EndSlowMoAndHitstop();
    RestoreWeaponSpeed(player);
    RestoreFovOffset();
    if (vanished_) {
      SetFade(player, 1.0f);
      vanished_ = false;
    }
    SetCollisions(player, false);

    if (graphVarActive_ && player) {
      (void)player->SetGraphVariableBool(kShadowAmbushGraphVar, false);
    }
    graphVarActive_ = false;
  }

  bool ShadowDash::Start(
    RE::PlayerCharacter*             player,
    const Domain::Command&           cmd,
    const Domain::OpenStealthConfig& config,
    PhantomVisualAdapter*            phantom)
  {
    Reset(player);

    if (!config.enableShadowDash || !player || player->IsDead() || cmd.dashTargetFormId == 0u || !cmd.dashPlan.shouldDash) {
      return false;
    }

    auto* target = RE::TESForm::LookupByID<RE::Actor>(cmd.dashTargetFormId);
    if (!target || target == player || target->IsDead() || target->IsDisabled() || !target->Is3DLoaded()) {
      return false;
    }

    auto* playerCell = player->GetParentCell();
    auto* targetCell = target->GetParentCell();
    if (!playerCell || !targetCell) {
      return false;
    }
    if (playerCell->IsInteriorCell() && playerCell != targetCell) {
      return false;
    }
    if (!playerCell->IsInteriorCell() && player->GetWorldspace() != target->GetWorldspace()) {
      return false;
    }

    const RE::NiPoint3 playerPos = player->GetPosition();
    const RE::NiPoint3 targetPos = target->GetPosition();
    const float        liveDist  = playerPos.GetDistance(targetPos);
    const float        maxDist   = std::max(config.shadowDashMaxDistance, cmd.dashPlan.effectiveMaxDistance);
    if (!std::isfinite(liveDist) || liveDist > maxDist * 1.15f || liveDist <= config.shadowDashStopOffset * 0.85f) {
      return false;
    }

    const float shiftX = targetPos.x - cmd.dashTargetPosition.x;
    const float shiftY = targetPos.y - cmd.dashTargetPosition.y;
    const float shiftZ = targetPos.z - cmd.dashTargetPosition.z;

    const Domain::Vec3 primary{
      cmd.dashPlan.primaryDestination.x + shiftX,
      cmd.dashPlan.primaryDestination.y + shiftY,
      cmd.dashPlan.primaryDestination.z + shiftZ,
    };
    const Domain::Vec3 fallback{
      cmd.dashPlan.fallbackDestination.x + shiftX,
      cmd.dashPlan.fallbackDestination.y + shiftY,
      cmd.dashPlan.fallbackDestination.z + shiftZ,
    };

    RE::bhkWorld* world = playerCell->GetbhkWorld();

    RE::NiPoint3 dest{};
    bool         usedPrimary = false;
    bool         foundSafe   = ProbeSafeDestination(world, playerPos, targetPos, primary, player, target, dest);
    if (foundSafe) {
      usedPrimary = true;
    } else {
      foundSafe = ProbeSafeDestination(world, playerPos, targetPos, fallback, player, target, dest);
    }

    if (!foundSafe) {
      logger::debug(
        "ShadowDash skipped: neither primary nor fallback destination was clear around '{}' (0x{:08X})",
        target->GetName(),
        target->GetFormID());
      return false;
    }

    const float dashDist = playerPos.GetDistance(dest);
    const float safeSpd  = std::max(400.0f, config.shadowDashSpeed);

    active_             = true;
    suppressMidDashHit_ = config.ambushBackstabAnim;
    targetFormId_       = cmd.dashTargetFormId;
    startPos_           = playerPos;
    prevPos_            = playerPos;
    offsetFromTarget_   = RE::NiPoint3{dest.x - targetPos.x, dest.y - targetPos.y, dest.z - targetPos.z};
    elapsed_            = 0.0f;
    duration_           = std::clamp(dashDist / safeSpd, 0.09f, 0.22f);
    fovPeak_            = config.shadowDashFovBoost;
    fovDecaying_        = false;

    // 1. Cancel premature far-away swing so we don't invisibly clip the enemy mid-flight;
    //    we will deliver a clean cinematic backstab animation right after arriving behind them!
    if (config.ambushBackstabAnim) {
      (void)player->NotifyAnimationGraph("attackStop");
    }

    // 2. Disable character-to-character collisions so the player slices cleanly THROUGH the enemy.
    SetCollisions(player, true);

    // 3. Spawn single-request GhostTrails burst at full world speed (1.0x) so all silhouettes lay evenly along the dash.
    if (phantom) {
      phantom->SpawnDashTrail(player, config);
    }

    // 4. Vanish player via BSFadeNode::currentFade = 0.0f (GhostTrails clones stay crisp & luminous!).
    if (config.shadowDashDissolveAlpha < 0.99f) {
      vanished_ = true;
      SetFade(player, config.shadowDashDissolveAlpha <= 0.05f ? 0.0f : config.shadowDashDissolveAlpha);
    }

    // 5. Play vanilla Shadow Warrior vanish sound effect.
    if (config.shadowDashSound) {
      RE::PlaySound(kShadowDashSoundEdid);
    }

    // 6. Expose OAR-ready graph variable for custom lunge/backstab animations.
    (void)player->SetGraphVariableBool(kShadowAmbushGraphVar, true);
    graphVarActive_ = true;

    logger::info(
      "ShadowDash through-rush started toward '{}' (0x{:08X}): dist={:.0f}, duration={:.2f}s, usedPrimary={}, slowMo={}, backstabAnim={}",
      target->GetName(),
      target->GetFormID(),
      dashDist,
      duration_,
      usedPrimary,
      config.ambushSlowMo,
      config.ambushBackstabAnim);
    return true;
  }

  void ShadowDash::OnAmbushImpact(
    RE::PlayerCharacter*             player,
    RE::Actor*                       target,
    const Domain::OpenStealthConfig& config)
  {
    if (!player || !target) return;

    // Release slow-mo hold so post-impact hold + smooth ease-out now begins.
    pendingBackstab_ = false;
    faceTrackTimer_  = 0.0f;

    // 1. Separated Slash Effects X multi-layer slash burst (no-op if mod is absent).
    if (config.ambushSlashVfx) {
      SpawnSlashVfx(player, target);
    }

    // 2. Crisp slash impact sound.
    if (config.shadowDashSound) {
      PlaySlashSoundAt(target);
    }

    // 3. Visceral impact camera shake.
    RE::ShakeCamera(0.22f, target->GetPosition(), 0.16f);

    // 4. Issen-style real-time hitstop micro-freeze on impact (pauses both world & player cleanly, then resumes slow-mo hold).
    if (config.ambushHitstop > 0.005f) {
      if (auto* vats = RE::VATS::GetSingleton(); vats && vats->mode == RE::VATS::VATS_MODE::kNone) {
        hitstopActive_ = true;
        hitstopUntil_  = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                         std::chrono::duration<float>(config.ambushHitstop));
        vats->SetMagicTimeSlowdown(kHitstopScale, kHitstopScale);
        slowLastWorld_ = kHitstopScale;
        if (slowActive_) {
          slowReleaseStart_ = Clock::now();
        }
      }
    } else if (slowActive_) {
      slowReleaseStart_ = Clock::now();
    }

    // 5. Trim trailing swing recovery shortly after impact (IssenFramework ReleasePlayer pattern).
    recoveryExitTimer_ = kRecoveryExitDelaySec;
  }

  void ShadowDash::Tick(
    RE::PlayerCharacter*             player,
    float                            dt,
    const Domain::OpenStealthConfig& config,
    PhantomVisualAdapter*            /*phantom*/,
    bool                             isAmbushWindowOpen)
  {
    // Safety timeout on pending arrival backstab so slow-mo never hangs if target teleports or player whiffs.
    if (pendingBackstab_ && (Clock::now() >= backstabDeadline_ || !isAmbushWindowOpen)) {
      pendingBackstab_ = false;
    }

    // Real-time VATS slow-motion & hitstop envelope MUST run on steady_clock regardless of tiny game dt!
    UpdateSlowMo(/*holding=*/pendingBackstab_);

    if (!std::isfinite(dt) || dt <= 0.0f) {
      return;
    }

    // Dispatch a backstab animation event deferred 1 frame past attackStop.
    if (!deferredBackstabEvent_.empty() && player) {
      const std::string ev = std::move(deferredBackstabEvent_);
      deferredBackstabEvent_.clear();
      SendBackstabEvent(player, ev);
    }

    // Keep temporary WeaponSpeedMult active only for the arrival backstab animation.
    if (weaponSpeedTimer_ > 0.0f) {
      weaponSpeedTimer_ -= dt;
      if (weaponSpeedTimer_ <= 0.0f) {
        RestoreWeaponSpeed(player);
      }
    }

    // Brief target-facing lock during backstab windup so the arrival dagger slash reliably connects.
    if (faceTrackTimer_ > 0.0f && player && !active_) {
      faceTrackTimer_ -= dt;
      if (auto* target = RE::TESForm::LookupByID<RE::Actor>(targetFormId_); target && !target->IsDead() && target->Is3DLoaded()) {
        const auto p = player->GetPosition();
        const auto t = target->GetPosition();
        const float yaw = Domain::ComputeHeadingYaw(Domain::Vec3{p.x, p.y, p.z}, Domain::Vec3{t.x, t.y, t.z});
        ApplyPlayerYawAndCamera(player, yaw);
      }
    }

    // Fast post-ambush recovery cut so control returns crisply to the player.
    if (recoveryExitTimer_ >= 0.0f) {
      recoveryExitTimer_ -= dt;
      if (recoveryExitTimer_ <= 0.0f) {
        recoveryExitTimer_ = -1.0f;
        RestoreWeaponSpeed(player);
        if (player) {
          if (const auto* state = player->AsActorState();
              state && state->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone) {
            (void)player->NotifyAnimationGraph("attackStop");
          }
        }
      }
    }

    // Smooth post-arrival FOV ease-back and OAR graph variable cleanup.
    if (!active_) {
      if (fovDecaying_) {
        fovDecayElapsed_ += dt;
        const float u     = std::clamp(fovDecayElapsed_ / kFovDecayDurationSec, 0.0f, 1.0f);
        const float inv   = 1.0f - u;
        const float eased = inv * inv * inv;
        SetFovOffset(fovDecayStart_ * eased);
        if (u >= 1.0f) {
          RestoreFovOffset();
        }
      }
      if (graphVarActive_ && !isAmbushWindowOpen && !pendingBackstab_ && player) {
        (void)player->SetGraphVariableBool(kShadowAmbushGraphVar, false);
        graphVarActive_ = false;
      }
      return;
    }

    if (!player || player->IsDead()) {
      Reset(player);
      return;
    }

    auto* target = RE::TESForm::LookupByID<RE::Actor>(targetFormId_);
    if (!target || target->IsDead() || target->IsDisabled() || !target->Is3DLoaded()) {
      Reset(player);
      return;
    }

    auto* playerCell = player->GetParentCell();
    auto* targetCell = target->GetParentCell();
    if (!playerCell || !targetCell || (playerCell->IsInteriorCell() && playerCell != targetCell)) {
      Reset(player);
      return;
    }

    elapsed_ += dt;
    const float t     = std::clamp(elapsed_ / std::max(0.05f, duration_), 0.0f, 1.0f);
    const float inv   = 1.0f - t;
    const float eased = 1.0f - (inv * inv * inv);

    if (vanished_) {
      SetFade(player, config.shadowDashDissolveAlpha <= 0.05f ? 0.0f : config.shadowDashDissolveAlpha);
    }

    if (fovPeak_ > 0.01f) {
      const float fovRamp = std::sin(std::numbers::pi_v<float> * 0.5f * t);
      SetFovOffset(fovPeak_ * fovRamp);
    }

    const RE::NiPoint3 targetPos = target->GetPosition();
    const RE::NiPoint3 endPos{
      targetPos.x + offsetFromTarget_.x,
      targetPos.y + offsetFromTarget_.y,
      targetPos.z + offsetFromTarget_.z,
    };

    // Straight-line Issen through-rush directly through the target's space to behind their back!
    float desX = startPos_.x + (endPos.x - startPos_.x) * eased;
    float desY = startPos_.y + (endPos.y - startPos_.y) * eased;
    float desZ = startPos_.z + (endPos.z - startPos_.z) * eased;

    RE::bhkWorld*      world       = playerCell->GetbhkWorld();
    bool               hitObstacle = false;
    float              hitFraction = 1.0f;
    const RE::NiPoint3 rayFrom{prevPos_.x, prevPos_.y, prevPos_.z + 65.0f};
    const RE::NiPoint3 rayTo{desX, desY, desZ + 65.0f};
    if (!CastClearRay(world, rayFrom, rayTo, player, target, hitFraction)) {
      const float safeFrac = std::max(0.0f, hitFraction * 0.80f);
      desX                 = prevPos_.x + (desX - prevPos_.x) * safeFrac;
      desY                 = prevPos_.y + (desY - prevPos_.y) * safeFrac;
      hitObstacle          = true;
    }

    float snappedZ = desZ;
    if (SampleGroundForDash(world, desX, desY, desZ, snappedZ)) {
      desZ = snappedZ;
    }

    const RE::NiPoint3 stepPos{desX, desY, desZ};
    player->SetPosition(stepPos, true);
    prevPos_ = stepPos;

    const bool finished = (t >= 1.0f) || hitObstacle;
    if (finished) {
      active_             = false;
      suppressMidDashHit_ = false;

      // Turn to face target's back cleanly (looking straight through the target at our suspended GhostTrails streak!).
      const Domain::Vec3 stepVec{stepPos.x, stepPos.y, stepPos.z};
      const Domain::Vec3 targetVec{targetPos.x, targetPos.y, targetPos.z};
      const float        facingYaw = Domain::ComputeHeadingYaw(stepVec, targetVec);
      ApplyPlayerYawAndCamera(player, facingYaw);

      // Restore collisions & sharply rematerialize player behind the target.
      SetCollisions(player, false);
      if (vanished_) {
        SetFade(player, 1.0f);
        vanished_ = false;
      }

      RE::ShakeCamera(0.10f, stepPos, 0.10f);

      if (fovApplied_ > 0.01f) {
        fovDecaying_     = true;
        fovDecayStart_   = fovApplied_;
        fovDecayElapsed_ = 0.0f;
      }

      // Engage cinematic VATS slow-motion right on arrival behind the enemy (freezes both enemy & GhostTrails streak!).
      if (config.ambushSlowMo) {
        StartSlowMo(player, config);
      }

      // Deliver fast cinematic backstab strike animation from behind (no instant killmove; real Skyrim/Requiem damage!).
      if (isAmbushWindowOpen && config.ambushBackstabAnim) {
        ApplyWeaponSpeed(player, config.ambushAnimSpeed);
        pendingBackstab_  = true;
        backstabDeadline_ = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                             std::chrono::duration<float>(kBackstabTimeoutSec));
        faceTrackTimer_   = kFaceTrackDurationSec;

        const auto* state     = player->AsActorState();
        const bool  attacking = state && state->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone;
        if (attacking && player->NotifyAnimationGraph("attackStop")) {
          deferredBackstabEvent_ = config.ambushAnimEvent;
        } else {
          SendBackstabEvent(player, config.ambushAnimEvent);
        }
      } else if (isAmbushWindowOpen) {
        if (const auto* state = player->AsActorState()) {
          const auto atkState = state->GetAttackState();
          if (atkState == RE::ATTACK_STATE_ENUM::kNone || atkState == RE::ATTACK_STATE_ENUM::kFollowThrough) {
            (void)player->NotifyAnimationGraph("attackStart");
          }
        }
      }
    }
  }
}  // namespace SITD::Engine
