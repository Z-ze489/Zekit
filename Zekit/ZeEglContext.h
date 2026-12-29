#pragma once
/// @brief OpenGL context for Linux (EGL + X11 window surface).
/// Lifetime: Create() -> MakeCurrent()/SwapBuffers() each frame -> Release();
/// Release() is idempotent and the destructor also calls it once.
/// All members are void* so Xlib macros and <EGL/egl.h> never leak into includers.

#include <cstdint>

#include "include/ZeRenderBackend.h"   // Rhi::Gpu / Rhi::DeviceInfo

namespace GL {

    class EglContext {
    public:
        EglContext() = default;
        ~EglContext();

        EglContext(const EglContext&) = delete;
        EglContext& operator=(const EglContext&) = delete;

        /// @brief Creates the context and attaches it to an X11 window
        /// @param x11Display not owned; caller guarantees a longer lifetime
        /// @param nativeVisualId must match the window's visual or eglCreateWindowSurface returns EGL_BAD_MATCH
        /// @return false = cannot be created (half-built resources already cleaned up, safe to retry)
        bool Create(void* x11Display, unsigned long long xid,
                    int major = 4, int minor = 6, bool coreProfile = true,
                    Rhi::Gpu gpu = Rhi::Gpu::Auto,
                    unsigned long nativeVisualId = 0);

        /// @brief Creates an offscreen context without a native window (surfaceless, falling back to a 1x1 pbuffer)
        /// @param x11Display optional X11 display used as a pbuffer fallback; may be null
        /// @return false = cannot be created (half-built resources already cleaned up, safe to retry)
        bool CreateOffscreen(void* x11Display,
                             int major = 4, int minor = 6, bool coreProfile = true,
                             Rhi::Gpu gpu = Rhi::Gpu::Auto);

#if defined(ZEKIT_HAS_WAYLAND)
        /// @brief [Wayland] Creates a desktop GL context bound to a wl_surface
        /// @param waylandDisplay `wl_display*` obtained from `Plat::WaylandDisplayHandle()`
        /// @param waylandSurface `wl_surface*` obtained from `IWindow::NativeHandle()`
        /// @param width,height initial surface size in pixels
        /// @note Uses `wl_egl_window` + `EGL_PLATFORM_WAYLAND_EXT`; unlike the X11
        ///       path there is no native visual id to match (the compositor owns
        ///       the pixel format), so config selection is by attributes only.
        bool CreateWayland(void* waylandDisplay, void* waylandSurface,
                           int width, int height,
                           int major = 4, int minor = 6, bool coreProfile = true,
                           Rhi::Gpu gpu = Rhi::Gpu::Auto);

        /// @brief [Wayland] Resizes the wl_egl_window backing the surface
        void ResizeWayland(int width, int height);
#endif

        /// @brief Creates a child-window context on the same EGLDisplay/EGLConfig as `share` and shares device resources with it.
        /// @param x11Display must be the same connection as `share`; @param share must be an already-created parent context.
        /// @return false = shared creation failed; caller should fall back to an independent context.
        /// Does not own the display: Destroy() never calls eglTerminate, which would invalidate the parent and sibling windows.
        bool CreateShared(void* x11Display, unsigned long long xid,
                          const EglContext& share,
                          int major = 4, int minor = 6, bool coreProfile = true);

#if defined(__ANDROID__)
        /// @brief [Android] Creates a GLES 3 context and attaches it to an ANativeWindow
        /// @param nativeWindow `ANativeWindow*` from the Plat layer (`android_app::window`)
        /// @param gpu placeholder only; Android's EGL has no device enumeration, the system decides
        /// @return false = cannot be created (half-built resources are already cleaned up)
        bool CreateAndroid(void* nativeWindow, Rhi::Gpu gpu = Rhi::Gpu::Auto);
#endif

#if defined(__OHOS__)
        /// @brief [HarmonyOS] Creates a GLES 3 context and attaches it to `OHNativeWindow`
        /// @param nativeWindow `OHNativeWindow*` from the XComponent's `OnSurfaceCreated` callback
        /// @return false = cannot be created (half-built resources are already cleaned up)
        bool CreateOHOS(void* nativeWindow, Rhi::Gpu gpu = Rhi::Gpu::Auto);
#endif

        /// @brief Makes this context current (on the current thread)
        void MakeCurrent();

        /// @brief Unbinds (call before switching backends / destroying; GL's window claim must be released first)
        void DoneCurrent();

        /// @brief Swaps the front and back buffers (on EGL this is `eglSwapBuffers`)
        void SwapBuffers();

        /// @brief Same as SwapBuffers(), reporting whether eglSwapBuffers succeeded.
        bool SwapBuffersChecked();

        /// @brief Narrow accessors exposing native handles to the public wrapper.
        void* nativeDisplayHandle() const { return m_dpy; }
        void* nativeSurfaceHandle() const { return m_surf; }
        void* nativeConfigHandle()  const { return m_config; }
        void* nativeContextHandle() const { return m_ctx; }

        /// @brief Sets the swap interval: 0 = do not wait for vertical blank, 1 = wait (default)
        /// @note Idempotent: if the value equals the last one, it is not sent again.
        void SetSwapInterval(int interval);

        /// @brief The currently issued swap interval (default 1)
        int swapInterval() const { return m_swapInterval; }

        /// @brief Releases all resources and returns the window to the window system. Idempotent.
        void Release() { Destroy(); }

        /// @brief Whether the context and its surface (or offscreen mode) are both ready
        bool IsValid() const { return m_ctx != nullptr && (m_surf != nullptr || m_offscreen); }

        /// @brief Which render device it actually landed on (valid after successful creation)
        /// @return `valid = false` means the context is not built yet
        Rhi::DeviceInfo deviceInfo() const { return m_deviceInfo; }

    private:
        void Destroy();

#if defined(__ANDROID__) || defined(__OHOS__)
        /// @brief Shared GLES3 window-context creation flow for mobile (Android / HarmonyOS)
        /// @param setBuffersGeometry must be false on HarmonyOS, where ANativeWindow_setBuffersGeometry does not exist
        /// @param platformTag prefix in error logs ("CreateAndroid" / "CreateOHOS")
        bool CreateGlesOnNativeWindow(void* nativeWindow, const char* platformTag,
                                      bool setBuffersGeometry);
#endif

        // Handles are stored as void* so platform types stay out of this header.
        // Real types, visible only in the .cpp: m_dpy EGLDisplay, m_ctx EGLContext, m_surf EGLSurface, m_config EGLConfig.
        void* m_dpy    = nullptr;
        void* m_ctx    = nullptr;
        void* m_surf   = nullptr;
        void* m_config = nullptr;
#if defined(ZEKIT_HAS_WAYLAND)
        void* m_wlWindow = nullptr;   /// < wl_egl_window* (owned; destroyed with the context)
#endif

        /// Actual device description (filled after successful Create; `glGetString` is the final truth)
        Rhi::DeviceInfo m_deviceInfo{};

        int m_swapInterval = 1;   /// < the issued swap interval (EGL default is 1)

        bool m_offscreen = false;   /// < true when the context renders without a window surface

        /// @brief Whether this object owns the display (decides whether `Destroy` calls `eglTerminate`)
        /// `Create`/`CreateAndroid`/`CreateOHOS` set true; `CreateShared` reuses the parent display and sets false.
        /// `eglTerminate` is process-level, so terminating a shared display blacks out the parent window.
        bool m_ownsDisplay = true;
    };

} // namespace GL
