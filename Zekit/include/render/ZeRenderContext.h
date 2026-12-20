#pragma once
// Public render context facade.
//
// Creates and owns a backend context (OpenGL / Vulkan / D3D12) for a
// Kit::Window or for a caller-supplied native window handle triple. Drawing is
// left to the caller. This header is self-contained and includes no platform
// or third-party headers.

#include "ZeRenderConfig.h"
#include "ZeRenderBackend.h"   // Rhi::DeviceInfo

#include "ZeGLContext.h"
#include "ZeVKContext.h"
#include "ZeD3D12Context.h"

#include <cstdint>
#include <memory>

namespace Kit {

class Window;

// Context creation options shared by all backends.
struct ContextOptions {
    int      gpu         = -1;      // -1 = auto, otherwise Rhi::Gpu value
    bool     vsync       = true;    // Present-mode / swap-interval policy: true = vsync
                                    // (GL swap interval 1, Vulkan FIFO, DXGI SyncInterval 1);
                                    // false = uncapped (GL swap interval 0, Vulkan MAILBOX or
                                    // IMMEDIATE, DXGI SyncInterval 0). SetPresentMode /
                                    // SetSwapInterval express the same choice at runtime where
                                    // the backend supports it.
    bool     transparent = false;
    uint32_t width       = 0;       // physical pixels; required on Wayland native handles
    uint32_t height      = 0;
};

// Native window handle triple (four fields). All handles are borrowed:
// instance = Win32 HINSTANCE (nullable), display = X11 Display* / Wayland
// wl_display* / Win32 HINSTANCE, window = Win32 HWND / X11 XID, surface =
// Wayland wl_surface* (non-null selects the Wayland path).
struct RenderNativeWindow {
    void*     instance = nullptr;
    void*     display  = nullptr;
    uintptr_t window   = 0;
    void*     surface  = nullptr;
};

// Facade over the concrete backend contexts. Never throws; failures return
// nullptr and emit an English log line through ZEKIT_LOG*.
class RenderContext {
public:
    using NativeHandles = RenderNativeWindow;

    // Create a context for a Kit::Window. Auto / FollowWindow resolve to the
    // window's current renderer backend; Software / External are Unsupported.
    static std::unique_ptr<RenderContext> Create(Window& window,
                                                  RenderApi api = RenderApi::Auto,
                                                  const ContextOptions& options = ContextOptions{});

    // Create a context for a caller-owned native window. api must be explicit
    // (Auto / FollowWindow are rejected because there is no Kit::Window to
    // follow).
    static std::unique_ptr<RenderContext> Create(const NativeHandles& native,
                                                  RenderApi api,
                                                  const ContextOptions& options = ContextOptions{});

    ~RenderContext();
    RenderContext(const RenderContext&) = delete;
    RenderContext& operator=(const RenderContext&) = delete;

    // Idempotent; tears down the concrete context.
    void Release();

    // Resolved backend API (never Auto / FollowWindow).
    RenderApi kind() const;
    Status status() const;
    Rhi::DeviceInfo deviceInfo() const;

    // Convenience forwarding; returns false when not supported by the backend.
    bool Resize(uint32_t pxWidth, uint32_t pxHeight);
    bool MakeCurrent();
    bool SwapBuffers();

    GLContext* asGL();
    const GLContext* asGL() const;
    VulkanContext* asVulkan();
    const VulkanContext* asVulkan() const;
    D3D12Context* asD3D12();
    const D3D12Context* asD3D12() const;

private:
    RenderContext();
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace Kit
