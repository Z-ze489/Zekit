#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <cstdlib>   // std::getenv (TraceLifecycle reads environment variables)
#include <memory>

// Capability bits are defined in the public header (single source: the public API
// and the internal Plat layer share one table). See ZeCapability.h's header note
// on "why it lives in the public header".
#include "include/ZeCapability.h"
#include "include/ZeCursorKind.h"   // Kit::Cursor (SetMouseCursor's parameter; leaf enum)
#include "include/ZeFileDialog.h"   // Kit::FileDialogDesc (file dialog request description; shared pure data)
#include "include/ZeLog.h"

// Plat — platform window abstraction: owns only the native window object (create/show/destroy/size-position/title/native message extraction).
// Knows nothing about widgets, renderers, or themes;
// the Kit layer (Window::Impl) owns all business logic and talks to windows only through these interfaces.
// Platform-specific code must use compile-time conditions (#if defined(_WIN32) ...), never runtime ifs.

namespace Plat {

	// Alias of Kit::Capability so public Kit::Window::Supports() and Plat::IWindow::Capabilities() share one table.
	// This is the only Kit reference in this layer; it is shared pure data, not a dependency on Kit objects.
	using Cap = Kit::Capability;

	// Bitwise helpers come from Kit directly; ADL finds them since the enum lives in namespace Kit.
	// Desktop backends' capability set is aliased so Win32 / X11 can write kDesktopCapabilities.
	inline constexpr Cap kDesktopCapabilities = Kit::kDesktopCapabilities;

	// Display geometry: process-level screen facts, usable before any window exists.
	// Not on IWindow; IWindow::GetScreenWorkArea answers which monitor a window is on.

	// Geometry of one display in PHYSICAL pixels, same coordinate system as SetSize and the client area.
	// bounds is the whole screen including taskbar/Dock;
	// work is the area that can hold windows after subtracting taskbar/Dock/panels.
	// Use work to avoid covering the taskbar; it is the library default (CenterOnScreen also uses work).
	struct DisplayGeometry {
		int  x = 0;              // Whole-screen top-left (virtual desktop coords; may be negative — a monitor left of the primary)
		int  y = 0;
		int  width = 0;          // Whole-screen size
		int  height = 0;

		int  workX = 0;          // Work-area top-left
		int  workY = 0;
		int  workWidth = 0;      // Work-area size (taskbar / Dock subtracted)
		int  workHeight = 0;

		bool primary = false;    // Is the primary monitor (the one with the taskbar)
	};

	// Queries the primary display's geometry.
	// out: result written back (unchanged on failure). Returns true on success;
	// false = capability not implemented on this platform.
	// Callers must fall back themselves when false is returned.
	bool QueryPrimaryDisplay(DisplayGeometry& out);

	// Enumerates all displays.
	// out: result array (may be nullptr to only count); maxCount: array capacity.
	// Returns the display count (may exceed maxCount; only first maxCount written);
	// 0 = unsupported, single-monitor platforms return 1.
	int QueryDisplays(DisplayGeometry* out, int maxCount);

	// Platform-neutral input events;
	// the Plat layer translates native messages (WM_* / XEvent / NSEvent) into these structs.
	// EventKind values deliberately do not overlap Win32 message numbers.
	// Event::key is a semantic key using Kit::Key numbering (see include/ZeInputEvents.h), filled in by the platform layer after translation.
	enum class EventKind : uint32_t {
		None = 0,
		Quit,            // Window requests close (user clicked ✕ / system demands)
		Resize,          // Client size changed
		StateChanged,    // Maximized/restore state changed; Event::stateMaximized carries the new value
		Redraw,          // System requests a redraw
		MouseMove,
		MouseLeave,      // Cursor left the client area
		MouseDown,
		MouseUp,
		MouseWheel,
		KeyDown,
		KeyUp,
		CharInput,       // Character after IME/case processing (UTF-32 codepoint)

		// Application-scope activation edges (process-wide, not per window).
		Activated,
		Deactivated,
		ImeStart,        // Composition started
		ImeCompose,      // Composition string / candidates changed
		ImeEnd,          // Composition ended
		ImeChar,
		ImeCommit,       // IME committed text: nativeData = UTF-8 bytes (not NUL-terminated), nativeData2 = byte count
		ThemeChanged,    // System dark/light mode or other personalization changed
		DpiChanged,      // Window moved to a monitor with a different DPI; Event::dpi carries the new value
		Close,           // System says "this window should close" (WM_CLOSE semantics)

		// User clicked a system button; the platform layer only recognizes it semantically (✕ / minimize / maximize).
		// Whether the button is enabled is business state arbitrated by Kit; see Event::systemButton.
		// Host callback returning true swallows the action.
		SystemButtonGate,

		// Pointer events: unified channel for touch/stylus/mouse; mobile sends only Pointer*, desktop keeps Mouse*.
		// PointerDown/Up report only the changed pointerId; Event also snapshots all pressed pointers (see pointers).
		// Kit::Window synthesizes the primary pointer into mouse events, so existing widgets work on touch unchanged.
		PointerDown,
		PointerMove,     // Any pointer moved (including drag after press)
		PointerUp,
		PointerCancel,   // System stole the gesture (incoming call / back gesture / app backgrounded)

		// The hosting window's native surface was replaced (Android TERM_WINDOW -> INIT_WINDOW).
		// All GPU resources bound to that surface are invalid; Kit tears down and rebuilds the whole render backend.
		// Desktop platforms never send it (window handles never change).
		SurfaceChanged,

		// On-screen IME (soft keyboard) visibility / occupied-height change.
		// The soft keyboard EATS part of the client area;
		// the UI must dodge (push the input box up). Occupied height comes from Event::height (0 = closed).
		// Not applicable on desktop (physical keyboards take no screen); sending it is the platform's decision.
		SoftKeyboard,

		// App-level lifecycle change (mobile only). Which one: Event::lifecycle.
		AppLifecycleEvent,

		// File drag-and-drop (Capability::FileDrop): Enter/Over/Leave/Drop share Event::files + Event::x/y.
		// FileDragOver is high frequency and may carry coordinates only; FileDragLeave has empty files.
		// Coordinates are client pixels. Degraded platforms may send only FileDrop, so do not rely on Enter arriving first.
		FileDragEnter,
		FileDragOver,
		FileDragLeave,
		FileDrop,

		// A background thread asks to wake the UI thread (IWindow::PostWake's landing); no data, just a wake hint.
		// Kit drains the cross-thread delivery queue (Window::Post) first, then paints a frame.
		// Mobile / unwired platforms may skip it; Post then degrades to "handled at the next natural wake" (delay only).
		Wake,
	};

	// Pointer device type (with EventKind::Pointer*).
	enum class PointerDevice : uint32_t {
		Touch = 0,   // Finger
		Pen,         // Stylus (usually pressure-capable; not yet)
		Mouse,       // Mouse (desktop backends may also use the Pointer channel)
	};

	// App lifecycle state (with EventKind::AppLifecycleEvent).
	// Only mobile can be suspended/killed by the system at any moment; desktop never sends these.
	enum class AppLifecycle : uint32_t {
		None = 0,
		Resumed,      // Back to foreground, got the window
		Paused,       // Backgrounded (may be killed at any time — time to save)
		LowMemory,    // System memory tight; release everything dispensable
		Terminating,  // About to exit
	};

	// Snapshot of one pointer (an element of Event::pointers).
	struct PointerState {
		uint32_t id = 0;        // Platform pointer id (Android: finger index, reused)
		float    x = 0.0f;      // Client pixels (already converted to content coords)
		float    y = 0.0f;
	};

	// System button (used with EventKind::SystemButtonGate).
	enum class SystemButton : uint32_t {
		None = 0,
		Minimize,
		Maximize,
		Close,
	};

	// Platform-neutral mouse buttons.
	enum class MouseButton : uint32_t {
		None = 0, Left, Right, Middle, X1, X2
	};

	// Modifier key bitmask.
	enum class Modifiers : uint32_t {
		None = 0,
		Shift   = 1u << 0,
		Control = 1u << 1,
		Alt     = 1u << 2,
		Super   = 1u << 3,   // Windows key / Command / Super
	};
	inline Modifiers operator|(Modifiers a, Modifiers b) {
		return static_cast<Modifiers>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
	}
	inline bool Has(Modifiers v, Modifiers bit) {
		return (static_cast<uint32_t>(v) & static_cast<uint32_t>(bit)) != 0;
	}

	// One pending native event (the only Plat -> Kit data channel).
	struct Event {
		EventKind     kind = EventKind::None;

		// ---- Redraw (EventKind::Redraw only) ----
		// true = echo of a redraw requested by this host through IWindow::RequestRedraw:
		//        just a frame request, the host's frame-skip gate decides whether pixels must change;
		// false = system Expose / occlusion restore (the surface content is lost, repaint unconditionally).
		bool          redrawRequested = false;

		// ---- Mouse / size (client pixels) ----
		float         x = 0.0f;
		float         y = 0.0f;
		int           width = 0;
		int           height = 0;

		// ---- Mouse buttons / wheel ----
		MouseButton   button = MouseButton::None;
		int           wheelDelta = 0;      // 120 per notch, matching system convention

		// ---- Keyboard ----
		// Semantic key: the platform layer's translation of X11 keysym / macOS keyCode / Win32 VK_*;
		// hosts should not touch virtualKey.
		// Character events (CharInput / ImeChar) carry no key: this is 0 (None).
		uint32_t      key = 0;
		// Platform raw virtual key code (escape hatch; only needed when key is 0).
		// Cross-platform values are not guaranteed consistent; prefer key.
		uint32_t      virtualKey = 0;
		uint32_t      scanCode = 0;
		uint32_t      codepoint = 0;       // Character of CharInput / ImeChar
		bool          isRepeat = false;    // Long-press auto-repeat
		Modifiers     mods = Modifiers::None;

		// ---- System button gating (SystemButtonGate only) ----
		SystemButton  systemButton = SystemButton::None;

		// ---- Pointer (PointerDown / PointerMove / PointerUp / PointerCancel only) ----
		// Id of the pointer that changed in this event; x/y also hold its coordinates.
		// Single-pointer widgets use x/y; multi-pointer handling reads pointers[].
		uint32_t      pointerId = 0;
		PointerDevice device = PointerDevice::Touch;

		// Snapshot of all pressed pointers at the moment of the event.
		// Filled only for Pointer* events;
		// pointerCount is 0 otherwise. Length 10 = Android's de-facto limit on simultaneous touch points.
		static constexpr uint32_t kMaxPointers = 10;
		uint32_t      pointerCount = 0;
		PointerState  pointers[kMaxPointers]{};

		// ---- App lifecycle (AppLifecycleEvent only) ----
		AppLifecycle  lifecycle = AppLifecycle::None;

		// ---- Window state (StateChanged only) ----
		bool           stateMaximized = false;   // true = maximized, false = restored to normal

		// ---- DPI (DpiChanged only) ----
		int            dpi = 0;                  // New DPI (96 = 100% scaling)

		// ---- File drag-and-drop (FileDragEnter / FileDrop guaranteed non-empty) ----
		// Absolute UTF-8 paths of the dragged files/directories;
		// copied by value because the platform's IDataObject is valid only during the Drop call.
		// One-shot snapshot semantics, same contract as the pointers snapshot.
		std::vector<std::string> files;

		// Platform-private extra data for IME callbacks (e.g. Win32 lParam, X11 keysym);
		// the Kit layer must pass it through verbatim.
		// Do not stash raw message numbers here;
		// translate native operations into semantic events in the platform layer instead.
		uintptr_t     nativeData = 0;
		uintptr_t     nativeData2 = 0;
	};

	// Host callbacks: Plat cannot call Kit::Window directly, so this pure virtual interface sits in between.
	// Kit implements it (Kit::Window::Impl); Plat only holds a reference and never includes Kit.
	class IWindowHost {
	public:
		virtual ~IWindowHost() = default;

		// Handles one translated platform event.
		// Returns true if consumed by the host; false lets Plat continue default processing.
		virtual bool OnPlatformEvent(const Event& e) = 0;

		// Keeps the owning host alive while the platform layer is dispatching a native message.
		// Shared-owned windows (overlay popup carriers) can be destroyed from inside an event
		// callback; the native handler still needs the host to finish the dispatch.
		// Default returns an empty pointer (stack-owned windows do not need a pin).
		virtual std::shared_ptr<void> PinHost() { return {}; }

		// Whether external file drops are accepted right now at (x,y) (CLIENT coordinates).
		// Must be called AFTER OnPlatformEvent(FileDragEnter/Over), which resolves the drop point.
		// Default returns false.
		virtual bool AcceptsFileDropAt(float x, float y) { (void)x; (void)y; return false; }

		// Whether there is painted content at (x,y) in client coordinates; false makes that point click-through.
		// Called on every WM_NCHITTEST (every mouse move), so it must be cheap: no GPU pixel readback.
		// Default returns true, so the whole window stays hittable.
		virtual bool IsOpaqueAt(float x, float y) { (void)x; (void)y; return true; }

		// Asks the host to paint one frame in place (WM_PAINT / resize / timer top-ups);
		// needed because Kit's message loop stops during modal border drags.
		// reason is the origin of the request and decides whether the host may coalesce it and
		// whether the frame must really be drawn.
		// System: OS paint / resize (content may be lost) -- coalescing allowed when content and
		//         size are unchanged, never skipped.
		// Scheduled: timer top-up, must NEVER be coalesced.
		// Requested: echo of IWindow::RequestRedraw (a frame request) -- coalescing allowed,
		//            the frame-skip gate decides whether pixels must change.
		enum class RedrawReason {
			System,
			Scheduled,
			Requested,
		};
		virtual void OnRequestRedraw(RedrawReason reason = RedrawReason::System) = 0;

		// Notified before the window closes; the native handle is not destroyed yet.
		// Kit uses it to mark the handle as about to become invalid (IsClosed etc.) early.
		virtual void OnNativeClosed() = 0;

		// Reports the window's size constraints (Plat clamps during drags).
		// minW,minH,maxW,maxH are outputs; 0 = unlimited.
		virtual void QuerySizeLimits(int& minW, int& minH, int& maxW, int& maxH) const = 0;

		// System settings changed (theme / personalization).
		virtual void OnSystemSettingsChanged() = 0;

		// Called when the host window's frame position or client size actually changed (debounced);
		// may arrive inside the system modal loop during title-bar/border drags, when Kit's own message loop never runs.
		// At raise time GetClientOrigin()/GetClientSize() already return the new values.
		// Unrelated to repainting; paint decisions go through OnRequestRedraw. Default is a no-op.
		virtual void OnHostGeometryChanged() {}

		// Back-pointer to the owning Kit::Window (opaque to keep the platform layer free of Kit headers).
		// Used by platform file-dialog fallbacks that need to build an in-process dialog on the host window.
		virtual void* hostKitWindow() { return nullptr; }
	};

	// Relationship between this window and `parent` (meaningful only when parent != nullptr).
	// Child = embedded, Owned = normal window following the host, Popup = undecorated owned overlay, Free = normal but unowned.
	// Whether it can sink below the host is fixed at creation: an owned window cannot be sunk, so Free must have no owner from the start.
	enum class Relation {
		Child,   // Embedded child window: WS_CHILD, no title bar, clipped by the host client area
		Owned,   // Owned normal window: decoration from the system, ALWAYS above the host, destroyed with it
		Popup,   // Undecorated owned overlay: no focus stealing, not in Alt-Tab, destroyed with the host
		Free,    // Owner-less normal window: free z-order (may be covered by the host); coordinates still relative to the host client area
	};

	// Window creation parameters shared by all platforms.
	struct WindowDesc {
		std::string title;      // UTF-8 (unified across platforms; never wchar_t)
		std::string iconPath;   // UTF-8; empty = no icon
		int  width = 800;
		int  height = 600;
		bool resizable = true;
		bool centered = true;   // Centered by screen ratio (Zekit's existing behavior: 53% of screen width)

		// Native handle of the host window; nullptr = top-level window. Non-null makes this window a dependent of the host,
		// with nature set by `relation` (Child/Owned/Popup/Free); all four ignore `centered`. Handle is platform-private
		// (Windows = HWND), passed as void* to keep <windows.h> out of this header.
		void* parent = nullptr;

		// Position relative to the parent's client area; meaningful only when parent != nullptr.
		int  x = 0;
		int  y = 0;

		// Relationship with parent (see Relation).
		// Defaults to Child, matching prior behavior where parent != nullptr meant WS_CHILD.
		// Must be set before window creation.
		Relation relation = Relation::Child;

		// Request per-pixel transparency at creation (no redirection surface).
		// Must be set in WindowDesc before backend Init: WS_EX_NOREDIRECTIONBITMAP only works at CreateWindowExW time.
		// Set true only for D3D12 composition swapchain; GL has no composable alpha channel. Default false.
		bool perPixelTransparent = false;

		// Frameless top-level window (WS_POPUP + tool-window styles; desktop widgets / floating balls).
		// Unlike Popup it has no host: follows no window, may sit anywhere, does not vanish when a host minimizes.
		// Meaningful only for top-level windows (parent == nullptr); child windows ignore it.
		bool frameless = false;

		// Undecorated overlays without the system drop shadow (canvas / video layer regions).
		// When true, creates with a plain class without CS_DROPSHADOW and calls DisableSystemFrame;
		// must be set in WindowDesc before creation.
		// Default true preserves prior behavior.
		bool systemShadow = true;
	};

	// =============================== File dialog ===============================
	// FileDialogDesc aliases Kit::FileDialogDesc from the public header include/ZeFileDialog.h;
	// app and platform share one field table.
	// Keep a single definition so the two sides cannot drift silently.
	using FileDialogDesc = Kit::FileDialogDesc;

	// Platform window interface: describes only the native window object.
	// All methods must be called on the thread that created it (single UI thread assumption).
	class IWindow {
	public:
		virtual ~IWindow() = default;

		// Creates the native window; call immediately after construction. Returns false on failure.
		virtual bool Create(const WindowDesc& desc, IWindowHost& host) = 0;

		// Returns the capabilities this platform actually implements (see Cap);
		// callers trim UI per platform by querying it, not via #if.
		// No default implementation: each platform must declare its own capabilities explicitly.
		// Independent of Create: capabilities are a platform property, so querying before Create is fine.
		virtual Cap Capabilities() const = 0;

		virtual void Show() = 0;
		virtual void Hide() = 0;
		virtual void Destroy() = 0;

		// Requests OS-level keyboard focus / raises this window to the foreground.
		// Used by modal dialogs (open: focus dialog; close: give focus back to host).
		// Default is a no-op on platforms without a concept of active-window focus.
		virtual void Activate() { (void)0; }

		// Pumps one pending native message, translates it, and calls the host.
		// Returns true = got one (the host may need to pump again); false = queue empty.
		// This is the message pump's ONLY entry; Kit's exec() loop calls nothing else.
		virtual bool PollEvent() = 0;

		// Blocks until a message or timeout, then drains the queue.
		// timeoutMs: < 0 = wait forever; >= 0 = wait at most that long.
		// EventDriven mode passes -1; Immediate mode passes the frame interval.
		virtual void WaitEvents(int timeoutMs) = 0;

		// Exit code of the message loop when the window just closed (exec's return value).
		virtual int  ExitCode() const = 0;

		// ---- Geometry ----
		virtual void GetClientSize(int& w, int& h) const = 0;
		virtual void SetClientSize(int w, int h) = 0;

		// 可选快速路径：平台若能不经系统往返（如 X11 的 XGetWindowAttributes 同步等待）
		// 提供已缓存的客户区尺寸，返回 true 并填入 w/h；否则返回 false，调用方回退 GetClientSize。
		// 仅用于静止帧早退判定；尺寸变化由平台 Resize 事件 / 强制重绘标记保证不会误早退。
		virtual bool CachedClientSize(int& w, int& h) const { (void)w; (void)h; return false; }
		virtual void SetPosition(int x, int y) = 0;

		// Moves the window by HOST CLIENT AREA coordinates (Relation::Owned / Relation::Popup only).
		// x,y: pixel position relative to the host client area's top-left.
		// Default degrades to SetPosition(x, y) (screen coordinates); no error.
		virtual void SetPositionRelativeToHost(int x, int y) { SetPosition(x, y); }

		virtual void CenterOnScreen() = 0;

		// Detaches OS-level ownership from the host, promoting this window to an independent top-level window.
		// Must be called before the host is destroyed; returns true if detached, false if this form cannot be detached.
		// Idempotent: already detached or always top-level returns false without error.
		virtual bool ReleaseFromHost() { return false; }

		// Returns the work area (taskbar excluded) of the monitor this window is on, in physical pixels.
		// x,y,w,h: work-area rect output. Returns true on success;
		// false = platform lacks this capability (caller falls back).
		// Queries the host's monitor, not the primary; default returns false.
		virtual bool GetScreenWorkArea(int& x, int& y, int& w, int& h) const {
			(void)x; (void)y; (void)w; (void)h;
			return false;
		}

		// Writes the client area origin's screen coordinates to x / y.
		// Default is a no-op (x=y=0), so cross-window drags degrade to single-window drags on unimplemented platforms.
		virtual void ClientOriginToScreen(int& x, int& y) const {
			(void)x; (void)y;
		}

		// Per-edge non-client frame thickness in pixels; 0 for WS_CHILD and frameless/mobile platforms.
		// A dependent window's (x, y) is the frame's top-left, so centering must convert to client area via this ring.
		// Covers only system decoration, not DWM's invisible shadow border.
		virtual void GetFrameInsets(int& left, int& top, int& right, int& bottom) const {
			left = top = right = bottom = 0;
		}

		// DPI scale factor (96 DPI baseline: 1.0 / 1.25 / 1.5 ...).
		virtual float ScaleFactor() const = 0;
		virtual int   Dpi() const = 0;

		// RenderScale: physical pixels per logical unit for the render pipeline; distinct from ScaleFactor() (DPI ratio).
		// Desktop returns 1.0; mobile returns density. Glyphs must be rasterized at logical size x RenderScale to avoid blur.
		// Glyph quad geometry is divided by it, so layout is unaffected. Default 1.0; only mobile must override.
		virtual float RenderScale() const { return 1.0f; }

		// Whether windows start fullscreen/immersive (system bars hidden). False on all platforms;
		// Kit records this in m_fullscreen, so it must match the platform's initial value or the first toggle is a no-op.
		// Mobile: bars visible by default; call SetFullscreen(true) to hide them.
		virtual bool StartsImmersive() const { return false; }

		// Pushes size constraints to the platform layer;
		// minW,minH,maxW,maxH in client pixels, 0 = unconstrained on that axis.
		// X11 needs this push since it writes WM_NORMAL_HINTS itself; Win32 ignores it (uses WM_GETMINMAXINFO pull instead).
		// Default is a no-op; call after the window exists so hints can be applied.
		virtual void SetSizeLimits(int minW, int minH, int maxW, int maxH) {
			(void)minW; (void)minH; (void)maxW; (void)maxH;
		}

		// Whether a programmatic resize (SetClientSize) also re-centers the window within its work area.
		// on: default true (preserves existing behavior); false = resize in place.
		// Must be set before resizing; SetSize followed by SetPosition causes a visible second move.
		virtual void SetCenterOnResize(bool on) { (void)on; }

		// ---- Window state (minimize / maximize / restore / topmost) ----
		virtual void Minimize() = 0;
		virtual void Maximize() = 0;
		virtual void Restore() = 0;
		virtual bool IsMinimized() const = 0;
		virtual bool IsMaximized() const = 0;
		virtual void SetTopmost(bool on) = 0;

		// ---- Appearance ----
		// Resizable via draggable borders? (translated into platform style bits)
		virtual void SetResizable(bool on) = 0;
		// Fullscreen (fills the current monitor; border and title bar removed).
		virtual void SetFullscreen(bool on) = 0;
		// Frameless (keeps size/position; removes only the system border).
		virtual void SetBorderless(bool on) = 0;
		// Enables edge/corner drag-resizing in frameless mode; no-op by default.
		// Only matters when frameless (SetBorderless(true)); normal windows already have a system border.
		// Default implementation is deliberate: on mobile frameless is the norm and edge-drag-resize has no semantics.
		virtual void SetBorderlessResizable(bool on) { (void)on; }
		// Whether frameless resizing is currently enabled (query paired with
		// SetBorderlessResizable).
		virtual bool IsBorderlessResizable() const { return false; }
		// Sets whether the window's four corners are rounded (Win11+ DWM system rounding;
		// older systems and self-painted stand-ins silently no-op).
		// Frameless (WS_POPUP) windows default to square, so they need this call to enable rounding.
		// Default is a no-op when unsupported; developer calls never crash.
		virtual void SetRoundedCorners(bool on) { (void)on; }
		// Returns whether rounded corners are requested (default false; unimplemented platforms always false).
		virtual bool IsRoundedCorners() const { return false; }
		// Enables / disables the system drop shadow around the window.
		// Win32: DWM shadow; X11: compositor-backed ARGB shadow window; Wayland: no protocol
		// for server-side shadows (state is still recorded by the backend for IsShadow()).
		// Default is a no-op so platforms without a shadow concept need no code.
		virtual void SetShadow(bool on) { (void)on; }
		// Returns whether the window currently asks for a drop shadow (default false).
		virtual bool IsShadow() const { return false; }
		// Title bar visibility + system button switches, sent in one call; each platform translates into its style bits.
		// titleBarVisible: title bar (with title text) shown or not.
		// minBtn,maxBtn,closeBtn: whether the three system buttons are enabled.
		virtual void ApplyTitleBar(bool titleBarVisible,
			bool minBtn, bool maxBtn, bool closeBtn) = 0;
		// Sets the window icon from an image file at a UTF-8 path; empty path clears the icon.
		virtual void SetIconFromFile(const std::string& utf8Path) = 0;
		// Sets the window icon from the executable's icon resource id;
		// only Windows has resources, other platforms may ignore or map to their own mechanism.
		virtual void SetIconFromResource(int resId) = 0;
		// Sets the window icon from a native icon handle; nullptr restores the default.
		// Escape hatch with no cross-platform semantics; prefer SetIconFromFile.
		virtual void SetIconFromHandle(void* hIcon) = 0;
		// Sets window opacity (0.0 fully transparent ~ 1.0 opaque).
		virtual void SetOpacity(float alpha) = 0;

		// PER-PIXEL TRANSPARENCY: removes the redirection surface so the window body is invisible; only renderer pixels show.
		// Call only after IBackend::IsPerPixelTransparent() confirms a composition swapchain; otherwise nothing renders.
		// Mutually exclusive with WS_EX_LAYERED (DWM falls back to layered path and ignores per-pixel alpha).
		// Default = no-op.
		virtual void SetPerPixelTransparent(bool on) { (void)on; }

		// MOUSE PASS-THROUGH: this window stops receiving mouse; clicks land on the window beneath it (0 = off).
		// Default is a NO-OP; callers query Capability::ClickThrough instead of #if.
		// On Win32, pass-through holds WS_EX_LAYERED itself, so SetOpacity no longer strips it while on.
		virtual void SetClickThrough(bool on) { (void)on; }

		// Title bar follows dark / light mode; platforms without system support may ignore.
		virtual void SetDarkTitleBar(bool dark) = 0;

		// Enables/disables the whole window; disabled means the OS stops dispatching mouse/keyboard to it.
		// on: false = disable, true = re-enable. Default is a no-op on platforms without an enabled state.
		// Idempotent: setting the same value repeatedly is harmless.
		virtual void SetEnabled(bool on) { (void)on; }

		// Sets the window's backdrop fill color (0xRRGGBB), used before the first frame is painted.
		// Kit pushes it at window construction and on every theme change;
		// platforms with window-owned backgrounds (X11/Win32) should implement it.
		// rgb: packed 0xRRGGBB, no alpha. Default is a no-op.
		virtual void SetBackdropColor(unsigned int rgb) { (void)rgb; }

		// Tells the platform layer where the text cursor is (client logical pixels) so the IME can place its candidate box.
		// x is the cursor's left end; lineBottom is the bottom edge of the cursor's line (the IME places the box below it).
		// Call frequency can be high;
		// implementations MUST cache the last value and skip delivery when unchanged (X11 XSetICValues is a synchronous round trip).
		virtual void SetImeSpot(float x, float lineTop, float lineBottom) {
			(void)x; (void)lineTop; (void)lineBottom;
		}

		// Enables/disables this window's platform IME context for the focused widget.
		// Called by Kit on widget focus changes (Widget::wantsIme(): editable + SetImeEnabled + enabled).
		// Disabling must never block plain keyboard text input (CharInput still flows through OnCharInput).
		// Platforms without a separate IME context ignore this silently; default no-op.
		virtual void SetImeEnabled(bool on) { (void)on; }

		// Shows/hides the on-screen IME (soft keyboard); default no-op, not in Cap::InputOnScreenKeyboard.
		// Mobile: keyboard shrinks client area;
		// report height via EventKind::SoftKeyboard and expect a separate EventKind::Resize.
		// Kit calls this on InputBox focus/blur when Cap::InputOnScreenKeyboard is set; apps call it only for manual control.
		virtual void ShowSoftKeyboard(bool on) { (void)on; }

		// Whether the on-screen IME is visible right now. Default false.
		// Do not infer from ShowSoftKeyboard(true); the system may refuse, so ask the platform.
		virtual bool IsSoftKeyboardVisible() const { return false; }

		// Client area margins occupied by system UI (notch / corners / gesture bar / status bar).
		// Mobile only; outputs are LOGICAL pixels to yield per edge, default all 0.
		// Meaningful only when Capabilities() includes Cap::SafeArea.
		virtual void GetSafeAreaInsets(float& left, float& top,
			float& right, float& bottom) const {
			left = top = right = bottom = 0.0f;
		}

		// Reads PLAIN TEXT from the system clipboard (UTF-8); returns empty string if no text or no platform implementation.
		// Synchronous: on return the text is obtained or known unobtainable;
		// X11 implementations must wait with a bounded limit, never forever.
		// Empty clipboard, unresponsive owner, or non-text content all return an empty string, not an error.
		virtual std::string GetClipboardText() { return std::string(); }

		// Writes plain text (UTF-8) into the system clipboard, replacing old content;
		// empty string clears it. Default is a no-op.
		// X11 only takes Selection ownership and serves data on demand, so answer SelectionRequest in the event loop.
		// On SelectionClear drop the local copy to avoid serving stale content; content vanishes when the process exits.
		virtual void SetClipboardText(const std::string& utf8) { (void)utf8; }

		// Sets the mouse cursor shape (desktop only; mobile has no cursor).
		// The widget layer decides which cursor to show and forwards it here;
		// the platform layer only turns it into a system call.
		// c: Kit::Cursor, shared value set between widget and platform layers. Default is a no-op.
		virtual void SetMouseCursor(Kit::Cursor c) { (void)c; }

		// Makes this window ACCEPT external file drops (on / off).
		// When off, the system never delivers drop events; only windows with it on receive EventKind::FileDrag* / FileDrop.
		// on: true = accept; false = unregister (idempotent). Default is a no-op.
		virtual void SetAcceptFileDrop(bool on) { (void)on; }

		// Pops the system-native file dialog; synchronous and blocks the UI thread until the user confirms or cancels.
		// desc: the request (see FileDialogDesc). out: selected absolute paths (UTF-8) in picking order.
		// Returns true if confirmed (out has at least one entry); false if canceled, failed, or unsupported.
		virtual bool ShowFileDialog(const FileDialogDesc& desc, std::vector<std::string>& out) {
			(void)desc; (void)out;
			return false;
		}

		// Whether the render backend can be built before the window is shown (GL/EGL context, Vulkan surface+swapchain, D3D12 swapchain).
		// Returns true = may build early (Show runs ensureBackend before showing);
		// only the swapchain/EGL window surface truly depends on a mapped window.
		// X11 returns false conservatively (not yet validated);
		virtual bool CanPrepareRendererBeforeShow() const {
#if defined(_WIN32)
			return true;
#else
			// On-device validation switch: unset = conservative branch (behavior identical to not setting the variable).
			if (const char* v = std::getenv("ZEKIT_PREHEAT_BACKEND"))
				return *v != '\0' && *v != '0';
			return false;
#endif
		}

		// Returns true if a failed backend is temporary (mobile: surface not yet delivered);
		// false means truly absent (desktop).
		// When true, Kit keeps the main loop running;
		// EventKind::SurfaceChanged later triggers ensureBackend() and rendering resumes automatically.
		virtual bool RenderBackendPending() const { return false; }

		// Whether the native surface is ready to receive a rendered buffer this instant.
		// On Wayland a surface must have completed its first xdg_surface.configure before
		// any buffer may be attached/committed -- committing earlier is an xdg-shell
		// protocol error that the compositor answers by killing the client. While this
		// returns false the renderer must skip the frame; the platform layer requests a
		// redraw via EventKind::Redraw once the configure arrives, so the skipped frame is
		// painted then. X11/Windows/D3D12 surfaces are usable immediately (default true).
		virtual bool SurfaceReady() const { return true; }

		// ---- State ----
		virtual void SetTitle(const std::string& utf8) = 0;
		virtual bool IsClosed() const = 0;
		virtual bool IsActive() const = 0;
		virtual void RequestRedraw() = 0;

		// Schedules a one-shot delayed message-loop wake (e.g. caret blinking).
		// afterMs: ms from now; <= 0 wakes next round. Multiple schedules keep the earliest pending one.
		// A system timer posts one empty message and expires after firing; the host paints on wake.
		virtual void RequestWakeup(int afterMs) = 0;

		// Cancels a pending wake that has not fired (no schedule = no-op).
		virtual void CancelWakeup() = 0;

		// Wakes this window's message loop from any thread (thread-safe).
		// Only guarantees the UI thread wakes once: not immediately, not exactly once, and carries no data.
		// Default is a no-op, so background pushes are delayed to the next natural wake rather than lost.
		virtual void PostWake() {}

		// Acquires (on=true) or releases (on=false) the high-resolution system timer needed for Immediate mode frame pacing.
		// Acquisition is process-global: calls must be paired; the library uses RAII in exactly one place.
		// Never errors; on platforms where the wait is already precise it is a no-op.
		virtual void SetTimerPrecision(bool on) = 0;

		virtual void PostClose() = 0;

		// Requests quitting the current thread's message loop.
		// exitCode: process exit code (IWindow::ExitCode() returns it).
		// Called by the host when all windows have closed.
		virtual void RequestQuit(int exitCode) = 0;

		// Lets the system take over window dragging (for self-painted title bars).
		virtual void StartWindowDrag() = 0;

		// Asynchronously queries whether a mouse button is physically down.
		// Independent of the message stream: returns true even when the message loop is stuck or the cursor left the window.
		virtual bool IsMouseButtonDown(MouseButton b) const = 0;

		// Escape hatch for when a real HWND / NSView is unavoidable; the normal path must not touch it.
		virtual void* NativeHandle() const = 0;
	};

	// Creates the current platform's window implementation (compile-time dispatch; see ZeWindow.cpp).
	// Never returns nullptr; on unsupported platforms returns an implementation whose Create never succeeds.
	IWindow* CreateNativeWindow();

	// Hands the HOST HANDLE to the platform layer (required on mobile; ignored on desktop).
	// Must be called BEFORE constructing Kit::Window, whose constructor calls CreateNativeWindow().
	// host: platform-private handle (Android = android_app*; iOS = UIApplication*).
	void AttachPlatformHost(void* host);

	// Console helpers used only by the app entry (ZEKIT_APP_ENTRY); non-Windows builds are empty.
	// Never take away what the caller already has: a shared terminal is not hidden, redirected output is not re-routed.
	// Implementation in ZeConsole.cpp.

	// Hides the console window owned exclusively by this process.
	// Returns true if really hidden;
	// false if no console window, it is shared (a terminal), or the platform has no such concept.
	// Only hides;
	bool HideConsole();

	// Ensures console output has a destination and the console window is visible;
	// allocates a console only when truly nowhere to go.
	// Returns true if console output is available (existing, inherited, or newly allocated);
	// false if attached to a window-less console, which is left untouched.
	bool ShowConsole();

	// Entry macro console policy: ZEKIT_CONSOLE non-empty and first char not '0' -> ShowConsole();
	// otherwise -> HideConsole().
	// Call before any diagnostics: a windowed-subsystem build has no console, so ZEKIT_CONSOLE=1 is the only way to see output.
	// HideConsole() is a no-op on MSVC; it matters on toolchains without the link-time subsystem directive (MinGW etc.).
	void SetupEntryConsole();

	// Reads the system dark-mode preference once; true = dark, false = light or no such concept.
	// Process-level query, independent of any window instance (Kit::Window::SystemPrefersDarkMode forwards to it).
	// Win32 reads registry AppsUseLightTheme; X11 checks GTK_THEME, then XSETTINGS Gtk/ColorScheme, then settings.ini.
	bool SystemPrefersDark();

	// System appearance snapshot for the built-in system theme (Kit::Themes::System).
	// has* flags mark which groups the platform actually supplied; anything absent
	// keeps Zekit's base Light()/Dark() values. Colors are 0xRRGGBB.
	struct SystemThemeInfo {
		bool        valid = false;    // at least one real system value was read
		bool        dark  = false;    // light/dark polarity (matches SystemPrefersDark when readable)
		std::string source;           // "windows", "kde", "gtk", "apple", or empty

		bool     hasAccent = false;
		uint32_t accentRgb = 0;

		bool     hasPalette = false;
		uint32_t backgroundRgb = 0;
		uint32_t surfaceRgb = 0;
		uint32_t borderRgb = 0;
		uint32_t textRgb = 0;
		uint32_t mutedRgb = 0;
		uint32_t disabledRgb = 0;

		bool     hasSemantic = false;
		uint32_t dangerRgb = 0;
		uint32_t successRgb = 0;
		uint32_t warningRgb = 0;

		bool hasReduceMotion = false;
		bool reduceMotion = false;
	};

	// Reads the system's built-in appearance. Process-level, independent of any window.
	// Returns true and fills `out` when the platform exposes a usable system theme;
	// false = unavailable (callers fall back to Zekit's built-in Light()/Dark()).
	bool ReadSystemTheme(SystemThemeInfo& out);

	// System default UI font (Kit::Themes::SystemFont).
	// Windows reads NONCLIENTMETRICS.lfMessageFont and resolves the file through
	// the Fonts registry key; Linux reads GNOME/KDE/XSETTINGS and resolves via
	// fontconfig (fc-match). Colors/polarity are not part of this query.
	struct SystemFontInfo {
		bool        valid = false;
		std::string family;   // human-readable face/family name (UTF-8)
		std::string file;     // absolute font file path (ttf/ttc/otf)
		std::string source;   // "windows", "gnome", "kde", "xsettings", "fontconfig", "apple", ...
	};

	// Returns true and fills `out` when a usable system default font file was found.
	// false = unavailable (callers keep Zekit's built-in font candidates).
	bool ReadSystemFont(SystemFontInfo& out);

	// Lifecycle trace switch, off by default; set ZEKIT_TRACE_LIFECYCLE=1 to enable.
	// When on, each step of the window-closed to message-loop-exit chain prints to stderr with a [Zekit/trace] prefix.
	// When off, only a static init and a bool check run, with zero output.
	inline bool TraceLifecycle() {
		static const bool on = [] {
			const char* v = std::getenv("ZEKIT_TRACE_LIFECYCLE");
			const bool enabled = v && *v != '\0' && *v != '0';
			if (enabled) Kit::Log::SetLevel(Kit::Log::Level::Debug);
			return enabled;
			}();
		return on;
	}

	// Clipboard trace switch (ZEKIT_TRACE_CLIPBOARD=1; off by default).
	// Prints who is asking, for which format, and whether we answered.
	// Separate from TraceLifecycle because clipboard problems are cross-process.
	inline bool TraceClipboard() {
		static const bool on = [] {
			const char* v = std::getenv("ZEKIT_TRACE_CLIPBOARD");
			const bool enabled = v && *v != '\0' && *v != '0';
			if (enabled) Kit::Log::SetLevel(Kit::Log::Level::Debug);
			return enabled;
			}();
		return on;
	}

	// Dark/light-mode detection trace switch (ZEKIT_TRACE_THEME=1; off by default).
	// When on, every verdict prints which source produced which conclusion, distinguishing "not read" from "read but inverted".
	// A wrong verdict otherwise produces no error at all.
	inline bool TraceTheme() {
		static const bool on = [] {
			const char* v = std::getenv("ZEKIT_TRACE_THEME");
			const bool enabled = v && *v != '\0' && *v != '0';
			if (enabled) Kit::Log::SetLevel(Kit::Log::Level::Debug);
			return enabled;
			}();
		return on;
	}

	// Frame-time trace switch (ZEKIT_TRACE_FRAME=1; off by default).
	// When on, RenderFrame prints one line of per-section timing per frame plus widget and vertex counts.
	// One line PER FRAME, high volume: enable only while reproducing, do not leave it on.
	inline bool TraceFrame() {
		static const bool on = [] {
			const char* v = std::getenv("ZEKIT_TRACE_FRAME");
			const bool enabled = v && *v != '\0' && *v != '0';
			if (enabled) Kit::Log::SetLevel(Kit::Log::Level::Debug);
			return enabled;
			}();
		return on;
	}

	// Per-widget redraw source tracing (ZEKIT_TRACE_REDRAW=1).
	// Shows which widget requests a redraw each frame, exposing layout self-feedback (continuous jitter / idle frame spinning).
	// Read-only; no side effects.
	inline bool TraceRedraw() {
		static const bool on = [] {
			const char* v = std::getenv("ZEKIT_TRACE_REDRAW");
			const bool enabled = v && *v != '\0' && *v != '0';
			if (enabled) Kit::Log::SetLevel(Kit::Log::Level::Debug);
			return enabled;
			}();
		return on;
	}

	// Tooltip display pipeline trace (ZEKIT_TRACE_TOOLTIP=1; off by default).
	// Logs showNativePopup carrier show and one line per paintPopupInto paint (alpha/geometry/carrier path).
	// One line per paint, high volume: enable only while reproducing.
	inline bool TraceTooltip() {
		static const bool on = [] {
			const char* v = std::getenv("ZEKIT_TRACE_TOOLTIP");
			const bool enabled = v && *v != '\0' && *v != '0';
			if (enabled) Kit::Log::SetLevel(Kit::Log::Level::Debug);
			return enabled;
			}();
		return on;
	}

} // namespace Plat
