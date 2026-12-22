#include "PCH.h"
#include "engine/LightSensor.h"

#include "domain/DetectionFormula.h"
#include "engine/HavokRayQueries.h"

#include "RE/B/BSLight.h"
#include "RE/B/BSShaderManager.h"
#include "RE/B/BSShadowLight.h"
#include "RE/N/NiLight.h"
#include "RE/S/ShadowSceneNode.h"
#include "RE/T/TESObjectLIGH.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace SITD::Engine
{
  namespace
  {
    struct LightCandidate
    {
      const void*  key{nullptr};
      Domain::Vec3 pos{};
      float        radius{0.0f};
      float        intensity{0.0f};
      float        sortScore{0.0f};
    };

    bool IsFiniteVec3(const RE::NiPoint3& p) noexcept
    {
      return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    }

    float DistSq(const Domain::Vec3& a, const Domain::Vec3& b) noexcept
    {
      const float dx = b.x - a.x;
      const float dy = b.y - a.y;
      const float dz = b.z - a.z;
      return dx * dx + dy * dy + dz * dz;
    }

    bool IsCarriedLight(const RE::TESForm* form) noexcept
    {
      if (!form) {
        return false;
      }
      if (const auto* lightForm = form->As<RE::TESObjectLIGH>()) {
        return lightForm->CanBeCarried();
      }
      return false;
    }
  }  // namespace

  bool LightSensor::IsPlayerHoldingTorch(const RE::PlayerCharacter* player) noexcept
  {
    if (!player) {
      return false;
    }
    return IsCarriedLight(player->GetEquippedObject(true)) || IsCarriedLight(player->GetEquippedObject(false));
  }

  void LightSensor::Reset()
  {
    losCache_.clear();
  }

  void LightSensor::Scan(
    RE::PlayerCharacter*                  player,
    float                                 dt,
    const Domain::OpenStealthConfig&      config,
    std::vector<Domain::LightZoneSample>& outZones)
  {
    outZones.clear();
    if (!player) {
      return;
    }

    const float safeDt = (std::isfinite(dt) && dt > 0.0f) ? dt : 0.0f;
    for (auto& [key, entry] : losCache_) {
      entry.age += safeDt;
      entry.seen = false;
    }

    auto* ssn = RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
    if (!ssn) {
      losCache_.clear();
      return;
    }

    const auto&        rt = ssn->GetRuntimeData();
    const RE::NiPoint3 pPosRaw = player->GetPosition();
    const Domain::Vec3 playerPos{pPosRaw.x, pPosRaw.y, pPosRaw.z};

    std::unordered_set<const RE::BSLight*> visited;
    std::vector<LightCandidate>            candidates;
    visited.reserve(rt.activeLights.size() + rt.activeShadowLights.size());
    candidates.reserve(32u);

    auto inspectLight = [&](RE::BSLight* bsLight, bool isShadowArray) {
      if (!bsLight) {
        return;
      }
      if (bsLight == rt.sunLight || bsLight == rt.cloudLight ||
          static_cast<const void*>(bsLight) == static_cast<const void*>(rt.sunShadowDirLight)) {
        return;
      }
      if (!visited.insert(bsLight).second) {
        return;
      }
      if (bsLight->ambientLight) {
        return;
      }
      if (isShadowArray) {
        auto* shadowLight = static_cast<RE::BSShadowLight*>(bsLight);
        if (shadowLight->GetIsDirectionalLight()) {
          return;
        }
      } else if (!bsLight->pointLight) {
        return;
      }

      RE::NiLight* niLight = bsLight->light.get();
      if (!niLight || niLight->GetAppCulled()) {
        return;
      }

      const auto& lrt       = niLight->GetLightRuntimeData();
      const float rawRadius = std::max({lrt.radius.x, lrt.radius.y, lrt.radius.z});
      if (!std::isfinite(rawRadius) || rawRadius < config.lightMinSourceRadius ||
          rawRadius > config.lightMaxSourceRadius) {
        return;
      }
      if (!std::isfinite(lrt.fade) || lrt.fade <= 0.0f) {
        return;
      }

      const float luma = 0.2126f * std::max(0.0f, lrt.diffuse.red) + 0.7152f * std::max(0.0f, lrt.diffuse.green) +
                         0.0722f * std::max(0.0f, lrt.diffuse.blue);
      const float dimmer = bsLight->lodFade ? std::clamp(bsLight->lodDimmer, 0.0f, 1.0f) : 1.0f;
      const float intensity = luma * lrt.fade * dimmer;
      if (!std::isfinite(intensity) || intensity < config.lightMinIntensity) {
        return;
      }

      RE::NiPoint3 posRaw = niLight->world.translate;
      const bool   niZero = (std::fabs(posRaw.x) < 1e-3f && std::fabs(posRaw.y) < 1e-3f && std::fabs(posRaw.z) < 1e-3f);
      if (!IsFiniteVec3(posRaw) || niZero) {
        posRaw = bsLight->worldTranslate;
      }
      if (!IsFiniteVec3(posRaw)) {
        return;
      }

      const Domain::Vec3 lightPos{posRaw.x, posRaw.y, posRaw.z};
      const float        zoneRadius = rawRadius * config.lightZoneRadiusScale;
      if (!std::isfinite(zoneRadius) || zoneRadius <= 1.0f) {
        return;
      }

      const float dist = Domain::Distance3D(playerPos, lightPos);
      if (!std::isfinite(dist) || dist > (config.scanRadius + zoneRadius)) {
        return;
      }

      // Merge stacked/twin flames within 40u so they don't consume extra GPU slots.
      for (auto& existing : candidates) {
        if (DistSq(existing.pos, lightPos) <= kMergeDistanceSq) {
          existing.radius    = std::max(existing.radius, zoneRadius);
          existing.intensity = std::max(existing.intensity, intensity);
          existing.sortScore = std::min(existing.sortScore, dist - existing.radius);
          return;
        }
      }

      candidates.push_back(LightCandidate{
        .key       = bsLight,
        .pos       = lightPos,
        .radius    = zoneRadius,
        .intensity = intensity,
        .sortScore = dist - zoneRadius,
      });
    };

    for (const auto& lightPtr : rt.activeLights) {
      inspectLight(lightPtr.get(), false);
    }
    for (const auto& shadowPtr : rt.activeShadowLights) {
      inspectLight(shadowPtr.get(), true);
    }

    if (candidates.size() > 1u) {
      std::sort(candidates.begin(), candidates.end(), [](const LightCandidate& a, const LightCandidate& b) {
        return a.sortScore < b.sortScore;
      });
    }
    if (candidates.size() > kMaxOutputZones) {
      candidates.resize(kMaxOutputZones);
    }

    auto*               parentCell   = player->GetParentCell();
    RE::bhkWorld*       world        = parentCell ? parentCell->GetbhkWorld() : nullptr;
    const float         playerHeight = std::clamp(player->GetHeight(), 50.0f, 220.0f);
    const RE::NiPoint3  playerChest{playerPos.x, playerPos.y, playerPos.z + playerHeight * 0.55f};
    std::uint32_t       raysUsed = 0u;

    outZones.reserve(candidates.size());
    for (const auto& cand : candidates) {
      const float dist   = Domain::Distance3D(playerPos, cand.pos);
      bool        hasLOS = true;

      if (dist <= (cand.radius + kLosQueryExtraMargin)) {
        auto [it, isNew] = losCache_.try_emplace(cand.key, CachedLightLOS{});
        auto& entry      = it->second;
        entry.seen       = true;

        const bool moved = (DistSq(playerPos, entry.lastPlayerPos) > kMoveRefreshDistSq) ||
                           (DistSq(cand.pos, entry.lastLightPos) > kMoveRefreshDistSq);

        if ((isNew || entry.age >= kLosRefreshIntervalSec || moved) && (raysUsed < kMaxLosRaycastsPerFrame)) {
          if (dist <= kSelfCollisionSkipDist || !world) {
            entry.hasLOS = true;
          } else {
            float              hitFrac = 1.0f;
            const RE::NiPoint3 lightPt{cand.pos.x, cand.pos.y, cand.pos.z};
            const bool         clear = HavokRayQueries::CastClearRay(world, playerChest, lightPt, player, nullptr, hitFrac);
            entry.hasLOS             = clear || (hitFrac >= kBrazierLosHitFracFloor);
            ++raysUsed;
          }
          entry.lastPlayerPos = playerPos;
          entry.lastLightPos  = cand.pos;
          entry.age           = 0.0f;
        }
        hasLOS = entry.hasLOS;
      }

      outZones.push_back(Domain::LightZoneSample{
        .position  = cand.pos,
        .radius    = cand.radius,
        .intensity = cand.intensity,
        .hasLOS    = hasLOS,
      });
    }

    std::erase_if(losCache_, [](const auto& pair) { return !pair.second.seen; });
  }
}  // namespace SITD::Engine
