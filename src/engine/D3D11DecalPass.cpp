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
      float             lightZoneColor[4];
      float             shadowTint[4];          // rgb = cool grade multiplier, a = grade strength
      float             shadowParams[4];        // x=desaturation, y=darken, z=shadowFade, w=circleLightIntensity
      float             vignetteParams[4];      // x=vignetteStrength, y=maxThreat, z=unused, w=unused
      float             visionParams[4];        // x=mainHalfRad, y=totalHalfRad, z=periphRadMult, w=visionConeOnly
      float             verticalLightParams[4]; // x=upRatio, y=downRatio, z=lightZoneCount, w=highlightLightZones
      float             playerRelPos[4];        // xyz = playerPos - camPos, w=unused
      float             sceneUvXform[4];        // xy = scale, zw = offset for viewport -> RTV texture UV
      float             params[4];              // x=dynResX, y=dynResY, z=time, w=enemyCount
      DecalEnemyGpuData enemies[D3D11DecalFrameData::kMaxEnemies];
      LightZoneGpuData  lightZones[D3D11DecalFrameData::kMaxLightZones];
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

    constexpr const char* kDecalShaderSource = R"HLSL(
Texture2D<float>  g_DepthTex   : register(t0);
Texture2D<float4> g_SceneTex   : register(t1);
SamplerState      g_PointClamp : register(s0);

struct EnemyData
{
    float4 relPosAndRadius; // xyz = enemyPos - camPos (at actor feet), w = visualRadius
    float4 coneAndFlags;    // x = coneProgress, y = coneYawRad, z = halfAngleRad, w = bitmask
    float4 facingAndPad;    // x = facingYawRad
};

cbuffer DecalCB : register(b0)
{
    row_major float4x4 g_InvViewProj;
    float4             g_CircleColor;
    float4             g_HighAlertColor;
    float4             g_ConeColor;
    float4             g_LightZoneColor;
    float4             g_ShadowTint;          // rgb = cool grade tint, a = grade strength
    float4             g_ShadowParams;        // x = desaturation, y = darken, z = shadowFade, w = circleLightIntensity
    float4             g_VignetteParams;      // x = vignetteStrength, y = maxThreat
    float4             g_VisionParams;        // x = mainHalfRad, y = totalHalfRad, z = periphRadMult, w = visionConeOnly
    float4             g_VerticalLightParams; // x = upRatio, y = downRatio, z = lightZoneCount, w = highlightLightZones
    float4             g_PlayerRelPos;        // xyz = playerPos - camPos
    float4             g_SceneUvXform;        // xy = scale, zw = offset
    float4             g_Params;              // x = dynResX, y = dynResY, z = time, w = enemyCount
    EnemyData          g_Enemies[32];
    float4             g_LightZones[16];      // xyz = lightPos - camPos, w = dispelRadius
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

    float fade = saturate(g_ShadowParams.z);
    if (fade <= 0.001) {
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

    // 2. Ground-only multiplicative detection illumination, bright light zones & dark crimson alert cones.
    float2 depthUV    = input.uv * g_Params.xy;
    float  depth      = g_DepthTex.SampleLevel(g_PointClamp, depthUV, 0).r;
    uint   count      = min((uint)g_Params.w, 32u);
    uint   lightCount = (g_VerticalLightParams.w > 0.5) ? min((uint)g_VerticalLightParams.z, 16u) : 0u;

    if ((count > 0u || lightCount > 0u) && depth > 0.00001 && depth < 0.99995) {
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
                float  bestVisStrength = 0.0;
                float  bestLitWeight   = 0.0;
                float3 bestLitTint     = g_CircleColor.rgb;
                float  bestLitBoost    = 0.0;

                float  maxConeAlpha    = 0.0;

                float mainHalf      = g_VisionParams.x;
                float totalHalf     = max(mainHalf, g_VisionParams.y);
                float periphRadMult = g_VisionParams.z;
                float coneOnly      = g_VisionParams.w;
                float vUpRatio      = max(0.05, g_VerticalLightParams.x);
                float vDownRatio    = max(0.05, g_VerticalLightParams.y);

                [loop]
                for (uint i = 0; i < count; ++i)
                {
                    float3 enemyRel = g_Enemies[i].relPosAndRadius.xyz;
                    float  radius   = g_Enemies[i].relPosAndRadius.w;
                    float3 delta    = relPos - enemyRel;

                    float r = length(delta.xy);
                    if (r > radius + 24.0 || delta.z > radius * vUpRatio + 16.0 || -delta.z > radius * vDownRatio + 30.0) {
                        continue;
                    }

                    // Adaptive ground envelope clamped to match the 35% up / 35% down vertical detection limit.
                    float maxRise   = min(10.0 + r * 0.42, radius * vUpRatio);
                    float maxDrop   = min(28.0 + r * 0.50, radius * vDownRatio);
                    float zMask     = (1.0 - smoothstep(0.0, 14.0, max(0.0,  delta.z - maxRise))) *
                                      (1.0 - smoothstep(0.0, 28.0, max(0.0, -delta.z - maxDrop)));
                    float actorBody = smoothstep(3.0, 14.0, delta.z) * (1.0 - smoothstep(34.0, 62.0, r));
                    float groundMask = zMask * slopeMask * (1.0 - actorBody) * selfExclude;
                    if (groundMask <= 0.002) {
                        continue;
                    }

                    uint  bits        = (uint)round(g_Enemies[i].coneAndFlags.w);
                    bool  hasLOS      = (bits & 1u) != 0u;
                    bool  isHighAlert = (bits & 2u) != 0u;
                    bool  isHighLevel = (bits & 4u) != 0u;
                    float losAlpha    = hasLOS ? 1.0 : 0.35;

                    float aa       = clamp(fwidth(r) * 1.25, 1.5, 16.0);
                    float edgeSoft = max(aa, 12.0);
                    float mainRad  = 1.0 - smoothstep(radius - edgeSoft, radius + max(aa, 4.0), r);

                    // Enemy-local forward/right basis (Skyrim yaw: 0 = +Y North, +pi/2 = +X East).
                    float  facingYaw = g_Enemies[i].facingAndPad.x;
                    float2 fwd       = float2(sin(facingYaw), cos(facingYaw));
                    float2 right     = float2(cos(facingYaw), -sin(facingYaw));
                    float  localFwd  = dot(delta.xy, fwd);
                    float  localSide = abs(dot(delta.xy, right));
                    float  lookDiff  = atan2(localSide, localFwd);  // [0, pi], symmetric & branch-cut free in front
                    float  lookAA    = clamp(aa / max(r, 12.0), 0.008, 0.08);

                    // 90-degree primary vision cone (brighter near gaze centerline).
                    float mainAng     = 1.0 - smoothstep(mainHalf - lookAA, mainHalf + lookAA, lookDiff);
                    float mainMask    = mainAng * mainRad;
                    float centerFocus = lerp(0.86, 1.08, cos(saturate(lookDiff / max(mainHalf, 0.05)) * 1.5707963));

                    // 30-degree left + 30-degree right peripheral vision wings (softer illumination).
                    float periphR    = max(radius * periphRadMult, 1.0);
                    float periphRad  = 1.0 - smoothstep(periphR - edgeSoft, periphR + max(aa, 4.0), r);
                    float outerAng   = 1.0 - smoothstep(totalHalf - lookAA, totalHalf + lookAA, lookDiff);
                    float periphMask = saturate(outerAng - mainAng) * periphRad;

                    // Rear blind spot stays unlit when VisionConeOnly=1 (faint when legacy 360 mode).
                    float backMask = (1.0 - coneOnly) * saturate(1.0 - outerAng) * mainRad;

                    // Crisp gaze direction cues: +/-45 deg wing dividers + center sightline + forward chevron.
                    float dDiv    = abs(lookDiff - mainHalf) * r;
                    float divLine = (1.0 - smoothstep(1.2, 3.6, dDiv)) * min(mainRad, periphRad) *
                                    smoothstep(24.0, 56.0, r) * step(mainHalf + 0.02, totalHalf);

                    float tipDist   = clamp(radius * 0.30, 55.0, 125.0);
                    float chevHalfW = clamp(radius * 0.09, 18.0, 32.0);
                    float chevDist  = abs((localFwd + localSide) - tipDist);
                    float chevMask  = (1.0 - smoothstep(1.8, 5.2, chevDist)) *
                                      (1.0 - smoothstep(chevHalfW - 4.0, chevHalfW + 4.0, localSide)) *
                                      step(0.0, localFwd) * mainRad;
                    float axisLine  = (1.0 - smoothstep(1.5, 4.8, localSide)) *
                                      smoothstep(26.0, 52.0, localFwd) *
                                      (1.0 - smoothstep(tipDist - 6.0, tipDist + 4.0, localFwd)) * mainRad;
                    float gazeAccent = max(chevMask * 0.45, max(axisLine * 0.25, divLine * 0.20));

                    float zoneBrightness = max(mainMask * centerFocus, max(periphMask * 0.40, backMask * 0.22));
                    float normR          = saturate(r / max(radius, 1.0));
                    float falloff        = lerp(1.0, 0.78, normR * normR);
                    float litWeight      = saturate(max(zoneBrightness, gazeAccent)) * groundMask * losAlpha;

                    float4 baseCol   = isHighAlert ? g_HighAlertColor : g_CircleColor;
                    float  threatMul = isHighAlert ? 1.35 : (isHighLevel ? 1.18 : 1.0);
                    float  boost     = g_ShadowParams.w * baseCol.a * threatMul * falloff * (1.0 + gazeAccent * 0.85);
                    float  visStr    = litWeight * boost;

                    if (visStr > bestVisStrength) {
                        bestVisStrength = visStr;
                        bestLitWeight   = litWeight;
                        bestLitTint     = baseCol.rgb;
                        bestLitBoost    = boost;
                    }

                    // Growing dark crimson Alert Cone on the ground.
                    float coneProg = g_Enemies[i].coneAndFlags.x;
                    if (coneProg > 0.005) {
                        float coneLen = max(radius * saturate(coneProg), 4.0);
                        if (r <= coneLen + aa + 4.0) {
                            float coneYaw = g_Enemies[i].coneAndFlags.y;
                            float halfAng = g_Enemies[i].coneAndFlags.z;
                            float pxYaw   = atan2(delta.x, delta.y);
                            float angDiff = abs(atan2(sin(pxYaw - coneYaw), cos(pxYaw - coneYaw)));
                            float angAA   = clamp(fwidth(angDiff) * 1.25, 0.008, 0.08);

                            float angMask    = 1.0 - smoothstep(halfAng - angAA, halfAng + angAA, angDiff);
                            float radMask    = 1.0 - smoothstep(coneLen - aa, coneLen + aa, r);
                            float coneMask   = angMask * radMask * groundMask * (hasLOS ? 1.0 : 0.42);
                            float radialGrad = 0.78 + 0.22 * smoothstep(0.0, coneLen, r);
                            float pulse      = 1.0 + 0.12 * smoothstep(0.65, 1.0, coneProg) * sin(g_Params.z * 10.0);

                            maxConeAlpha = max(maxConeAlpha, saturate(coneMask * radialGrad * g_ConeColor.a * pulse));
                        }
                    }
                }

                // Apply physical multiplicative ground lighting inside detection circles:
                // brightens illuminated ground & restores color contrast while keeping dark grass/shadows crisp!
                if (bestLitWeight > 0.002) {
                    float  w           = saturate(bestLitWeight * fade);
                    float3 litGround   = sceneRGB * (1.0 + bestLitTint * (bestLitBoost * 1.35)) + bestLitTint * (0.022 * bestLitBoost);
                    col                = lerp(col, litGround, w);
                }

                // Bright local light dispel zones (torches, braziers, campfires, Candlelight): warm golden-amber pool matching dispel radius 1:1.
                if (lightCount > 0u) {
                    float bestLightFill = 0.0;
                    float bestLightRim  = 0.0;
                    float pulseLight    = 0.92 + 0.08 * sin(g_Params.z * 3.8);
                    [loop]
                    for (uint li = 0u; li < lightCount; ++li) {
                        float3 lRel = g_LightZones[li].xyz;
                        float  lRad = g_LightZones[li].w;
                        if (lRad <= 1.0) {
                            continue;
                        }
                        float3 lDelta = relPos - lRel;
                        float  d3     = length(lDelta);
                        if (d3 > lRad + 16.0) {
                            continue;
                        }
                        float lAA      = clamp(fwidth(d3) * 1.25, 2.0, 16.0);
                        float edgeSoft = max(lAA, 14.0);
                        float fillMask = (1.0 - smoothstep(lRad - edgeSoft, lRad + lAA, d3)) *
                                         lerp(1.0, 0.52, saturate(d3 / lRad));
                        float rimBand  = 1.0 - smoothstep(1.8, max(5.5, lAA * 1.6), abs(d3 - (lRad - 2.5)));
                        bestLightFill  = max(bestLightFill, fillMask);
                        bestLightRim   = max(bestLightRim, rimBand);
                    }
                    float lightGround = slopeMask * selfExclude;
                    float lFillW      = saturate(bestLightFill * g_LightZoneColor.a * 0.85 * lightGround * fade);
                    float lRimW       = saturate(bestLightRim * g_LightZoneColor.a * 1.05 * pulseLight * lightGround * fade);
                    if (lFillW > 0.002) {
                        float3 warmGround = sceneRGB * (1.0 + g_LightZoneColor.rgb * 0.65) + g_LightZoneColor.rgb * 0.08;
                        col               = lerp(col, warmGround, lFillW);
                    }
                    if (lRimW > 0.002) {
                        float3 rimCol = lerp(g_LightZoneColor.rgb, float3(1.0, 0.94, 0.72), 0.35);
                        col           = lerp(col, rimCol, lRimW);
                    }
                }

                // Apply deep dark crimson alert cone (multiplicative + crimson tint so terrain detail stays sharp).
                if (maxConeAlpha > 0.002) {
                    float  cW      = saturate(maxConeAlpha * fade);
                    float3 coneLit = lerp(sceneRGB * float3(1.10, 0.24, 0.24), g_ConeColor.rgb, 0.58) + g_ConeColor.rgb * 0.06;
                    col            = lerp(col, coneLit, cW);
                }
            }
        }
    }

    // 3. The Last of Us / Assassin's Creed smooth photographic radial vignette around screen edges.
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

    return float4(saturate(col), src.a);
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
    DXGI_FORMAT                      sceneCopyFmt{DXGI_FORMAT_UNKNOWN};

    bool EnsureSceneCopy(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& srcDesc)
    {
      const DXGI_FORMAT typedFmt = ToTypedSrvFormat(srcDesc.Format);
      if (sceneCopyTex && sceneCopySRV && sceneCopyW == srcDesc.Width && sceneCopyH == srcDesc.Height &&
          sceneCopyFmt == typedFmt) {
        return true;
      }

      sceneCopySRV.Reset();
      sceneCopyTex.Reset();

      D3D11_TEXTURE2D_DESC desc{};
      desc.Width              = srcDesc.Width;
      desc.Height             = srcDesc.Height;
      desc.MipLevels          = 1;
      desc.ArraySize          = 1;
      desc.Format             = typedFmt;
      desc.SampleDesc.Count   = 1;
      desc.SampleDesc.Quality = 0;
      desc.Usage              = D3D11_USAGE_DEFAULT;
      desc.BindFlags          = D3D11_BIND_SHADER_RESOURCE;

      if (FAILED(device->CreateTexture2D(&desc, nullptr, &sceneCopyTex))) {
        return false;
      }

      D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
      srvDesc.Format                    = typedFmt;
      srvDesc.ViewDimension             = D3D11_SRV_DIMENSION_TEXTURE2D;
      srvDesc.Texture2D.MostDetailedMip = 0;
      srvDesc.Texture2D.MipLevels       = 1;
      if (FAILED(device->CreateShaderResourceView(sceneCopyTex.Get(), &srvDesc, &sceneCopySRV))) {
        sceneCopyTex.Reset();
        return false;
      }

      sceneCopyW   = srcDesc.Width;
      sceneCopyH   = srcDesc.Height;
      sceneCopyFmt = typedFmt;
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

    auto compileShader = [](const char* entry, const char* profile, ComPtr<ID3DBlob>& outBlob) -> bool {
      ComPtr<ID3DBlob> errBlob;
      const HRESULT    hr = D3DCompile(
        kDecalShaderSource,
        std::strlen(kDecalShaderSource),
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

    impl_  = impl.release();
    ready_ = true;
    logger::info("Initialized native D3D11DecalPass (Stealth Vision desat/vignette + multiplicative ground lighting)");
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
    float                      viewportH)
  {
    const bool anyEffect =
      (frame.shadowWorldDesaturation > 0.002f || frame.shadowWorldDarken > 0.002f || frame.vignetteStrength > 0.002f ||
       frame.enemyCount > 0u || (frame.highlightLightZones && frame.lightZoneCount > 0u));
    if (!ready_ || !impl_ || !frame.valid || frame.shadowFade <= 0.002f || !anyEffect || viewportW <= 1.0f ||
        viewportH <= 1.0f) {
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

    // Inspect currently bound RTV so we can snapshot the scene color texture for single-pass post-processing.
    ComPtr<ID3D11RenderTargetView> prevRTV;
    ComPtr<ID3D11DepthStencilView> prevDSV;
    ctx->OMGetRenderTargets(1, &prevRTV, &prevDSV);
    if (!prevRTV) return;

    ComPtr<ID3D11Resource>  rtvRes;
    ComPtr<ID3D11Texture2D> rtvTex;
    prevRTV->GetResource(&rtvRes);
    if (!rtvRes || FAILED(rtvRes.As(&rtvTex)) || !rtvTex) {
      return;
    }

    D3D11_TEXTURE2D_DESC rtvDesc{};
    rtvTex->GetDesc(&rtvDesc);
    if (rtvDesc.Width == 0 || rtvDesc.Height == 0) {
      return;
    }
    if (!impl_->EnsureSceneCopy(device, rtvDesc)) {
      return;
    }

    if (rtvDesc.SampleDesc.Count > 1) {
      ctx->ResolveSubresource(impl_->sceneCopyTex.Get(), 0, rtvTex.Get(), 0, impl_->sceneCopyFmt);
    } else {
      ctx->CopyResource(impl_->sceneCopyTex.Get(), rtvTex.Get());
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
    std::memcpy(gpu->lightZoneColor, frame.lightZoneColorRGBA.data(), sizeof(gpu->lightZoneColor));
    std::memcpy(gpu->shadowTint, frame.shadowWorldTintRGBA.data(), sizeof(gpu->shadowTint));
    gpu->shadowParams[0]        = frame.shadowWorldDesaturation;
    gpu->shadowParams[1]        = frame.shadowWorldDarken;
    gpu->shadowParams[2]        = frame.shadowFade;
    gpu->shadowParams[3]        = frame.circleLightIntensity;
    gpu->vignetteParams[0]      = frame.vignetteStrength;
    gpu->vignetteParams[1]      = frame.maxThreatProgress;
    gpu->vignetteParams[2]      = 0.0f;
    gpu->vignetteParams[3]      = 0.0f;
    gpu->visionParams[0]        = frame.visionMainHalfRad;
    gpu->visionParams[1]        = frame.visionTotalHalfRad;
    gpu->visionParams[2]        = frame.visionPeripheralRadiusMult;
    gpu->visionParams[3]        = frame.visionConeOnly ? 1.0f : 0.0f;
    const auto clampedLights    = std::min(frame.lightZoneCount, D3D11DecalFrameData::kMaxLightZones);
    gpu->verticalLightParams[0] = frame.verticalUpRatio;
    gpu->verticalLightParams[1] = frame.verticalDownRatio;
    gpu->verticalLightParams[2] = static_cast<float>(clampedLights);
    gpu->verticalLightParams[3] = frame.highlightLightZones ? 1.0f : 0.0f;
    gpu->playerRelPos[0]        = frame.playerRelPosX;
    gpu->playerRelPos[1]   = frame.playerRelPosY;
    gpu->playerRelPos[2]   = frame.playerRelPosZ;
    gpu->playerRelPos[3]   = 0.0f;

    const float invTexW  = 1.0f / static_cast<float>(rtvDesc.Width);
    const float invTexH  = 1.0f / static_cast<float>(rtvDesc.Height);
    gpu->sceneUvXform[0] = viewportW * invTexW;
    gpu->sceneUvXform[1] = viewportH * invTexH;
    gpu->sceneUvXform[2] = viewportX * invTexW;
    gpu->sceneUvXform[3] = viewportY * invTexH;

    gpu->params[0] = frame.dynResScaleX;
    gpu->params[1] = frame.dynResScaleY;
    gpu->params[2] = frame.timeSeconds;
    gpu->params[3] = static_cast<float>(std::min(frame.enemyCount, D3D11DecalFrameData::kMaxEnemies));
    std::memcpy(gpu->enemies, frame.enemies.data(), sizeof(gpu->enemies));
    std::memcpy(gpu->lightZones, frame.lightZones.data(), sizeof(gpu->lightZones));
    ctx->Unmap(impl_->cb.Get(), 0);

    // Save ImGui/Skyrim D3D11 pipeline state so we leave zero footprint.
    ComPtr<ID3D11VertexShader>       prevVS;
    ComPtr<ID3D11PixelShader>        prevPS;
    ComPtr<ID3D11GeometryShader>     prevGS;
    ComPtr<ID3D11InputLayout>        prevIL;
    ComPtr<ID3D11BlendState>         prevBlend;
    ComPtr<ID3D11DepthStencilState>  prevDS;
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
    ctx->PSGetShader(&prevPS, nullptr, nullptr);
    ctx->GSGetShader(&prevGS, nullptr, nullptr);
    ctx->IAGetInputLayout(&prevIL);
    ctx->IAGetPrimitiveTopology(&prevTopo);
    ctx->OMGetBlendState(&prevBlend, prevBlendFactor, &prevSampleMask);
    ctx->OMGetDepthStencilState(&prevDS, &prevStencilRef);
    ctx->RSGetState(&prevRS);
    ctx->PSGetShaderResources(0, 2, prevPSSRVsRaw);
    ComPtr<ID3D11ShaderResourceView> prevPSSRV0;
    ComPtr<ID3D11ShaderResourceView> prevPSSRV1;
    prevPSSRV0.Attach(prevPSSRVsRaw[0]);
    prevPSSRV1.Attach(prevPSSRVsRaw[1]);
    ctx->PSGetSamplers(0, 1, &prevPSSamp);
    ctx->PSGetConstantBuffers(0, 1, &prevPSCB);
    ctx->RSGetViewports(&prevVPCount, &prevVP);

    // Unbind any DSV while sampling depthSRV so D3D11 does not reject the SRV hazard.
    if (prevDSV) {
      ID3D11RenderTargetView* rtvRaw = prevRTV.Get();
      ctx->OMSetRenderTargets(1, &rtvRaw, nullptr);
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

    if (prevDSV) {
      ID3D11RenderTargetView* rtvRaw = prevRTV.Get();
      ctx->OMSetRenderTargets(1, &rtvRaw, prevDSV.Get());
    }
    if (prevVPCount > 0) {
      ctx->RSSetViewports(prevVPCount, &prevVP);
    }
    ctx->RSSetState(prevRS.Get());
    ctx->OMSetDepthStencilState(prevDS.Get(), prevStencilRef);
    ctx->OMSetBlendState(prevBlend.Get(), prevBlendFactor, prevSampleMask);
    ctx->IASetInputLayout(prevIL.Get());
    ctx->IASetPrimitiveTopology(prevTopo);
    ctx->VSSetShader(prevVS.Get(), nullptr, 0);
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
