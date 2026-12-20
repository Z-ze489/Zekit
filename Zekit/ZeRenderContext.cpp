#include "pch.h"

#include "include/Zekit.h"
#include "include/render/ZeRenderContext.h"
#include "include/ZeLog.h"

#include <cstdint>
#include <memory>

#if defined(_WIN32)
#  include <Windows.h>
#elif defined(__linux__) && !defined(__OHOS__)
#  include "ZeWindowX11.h"
#  if defined(ZEKIT_HAS_WAYLAND)
#    include "ZeWindowwayland.h"
#  endif
#endif

namespace Kit {
namespace {

RenderNativeWindow ExtractNativeHandles(Window& window) {
    RenderNativeWindow native{};
    void* handle = window.hwnd();
    if (!handle) return native;

#if defined(_WIN32)
    native.instance = reinterpret_cast<void*>(::GetModuleHandleW(nullptr));
    native.display = native.instance;   // Win32 HINSTANCE, per RenderNativeWindow
    native.window = reinterpret_cast<uintptr_t>(handle);
#elif defined(__linux__) && !defined(__OHOS__)
#  if defined(ZEKIT_HAS_WAYLAND)
    if (Plat::IsWaylandSurface(handle)) {
        native.display = Plat::WaylandDisplayHandle();
        native.surface = handle;
        return native;
    }
#  endif
    native.display = Plat::X11DisplayHandle();
    native.window = static_cast<uintptr_t>(Plat::X11WindowId(handle));
#else
    (void)handle;
#endif
    return native;
}

} // namespace

struct RenderContext::Impl {
    RenderApi kind = RenderApi::OpenGL;
    Status status = Status::Failed;
    std::unique_ptr<GLContext> gl;
    std::unique_ptr<VulkanContext> vk;
    std::unique_ptr<D3D12Context> d3d;
};

RenderContext::RenderContext() : m_impl(std::make_unique<Impl>()) {}
RenderContext::~RenderContext() { Release(); }

std::unique_ptr<RenderContext> RenderContext::Create(Window& window,
                                                      RenderApi api,
                                                      const ContextOptions& options) {
    if (window.IsClosed() || !window.hwnd()) {
        ZEKIT_LOGE("render", "RenderContext::Create failed: window is closed");
        return nullptr;
    }

    RenderApi resolved = api;
    if (api == RenderApi::Auto || api == RenderApi::FollowWindow) {
        const Rhi::Api windowApi = window.rendererApi();
        switch (windowApi) {
        case Rhi::Api::OpenGL:
            resolved = RenderApi::OpenGL;
            break;
#if defined(_WIN32) || defined(__linux__) || defined(__ANDROID__) || defined(__OHOS__)
        case Rhi::Api::Vulkan:
            resolved = RenderApi::Vulkan;
            break;
#endif
#if defined(_WIN32)
        case Rhi::Api::D3D12:
            resolved = RenderApi::D3D12;
            break;
#endif
        default:
            ZEKIT_LOGW("render",
                       "RenderContext::Create: window renderer '%s' cannot be followed",
                       Rhi::ApiName(windowApi));
            return nullptr;
        }
    }

    ContextOptions effective = options;
    if (effective.width == 0 || effective.height == 0) {
        int w = 0;
        int h = 0;
        window.GetClientSize(w, h);
        if (w <= 0 || h <= 0) {
            ZEKIT_LOGE("render", "RenderContext::Create failed: window has no client area");
            return nullptr;
        }
        if (effective.width == 0)  effective.width = static_cast<uint32_t>(w);
        if (effective.height == 0) effective.height = static_cast<uint32_t>(h);
    }

    const RenderNativeWindow native = ExtractNativeHandles(window);
    return Create(native, resolved, effective);
}

std::unique_ptr<RenderContext> RenderContext::Create(const NativeHandles& native,
                                                      RenderApi api,
                                                      const ContextOptions& options) {
    if (api == RenderApi::Auto || api == RenderApi::FollowWindow) {
        ZEKIT_LOGW("render",
                   "RenderContext::Create: Auto/FollowWindow requires a Kit::Window");
        return nullptr;
    }

    auto ctx = std::unique_ptr<RenderContext>(new RenderContext());
    ctx->m_impl->kind = api;

    switch (api) {
    case RenderApi::OpenGL: {
        auto gl = std::make_unique<GLContext>();
        GLOptions glOptions;
        glOptions.gpu = options.gpu;
        glOptions.vsync = options.vsync;
        glOptions.width = options.width;
        glOptions.height = options.height;
        const bool created = native.surface
            ? gl->CreateWayland(native.display, native.surface, glOptions)
            : gl->Create(native.display,
                         reinterpret_cast<void*>(native.window),
                         glOptions);
        if (!created || !gl->IsValid()) {
            ctx->m_impl->status = gl->status();
            return nullptr;
        }
        ctx->m_impl->gl = std::move(gl);
        ctx->m_impl->status = Status::Ok;
        return ctx;
    }
    case RenderApi::Vulkan: {
        auto vk = std::make_unique<VulkanContext>();
        VulkanContext::Options vkOptions;
        vkOptions.gpu = options.gpu;
        vkOptions.vsync = options.vsync;
        vkOptions.transparent = options.transparent;
        vkOptions.width = options.width;
        vkOptions.height = options.height;
        void* nativeWindow = native.surface
            ? native.surface
            : reinterpret_cast<void*>(native.window);
        if (!vk->Create(native.display, nativeWindow, vkOptions)) {
            ctx->m_impl->status = vk->status();
            return nullptr;
        }
        ctx->m_impl->vk = std::move(vk);
        ctx->m_impl->status = Status::Ok;
        return ctx;
    }
    case RenderApi::D3D12: {
        auto d3d = std::make_unique<D3D12Context>();
        D3D12Options d3dOptions;
        d3dOptions.gpu = options.gpu;
        d3dOptions.vsync = options.vsync;
        d3dOptions.transparent = options.transparent;
        if (!d3d->Create(native.instance,
                         reinterpret_cast<void*>(native.window),
                         d3dOptions)) {
            ctx->m_impl->status = d3d->status();
            return nullptr;
        }
        ctx->m_impl->d3d = std::move(d3d);
        ctx->m_impl->status = Status::Ok;
        return ctx;
    }
    default:
        break;
    }

    ctx->m_impl->status = Status::Unsupported;
    ZEKIT_LOGW("render", "RenderContext::Create: unsupported render API");
    return nullptr;
}

void RenderContext::Release() {
    if (!m_impl) return;
    if (m_impl->gl) {
        m_impl->gl->Release();
        m_impl->gl.reset();
    }
    if (m_impl->vk) {
        m_impl->vk->Release();
        m_impl->vk.reset();
    }
    if (m_impl->d3d) {
        m_impl->d3d->Release();
        m_impl->d3d.reset();
    }
}

RenderApi RenderContext::kind() const {
    return m_impl ? m_impl->kind : RenderApi::OpenGL;
}

Status RenderContext::status() const {
    if (!m_impl) return Status::Failed;
    if (m_impl->gl)  return m_impl->gl->status();
    if (m_impl->vk)  return m_impl->vk->status();
    if (m_impl->d3d) return m_impl->d3d->status();
    return m_impl->status;
}

Rhi::DeviceInfo RenderContext::deviceInfo() const {
    if (!m_impl) return {};
    if (m_impl->gl)  return m_impl->gl->deviceInfo();
    if (m_impl->vk)  return m_impl->vk->deviceInfo();
    if (m_impl->d3d) return m_impl->d3d->deviceInfo();
    return {};
}

bool RenderContext::Resize(uint32_t pxWidth, uint32_t pxHeight) {
    if (!m_impl) return false;
    if (m_impl->gl) return m_impl->gl->Resize(pxWidth, pxHeight);
    if (m_impl->vk) {
        m_impl->vk->Resize(pxWidth, pxHeight);
        return m_impl->vk->status() == Status::Ok;
    }
    if (m_impl->d3d) return m_impl->d3d->Resize(pxWidth, pxHeight);
    return false;
}

bool RenderContext::MakeCurrent() {
    if (!m_impl || !m_impl->gl) return false;
    m_impl->gl->MakeCurrent();
    return m_impl->gl->IsValid();
}

bool RenderContext::SwapBuffers() {
    if (!m_impl || !m_impl->gl) return false;
    return m_impl->gl->SwapBuffers();
}

GLContext* RenderContext::asGL() {
    return m_impl ? m_impl->gl.get() : nullptr;
}

const GLContext* RenderContext::asGL() const {
    return m_impl ? m_impl->gl.get() : nullptr;
}

VulkanContext* RenderContext::asVulkan() {
    return m_impl ? m_impl->vk.get() : nullptr;
}

const VulkanContext* RenderContext::asVulkan() const {
    return m_impl ? m_impl->vk.get() : nullptr;
}

D3D12Context* RenderContext::asD3D12() {
    return m_impl ? m_impl->d3d.get() : nullptr;
}

const D3D12Context* RenderContext::asD3D12() const {
    return m_impl ? m_impl->d3d.get() : nullptr;
}

} // namespace Kit
