#include "render/nvrhi/device.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dxgi1_6.h>
#include <nvrhi/d3d12.h>

#include <SDL3/SDL.h>

#include <cstdio>
#include <vector>

namespace {

constexpr UINT kSwapBufferCount = 3;
constexpr DXGI_FORMAT kSwapDxgiFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

std::string wide_to_utf8(const wchar_t* s) {
    if (!s || !*s) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out.data(), n, nullptr, nullptr);
    return out;
}

std::string hr_error(const char* what, HRESULT hr) {
    char buf[160];
    std::snprintf(buf, sizeof(buf), "%s (HRESULT 0x%08lx)", what, static_cast<unsigned long>(hr));
    return buf;
}

void CALLBACK debug_message(D3D12_MESSAGE_CATEGORY /*category*/, D3D12_MESSAGE_SEVERITY severity, D3D12_MESSAGE_ID id,
                            LPCSTR text, void* /*context*/) {
    // Clears without the creation-time clear value are only slower; the render targets have no fixed clear colour.
    if (id == D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE) return;
    if (severity <= D3D12_MESSAGE_SEVERITY_WARNING) log_error("d3d12 [%d]: %s", static_cast<int>(id), text);
}

class D3D12Device final : public NvrhiDevice {
public:
    ~D3D12Device() override { destroy(); }

    bool create(SDL_Window* window, bool vsync, bool prefer_low_power, bool debug, std::string& err) override {
        vsync_ = vsync;

        HWND hwnd = static_cast<HWND>(
            SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
        if (!hwnd) {
            err = "SDL_PROP_WINDOW_WIN32_HWND_POINTER returned null";
            return false;
        }

        if (debug) {
            nvrhi::RefCountPtr<ID3D12Debug> dbg;
            if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&dbg))) && dbg) {
                dbg->EnableDebugLayer();
                log_info("d3d12: debug layer enabled");
            } else {
                log_info("d3d12: debug layer not available");
            }
        }

        UINT factory_flags = debug ? DXGI_CREATE_FACTORY_DEBUG : 0;
        HRESULT hr = CreateDXGIFactory2(factory_flags, IID_PPV_ARGS(&factory_));
        if (FAILED(hr) && factory_flags != 0) {
            hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory_));
        }
        if (FAILED(hr)) {
            err = hr_error("CreateDXGIFactory2 failed", hr);
            return false;
        }

        if (!pick_adapter(prefer_low_power, err)) {
            destroy();
            return false;
        }

        hr = D3D12CreateDevice(adapter_.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&d3d_device_));
        if (FAILED(hr)) {
            err = hr_error("D3D12CreateDevice failed", hr);
            destroy();
            return false;
        }

        if (debug) {
            // Without this the debug layer writes only to an attached debugger.
            nvrhi::RefCountPtr<ID3D12InfoQueue1> iq;
            DWORD cookie = 0;
            if (SUCCEEDED(d3d_device_->QueryInterface(IID_PPV_ARGS(&iq))) && iq &&
                SUCCEEDED(iq->RegisterMessageCallback(debug_message, D3D12_MESSAGE_CALLBACK_FLAG_NONE, nullptr, &cookie))) {
                log_info("d3d12: debug layer messages go to this log");
            }
        }

        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        qd.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
        qd.NodeMask = 1;
        hr = d3d_device_->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_));
        if (FAILED(hr)) {
            err = hr_error("CreateCommandQueue failed", hr);
            destroy();
            return false;
        }

        nvrhi::d3d12::DeviceDesc nd{};
        nd.errorCB = &msg_;
        nd.pDevice = d3d_device_.Get();
        nd.pGraphicsCommandQueue = queue_.Get();
        nvrhi_device_ = nvrhi::d3d12::createDevice(nd);
        if (!nvrhi_device_) {
            err = "nvrhi::d3d12::createDevice failed";
            destroy();
            return false;
        }

        nvrhi::RefCountPtr<IDXGIFactory5> f5;
        if (SUCCEEDED(factory_->QueryInterface(IID_PPV_ARGS(&f5))) && f5) {
            BOOL supported = FALSE;
            if (SUCCEEDED(f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &supported, sizeof(supported)))) {
                tearing_ = (supported != FALSE);
            }
        }

        int init_w = 0, init_h = 0;
        SDL_GetWindowSizeInPixels(window, &init_w, &init_h);
        if (init_w <= 0) init_w = 1;
        if (init_h <= 0) init_h = 1;

        DXGI_SWAP_CHAIN_DESC1 scd{};
        scd.Width = static_cast<UINT>(init_w);
        scd.Height = static_cast<UINT>(init_h);
        scd.Format = kSwapDxgiFormat;  // UNORM, not sRGB
        scd.SampleDesc.Count = 1;
        scd.SampleDesc.Quality = 0;
        scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scd.BufferCount = kSwapBufferCount;
        scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        scd.Scaling = DXGI_SCALING_STRETCH;
        scd.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
        scd.Flags = tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;

        nvrhi::RefCountPtr<IDXGISwapChain1> sc1;
        hr = factory_->CreateSwapChainForHwnd(queue_.Get(), hwnd, &scd, nullptr, nullptr, &sc1);
        if (FAILED(hr)) {
            err = hr_error("CreateSwapChainForHwnd failed", hr);
            destroy();
            return false;
        }
        hr = sc1->QueryInterface(IID_PPV_ARGS(&swap_chain_));
        if (FAILED(hr)) {
            err = hr_error("QueryInterface IDXGISwapChain4 failed", hr);
            destroy();
            return false;
        }

        factory_->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

        swap_w_ = init_w;
        swap_h_ = init_h;
        if (!create_back_buffers(err)) {
            destroy();
            return false;
        }
        return true;
    }

    nvrhi::IDevice* device() override { return nvrhi_device_.Get(); }
    nvrhi::Format swap_format() const override { return nvrhi::Format::RGBA8_UNORM; }

    nvrhi::ITexture* acquire(int w, int h, std::string& err) override {
        if (!swap_chain_ || !nvrhi_device_) {
            err = "d3d12 device is not initialized";
            return nullptr;
        }
        if (w <= 0 || h <= 0) {
            return nullptr;
        }
        if (w != swap_w_ || h != swap_h_ || need_resize_) {
            if (!resize_swapchain(w, h, err)) return nullptr;
        }
        const UINT idx = swap_chain_->GetCurrentBackBufferIndex();
        if (idx >= rhi_buffers_.size()) {
            err = "swapchain back buffer index out of range";
            return nullptr;
        }
        return rhi_buffers_[idx].Get();
    }

    bool present(std::string& err) override {
        if (!swap_chain_) {
            err = "d3d12 swapchain is not initialized";
            return false;
        }
        const UINT sync = vsync_ ? 1u : 0u;
        const UINT flags = (!vsync_ && tearing_) ? DXGI_PRESENT_ALLOW_TEARING : 0u;
        const HRESULT hr = swap_chain_->Present(sync, flags);
        if (FAILED(hr)) {
            if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
                err = hr_error("IDXGISwapChain::Present device lost", hr);
                return false;
            }
            need_resize_ = true;
            err = hr_error("IDXGISwapChain::Present failed", hr);
            return false;
        }
        return true;
    }

    const char* driver_name() const override { return "direct3d12"; }
    const char* adapter_name() const override { return adapter_name_.c_str(); }
    const char* driver_version() const override { return driver_version_.c_str(); }

    void destroy() override {
        wait_for_queue();
        rhi_buffers_.clear();
        native_buffers_.clear();
        if (swap_chain_) {
            swap_chain_->SetFullscreenState(FALSE, nullptr);
            swap_chain_ = nullptr;
        }
        nvrhi_device_ = nullptr;
        queue_ = nullptr;
        d3d_device_ = nullptr;
        adapter_ = nullptr;
        factory_ = nullptr;
        swap_w_ = 0;
        swap_h_ = 0;
        need_resize_ = false;
        tearing_ = false;
    }

private:
    // Waits for everything on the queue. NVRHI's waitForIdle covers its own command lists only, not the last Present, and
    // the back buffers must not be released before that has finished.
    void wait_for_queue() {
        if (!queue_ || !d3d_device_) return;
        nvrhi::RefCountPtr<ID3D12Fence> fence;
        if (FAILED(d3d_device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) return;
        if (FAILED(queue_->Signal(fence.Get(), 1))) return;
        fence->SetEventOnCompletion(1, nullptr);  // a null event blocks until the fence is reached
    }

    bool pick_adapter(bool prefer_low_power, std::string& err) {
        nvrhi::RefCountPtr<IDXGIFactory6> f6;
        const DXGI_GPU_PREFERENCE pref =
            prefer_low_power ? DXGI_GPU_PREFERENCE_MINIMUM_POWER : DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE;

        if (SUCCEEDED(factory_->QueryInterface(IID_PPV_ARGS(&f6))) && f6) {
            for (UINT i = 0;; ++i) {
                nvrhi::RefCountPtr<IDXGIAdapter1> cand;
                if (FAILED(f6->EnumAdapterByGpuPreference(i, pref, IID_PPV_ARGS(&cand)))) break;
                DXGI_ADAPTER_DESC1 desc{};
                if (FAILED(cand->GetDesc1(&desc))) continue;
                if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
                if (SUCCEEDED(D3D12CreateDevice(cand.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr))) {
                    adapter_ = cand;
                    adapter_name_ = wide_to_utf8(desc.Description);
                    read_driver_version();
                    return true;
                }
            }
        } else {
            for (UINT i = 0;; ++i) {
                nvrhi::RefCountPtr<IDXGIAdapter1> cand;
                if (FAILED(factory_->EnumAdapters1(i, &cand))) break;
                DXGI_ADAPTER_DESC1 desc{};
                if (FAILED(cand->GetDesc1(&desc))) continue;
                if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
                if (SUCCEEDED(D3D12CreateDevice(cand.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr))) {
                    adapter_ = cand;
                    adapter_name_ = wide_to_utf8(desc.Description);
                    read_driver_version();
                    return true;
                }
            }
        }

        err = "no hardware Direct3D 12 adapter found";
        return false;
    }

    void read_driver_version() {
        driver_version_.clear();
        if (!adapter_) return;
        LARGE_INTEGER ver{};
        if (SUCCEEDED(adapter_->CheckInterfaceSupport(__uuidof(IDXGIDevice), &ver))) {
            const uint64_t v = static_cast<uint64_t>(ver.QuadPart);
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u",
                          static_cast<unsigned>((v >> 48) & 0xFFFF),
                          static_cast<unsigned>((v >> 32) & 0xFFFF),
                          static_cast<unsigned>((v >> 16) & 0xFFFF),
                          static_cast<unsigned>(v & 0xFFFF));
            driver_version_ = buf;
        }
    }

    bool create_back_buffers(std::string& err) {
        native_buffers_.resize(kSwapBufferCount);
        rhi_buffers_.resize(kSwapBufferCount);
        for (UINT i = 0; i < kSwapBufferCount; ++i) {
            const HRESULT hr = swap_chain_->GetBuffer(i, IID_PPV_ARGS(&native_buffers_[i]));
            if (FAILED(hr)) {
                err = hr_error("IDXGISwapChain::GetBuffer failed", hr);
                return false;
            }
            nvrhi::TextureDesc td;
            td.width = static_cast<uint32_t>(swap_w_);
            td.height = static_cast<uint32_t>(swap_h_);
            td.format = nvrhi::Format::RGBA8_UNORM;
            td.debugName = "SwapChainBuffer";
            td.isRenderTarget = true;
            td.isUAV = false;
            td.initialState = nvrhi::ResourceStates::Present;
            td.keepInitialState = true;
            rhi_buffers_[i] = nvrhi_device_->createHandleForNativeTexture(
                nvrhi::ObjectTypes::D3D12_Resource, nvrhi::Object(native_buffers_[i].Get()), td);
            if (!rhi_buffers_[i]) {
                err = "createHandleForNativeTexture failed for swapchain back buffer";
                return false;
            }
        }
        return true;
    }

    bool resize_swapchain(int w, int h, std::string& err) {
        nvrhi_device_->waitForIdle();
        wait_for_queue();
        nvrhi_device_->runGarbageCollection();
        rhi_buffers_.clear();
        native_buffers_.clear();

        const UINT flags = tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;
        const HRESULT hr = swap_chain_->ResizeBuffers(
            kSwapBufferCount, static_cast<UINT>(w), static_cast<UINT>(h), kSwapDxgiFormat, flags);
        if (FAILED(hr)) {
            err = hr_error("IDXGISwapChain::ResizeBuffers failed", hr);
            return false;
        }
        swap_w_ = w;
        swap_h_ = h;
        need_resize_ = false;
        return create_back_buffers(err);
    }

    nvrhi::RefCountPtr<IDXGIFactory4> factory_;
    nvrhi::RefCountPtr<IDXGIAdapter1> adapter_;
    nvrhi::RefCountPtr<ID3D12Device> d3d_device_;
    nvrhi::RefCountPtr<ID3D12CommandQueue> queue_;
    nvrhi::RefCountPtr<IDXGISwapChain4> swap_chain_;
    nvrhi::d3d12::DeviceHandle nvrhi_device_;

    std::vector<nvrhi::RefCountPtr<ID3D12Resource>> native_buffers_;
    std::vector<nvrhi::TextureHandle> rhi_buffers_;

    std::string adapter_name_;
    std::string driver_version_;
    int swap_w_ = 0;
    int swap_h_ = 0;
    bool vsync_ = true;
    bool tearing_ = false;
    bool need_resize_ = false;
};

}  // namespace

std::unique_ptr<NvrhiDevice> create_device_d3d12() { return std::make_unique<D3D12Device>(); }
