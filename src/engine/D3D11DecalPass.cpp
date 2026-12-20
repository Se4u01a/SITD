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
      float invViewProj[4][4];
      float circleColor[4];
      float highAlertColor[4];
      float coneColor[4];
      float params[4];  // x=dynResX, y=dynResY, z=time, w=enemyCount
      DecalEnemyGpuData enemies[D3D11DecalFrameData::kMaxEnemies];
    };
    static_assert(sizeof(DecalConstantsGpu) % 16 == 0);

    constexpr const char* kDecalShaderSource = R"HLSL(
Texture2D<float> g_DepthTex : register(t0);
SamplerState     g_PointClamp : register(s0);

struct EnemyData
{
    float4 relPosAndRadius; // xyz = enemyPos - camPos, w = visualRadius
    float4 coneAndFlags;    // x = coneProgress, y = coneYawRad, z = halfAngleRad, w = bitmask
};

cbuffer DecalCB : register(b0)
{
    row_major float4x4 g_InvViewProj;
    float4             g_CircleColor;
    float4             g_HighAlertColor;
    float4             g_ConeColor;
    float4             g_Params; // x = dynResX, y = dynResY, z = time, w = enemyCount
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
    float2 depthUV = input.uv * g_Params.xy;
    float  depth   = g_DepthTex.SampleLevel(g_PointClamp, depthUV, 0).r;

    if (depth <= 0.00001 || depth >= 0.99995) {
        discard;
    }

    float4 ndc  = float4(input.uv.x * 2.0 - 1.0, (1.0 - input.uv.y) * 2.0 - 1.0, depth, 1.0);
    float4 relH = mul(g_InvViewProj, ndc);
    if (abs(relH.w) < 1e-6) {
        discard;
    }
    float3 relPos = relH.xyz / relH.w;

    // Reconstruct surface normal from screen-space depth derivatives so decals drape onto
    // ground, roads, stairs, and slopes while smoothly fading off vertical walls and NPC bodies.
    float3 ddxP = ddx(relPos);
    float3 ddyP = ddy(relPos);
    float3 nrm  = cross(ddxP, ddyP);
    float  nLen = length(nrm);
    float  slopeMask = (nLen > 1e-5) ? smoothstep(0.18, 0.55, abs(nrm.z / nLen)) : 1.0;

    uint count = min((uint)g_Params.w, 32u);

    float3 accumRGB   = float3(0.0, 0.0, 0.0);
    float  accumAlpha = 0.0;

    [loop]
    for (uint i = 0; i < count; ++i)
    {
        float3 enemyRel = g_Enemies[i].relPosAndRadius.xyz;
        float  radius   = g_Enemies[i].relPosAndRadius.w;
        float3 delta    = relPos - enemyRel;

        float dz = abs(delta.z);
        if (dz > 140.0) {
            continue;
        }

        float r = length(delta.xy);
        if (r > radius + 24.0) {
            continue;
        }

        float zMask = 1.0 - smoothstep(75.0, 140.0, dz);
        uint  bits  = (uint)round(g_Enemies[i].coneAndFlags.w);
        bool  hasLOS      = (bits & 1u) != 0u;
        bool  isHighAlert = (bits & 2u) != 0u;
        bool  isHighLevel = (bits & 4u) != 0u;

        float losAlpha = hasLOS ? 1.0 : 0.34;
        float aa       = clamp(fwidth(r) * 1.25, 1.5, 16.0);

        float4 baseCol = isHighAlert ? g_HighAlertColor : g_CircleColor;
        float  normR   = saturate(r / max(radius, 1.0));

        // 1. Subtle PoE2 interior ground gradient (soft in center, brighter approaching rim).
        float insideMask  = 1.0 - smoothstep(radius - aa, radius + aa, r);
        float fillGrad    = (0.04 + 0.22 * pow(normR, 2.6)) * insideMask;

        // 2. Crisp anti-aliased glowing outer ring + soft outer halo.
        float ringHalfW   = isHighLevel ? 5.2 : (isHighAlert ? 4.6 : 3.6);
        float ringCore    = 1.0 - smoothstep(ringHalfW - aa * 0.5, ringHalfW + aa, abs(r - radius));
        float ringHalo    = (1.0 - smoothstep(ringHalfW, ringHalfW + 14.0, abs(r - radius))) * 0.24;

        // High-level threat double inner accent ring.
        float innerAccent = 0.0;
        if (isHighLevel) {
            float innerR = radius * 0.93;
            innerAccent  = (1.0 - smoothstep(1.5, 1.5 + aa, abs(r - innerR))) * 0.45;
        }

        float  circleAlpha = saturate((fillGrad + ringCore * 0.95 + ringHalo + innerAccent) * baseCol.a * losAlpha * zMask * slopeMask);
        float3 circleRGB   = baseCol.rgb * (1.0 + ringCore * 0.35);

        // 3. Growing red Alert Cone (radial gradient + bright leading arc + crisp side edges).
        float coneProg = g_Enemies[i].coneAndFlags.x;
        float coneAlpha = 0.0;
        float3 coneRGB  = g_ConeColor.rgb;
        if (coneProg > 0.005) {
            float coneLen = max(radius * saturate(coneProg), 4.0);
            if (r <= coneLen + aa + 10.0) {
                float coneYaw   = g_Enemies[i].coneAndFlags.y;
                float halfAng   = g_Enemies[i].coneAndFlags.z;
                // Skyrim heading yaw: 0 = +Y North, +pi/2 = +X East -> atan2(dx, dy)
                float pxYaw     = atan2(delta.x, delta.y);
                float angDiff   = abs(atan2(sin(pxYaw - coneYaw), cos(pxYaw - coneYaw)));
                float angAA     = clamp(fwidth(angDiff) * 1.25, 0.008, 0.08);

                float angMask   = 1.0 - smoothstep(halfAng - angAA, halfAng + angAA, angDiff);
                float radMask   = 1.0 - smoothstep(coneLen - aa, coneLen + aa, r);
                float coneBody  = angMask * radMask;

                float radialGrad = 0.45 + 0.55 * smoothstep(0.0, coneLen, r);
                float leadingRim = angMask * (1.0 - smoothstep(3.0, 3.0 + aa * 1.2, abs(r - coneLen)));
                float sideEdge   = radMask * (1.0 - smoothstep(angAA * 1.2, angAA * 2.8, abs(angDiff - halfAng))) * 0.70;
                float pulse      = 1.0 + 0.18 * smoothstep(0.60, 1.0, coneProg) * sin(g_Params.z * 10.0);

                float rawConeA   = saturate((coneBody * radialGrad * g_ConeColor.a + leadingRim * 0.85 + sideEdge * 0.55) * pulse);
                coneAlpha        = rawConeA * (hasLOS ? 1.0 : 0.42) * zMask * slopeMask;
                coneRGB          = g_ConeColor.rgb * (1.0 + leadingRim * 0.45);
            }
        }

        // Composite cone over circle for this enemy.
        float3 enemyRGB   = lerp(circleRGB, coneRGB, saturate(coneAlpha / max(coneAlpha + circleAlpha * 0.35, 1e-4)));
        float  enemyAlpha = saturate(circleAlpha + coneAlpha * (1.0 - circleAlpha * 0.5));

        // Premultiplied-style screen-friendly accumulation across enemies.
        accumRGB   = accumRGB + enemyRGB * enemyAlpha * (1.0 - accumAlpha);
        accumAlpha = accumAlpha + enemyAlpha * (1.0 - accumAlpha);
    }

    if (accumAlpha <= 0.002) {
        discard;
    }

    return float4(accumRGB / max(accumAlpha, 1e-4), saturate(accumAlpha));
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
    ComPtr<ID3D11PixelShader>       ps;
    ComPtr<ID3D11Buffer>            cb;
    ComPtr<ID3D11SamplerState>      pointClamp;
    ComPtr<ID3D11BlendState>        alphaBlend;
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

    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    ComPtr<ID3DBlob> errBlob;

    HRESULT hr = D3DCompile(
      kDecalShaderSource,
      std::strlen(kDecalShaderSource),
      "SITD_DecalShader.hlsl",
      nullptr,
      nullptr,
      "VSMain",
      "vs_5_0",
      D3DCOMPILE_OPTIMIZATION_LEVEL3,
      0,
      &vsBlob,
      &errBlob);
    if (FAILED(hr) || !vsBlob) {
      logger::error(
        "D3D11DecalPass: VS compile failed (hr=0x{:08X}): {}",
        static_cast<std::uint32_t>(hr),
        errBlob ? static_cast<const char*>(errBlob->GetBufferPointer()) : "<none>");
      return false;
    }

    errBlob.Reset();
    hr = D3DCompile(
      kDecalShaderSource,
      std::strlen(kDecalShaderSource),
      "SITD_DecalShader.hlsl",
      nullptr,
      nullptr,
      "PSMain",
      "ps_5_0",
      D3DCOMPILE_OPTIMIZATION_LEVEL3,
      0,
      &psBlob,
      &errBlob);
    if (FAILED(hr) || !psBlob) {
      logger::error(
        "D3D11DecalPass: PS compile failed (hr=0x{:08X}): {}",
        static_cast<std::uint32_t>(hr),
        errBlob ? static_cast<const char*>(errBlob->GetBufferPointer()) : "<none>");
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
    blendDesc.RenderTarget[0].BlendEnable           = TRUE;
    blendDesc.RenderTarget[0].SrcBlend              = D3D11_BLEND_SRC_ALPHA;
    blendDesc.RenderTarget[0].DestBlend             = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOp               = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].SrcBlendAlpha         = D3D11_BLEND_ZERO;
    blendDesc.RenderTarget[0].DestBlendAlpha        = D3D11_BLEND_ONE;
    blendDesc.RenderTarget[0].BlendOpAlpha          = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(device->CreateBlendState(&blendDesc, &impl->alphaBlend))) {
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
    logger::info("Initialized native D3D11DecalPass (HLSL SM5 screen-space depth decals)");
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
    if (!ready_ || !impl_ || !frame.valid || frame.enemyCount == 0u || viewportW <= 1.0f || viewportH <= 1.0f) {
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
    gpu->params[0] = frame.dynResScaleX;
    gpu->params[1] = frame.dynResScaleY;
    gpu->params[2] = frame.timeSeconds;
    gpu->params[3] = static_cast<float>(std::min(frame.enemyCount, D3D11DecalFrameData::kMaxEnemies));
    std::memcpy(gpu->enemies, frame.enemies.data(), sizeof(gpu->enemies));
    ctx->Unmap(impl_->cb.Get(), 0);

    // Save ImGui/Skyrim D3D11 pipeline state so we leave zero footprint.
    ComPtr<ID3D11VertexShader>      prevVS;
    ComPtr<ID3D11PixelShader>       prevPS;
    ComPtr<ID3D11GeometryShader>    prevGS;
    ComPtr<ID3D11InputLayout>       prevIL;
    ComPtr<ID3D11BlendState>        prevBlend;
    ComPtr<ID3D11DepthStencilState> prevDS;
    ComPtr<ID3D11RasterizerState>   prevRS;
    ComPtr<ID3D11ShaderResourceView> prevPSSRV;
    ComPtr<ID3D11SamplerState>      prevPSSamp;
    ComPtr<ID3D11Buffer>            prevPSCB;
    ComPtr<ID3D11RenderTargetView>  prevRTV;
    ComPtr<ID3D11DepthStencilView>  prevDSV;
    D3D11_PRIMITIVE_TOPOLOGY        prevTopo{D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST};
    float                           prevBlendFactor[4]{};
    UINT                            prevSampleMask{0xFFFFFFFFu};
    UINT                            prevStencilRef{0};
    UINT                            prevVPCount{1};
    D3D11_VIEWPORT                  prevVP{};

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

    constexpr float kZeroBlendFactor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ID3D11Buffer*   cbRaw               = impl_->cb.Get();
    ID3D11SamplerState* sampRaw         = impl_->pointClamp.Get();

    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(impl_->rasterizer.Get());
    ctx->OMSetBlendState(impl_->alphaBlend.Get(), kZeroBlendFactor, 0xFFFFFFFFu);
    ctx->OMSetDepthStencilState(impl_->depthDisabled.Get(), 0);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(impl_->vs.Get(), nullptr, 0);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->PSSetShader(impl_->ps.Get(), nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, &cbRaw);
    ctx->PSSetSamplers(0, 1, &sampRaw);
    ctx->PSSetShaderResources(0, 1, &depthSRV);

    // Single fullscreen triangle draws all enemies' circles & alert cones in one pass.
    ctx->Draw(3, 0);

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
