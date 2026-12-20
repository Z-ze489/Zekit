#pragma once
// Public D3D12 context. Stage 1 keeps this header self-contained and usable
// on every platform: no platform or COM headers are included, and on
// unsupported platforms the class still exists with kSupported == false and
// Create() returning false with Status::Unsupported. The full implementation
// is scheduled for stage 2/3.

#include "ZeRenderConfig.h"
#include "ZeRenderBackend.h"   // Rhi::DeviceInfo

#include <cstdint>
#include <memory>

namespace Kit {

struct D3D12Options {
    int  gpu         = -1;      // -1 = auto, otherwise Rhi::Gpu value
    bool vsync       = true;    // Present sync interval semantics: true = SyncInterval 1 (vsync,
                                // waits for vblank); false = SyncInterval 0 (uncapped immediate
                                // present). Same policy as SetSwapInterval(1)/(0) and
                                // SetPresentMode(vsync/uncapped); changing it recreates the
                                // swap chain. Command list / command queue / swapchain operations
                                // are serialized by an internal mutex (render-thread safe).
    bool transparent = false;
};

// ABI-compatible mirror of D3D12_CPU_DESCRIPTOR_HANDLE.
struct CpuDescriptorHandle {
    uintptr_t ptr = 0;
};

// Per-frame description. Platform COM interfaces are passed as void* so this
// header never has to declare or include platform types.
struct D3D12FrameInfo {
    void*              cmd        = nullptr;
    void*              allocator  = nullptr;
    void*              backBuffer = nullptr;
    CpuDescriptorHandle rtv{};
    uint32_t           imageIndex = 0;
    uint32_t           frameSlot  = 0;
    uint32_t           width      = 0;
    uint32_t           height     = 0;
    uint32_t           format     = 0;   // DXGI_FORMAT
    uint64_t           fenceValue = 0;
};

class D3D12Context {
public:
    static constexpr bool kSupported = (ZEKIT_RENDER_D3D12 != 0);

    D3D12Context();
    ~D3D12Context();
    D3D12Context(const D3D12Context&) = delete;
    D3D12Context& operator=(const D3D12Context&) = delete;

    // Windows: hinstance = HINSTANCE, hwnd = HWND (both as opaque pointers).
    // Other platforms: logs a warning and returns false with Status::Unsupported.
    bool Create(void* hinstance, void* hwnd, const D3D12Options& options = D3D12Options{});
    bool Resize(uint32_t width, uint32_t height);
    void Release();
    bool Recover();

    void* device() const;
    void* commandQueue() const;
    void* swapchain() const;
    uint32_t imageCount() const;
    uint32_t rtvDescriptorSize() const;
    CpuDescriptorHandle rtvHandle(uint32_t index) const;
    uint64_t Signal();
    bool WaitForFence(uint64_t value, uint32_t timeoutMs = 0xFFFFFFFFu);
    bool BeginFrame(D3D12FrameInfo& out);
    bool EndFrame(const D3D12FrameInfo& frame);

    Rhi::DeviceInfo deviceInfo() const;
    Status status() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace Kit
