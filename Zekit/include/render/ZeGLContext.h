#pragma once
// Public OpenGL context (WGL on Windows, EGL on Linux X11 / Wayland).
// This header is self-contained: it includes no platform or third-party
// headers, and native handles are exposed as void*.

#include "ZeRenderConfig.h"
#include "ZeRenderBackend.h"   // Rhi::DeviceInfo

#include <cstdint>
#include <memory>

namespace Kit {

// OpenGL context creation options.
struct GLOptions {
    int      major       = 4;
    int      minor       = 6;
    bool     coreProfile = true;
    int      gpu         = -1;     // -1 = auto, otherwise Rhi::Gpu value
    bool     vsync       = true;   // swap interval semantics: true = 1 (wait for vblank),
                                   // false = 0 (uncapped, present immediately). Same meaning as
                                   // SetSwapInterval(1)/(0); on software drivers vsync is best-effort.
    uint32_t width       = 0;      // physical pixels; required on Wayland
    uint32_t height      = 0;      // physical pixels; required on Wayland
};

// Native handle kinds returned by GLContext::nativeHandle().
enum class GLNative {
    Display,        // EGLDisplay (Linux) / HINSTANCE (Windows)
    Window,         // EGLSurface (Linux) / HWND (Windows)
    DeviceContext,  // EGLConfig (Linux) / HDC (Windows)
    RenderContext,  // EGLContext (Linux) / HGLRC (Windows)
};

// Generic GL entry-point type used by Functions::Load().
using GLProc = void (*)();

namespace RenderGL {

// Minimal public GL constants (values match the OpenGL specification).
inline constexpr unsigned kColorBufferBit = 0x00004000u;
inline constexpr unsigned kDepthBufferBit = 0x00000100u;
inline constexpr unsigned kRgba           = 0x1908u;
inline constexpr unsigned kUnsignedByte   = 0x1401u;
inline constexpr unsigned kVendor         = 0x1F00u;
inline constexpr unsigned kRenderer       = 0x1F01u;
inline constexpr unsigned kVersion        = 0x1F02u;
inline constexpr unsigned kExtensions     = 0x1F03u;
inline constexpr unsigned kNumExtensions  = 0x821Du;
inline constexpr unsigned kPackAlignment  = 0x0D05u;

// Append-only table of GL entry points loaded by the library. Missing entries
// stay null. Consumers never include glad or GL headers to use this table.
struct Functions {
    const unsigned char* (*GetString)(unsigned name) = nullptr;
    void (*GetIntegerv)(unsigned pname, int* data) = nullptr;
    unsigned (*GetError)() = nullptr;
    void (*Clear)(unsigned mask) = nullptr;
    void (*ClearColor)(float r, float g, float b, float a) = nullptr;
    void (*Viewport)(int x, int y, int w, int h) = nullptr;
    void (*Enable)(unsigned cap) = nullptr;
    void (*Disable)(unsigned cap) = nullptr;
    void (*DrawArrays)(unsigned mode, int first, int count) = nullptr;
    void (*ReadPixels)(int x, int y, int w, int h, unsigned format,
                       unsigned type, void* data) = nullptr;
    void (*PixelStorei)(unsigned pname, int param) = nullptr;
    void (*Finish)() = nullptr;
    void (*Flush)() = nullptr;
    const unsigned char* (*GetStringi)(unsigned name, unsigned index) = nullptr;

    // Loads the table. getProc == nullptr uses the built-in resolver
    // (wgl/eglGetProcAddress plus a libGL fallback). Returns true when every
    // entry was resolved; missing entries stay null and *missing (if given)
    // receives the name of the first unresolved entry.
    bool Load(GLProc (*getProc)(const char* name) = nullptr,
              const char** missing = nullptr);

    // Version and extension queries built on the loaded table.
    const char* Vendor() const;
    const char* Renderer() const;
    const char* VersionString() const;
    int MajorVersion() const;
    int MinorVersion() const;
    bool HasExtension(const char* name) const;
};

} // namespace RenderGL

// Public OpenGL context. Thin wrapper over the internal WGL / EGL context.
class GLContext {
public:
    static constexpr bool kSupported = (ZEKIT_RENDER_GL != 0);

    GLContext();
    ~GLContext();
    GLContext(const GLContext&) = delete;
    GLContext& operator=(const GLContext&) = delete;
    GLContext(GLContext&&) noexcept;
    GLContext& operator=(GLContext&&) noexcept;

    // X11: nativeDisplay = Display*, nativeWindow = (void*)(uintptr_t)XID.
    // Wayland: nativeDisplay = wl_display*, nativeWindow = wl_surface*.
    // Windows: nativeDisplay = HINSTANCE (optional), nativeWindow = HWND.
    bool Create(void* nativeDisplay, void* nativeWindow, const GLOptions& options = GLOptions{});

    // Explicit Wayland entry point for callers supplying their own wl_surface.
    bool CreateWayland(void* nativeDisplay, void* nativeSurface,
                       const GLOptions& options = GLOptions{});

    void MakeCurrent();
    void DoneCurrent();
    bool SwapBuffers();
    bool Resize(uint32_t pxWidth, uint32_t pxHeight);
    void Release();
    bool IsValid() const;
    Status status() const;

    // Loaded GL entry points (valid after a successful Create).
    const RenderGL::Functions& gl() const;

    // Native handles: EGLDisplay/EGLSurface/EGLConfig/EGLContext on Linux,
    // HINSTANCE/HWND/HDC/HGLRC on Windows. Returns nullptr for unavailable kinds.
    void* nativeHandle(GLNative kind) const;

    Rhi::DeviceInfo deviceInfo() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace Kit
