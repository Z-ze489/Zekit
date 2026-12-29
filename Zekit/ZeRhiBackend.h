#pragma once
/// @file ZeRhiBackend.h
/// @brief Library-internal render backend interface (Rhi::IBackend and factory); includes the public Rhi::Api header.
/// Platform graphics API headers live only in per-platform .cpp files; this header must stay free of them.

#include "include/ZeRenderBackend.h"   // Rhi::Api / IsApiSupported / ApiName (public part)
                                       // * The path on this line is **deliberately** written with the include/ prefix:
                                       //   it must get the public version. Writing "ZeRenderBackend.h"
                                       //   would also work now (there is no same-named file in the root dir anymore), but the full path
                                       //   makes "which copy I want" visible from the code, not dependent on resolution rules.

namespace Kit { class FrameCollector; }

namespace Rhi {

    // @brief An abstraction of a render backend.
    // Lifecycle order: CreateBackend(api) -> Init(hwnd, w, h) -> DrawFrame(fc, w, h, r, g, b) each frame -> Shutdown().
    // Init, Shutdown and DrawFrame must be idempotent and repeatable;
    // Shutdown is called on both exec() and ~Window() paths.
    class IBackend {
    public:
        virtual ~IBackend() = default;

        IBackend(const IBackend&) = delete;
        IBackend& operator=(const IBackend&) = delete;

        // Queries

        /// @brief The API actually used by this backend
        virtual Api api() const = 0;

        /// @brief Whether initialization is complete and frames can be drawn safely
        virtual bool IsReady() const = 0;

        /// @brief Whether this backend is currently using a per-pixel transparent composition swap chain
        /// @return true only if the swap chain actually carries alpha and is bound to the compositor;
        /// reporting true without alpha makes the window disappear once the redirection surface is dropped.
        /// @note Default false; this is a runtime fact, not a capability declaration.
        virtual bool IsPerPixelTransparent() const { return false; }

        // Device policy and observation (optional overrides).

        /// @brief Sets which GPU to render with
        /// @param gpu Must be called before Init(); device selection happens inside Init.
        /// @note Default implementation is a no-op; backends need not override it.
        virtual void SetGpu(Gpu /*gpu*/) {}

        /// @brief The render device actually used by this backend; valid only after a successful Init.
        /// @return Defaults to valid = false (query unsupported); the caller shows "unknown" instead of inventing a name.
        virtual DeviceInfo deviceInfo() const { return {}; }

        // Shared-context derivation for multiple native desktop windows; optional override.

        /// @brief Whether this backend can derive a context that shares device resources.
        /// @return Default false;
        /// must honestly report false if sharing is unsupported, since callers rely on it to avoid duplicate resource sets.
        /// @note Deriving a backend that does not actually share resources causes all-white text and invalid texture handles in child windows.
        virtual bool CanShareContext() const { return false; }

        /// @brief Derives a new backend sharing resources with this backend, initialized to nativeHandle.
        /// @param clearAlpha Must be set before swap chain creation; alpha mode cannot change afterwards.
        /// @return Already Init'ed (caller must DestroyBackend);
        /// nullptr means sharing unsupported or failed, caller degrades to independent context.
        virtual IBackend* CreateShared(void* /*nativeHandle*/, int /*width*/, int /*height*/,
                                       float /*clearAlpha*/ = 1.0f) {
            return nullptr;
        }

        // Lifecycle

        /// @brief Creates the context, swap chain and render pipeline
        /// @param nativeHandle Native window handle (HWND on Windows; platform-specific types elsewhere)
        /// @param width Client area width in pixels (GL uses it to set the viewport; Vk/D3D12 use it to create the swap chain)
        /// @return false = creation failed;
        virtual bool Init(void* nativeHandle, int width, int height) = 0;

        /// @brief Pre-warm: loads the GPU driver, creates the instance and selects the device without creating the swap chain;
        /// IsReady() stays false.
        /// @param nativeHandle Native window handle; the window may not be mapped yet.
        /// @return true = pre-warm succeeded;
        virtual bool Preheat(void* /*nativeHandle*/) { return false; }

        /// @brief Releases all resources. Must be idempotent (repeatable).
        /// Called from normal exit of `Window::exec()` and from the `~Window()` fallback.
        virtual void Shutdown() = 0;

        /// @brief Notifies the backend of a client area size change (GL updates the viewport;
        /// Vk/D3D12 recreate the swap chain)
        /// @return false = recreation failed (do not draw this frame; retry next frame)
        virtual bool Resize(int width, int height) = 0;

        // Draw one frame.

        /// @brief Draws one frame: clear -> draw the display list -> present
        /// @param fc This frame's display list;
        /// must remain valid until return (the frame callback reads it inside this function)
        /// @return false = no image produced this frame (window minimized / swap chain just recreated / device lost / not ready)
        virtual bool DrawFrame(const Kit::FrameCollector& fc,
                               int width, int height,
                               float r, float g, float b) = 0;

        // Present throttling (vertical sync)

        /// @brief Sets this frame's swap interval (0 = do not wait for vblank, 1 = wait for one vblank).
        /// Call before presenting the frame; interval 0 blocks less on the UI thread, so interactive frames stay responsive.
        /// Default implementation is a no-op; the Vulkan backend's present mode is fixed at swap chain creation.
        virtual void SetSwapInterval(int /*interval*/) {}

        // Sets the clear alpha (0 = transparent, 1 = opaque; default 1) used to clear the canvas to transparent.
        // Default no-op: only the GL backend needs it; implement silently when supported, no functional impact when not.
        // @param alpha 0 = transparent background, 1 = opaque.
        virtual void SetClearAlpha(float /*alpha*/) {}

        /// @brief Rebinds this backend's rendering context on the calling thread when it owns one.
        /// @return true when the context is ready/current or the backend needs no context; false otherwise.
        virtual bool MakeCurrent() { return true; }

        /// @brief Whether this frame deferred swap chain recreation (window size is changing continuously).
        /// When true, Kit schedules a repaint about 100ms later to fill in the exact-size frame once the size stabilizes.
        /// Default false: GL resizing is free, so it stays exact every frame.
        virtual bool ResizeDeferred() const { return false; }

        // Texture redirection (font atlas / image cache)

        /// @brief Redirects texture creation to this backend (font glyphs / image resources go through here)
        /// @param fontRenderer **Kit::FontRenderer*** (passed as void* to keep Kit headers out of this layer's public surface)
        /// @param imageStore   **Kit::ImageStore***
        /// Caller must call `DropAllGlyphTextures()` + `ImageStore::Shutdown()` before this, else old handles are destroyed as new sink IDs.
        virtual void AttachTextureSinks(void* fontRenderer, void* imageStore) = 0;

        /// @brief Redirects texture creation back to the built-in GL path; call before switching backends or destroying.
        /// Releases textures with the current sink, then sets the sink to nullptr (nullptr means built-in GL path).
        /// The GL backend's implementation is a no-op.
        virtual void DetachTextureSinks(void* fontRenderer, void* imageStore) = 0;

    protected:
        IBackend() = default;
    };

    // Factory (compile-time dispatch)

    /// @brief Creates a backend instance by API (compile-time dispatch)
    /// @param api Returns nullptr when given a value this platform does not have.
    /// @return Uninitialized instance; caller must call SetGpu() (optional), Init(), then Shutdown().
    /// @note nullptr means "backend not on this platform", not init failure; init failure is Init() returning false.
    IBackend* CreateBackend(Api api);

    /// @brief Destroys a backend instance created by `CreateBackend`, so the caller need not know the concrete type.
    void DestroyBackend(IBackend* backend);

    // Software rasterizer backend, cross-platform and not part of any platform dispatch table.
    // Only pixel presentation is platform-dependent (ZeSoftSurface.cpp); raster and assembly code is shared.
    // Last resort in the Kit fallback chain: used when all GPU backends, including OpenGL, fail to initialize.

    /// @brief Creates a software rasterizer backend (uninitialized)
    /// @return Backend instance. **Always non-null**;
    /// no driver is needed, so there is no "this platform does not have it" case.
    /// "presentation surface not implemented" is reported truthfully by `Init()` returning false.
    IBackend* CreateSoftwareBackend();

} // namespace Rhi
