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
}  // namespace SITD::Engine::HavokRayQueries
