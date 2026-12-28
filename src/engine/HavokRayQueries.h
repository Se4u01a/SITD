#pragma once

namespace RE
{
  class Actor;
  class NiPoint3;
  class bhkWorld;
}

namespace SITD::Engine::HavokRayQueries
{
  bool CastClearRay(
    RE::bhkWorld*       world,
    const RE::NiPoint3& fromWorld,
    const RE::NiPoint3& toWorld,
    RE::Actor*          ignoreA,
    RE::Actor*          ignoreB,
    float&              outHitFraction,
    bool                ignoreAllActors = false);

  bool HasClearSegment(
    RE::bhkWorld*       world,
    const RE::NiPoint3& fromWorld,
    const RE::NiPoint3& toWorld,
    RE::Actor*          ignoreA,
    RE::Actor*          ignoreB);

  bool HasActorLOS(RE::bhkWorld* world, RE::Actor* source, RE::Actor* target);

  bool HasCrosshairTargetLOS(
    RE::bhkWorld* world,
    RE::Actor*    source,
    RE::Actor*    target,
    bool          allowPartialCover);

  bool SampleGroundZ(
    RE::bhkWorld* world,
    float         x,
    float         y,
    float         refZ,
    float         upOffset,
    float         downOffset,
    float         maxAbsDelta,
    float&        outZ,
    RE::Actor*    ignoreActor = nullptr);

  // Probes forward along facingYawRad to detect high-ground overlooks (fort walls, towers, balconies).
  // Returns the maximum visible downward drop (>= 90u, clamped to maxDrop), or 0.0f on flat/indoor floors.
  [[nodiscard]] float ProbeOverlookDrop(
    RE::bhkWorld* world,
    RE::Actor*    actor,
    float         facingYawRad,
    float         maxDrop);
}  // namespace SITD::Engine::HavokRayQueries
