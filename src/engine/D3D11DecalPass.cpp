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
      float             shadowTint[4];
      float             shadowParams[4];  // x=shadowDarken, y=shadowFade, z=circleLightIntensity, w=unused
      float             params[4];        // x=dynResX, y=dynResY, z=time, w=enemyCount
      DecalEnemyGpuData enemies[D3D11DecalFrameData::kMaxEnemies];
    };
    static_assert(sizeof(DecalConstantsGpu) % 16 == 0);

    constexpr const char* kDecalShaderSource = R"HLSL(
Texture2D<float> g_DepthTex : register(t0);
SamplerState     g_PointClamp : register(s0);

struct EnemyData
{
    float4 relPosAndRadius; // xyz = enemyPos - camPos (at actor feet), w = visualRadius
    float4 coneAndFlags;    // x = coneProgress, y = coneYawRad, z = halfAngleRad, w = bitmask
};

cbuffer DecalCB : register(b0)
{
    row_major float4x4 g_InvViewProj;
    float4             g_CircleColor;
    float4             g_HighAlertColor;
    float4             g_ConeColor;
    float4             g_ShadowTint;
    float4             g_ShadowParams; // x = shadowDarken, y = shadowFade, z = circleLightIntensity, w = unused
    float4             g_Params;       // x = dynResX, y = dynResY, z = time, w = enemyCount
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

bool ReconstructWorldRel(float2 uv, float depth, out float3 relPos, out float slopeMask)
{
    float4 ndc  = float4(uv.x * 2.0 - 1.0, (1.0 - uv.y) * 2.0 - 1.0, depth, 1.0);
    float4 relH = mul(g_InvViewProj, ndc);
    if (abs(relH.w) < 1e-6) {
        relPos    = float3(0.0, 0.0, 0.0);
        slopeMask = 0.0;
        return false;
    }
    relPos = relH.xyz / relH.w;

    // Reconstruct surface normal from screen-space depth derivatives so illumination projects
    // cleanly onto ground, roads, stairs, and slopes while excluding vertical walls and actor sides.
    float3 ddxP = ddx(relPos);
    float3 ddyP = ddy(relPos);
    float3 nrm  = cross(ddxP, ddyP);
    float  nLen = length(nrm);
    slopeMask   = (nLen > 1e-5) ? smoothstep(0.32, 0.66, abs(nrm.z / nLen)) : 1.0;
    return true;
}

float ComputeGroundSurfaceMask(float3 delta, float r, float slopeMask, out float actorBodyMask)
{
    // Enemy position is at feet (groundZ). Adapt allowed vertical ground envelope with horizontal distance r
    // so hills/stairs further out drape cleanly while elevated actor backs/heads near r = 0 are excluded.
    float maxRise = 12.0 + r * 0.45;
    float maxDrop = 32.0 + r * 0.55;
    float zAbove  = max(0.0,  delta.z - maxRise);
    float zBelow  = max(0.0, -delta.z - maxDrop);
    float zMask   = (1.0 - smoothstep(0.0, 16.0, zAbove)) * (1.0 - smoothstep(0.0, 32.0, zBelow));

    // Explicitly exclude the enemy's own 3D body/back right above their feet (wolves, humanoids, creatures).
    actorBodyMask = smoothstep(5.0, 18.0, delta.z) * (1.0 - smoothstep(32.0, 58.0, r));

    return zMask * slopeMask * (1.0 - actorBodyMask);
}

// Pass 1 (Alpha Blend): Shadow Realm darkening across the world, carved out inside enemy ground light pools,
// plus deep dark crimson alert cones.
float4 PSMainShadow(VSOut input) : SV_Target
{
    float shadowDarken = g_ShadowParams.x;
    float shadowFade   = g_ShadowParams.y;
    if (shadowFade <= 0.002) {
        discard;
    }

    float2 depthUV = input.uv * g_Params.xy;
    float  depth   = g_DepthTex.SampleLevel(g_PointClamp, depthUV, 0).r;

    // Sky / far background: softly dim into the Shadow Realm atmosphere.
    if (depth <= 0.00001 || depth >= 0.99995) {
        if (shadowDarken <= 0.002) {
            discard;
        }
        return float4(g_ShadowTint.rgb, saturate(shadowDarken * 0.62 * shadowFade));
    }

    float3 relPos;
    float  slopeMask;
    if (!ReconstructWorldRel(input.uv, depth, relPos, slopeMask)) {
        discard;
    }

    // Keep first-person hands/dagger slightly clearer inside the Shadow Realm.
    float camDist        = length(relPos);
    float viewmodelAtten = lerp(0.55, 1.0, smoothstep(22.0, 65.0, camDist));

    uint  count       = min((uint)g_Params.w, 32u);
    float maxLitPool  = 0.0;
    float maxConeMask = 0.0;
    float accumConeA  = 0.0;

    [loop]
    for (uint i = 0; i < count; ++i)
    {
        float3 enemyRel = g_Enemies[i].relPosAndRadius.xyz;
        float  radius   = g_Enemies[i].relPosAndRadius.w;
        float3 delta    = relPos - enemyRel;

        float r = length(delta.xy);
        if (r > radius + 24.0) {
            continue;
        }
        if (abs(delta.z) > 220.0) {
            continue;
        }

        uint  bits        = (uint)round(g_Enemies[i].coneAndFlags.w);
        bool  hasLOS      = (bits & 1u) != 0u;
        float losAlpha    = hasLOS ? 1.0 : 0.35;
        float aa          = clamp(fwidth(r) * 1.25, 1.5, 16.0);

        float actorBodyMask = 0.0;
        float groundMask    = ComputeGroundSurfaceMask(delta, r, slopeMask, actorBodyMask);

        // Soft natural light-pool falloff at outer boundary (looks like illumination, not a hard sticker).
        float edgeSoft = max(aa, 12.0);
        float poolMask = 1.0 - smoothstep(radius - edgeSoft, radius + max(aa, 4.0), r);
        float litGround = poolMask * groundMask * losAlpha;

        // Keep the enemy standing in the center of its own illuminated pool naturally visible (not darkened),
        // while Pass 2 excludes actorBodyMask so zero glowing paint ever covers their fur/armor.
        float enemyStandVisible = actorBodyMask * (1.0 - smoothstep(95.0, 145.0, delta.z)) * (hasLOS ? 0.85 : 0.25);

        maxLitPool = max(maxLitPool, max(litGround, enemyStandVisible));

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

                float angMask      = 1.0 - smoothstep(halfAng - angAA, halfAng + angAA, angDiff);
                float radMask      = 1.0 - smoothstep(coneLen - aa, coneLen + aa, r);
                float coneBodyMask = angMask * radMask * groundMask;

                float radialGrad = 0.78 + 0.22 * smoothstep(0.0, coneLen, r);
                float pulse      = 1.0 + 0.12 * smoothstep(0.65, 1.0, coneProg) * sin(g_Params.z * 10.0);

                float cA = saturate(coneBodyMask * radialGrad * g_ConeColor.a * pulse * (hasLOS ? 1.0 : 0.42));
                maxConeMask = max(maxConeMask, coneBodyMask * (hasLOS ? 1.0 : 0.42));
                accumConeA  = accumConeA + cA * (1.0 - accumConeA);
            }
        }
    }

    float shadowA = shadowDarken * shadowFade * viewmodelAtten * (1.0 - saturate(max(maxLitPool * 0.94, maxConeMask)));
    float coneA   = saturate(accumConeA * shadowFade);

    float  outA      = coneA + shadowA * (1.0 - coneA);
    float3 outPremul = g_ConeColor.rgb * coneA + g_ShadowTint.rgb * shadowA * (1.0 - coneA);

    if (outA <= 0.002) {
        discard;
    }

    return float4(outPremul / max(outA, 1e-4), saturate(outA));
}

// Pass 2 (Additive Blend ONE / ONE): Soft physical ground illumination inside detection pools
// so circles read as real lighting on terrain/grass both in daytime Shadow Realm and pitch-black dungeons.
float4 PSMainLight(VSOut input) : SV_Target
{
    float shadowFade     = g_ShadowParams.y;
    float lightIntensity = g_ShadowParams.z;
    if (shadowFade <= 0.002 || lightIntensity <= 0.002) {
        discard;
    }

    float2 depthUV = input.uv * g_Params.xy;
    float  depth   = g_DepthTex.SampleLevel(g_PointClamp, depthUV, 0).r;
    if (depth <= 0.00001 || depth >= 0.99995) {
        discard;
    }

    float3 relPos;
    float  slopeMask;
    if (!ReconstructWorldRel(input.uv, depth, relPos, slopeMask)) {
        discard;
    }

    uint   count      = min((uint)g_Params.w, 32u);
    float3 accumLight = float3(0.0, 0.0, 0.0);

    [loop]
    for (uint i = 0; i < count; ++i)
    {
        float3 enemyRel = g_Enemies[i].relPosAndRadius.xyz;
        float  radius   = g_Enemies[i].relPosAndRadius.w;
        float3 delta    = relPos - enemyRel;

        float r = length(delta.xy);
        if (r > radius + 24.0) {
            continue;
        }
        if (abs(delta.z) > 220.0) {
            continue;
        }

        uint  bits        = (uint)round(g_Enemies[i].coneAndFlags.w);
        bool  hasLOS      = (bits & 1u) != 0u;
        bool  isHighAlert = (bits & 2u) != 0u;
        bool  isHighLevel = (bits & 4u) != 0u;

        float actorBodyMask = 0.0;
        float groundMask    = ComputeGroundSurfaceMask(delta, r, slopeMask, actorBodyMask);
        if (groundMask <= 0.001) {
            continue;
        }

        float aa       = clamp(fwidth(r) * 1.25, 1.5, 16.0);
        float edgeSoft = max(aa, 12.0);
        float poolMask = 1.0 - smoothstep(radius - edgeSoft, radius + max(aa, 4.0), r);
        float losAlpha = hasLOS ? 1.0 : 0.32;

        float4 baseCol     = isHighAlert ? g_HighAlertColor : g_CircleColor;
        float  threatBoost = isHighAlert ? 1.30 : (isHighLevel ? 1.18 : 1.0);

        // Gentle radial falloff (brighter near enemy feet, smooth soft illumination out to radius)
        // so it looks like a light source cast on the ground.
        float normR         = saturate(r / max(radius, 1.0));
        float lightFalloff  = lerp(1.0, 0.72, normR * normR);

        float coneBodyMask = 0.0;
        float coneProg     = g_Enemies[i].coneAndFlags.x;
        if (coneProg > 0.005) {
            float coneLen = max(radius * saturate(coneProg), 4.0);
            if (r <= coneLen + aa + 4.0) {
                float coneYaw = g_Enemies[i].coneAndFlags.y;
                float halfAng = g_Enemies[i].coneAndFlags.z;
                float pxYaw   = atan2(delta.x, delta.y);
                float angDiff = abs(atan2(sin(pxYaw - coneYaw), cos(pxYaw - coneYaw)));
                float angAA   = clamp(fwidth(angDiff) * 1.25, 0.008, 0.08);
                coneBodyMask  = (1.0 - smoothstep(halfAng - angAA, halfAng + angAA, angDiff)) *
                                (1.0 - smoothstep(coneLen - aa, coneLen + aa, r));
            }
        }

        // Suppress white/blue circle light under the dark red alert cone; add subtle crimson sheen for dark dungeons.
        float3 circleLight = baseCol.rgb * (poolMask * (1.0 - coneBodyMask) * groundMask * lightFalloff * lightIntensity * baseCol.a * threatBoost * losAlpha);
        float3 coneLight   = g_ConeColor.rgb * (coneBodyMask * groundMask * 0.24 * losAlpha);

        // Max-combine instead of sum so overlapping enemy circles stay clean and never blow out to solid white.
        accumLight = max(accumLight, circleLight + coneLight);
    }

    accumLight *= shadowFade;
    if (dot(accumLight, float3(1.0, 1.0, 1.0)) <= 0.001) {
        discard;
    }

    return float4(accumLight, 0.0);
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
    ComPtr<ID3D11VertexShader>      vs;
    ComPtr<ID3D11PixelShader>       psShadow;
    ComPtr<ID3D11PixelShader>       psLight;
    ComPtr<ID3D11Buffer>            cb;
    ComPtr<ID3D11SamplerState>      pointClamp;
    ComPtr<ID3D11BlendState>        alphaBlend;
    ComPtr<ID3D11BlendState>        additiveBlend;
    ComPtr<ID3D11RasterizerState>   rasterizer;
    ComPtr<ID3D11DepthStencilState> depthDisabled;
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
        "SITD_DecalShader.hlsl",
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
    ComPtr<ID3DBlob> psShadowBlob;
    ComPtr<ID3DBlob> psLightBlob;
    if (!compileShader("VSMain", "vs_5_0", vsBlob) || !compileShader("PSMainShadow", "ps_5_0", psShadowBlob) ||
        !compileShader("PSMainLight", "ps_5_0", psLightBlob)) {
      return false;
    }

    if (FAILED(device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &impl->vs)) ||
        FAILED(device->CreatePixelShader(
          psShadowBlob->GetBufferPointer(), psShadowBlob->GetBufferSize(), nullptr, &impl->psShadow)) ||
        FAILED(device->CreatePixelShader(
          psLightBlob->GetBufferPointer(), psLightBlob->GetBufferSize(), nullptr, &impl->psLight))) {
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

    D3D11_BLEND_DESC alphaDesc{};
    alphaDesc.RenderTarget[0].BlendEnable           = TRUE;
    alphaDesc.RenderTarget[0].SrcBlend              = D3D11_BLEND_SRC_ALPHA;
    alphaDesc.RenderTarget[0].DestBlend             = D3D11_BLEND_INV_SRC_ALPHA;
    alphaDesc.RenderTarget[0].BlendOp               = D3D11_BLEND_OP_ADD;
    alphaDesc.RenderTarget[0].SrcBlendAlpha         = D3D11_BLEND_ZERO;
    alphaDesc.RenderTarget[0].DestBlendAlpha        = D3D11_BLEND_ONE;
    alphaDesc.RenderTarget[0].BlendOpAlpha          = D3D11_BLEND_OP_ADD;
    alphaDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(device->CreateBlendState(&alphaDesc, &impl->alphaBlend))) {
      logger::error("D3D11DecalPass: failed to create alpha blend state");
      return false;
    }

    D3D11_BLEND_DESC addDesc{};
    addDesc.RenderTarget[0].BlendEnable           = TRUE;
    addDesc.RenderTarget[0].SrcBlend              = D3D11_BLEND_ONE;
    addDesc.RenderTarget[0].DestBlend             = D3D11_BLEND_ONE;
    addDesc.RenderTarget[0].BlendOp               = D3D11_BLEND_OP_ADD;
    addDesc.RenderTarget[0].SrcBlendAlpha         = D3D11_BLEND_ZERO;
    addDesc.RenderTarget[0].DestBlendAlpha        = D3D11_BLEND_ONE;
    addDesc.RenderTarget[0].BlendOpAlpha          = D3D11_BLEND_OP_ADD;
    addDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(device->CreateBlendState(&addDesc, &impl->additiveBlend))) {
      logger::error("D3D11DecalPass: failed to create additive blend state");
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
    logger::info("Initialized native D3D11DecalPass (Shadow Realm + additive ground lighting, HLSL SM5)");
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
    const bool runShadowPass = (frame.shadowWorldDarken > 0.002f || frame.enemyCount > 0u);
    const bool runLightPass  = (frame.enemyCount > 0u && frame.circleLightIntensity > 0.002f);

    if (!ready_ || !impl_ || !frame.valid || frame.shadowFade <= 0.002f || (!runShadowPass && !runLightPass) ||
        viewportW <= 1.0f || viewportH <= 1.0f) {
      return;
    }

    auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
    if (!renderer) return;

    auto* ctx = reinterpret_cast<ID3D11DeviceContext*>(renderer->GetRuntimeData().context);
    if (!ctx) return;

    const auto& dsData   = renderer->GetDepthStencilData();
    auto*       depthSRV = reinterpret_cast<ID3D11ShaderResourceView*>(
      dsData.depthStencils[RE::RENDER_TARGETS_DEPTHSTENCIL::kMAIN].depthSRV);
    if (!depthSRV) {
      depthSRV = reinterpret_cast<ID3D11ShaderResourceView*>(
        dsData.depthStencils[RE::RENDER_TARGETS_DEPTHSTENCIL::kMAIN_COPY].depthSRV);
    }
    if (!depthSRV) return;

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
    gpu->shadowParams[0] = frame.shadowWorldDarken;
    gpu->shadowParams[1] = frame.shadowFade;
    gpu->shadowParams[2] = frame.circleLightIntensity;
    gpu->shadowParams[3] = 0.0f;
    gpu->params[0]       = frame.dynResScaleX;
    gpu->params[1]       = frame.dynResScaleY;
    gpu->params[2]       = frame.timeSeconds;
    gpu->params[3]       = static_cast<float>(std::min(frame.enemyCount, D3D11DecalFrameData::kMaxEnemies));
    std::memcpy(gpu->enemies, frame.enemies.data(), sizeof(gpu->enemies));
    ctx->Unmap(impl_->cb.Get(), 0);

    // Save ImGui/Skyrim D3D11 pipeline state so we leave zero footprint.
    ComPtr<ID3D11VertexShader>       prevVS;
    ComPtr<ID3D11PixelShader>        prevPS;
    ComPtr<ID3D11GeometryShader>     prevGS;
    ComPtr<ID3D11InputLayout>        prevIL;
    ComPtr<ID3D11BlendState>         prevBlend;
    ComPtr<ID3D11DepthStencilState>  prevDS;
    ComPtr<ID3D11RasterizerState>    prevRS;
    ComPtr<ID3D11ShaderResourceView> prevPSSRV;
    ComPtr<ID3D11SamplerState>       prevPSSamp;
    ComPtr<ID3D11Buffer>             prevPSCB;
    ComPtr<ID3D11RenderTargetView>   prevRTV;
    ComPtr<ID3D11DepthStencilView>   prevDSV;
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
    ctx->PSGetShaderResources(0, 1, &prevPSSRV);
    ctx->PSGetSamplers(0, 1, &prevPSSamp);
    ctx->PSGetConstantBuffers(0, 1, &prevPSCB);
    ctx->OMGetRenderTargets(1, &prevRTV, &prevDSV);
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

    constexpr float     kZeroBlendFactor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ID3D11Buffer*       cbRaw               = impl_->cb.Get();
    ID3D11SamplerState* sampRaw             = impl_->pointClamp.Get();

    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(impl_->rasterizer.Get());
    ctx->OMSetDepthStencilState(impl_->depthDisabled.Get(), 0);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(impl_->vs.Get(), nullptr, 0);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, &cbRaw);
    ctx->PSSetSamplers(0, 1, &sampRaw);
    ctx->PSSetShaderResources(0, 1, &depthSRV);

    // Pass 1: Shadow Realm world darkening + carved-out enemy light pools + dark crimson alert cones.
    if (runShadowPass) {
      ctx->OMSetBlendState(impl_->alphaBlend.Get(), kZeroBlendFactor, 0xFFFFFFFFu);
      ctx->PSSetShader(impl_->psShadow.Get(), nullptr, 0);
      ctx->Draw(3, 0);
    }

    // Pass 2: Soft additive ground illumination inside detection pools (excludes actor bodies).
    if (runLightPass) {
      ctx->OMSetBlendState(impl_->additiveBlend.Get(), kZeroBlendFactor, 0xFFFFFFFFu);
      ctx->PSSetShader(impl_->psLight.Get(), nullptr, 0);
      ctx->Draw(3, 0);
    }

    // Unbind depthSRV before restoring previous DSV to prevent D3D11 hazard warnings.
    ID3D11ShaderResourceView* nullSRV = nullptr;
    ctx->PSSetShaderResources(0, 1, &nullSRV);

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

    ID3D11ShaderResourceView* prevSrvRaw  = prevPSSRV.Get();
    ID3D11SamplerState*       prevSampRaw = prevPSSamp.Get();
    ID3D11Buffer*             prevCbRaw   = prevPSCB.Get();
    ctx->PSSetShaderResources(0, 1, &prevSrvRaw);
    ctx->PSSetSamplers(0, 1, &prevSampRaw);
    ctx->PSSetConstantBuffers(0, 1, &prevCbRaw);
  }
}  // namespace SITD::Engine
