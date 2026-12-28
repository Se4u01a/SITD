#include "PCH.h"
#include "engine/VolumetricMistPass.h"

#include "domain/MistCameraMath.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

namespace SITD::Engine
{
  struct VolumetricMistPass::Impl
  {
    ID3D11Device*        device{nullptr};
    ID3D11DeviceContext* context{nullptr};

    Microsoft::WRL::ComPtr<ID3D11ComputeShader> raymarchCS{};
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> compositeCS{};
    Microsoft::WRL::ComPtr<ID3D11Buffer>        volumesCb{};
    Microsoft::WRL::ComPtr<ID3D11Buffer>        frameCb{};
    Microsoft::WRL::ComPtr<ID3D11Buffer>        disturbancesCb{};

    Microsoft::WRL::ComPtr<ID3D11Texture2D>           sceneCopyTex{};
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>  sceneCopySrv{};
    Microsoft::WRL::ComPtr<ID3D11Texture2D>           depthCopyTex{};
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>  depthCopySrv{};
    Microsoft::WRL::ComPtr<ID3D11Texture2D>           fogHalfTex{};
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>  fogHalfSrv{};
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> fogHalfUav{};
    Microsoft::WRL::ComPtr<ID3D11Texture2D>           fogHalfDepthTex{};
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>  fogHalfDepthSrv{};
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> fogHalfDepthUav{};
    Microsoft::WRL::ComPtr<ID3D11Texture2D>           outputTex{};
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> outputUav{};

    std::uint32_t targetWidth{0u};
    std::uint32_t targetHeight{0u};
    std::uint32_t halfWidth{0u};
    std::uint32_t halfHeight{0u};
    DXGI_FORMAT   cachedColorFormat{DXGI_FORMAT_UNKNOWN};
    DXGI_FORMAT   cachedDepthFormat{DXGI_FORMAT_UNKNOWN};
    std::uint32_t frameCounter{0u};
    bool          loggedFirstActiveFrame{false};
    bool          loggedCameraMatrixFail{false};
  };

  namespace
  {
    // Skyrim SE 1.5.97 Main world post-processing calls ImageSpaceManager here,
    // before HDR tonemapping or Community Shaders upscaling.
    constexpr REL::ID        kWorldPostProcessId{100430};
    constexpr std::ptrdiff_t kImageSpaceCallOffset = 0x1F0;

    // Verify Skyrim SE 1.5.97 CameraStateData layout directly (CommonLibSSE-NG helper offsets are -8 bytes off).
    static_assert(
      offsetof(RE::BSGraphics::CameraStateData, camViewData) == 0x10,
      "CameraStateData::camViewData must sit at 16-byte aligned offset 0x10");
    static_assert(
      offsetof(RE::BSGraphics::CameraStateData, posAdjust) == 0x260,
      "CameraStateData::posAdjust must sit at offset 0x260");

    // Split embedded HLSL across 3 literals to stay safely under MSVC's 16,380-byte string literal limit.
    // Adapted from FogManager VolumetricFogStandalone.hlsl for true ink-black volumetric Dark Mist:
    //   - White-fog edge luminance lift removed in CompositeFogCS so wisps genuinely absorb light into black smoke.
    //   - Upward swirling convection + low-albedo rim/point-light scatter keep sculptural 3D depth near torches/sun.
    constexpr const char* kMistHlslPart1 = R"HLSL(
#define LOCAL_FOG_MAX_VOLUMES 16
#define LOCAL_FOG_MAX_POINT_LIGHTS 8
#define LOCAL_FOG_MAX_DISTURBANCES 16

struct LocalFogVolumeData
{
	float4 centerAndRadius;   // xyz = absolute world center (z = ground/feet baseZ), w = horizontal radius
	float4 heightAndDensity;  // x = layerHeight, y = heightFalloff, z = peak extinction, w = edgeSoftness
	float4 colorAndWeight;    // rgb = linear mist albedo, w = fade weight [0..1]
	float4 noiseAndDrift;     // x = noiseScale, y = noiseContrast, z = driftSpeedX, w = driftSpeedY
	float4 shapeAndMisc;      // x = groundSink, y = topWispiness, z = clearVisibilityRadius, w = shape (0=cyl, 1=box, 2=hemisphere)
};

struct FogPointLightData
{
	float4 posAndRadius;
	float4 colorAndIntensity;
};

struct FogDisturbanceData
{
	float4 startAndRadius;
	float4 endAndStrength;
};

cbuffer LocalFogVolumesCB : register(b0)
{
	uint LocalFogVolumeCount : packoffset(c0.x);
	float LocalFogTimeSeconds : packoffset(c0.y);
	float LocalFogGlobalIntensity : packoffset(c0.z);
	float LocalFogMaxOpacity : packoffset(c0.w);
	LocalFogVolumeData LocalFogVolumes[LOCAL_FOG_MAX_VOLUMES] : packoffset(c1);
};

cbuffer FogFrameCB : register(b1)
{
	row_major float4x4 InvViewProj : packoffset(c0);
	float4 CameraPosAndFrame : packoffset(c4);
	float4 ScreenAndDr : packoffset(c5);
	float4 HalfResAndNearFar : packoffset(c6);
	float4 SunDirAndAnisotropy : packoffset(c7);
	float4 SunColorAndInterior : packoffset(c8);
	float4 AmbientAndLightCount : packoffset(c9);
	float4 SkyColorAndMisc : packoffset(c10);
	float4 PlayerPosAndMisc : packoffset(c11);
	FogPointLightData PointLights[LOCAL_FOG_MAX_POINT_LIGHTS] : packoffset(c12);
};

cbuffer FogDisturbancesCB : register(b2)
{
	uint FogDisturbanceCount : packoffset(c0.x);
	FogDisturbanceData FogDisturbances[LOCAL_FOG_MAX_DISTURBANCES] : packoffset(c1);
};

Texture2D<float> SceneDepthTex : register(t0);
Texture2D<float4> SceneColorTex : register(t1);
Texture2D<float4> FogHalfTex : register(t2);
Texture2D<float> FogHalfDepthTex : register(t3);

RWTexture2D<float4> OutColorUAV : register(u0);
RWTexture2D<float> OutDepthUAV : register(u1);

static const float kPi = 3.14159265f;
static const float kSkyDepthThreshold = 0.99999f;
static const float kMaxRayDistance = 12000.0f;
static const float3 kLuminanceWeights = float3(0.2126f, 0.7152f, 0.0722f);
static const float kDisturbanceRimRadius = 1.45f;

float Hash31(float3 p)
{
	p = frac(p * 0.1031f);
	p += dot(p, p.yzx + 33.33f);
	return frac((p.x + p.y) * p.z);
}

float ValueNoise3D(float3 p)
{
	float3 i = floor(p);
	float3 f = frac(p);
	float3 u = f * f * (3.0f - 2.0f * f);

	float n000 = Hash31(i + float3(0.0f, 0.0f, 0.0f));
	float n100 = Hash31(i + float3(1.0f, 0.0f, 0.0f));
	float n010 = Hash31(i + float3(0.0f, 1.0f, 0.0f));
	float n110 = Hash31(i + float3(1.0f, 1.0f, 0.0f));
	float n001 = Hash31(i + float3(0.0f, 0.0f, 1.0f));
	float n101 = Hash31(i + float3(1.0f, 0.0f, 1.0f));
	float n011 = Hash31(i + float3(0.0f, 1.0f, 1.0f));
	float n111 = Hash31(i + float3(1.0f, 1.0f, 1.0f));

	float nx00 = lerp(n000, n100, u.x);
	float nx10 = lerp(n010, n110, u.x);
	float nx01 = lerp(n001, n101, u.x);
	float nx11 = lerp(n011, n111, u.x);

	float nxy0 = lerp(nx00, nx10, u.y);
	float nxy1 = lerp(nx01, nx11, u.y);

	return lerp(nxy0, nxy1, u.z);
}

float InterleavedGradientNoise(float2 pixelCoord, float frameIndex)
{
	float2 p = pixelCoord + 5.588238f * frac(frameIndex * 0.61803399f) * 64.0f;
	return frac(52.9829189f * frac(dot(p, float2(0.06711056f, 0.00583715f))));
}

float HenyeyGreenstein(float cosTheta, float g)
{
	float g2 = g * g;
	float denom = max(1.0f + g2 - 2.0f * g * cosTheta, 1e-4f);
	return (1.0f - g2) / (4.0f * kPi * pow(denom, 1.5f));
}

// Domain-warped 3-octave billowing FBM with counter-swirling plumes and upward convection.
float SampleBillowNoise(float3 absPosWS, float noiseScale, float2 driftXY)
{
	const float t = LocalFogTimeSeconds;
	const float safeScale = max(noiseScale, 1e-5f);
	const float3 p = absPosWS * safeScale;
	const float2 d = driftXY * safeScale;

	const float3 warpBase = p * 0.55f - float3(d.x * 0.45f, d.y * 0.45f, 0.14f) * t;
	const float wx = ValueNoise3D(warpBase + float3(3.1f, 11.7f, -5.3f)) - 0.5f;
	const float wy = ValueNoise3D(warpBase + float3(-17.3f, 2.9f, 13.1f)) - 0.5f;
	const float wz = ValueNoise3D(warpBase + float3(9.7f, -13.9f, 7.3f)) - 0.5f;
	const float3 warp = float3(wx, wy, wz) * 1.15f;

	const float2 crossDrift = float2(-d.y, d.x) * 0.85f + d * 0.35f;
	const float3 p1 = p + warp - float3(d.x, d.y, 0.12f) * t;
	const float3 p2 = p * 2.07f - warp * 0.75f - float3(crossDrift.x, crossDrift.y, 0.22f) * t + float3(13.7f, -7.3f, 4.1f);
	const float3 p3 = p * 4.19f + warp * 0.45f - float3(-d.x * 0.65f, d.y * 0.75f, 0.30f) * t + float3(-5.9f, 19.3f, -11.7f);

	const float n1 = ValueNoise3D(p1);
	const float n2 = ValueNoise3D(p2);
	const float n3 = ValueNoise3D(p3);

	const float rawFbm = n1 * 0.56f + n2 * 0.30f + n3 * 0.14f;
	return smoothstep(0.24f, 0.76f, rawFbm);
}

void ReconstructRayAndDistance(float2 screenUV, float rawDepth, out float3 outRayDir, out float outSceneDist)
{
	const float2 ndc = float2(screenUV.x * 2.0f - 1.0f, 1.0f - screenUV.y * 2.0f);
	const bool isSky = rawDepth >= kSkyDepthThreshold;
	const float zSample = isSky ? 0.999f : saturate(rawDepth);
	const float4 worldH = mul(InvViewProj, float4(ndc, zSample, 1.0f));
	const float invW = (abs(worldH.w) > 1e-6f) ? rcp(worldH.w) : 1.0f;
	const float3 camRel = worldH.xyz * invW;
	const float dist = length(camRel);
	outRayDir = (dist > 1e-4f) ? (camRel / dist) : float3(0.0f, 1.0f, 0.0f);
	outSceneDist = isSky ? kMaxRayDistance : min(dist, kMaxRayDistance);
}

bool IntersectAABB(float3 rayOrigin, float3 invRayDir, float3 boxMin, float3 boxMax, out float tEnter, out float tExit)
{
	const float3 t0 = (boxMin - rayOrigin) * invRayDir;
	const float3 t1 = (boxMax - rayOrigin) * invRayDir;
	const float3 tSmall = min(t0, t1);
	const float3 tBig = max(t0, t1);
	tEnter = max(max(tSmall.x, tSmall.y), tSmall.z);
	tExit = min(min(tBig.x, tBig.y), tBig.z);
	return tExit > max(tEnter, 0.0f);
}

bool IntersectEllipsoid(float3 rayOrigin, float3 rayDir, float3 center, float3 invRadii, out float tEnter, out float tExit)
{
	const float3 o = (rayOrigin - center) * invRadii;
	const float3 d = rayDir * invRadii;
	const float a = dot(d, d);
	const float b = dot(o, d);
	const float c = dot(o, o) - 1.0f;
	const float disc = b * b - a * c;
	if (disc <= 0.0f || a <= 1e-8f) {
		tEnter = 0.0f;
		tExit = 0.0f;
		return false;
	}
	const float s = sqrt(disc);
	const float invA = rcp(a);
	tEnter = (-b - s) * invA;
	tExit = (-b + s) * invA;
	return tExit > max(tEnter, 0.0f);
}

float TopFadeDistance(float layerHeight, float falloff)
{
	return max(layerHeight * 0.90f / falloff, 20.0f);
}
)HLSL";

    constexpr const char* kMistHlslPart2 = R"HLSL(
bool ComputeVolumeRaySpan(float3 cameraPosWS, float3 rayDir, float3 invRayDir, float maxDist, out float outStart, out float outEnd)
{
	outStart = maxDist;
	outEnd = 0.0f;

	const uint count = min(LocalFogVolumeCount, (uint)LOCAL_FOG_MAX_VOLUMES);
	bool hitAny = false;
	[loop] for (uint i = 0u; i < count; ++i)
	{
		const LocalFogVolumeData vol = LocalFogVolumes[i];
		const float weight = vol.colorAndWeight.w;
		const float peakDensity = vol.heightAndDensity.z;
		const float radius = vol.centerAndRadius.w;
		if (weight <= 1e-4f || peakDensity <= 0.0f || radius <= 1.0f) {
			continue;
		}

		const float layerHeight = max(vol.heightAndDensity.x, 10.0f);
		const float falloff = max(vol.heightAndDensity.y, 0.2f);
		const float groundSink = max(vol.shapeAndMisc.x, 0.0f);
		const float topWispiness = max(vol.shapeAndMisc.y, 0.0f);
		const bool isHemisphere = (vol.shapeAndMisc.w >= 1.5f);
		const float maxHoriz = isHemisphere ? (radius * 1.18f) : (radius * 1.24f);
		const float maxZ = isHemisphere
			? (layerHeight * 1.18f)
			: (layerHeight + topWispiness * 0.60f + TopFadeDistance(layerHeight, falloff));

		const float3 boxMin = vol.centerAndRadius.xyz + float3(-maxHoriz, -maxHoriz, -groundSink);
		const float3 boxMax = vol.centerAndRadius.xyz + float3(maxHoriz, maxHoriz, maxZ);

		float t0, t1;
		if (IntersectAABB(cameraPosWS, invRayDir, boxMin, boxMax, t0, t1)) {
			if (isHemisphere) {
				const float zEnter = cameraPosWS.z + rayDir.z * max(t0, 0.0f);
				const float zExit = cameraPosWS.z + rayDir.z * min(t1, maxDist);
				if (min(zEnter, zExit) >= vol.centerAndRadius.z) {
					float e0, e1;
					const float3 invRadii = float3(rcp(maxHoriz), rcp(maxHoriz), rcp(maxZ));
					if (!IntersectEllipsoid(cameraPosWS, rayDir, vol.centerAndRadius.xyz, invRadii, e0, e1)) {
						continue;
					}
					t0 = max(t0, e0);
					t1 = min(t1, e1);
				}
			}
			const float clampedStart = max(t0, 0.0f);
			const float clampedEnd = min(t1, maxDist);
			if (clampedEnd > clampedStart) {
				outStart = min(outStart, clampedStart);
				outEnd = max(outEnd, clampedEnd);
				hitAny = true;
			}
		}
	}

	return hitAny && (outEnd > outStart);
}

uint DisturbancesOnRay(float3 origin, float3 invDirection, float tStart, float tEnd)
{
	uint mask = 0u;
	const uint count = min(FogDisturbanceCount, (uint)LOCAL_FOG_MAX_DISTURBANCES);
	[loop] for (uint i = 0u; i < count; ++i) {
		const FogDisturbanceData disturbance = FogDisturbances[i];
		const float3 start = disturbance.startAndRadius.xyz;
		const float3 end = disturbance.endAndStrength.xyz;
		const float padding = disturbance.startAndRadius.w * kDisturbanceRimRadius;
		float enter, exit;
		if (IntersectAABB(origin, invDirection, min(start, end) - padding, max(start, end) + padding, enter, exit) &&
			max(enter, tStart) < min(exit, tEnd)) {
			mask |= 1u << i;
		}
	}
	return mask;
}

float DisturbFog(float3 position, uint mask, out float3 displacement)
{
	displacement = 0.0f.xxx;
	float clearing = 0.0f;
	float rimDensity = 0.0f;
	[loop] while (mask != 0u) {
		const uint index = firstbitlow(mask);
		mask &= mask - 1u;
		const FogDisturbanceData disturbance = FogDisturbances[index];
		const float3 start = disturbance.startAndRadius.xyz;
		const float3 axis = disturbance.endAndStrength.xyz - start;
		const float axisLengthSq = max(dot(axis, axis), 1e-5f);
		const float along = saturate(dot(position - start, axis) / axisLengthSq);
		const float3 radial = position - (start + along * axis);
		const float radius = disturbance.startAndRadius.w;
		const float distance = length(radial);
		const float normalizedDistance = distance / radius;
		const float strength = disturbance.endAndStrength.w;
		clearing = max(clearing, strength * (1.0f - smoothstep(0.35f, 1.0f, normalizedDistance)));

		const float rim = strength * smoothstep(0.55f, 0.95f, normalizedDistance) *
			(1.0f - smoothstep(0.95f, kDisturbanceRimRadius, normalizedDistance));
		rimDensity = max(rimDensity, rim);
		const float3 outward = radial / max(distance, 1e-4f);
		const float3 swirl = cross(axis * rsqrt(axisLengthSq), outward);
		displacement += (outward * 0.24f + swirl * 0.36f) * (radius * rim);
	}
	return (1.0f - clearing) * (1.0f + 0.38f * rimDensity);
}

bool EvaluateFogAtPoint(
	float3 absPosWS,
	float camDist,
	float3 sunDir,
	uint disturbanceMask,
	out float3 outAlbedoExt,
	out float outExtinction,
	out float outHeightShade)
{
	outAlbedoExt = 0.0f.xxx;
	outExtinction = 0.0f;
	float weightedHeight = 0.0f;
	float3 displacement = 0.0f.xxx;
	float densityMultiplier = 1.0f;
	if (disturbanceMask != 0u) {
		densityMultiplier = DisturbFog(absPosWS, disturbanceMask, displacement);
	}

	const uint count = min(LocalFogVolumeCount, (uint)LOCAL_FOG_MAX_VOLUMES);
	[loop] for (uint i = 0u; i < count; ++i)
	{
		const LocalFogVolumeData vol = LocalFogVolumes[i];
		const float weight = vol.colorAndWeight.w;
		const float peakDensity = vol.heightAndDensity.z;
		const float radius = vol.centerAndRadius.w;
		if (weight <= 1e-4f || peakDensity <= 0.0f || radius <= 1.0f) {
			continue;
		}

		const float3 rel = absPosWS - vol.centerAndRadius.xyz;
		const bool isHemisphere = (vol.shapeAndMisc.w >= 1.5f);
		const float maxHoriz = isHemisphere ? (radius * 1.18f) : (radius * 1.24f);
		if (abs(rel.x) > maxHoriz || abs(rel.y) > maxHoriz) {
			continue;
		}

		const float layerHeight = max(vol.heightAndDensity.x, 10.0f);
		const float falloff = max(vol.heightAndDensity.y, 0.2f);
		const float groundSink = max(vol.shapeAndMisc.x, 0.0f);
		const float topWispiness = max(vol.shapeAndMisc.y, 0.0f);
		const float topFade = TopFadeDistance(layerHeight, falloff);
		const float maxZ = isHemisphere ? (layerHeight * 1.18f) : (layerHeight + topWispiness * 0.60f + topFade);
		if (rel.z < -groundSink || rel.z > maxZ) {
			continue;
		}

		const float edgeSoftness = clamp(vol.heightAndDensity.w, 0.05f, 1.0f);
		float billow = 0.5f;
		float shapeMask = 0.0f;
		float crest = 0.5f;
		if (isHemisphere) {
			const float3 domeCoord = float3(rel.x / radius, rel.y / radius, max(rel.z, 0.0f) / layerHeight);
			const float domeDist = length(domeCoord);
			if (domeDist > 1.20f) {
				continue;
			}
			billow = SampleBillowNoise(absPosWS - displacement, vol.noiseAndDrift.x, vol.noiseAndDrift.zw);
			const float billowWarp = (billow - 0.5f) * (0.50f * edgeSoftness);
			const float innerR = saturate(1.0f - edgeSoftness);
			const float domeMask = 1.0f - smoothstep(innerR, 1.10f, domeDist + billowWarp);
			if (domeMask <= 1e-4f) {
				continue;
			}
			const float bottomMask = (groundSink > 1.0f)
				? smoothstep(-groundSink, -groundSink * 0.25f, rel.z)
				: smoothstep(-12.0f, 0.0f, rel.z);
			const float groundDensityBoost = lerp(1.22f, 0.85f, saturate(rel.z / layerHeight));
			shapeMask = domeMask * bottomMask * groundDensityBoost;

			const float3 domeNormal = (domeDist > 1e-3f) ? (domeCoord / domeDist) : float3(0.0f, 0.0f, 1.0f);
			const float domeUp = saturate(domeNormal.z);
			const float sunWrap = saturate(dot(domeNormal, sunDir) * 0.5f + 0.5f);
			const float shellRim = smoothstep(0.45f, 1.02f, domeDist);
			crest = saturate(domeUp * 0.42f + billow * 0.34f + shellRim * 0.14f + sunWrap * 0.10f);
		} else {
			billow = SampleBillowNoise(absPosWS - displacement, vol.noiseAndDrift.x, vol.noiseAndDrift.zw);
			const float horizDist = (vol.shapeAndMisc.w < 0.5f)
				? (length(rel.xy) / radius)
				: (max(abs(rel.x), abs(rel.y)) / radius);
			const float warpedDist = horizDist + (billow - 0.5f) * (0.58f * edgeSoftness);
			const float innerR = saturate(1.0f - edgeSoftness);
			const float radialMask = 1.0f - smoothstep(innerR, 1.14f, warpedDist);
			if (radialMask <= 1e-4f) {
				continue;
			}
			const float bottomMask = (groundSink > 1.0f)
				? smoothstep(-groundSink, -groundSink * 0.30f, rel.z)
				: smoothstep(-12.0f, 0.0f, rel.z);
			const float effectiveHeight = max(layerHeight + (billow - 0.40f) * topWispiness, 10.0f);
			const float topMask = 1.0f - smoothstep(effectiveHeight, effectiveHeight + topFade, rel.z);
			const float heightFrac = saturate((rel.z + groundSink * 0.20f) / max(effectiveHeight + groundSink * 0.20f, 20.0f));
			const float groundDensityBoost = lerp(1.45f, 0.72f, saturate(rel.z / effectiveHeight));
			shapeMask = radialMask * bottomMask * topMask * groundDensityBoost;
			crest = saturate(heightFrac * 0.58f + billow * 0.42f);
		}

		const float clumpSignal = lerp(0.14f, 1.90f, billow);
		const float clump = lerp(1.0f, clumpSignal, saturate(vol.noiseAndDrift.y));

		// FogManager-style smooth visibility gradient anchored on the player (+ clear 3rd-person corridor).
		const float nearFadeDist = vol.shapeAndMisc.z;
		const float3 camPosWS = CameraPosAndFrame.xyz;
		const bool hasPlayer = PlayerPosAndMisc.w > 0.5f;
		const float3 bubbleCenter = hasPlayer ? PlayerPosAndMisc.xyz : camPosWS;
		float nearFade = 1.0f;
		if (nearFadeDist > 1.0f) {
			const float bubbleDist = length(absPosWS - bubbleCenter);
			const float edgeRipple = (billow - 0.5f) * min(nearFadeDist * 0.35f, 90.0f);
			const float rawNear = smoothstep(nearFadeDist * 0.55f, nearFadeDist * 1.55f, bubbleDist + edgeRipple);
			nearFade = rawNear * rawNear * (1.8f - 0.8f * rawNear);
		}
		if (hasPlayer) {
			const float3 camToPlayer = bubbleCenter - camPosWS;
			const float camToPlayerLen = length(camToPlayer);
			if (camToPlayerLen > 45.0f) {
				const float3 dirToPlayer = camToPlayer / camToPlayerLen;
				const float along = dot(absPosWS - camPosWS, dirToPlayer);
				if (along > 0.0f && along < camToPlayerLen + 115.0f) {
					const float tubeDist = length(absPosWS - (camPosWS + dirToPlayer * along));
					const float backFade = 1.0f - smoothstep(camToPlayerLen, camToPlayerLen + 115.0f, along);
					const float corridor = (1.0f - smoothstep(55.0f, 140.0f, tubeDist)) * backFade;
					nearFade *= lerp(1.0f, 0.08f, corridor);
				}
			}
		}
		nearFade *= smoothstep(18.0f, 52.0f, camDist);

		const float volExt = peakDensity * weight * shapeMask * clump * nearFade *
			LocalFogGlobalIntensity * densityMultiplier;
		if (volExt > 1e-7f) {
			outExtinction += volExt;
			outAlbedoExt += volExt * saturate(vol.colorAndWeight.rgb);
			weightedHeight += volExt * crest;
		}
	}

	outHeightShade = (outExtinction > 1e-7f) ? (weightedHeight / outExtinction) : 0.5f;
	return outExtinction > 1e-7f;
}

float3 LimitLightingChroma(float3 light, float maxChroma)
{
	const float luminance = dot(light, kLuminanceWeights);
	const float3 deviation = light - luminance.xxx;
	const float peakDeviation = max(abs(deviation.r), max(abs(deviation.g), abs(deviation.b)));
	const float tintWeight = min(1.0f, luminance * maxChroma / max(peakDeviation, 1e-5f));
	return luminance.xxx + deviation * tintWeight;
}

float3 EvaluatePointLights(float3 absPosWS, float3 rayDir)
{
	const uint lightCount = min((uint)AmbientAndLightCount.w, (uint)LOCAL_FOG_MAX_POINT_LIGHTS);
	if (lightCount == 0u) {
		return 0.0f.xxx;
	}

	float3 accum = 0.0f.xxx;
	const float iso = 1.0f / (4.0f * kPi);
	[loop] for (uint i = 0u; i < lightCount; ++i)
	{
		const float3 lightPos = PointLights[i].posAndRadius.xyz;
		const float radius = max(PointLights[i].posAndRadius.w, 16.0f);
		const float3 toLight = lightPos - absPosWS;
		const float distSq = dot(toLight, toLight);
		if (distSq >= radius * radius) {
			continue;
		}
		const float dist = sqrt(max(distSq, 1.0f));
		const float normD = saturate(1.0f - dist / radius);
		const float falloff = (normD * normD) / (1.0f + (dist / (radius * 0.35f)) * (dist / (radius * 0.35f)));
		const float3 L = toLight / dist;
		const float hg = HenyeyGreenstein(dot(L, rayDir), 0.42f);
		const float phase = lerp(iso, hg, 0.45f) * 3.8f;
		accum += PointLights[i].colorAndIntensity.rgb * (PointLights[i].colorAndIntensity.w * falloff * phase);
	}
	return accum;
}
)HLSL";

    constexpr const char* kMistHlslPart3 = R"HLSL(
[numthreads(8, 8, 1)]
void RaymarchFogCS(uint3 dispatchID : SV_DispatchThreadID)
{
	const uint2 halfSize = (uint2)HalfResAndNearFar.xy;
	if (dispatchID.x >= halfSize.x || dispatchID.y >= halfSize.y) {
		return;
	}

	const uint2 fullSize = (uint2)ScreenAndDr.xy;
	const float2 activeSize = max(ScreenAndDr.xy * ScreenAndDr.zw, 1.0f.xx);
	const float2 uv = (float2(dispatchID.xy) + 0.5f) / float2(halfSize);

	const int2 fullCoord = clamp((int2)floor(uv * activeSize), int2(0, 0), (int2)fullSize - int2(1, 1));
	const float rawDepth = SceneDepthTex.Load(int3(fullCoord, 0));

	float3 rayDir;
	float sceneDist;
	ReconstructRayAndDistance(uv, rawDepth, rayDir, sceneDist);
	OutDepthUAV[dispatchID.xy] = sceneDist;

	if (LocalFogVolumeCount == 0u || LocalFogGlobalIntensity <= 1e-4f) {
		OutColorUAV[dispatchID.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
		return;
	}

	const float3 cameraPosWS = CameraPosAndFrame.xyz;
	const float3 invRayDir = rcp(max(abs(rayDir), 1e-6f) * (step(0.0f, rayDir) * 2.0f - 1.0f));
	float tStart, tEnd;
	if (!ComputeVolumeRaySpan(cameraPosWS, rayDir, invRayDir, sceneDist, tStart, tEnd)) {
		OutColorUAV[dispatchID.xy] = float4(0.0f, 0.0f, 0.0f, 1.0f);
		return;
	}

	const float3 sunDir = normalize(SunDirAndAnisotropy.xyz);
	const float phaseG = clamp(SunDirAndAnisotropy.w, -0.8f, 0.85f);
	const float iso = 1.0f / (4.0f * kPi);
	const float hg = HenyeyGreenstein(dot(sunDir, rayDir), phaseG);
	const float sunPhase = lerp(iso, hg, 0.42f) * (4.0f * kPi);

	const float3 sunColor = SunColorAndInterior.rgb;
	const float3 ambientColor = AmbientAndLightCount.rgb;
	const float3 skyColor = SkyColorAndMisc.rgb;

	const uint disturbanceMask = DisturbancesOnRay(cameraPosWS, invRayDir, tStart, tEnd);
	const uint steps = disturbanceMask == 0u ? 56u : 64u;
	const float span = tEnd - tStart;
	const float dt = span / float(steps);
	const float jitter = InterleavedGradientNoise(float2(dispatchID.xy), CameraPosAndFrame.w);

	float3 accumScattering = 0.0f.xxx;
	float transmittance = 1.0f;

	[loop] for (uint s = 0u; s < steps; ++s)
	{
		const float t = tStart + (float(s) + jitter) * dt;
		if (t >= sceneDist) {
			break;
		}

		const float3 absPosWS = cameraPosWS + rayDir * t;
		float3 albedoExt;
		float ext;
		float heightShade;
		if (EvaluateFogAtPoint(absPosWS, t, sunDir, disturbanceMask, albedoExt, ext, heightShade)) {
			// Keep dark slate-grey volumetric fog readable against bright HDR snow/daylight instead of crushing to #030303.
			const float verticalLight = lerp(0.72f, 1.24f, heightShade);
			const float3 sceneLight =
				sunColor * (sunPhase * 0.65f * verticalLight) +
				ambientColor * lerp(0.95f, 1.30f, heightShade) +
				skyColor * (0.55f * verticalLight);
			const float envLuma = dot(sunColor * 0.45f + ambientColor * 0.85f + skyColor * 0.55f, kLuminanceWeights);
			const float minRelief = max(0.32f, envLuma * 0.52f);
			const float3 baseRelief = (minRelief * verticalLight).xxx;
			const float3 lighting = max(LimitLightingChroma(sceneLight, 0.12f), baseRelief) +
				LimitLightingChroma(EvaluatePointLights(absPosWS, rayDir), 0.38f);

			const float stepOpticalDepth = ext * dt;
			const float stepTransmittance = exp(-stepOpticalDepth);
			const float stepIntegral = (stepOpticalDepth < 1e-3f)
				? (dt * (1.0f - 0.5f * stepOpticalDepth))
				: ((1.0f - stepTransmittance) / max(ext, 1e-6f));

			accumScattering += transmittance * (albedoExt * lighting) * stepIntegral;
			transmittance *= stepTransmittance;
			if (transmittance < 0.004f) {
				transmittance = 0.0f;
				break;
			}
		}
	}

	OutColorUAV[dispatchID.xy] = float4(max(accumScattering, 0.0f.xxx), saturate(transmittance));
}

float3 DitherPackedHdr(float3 color, uint2 pixel, float opacity)
{
	const float3 exponent = asfloat(asuint(max(color, 6.103515625e-5f.xxx)) & 0x7f800000u);
	const float3 quantizationStep = exponent * float3(1.0f / 64.0f, 1.0f / 64.0f, 1.0f / 32.0f);
	const float noise = InterleavedGradientNoise(float2(pixel), 0.0f) - 0.5f;
	return max(color + quantizationStep * (noise * smoothstep(0.0f, 0.12f, opacity)), 0.0f.xxx);
}

[numthreads(8, 8, 1)]
void CompositeFogCS(uint3 dispatchID : SV_DispatchThreadID)
{
	const uint2 fullSize = (uint2)ScreenAndDr.xy;
	if (dispatchID.x >= fullSize.x || dispatchID.y >= fullSize.y) {
		return;
	}

	const float4 sceneColor = SceneColorTex.Load(int3(dispatchID.xy, 0));
	const float2 activeSize = max(ScreenAndDr.xy * ScreenAndDr.zw, 1.0f.xx);
	if (float(dispatchID.x) >= activeSize.x || float(dispatchID.y) >= activeSize.y) {
		OutColorUAV[dispatchID.xy] = sceneColor;
		return;
	}

	const float rawDepth = SceneDepthTex.Load(int3(dispatchID.xy, 0));
	const float2 screenUV = (float2(dispatchID.xy) + 0.5f) / activeSize;

	float3 unusedDir;
	float fullDist;
	ReconstructRayAndDistance(screenUV, rawDepth, unusedDir, fullDist);

	const int2 halfSize = (int2)HalfResAndNearFar.xy;
	const float2 halfCoordF = screenUV * float2(halfSize) - 0.5f;
	const int2 baseCoord = (int2)floor(halfCoordF);
	const float2 fracCoord = saturate(halfCoordF - float2(baseCoord));

	const float depthSigma = max(fullDist * 0.08f, 14.0f);
	float4 accumFog = 0.0f.xxxx;
	float weightSum = 0.0f;

	[unroll] for (int oy = 0; oy <= 1; ++oy)
	{
		const float wy = (oy == 0) ? (1.0f - fracCoord.y) : fracCoord.y;
		[unroll] for (int ox = 0; ox <= 1; ++ox)
		{
			const float wx = (ox == 0) ? (1.0f - fracCoord.x) : fracCoord.x;
			const int2 sampleCoord = clamp(baseCoord + int2(ox, oy), int2(0, 0), halfSize - int2(1, 1));
			const float sampleDist = FogHalfDepthTex.Load(int3(sampleCoord, 0));
			const float depthDiff = abs(sampleDist - fullDist);
			const float depthWeight = exp(-depthDiff / depthSigma);
			const float w = wx * wy * depthWeight;
			accumFog += FogHalfTex.Load(int3(sampleCoord, 0)) * w;
			weightSum += w;
		}
	}

	if (weightSum <= 1e-5f) {
		OutColorUAV[dispatchID.xy] = sceneColor;
		return;
	}

	const float4 fog = accumFog / weightSum;
	const float maxOpacity = clamp(LocalFogMaxOpacity, 0.10f, 1.00f);
	const float rawOpacity = 1.0f - saturate(fog.a);
	float opacity = rawOpacity;
	if (maxOpacity < 0.995f) {
		const float k = 0.08f;
		const float h = max(k - abs(rawOpacity - maxOpacity), 0.0f) / k;
		opacity = max(min(rawOpacity, maxOpacity) - h * h * k * 0.25f, 0.0f);
	}
	const float transmittance = 1.0f - opacity;
	const float scatterScale = (rawOpacity > 1e-4f) ? min(opacity / rawOpacity, 1.0f) : 1.0f;
	const float3 scattering = max(fog.rgb, 0.0f.xxx) * scatterScale;
	float3 blended = max(sceneColor.rgb * transmittance + scattering, 0.0f.xxx);
	if (SkyColorAndMisc.w > 0.5f) {
		blended = DitherPackedHdr(blended, dispatchID.xy, opacity);
	}
	OutColorUAV[dispatchID.xy] = float4(blended, sceneColor.a);
}
)HLSL";

    using WorldPostProcessFn = void (*)(
      RE::ImageSpaceManager*,
      RE::RENDER_TARGET,
      RE::RENDER_TARGET,
      void*,
      bool);

    WorldPostProcessFn g_origWorldPostProcess{nullptr};

    void HookedWorldPostProcess(
      RE::ImageSpaceManager* manager,
      RE::RENDER_TARGET      input,
      RE::RENDER_TARGET      output,
      void*                  arg4,
      bool                   arg5)
    {
      auto& self = VolumetricMistPass::GetSingleton();
      self.RenderFrame(static_cast<std::int32_t>(input));
      if (g_origWorldPostProcess) {
        g_origWorldPostProcess(manager, input, output, arg4, arg5);
      }
    }

    struct PointLightCandidate
    {
      Domain::GpuPointLight light{};
      float                 distSq{0.0f};
      const void*           key{nullptr};
    };

    [[nodiscard]] float SrgbToLinear(float c) noexcept
    {
      if (!std::isfinite(c) || c <= 0.0f) {
        return 0.0f;
      }
      return std::pow(std::clamp(c, 0.0f, 4.0f), 2.2f);
    }

    [[nodiscard]] bool IsMistBlockedByMenu() noexcept
    {
      auto* ui = RE::UI::GetSingleton();
      if (!ui) {
        return false;
      }
      return ui->IsMenuOpen(RE::MainMenu::MENU_NAME) ||
             ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) ||
             ui->IsMenuOpen(RE::MapMenu::MENU_NAME);
    }

    [[nodiscard]] const RE::BSGraphics::CameraStateData* FindWorldCameraState(
      const RE::BSGraphics::State* state,
      const RE::NiCamera*          worldCam) noexcept
    {
      if (!state) {
        return nullptr;
      }
      const auto& cache = state->GetRuntimeData().cameraDataCacheA;
      if (cache.empty()) {
        return nullptr;
      }

      const RE::BSGraphics::CameraStateData* firstMatch = nullptr;
      for (std::uint32_t i = 0u; i < cache.size(); ++i) {
        const auto& entry = cache[i];
        if (worldCam && entry.referenceCamera == worldCam) {
          // In Skyrim SE CameraStateData (size 0x290), useJitter sits at offset 0x284.
          const bool useJitter = *reinterpret_cast<const bool*>(
            reinterpret_cast<const std::uint8_t*>(&entry) + 0x284);
          if (useJitter) {
            return &entry;
          }
          if (!firstMatch) {
            firstMatch = &entry;
          }
        }
      }
      return firstMatch ? firstMatch : &cache[0];
    }

    [[nodiscard]] bool TryExtractCameraFromViewData(
      const RE::BSGraphics::ViewData& viewData,
      const RE::NiPoint3&             posAdjust,
      const RE::NiCamera*             worldCam,
      Domain::MistCameraMatrixResult& outMat,
      Domain::Float4&                 outFwd,
      RE::NiPoint3&                   outPos,
      RE::NiPoint2&                   outDepthRange) noexcept
    {
      const Domain::Float4 fwd{
        viewData.viewForward.x,
        viewData.viewForward.y,
        viewData.viewForward.z,
        viewData.viewForward.w,
      };
      std::array<float, 16> vpRaw{};
      std::memcpy(vpRaw.data(), &viewData.viewProjMat, sizeof(vpRaw));
      auto mat = Domain::BuildValidatedRowMajorInvViewProj(vpRaw, fwd);
      if (!mat.valid) {
        std::memcpy(vpRaw.data(), &viewData.viewProjMatrixUnjittered, sizeof(vpRaw));
        mat = Domain::BuildValidatedRowMajorInvViewProj(vpRaw, fwd);
      }
      if (!mat.valid) {
        return false;
      }

      RE::NiPoint3 camPos      = posAdjust;
      const bool   posAdjValid = std::isfinite(camPos.x) && std::isfinite(camPos.y) && std::isfinite(camPos.z) &&
                                 (std::fabs(camPos.x) + std::fabs(camPos.y) + std::fabs(camPos.z) > 1e-3f);
      if (!posAdjValid && worldCam) {
        camPos = worldCam->world.translate;
      }

      outMat        = mat;
      outFwd        = fwd;
      outPos        = camPos;
      outDepthRange = viewData.viewDepthRange;
      return true;
    }

    bool ResolveColorFormats(DXGI_FORMAT srcFmt, DXGI_FORMAT& copyFmt, DXGI_FORMAT& viewFmt) noexcept
    {
      switch (srcFmt) {
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_TYPELESS:
          copyFmt = DXGI_FORMAT_R16G16B16A16_FLOAT;
          viewFmt = DXGI_FORMAT_R16G16B16A16_FLOAT;
          return true;
        case DXGI_FORMAT_R11G11B10_FLOAT:
          copyFmt = DXGI_FORMAT_R11G11B10_FLOAT;
          viewFmt = DXGI_FORMAT_R11G11B10_FLOAT;
          return true;
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R10G10B10A2_TYPELESS:
          copyFmt = DXGI_FORMAT_R10G10B10A2_UNORM;
          viewFmt = DXGI_FORMAT_R10G10B10A2_UNORM;
          return true;
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
          copyFmt = DXGI_FORMAT_R8G8B8A8_TYPELESS;
          viewFmt = DXGI_FORMAT_R8G8B8A8_UNORM;
          return true;
        default:
          copyFmt = srcFmt;
          viewFmt = srcFmt;
          return srcFmt != DXGI_FORMAT_UNKNOWN;
      }
    }

    bool ResolveDepthFormats(DXGI_FORMAT srcFmt, DXGI_FORMAT& copyFmt, DXGI_FORMAT& srvFmt) noexcept
    {
      switch (srcFmt) {
        case DXGI_FORMAT_R24G8_TYPELESS:
        case DXGI_FORMAT_D24_UNORM_S8_UINT:
        case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
          copyFmt = DXGI_FORMAT_R24G8_TYPELESS;
          srvFmt  = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
          return true;
        case DXGI_FORMAT_R32G8X24_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
        case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
          copyFmt = DXGI_FORMAT_R32G8X24_TYPELESS;
          srvFmt  = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
          return true;
        case DXGI_FORMAT_R32_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT:
        case DXGI_FORMAT_R32_FLOAT:
          copyFmt = DXGI_FORMAT_R32_TYPELESS;
          srvFmt  = DXGI_FORMAT_R32_FLOAT;
          return true;
        case DXGI_FORMAT_R16_TYPELESS:
        case DXGI_FORMAT_D16_UNORM:
        case DXGI_FORMAT_R16_UNORM:
          copyFmt = DXGI_FORMAT_R16_TYPELESS;
          srvFmt  = DXGI_FORMAT_R16_UNORM;
          return true;
        default:
          return false;
      }
    }

    bool UploadDynamicBuffer(
      ID3D11DeviceContext* ctx,
      ID3D11Buffer*        buf,
      const void*          data,
      std::size_t          size,
      std::uint32_t&       outHr) noexcept
    {
      D3D11_MAPPED_SUBRESOURCE mapped{};
      const HRESULT            hr = ctx->Map(buf, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped);
      if (FAILED(hr) || !mapped.pData) {
        outHr = static_cast<std::uint32_t>(hr);
        return false;
      }
      std::memcpy(mapped.pData, data, size);
      ctx->Unmap(buf, 0u);
      return true;
    }

    void CollectPointLight(
      const RE::BSLight*                bsLight,
      const Domain::Float4&             cameraPos,
      std::vector<PointLightCandidate>& candidates)
    {
      if (!bsLight || !bsLight->pointLight || !bsLight->light) {
        return;
      }
      const auto& rt     = bsLight->light->GetLightRuntimeData();
      const float fade   = rt.fade;
      const float radius = rt.radius.x;
      if (!std::isfinite(fade) || fade <= 0.02f || !std::isfinite(radius) || radius <= 16.0f) {
        return;
      }

      const auto& pos = bsLight->worldTranslate;
      if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) {
        return;
      }

      const float dx       = pos.x - cameraPos.x;
      const float dy       = pos.y - cameraPos.y;
      const float dz       = pos.z - cameraPos.z;
      const float distSq   = dx * dx + dy * dy + dz * dz;
      const float maxRange = radius + 3200.0f;
      if (distSq > maxRange * maxRange) {
        return;
      }

      for (const auto& existing : candidates) {
        if (existing.key == bsLight) {
          return;
        }
      }

      PointLightCandidate cand{};
      cand.key                     = bsLight;
      cand.distSq                  = distSq;
      cand.light.posAndRadius      = Domain::Float4{pos.x, pos.y, pos.z, std::clamp(radius, 32.0f, 4096.0f)};
      cand.light.colorAndIntensity = Domain::Float4{
        SrgbToLinear(rt.diffuse.red),
        SrgbToLinear(rt.diffuse.green),
        SrgbToLinear(rt.diffuse.blue),
        std::clamp(fade * 1.15f, 0.0f, 8.0f),
      };
      candidates.push_back(cand);
    }
  }  // namespace

  VolumetricMistPass::VolumetricMistPass() : impl_(new Impl()) {}

  VolumetricMistPass& VolumetricMistPass::GetSingleton() noexcept
  {
    // Intentionally leaked immortal singleton so DLL_PROCESS_DETACH never releases D3D11 objects after teardown.
    static VolumetricMistPass* instance = new VolumetricMistPass();
    return *instance;
  }

  bool VolumetricMistPass::CreateConstantBuffers()
  {
    if (!impl_ || !impl_->device) {
      return false;
    }

    auto makeCb = [this](UINT byteWidth, const void* initPtr, Microsoft::WRL::ComPtr<ID3D11Buffer>& out) -> bool {
      D3D11_BUFFER_DESC desc{};
      desc.ByteWidth      = byteWidth;
      desc.Usage          = D3D11_USAGE_DYNAMIC;
      desc.BindFlags      = D3D11_BIND_CONSTANT_BUFFER;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

      D3D11_SUBRESOURCE_DATA initData{};
      initData.pSysMem = initPtr;
      const HRESULT hr = impl_->device->CreateBuffer(&desc, &initData, out.ReleaseAndGetAddressOf());
      if (FAILED(hr) || !out) {
        lastErrorHr_.store(static_cast<std::uint32_t>(hr), std::memory_order_relaxed);
        logger::error("VolumetricMistPass: CreateBuffer({}B) failed (0x{:08X})", byteWidth, static_cast<std::uint32_t>(hr));
        return false;
      }
      return true;
    };

    Domain::GpuMistBuffer            initVolumes{};
    Domain::GpuMistFrameConstants    initFrame{};
    Domain::GpuMistDisturbanceBuffer initDisturbances{};
    return makeCb(static_cast<UINT>(sizeof(Domain::GpuMistBuffer)), &initVolumes, impl_->volumesCb) &&
           makeCb(static_cast<UINT>(sizeof(Domain::GpuMistFrameConstants)), &initFrame, impl_->frameCb) &&
           makeCb(static_cast<UINT>(sizeof(Domain::GpuMistDisturbanceBuffer)), &initDisturbances, impl_->disturbancesCb);
  }

  bool VolumetricMistPass::CompileShaders()
  {
    if (!impl_ || !impl_->device) {
      return false;
    }

    std::string source;
    source.reserve(24576);
    source.append(kMistHlslPart1);
    source.append(kMistHlslPart2);
    source.append(kMistHlslPart3);

    auto compileEntry = [this, &source](const char* entry, Microsoft::WRL::ComPtr<ID3D11ComputeShader>& outCs) -> bool {
      Microsoft::WRL::ComPtr<ID3DBlob> codeBlob;
      Microsoft::WRL::ComPtr<ID3DBlob> errBlob;
      constexpr UINT                   kFlags = D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_STRICTNESS;
      const HRESULT                    hr     = D3DCompile(
        source.data(),
        source.size(),
        "SITD_VolumetricBlackMist.hlsl",
        nullptr,
        nullptr,
        entry,
        "cs_5_0",
        kFlags,
        0u,
        codeBlob.GetAddressOf(),
        errBlob.GetAddressOf());
      if (FAILED(hr) || !codeBlob) {
        lastErrorHr_.store(static_cast<std::uint32_t>(hr), std::memory_order_relaxed);
        const char* errMsg = (errBlob && errBlob->GetBufferPointer())
                               ? static_cast<const char*>(errBlob->GetBufferPointer())
                               : "<no compiler diagnostic>";
        logger::error("VolumetricMistPass: D3DCompile('{}') failed (0x{:08X}): {}", entry, static_cast<std::uint32_t>(hr), errMsg);
        return false;
      }

      const HRESULT createHr = impl_->device->CreateComputeShader(
        codeBlob->GetBufferPointer(),
        codeBlob->GetBufferSize(),
        nullptr,
        outCs.ReleaseAndGetAddressOf());
      if (FAILED(createHr) || !outCs) {
        lastErrorHr_.store(static_cast<std::uint32_t>(createHr), std::memory_order_relaxed);
        logger::error(
          "VolumetricMistPass: CreateComputeShader('{}') failed (0x{:08X})", entry, static_cast<std::uint32_t>(createHr));
        return false;
      }
      return true;
    };

    Microsoft::WRL::ComPtr<ID3D11ComputeShader> nextRaymarch;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> nextComposite;
    if (!compileEntry("RaymarchFogCS", nextRaymarch) || !compileEntry("CompositeFogCS", nextComposite)) {
      shadersReady_.store(false, std::memory_order_release);
      return false;
    }

    impl_->raymarchCS             = std::move(nextRaymarch);
    impl_->compositeCS            = std::move(nextComposite);
    impl_->loggedFirstActiveFrame = false;
    impl_->loggedCameraMatrixFail = false;
    shadersReady_.store(true, std::memory_order_release);
    lastErrorHr_.store(0u, std::memory_order_relaxed);
    logger::info("VolumetricMistPass: compiled embedded black mist shaders (RaymarchFogCS + CompositeFogCS)");
    return true;
  }

  void VolumetricMistPass::ReleaseTargets() noexcept
  {
    if (!impl_) return;
    impl_->sceneCopySrv.Reset();
    impl_->sceneCopyTex.Reset();
    impl_->depthCopySrv.Reset();
    impl_->depthCopyTex.Reset();
    impl_->fogHalfUav.Reset();
    impl_->fogHalfSrv.Reset();
    impl_->fogHalfTex.Reset();
    impl_->fogHalfDepthUav.Reset();
    impl_->fogHalfDepthSrv.Reset();
    impl_->fogHalfDepthTex.Reset();
    impl_->outputUav.Reset();
    impl_->outputTex.Reset();
    impl_->targetWidth            = 0u;
    impl_->targetHeight           = 0u;
    impl_->halfWidth              = 0u;
    impl_->halfHeight             = 0u;
    impl_->cachedColorFormat      = DXGI_FORMAT_UNKNOWN;
    impl_->cachedDepthFormat      = DXGI_FORMAT_UNKNOWN;
    impl_->loggedFirstActiveFrame = false;
    targetsReady_.store(false, std::memory_order_release);
  }

  bool VolumetricMistPass::EnsureTargets(ID3D11Texture2D* mainColorTex, ID3D11Texture2D* mainDepthTex)
  {
    if (!impl_ || !impl_->device || !mainColorTex || !mainDepthTex) {
      return false;
    }

    D3D11_TEXTURE2D_DESC colorDesc{};
    mainColorTex->GetDesc(&colorDesc);
    D3D11_TEXTURE2D_DESC depthDesc{};
    mainDepthTex->GetDesc(&depthDesc);

    if (colorDesc.Width != depthDesc.Width || colorDesc.Height != depthDesc.Height ||
        colorDesc.SampleDesc.Count != 1u || depthDesc.SampleDesc.Count != 1u) {
      return false;
    }

    if (targetsReady_.load(std::memory_order_acquire) &&
        colorDesc.Width == impl_->targetWidth &&
        colorDesc.Height == impl_->targetHeight &&
        colorDesc.Format == impl_->cachedColorFormat &&
        depthDesc.Format == impl_->cachedDepthFormat) {
      return true;
    }

    ReleaseTargets();

    DXGI_FORMAT colorCopyFmt = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT colorViewFmt = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT depthCopyFmt = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT depthSrvFmt  = DXGI_FORMAT_UNKNOWN;
    if (!ResolveColorFormats(colorDesc.Format, colorCopyFmt, colorViewFmt) ||
        !ResolveDepthFormats(depthDesc.Format, depthCopyFmt, depthSrvFmt)) {
      logger::error(
        "VolumetricMistPass: unsupported render target formats (color={}, depth={})",
        static_cast<std::uint32_t>(colorDesc.Format),
        static_cast<std::uint32_t>(depthDesc.Format));
      return false;
    }

    const UINT fullW = colorDesc.Width;
    const UINT fullH = colorDesc.Height;
    const UINT halfW = std::max(1u, (fullW + 1u) / 2u);
    const UINT halfH = std::max(1u, (fullH + 1u) / 2u);

    auto makeTex2D = [this](UINT w, UINT h, DXGI_FORMAT fmt, UINT bindFlags, Microsoft::WRL::ComPtr<ID3D11Texture2D>& out) -> bool {
      D3D11_TEXTURE2D_DESC d{};
      d.Width            = w;
      d.Height           = h;
      d.MipLevels        = 1u;
      d.ArraySize        = 1u;
      d.Format           = fmt;
      d.SampleDesc.Count = 1u;
      d.Usage            = D3D11_USAGE_DEFAULT;
      d.BindFlags        = bindFlags;
      const HRESULT hr   = impl_->device->CreateTexture2D(&d, nullptr, out.ReleaseAndGetAddressOf());
      if (FAILED(hr) || !out) {
        lastErrorHr_.store(static_cast<std::uint32_t>(hr), std::memory_order_relaxed);
        logger::error(
          "VolumetricMistPass: CreateTexture2D({}x{}, fmt={}) failed (0x{:08X})",
          w,
          h,
          static_cast<std::uint32_t>(fmt),
          static_cast<std::uint32_t>(hr));
        return false;
      }
      return true;
    };

    auto makeSrv = [this](ID3D11Texture2D* tex, DXGI_FORMAT fmt, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& out) -> bool {
      D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
      sd.Format              = fmt;
      sd.ViewDimension       = D3D11_SRV_DIMENSION_TEXTURE2D;
      sd.Texture2D.MipLevels = 1u;
      const HRESULT hr       = impl_->device->CreateShaderResourceView(tex, &sd, out.ReleaseAndGetAddressOf());
      if (FAILED(hr) || !out) {
        lastErrorHr_.store(static_cast<std::uint32_t>(hr), std::memory_order_relaxed);
        return false;
      }
      return true;
    };

    auto makeUav = [this](ID3D11Texture2D* tex, DXGI_FORMAT fmt, Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView>& out) -> bool {
      D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};
      ud.Format             = fmt;
      ud.ViewDimension      = D3D11_UAV_DIMENSION_TEXTURE2D;
      ud.Texture2D.MipSlice = 0u;
      const HRESULT hr      = impl_->device->CreateUnorderedAccessView(tex, &ud, out.ReleaseAndGetAddressOf());
      if (FAILED(hr) || !out) {
        lastErrorHr_.store(static_cast<std::uint32_t>(hr), std::memory_order_relaxed);
        return false;
      }
      return true;
    };

    const bool ok =
      makeTex2D(fullW, fullH, colorCopyFmt, D3D11_BIND_SHADER_RESOURCE, impl_->sceneCopyTex) &&
      makeSrv(impl_->sceneCopyTex.Get(), colorViewFmt, impl_->sceneCopySrv) &&
      makeTex2D(depthDesc.Width, depthDesc.Height, depthCopyFmt, D3D11_BIND_SHADER_RESOURCE, impl_->depthCopyTex) &&
      makeSrv(impl_->depthCopyTex.Get(), depthSrvFmt, impl_->depthCopySrv) &&
      makeTex2D(halfW, halfH, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, impl_->fogHalfTex) &&
      makeSrv(impl_->fogHalfTex.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, impl_->fogHalfSrv) &&
      makeUav(impl_->fogHalfTex.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, impl_->fogHalfUav) &&
      makeTex2D(halfW, halfH, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, impl_->fogHalfDepthTex) &&
      makeSrv(impl_->fogHalfDepthTex.Get(), DXGI_FORMAT_R32_FLOAT, impl_->fogHalfDepthSrv) &&
      makeUav(impl_->fogHalfDepthTex.Get(), DXGI_FORMAT_R32_FLOAT, impl_->fogHalfDepthUav) &&
      makeTex2D(fullW, fullH, colorCopyFmt, D3D11_BIND_UNORDERED_ACCESS, impl_->outputTex) &&
      makeUav(impl_->outputTex.Get(), colorViewFmt, impl_->outputUav);

    if (!ok) {
      ReleaseTargets();
      return false;
    }

    impl_->targetWidth       = fullW;
    impl_->targetHeight      = fullH;
    impl_->halfWidth         = halfW;
    impl_->halfHeight        = halfH;
    impl_->cachedColorFormat = colorDesc.Format;
    impl_->cachedDepthFormat = depthDesc.Format;
    lastWidth_.store(fullW, std::memory_order_relaxed);
    lastHeight_.store(fullH, std::memory_order_relaxed);
    targetsReady_.store(true, std::memory_order_release);
    logger::info(
      "VolumetricMistPass: initialized targets {}x{} (half {}x{}, colorFmt={}, depthFmt={})",
      fullW,
      fullH,
      halfW,
      halfH,
      static_cast<std::uint32_t>(colorDesc.Format),
      static_cast<std::uint32_t>(depthDesc.Format));
    return true;
  }

  bool VolumetricMistPass::Install()
  {
    if (hookInstalled_.load(std::memory_order_acquire)) {
      return shadersReady_.load(std::memory_order_acquire);
    }

    auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
    if (!renderer) {
      logger::warn("VolumetricMistPass: BSGraphics::Renderer unavailable; using analytic Dark Mist fallback");
      return false;
    }

    const auto& rd = renderer->GetRuntimeData();
    impl_->device  = reinterpret_cast<ID3D11Device*>(rd.forwarder);
    impl_->context = reinterpret_cast<ID3D11DeviceContext*>(rd.context);
    if (!impl_->device || !impl_->context) {
      logger::warn("VolumetricMistPass: D3D11 device/context null; using analytic Dark Mist fallback");
      return false;
    }

    if (!CreateConstantBuffers() || !CompileShaders()) {
      logger::warn("VolumetricMistPass: shader/buffer init failed; using analytic Dark Mist fallback");
      return false;
    }

    const REL::Relocation<std::uintptr_t> imageSpaceCall{kWorldPostProcessId, kImageSpaceCallOffset};
    const auto                            callAddress = imageSpaceCall.address();
    if (*reinterpret_cast<const std::uint8_t*>(callAddress) != 0xE8) {
      logger::warn("VolumetricMistPass: unexpected opcode at world post-process site 0x{:X}; using analytic fallback", callAddress);
      return false;
    }

    auto* orig = reinterpret_cast<WorldPostProcessFn>(
      SKSE::GetTrampoline().write_call<5>(callAddress, &HookedWorldPostProcess));
    g_origWorldPostProcess = orig;
    origWorldPostProcess_  = reinterpret_cast<void*>(orig);
    hookInstalled_.store(true, std::memory_order_release);
    logger::info("VolumetricMistPass: installed world post-process hook (site=0x{:X})", callAddress);
    return true;
  }

  void VolumetricMistPass::PublishSnapshot(
    const Domain::GpuMistBuffer&            volumes,
    const Domain::GpuMistDisturbanceBuffer& disturbances)
  {
    std::scoped_lock lock(snapshotMutex_);
    pendingSnapshot_     = volumes;
    pendingDisturbances_ = disturbances;
  }

  void VolumetricMistPass::ClearSnapshot()
  {
    std::scoped_lock lock(snapshotMutex_);
    pendingSnapshot_     = {};
    pendingDisturbances_ = {};
  }

  VolumetricMistDiagnostics VolumetricMistPass::GetDiagnostics() const noexcept
  {
    VolumetricMistDiagnostics diag{};
    diag.hookInstalled       = hookInstalled_.load(std::memory_order_acquire);
    diag.shadersReady        = shadersReady_.load(std::memory_order_acquire);
    diag.targetsReady        = targetsReady_.load(std::memory_order_acquire);
    diag.renderedFrames      = renderedFrames_.load(std::memory_order_relaxed);
    diag.skippedFrames       = skippedFrames_.load(std::memory_order_relaxed);
    diag.lastWidth           = lastWidth_.load(std::memory_order_relaxed);
    diag.lastHeight          = lastHeight_.load(std::memory_order_relaxed);
    diag.lastUploadedVolumes = lastUploadedVolumes_.load(std::memory_order_relaxed);
    diag.lastPointLights     = lastPointLights_.load(std::memory_order_relaxed);
    diag.lastErrorHr         = lastErrorHr_.load(std::memory_order_relaxed);
    return diag;
  }

  void VolumetricMistPass::PopulateLighting(
    Domain::GpuMistFrameConstants& outFrame,
    const Domain::Float4&          cameraPos,
    std::uint32_t&                 outPointLightCount) const
  {
    bool               inInterior = false;
    RE::TESObjectCELL* cell       = nullptr;
    if (auto* player = RE::PlayerCharacter::GetSingleton()) {
      cell       = player->GetParentCell();
      inInterior = cell && cell->IsInteriorCell();
    }

    Domain::Float4 sunDir{0.35f, 0.35f, 0.87f, 0.48f};
    Domain::Float4 sunCol{0.45f, 0.43f, 0.40f, inInterior ? 1.0f : 0.0f};
    Domain::Float4 ambCol{0.16f, 0.18f, 0.22f, 0.0f};
    Domain::Float4 skyCol{0.20f, 0.24f, 0.30f, 0.0f};

    auto* ssn = RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
    if (!inInterior) {
      if (auto* sky = RE::Sky::GetSingleton()) {
        const auto& scSun = sky->skyColor[RE::TESWeather::ColorTypes::kSunlight];
        const auto& scAmb = sky->skyColor[RE::TESWeather::ColorTypes::kAmbient];
        const auto& scSky = sky->skyColor[RE::TESWeather::ColorTypes::kSkyUpper];
        const auto& scFog = sky->skyColor[RE::TESWeather::ColorTypes::kFogNear];

        sunCol.x = SrgbToLinear(scSun.red) * 1.25f;
        sunCol.y = SrgbToLinear(scSun.green) * 1.25f;
        sunCol.z = SrgbToLinear(scSun.blue) * 1.25f;

        float dalR = 0.0f;
        float dalG = 0.0f;
        float dalB = 0.0f;
        for (int axis = 0; axis < 3; ++axis) {
          for (int side = 0; side < 2; ++side) {
            dalR += sky->directionalAmbientColors[axis][side].red;
            dalG += sky->directionalAmbientColors[axis][side].green;
            dalB += sky->directionalAmbientColors[axis][side].blue;
          }
        }
        const float avgR   = dalR / 6.0f;
        const float avgG   = dalG / 6.0f;
        const float avgB   = dalB / 6.0f;
        const bool  hasDal = (avgR + avgG + avgB) > 1e-4f;
        ambCol.x           = std::max(SrgbToLinear(hasDal ? avgR : scAmb.red) * 0.85f, 0.025f);
        ambCol.y           = std::max(SrgbToLinear(hasDal ? avgG : scAmb.green) * 0.85f, 0.028f);
        ambCol.z           = std::max(SrgbToLinear(hasDal ? avgB : scAmb.blue) * 0.85f, 0.034f);

        skyCol.x = (SrgbToLinear(scFog.red) * 0.65f + SrgbToLinear(scSky.red) * 0.35f) * 0.80f;
        skyCol.y = (SrgbToLinear(scFog.green) * 0.65f + SrgbToLinear(scSky.green) * 0.35f) * 0.80f;
        skyCol.z = (SrgbToLinear(scFog.blue) * 0.65f + SrgbToLinear(scSky.blue) * 0.35f) * 0.80f;
      }

      if (ssn) {
        if (const auto* sunBs = ssn->GetRuntimeData().sunLight; sunBs && sunBs->light) {
          if (const auto* dirLight = netimmerse_cast<RE::NiDirectionalLight*>(sunBs->light.get())) {
            const auto& wd    = dirLight->GetWorldDirection();
            const float lenSq = wd.x * wd.x + wd.y * wd.y + wd.z * wd.z;
            if (std::isfinite(lenSq) && lenSq > 1e-6f) {
              const float invLen = 1.0f / std::sqrt(lenSq);
              sunDir.x           = -wd.x * invLen;
              sunDir.y           = -wd.y * invLen;
              sunDir.z           = -wd.z * invLen;
            }
          }
          const auto& lrt  = sunBs->light->GetLightRuntimeData();
          const float fade = std::clamp(std::isfinite(lrt.fade) ? lrt.fade : 1.0f, 0.0f, 4.0f);
          if (fade > 0.01f) {
            sunCol.x = SrgbToLinear(lrt.diffuse.red) * fade * 1.15f;
            sunCol.y = SrgbToLinear(lrt.diffuse.green) * fade * 1.15f;
            sunCol.z = SrgbToLinear(lrt.diffuse.blue) * fade * 1.15f;
          }
        }
      }
    } else if (cell) {
      if (const auto* interior = cell->GetLighting()) {
        const float ar = static_cast<float>(interior->ambient.red) / 255.0f;
        const float ag = static_cast<float>(interior->ambient.green) / 255.0f;
        const float ab = static_cast<float>(interior->ambient.blue) / 255.0f;
        const float dr = static_cast<float>(interior->directional.red) / 255.0f;
        const float dg = static_cast<float>(interior->directional.green) / 255.0f;
        const float db = static_cast<float>(interior->directional.blue) / 255.0f;
        const float fr = static_cast<float>(interior->fogColorNear.red) / 255.0f;
        const float fg = static_cast<float>(interior->fogColorNear.green) / 255.0f;
        const float fb = static_cast<float>(interior->fogColorNear.blue) / 255.0f;

        ambCol.x = std::max(SrgbToLinear(ar) * 0.95f, 0.045f);
        ambCol.y = std::max(SrgbToLinear(ag) * 0.95f, 0.045f);
        ambCol.z = std::max(SrgbToLinear(ab) * 0.95f, 0.048f);

        sunCol.x = SrgbToLinear(dr) * 0.70f;
        sunCol.y = SrgbToLinear(dg) * 0.70f;
        sunCol.z = SrgbToLinear(db) * 0.70f;

        skyCol.x = SrgbToLinear(fr) * 0.70f;
        skyCol.y = SrgbToLinear(fg) * 0.70f;
        skyCol.z = SrgbToLinear(fb) * 0.70f;
      }
    }

    std::vector<PointLightCandidate> candidates;
    if (ssn) {
      const auto& ssnRt = ssn->GetRuntimeData();
      candidates.reserve(16u);
      for (const auto& lightPtr : ssnRt.activeShadowLights) {
        CollectPointLight(lightPtr.get(), cameraPos, candidates);
      }
      for (const auto& lightPtr : ssnRt.activeLights) {
        CollectPointLight(lightPtr.get(), cameraPos, candidates);
      }
    }

    if (candidates.size() > Domain::kMaxGpuPointLights) {
      std::partial_sort(
        candidates.begin(),
        candidates.begin() + Domain::kMaxGpuPointLights,
        candidates.end(),
        [](const PointLightCandidate& lhs, const PointLightCandidate& rhs) { return lhs.distSq < rhs.distSq; });
      candidates.resize(Domain::kMaxGpuPointLights);
    }

    const std::uint32_t lightCount = static_cast<std::uint32_t>(candidates.size());
    outPointLightCount             = lightCount;
    ambCol.w                       = static_cast<float>(lightCount);
    for (std::uint32_t i = 0u; i < lightCount; ++i) {
      outFrame.pointLights[i] = candidates[i].light;
    }

    outFrame.sunDirAndAnisotropy  = sunDir;
    outFrame.sunColorAndInterior  = sunCol;
    outFrame.ambientAndLightCount = ambCol;
    outFrame.skyColorAndMisc      = skyCol;
  }

  void VolumetricMistPass::RenderFrame(std::int32_t inputRaw)
  {
    const auto input = static_cast<RE::RENDER_TARGET>(inputRaw);
    if (!impl_ || !impl_->device || !impl_->context ||
        !impl_->volumesCb || !impl_->frameCb || !impl_->disturbancesCb ||
        !impl_->raymarchCS || !impl_->compositeCS) {
      skippedFrames_.fetch_add(1u, std::memory_order_relaxed);
      return;
    }

    Domain::GpuMistBuffer            volumesSnapshot{};
    Domain::GpuMistDisturbanceBuffer disturbancesSnapshot{};
    {
      std::scoped_lock lock(snapshotMutex_);
      volumesSnapshot      = pendingSnapshot_;
      disturbancesSnapshot = pendingDisturbances_;
    }

    // Zero-cost idle fast-path: exit before touching any D3D11 textures or CS pipeline state.
    lastUploadedVolumes_.store(volumesSnapshot.volumeCount, std::memory_order_relaxed);
    if (volumesSnapshot.volumeCount == 0u || volumesSnapshot.globalIntensity <= 1e-4f || IsMistBlockedByMenu()) {
      skippedFrames_.fetch_add(1u, std::memory_order_relaxed);
      return;
    }

    auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
    auto* state    = RE::BSGraphics::State::GetSingleton();
    if (!renderer || !state || (input != RE::RENDER_TARGET::kMAIN && input != RE::RENDER_TARGET::kMAIN_COPY)) {
      skippedFrames_.fetch_add(1u, std::memory_order_relaxed);
      return;
    }

    const auto& rtData       = renderer->GetRuntimeData();
    const auto& dsData       = renderer->GetDepthStencilData();
    auto*       mainColorTex = reinterpret_cast<ID3D11Texture2D*>(rtData.renderTargets[input].texture);
    auto*       mainDepthTex = reinterpret_cast<ID3D11Texture2D*>(
      dsData.depthStencils[RE::RENDER_TARGET_DEPTHSTENCIL::kMAIN].texture);
    if (!mainColorTex || !mainDepthTex) {
      skippedFrames_.fetch_add(1u, std::memory_order_relaxed);
      return;
    }

    auto*                          worldCam = RE::Main::WorldRootCamera();
    Domain::MistCameraMatrixResult camMat{};
    Domain::Float4                 viewFwd{};
    RE::NiPoint3                   camPos{};
    RE::NiPoint2                   depthRange{15.0f, 400000.0f};
    const char*                    camSource = "none";

    if (const auto* camState = FindWorldCameraState(state, worldCam)) {
      if (TryExtractCameraFromViewData(camState->camViewData, camState->posAdjust, worldCam, camMat, viewFwd, camPos, depthRange)) {
        camSource = "CameraStateData";
      }
    }
    if (!camMat.valid) {
      if (auto* shadowState = RE::BSGraphics::RendererShadowState::GetSingleton()) {
        auto& shadowRt = shadowState->GetRuntimeData();
        if (TryExtractCameraFromViewData(
              shadowRt.cameraData.getEye(), shadowRt.posAdjust.getEye(), worldCam, camMat, viewFwd, camPos, depthRange)) {
          camSource = "RendererShadowState";
        }
      }
    }
    if (!camMat.valid) {
      if (!impl_->loggedCameraMatrixFail) {
        impl_->loggedCameraMatrixFail = true;
        logger::warn("VolumetricMistPass: failed to validate camera viewProjMat (fwdDot={:.3f})", camMat.forwardDot);
      }
      skippedFrames_.fetch_add(1u, std::memory_order_relaxed);
      return;
    }

    if (!EnsureTargets(mainColorTex, mainDepthTex)) {
      skippedFrames_.fetch_add(1u, std::memory_order_relaxed);
      return;
    }

    Domain::GpuMistFrameConstants frameCb{};
    std::memcpy(frameCb.invViewProj.data(), camMat.invViewProj.data(), sizeof(camMat.invViewProj));
    frameCb.cameraPosAndFrame = Domain::Float4{
      camPos.x,
      camPos.y,
      camPos.z,
      static_cast<float>(impl_->frameCounter++ & 0xFFu),
    };

    const auto& stateRt = state->GetRuntimeData();
    const float drW     = std::clamp(
      std::isfinite(stateRt.dynamicResolutionWidthRatio) && stateRt.dynamicResolutionWidthRatio > 0.05f
        ? stateRt.dynamicResolutionWidthRatio
        : 1.0f,
      0.25f,
      1.0f);
    const float drH = std::clamp(
      std::isfinite(stateRt.dynamicResolutionHeightRatio) && stateRt.dynamicResolutionHeightRatio > 0.05f
        ? stateRt.dynamicResolutionHeightRatio
        : 1.0f,
      0.25f,
      1.0f);
    frameCb.screenAndDr = Domain::Float4{
      static_cast<float>(impl_->targetWidth),
      static_cast<float>(impl_->targetHeight),
      drW,
      drH,
    };
    frameCb.halfResAndNearFar = Domain::Float4{
      static_cast<float>(impl_->halfWidth),
      static_cast<float>(impl_->halfHeight),
      depthRange.x,
      depthRange.y,
    };

    std::uint32_t pointLightCount = 0u;
    PopulateLighting(frameCb, frameCb.cameraPosAndFrame, pointLightCount);
    frameCb.skyColorAndMisc.w = (impl_->cachedColorFormat == DXGI_FORMAT_R11G11B10_FLOAT) ? 1.0f : 0.0f;
    if (auto* player = RE::PlayerCharacter::GetSingleton()) {
      const auto pPos = player->GetPosition();
      if (std::isfinite(pPos.x) && std::isfinite(pPos.y) && std::isfinite(pPos.z)) {
        frameCb.playerPosAndMisc = Domain::Float4{pPos.x, pPos.y, pPos.z + 75.0f, 1.0f};
      }
    }
    lastPointLights_.store(pointLightCount, std::memory_order_relaxed);

    auto*         ctx   = impl_->context;
    std::uint32_t mapHr = 0u;
    if (!UploadDynamicBuffer(ctx, impl_->volumesCb.Get(), &volumesSnapshot, sizeof(volumesSnapshot), mapHr) ||
        !UploadDynamicBuffer(ctx, impl_->frameCb.Get(), &frameCb, sizeof(frameCb), mapHr) ||
        !UploadDynamicBuffer(ctx, impl_->disturbancesCb.Get(), &disturbancesSnapshot, sizeof(disturbancesSnapshot), mapHr)) {
      lastErrorHr_.store(mapHr, std::memory_order_relaxed);
      skippedFrames_.fetch_add(1u, std::memory_order_relaxed);
      return;
    }

    // Save CS pipeline state so Skyrim / Community Shaders / ENB remain untouched.
    constexpr UINT              kMistConstantBuffers = Domain::kGpuMistDisturbancesSlot + 1u;
    ID3D11ComputeShader*        prevCS               = nullptr;
    ID3D11Buffer*               prevCBs[kMistConstantBuffers]{};
    ID3D11ShaderResourceView*   prevSRVs[4]{nullptr, nullptr, nullptr, nullptr};
    ID3D11UnorderedAccessView*  prevUAVs[2]{nullptr, nullptr};
    ctx->CSGetShader(&prevCS, nullptr, nullptr);
    ctx->CSGetConstantBuffers(Domain::kGpuMistVolumesSlot, kMistConstantBuffers, prevCBs);
    ctx->CSGetShaderResources(0u, 4u, prevSRVs);
    ctx->CSGetUnorderedAccessViews(0u, 2u, prevUAVs);

    ctx->CopySubresourceRegion(impl_->sceneCopyTex.Get(), 0u, 0u, 0u, 0u, mainColorTex, 0u, nullptr);
    ctx->CopySubresourceRegion(impl_->depthCopyTex.Get(), 0u, 0u, 0u, 0u, mainDepthTex, 0u, nullptr);

    ID3D11Buffer*              cbs[kMistConstantBuffers] = {impl_->volumesCb.Get(), impl_->frameCb.Get(), impl_->disturbancesCb.Get()};
    ID3D11UnorderedAccessView* nullUAVs[2]               = {nullptr, nullptr};
    ID3D11ShaderResourceView*  nullSRVs[4]               = {nullptr, nullptr, nullptr, nullptr};
    const UINT                 initialCounts[2]          = {static_cast<UINT>(-1), static_cast<UINT>(-1)};

    // Pass 1: half-res 3D volumetric raymarching.
    ctx->CSSetShader(impl_->raymarchCS.Get(), nullptr, 0u);
    ctx->CSSetConstantBuffers(Domain::kGpuMistVolumesSlot, kMistConstantBuffers, cbs);
    ID3D11ShaderResourceView*  raySrvs[4] = {impl_->depthCopySrv.Get(), nullptr, nullptr, nullptr};
    ID3D11UnorderedAccessView* rayUavs[2] = {impl_->fogHalfUav.Get(), impl_->fogHalfDepthUav.Get()};
    ctx->CSSetShaderResources(0u, 4u, raySrvs);
    ctx->CSSetUnorderedAccessViews(0u, 2u, rayUavs, initialCounts);
    ctx->Dispatch((impl_->halfWidth + 7u) / 8u, (impl_->halfHeight + 7u) / 8u, 1u);

    ctx->CSSetUnorderedAccessViews(0u, 2u, nullUAVs, initialCounts);

    // Pass 2: full-res depth-aware bilateral upsample & Beer-Lambert black-smoke absorption blend.
    ctx->CSSetShader(impl_->compositeCS.Get(), nullptr, 0u);
    ID3D11ShaderResourceView* compSrvs[4] = {
      impl_->depthCopySrv.Get(),
      impl_->sceneCopySrv.Get(),
      impl_->fogHalfSrv.Get(),
      impl_->fogHalfDepthSrv.Get(),
    };
    ID3D11UnorderedAccessView* compUavs[2] = {impl_->outputUav.Get(), nullptr};
    ctx->CSSetShaderResources(0u, 4u, compSrvs);
    ctx->CSSetUnorderedAccessViews(0u, 2u, compUavs, initialCounts);
    ctx->Dispatch((impl_->targetWidth + 7u) / 8u, (impl_->targetHeight + 7u) / 8u, 1u);

    ctx->CSSetUnorderedAccessViews(0u, 2u, nullUAVs, initialCounts);
    ctx->CSSetShaderResources(0u, 4u, nullSRVs);
    ctx->CopySubresourceRegion(mainColorTex, 0u, 0u, 0u, 0u, impl_->outputTex.Get(), 0u, nullptr);

    ctx->CSSetShader(prevCS, nullptr, 0u);
    ctx->CSSetConstantBuffers(Domain::kGpuMistVolumesSlot, kMistConstantBuffers, prevCBs);
    ctx->CSSetShaderResources(0u, 4u, prevSRVs);
    ctx->CSSetUnorderedAccessViews(0u, 2u, prevUAVs, initialCounts);

    if (prevCS) prevCS->Release();
    for (auto* ptr : prevCBs) {
      if (ptr) ptr->Release();
    }
    for (auto* ptr : prevSRVs) {
      if (ptr) ptr->Release();
    }
    for (auto* ptr : prevUAVs) {
      if (ptr) ptr->Release();
    }

    if (!impl_->loggedFirstActiveFrame) {
      impl_->loggedFirstActiveFrame = true;
      const auto& v0                = volumesSnapshot.volumes[0].centerAndRadius;
      logger::info(
        "VolumetricMistPass: rendered first black mist frame [src={}, vol0=({:.1f},{:.1f},{:.1f},r={:.0f}), lights={}, dr=({:.2f},{:.2f})]",
        camSource,
        v0.x,
        v0.y,
        v0.z,
        v0.w,
        pointLightCount,
        drW,
        drH);
    }

    renderedFrames_.fetch_add(1u, std::memory_order_relaxed);
  }
}  // namespace SITD::Engine
