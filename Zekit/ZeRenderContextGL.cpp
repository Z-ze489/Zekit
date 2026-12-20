#include "pch.h"

#include "include/render/ZeGLContext.h"
#include "include/ZeLog.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <type_traits>

#if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
#  include <dlfcn.h>
#endif

#if defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL
#  if defined(_WIN32)
#    include <Windows.h>
#    include "ZeGLContext.h"          // internal WGL context
#  elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
#    include "ZeEglContext.h"         // internal EGL context
#    include "ZeWindowX11.h"          // Plat::X11DisplayHandle
#    if defined(ZEKIT_HAS_WAYLAND)
#      include "ZeWindowwayland.h"    // Plat::IsWaylandSurface
#    endif
#  endif
#endif

#if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__) && \
    defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL
#  include <X11/Xlib.h>
#  include <X11/Xutil.h>
#  undef None
#  undef Status
#  undef Bool
#  undef Success
#  undef True
#  undef False
#  undef Complex
#  undef Convex
#endif

namespace Kit {
namespace {

// Converting between generic function pointers and void* / platform proc
// handles without triggering compiler-specific cast warnings.
template <typename Fn>
Fn CastProc(GLProc p) {
    static_assert(sizeof(Fn) == sizeof(p), "function pointer size mismatch");
    Fn fn = nullptr;
    std::memcpy(&fn, &p, sizeof(fn));
    return fn;
}

template <typename Fn>
GLProc ToGLProc(Fn fn) {
    static_assert(sizeof(Fn) == sizeof(GLProc), "function pointer size mismatch");
    GLProc p = nullptr;
    std::memcpy(&p, &fn, sizeof(p));
    return p;
}

#if defined(_WIN32)
GLProc WindowsResolve(const char* name) {
    if (!name) return nullptr;
    PROC p = ::wglGetProcAddress(name);
    // wglGetProcAddress returns NULL or small sentinel values for core
    // functions exported directly by opengl32.dll.
    const uintptr_t v = reinterpret_cast<uintptr_t>(p);
    if (v == 0 || v == 1 || v == 2 || v == 3 || v == static_cast<uintptr_t>(-1)) {
        static HMODULE gl = ::GetModuleHandleW(L"opengl32.dll");
        if (!gl) gl = ::LoadLibraryW(L"opengl32.dll");
        p = gl ? ::GetProcAddress(gl, name) : nullptr;
    }
    return ToGLProc(p);
}
#elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
void* g_eglHandle = nullptr;
void* g_glHandle = nullptr;

using EglGetProcAddressFn = void* (*)(const char*);

EglGetProcAddressFn EglGetProc() {
    if (!g_eglHandle) g_eglHandle = ::dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!g_eglHandle) return nullptr;
    return reinterpret_cast<EglGetProcAddressFn>(::dlsym(g_eglHandle, "eglGetProcAddress"));
}

GLProc LinuxResolve(const char* name) {
    if (!name) return nullptr;
    if (auto getProc = EglGetProc(); getProc) {
        if (void* p = getProc(name)) return ToGLProc(p);
    }
    if (void* p = ::dlsym(RTLD_DEFAULT, name)) return ToGLProc(p);
    if (!g_glHandle) g_glHandle = ::dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
    if (g_glHandle) {
        if (void* p = ::dlsym(g_glHandle, name)) return ToGLProc(p);
    }
    return nullptr;
}
#else
GLProc NullResolve(const char*) { return nullptr; }
#endif

GLProc BuiltinResolve(const char* name) {
#if defined(_WIN32)
    return WindowsResolve(name);
#elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
    return LinuxResolve(name);
#else
    (void)name;
    return NullResolve(name);
#endif
}

Rhi::Gpu MapGpu(int gpu) {
    switch (gpu) {
    case -1: return Rhi::Gpu::Auto;
    case 0:  return Rhi::Gpu::Auto;
    case 1:  return Rhi::Gpu::Discrete;
    case 2:  return Rhi::Gpu::Integrated;
    default: return Rhi::Gpu::Auto;
    }
}

#if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__) && \
    defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL
// Mirrors the internal EGL backend: only 32-bit ARGB visuals need an explicit
// EGLConfig visual match; ordinary windows use the default config.
unsigned long QueryX11VisualId(void* display, unsigned long xid) {
    Display* dpy = static_cast<Display*>(display);
    if (!dpy || xid == 0) return 0;
    XWindowAttributes wa{};
    if (!XGetWindowAttributes(dpy, static_cast<::Window>(xid), &wa) || !wa.visual)
        return 0;
    if (wa.depth != 32) return 0;
    XVisualInfo tmpl{};
    tmpl.visualid = XVisualIDFromVisual(wa.visual);
    int n = 0;
    XVisualInfo* vi = XGetVisualInfo(dpy, VisualIDMask, &tmpl, &n);
    unsigned long id = (vi && n > 0) ? static_cast<unsigned long>(vi[0].visualid) : 0;
    if (vi) XFree(vi);
    return id;
}
#endif

} // namespace

// =====================================================================
// Kit::RenderGL::Functions
// =====================================================================

bool RenderGL::Functions::Load(GLProc (*getProc)(const char* name), const char** missing) {
    if (missing) *missing = nullptr;
    bool ok = true;

    auto resolve = [&](const char* name) -> GLProc {
        if (getProc) return getProc(name);
        return BuiltinResolve(name);
    };

    auto fill = [&](auto& slot, const char* name) {
        using Fn = std::remove_reference_t<decltype(slot)>;
        const GLProc p = resolve(name);
        if (p) {
            slot = CastProc<Fn>(p);
        } else {
            slot = nullptr;
            ok = false;
            if (missing && !*missing) *missing = name;
        }
    };

    fill(GetString,      "glGetString");
    fill(GetIntegerv,    "glGetIntegerv");
    fill(GetError,       "glGetError");
    fill(Clear,          "glClear");
    fill(ClearColor,     "glClearColor");
    fill(Viewport,       "glViewport");
    fill(Enable,         "glEnable");
    fill(Disable,        "glDisable");
    fill(DrawArrays,     "glDrawArrays");
    fill(ReadPixels,     "glReadPixels");
    fill(PixelStorei,    "glPixelStorei");
    fill(Finish,         "glFinish");
    fill(Flush,          "glFlush");
    fill(GetStringi,     "glGetStringi");

    return ok;
}

const char* RenderGL::Functions::Vendor() const {
    if (!GetString) return nullptr;
    return reinterpret_cast<const char*>(GetString(kVendor));
}

const char* RenderGL::Functions::Renderer() const {
    if (!GetString) return nullptr;
    return reinterpret_cast<const char*>(GetString(kRenderer));
}

const char* RenderGL::Functions::VersionString() const {
    if (!GetString) return nullptr;
    return reinterpret_cast<const char*>(GetString(kVersion));
}

int RenderGL::Functions::MajorVersion() const {
    const char* v = VersionString();
    if (!v) return 0;
    int major = 0;
    while (*v >= '0' && *v <= '9') {
        major = major * 10 + (*v - '0');
        ++v;
    }
    return major;
}

int RenderGL::Functions::MinorVersion() const {
    const char* v = VersionString();
    if (!v) return 0;
    while (*v >= '0' && *v <= '9') ++v;
    if (*v != '.') return 0;
    ++v;
    int minor = 0;
    while (*v >= '0' && *v <= '9') {
        minor = minor * 10 + (*v - '0');
        ++v;
    }
    return minor;
}

bool RenderGL::Functions::HasExtension(const char* name) const {
    if (!name || !*name) return false;
    if (GetIntegerv && GetStringi) {
        int count = 0;
        GetIntegerv(static_cast<unsigned>(kNumExtensions), &count);
        if (count > 0) {
            for (int i = 0; i < count; ++i) {
                const char* ext = reinterpret_cast<const char*>(
                    GetStringi(static_cast<unsigned>(kExtensions),
                               static_cast<unsigned>(i)));
                if (ext && std::strcmp(ext, name) == 0) return true;
            }
            return false;
        }
    }
    if (!GetString) return false;
    const char* exts = reinterpret_cast<const char*>(GetString(kExtensions));
    if (!exts) return false;
    const std::size_t n = std::strlen(name);
    const char* p = exts;
    while (*p) {
        while (*p == ' ') ++p;
        const char* start = p;
        while (*p && *p != ' ') ++p;
        if (static_cast<std::size_t>(p - start) == n &&
            std::strncmp(start, name, n) == 0) {
            return true;
        }
    }
    return false;
}

// =====================================================================
// Kit::GLContext
// =====================================================================

struct GLContext::Impl {
#if defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL
#  if defined(_WIN32)
    GL::GLContext wgl;
#  elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
    GL::EglContext egl;
    bool wayland = false;
#  endif
    RenderGL::Functions funcs{};
    Rhi::DeviceInfo info{};
    uint32_t width = 0;
    uint32_t height = 0;
    void* nativeDisplay = nullptr;
    void* nativeWindow = nullptr;
#endif
    Status status = kSupported ? Status::Failed : Status::Unsupported;
};

GLContext::GLContext() : m_impl(std::make_unique<Impl>()) {}
GLContext::~GLContext() { Release(); }
GLContext::GLContext(GLContext&&) noexcept = default;
GLContext& GLContext::operator=(GLContext&&) noexcept = default;

bool GLContext::Create(void* nativeDisplay, void* nativeWindow, const GLOptions& options) {
#if !(defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL)
    (void)nativeDisplay;
    (void)nativeWindow;
    (void)options;
    if (!m_impl) m_impl = std::make_unique<Impl>();
    ZEKIT_LOGW("render", "OpenGL context is not supported on this platform");
    m_impl->status = Status::Unsupported;
    return false;
#elif defined(_WIN32)
    if (!m_impl) m_impl = std::make_unique<Impl>();
    if (IsValid()) return true;
    m_impl->status = Status::Failed;
    if (!nativeWindow) {
        ZEKIT_LOGE("render", "GLContext::Create failed: native window is null");
        return false;
    }
    HWND hwnd = reinterpret_cast<HWND>(nativeWindow);
    if (!m_impl->wgl.Create(hwnd, options.major, options.minor, options.coreProfile)) {
        ZEKIT_LOGE("render", "GLContext::Create failed: WGL context creation failed");
        return false;
    }
    m_impl->wgl.MakeCurrent();
    m_impl->wgl.SetSwapInterval(options.vsync ? 1 : 0);
    if (!m_impl->funcs.Load()) {
        ZEKIT_LOGW("render", "GLContext: some OpenGL entry points are unavailable");
    }
    Rhi::DeviceInfo info{};
    const GL::RendererInfo ri = m_impl->wgl.GetRendererInfo();
    std::snprintf(info.name, sizeof(info.name), "%s",
                  ri.renderer && *ri.renderer ? ri.renderer : "(unknown renderer)");
    std::snprintf(info.driver, sizeof(info.driver), "%s",
                  ri.version && *ri.version ? ri.version : "(unknown version)");
    std::snprintf(info.api, sizeof(info.api), "OpenGL");
    info.isDiscrete = ri.isDiscrete;
    info.valid = true;
    m_impl->info = info;
    m_impl->nativeDisplay = nativeDisplay;
    m_impl->nativeWindow = nativeWindow;
    m_impl->width = options.width;
    m_impl->height = options.height;
    m_impl->status = Status::Ok;
    return true;
#elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
    if (!m_impl) m_impl = std::make_unique<Impl>();
    if (IsValid()) return true;
    m_impl->status = Status::Failed;
    if (!nativeWindow) {
        ZEKIT_LOGE("render", "GLContext::Create failed: native window is null");
        return false;
    }
#  if defined(ZEKIT_HAS_WAYLAND)
    if (Plat::IsWaylandSurface(nativeWindow)) {
        return CreateWayland(nativeDisplay, nativeWindow, options);
    }
#  endif
    void* dpy = nativeDisplay ? nativeDisplay : Plat::X11DisplayHandle();
    if (!dpy) {
        ZEKIT_LOGE("render", "GLContext::Create failed: no X11 display connection");
        return false;
    }
    const unsigned long xid = static_cast<unsigned long>(
        reinterpret_cast<uintptr_t>(nativeWindow));
    if (xid == 0) {
        ZEKIT_LOGE("render", "GLContext::Create failed: X11 window id is zero");
        return false;
    }
    const unsigned long visual = QueryX11VisualId(dpy, xid);
    if (!m_impl->egl.Create(dpy, xid, options.major, options.minor,
                            options.coreProfile, MapGpu(options.gpu), visual)) {
        ZEKIT_LOGE("render", "GLContext::Create failed: EGL context creation failed");
        return false;
    }
    m_impl->egl.SetSwapInterval(options.vsync ? 1 : 0);
    if (!m_impl->funcs.Load()) {
        ZEKIT_LOGW("render", "GLContext: some OpenGL entry points are unavailable");
    }
    m_impl->info = m_impl->egl.deviceInfo();
    m_impl->nativeDisplay = dpy;
    m_impl->nativeWindow = nativeWindow;
    m_impl->wayland = false;
    m_impl->width = options.width;
    m_impl->height = options.height;
    m_impl->status = Status::Ok;
    return true;
#else
    (void)nativeDisplay;
    (void)nativeWindow;
    (void)options;
    if (!m_impl) m_impl = std::make_unique<Impl>();
    ZEKIT_LOGW("render", "OpenGL context is not supported on this platform");
    m_impl->status = Status::Unsupported;
    return false;
#endif
}

bool GLContext::CreateWayland(void* nativeDisplay, void* nativeSurface,
                              const GLOptions& options) {
#if defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL && defined(__linux__) && \
    !defined(__ANDROID__) && !defined(__OHOS__) && defined(ZEKIT_HAS_WAYLAND)
    if (!m_impl) m_impl = std::make_unique<Impl>();
    if (IsValid()) return true;
    m_impl->status = Status::Failed;
    if (!nativeDisplay || !nativeSurface) {
        ZEKIT_LOGE("render", "GLContext::CreateWayland failed: missing wl_display or wl_surface");
        return false;
    }
    if (options.width == 0 || options.height == 0) {
        ZEKIT_LOGE("render",
                   "GLContext::CreateWayland failed: initial width/height is required on Wayland");
        return false;
    }
    if (!m_impl->egl.CreateWayland(nativeDisplay, nativeSurface,
                                   static_cast<int>(options.width),
                                   static_cast<int>(options.height),
                                   options.major, options.minor,
                                   options.coreProfile, MapGpu(options.gpu))) {
        ZEKIT_LOGE("render", "GLContext::CreateWayland failed: EGL context creation failed");
        return false;
    }
    m_impl->egl.SetSwapInterval(options.vsync ? 1 : 0);
    if (!m_impl->funcs.Load()) {
        ZEKIT_LOGW("render", "GLContext: some OpenGL entry points are unavailable");
    }
    m_impl->info = m_impl->egl.deviceInfo();
    m_impl->nativeDisplay = nativeDisplay;
    m_impl->nativeWindow = nativeSurface;
    m_impl->wayland = true;
    m_impl->width = options.width;
    m_impl->height = options.height;
    m_impl->status = Status::Ok;
    return true;
#else
    (void)nativeDisplay;
    (void)nativeSurface;
    (void)options;
    if (!m_impl) m_impl = std::make_unique<Impl>();
    ZEKIT_LOGW("render", "Wayland OpenGL context is not supported on this platform");
    m_impl->status = Status::Unsupported;
    return false;
#endif
}

void GLContext::MakeCurrent() {
    if (!m_impl) return;
#if defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL
#  if defined(_WIN32)
    if (m_impl->wgl.IsValid()) m_impl->wgl.MakeCurrent();
#  elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
    if (m_impl->egl.IsValid()) m_impl->egl.MakeCurrent();
#  endif
#endif
}

void GLContext::DoneCurrent() {
    if (!m_impl) return;
#if defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL
#  if defined(_WIN32)
    if (m_impl->wgl.IsValid()) m_impl->wgl.DoneCurrent();
#  elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
    if (m_impl->egl.IsValid()) m_impl->egl.DoneCurrent();
#  endif
#endif
}

bool GLContext::SwapBuffers() {
    if (!m_impl) return false;
#if defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL
#  if defined(_WIN32)
    return m_impl->wgl.SwapBuffersChecked();
#  elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
    return m_impl->egl.SwapBuffersChecked();
#  endif
#endif
    return false;
}

bool GLContext::Resize(uint32_t pxWidth, uint32_t pxHeight) {
    if (!m_impl || !IsValid() || pxWidth == 0 || pxHeight == 0) return false;
#if defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL && defined(__linux__) && \
    !defined(__ANDROID__) && !defined(__OHOS__)
#  if defined(ZEKIT_HAS_WAYLAND)
    if (m_impl->wayland) {
        m_impl->egl.ResizeWayland(static_cast<int>(pxWidth), static_cast<int>(pxHeight));
    }
#  endif
#endif
    m_impl->width = pxWidth;
    m_impl->height = pxHeight;
    return true;
}

void GLContext::Release() {
    if (!m_impl) return;
#if defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL
#  if defined(_WIN32)
    m_impl->wgl.Release();
#  elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
    m_impl->egl.Release();
    m_impl->wayland = false;
#  endif
    m_impl->funcs = RenderGL::Functions{};
    m_impl->info = Rhi::DeviceInfo{};
    m_impl->nativeDisplay = nullptr;
    m_impl->nativeWindow = nullptr;
    m_impl->width = 0;
    m_impl->height = 0;
#endif
}

bool GLContext::IsValid() const {
    if (!m_impl) return false;
#if defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL
#  if defined(_WIN32)
    return m_impl->wgl.IsValid();
#  elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
    return m_impl->egl.IsValid();
#  endif
#endif
    return false;
}

Status GLContext::status() const {
    return m_impl ? m_impl->status : Status::Failed;
}

const RenderGL::Functions& GLContext::gl() const {
    static const RenderGL::Functions kEmpty{};
    if (!m_impl) return kEmpty;
    return m_impl->funcs;
}

void* GLContext::nativeHandle(GLNative kind) const {
    if (!m_impl) return nullptr;
#if defined(ZEKIT_RENDER_GL) && ZEKIT_RENDER_GL
#  if defined(_WIN32)
    switch (kind) {
    case GLNative::Display:       return m_impl->nativeDisplay;
    case GLNative::Window:        return m_impl->wgl.GetHWND();
    case GLNative::DeviceContext: return m_impl->wgl.GetHDC();
    case GLNative::RenderContext: return m_impl->wgl.GetHGLRC();
    }
    return nullptr;
#  elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
    switch (kind) {
    case GLNative::Display:       return m_impl->egl.nativeDisplayHandle();
    case GLNative::Window:        return m_impl->egl.nativeSurfaceHandle();
    case GLNative::DeviceContext: return m_impl->egl.nativeConfigHandle();
    case GLNative::RenderContext: return m_impl->egl.nativeContextHandle();
    }
    return nullptr;
#  endif
#endif
    (void)kind;
    return nullptr;
}

Rhi::DeviceInfo GLContext::deviceInfo() const {
    if (!m_impl) return {};
    return m_impl->info;
}

} // namespace Kit
