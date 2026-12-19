// ZeCanvasView.h: native canvas widget that participates in layout and can host an external renderer or become its own standalone window.
// The child window is created lazily on first draw, so nativeHandle() is null until after the first frame;
// SetOnReady fires no earlier than that.
// Mobile has no native child window: isReady() stays false and nativeHandle() stays nullptr; desktop only.

#pragma once
#include "ZeWidget.h"
#include "ZeTheme.h"   // CardStyle / CanvasStyle (the StyleSlot return type)
#include "ZeSelfAction.h"
#include "ZeCanvasRenderer.h"   // Kit::ICanvasRenderer, the SetRenderer parameter type
#include "color4f.h"

#include <chrono>
#include <memory>
#include <string>

namespace GL {
    // The canvas-provided context is one type per platform: Windows uses GLContext (WGL), Linux / Android / HarmonyOS use EglContext (EGL).
    // Both expose the same interface (IsValid / MakeCurrent / DoneCurrent / SwapBuffers / SetSwapInterval), so the canvas layer needs no platform branching.
#if defined(_WIN32)
    class GLContext;   // Internal implementation (ZeGLContext.h): WGL context on Windows
    using CanvasContext = GLContext;
#else
    class EglContext;  // Internal implementation (ZeEglContext.h): EGL context (X11 / mobile)
    using CanvasContext = EglContext;
#endif
}

namespace Kit {

    class Window;

    // Native surface kind of the canvas window.
    // Child: real child window clipped to host client area; use for OpenGL and Vulkan on Win32.
    // OwnedWindow: separate owned popup HWND repositioned each frame; required for D3D12.
    enum class CanvasSurface {
        Child,        // Real child window (GL default)
        OwnedWindow   // Owned top-level window (required by D3D12; avoid for Vulkan on Win32)
    };

    // How the canvas is presented: embedded in the host layout or standalone.
    // Switching modes destroys and recreates the window (nativeHandle() changes, SetOnReady fires again), so external renderers must be rebuilt there.
    // Fullscreen (SetFullscreen) does not rebuild the window;
    // it only changes styles and position, at the cost of one onResized.
    enum class CanvasWindowMode {
        Embedded,   // Embedded in host layout (default), follows the layout
        Standard,   // Standalone standard Win32 window (title bar / resizable / taskbar)
        Borderless  // Standalone borderless window (custom title bar / fullscreen preview)
    };

    class CanvasView : public Widget {
    public:
        // Theme section patched by Kit::style<CanvasView>;
        // declared by the widget so a type is never given a section it does not read.
        static CanvasStyle& StyleSlot(Theme& t) { return t.canvas; }
        // Constructor (default 320x200; stretches per size policy in layout)
        CanvasView();

        // Destructor (defined in .cpp; unique_ptr<GL::GLContext> needs a complete type)
        ~CanvasView() override;

        // Move constructor: widgets are value-semantic and AddWidget relocates them;
        // the explicit destructor suppresses the implicit move, so this is required or the whole widget tree fails to compile.
        CanvasView(CanvasView&&) noexcept;

        // Measurement protocol (lets VBox / HBox recognize the widget)
        // Natural width (explicit SetSize value if set, otherwise 320)
        float hintWidth() const override;
        // Natural height (explicit SetSize value if set, otherwise 200)
        float hintHeight() const override;

        // GL context: create / make current / proc address / swap buffers.
        // Builds the context and Present channel only; shaders, buffers and clears are yours. No <windows.h> needed;
        // GL addresses via procAddress().
        // Vulkan / D3D12: use nativeHandle() and build your own instance / device / swap chain.

        // Creates the GL context (idempotent). Returns false on failure (non-Windows, unsupported driver, or window not ready).
        // Prefers 3.3 Core, falls back to compatibility. The context is current on return.
        // Uses the library's internal WGL code, so no graphics library dependency is added to your project.
        bool CreateGLContext();

        // Whether the GL context has been created
        bool isGLContextReady() const;

        // Makes the context current (wglMakeCurrent); required between canvases.
        // Returns false if no context exists.
        bool MakeCurrent();
        // Releases the current context binding (wglMakeCurrent(nullptr, nullptr))
        void DoneCurrent();

        // Presents a frame (SwapBuffers); what and when to draw is up to SetOnFrame.
        void SwapBuffers();

        // Gets a GL function address (wglGetProcAddress, falling back to opengl32.dll for pre-1.1 entries).
        // Usable as a glad / GLEW loader: gladLoadGLLoader((GLADloadproc)procAddress). nullptr on failure.
        void* procAddress(const char* name) const;

        // Swap interval: 1 = vsync (default), 0 = uncapped. Via wglSwapIntervalEXT;
        // silently ignored if the driver does not support it.
        void SetSwapInterval(int interval);

        // Surface kind / size

        // Sets the canvas window surface kind (default Child). OwnedWindow is required for D3D12 / Vulkan.
        // Must be called before the first draw; changing it later does not rebuild the window.
        // Only meaningful in Embedded mode: standalone windows are always ChildKind::Owned.
        void SetSurfaceKind(CanvasSurface kind);
        // Current surface kind
        CanvasSurface surfaceKind() const { return surface_; }

        // Repositions the canvas window from the current widget rect (internal use).
        // Only needed for OwnedWindow: owned windows must be re-synced when the host moves, otherwise the canvas stays pinned.
        // Called by Window on host geometry changes.
        void SyncToHost();

        // Window mode (standalone: standard / borderless + fullscreen)
        // Answers "where is the canvas": a widget inside the host, or its own regular (host-owned) window with only a placeholder left in the layout.

        // Switches mode: embedded / standard window / borderless. Rebuilds the window (child <-> top-level cannot be a style change), so nativeHandle()
        // changes, SetOnReady fires again and your renderer must be rebuilt. Switching back to Embedded also exits fullscreen;
        // Standard <-> Borderless
        // keeps the fullscreen state. Before attach/visible the request is only recorded and applied at first sync;
        void SetWindowMode(CanvasWindowMode mode);

        // Current mode (see SetWindowMode)
        CanvasWindowMode windowMode() const { return windowMode_; }

        // Whether in a standalone window mode (Standard / Borderless)
        bool isWindowMode() const { return windowMode_ != CanvasWindowMode::Embedded; }

        // Standalone window title shown in the system title bar; in Embedded mode it is only recorded.
        // An empty string restores the system default. Can be changed after creation.
        void SetWindowTitle(const std::string& title);

        // Enters/exits borderless fullscreen; original frame and styles are restored on exit.
        // Only effective in standalone mode, otherwise recorded and applied when switching later.
        // Triggers one onResized; while minimized the request is rejected and isFullscreen() reads false.
        void SetFullscreen(bool on);

        // Whether currently fullscreen (real window state once created; recorded intent before that)
        bool isFullscreen() const;

        // Toggles fullscreen (equivalent to SetFullscreen(!isFullscreen()))
        void ToggleFullscreen();

        // Whether Esc toggles fullscreen (default on). The canvas window consumes Esc (KeyPress, no autorepeat) and calls
        // ToggleFullscreen(). Disable when the host has input fields or dialogs that need Esc. Only applies when the canvas
        // window has focus; Esc pressed in the host does not toggle the canvas.
        void SetEscapeTogglesFullscreen(bool on);
        // Whether Esc toggles fullscreen (pairs with SetEscapeTogglesFullscreen)
        bool escapeTogglesFullscreen() const { return escTogglesFullscreen_; }

        // External renderer: Kit still runs layout, hit testing and display-list collection, then calls your ICanvasRenderer for final submission.
        // Regular Kit widgets work inside the canvas with full features;
        // library resource caches create textures via the ITextureSink hook.
        // Without a renderer (default) Kit draws nothing.

        // Installs your renderer implementation (shared_ptr shared by the window and the canvas);
        // nullptr restores the default exclusive mode.
        // Must be called before the canvas window is created;
        // calling it after rebuilds the canvas window (SetOnReady fires again).
        void SetRenderer(std::shared_ptr<ICanvasRenderer> renderer);

        // Currently installed renderer (nullptr if none)
        ICanvasRenderer* renderer() const { return renderer_.get(); }

        // Whether an external renderer is installed
        bool hasRenderer() const { return renderer_ != nullptr; }

        // Built-in renderer: paints this canvas's own subtree onto its native surface with the library renderer.
        // Off by default (nothing is drawn, the original behaviour). Ignored while an explicit external renderer is installed.
        // Toggling rebuilds the canvas window (SetOnReady fires again).
        void SetBuiltinRenderer(bool on);
        bool isBuiltinRenderer() const { return builtinRenderer_; }

        // Canvas readiness / handles

        // Whether the child window has been created (true only after first frame)
        bool isReady() const { return win_ != nullptr; }

        // The internal child window (Kit::Window);
        // nullptr until ready. Owned by this widget: do not delete it or call exec() on it.
        Kit::Window* canvasWindow() const { return win_.get(); }

        // Native window handle (HWND on Windows, Window on X11); nullptr until ready.
        // Build the swap chain / context on it and Present yourself.
        void* nativeHandle() const;

        // Current canvas pixel size (falls back to widget size until ready)
        int canvasWidth() const;
        int canvasHeight() const;

        // Callbacks

        // Fires once when the child window is created; initialize your renderer here.
        // Sender protocol: Kit::As<CanvasView>(self). Runs during rendering (first frame); avoid long blocking work.
        // A swap chain taking tens of ms is fine; load resources on another thread.
        void SetOnReady(SelfAction cb);

        // Fires when the canvas size actually changes; position changes do not fire.
        // In standalone window mode this is driven by host frames, so keep the host producing frames (SetOnFrame).
        // With a static canvas and window mode, resize events arrive only at the host's next redraw.
        void SetOnResized(SelfAction cb);

        // Fires when the mode changed (SetWindowMode applied, or the standalone window was closed by the user and it fell back to Embedded).
        // The window has been rebuilt and nativeHandle() is new;
        // SetOnReady follows right after (that is the time to rebuild the renderer).
        // Sender protocol same as SetOnReady.
        void SetOnWindowModeChanged(SelfAction cb);

        // Fires when fullscreen state changed (Esc / SetFullscreen / ToggleFullscreen). Size changes go through SetOnResized.
        void SetOnFullscreenChanged(SelfAction cb);

        // Per-frame callback: the library loop calls you once per frame with dt in seconds since the previous frame.
        // Installing it starts continuous frame requests (~60fps); passing nullptr stops them (idle zero CPU).
        // Runs during rendering, so long blocking work slows the whole UI; do not combine with your own PollEvents loop.
        void SetOnFrame(SelfAction1<double> cb);

        // Appearance (mostly hidden by the child window, visible before first frame)

        // Placeholder background color (area before the child window appears)
        void SetBackgroundColor(const Color4f& c);
        // Canvas border (width <= 0 disables)
        void SetBorder(float width, const Color4f& c);

        // Theme
        // Injects placeholder color / border from the theme's canvas section
        void ApplyTheme(const Theme& t) override;

        // Paints the placeholder (background + border) and takes over completely: no BoxStyle.
        // Geometry sync is not done here (see syncNativeSurface); Paint can be skipped by fragment caching,
        // viewport culling or zero-size culling, which would miss native window updates.
        void Paint(FrameCollector& fc) const override;

        // Internal: draws the background/border only (used by the built-in surface; does not advance frame callbacks).
        void PaintSurface(FrameCollector& fc) const;

        // Syncs this widget's geometry to the native window; the host calls it each frame, independent of Paint.
        // Idempotent: hides when invisible, zero-sized, or an ancestor is invisible; otherwise positions the window at the
        // intersection of its rect with every ancestor's clipChildrenRect(), hiding it when that intersection is empty.
        void syncNativeSurface() override;

        // Own rect decides hit testing (input lands on the child window first)
        bool HitTest(float x, float y) const override;

        // True when SetOnFrame is installed (host schedules per-frame updates)
        bool wantsAnimationFrame() const override { return onFrame_ != nullptr; }

    private:
        // Converts the widget rect to host client-area absolute coordinates
        void absoluteRect(float& ax, float& ay) const;

        // Computes the rect the native window should occupy (client-area absolute coordinates).
        // Returns false when it must not appear (invisible, zero-sized, or fully scrolled out of view).
        // Visibility is checked against every ancestor's clip region.
        bool computeSurfaceRect(float& x, float& y, float& w, float& h) const;

        // Lazily creates the child window (idempotent;
        // retried on failure). The rect is the clipped intersection, not the widget rect.
        // Non-const: creation-only props (title / fullscreen / Esc hook) are applied right after via applyStandaloneProps.
        void ensureCanvas(int ix, int iy, int iw, int ih);

        // Destroys the canvas window (child <-> top-level mode switch cannot be a style change).
        // Only releases win_; the next syncNativeSurface recreates it for the new mode.
        void releaseCanvas();

        // Per-frame sync for standalone mode: creates the window (one reposition) and watches client size;
        // does not reposition.
        void syncStandaloneSurface();

        // Applies props that can only be sent at window creation (title / fullscreen)
        void applyStandaloneProps();

        // Pushes the current origin/background to the built-in canvas surface (no-op unless active).
        void updateBuiltinSurfaceSource();

        // Advances the per-frame callback (shared by Paint and syncStandaloneSurface)
        void tickFrame() const;

        // Esc hook: event filter on the standalone window, held by shared_ptr because its address must stay stable once installed.
        // CanvasView is value-semantic and relocated by AddWidget; the heap slot moves with the shared_ptr.
        // Its self pointer is refreshed each frame (see syncStandaloneSurface) so it self-corrects after moves.
        struct EscHook;

        // Child window (shared_ptr: follows value-semantic moves, auto-released)
        mutable std::shared_ptr<Window> win_;

        // Whether this widget hid the child window (hidden while widget invisible)
        mutable bool winHidden_ = false;

        // External renderer (see SetRenderer); null = default exclusive mode.
        // shared_ptr: one instance can serve multiple canvases and be kept externally for queries.
        std::shared_ptr<ICanvasRenderer> renderer_;
        // Built-in renderer opt-in (see SetBuiltinRenderer); ignored while renderer_ is set.
        bool builtinRenderer_ = false;

        // Last geometry pushed to the child window (debounce: compare only)
        mutable int lastX_ = 0;
        mutable int lastY_ = 0;
        mutable int lastW_ = 0;
        mutable int lastH_ = 0;

        // Canvas window surface kind (see CanvasSurface)
        CanvasSurface surface_ = CanvasSurface::Child;

        // Window mode (see CanvasWindowMode)
        CanvasWindowMode windowMode_ = CanvasWindowMode::Embedded;
        // Fullscreen intent recorded before the window exists, applied at creation
        bool fullscreenPending_ = false;
        // Whether Esc toggles fullscreen (default on)
        bool escTogglesFullscreen_ = true;
        // Standalone window title (empty = system default)
        std::string title_;
        // Esc hook (standalone mode only; replaced on window rebuild)
        std::shared_ptr<EscHook> escHook_;

        // GL context (non-null only after CreateGLContext). Declared after win_ so it is destroyed before the window.
        std::unique_ptr<GL::CanvasContext> gl_;
        // Requested swap interval (applied when the context is created)
        int swapInterval_ = 1;

        // Appearance
        Color4f bg_{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f border_{ 0.0f, 0.0f, 0.0f, 0.0f };
        float   borderW_ = 1.0f;

        // Callbacks
        SelfAction onReady_;
        SelfAction onResized_;
        // Mode changed (including standalone window closed by the user)
        SelfAction onWindowModeChanged_;
        // Fullscreen state changed
        SelfAction onFullscreenChanged_;
        // Per-frame callback (non-null = requesting continuous frames)
        SelfAction1<double> onFrame_;
        // Last frame timestamp for dt (mutable: frame callback runs in const Paint)
        mutable bool   frameTickValid_ = false;
        mutable std::chrono::steady_clock::time_point lastFrameAt_{};
    };

} // namespace Kit
