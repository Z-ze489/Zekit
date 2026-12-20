#include "pch.h"

#include "include/render/ZeD3D12Context.h"
#include "include/ZeLog.h"

#include <memory>

namespace Kit {

struct D3D12Context::Impl {
    Status status = kSupported ? Status::Failed : Status::Unsupported;
};

D3D12Context::D3D12Context() : m_impl(std::make_unique<Impl>()) {}
D3D12Context::~D3D12Context() { Release(); }

bool D3D12Context::Create(void* hinstance, void* hwnd, const D3D12Options& options) {
#if !(defined(ZEKIT_RENDER_D3D12) && ZEKIT_RENDER_D3D12)
    (void)hinstance;
    (void)hwnd;
    (void)options;
    if (!m_impl) m_impl = std::make_unique<Impl>();
    ZEKIT_LOGW("render", "D3D12 context is not supported on this platform");
    m_impl->status = Status::Unsupported;
    return false;
#else
    (void)hinstance;
    (void)hwnd;
    (void)options;
    if (!m_impl) m_impl = std::make_unique<Impl>();
    ZEKIT_LOGW("render",
               "D3D12 context creation is not implemented in this stage");
    m_impl->status = Status::Failed;
    return false;
#endif
}

bool D3D12Context::Resize(uint32_t width, uint32_t height) {
    (void)width;
    (void)height;
    return false;
}

void D3D12Context::Release() {
}

bool D3D12Context::Recover() {
    return false;
}

void* D3D12Context::device() const { return nullptr; }
void* D3D12Context::commandQueue() const { return nullptr; }
void* D3D12Context::swapchain() const { return nullptr; }
uint32_t D3D12Context::imageCount() const { return 0; }
uint32_t D3D12Context::rtvDescriptorSize() const { return 0; }

CpuDescriptorHandle D3D12Context::rtvHandle(uint32_t index) const {
    (void)index;
    return {};
}

uint64_t D3D12Context::Signal() { return 0; }

bool D3D12Context::WaitForFence(uint64_t value, uint32_t timeoutMs) {
    (void)value;
    (void)timeoutMs;
    return false;
}

bool D3D12Context::BeginFrame(D3D12FrameInfo& out) {
    (void)out;
    return false;
}

bool D3D12Context::EndFrame(const D3D12FrameInfo& frame) {
    (void)frame;
    return false;
}

Rhi::DeviceInfo D3D12Context::deviceInfo() const {
    return {};
}

Status D3D12Context::status() const {
    return m_impl ? m_impl->status : Status::Unsupported;
}

} // namespace Kit
