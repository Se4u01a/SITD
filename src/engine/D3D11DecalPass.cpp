#include "PCH.h"
#include "engine/D3D11DecalPass.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace SITD::Engine
{
  using Microsoft::WRL::ComPtr;

  namespace
  {
    struct alignas(16) DecalConstantsGpu
    {
      float             invViewProj[4][4];
      float             circleColor[4];
      float             highAlertColor[4];
      float             coneColor[4];
      float             shadowTint[4];     // rgb = cool grade multiplier, a = grade strength
      float             shadowParams[4];   // x=desaturation, y=darken, z=shadowFade, w=circleLightIntensity
      float             vignetteParams[4]; // x=vignetteStrength, y=maxThreat, z=unused, w=unused
      float             visionParams[4];   // x=mainHalfRad, y=totalHalfRad, z=periphRadMult, w=visionConeOnly
      float             verticalParams[4]; // x=upRatio, y=downRatio, z=unused, w=unused
      float             playerRelPos[4];   // xyz = playerPos - camPos, w=unused
      float             sceneUvXform[4];   // xy = scale, zw = offset for viewport -> RTV texture UV
      float             params[4];         // x=dynResX, y=dynResY, z=time, w=enemyCount
      float             mistSpheres[D3D11DecalFrameData::kMaxMistClouds][4];
      float             mistFades[D3D11DecalFrameData::kMaxMistClouds];
      float             reflexParams[4];   // x=reflexActive, y=reflexFrac, z=mistCount, w=unused
      DecalEnemyGpuData enemies[D3D11DecalFrameData::kMaxEnemies];
    };
    static_assert(sizeof(DecalConstantsGpu) % 16 == 0);

    DXGI_FORMAT ToTypedSrvFormat(DXGI_FORMAT fmt) noexcept
    {
      switch (fmt) {
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
        case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        case DXGI_FORMAT_R32G32B32A32_TYPELESS: return DXGI_FORMAT_R32G32B32A32_FLOAT;
        default: return fmt;
      }
    }

    constexpr const char* kDecalShaderPart1 = R"HLSL(
Texture2D<float>  g_DepthTex   : register(t0);
Texture2D<float4> g_SceneTex   : register(t1);
SamplerState      g_PointClamp : register(s0);

struct EnemyData
{
    float4 relPosAndRadius; // xyz = enemyPos - camPos (at actor feet), w = visualRadius
    float4 coneAndFlags;    // x = coneProgress, y = coneYawRad, z = halfAngleRad, w = bitmask
    float4 facingAndPad;    // x = facingYawRad, y = visualAlphaScale, z = overlookDrop
};

cbuffer DecalCB : register(b0)
{
    row_major float4x4 g_InvViewProj;
    float4             g_CircleColor;
    float4             g_HighAlertColor;
    float4             g_ConeColor;
    float4             g_ShadowTint;     // rgb = cool grade tint, a = grade strength
    float4             g_ShadowParams;   // x = desaturation, y = darken, z = shadowFade, w = circleLightIntensity
    float4             g_VignetteParams; // x = vignetteStrength, y = maxThreat
    float4             g_VisionParams;   // x = mainHalfRad, y = totalHalfRad, z = periphRadMult, w = visionConeOnly
    float4             g_VerticalParams; // x = upRatio, y = downRatio
    float4             g_PlayerRelPos;   // xyz = playerPos - camPos
    float4             g_SceneUvXform;   // xy = scale, zw = offset
    float4             g_Params;         // x = dynResX, y = dynResY, z = time, w = enemyCount
    float4             g_MistSpheres[4]; // xyz = center - camPos, w = radius
    float4             g_MistFades;      // x..w fade per cloud [0..1]
    float4             g_ReflexParams;   // x = reflexActive, y = reflexFrac, z = mistCount, w = unused
    EnemyData          g_Enemies[32];
};

struct VSOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut VSMain(uint id : SV_VertexID)
{
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.uv  = uv;
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

float4 PSMain(VSOut input) : SV_Target
{
    float2 sceneUV = input.uv * g_SceneUvXform.xy + g_SceneUvXform.zw;
    float4 src     = g_SceneTex.SampleLevel(g_PointClamp, sceneUV, 0);
    float3 sceneRGB = src.rgb;

    float fade       = saturate(g_ShadowParams.z);
    uint  mistCount  = min((uint)round(g_ReflexParams.z), 4u);
    bool  reflexOn   = (g_ReflexParams.x > 0.5);
    if (fade <= 0.001 && mistCount == 0u && !reflexOn) {
        return src;
    }

    // 1. Splinter Cell style desaturation & cool shadow-blue grading (keeps scene naturally readable).
    float  desatStrength = saturate(g_ShadowParams.x) * fade;
    float  dimStrength   = saturate(g_ShadowParams.y) * fade;
    float  luma          = dot(sceneRGB, float3(0.2126, 0.7152, 0.0722));
    float3 desatRGB      = lerp(sceneRGB, float3(luma, luma, luma), desatStrength);
    float3 coolMul       = g_ShadowTint.rgb * 1.12;
    float3 col           = lerp(desatRGB, desatRGB * coolMul, saturate(g_ShadowTint.a) * fade);
    col                 *= (1.0 - dimStrength);

    // 2. Ground-only multiplicative detection illumination & dark crimson alert cones.
    float2 depthUV = input.uv * g_Params.xy;
    float  depth   = g_DepthTex.SampleLevel(g_PointClamp, depthUV, 0).r;
    uint   count   = min((uint)g_Params.w, 32u);

    if (fade > 0.001 && count > 0u && depth > 0.00001 && depth < 0.99995) {
        float4 ndc  = float4(input.uv.x * 2.0 - 1.0, (1.0 - input.uv.y) * 2.0 - 1.0, depth, 1.0);
        float4 relH = mul(g_InvViewProj, ndc);
        if (abs(relH.w) > 1e-6) {
            float3 relPos = relH.xyz / relH.w;

            // Strict ground-normal filter: drapes cleanly over terrain, roads, stairs, and hills
            // while rejecting vertical walls, tree trunks, grass blade sides, and creature flanks.
            float3 ddxP = ddx(relPos);
            float3 ddyP = ddy(relPos);
            float3 nrm  = cross(ddxP, ddyP);
            float  nLen = length(nrm);
            float  slopeMask = (nLen > 1e-5) ? smoothstep(0.46, 0.78, abs(nrm.z / nLen)) : 0.0;

            // Exclude player's own 3rd-person body/cloak/quiver and 1st-person hands/dagger.
            float3 pDelta      = relPos - g_PlayerRelPos.xyz;
            float  pR          = length(pDelta.xy);
            float  playerBody  = smoothstep(3.0, 14.0, pDelta.z) * (1.0 - smoothstep(130.0, 165.0, pDelta.z)) *
                                 (1.0 - smoothstep(26.0, 48.0, pR));
            float  viewModel   = 1.0 - smoothstep(18.0, 58.0, length(relPos));
            float  selfExclude = saturate(1.0 - max(playerBody, viewModel));

            if (slopeMask * selfExclude > 0.002) {
                float  unionSd      = 1e5;
                float  unionGround  = 0.0;
                float  combinedLit  = 0.0;
                float  accumWeight  = 0.0;
                float3 accumTint    = g_CircleColor.rgb;
                float  accumBoost   = 0.0;
                float  maxConeAlpha = 0.0;

                float mainHalf        = g_VisionParams.x;
                float totalHalf       = max(mainHalf, g_VisionParams.y);
                float periphRadMult   = clamp(g_VisionParams.z, 0.30, 1.00);
                float coneOnly        = g_VisionParams.w;
                float vUpRatio        = max(0.05, g_VerticalParams.x);
                float vDownRatio      = max(0.05, g_VerticalParams.y);
                float hgRangePerDrop  = max(0.0, g_VerticalParams.z);
                float hgMaxRangeMult  = max(1.0, g_VerticalParams.w);
                float hgDeadZoneSlope = max(0.0, g_VignetteParams.z);
                float mistCloseVisR   = max(0.0, g_VignetteParams.w);

                float mistGroundSuppress = 0.0;
                [unroll]
                for (uint m = 0; m < 4u; ++m)
                {
                    if (m < mistCount) {
                        float3 mCenter = g_MistSpheres[m].xyz;
                        float  mRad    = max(g_MistSpheres[m].w, 1.0);
                        float  mFade   = saturate(g_MistFades[m]);
                        float  dMist   = length(relPos - mCenter);
                        float  inside  = (1.0 - smoothstep(mRad * 0.72, mRad * 1.05, dMist)) * mFade;
                        mistGroundSuppress = max(mistGroundSuppress, inside);
                    }
                }
                float mistVisKeep = saturate(1.0 - mistGroundSuppress * 0.92);

                [loop]
                for (uint i = 0; i < count; ++i)
                {
                    float3 enemyRel     = g_Enemies[i].relPosAndRadius.xyz;
                    float  radius       = g_Enemies[i].relPosAndRadius.w;
                    float  overlookDrop = max(0.0, g_Enemies[i].facingAndPad.z);
                    float3 delta        = relPos - enemyRel;

                    float maxPossibleRadius = (overlookDrop > 1.0) ? (radius * hgMaxRangeMult) : radius;
                    float maxPossibleDrop   = max(radius * vDownRatio, (overlookDrop > 1.0) ? (overlookDrop + 65.0) : 0.0);

                    float r = length(delta.xy);
                    if (r > maxPossibleRadius * 1.25 + 155.0 || delta.z > radius * vUpRatio + 16.0 || -delta.z > maxPossibleDrop + 30.0) {
                        continue;
                    }

                    // Adaptive ground envelope clamped to vertical detection limits (extended downward on overlooks only).
                    float maxRise   = min(10.0 + r * 0.42, radius * vUpRatio);
                    float baseDrop  = min(28.0 + r * 0.50, radius * vDownRatio);
                    float maxDrop   = (overlookDrop > 1.0) ? max(baseDrop, overlookDrop + 65.0) : baseDrop;
                    float zMask     = (1.0 - smoothstep(0.0, 14.0, max(0.0,  delta.z - maxRise))) *
                                      (1.0 - smoothstep(0.0, 28.0, max(0.0, -delta.z - maxDrop)));
                    float actorBody = smoothstep(3.0, 14.0, delta.z) * (1.0 - smoothstep(34.0, 62.0, r));
                    float groundMask = zMask * slopeMask * (1.0 - actorBody) * selfExclude;
                    if (groundMask <= 0.002) {
                        continue;
                    }

                    float effDrop     = (overlookDrop > 1.0) ? min(max(0.0, -delta.z), overlookDrop) : 0.0;
                    float localRadius = (overlookDrop > 1.0)
                                        ? min(radius + max(0.0, effDrop - 90.0) * hgRangePerDrop, radius * hgMaxRangeMult)
                                        : radius;
                    float deadZoneR   = (overlookDrop > 1.0) ? (max(0.0, effDrop - 120.0) * hgDeadZoneSlope) : 0.0;

                    uint  bits        = (uint)round(g_Enemies[i].coneAndFlags.w);
                    bool  hasLOS      = (bits & 1u) != 0u;
                    bool  isHighAlert = (bits & 2u) != 0u;
                    bool  isHighLevel = (bits & 4u) != 0u;
                    bool  isSpotter   = (bits & 8u) != 0u;
                    float losAlpha    = hasLOS ? 1.0 : 0.35;
                    float npcAlpha    = saturate(g_Enemies[i].facingAndPad.y);
                    if (npcAlpha <= 0.002) {
                        continue;
                    }

                    float aa = clamp(fwidth(r) * 1.25, 1.5, 16.0);

                    // Enemy-local forward/right basis (Skyrim yaw: 0 = +Y North, +pi/2 = +X East).
                    float  facingYaw = g_Enemies[i].facingAndPad.x;
                    float2 fwd       = float2(sin(facingYaw), cos(facingYaw));
                    float2 right     = float2(cos(facingYaw), -sin(facingYaw));
                    float  localFwd  = dot(delta.xy, fwd);
                    float  localSide = abs(dot(delta.xy, right));
                    float  lookDiff  = atan2(localSide, localFwd);  // [0, pi]

                    // Exact Euclidean rounded circular-sector SDF (sdPie + smooth-max corner rounding).
                    float sectorRadius = localRadius;
                    if (coneOnly > 0.5 && periphRadMult < 0.999 && totalHalf > mainHalf + 1e-4) {
                        sectorRadius = localRadius * lerp(1.0, periphRadMult, smoothstep(mainHalf, totalHalf, lookDiff));
                    }
                    float sd = r - sectorRadius;
                    if (coneOnly > 0.5) {
                        float2 q       = float2(localSide, localFwd);
                        float2 cs      = float2(sin(totalHalf), cos(totalHalf));
                        float  l       = r - sectorRadius;
                        float  m       = length(q - cs * clamp(dot(q, cs), 0.0, sectorRadius));
                        float  dSide   = m * sign(cs.y * q.x - cs.x * q.y);
                        float  cornerR = clamp(sectorRadius * 0.16, 26.0, 68.0);
                        float  hc      = saturate(0.5 - 0.5 * (dSide - l) / cornerR);
                        sd             = lerp(dSide, l, hc) + cornerR * hc * (1.0 - hc);
                    }
                    if (deadZoneR > 1.0) {
                        float dInner = deadZoneR - r;
                        float hIn    = saturate(0.5 - 0.5 * (sd - dInner) / 28.0);
                        sd           = lerp(sd, dInner, hIn) + 28.0 * hIn * (1.0 - hIn);
                    }

                    // Smooth-union merge for full-weight NPCs only (dimmed neutrals never cast dark outer halos).
                    if (npcAlpha >= 0.50) {
                        float maskedSd = sd + (1.0 - groundMask) * 140.0;
                        if (unionSd > 1e4) {
                            unionSd = maskedSd;
                        } else {
                            float k = 52.0;
                            float h = saturate(0.5 + 0.5 * (unionSd - maskedSd) / k);
                            unionSd = lerp(unionSd, maskedSd, h) - k * h * (1.0 - h);
                        }
                        unionGround = max(unionGround, groundMask * losAlpha);
                    }

                    // Single unified cone with clean constant-width shadow blur & continuous center-to-peripheral fade.
                    float edgeBlur   = max(aa * 2.0, clamp(localRadius * 0.14, 24.0, 72.0));
                    float shapeMask  = 1.0 - smoothstep(-edgeBlur, edgeBlur * 0.30, sd);
                    shapeMask        = shapeMask * shapeMask * (3.0 - 2.0 * shapeMask);
                    float originSoft = smoothstep(8.0, 36.0, r);
                    shapeMask       *= originSoft;

                    float angFrac    = saturate(lookDiff / max(totalHalf, 0.05));
                    float angFade    = (coneOnly > 0.5)
                                       ? lerp(0.38, 1.00, pow(cos(angFrac * 1.5707963), 0.72))
                                       : lerp(0.55, 1.00, 0.5 + 0.5 * cos(lookDiff));
                    float normR         = saturate(r / max(sectorRadius, 1.0));
                    float radFade       = lerp(1.00, 0.74, normR * normR);
                    float closeKeep     = (mistCloseVisR > 1.0)
                                          ? (1.0 - smoothstep(mistCloseVisR * 0.80, mistCloseVisR * 1.08, r))
                                          : 0.0;
                    float enemyMistKeep = max(mistVisKeep, closeKeep);
                    float enemyLit      = shapeMask * angFade * radFade * groundMask * losAlpha * npcAlpha * enemyMistKeep;

                    float4 baseCol   = isSpotter ? float4(1.0, 0.42, 0.14, 0.95) : (isHighAlert ? g_HighAlertColor : g_CircleColor);
                    float  threatMul = isSpotter ? 1.55 : (isHighAlert ? 1.35 : (isHighLevel ? 1.18 : 1.0));
                    float  boost     = g_ShadowParams.w * baseCol.a * threatMul;

                    // Smooth-max lit combination prevents double-brightening and sharp seams where cones overlap.
                    if (enemyLit > 0.001) {
                        float sk    = 0.14;
                        float sh    = saturate(0.5 + 0.5 * (enemyLit - combinedLit) / sk);
                        combinedLit = saturate(lerp(combinedLit, enemyLit, sh) + sk * sh * (1.0 - sh));

                        float wCol  = enemyLit * enemyLit * (isHighAlert ? 2.0 : 1.0);
                        accumTint   = (accumWeight <= 1e-5) ? (baseCol.rgb * wCol) : (accumTint + baseCol.rgb * wCol);
                        accumBoost += boost * wCol;
                        accumWeight += wCol;
                    }

                    // Growing dark crimson Alert Cone (rounded circular-sector SDF with silky shadow blur).
)HLSL";

    constexpr const char* kDecalShaderPart2 = R"HLSL(
                    float coneProg = g_Enemies[i].coneAndFlags.x;
                    if (coneProg > 0.005) {
                        float coneLen = max(localRadius * saturate(coneProg), 8.0);
                        if (r <= coneLen + 72.0) {
                            float  coneYaw   = g_Enemies[i].coneAndFlags.y;
                            float  halfAng   = g_Enemies[i].coneAndFlags.z;
                            float2 cfwd      = float2(sin(coneYaw), cos(coneYaw));
                            float2 cright    = float2(cos(coneYaw), -sin(coneYaw));
                            float2 cq        = float2(abs(dot(delta.xy, cright)), dot(delta.xy, cfwd));
                            float2 ccs       = float2(sin(halfAng), cos(halfAng));
                            float  cl        = r - coneLen;
                            float  cm        = length(cq - ccs * clamp(dot(cq, ccs), 0.0, coneLen));
                            float  cdSide    = cm * sign(ccs.y * cq.x - ccs.x * cq.y);
                            float  cCornerR  = clamp(coneLen * 0.22, 16.0, 52.0);
                            float  chc       = saturate(0.5 - 0.5 * (cdSide - cl) / cCornerR);
                            float  coneSd    = lerp(cdSide, cl, chc) + cCornerR * chc * (1.0 - chc);
                            if (deadZoneR > 1.0) {
                                float cdInner = deadZoneR - r;
                                float chIn    = saturate(0.5 - 0.5 * (coneSd - cdInner) / 24.0);
                                coneSd        = lerp(coneSd, cdInner, chIn) + 24.0 * chIn * (1.0 - chIn);
                            }

                            float coneBlur   = max(aa * 2.5, clamp(coneLen * 0.20, 18.0, 68.0));
                            float coneShape  = 1.0 - smoothstep(-coneBlur, coneBlur * 0.35, coneSd);
                            coneShape        = coneShape * coneShape * (3.0 - 2.0 * coneShape);
                            float coneOrigin = smoothstep(4.0, 26.0, r);
                            float coneMask   = coneShape * coneOrigin * groundMask * (hasLOS ? 1.0 : 0.40);
                            float radialGrad = lerp(0.96, 0.70, saturate(r / max(coneLen, 1.0)));
                            float pulse      = isSpotter
                                               ? (1.25 + 0.25 * sin(g_Params.z * 14.0))
                                               : (1.0 + 0.10 * smoothstep(0.65, 1.0, coneProg) * sin(g_Params.z * 8.0));

                            maxConeAlpha = max(maxConeAlpha, saturate(coneMask * radialGrad * g_ConeColor.a * pulse * enemyMistKeep));
                        }
                    }
                }

                // Single unified outer soft dark halo computed on the merged silhouette (zero crossing stripes).
                if (unionSd < 130.0 && unionGround > 0.002) {
                    float haloIn  = smoothstep(-8.0, 26.0, unionSd);
                    float haloOut = 1.0 - smoothstep(22.0, 115.0, unionSd);
                    float haloW   = haloIn * haloOut * unionGround;
                    if (haloW > 0.002) {
                        float haloDarken = lerp(0.20, 0.42, smoothstep(0.22, 0.72, luma));
                        col *= (1.0 - saturate(haloW * haloDarken * fade));
                    }
                }

                // Unified lit fill bridges narrow smin merges cleanly without dark gaps.
                float unionFill = 1.0 - smoothstep(-48.0, 14.0, unionSd);
                unionFill       = unionFill * unionFill * (3.0 - 2.0 * unionFill) * unionGround;
                float finalLit  = saturate(max(combinedLit, unionFill * 0.52));

                // Adaptive silvery-blue ground illumination: lifts dark caves/grass cleanly while tapering
                // multiplicative boost to zero on sunlit cobblestone/snow so surface detail never clips white.
                if (finalLit > 0.002) {
                    float3 mergedTint    = (accumWeight > 1e-5) ? (accumTint / accumWeight) : g_CircleColor.rgb;
                    float  mergedBoost   = (accumWeight > 1e-5) ? (accumBoost / accumWeight) : (g_ShadowParams.w * g_CircleColor.a);
                    float  w             = saturate(pow(finalLit, 0.82) * fade);
                    float  boostAmt      = saturate(mergedBoost * 1.05);
                    float  brightAtten   = 1.0 - smoothstep(0.42, 0.78, luma);
                    float3 neutralGround = lerp(float3(luma, luma, luma), sceneRGB, lerp(0.45, 0.18, brightAtten));
                    float  darkLift      = (1.0 - smoothstep(0.16, 0.62, luma)) * 0.22 * boostAmt;
                    float  brightGuard   = 1.0 + 0.52 * boostAmt * brightAtten;
                    float3 rawLit        = neutralGround * brightGuard * lerp(float3(1.0, 1.0, 1.0), mergedTint, 0.72) +
                                           mergedTint * darkLift;
                    float3 litGround     = rawLit / (1.0 + max(rawLit - 0.58, 0.0) * 1.45);
                    float3 brightTint    = lerp(sceneRGB, sceneRGB * lerp(float3(0.92, 0.96, 1.04), mergedTint, 0.45), 0.35 * boostAmt);
                    litGround            = lerp(brightTint, litGround, brightAtten);
                    col                  = lerp(col, litGround, w);
                }

                // Apply deep diffused crimson alert shadow (preserves ground contrast without hard painted edges).
                if (maxConeAlpha > 0.002) {
                    float  cW         = smoothstep(0.0, 1.0, saturate(maxConeAlpha * fade));
                    float3 coneShadow = lerp(col * float3(0.74, 0.16, 0.16), g_ConeColor.rgb * (0.36 + 0.92 * luma), 0.56) + g_ConeColor.rgb * 0.04;
                    col               = lerp(col, coneShadow, cW);
                }
            }
        }
    }

    // 2b. Analytic volumetric 3D Dark Mist fallback spheres (skipped when VolumetricMistPass rendered real 3D mist).
    if (mistCount > 0u && g_ReflexParams.w < 0.5) {
        float  rayDepth = (depth > 0.00001 && depth < 0.99995) ? depth : 0.9999;
        float4 ndcRay   = float4(input.uv.x * 2.0 - 1.0, (1.0 - input.uv.y) * 2.0 - 1.0, rayDepth, 1.0);
        float4 relRayH  = mul(g_InvViewProj, ndcRay);
        if (abs(relRayH.w) > 1e-6) {
            float3 relRay    = relRayH.xyz / relRayH.w;
            float  sceneDist = (depth > 0.00001 && depth < 0.99995) ? length(relRay) : 100000.0;
            float  rayLen    = length(relRay);
            if (rayLen > 1e-4) {
                float3 rayDir = relRay / rayLen;
                [unroll]
                for (uint m = 0; m < 4u; ++m)
                {
                    if (m < mistCount) {
                        float3 mCenter = g_MistSpheres[m].xyz;
                        float  mRad    = max(g_MistSpheres[m].w, 1.0);
                        float  mFade   = saturate(g_MistFades[m]);
                        float  b       = dot(rayDir, mCenter);
                        float  c       = dot(mCenter, mCenter) - mRad * mRad;
                        float  disc    = b * b - c;
                        if (disc > 0.0 && mFade > 0.005) {
                            float sDisc = sqrt(disc);
                            float t0    = max(0.0, b - sDisc);
                            float t1    = min(sceneDist, b + sDisc);
                            float seg   = max(0.0, t1 - t0);
                            if (seg > 0.5) {
                                float3 midP    = rayDir * (0.5 * (t0 + t1)) - mCenter;
                                float  wisp    = 0.85 + 0.15 * sin(midP.x * 0.032 + g_Params.z * 1.4) * cos(midP.y * 0.028 - g_Params.z * 1.1);
                                float  optical = saturate(1.0 - exp(-seg / max(mRad * 0.62, 1.0) * 1.45 * wisp));
                                float  edge    = 1.0 - saturate(length(midP) / mRad);
                                float3 mistCol = lerp(float3(0.035, 0.030, 0.065), float3(0.16, 0.11, 0.28), pow(edge, 0.75) * 0.35 + 0.15);
                                col            = lerp(col, mistCol, saturate(optical * 0.78 * mFade));
                            }
                        }
                    }
                }
            }
        }
    }

    // 3. The Last of Us / Assassin's Creed smooth photographic radial vignette + Reflex Window crimson-gold pulse.
    float vigStrength = saturate(g_VignetteParams.x) * fade;
    if (vigStrength > 0.002) {
        float2 centered = (input.uv - 0.5) * 2.0;  // [-1, +1]: 0 at center, 1.0 at edges, 1.414 at corners
        float  radDist  = length(centered);
        float  vigMask  = smoothstep(0.42, 1.15, radDist);
        vigMask         = pow(vigMask, 1.35);
        float  threat   = saturate(g_VignetteParams.y);
        float3 vigCol   = lerp(float3(0.004, 0.006, 0.014), float3(0.28, 0.012, 0.012), threat);
        col             = lerp(col, vigCol, saturate(vigMask * vigStrength));
    }
    if (reflexOn) {
        float2 centered  = (input.uv - 0.5) * 2.0;
        float  radDist   = length(centered);
        float  pulse     = 0.75 + 0.25 * sin(g_Params.z * 12.0);
        float  rMask     = pow(smoothstep(0.36, 1.12, radDist), 1.25);
        float3 rCol      = lerp(float3(0.55, 0.06, 0.04), float3(0.95, 0.58, 0.12), saturate(g_ReflexParams.y));
        col              = lerp(col, rCol, saturate(rMask * 0.58 * pulse));
    }

    return float4(max(col, 0.0), 1.0);
}
)HLSL";

    bool Invert4x4Double(const double m[4][4], double out[4][4]) noexcept
    {
      double aug[4][8]{};
      for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
          aug[r][c]     = m[r][c];
          aug[r][c + 4] = (r == c) ? 1.0 : 0.0;
        }
      }

      for (int col = 0; col < 4; ++col) {
        int    pivotRow = col;
        double maxAbs   = std::fabs(aug[col][col]);
        for (int r = col + 1; r < 4; ++r) {
          const double v = std::fabs(aug[r][col]);
          if (v > maxAbs) {
            maxAbs   = v;
            pivotRow = r;
          }
        }
        if (maxAbs < 1e-12) {
          return false;
        }
        if (pivotRow != col) {
          for (int c = 0; c < 8; ++c) {
            std::swap(aug[col][c], aug[pivotRow][c]);
          }
        }

        const double invPivot = 1.0 / aug[col][col];
        for (int c = 0; c < 8; ++c) {
          aug[col][c] *= invPivot;
        }

        for (int r = 0; r < 4; ++r) {
          if (r == col) continue;
          const double factor = aug[r][col];
          if (factor == 0.0) continue;
          for (int c = 0; c < 8; ++c) {
            aug[r][c] -= factor * aug[col][c];
          }
        }
      }

      for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
          out[r][c] = aug[r][c + 4];
        }
      }
      return true;
    }
  }  // namespace

  struct D3D11DecalPass::Impl
  {
    ComPtr<ID3D11VertexShader>       vs;
    ComPtr<ID3D11PixelShader>        ps;
    ComPtr<ID3D11Buffer>             cb;
    ComPtr<ID3D11SamplerState>       pointClamp;
    ComPtr<ID3D11BlendState>         opaqueBlend;
    ComPtr<ID3D11RasterizerState>    rasterizer;
    ComPtr<ID3D11DepthStencilState>  depthDisabled;

    // Lazy-cached backbuffer copy for sampling Skyrim's rendered scene color.
    ComPtr<ID3D11Texture2D>          sceneCopyTex;
    ComPtr<ID3D11ShaderResourceView> sceneCopySRV;
    UINT                             sceneCopyW{0};
    UINT                             sceneCopyH{0};
    DXGI_FORMAT                      sceneCopyTexFmt{DXGI_FORMAT_UNKNOWN};
    DXGI_FORMAT                      sceneCopySrvFmt{DXGI_FORMAT_UNKNOWN};
    bool                             hasCommunityShaders{false};
    bool                             loggedFirstDraw{false};

    bool EnsureSceneCopy(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& srcDesc, DXGI_FORMAT viewFormat)
    {
      const DXGI_FORMAT preferredFmt = (viewFormat != DXGI_FORMAT_UNKNOWN) ? viewFormat : srcDesc.Format;
      const DXGI_FORMAT srvFmt       = ToTypedSrvFormat(preferredFmt);
      const DXGI_FORMAT texFmt       = (srcDesc.SampleDesc.Count > 1) ? srvFmt : srcDesc.Format;
      if (sceneCopyTex && sceneCopySRV && sceneCopyW == srcDesc.Width && sceneCopyH == srcDesc.Height &&
          sceneCopyTexFmt == texFmt && sceneCopySrvFmt == srvFmt) {
        return true;
      }

      sceneCopySRV.Reset();
      sceneCopyTex.Reset();

      D3D11_TEXTURE2D_DESC desc{};
      desc.Width              = srcDesc.Width;
      desc.Height             = srcDesc.Height;
      desc.MipLevels          = 1;
      desc.ArraySize          = 1;
      desc.Format             = texFmt;
      desc.SampleDesc.Count   = 1;
      desc.SampleDesc.Quality = 0;
      desc.Usage              = D3D11_USAGE_DEFAULT;
      desc.BindFlags          = D3D11_BIND_SHADER_RESOURCE;

      if (FAILED(device->CreateTexture2D(&desc, nullptr, &sceneCopyTex))) {
        return false;
      }

      D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
      srvDesc.Format                    = srvFmt;
      srvDesc.ViewDimension             = D3D11_SRV_DIMENSION_TEXTURE2D;
      srvDesc.Texture2D.MostDetailedMip = 0;
      srvDesc.Texture2D.MipLevels       = 1;
      if (FAILED(device->CreateShaderResourceView(sceneCopyTex.Get(), &srvDesc, &sceneCopySRV))) {
        sceneCopyTex.Reset();
        return false;
      }

      sceneCopyW      = srcDesc.Width;
      sceneCopyH      = srcDesc.Height;
      sceneCopyTexFmt = texFmt;
      sceneCopySrvFmt = srvFmt;
      return true;
    }
  };

  D3D11DecalPass::~D3D11DecalPass()
  {
    Shutdown();
  }

  bool D3D11DecalPass::Initialize()
  {
    if (initAttempted_) {
      return ready_;
    }
    initAttempted_ = true;

    auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
    if (!renderer) {
      logger::warn("D3D11DecalPass: BSGraphics::Renderer unavailable; falling back to ImGui");
      return false;
    }

    auto* device = reinterpret_cast<ID3D11Device*>(renderer->GetRuntimeData().forwarder);
    if (!device) {
      logger::warn("D3D11DecalPass: ID3D11Device unavailable; falling back to ImGui");
      return false;
    }

    auto impl = std::make_unique<Impl>();

    std::string shaderSource;
    shaderSource.reserve(std::strlen(kDecalShaderPart1) + std::strlen(kDecalShaderPart2));
    shaderSource.append(kDecalShaderPart1);
    shaderSource.append(kDecalShaderPart2);

    auto compileShader = [&shaderSource](const char* entry, const char* profile, ComPtr<ID3DBlob>& outBlob) -> bool {
      ComPtr<ID3DBlob> errBlob;
      const HRESULT    hr = D3DCompile(
        shaderSource.c_str(),
        shaderSource.size(),
        "SITD_StealthVision.hlsl",
        nullptr,
        nullptr,
        entry,
        profile,
        D3DCOMPILE_OPTIMIZATION_LEVEL3,
        0,
        &outBlob,
        &errBlob);
      if (FAILED(hr) || !outBlob) {
        logger::error(
          "D3D11DecalPass: shader '{}' ({}) compile failed (hr=0x{:08X}): {}",
          entry,
          profile,
          static_cast<std::uint32_t>(hr),
          errBlob ? static_cast<const char*>(errBlob->GetBufferPointer()) : "<none>");
        return false;
      }
      return true;
    };

    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    if (!compileShader("VSMain", "vs_5_0", vsBlob) || !compileShader("PSMain", "ps_5_0", psBlob)) {
      return false;
    }

    if (FAILED(device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &impl->vs)) ||
        FAILED(device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &impl->ps))) {
      logger::error("D3D11DecalPass: failed to create D3D11 shaders");
      return false;
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth      = sizeof(DecalConstantsGpu);
    cbDesc.Usage          = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags      = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateBuffer(&cbDesc, nullptr, &impl->cb))) {
      logger::error("D3D11DecalPass: failed to create constant buffer");
      return false;
    }

    D3D11_SAMPLER_DESC sampDesc{};
    sampDesc.Filter         = D3D11_FILTER_MIN_MAG_MIP_POINT;
    sampDesc.AddressU       = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressV       = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressW       = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sampDesc.MaxLOD         = D3D11_FLOAT32_MAX;
    if (FAILED(device->CreateSamplerState(&sampDesc, &impl->pointClamp))) {
      logger::error("D3D11DecalPass: failed to create sampler state");
      return false;
    }

    D3D11_BLEND_DESC blendDesc{};
    blendDesc.RenderTarget[0].BlendEnable           = FALSE;
    blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(device->CreateBlendState(&blendDesc, &impl->opaqueBlend))) {
      logger::error("D3D11DecalPass: failed to create blend state");
      return false;
    }

    D3D11_RASTERIZER_DESC rsDesc{};
    rsDesc.FillMode        = D3D11_FILL_SOLID;
    rsDesc.CullMode        = D3D11_CULL_NONE;
    rsDesc.DepthClipEnable = FALSE;
    rsDesc.ScissorEnable   = FALSE;
    if (FAILED(device->CreateRasterizerState(&rsDesc, &impl->rasterizer))) {
      logger::error("D3D11DecalPass: failed to create rasterizer state");
      return false;
    }

    D3D11_DEPTH_STENCIL_DESC dsDesc{};
    dsDesc.DepthEnable    = FALSE;
    dsDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dsDesc.StencilEnable  = FALSE;
    if (FAILED(device->CreateDepthStencilState(&dsDesc, &impl->depthDisabled))) {
      logger::error("D3D11DecalPass: failed to create depth-stencil state");
      return false;
    }

    impl->hasCommunityShaders = (GetModuleHandleW(L"CommunityShaders.dll") != nullptr);
    impl_                     = impl.release();
    ready_                    = true;
    logger::info(
      "Initialized native D3D11DecalPass (Stealth Vision desat/vignette + multiplicative ground lighting, "
      "communityShaders={})",
      impl_->hasCommunityShaders);
    return true;
  }

  void D3D11DecalPass::Shutdown()
  {
    delete impl_;
    impl_          = nullptr;
    ready_         = false;
    initAttempted_ = false;
  }

  bool D3D11DecalPass::BuildCameraRelativeInvViewProj(
    const float         worldToCam[4][4],
    const Domain::Vec3& camPos,
    float               outInvViewProj[4][4]) noexcept
  {
    double mCamRel[4][4]{};
    const double cx = static_cast<double>(camPos.x);
    const double cy = static_cast<double>(camPos.y);
    const double cz = static_cast<double>(camPos.z);

    for (int r = 0; r < 4; ++r) {
      const double m0 = static_cast<double>(worldToCam[r][0]);
      const double m1 = static_cast<double>(worldToCam[r][1]);
      const double m2 = static_cast<double>(worldToCam[r][2]);
      const double m3 = static_cast<double>(worldToCam[r][3]);
      mCamRel[r][0]   = m0;
      mCamRel[r][1]   = m1;
      mCamRel[r][2]   = m2;
      mCamRel[r][3]   = m0 * cx + m1 * cy + m2 * cz + m3;
    }

    double invD[4][4]{};
    if (!Invert4x4Double(mCamRel, invD)) {
      return false;
    }

    for (int r = 0; r < 4; ++r) {
      for (int c = 0; c < 4; ++c) {
        outInvViewProj[r][c] = static_cast<float>(invD[r][c]);
      }
    }
    return true;
  }

  void D3D11DecalPass::Render(
    const D3D11DecalFrameData& frame,
    float                      viewportX,
    float                      viewportY,
    float                      viewportW,
    float                      viewportH,
    bool                       targetSceneFramebuffer)
  {
    const bool anyEffect =
      (frame.shadowWorldDesaturation > 0.002f || frame.shadowWorldDarken > 0.002f || frame.vignetteStrength > 0.002f ||
       frame.enemyCount > 0u || frame.mistCount > 0u || frame.reflexActive);
    const bool anyActive = (frame.shadowFade > 0.002f || frame.mistCount > 0u || frame.reflexActive);
    if (!ready_ || !impl_ || !frame.valid || !anyActive || !anyEffect) {
      return;
    }

    auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
    if (!renderer) return;

    auto* device = reinterpret_cast<ID3D11Device*>(renderer->GetRuntimeData().forwarder);
    auto* ctx    = reinterpret_cast<ID3D11DeviceContext*>(renderer->GetRuntimeData().context);
    if (!device || !ctx) return;

    const auto& dsData   = renderer->GetDepthStencilData();
    auto*       depthSRV = reinterpret_cast<ID3D11ShaderResourceView*>(
      dsData.depthStencils[RE::RENDER_TARGETS_DEPTHSTENCIL::kMAIN].depthSRV);
    if (!depthSRV) {
      depthSRV = reinterpret_cast<ID3D11ShaderResourceView*>(
        dsData.depthStencils[RE::RENDER_TARGETS_DEPTHSTENCIL::kMAIN_COPY].depthSRV);
    }
    if (!depthSRV) return;

    // Save currently bound RTV/DSV so we can restore them cleanly after our pass.
    ComPtr<ID3D11RenderTargetView> prevRTV;
    ComPtr<ID3D11DepthStencilView> prevDSV;
    ctx->OMGetRenderTargets(1, &prevRTV, &prevDSV);

    ID3D11RenderTargetView* targetRTV = nullptr;
    if (targetSceneFramebuffer) {
      targetRTV = reinterpret_cast<ID3D11RenderTargetView*>(
        renderer->GetRuntimeData().renderTargets[RE::RENDER_TARGETS::kFRAMEBUFFER].RTV);
      if (!targetRTV) {
        targetRTV = prevRTV.Get();
      }
    } else {
      targetRTV = prevRTV.Get();
    }
    if (!targetRTV) return;

    D3D11_RENDER_TARGET_VIEW_DESC rtvViewDesc{};
    targetRTV->GetDesc(&rtvViewDesc);

    ComPtr<ID3D11Resource>  rtvRes;
    ComPtr<ID3D11Texture2D> rtvTex;
    targetRTV->GetResource(&rtvRes);
    if (!rtvRes || FAILED(rtvRes.As(&rtvTex)) || !rtvTex) {
      return;
    }

    D3D11_TEXTURE2D_DESC rtvDesc{};
    rtvTex->GetDesc(&rtvDesc);
    if (rtvDesc.Width == 0 || rtvDesc.Height == 0) {
      return;
    }
    if (viewportW <= 1.0f || viewportH <= 1.0f) {
      viewportX = 0.0f;
      viewportY = 0.0f;
      viewportW = static_cast<float>(rtvDesc.Width);
      viewportH = static_cast<float>(rtvDesc.Height);
    }
    if (!impl_->EnsureSceneCopy(device, rtvDesc, rtvViewDesc.Format)) {
      return;
    }

    if (rtvDesc.SampleDesc.Count > 1) {
      ctx->ResolveSubresource(impl_->sceneCopyTex.Get(), 0, rtvTex.Get(), 0, impl_->sceneCopySrvFmt);
    } else {
      ctx->CopyResource(impl_->sceneCopyTex.Get(), rtvTex.Get());
    }

    float dynResX = frame.dynResScaleX;
    float dynResY = frame.dynResScaleY;
    if (targetSceneFramebuffer) {
      if (impl_->hasCommunityShaders) {
        // Community Shaders Upscaling::UpscaleDepth already upscales kMAIN depth to 100% full-res
        // before Main_PostProcessing, whereas dynamicResolutionWidthRatio is not reset until inside SE ID 79947.
        dynResX = 1.0f;
        dynResY = 1.0f;
      } else if (const auto* bsState = RE::BSGraphics::State::GetSingleton()) {
        const auto& rd = bsState->GetRuntimeData();
        if (std::isfinite(rd.dynamicResolutionWidthRatio) && rd.dynamicResolutionWidthRatio > 0.1f &&
            rd.dynamicResolutionWidthRatio <= 1.0f) {
          dynResX = rd.dynamicResolutionWidthRatio;
        }
        if (std::isfinite(rd.dynamicResolutionHeightRatio) && rd.dynamicResolutionHeightRatio > 0.1f &&
            rd.dynamicResolutionHeightRatio <= 1.0f) {
          dynResY = rd.dynamicResolutionHeightRatio;
        }
      }
    }

    if (!impl_->loggedFirstDraw) {
      impl_->loggedFirstDraw = true;
      logger::info(
        "D3D11DecalPass first draw: preUI={}, CS={}, rtv={}x{}, texFmt={}, viewFmt={}, dynRes=({:.3f},{:.3f})",
        targetSceneFramebuffer,
        impl_->hasCommunityShaders,
        rtvDesc.Width,
        rtvDesc.Height,
        static_cast<int>(rtvDesc.Format),
        static_cast<int>(rtvViewDesc.Format),
        dynResX,
        dynResY);
    }

    // Upload per-frame constant buffer.
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(impl_->cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
      return;
    }
    auto* gpu = static_cast<DecalConstantsGpu*>(mapped.pData);
    std::memcpy(gpu->invViewProj, frame.invViewProjCamRel, sizeof(gpu->invViewProj));
    std::memcpy(gpu->circleColor, frame.circleColorRGBA.data(), sizeof(gpu->circleColor));
    std::memcpy(gpu->highAlertColor, frame.highAlertCircleColorRGBA.data(), sizeof(gpu->highAlertColor));
    std::memcpy(gpu->coneColor, frame.coneColorRGBA.data(), sizeof(gpu->coneColor));
    std::memcpy(gpu->shadowTint, frame.shadowWorldTintRGBA.data(), sizeof(gpu->shadowTint));
    gpu->shadowParams[0]   = frame.shadowWorldDesaturation;
    gpu->shadowParams[1]   = frame.shadowWorldDarken;
    gpu->shadowParams[2]   = frame.shadowFade;
    gpu->shadowParams[3]   = frame.circleLightIntensity;
    gpu->vignetteParams[0] = frame.vignetteStrength;
    gpu->vignetteParams[1] = frame.maxThreatProgress;
    gpu->vignetteParams[2] = frame.enableHighGroundVision ? frame.highGroundDeadZoneSlope : 0.0f;
    gpu->vignetteParams[3] = frame.darkMistCloseVisionRadius;
    gpu->visionParams[0]   = frame.visionMainHalfRad;
    gpu->visionParams[1]   = frame.visionTotalHalfRad;
    gpu->visionParams[2]   = frame.visionPeripheralRadiusMult;
    gpu->visionParams[3]   = frame.visionConeOnly ? 1.0f : 0.0f;
    gpu->verticalParams[0] = frame.verticalUpRatio;
    gpu->verticalParams[1] = frame.verticalDownRatio;
    gpu->verticalParams[2] = frame.enableHighGroundVision ? frame.highGroundRangePerDrop : 0.0f;
    gpu->verticalParams[3] = frame.enableHighGroundVision ? frame.highGroundMaxRangeMult : 1.0f;
    gpu->playerRelPos[0]   = frame.playerRelPosX;
    gpu->playerRelPos[1]   = frame.playerRelPosY;
    gpu->playerRelPos[2]   = frame.playerRelPosZ;
    gpu->playerRelPos[3]   = 0.0f;

    const float invTexW  = 1.0f / static_cast<float>(rtvDesc.Width);
    const float invTexH  = 1.0f / static_cast<float>(rtvDesc.Height);
    gpu->sceneUvXform[0] = viewportW * invTexW;
    gpu->sceneUvXform[1] = viewportH * invTexH;
    gpu->sceneUvXform[2] = viewportX * invTexW;
    gpu->sceneUvXform[3] = viewportY * invTexH;

    gpu->params[0] = dynResX;
    gpu->params[1] = dynResY;
    gpu->params[2] = frame.timeSeconds;
    gpu->params[3] = static_cast<float>(std::min(frame.enemyCount, D3D11DecalFrameData::kMaxEnemies));

    const auto mistCount = std::min(frame.mistCount, D3D11DecalFrameData::kMaxMistClouds);
    for (std::uint32_t m = 0u; m < D3D11DecalFrameData::kMaxMistClouds; ++m) {
      if (m < mistCount) {
        gpu->mistSpheres[m][0] = frame.mistRelX[m];
        gpu->mistSpheres[m][1] = frame.mistRelY[m];
        gpu->mistSpheres[m][2] = frame.mistRelZ[m];
        gpu->mistSpheres[m][3] = frame.mistRadius[m];
        gpu->mistFades[m]      = frame.mistFade[m];
      } else {
        gpu->mistSpheres[m][0] = 0.0f;
        gpu->mistSpheres[m][1] = 0.0f;
        gpu->mistSpheres[m][2] = 0.0f;
        gpu->mistSpheres[m][3] = 0.0f;
        gpu->mistFades[m]      = 0.0f;
      }
    }
    gpu->reflexParams[0] = frame.reflexActive ? 1.0f : 0.0f;
    gpu->reflexParams[1] = std::clamp(frame.reflexFrac, 0.0f, 1.0f);
    gpu->reflexParams[2] = static_cast<float>(mistCount);
    gpu->reflexParams[3] = frame.skipAnalyticMist ? 1.0f : 0.0f;

    std::memcpy(gpu->enemies, frame.enemies.data(), sizeof(gpu->enemies));
    ctx->Unmap(impl_->cb.Get(), 0);

    // Save ImGui/Skyrim D3D11 pipeline state so we leave zero footprint.
    ComPtr<ID3D11VertexShader>       prevVS;
    ComPtr<ID3D11HullShader>         prevHS;
    ComPtr<ID3D11DomainShader>       prevDS;
    ComPtr<ID3D11GeometryShader>     prevGS;
    ComPtr<ID3D11PixelShader>        prevPS;
    ComPtr<ID3D11InputLayout>        prevIL;
    ComPtr<ID3D11BlendState>         prevBlend;
    ComPtr<ID3D11DepthStencilState>  prevDepthState;
    ComPtr<ID3D11RasterizerState>    prevRS;
    ID3D11ShaderResourceView*        prevPSSRVsRaw[2]{nullptr, nullptr};
    ComPtr<ID3D11SamplerState>       prevPSSamp;
    ComPtr<ID3D11Buffer>             prevPSCB;
    D3D11_PRIMITIVE_TOPOLOGY         prevTopo{D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST};
    float                            prevBlendFactor[4]{};
    UINT                             prevSampleMask{0xFFFFFFFFu};
    UINT                             prevStencilRef{0};
    UINT                             prevVPCount{1};
    D3D11_VIEWPORT                   prevVP{};

    ctx->VSGetShader(&prevVS, nullptr, nullptr);
    ctx->HSGetShader(&prevHS, nullptr, nullptr);
    ctx->DSGetShader(&prevDS, nullptr, nullptr);
    ctx->GSGetShader(&prevGS, nullptr, nullptr);
    ctx->PSGetShader(&prevPS, nullptr, nullptr);
    ctx->IAGetInputLayout(&prevIL);
    ctx->IAGetPrimitiveTopology(&prevTopo);
    ctx->OMGetBlendState(&prevBlend, prevBlendFactor, &prevSampleMask);
    ctx->OMGetDepthStencilState(&prevDepthState, &prevStencilRef);
    ctx->RSGetState(&prevRS);
    ctx->PSGetShaderResources(0, 2, prevPSSRVsRaw);
    ComPtr<ID3D11ShaderResourceView> prevPSSRV0;
    ComPtr<ID3D11ShaderResourceView> prevPSSRV1;
    prevPSSRV0.Attach(prevPSSRVsRaw[0]);
    prevPSSRV1.Attach(prevPSSRVsRaw[1]);
    ctx->PSGetSamplers(0, 1, &prevPSSamp);
    ctx->PSGetConstantBuffers(0, 1, &prevPSCB);
    ctx->RSGetViewports(&prevVPCount, &prevVP);

    // Bind target scene RTV with no DSV while sampling depthSRV so D3D11 does not reject the SRV hazard.
    const bool needRebindRT = (targetRTV != prevRTV.Get()) || (prevDSV != nullptr);
    if (needRebindRT) {
      ctx->OMSetRenderTargets(1, &targetRTV, nullptr);
    }

    D3D11_VIEWPORT vp{};
    vp.TopLeftX = viewportX;
    vp.TopLeftY = viewportY;
    vp.Width    = viewportW;
    vp.Height   = viewportH;
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;

    constexpr float           kZeroBlendFactor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ID3D11Buffer*             cbRaw               = impl_->cb.Get();
    ID3D11SamplerState*       sampRaw             = impl_->pointClamp.Get();
    ID3D11ShaderResourceView* srvs[2]             = {depthSRV, impl_->sceneCopySRV.Get()};

    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(impl_->rasterizer.Get());
    ctx->OMSetBlendState(impl_->opaqueBlend.Get(), kZeroBlendFactor, 0xFFFFFFFFu);
    ctx->OMSetDepthStencilState(impl_->depthDisabled.Get(), 0);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(impl_->vs.Get(), nullptr, 0);
    ctx->HSSetShader(nullptr, nullptr, 0);
    ctx->DSSetShader(nullptr, nullptr, 0);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->PSSetShader(impl_->ps.Get(), nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, &cbRaw);
    ctx->PSSetSamplers(0, 1, &sampRaw);
    ctx->PSSetShaderResources(0, 2, srvs);

    // Single fullscreen pass: desaturation + cool grade + multiplicative ground lighting + radial vignette.
    ctx->Draw(3, 0);

    // Unbind SRVs before restoring previous DSV to prevent D3D11 hazard warnings.
    ID3D11ShaderResourceView* nullSRVs[2] = {nullptr, nullptr};
    ctx->PSSetShaderResources(0, 2, nullSRVs);

    if (needRebindRT) {
      ID3D11RenderTargetView* restoreRTV = prevRTV.Get();
      ctx->OMSetRenderTargets(1, &restoreRTV, prevDSV.Get());
    }
    if (prevVPCount > 0) {
      ctx->RSSetViewports(prevVPCount, &prevVP);
    }
    ctx->RSSetState(prevRS.Get());
    ctx->OMSetDepthStencilState(prevDepthState.Get(), prevStencilRef);
    ctx->OMSetBlendState(prevBlend.Get(), prevBlendFactor, prevSampleMask);
    ctx->IASetInputLayout(prevIL.Get());
    ctx->IASetPrimitiveTopology(prevTopo);
    ctx->VSSetShader(prevVS.Get(), nullptr, 0);
    ctx->HSSetShader(prevHS.Get(), nullptr, 0);
    ctx->DSSetShader(prevDS.Get(), nullptr, 0);
    ctx->GSSetShader(prevGS.Get(), nullptr, 0);
    ctx->PSSetShader(prevPS.Get(), nullptr, 0);

    ID3D11ShaderResourceView* restoreSRVs[2] = {prevPSSRV0.Get(), prevPSSRV1.Get()};
    ID3D11SamplerState*       prevSampRaw    = prevPSSamp.Get();
    ID3D11Buffer*             prevCbRaw      = prevPSCB.Get();
    ctx->PSSetShaderResources(0, 2, restoreSRVs);
    ctx->PSSetSamplers(0, 1, &prevSampRaw);
    ctx->PSSetConstantBuffers(0, 1, &prevCbRaw);
  }
}  // namespace SITD::Engine
