#include "PCH.h"
#include "engine/WidgetIconAtlas.h"

#include <d3d11.h>
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <filesystem>
#include <vector>

namespace SITD::Engine
{
  namespace
  {
    constexpr std::size_t kIconCount = static_cast<std::size_t>(WidgetIconId::Count);

    constexpr std::array<const wchar_t*, kIconCount> kIconFilenames = {
      L"AmbushMark.png",
      L"ShadowMark.png",
      L"ShadowShardEmpty.png",
      L"ShadowShardFull.png",
      L"DetectionEyeClosed.png",
      L"DetectionEyeOpen.png",
      L"DarkMistIcon.png",
      L"ReflexIcon.png",
    };

    std::filesystem::path ResolveIconsDirectory()
    {
      const std::filesystem::path relDir = L"Data\\SKSE\\Plugins\\ShadowsInTheDarkness\\Icons";
      std::error_code             ec;
      if (std::filesystem::exists(relDir, ec) && std::filesystem::is_directory(relDir, ec)) {
        return relDir;
      }

      HMODULE mod = nullptr;
      if (GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&ResolveIconsDirectory),
            &mod) &&
          mod) {
        wchar_t buf[MAX_PATH]{};
        const DWORD len = GetModuleFileNameW(mod, buf, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
          const auto dllDir = std::filesystem::path(buf).parent_path() / L"ShadowsInTheDarkness" / L"Icons";
          if (std::filesystem::exists(dllDir, ec) && std::filesystem::is_directory(dllDir, ec)) {
            return dllDir;
          }
        }
      }
      return relDir;
    }

    struct ScopedComInit
    {
      bool shouldUninit{false};
      bool ok{false};

      ScopedComInit() noexcept
      {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(hr)) {
          shouldUninit = true;
          ok           = true;
        } else if (hr == RPC_E_CHANGED_MODE) {
          ok = true;
        }
      }

      ~ScopedComInit() noexcept
      {
        if (shouldUninit) {
          CoUninitialize();
        }
      }

      ScopedComInit(const ScopedComInit&)            = delete;
      ScopedComInit& operator=(const ScopedComInit&) = delete;
    };

    bool LoadPngToSrv(
      ID3D11Device*                                     device,
      IWICImagingFactory*                               wicFactory,
      const std::filesystem::path&                      filePath,
      Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& outSrv,
      float&                                            outW,
      float&                                            outH)
    {
      if (!device || !wicFactory) {
        return false;
      }
      std::error_code ec;
      if (!std::filesystem::exists(filePath, ec) || !std::filesystem::is_regular_file(filePath, ec)) {
        return false;
      }

      Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
      HRESULT hr = wicFactory->CreateDecoderFromFilename(
        filePath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf());
      if (FAILED(hr) || !decoder) {
        logger::warn("WidgetIconAtlas: failed to decode '{}' (0x{:08X})", filePath.string(), static_cast<std::uint32_t>(hr));
        return false;
      }

      Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
      hr = decoder->GetFrame(0u, frame.GetAddressOf());
      if (FAILED(hr) || !frame) {
        return false;
      }

      UINT w = 0u;
      UINT h = 0u;
      hr     = frame->GetSize(&w, &h);
      if (FAILED(hr) || w == 0u || h == 0u || w > 2048u || h > 2048u) {
        logger::warn("WidgetIconAtlas: invalid dimensions {}x{} in '{}'", w, h, filePath.string());
        return false;
      }

      Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
      hr = wicFactory->CreateFormatConverter(converter.GetAddressOf());
      if (FAILED(hr) || !converter) {
        return false;
      }

      hr = converter->Initialize(
        frame.Get(),
        GUID_WICPixelFormat32bppRGBA,
        WICBitmapDitherTypeNone,
        nullptr,
        0.0,
        WICBitmapPaletteTypeCustom);
      if (FAILED(hr)) {
        return false;
      }

      const std::size_t         stride = static_cast<std::size_t>(w) * 4u;
      std::vector<std::uint8_t> pixels(stride * static_cast<std::size_t>(h));
      hr = converter->CopyPixels(
        nullptr, static_cast<UINT>(stride), static_cast<UINT>(pixels.size()), pixels.data());
      if (FAILED(hr)) {
        return false;
      }

      D3D11_TEXTURE2D_DESC desc{};
      desc.Width            = w;
      desc.Height           = h;
      desc.MipLevels        = 1u;
      desc.ArraySize        = 1u;
      desc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
      desc.SampleDesc.Count = 1u;
      desc.Usage            = D3D11_USAGE_IMMUTABLE;
      desc.BindFlags        = D3D11_BIND_SHADER_RESOURCE;

      D3D11_SUBRESOURCE_DATA initData{};
      initData.pSysMem     = pixels.data();
      initData.SysMemPitch = static_cast<UINT>(stride);

      Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
      hr = device->CreateTexture2D(&desc, &initData, tex.GetAddressOf());
      if (FAILED(hr) || !tex) {
        return false;
      }

      D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
      srvDesc.Format              = DXGI_FORMAT_R8G8B8A8_UNORM;
      srvDesc.ViewDimension       = D3D11_SRV_DIMENSION_TEXTURE2D;
      srvDesc.Texture2D.MipLevels = 1u;

      hr = device->CreateShaderResourceView(tex.Get(), &srvDesc, outSrv.ReleaseAndGetAddressOf());
      if (FAILED(hr) || !outSrv) {
        return false;
      }

      outW = static_cast<float>(w);
      outH = static_cast<float>(h);
      return true;
    }
  }  // namespace

  struct WidgetIconAtlas::Impl
  {
    struct Slot
    {
      Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv{};
      float                                            width{0.0f};
      float                                            height{0.0f};
    };

    std::array<Slot, kIconCount>                                  slots{};
    std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> retiredSrvs{};
    std::atomic<bool>                                             reloadPending{true};
    std::atomic<std::uint32_t>                                    loadedCount{0u};
  };

  WidgetIconAtlas::WidgetIconAtlas() : impl_(new Impl()) {}

  WidgetIconAtlas& WidgetIconAtlas::GetSingleton() noexcept
  {
    // Intentionally leaked immortal singleton so DLL_PROCESS_DETACH never releases D3D11 objects after teardown.
    static WidgetIconAtlas* instance = new WidgetIconAtlas();
    return *instance;
  }

  void WidgetIconAtlas::RequestReload() noexcept
  {
    if (impl_) {
      impl_->reloadPending.store(true, std::memory_order_release);
    }
  }

  void WidgetIconAtlas::SyncOnRenderThread() noexcept
  {
    if (!impl_) return;

    // Retire SRVs created before the previous reload (1-frame delay guarantees ImGui DrawData never sees a freed pointer).
    if (!impl_->retiredSrvs.empty()) {
      impl_->retiredSrvs.clear();
    }

    if (!impl_->reloadPending.exchange(false, std::memory_order_acq_rel)) {
      return;
    }

    auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
    if (!renderer) {
      impl_->reloadPending.store(true, std::memory_order_release);
      return;
    }
    auto* device = reinterpret_cast<ID3D11Device*>(renderer->GetRuntimeData().forwarder);
    if (!device) {
      impl_->reloadPending.store(true, std::memory_order_release);
      return;
    }

    for (auto& slot : impl_->slots) {
      if (slot.srv) {
        impl_->retiredSrvs.push_back(std::move(slot.srv));
      }
      slot.width  = 0.0f;
      slot.height = 0.0f;
    }

    ScopedComInit com;
    if (!com.ok) {
      impl_->loadedCount.store(0u, std::memory_order_relaxed);
      logger::warn("WidgetIconAtlas: CoInitializeEx failed; falling back to vector icons");
      return;
    }

    Microsoft::WRL::ComPtr<IWICImagingFactory> wicFactory;
    const HRESULT hr = CoCreateInstance(
      CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wicFactory.GetAddressOf()));
    if (FAILED(hr) || !wicFactory) {
      impl_->loadedCount.store(0u, std::memory_order_relaxed);
      logger::warn("WidgetIconAtlas: CoCreateInstance(WICImagingFactory) failed (0x{:08X})", static_cast<std::uint32_t>(hr));
      return;
    }

    const auto    iconsDir = ResolveIconsDirectory();
    std::uint32_t count    = 0u;
    for (std::size_t i = 0; i < kIconCount; ++i) {
      const auto path = iconsDir / kIconFilenames[i];
      if (LoadPngToSrv(device, wicFactory.Get(), path, impl_->slots[i].srv, impl_->slots[i].width, impl_->slots[i].height)) {
        ++count;
      }
    }

    impl_->loadedCount.store(count, std::memory_order_relaxed);
    logger::info("WidgetIconAtlas: loaded {}/{} custom PNG widget icons from '{}'", count, kIconCount, iconsDir.string());
  }

  WidgetIconEntry WidgetIconAtlas::Get(WidgetIconId id) const noexcept
  {
    if (!impl_) return {};
    const auto idx = static_cast<std::size_t>(id);
    if (idx >= kIconCount) return {};
    const auto& slot = impl_->slots[idx];
    return WidgetIconEntry{slot.srv.Get(), slot.width, slot.height};
  }

  std::uint32_t WidgetIconAtlas::GetLoadedCount() const noexcept
  {
    return impl_ ? impl_->loadedCount.load(std::memory_order_relaxed) : 0u;
  }

  void WidgetIconAtlas::Shutdown() noexcept
  {
    if (!impl_) return;
    for (auto& slot : impl_->slots) {
      slot.srv.Reset();
      slot.width  = 0.0f;
      slot.height = 0.0f;
    }
    impl_->retiredSrvs.clear();
    impl_->loadedCount.store(0u, std::memory_order_relaxed);
  }
}  // namespace SITD::Engine
