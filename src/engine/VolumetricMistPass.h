#pragma once

#include "domain/VolumetricMistLayout.h"

#include <atomic>
#include <cstdint>
#include <mutex>

struct ID3D11Buffer;
struct ID3D11ComputeShader;
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11ShaderResourceView;
struct ID3D11Texture2D;
struct ID3D11UnorderedAccessView;

namespace SITD::Engine
{
  struct VolumetricMistDiagnostics
  {
    bool          hookInstalled{false};
    bool          shadersReady{false};
    bool          targetsReady{false};
    std::uint64_t renderedFrames{0};
    std::uint64_t skippedFrames{0};
    std::uint32_t lastWidth{0};
    std::uint32_t lastHeight{0};
    std::uint32_t lastUploadedVolumes{0};
    std::uint32_t lastPointLights{0};
    std::uint32_t lastErrorHr{0};
  };

  // Standalone D3D11 half-res 3D volumetric black Dark Mist compute renderer
  // (adapted from FogManager; embedded HLSL, zero external plugin/file dependencies).
  // Hooks Skyrim SE 1.5.97 Main_PostProcessing -> ImageSpaceManager (REL::ID(100430) + 0x1F0)
  // before HDR tonemapping so swirling black smoke responds to scene depth and live lights.
  class VolumetricMistPass
  {
  public:
    static VolumetricMistPass& GetSingleton() noexcept;

    // Compiles embedded compute shaders, allocates constant buffers, and installs the world post-process hook.
    // Call on SKSE kDataLoaded after D3D11 initialization.
    bool Install();

    // True when both the post-process hook and embedded compute shaders are ready.
    [[nodiscard]] bool IsActive() const noexcept
    {
      return hookInstalled_.load(std::memory_order_acquire) && shadersReady_.load(std::memory_order_acquire);
    }

    // Publishes a fresh GPU volume & disturbance snapshot from the main/game thread. Thread-safe.
    void PublishSnapshot(
      const Domain::GpuMistBuffer&            volumes,
      const Domain::GpuMistDisturbanceBuffer& disturbances);

    // Clears pending volumes and disturbances immediately (safe on load/revert/cell change/disable).
    void ClearSnapshot();

    // Lightweight atomic diagnostic counters for the SKSE Menu Framework debug menu.
    [[nodiscard]] VolumetricMistDiagnostics GetDiagnostics() const noexcept;

    // Invoked by the world post-process hook on the render thread.
    void RenderFrame(std::int32_t input);

  private:
    struct Impl;
    VolumetricMistPass();
    ~VolumetricMistPass() = default;

    bool CreateConstantBuffers();
    bool CompileShaders();
    bool EnsureTargets(ID3D11Texture2D* mainColorTex, ID3D11Texture2D* mainDepthTex);
    void ReleaseTargets() noexcept;
    void PopulateLighting(
      Domain::GpuMistFrameConstants& outFrame,
      const Domain::Float4&          cameraPos,
      std::uint32_t&                 outPointLightCount) const;

    Impl* impl_{nullptr};
    void* origWorldPostProcess_{nullptr};

    mutable std::mutex               snapshotMutex_{};
    Domain::GpuMistBuffer            pendingSnapshot_{};
    Domain::GpuMistDisturbanceBuffer pendingDisturbances_{};

    std::atomic<bool>          hookInstalled_{false};
    std::atomic<bool>          shadersReady_{false};
    std::atomic<bool>          targetsReady_{false};
    std::atomic<std::uint64_t> renderedFrames_{0u};
    std::atomic<std::uint64_t> skippedFrames_{0u};
    std::atomic<std::uint32_t> lastWidth_{0u};
    std::atomic<std::uint32_t> lastHeight_{0u};
    std::atomic<std::uint32_t> lastUploadedVolumes_{0u};
    std::atomic<std::uint32_t> lastPointLights_{0u};
    std::atomic<std::uint32_t> lastErrorHr_{0u};
  };
}  // namespace SITD::Engine
