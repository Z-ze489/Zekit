#include "pch.h"

#include "include/render/ZeD3D12Context.h"
#include "include/ZeLog.h"

#include <cstddef>
#include <memory>
#include <mutex>

// D3D12 implementation is compiled only where the backend is enabled
// (Windows). On other platforms only the graceful Unsupported path below is
// compiled; no D3D12/DXGI header or COM type is referenced.
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
#  include "ZeD3D12Context.h"   // internal Dx::D3D12Context (reused)
#  include <exception>
#  include <Windows.h>

static_assert(sizeof(Kit::CpuDescriptorHandle) == sizeof(D3D12_CPU_DESCRIPTOR_HANDLE),
              "CpuDescriptorHandle size mismatch");
static_assert(offsetof(Kit::CpuDescriptorHandle, ptr) ==
              offsetof(D3D12_CPU_DESCRIPTOR_HANDLE, ptr),
              "CpuDescriptorHandle layout mismatch");
#endif

namespace Kit {
namespace {

#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
Rhi::Gpu MapGpu(int gpu) {
    switch (gpu) {
    case 1:  return Rhi::Gpu::Discrete;
    case 2:  return Rhi::Gpu::Integrated;
    default: return Rhi::Gpu::Auto;
    }
}
#endif

} // namespace

struct D3D12Context::Impl {
    // Serializes command list / queue / swapchain operations when driven from
    // a CanvasView render thread (swapchain resize/recreate is serial).
    mutable std::recursive_mutex mutex;
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    Dx::D3D12Context dx;      // internal context: device/queue/swapchain/rtv/fence
    bool created = false;
    void* lastInstance = nullptr;
    void* lastHwnd = nullptr;
    D3D12Options lastOptions{};
#endif
    Status status = kSupported ? Status::Failed : Status::Unsupported;
};

D3D12Context::D3D12Context() : m_impl(std::make_unique<Impl>()) {}
D3D12Context::~D3D12Context() { Release(); }

bool D3D12Context::Create(void* hinstance, void* hwnd, const D3D12Options& options) {
    if (!m_impl) m_impl = std::make_unique<Impl>();
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
#if !(defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12)
    (void)hinstance;
    (void)hwnd;
    (void)options;
    static bool s_warnedUnsupported = false;
    if (!s_warnedUnsupported) {
        s_warnedUnsupported = true;
        ZEKIT_LOGW("render", "D3D12 context is not supported on this platform");
    }
    m_impl->status = Status::Unsupported;
    return false;
#else
    Impl& im = *m_impl;
    im.lastInstance = hinstance;
    im.lastHwnd = hwnd;
    im.lastOptions = options;
    if (im.created && im.dx.isReady()) {
        im.status = Status::Ok;
        return true;
    }
    if (!hwnd) {
        ZEKIT_LOGE("render", "D3D12Context::Create failed: native window is null");
        im.status = Status::Failed;
        return false;
    }

    im.dx.setClearAlpha(options.transparent ? 0.0f : 1.0f);
    im.dx.setSwapInterval(options.vsync ? 1 : 0);
    try {
        im.dx.init(static_cast<HINSTANCE>(hinstance),
                   reinterpret_cast<HWND>(hwnd),
                   MapGpu(options.gpu));
    } catch (const std::exception& e) {
        im.dx.cleanup();
        im.created = false;
        ZEKIT_LOGE("render", "D3D12Context::Create failed: %s", e.what());
        im.status = Status::Failed;
        return false;
    } catch (...) {
        im.dx.cleanup();
        im.created = false;
        ZEKIT_LOGE("render", "D3D12Context::Create failed: unknown error");
        im.status = Status::Failed;
        return false;
    }
    if (!im.dx.isReady()) {
        im.dx.cleanup();
        im.created = false;
        ZEKIT_LOGE("render", "D3D12Context::Create failed: swapchain is not ready");
        im.status = Status::Failed;
        return false;
    }
    im.created = true;
    im.status = Status::Ok;
    return true;
#endif
}

bool D3D12Context::Resize(uint32_t width, uint32_t height) {
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
    (void)width;
    (void)height;
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    if (!m_impl || !m_impl->created || width == 0 || height == 0) return false;
    // Lazy: BeginFrame re-reads the client rect and rebuilds the swapchain.
    return true;
#else
    return false;
#endif
}

void D3D12Context::Release() {
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
    if (!m_impl) return;
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    if (m_impl->created) {
        m_impl->dx.cleanup();
        m_impl->created = false;
    }
#endif
}

bool D3D12Context::Recover() {
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
    if (!m_impl) return false;
#if !(defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12)
    return false;
#else
    Impl& im = *m_impl;
    if (im.status == Status::Unsupported) return false;
    if (im.created && im.dx.isReady()) {
        im.status = Status::Ok;
        return true;
    }
    if (!im.lastHwnd) return false;
    void* hinstance = im.lastInstance;
    void* hwnd = im.lastHwnd;
    D3D12Options options = im.lastOptions;
    Release();
    return Create(hinstance, hwnd, options);
#endif
}

void* D3D12Context::device() const {
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    return (m_impl && m_impl->created)
        ? static_cast<void*>(m_impl->dx.device()) : nullptr;
#else
    return nullptr;
#endif
}

void* D3D12Context::commandQueue() const {
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    return (m_impl && m_impl->created)
        ? static_cast<void*>(m_impl->dx.commandQueue()) : nullptr;
#else
    return nullptr;
#endif
}

void* D3D12Context::swapchain() const {
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    return (m_impl && m_impl->created)
        ? static_cast<void*>(m_impl->dx.swapchain()) : nullptr;
#else
    return nullptr;
#endif
}

uint32_t D3D12Context::imageCount() const {
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    return (m_impl && m_impl->created) ? m_impl->dx.framesInFlight() : 0u;
#else
    return 0u;
#endif
}

uint32_t D3D12Context::rtvDescriptorSize() const {
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    return (m_impl && m_impl->created) ? m_impl->dx.rtvDescriptorSize() : 0u;
#else
    return 0u;
#endif
}

CpuDescriptorHandle D3D12Context::rtvHandle(uint32_t index) const {
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    if (!m_impl || !m_impl->created || index >= m_impl->dx.framesInFlight())
        return CpuDescriptorHandle{};
    const D3D12_CPU_DESCRIPTOR_HANDLE h = m_impl->dx.rtvFor(index);
    CpuDescriptorHandle out;
    out.ptr = static_cast<uintptr_t>(h.ptr);
    return out;
#else
    (void)index;
    return CpuDescriptorHandle{};
#endif
}

uint64_t D3D12Context::Signal() {
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    return (m_impl && m_impl->created) ? m_impl->dx.signalQueue() : 0ull;
#else
    return 0ull;
#endif
}

bool D3D12Context::WaitForFence(uint64_t value, uint32_t timeoutMs) {
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
    (void)value;
    (void)timeoutMs;
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    return (m_impl && m_impl->created)
        ? m_impl->dx.waitForFenceValue(value, timeoutMs) : false;
#else
    return false;
#endif
}

bool D3D12Context::BeginFrame(D3D12FrameInfo& out) {
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
    (void)out;
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    if (!m_impl || !m_impl->created) return false;
    Impl& im = *m_impl;
    Dx::D3D12Context::FrameInfo fi{};
    uint64_t fenceValue = 0;
    if (!im.dx.beginExternalFrame(fi, fenceValue)) {
        im.status = Status::Failed;
        return false;
    }
    D3D12FrameInfo info{};
    info.cmd = static_cast<void*>(fi.cmd);
    info.allocator = static_cast<void*>(fi.allocator);
    info.backBuffer = static_cast<void*>(im.dx.backBuffer(fi.imageIndex));
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = im.dx.rtvFor(fi.imageIndex);
    info.rtv.ptr = static_cast<uintptr_t>(rtv.ptr);
    info.imageIndex = fi.imageIndex;
    info.frameSlot = fi.frameSlot;
    info.width = fi.width;
    info.height = fi.height;
    info.format = static_cast<uint32_t>(fi.format);
    info.fenceValue = fenceValue;
    out = info;
    im.status = Status::Ok;
    return true;
#else
    return false;
#endif
}

bool D3D12Context::EndFrame(const D3D12FrameInfo& frame) {
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
    (void)frame;
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    if (!m_impl || !m_impl->created) return false;
    Impl& im = *m_impl;
    Dx::D3D12Context::FrameInfo fi{};
    fi.cmd = static_cast<ID3D12GraphicsCommandList*>(frame.cmd);
    fi.allocator = static_cast<ID3D12CommandAllocator*>(frame.allocator);
    fi.imageIndex = frame.imageIndex;
    fi.frameSlot = frame.frameSlot;
    fi.width = frame.width;
    fi.height = frame.height;
    fi.format = static_cast<DXGI_FORMAT>(frame.format);
    const bool ok = im.dx.endExternalFrame(fi, im.lastOptions.vsync ? 1 : 0);
    im.status = ok ? Status::Ok : Status::Failed;
    return ok;
#else
    return false;
#endif
}

Rhi::DeviceInfo D3D12Context::deviceInfo() const {
#if defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12
    return (m_impl && m_impl->created) ? m_impl->dx.deviceInfo() : Rhi::DeviceInfo{};
#else
    return Rhi::DeviceInfo{};
#endif
}

Status D3D12Context::status() const {
    return m_impl ? m_impl->status : Status::Unsupported;
}

} // namespace Kit
