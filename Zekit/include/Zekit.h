#pragma once

// Platform availability gate - MUST be the first include.
// HarmonyOS / Apple are "slot reserved, implementation unverified": this header #errors out when compiling for those platforms.
// Being first keeps the error pointing at the platform itself rather than a cryptic syntax error downstream.
#include "ZePlatformGate.h"

#include <cstdint>
#include <climits>             // INT_MIN (GadgetDesc's "let the system place it" sentinel)
#include <functional>          // std::function (event filters / lifecycle callbacks)
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

#include "ZeInputEvents.h"
#include "ZeLog.h"
#include "ZeCrash.h"
#include "ZeWidget.h"
#include "FontDesc.h"          // TextMetrics / FontDesc (public contract of MeasureText)
#include "ZeTheme.h"
#include "ZeInspector.h"       // Built-in debug inspector overlay (Inspector / InspectorTheme)
#include "ZeGlobalStyle.h"     // Per-widget-TYPE global style overrides (Kit::style<Kit::Button>) + the
                               // per-instance opt-out switch. After ZeTheme.h because the override table
                               // stores Theme sections; light otherwise (no widget headers pulled in).
#include "ZeCapability.h"      // Kit::Capability - platform capability bits (used by Supports())
#include "ZeFileDialog.h"      // FileDialogDesc / FileDialog - native file dialogs
#include "ZeRenderBackend.h"   // Rhi::Api - render backend choice (enum values restricted per platform)
#include "render/ZeRenderContext.h" // Public render context API (GL / Vulkan / D3D12 facade)
#include "ZeEmbeddedRes.h"     // Embedded resource registry - the only source of "fetch a built-in
                               //   image by ID" on non-Windows (Windows uses .rc and skips this
                               //   table). The header is light (<cstddef> only); keeping it in
                               //   the main header saves downstream an extra include just to
                               //   register a png.
#include "ZePanel.h"           // Kit::Panel - recommended base class for composite widgets/panels.
                               //   Deliberately in the main header: when writing a composite
                               //   widget this should be the first thing reached for, without
                               //   needing to know a separate header exists. Light dependencies
                               //   (only LayoutBase / FlexStyle / Color4f).

// Version string
extern "C" const char* zekit_version();

namespace Kit {

	// External renderer interface for canvases (defined in ZeCanvasRenderer.h).
	// Forward-declared only, deliberately not included: most downstream projects never use an external renderer.
	// UseExternalRenderer / CanvasView::SetRenderer only need shared_ptr<ICanvasRenderer>, for which an incomplete type suffices.
	class ICanvasRenderer;

	// Hands the host's platform handle to Zekit (required on mobile; ignored on desktop).
	// Must be called BEFORE constructing Kit::Window; with ZEKIT_APP_ENTRY the macro does it for you.
	// host: platform-private handle (Android = android_app*); nullptr = clear. One host per process.
	void AttachPlatformHost(void* host);

	// Console helpers: runtime fallback for toolchains that cannot set the GUI subsystem at link time, and ZEKIT_CONSOLE=1 restores a console for diagnostics.
	// Never takes away what the caller already has: a shared terminal is not hidden, redirected output is not re-routed.
	// Call order: these only affect the console window owned exclusively by this process.

	// Hides the console window owned exclusively by this process;
	// returns true if hidden, false if none/shared/unsupported.
	// Only hides the window, never calls FreeConsole(), so stdout/stderr stay attached and working.
	// Silently does nothing when the console is shared (GetConsoleProcessList != 1); non-Windows always returns false.
	bool HideConsole();

	// Ensures console output has a destination and shows the console window; allocates a console only when none exists.
	// Returns true when console output is usable (already attached, inherited, or newly created);
	// false for a window-less console.
	// Do not FreeConsole + AllocConsole to replace a window-less console: the CRT fastfails on the next freopen("CONOUT$").
	bool ShowConsole();

	// Called automatically by ZEKIT_APP_ENTRY to apply the console policy.
	// Reads ZEKIT_CONSOLE: non-empty and first char not '0' -> ShowConsole, otherwise HideConsole.
	// The hide branch is a no-op on MSVC; hand-written main() need not call it.
	void SetupEntryConsole();

	// Hosted (child) window kinds;
	// mixing them up is the most common mistake here (style bits, coordinates, draggability and reference frames all differ).
	// Owned is always above its owner (window stack order); use Free for z-order freedom. Embedded does not join Kit layout;
	// sync host resizes yourself.
	enum class ChildKind {
		Embedded,   // Embedded child (WS_CHILD): no non-client area at all, clipped by the host client area
		Owned,      // Owned NORMAL window: all decorations system-given (title bar / min / max /
		            // close / resizable border); in the taskbar by default (WS_EX_APPWINDOW) so
		            // minimize has somewhere to restore from
		Popup,      // Owned popup without system decorations: no focus stealing, not in
		            // taskbar/Alt-Tab; notification bars use it
		Free,       // Ownerless normal window: looks EXACTLY like Owned but is NOT forever above
		            // the host - clicking the host sinks it behind. For tool panels /
		            // modeless inspectors

		// Overlay carrier: a decoration-free popup like Popup, but requiring per-pixel transparency.
		// REQUIRES SetClearAlpha(0); otherwise the swap chain degrades and displays NOTHING.
		// The GL backend lacks per-pixel transparency and falls back to opaque Popup behavior.
		Overlay,
	};

	class Window : public std::enable_shared_from_this<Window> {

	public:
		Window();
		~Window();                                  // Destroys the window and GL context (must run on the creating thread)

		// Creates this window as a hosted window's dependent (desktop platforms only).
		// parent must outlive this object; x,y are relative to the host client area; width/height <= 0 = auto size.
		// borderlessAtBirth applies SetBorderless(true) before the first frame; only meaningful for Owned/Free.
		Window(Window& parent, int x, int y, int width, int height,
			ChildKind kind = ChildKind::Owned, bool borderlessAtBirth = false);

		// Same as above, additionally choosing whether to keep the system drop shadow (false = clean outside the window).
		// systemShadow: true by default; false omits CS_DROPSHADOW and disables DWM rounded corners and border color.
		// Only meaningful for Popup; no-op otherwise.
		Window(Window& parent, int x, int y, int width, int height,
			ChildKind kind, bool borderlessAtBirth, bool systemShadow);

		// Creates a hosted dependent window, giving only the position; the library picks the size.
		// x,y: pixel position relative to the host client area's top-left.
		// Size = 60% of the host client area (min 320x240, capped by the host client area);
		// resize afterwards with SetSize(w, h).
		Window(Window& parent, int x, int y, ChildKind kind = ChildKind::Owned);

		// Creates a hosted dependent window; all geometry is left to the library.
		// parent: host window (must outlive this object); kind: window nature (see ChildKind).
		// kind has no default so `Window b(a);` is not silently resolved as child creation instead of a copy error.
		Window(Window& parent, ChildKind kind);

		// Whether this window is a native child window (created by the constructor above or CreateChildWindow).
		// Becomes false again after a successful host inheritance - at that point it is an independent top-level window.
		// See SetInheritOnParentClose and IsInherited.
		bool IsChildWindow() const;

		// Gadget form (ghost window): borderless, per-pixel transparent top-level window; only rendered content is visible.
		// Must be created via this constructor (WS_EX_NOREDIRECTIONBITMAP is creation-time only);
		// cannot be toggled afterwards.
		// Do not set a backdrop or window-sized background; that paints the window rectangle.
		struct GadgetDesc {
			int  width = 260;      // Client width (pixels)
			int  height = 260;     // Client height (pixels)
			int  x = INT_MIN;      // Screen coordinates; INT_MIN = let the system place it (centered)
			int  y = INT_MIN;
			bool topmost = true;   // Stay above other windows (gadget default)

			// Whether this gadget may keep the process alive after the MAIN window closes (default false).
			// Only matters when a main window exists;
			// the process exits only when all anchors (main windows or gadgets with this on) are closed.
			// Enable for "close main UI, pet/ball stays running" semantics.
			bool keepsAppAlive = false;
		};
		explicit Window(const GadgetDesc& desc);

		// Whether this window is in gadget form (decorated-free + per-pixel transparent + top-level).
		bool IsGadget() const;

		// Whether this window is actually per-pixel transparent right now (backend took the composition swap chain).
		// False means the render backend downgraded (e.g. D3D12 to GL, or dcomp.dll missing), not a window style issue.
		// Check this first when debugging why a gadget window is still visible.
		bool IsPerPixelTransparent() const;

		// Child window inheritance: when the host closes, a designated child becomes the last window and keeps the process alive.
		// Default is off; enabling changes process lifetime, so it must be opted into explicitly.
		// Requires OS owner detach, live-window bookkeeping, and the host's exec() loop still driving the heir;
		// only Owned/Free can inherit.

		// Requests "this window inherits when the host closes" (default off; child windows only).
		// on: true = enable inheritance; false = disable (default).
		// Promotion happens only when the host close is allowed, before the native window is destroyed;
		// a blocked close does not trigger it.
		void SetInheritOnParentClose(bool on);

		// Whether "inherit on host close" is enabled (default false).
		bool inheritOnParentClose() const;

		// Whether this window has already inherited the host (host closed, it is still alive);
		// once true it stays true, even after the window closes.
		// Authoritative check for "am I an independent top-level window now": IsChildWindow() is false again and CenterOnScreen() uses screen work-area semantics.
		// Read-only;
		bool IsInherited() const;

		// Sets the "I inherited the host" callback; its parameter is THIS window, empty clears it.
		// Fired once after promotion completes (OS ownership detached, live count updated) and before the host is destroyed.
		// Do NOT destroy this window object inside the callback (still on the host's close callback stack).
		void SetOnInherited(std::function<void(Window&)> cb);

		// Library-managed child windows: the object is owned by the host and destroyed with it;
		// the caller only holds a reference.
		// Use this instead of the caller-owned constructor when creating a window inside a callback.
		// Geometry is optional: omit it, pass position only, or pass position and size.

		// Creates a child window managed by this window and returns its reference; lifetime belongs to this window.
		// width/height <= 0 = auto size (60% of host client area, min 320x240, capped by host client area).
		// borderlessAtBirth: use this instead of create-then-SetBorderless to avoid a framed flash.
		// Do NOT destroy a child from inside its own callback; defer to the host's callback.
		Window& CreateChildWindow(int x, int y, int width, int height,
			ChildKind kind = ChildKind::Owned, bool borderlessAtBirth = false);

		// Creates a managed child window at x,y relative to this window's client-area top-left (pixels);
		// the library picks the size.
		// Size = 60% of the host client area (min 320x240, capped by the host client area);
		// change it later with SetSize(w, h).
		Window& CreateChildWindow(int x, int y, ChildKind kind = ChildKind::Owned);

		// Creates a managed child window with all geometry left to the library (recommended).
		// kind: form (default Owned). Default geometry is 60% of the host client area (min 320x240, capped), centered.
		// Create first, then set size/position separately.
		Window& CreateChildWindow(ChildKind kind = ChildKind::Owned);

		// Destroys a managed child window created by CreateChildWindow.
		// child: silently ignored (idempotent) when not managed by this window; never destroys unowned objects.
		// Destroys immediately; the reference is invalid afterwards, do not touch it.
		void DestroyChildWindow(Window& child);

		// Destroys ALL closed managed child windows at once and returns how many were destroyed.
		// Call once from the HOST's callback to reclaim closed panels that linger after the user closes them.
		// The check is IsClosed(), so it never touches child windows that are still open.
		int DestroyClosedChildWindows();

		// Number of currently managed child windows (including closed but not destroyed).
		int childWindowCount() const;

		// Copy and move are deleted; window identity is unique and the PImpl holds HWND/GL resources.
		Window(const Window&) = delete;             // No copy construction
		Window& operator=(const Window&) = delete;  // No copy assignment
		Window(Window&&) = delete;                  // No move construction
		Window& operator=(Window&&) = delete;       // No move assignment

		// Shows the window and enters the message loop; returns the window exit code (0 = normal close).
		// The loop renders all shown and alive windows every frame; returns when this window is closed.
		// If a child inherited on parent close, the loop continues driving the heir until the last live window closes.
		int exec();

		// Single-step driving: you own the loop; the library does not take the thread.
		// PollEvents() pumps one round and returns; do not mix exec() and PollEvents() on the same window.
		// PollEvents(0) does not sleep, so the caller must pace the loop or it pins a core at 100%.

		// Single-step drive: processes a batch of messages and paints a frame if needed, then returns immediately.
		// waitMs: 0 non-blocking, -1 block until work arrives, n > 0 wait at most n ms. Returns false when the window is closed or quit is requested;
		// the caller must end its loop immediately.
		// First call lazily completes initialization (font faces, render backend, first frame), so it may be slower than later calls.
		bool PollEvents(int waitMs = 0);

		// Whether the caller's loop should end (window closed / quit request received).
		// Simply the negation of PollEvents()'s return value, for `while (!win.ShouldQuit())`.
		bool ShouldQuit() const;

		// Draws one frame immediately (no dirty flags, no pacing).
		// No-op on windows whose rendering was handed away (SetRenderEnabled(false));
		// that window's content is not Kit's to draw (canvases).
		void RenderNow();

		// Real-time frame loop on the calling thread;
		// blocks until the window closes. Each round: onFrame(dt) -> pump messages -> sleep to next beat.
		// fps: 0 = unthrottled (pace set by your Present/vsync);
		// > 0 = throttled, requests 1ms timer resolution until window destruction.
		int RunRealtime(const std::function<void(double)>& onFrame, int fps = 0);

		// Shows the window.
		// Re-shows a hidden window; no effect when already shown.
		void Show();

		// Requests OS-level keyboard focus and raises the window (active window).
		// No-op on platforms without active-window focus; safe when closed.
		void Activate();

		// Closes the window and exits the message loop.
		// Equivalent to clicking the title bar's close button; the window object still exists but no longer processes events.
		void Close();

		// Hides the window (does not exit the message loop).
		// The window stays in memory and can be re-shown via Show(); for temporary hiding.
		void Hide();

		// Enables / disables THIS window's own rendering (default on).
		// Call before the first draw: once the backend exists it stays bound to the HWND;
		// turning off later only stops drawing.
		// When off, no clear, frame collection, Present or backend init; window, message loop, input and geometry remain.
		void SetRenderEnabled(bool on);

		// Whether Kit renders this window (default true; see SetRenderEnabled).
		bool isRenderEnabled() const;

		// Whether the window is closed: true after the user clicks X, Close() is called (native handle destroyed), or the Window object is destructed.
		// Calling Show() / hwnd() / geometry APIs after close is safe: they become silent no-ops or empty returns, with no dead-handle access.
		bool IsClosed() const;

		// Semantic alias for !IsClosed().
		bool IsValid() const { return !IsClosed(); }

		// Client-area size in physical pixels (same space as glViewport and widget coords); use directly, no conversion.
		// w,h: out params; written as 0, 0 when the window is closed.
		void GetClientSize(int& w, int& h) const;

		// Client-area width (single-value convenience for GetClientSize; 0 when closed).
		int width() const;

		// Client-area height (0 when closed).
		int height() const;

		// Sets the client-area size; w,h are clamped to [1, 8192] and frame thickness is added from the current style.
		// Top-level windows re-center in the current monitor work area after resizing;
		// minimized/maximized windows only resize.
		// Child windows (incl. Embedded) only change size, never position;
		/// @note 平台可能钳制（例如超出系统/协议上限的尺寸会被静默截断）：本接口无返回值，
		///       可通过 GetClientSize 读回实际值；发生钳制时会在 stderr 打印一次性提示。
		void SetSize(int w, int h);

		// Moves the window to (x, y), outer-frame top-left, size unchanged.
		// Embedded (WS_CHILD) windows take host client-area coordinates; Owned/Popup take screen coordinates.
		// To move relative to the host client area, use SetPositionRelativeToHost instead.
		void SetPosition(int x, int y);

		// Shrinks the client area to fit all top-level widgets (adaptive size).
		// SetFillWindow() widgets are skipped; call after Show().
		// Does nothing when there are no participating visible widgets.
		void adjustSize();

		// Measures text visual size at layout time using the same glyph metrics as drawing, so sizes match drawn text exactly.
		// utf8: UTF-8 text; font: font description. Returns width/line height/ascent/descent; all zeros before Show().
		// Call only after Show().
		TextMetrics MeasureText(std::string_view utf8, const FontDesc& font,
			float letterSpacing = 0.0f) const;

		// Centers the window in its monitor's work area (outside the taskbar); no effect while minimized/maximized.
		// Child windows are redirected to CenterInHost (host client area) instead of screen-centering.
		// Both names work: screen is screen, host is host.
		void CenterOnScreen();

		// Centers within the HOST CLIENT AREA (child windows only); top-level windows degrade to CenterOnScreen.
		// Size comes from GetClientSize(); position is delivered via SetPositionRelativeToHost, so call SetSize first.
		// Unaffected by SetCenterOnResize; this is an explicit action.
		void CenterInHost();

		// Returns the work area (taskbar excluded, physical pixels) of the monitor this window is on; false if unsupported.
		// On failure returns false and leaves x,y,w,h unchanged, so callers can fall back to host client-area positioning.
		// Repeatably queryable; use this rather than CenterOnScreen(), which is an action, not a query.
		bool GetScreenWorkArea(int& x, int& y, int& w, int& h) const;

		// Client-area origin in SCREEN coordinates, used for cross-window coordinate math.
		// Platforms without a screen concept (drawn stand-ins) always return (0,0).
		void GetClientOrigin(int& x, int& y) const;

		// Whether programmatic resizes (SetSize) also move the window to the work-area center.
		// on: true = center (DEFAULT); false = resize only, position untouched.
		// When off, call CenterOnScreen explicitly to center.
		void SetCenterOnResize(bool on);

		// Whether programmatic resizes also center (default true).
		bool centerOnResize() const;

		// DPI scale factor (96 DPI basis: 1.0 / 1.25 / 1.5 / 2.0 ...); returns 1.0f when the window is closed.
		// Client area is already physical pixels (Per-Monitor V2); use this for DPI-aware layout and pixel alignment.
		// Uses GetDpiForWindow (Win10 1607+), falling back to system DPI on older systems.
		float GetScaleFactor() const;

		// The window's current DPI (96 = 100% scaling, 150% = 144); returns 0 when closed.
		int GetDpi() const;

		// Sets the title bar text; can be called anytime after construction.
		// title is UTF-8 on all platforms (Windows converts to UTF-16 internally).
		void SetTitle(const std::string& title);

		// Requests one redraw (the on-demand redraw entry).
		// Only posts the redraw request into the window queue (InvalidateRect);
		// actual drawing happens in the UI thread's WM_PAINT.
		// Safe to call cross-thread (it only enqueues, never touches GL).
		void RequestRedraw();

		// Present throttling (swap interval): -1 adaptive / 0 never wait for vblank / 1 always.
		// Default -1: no wait if input was seen within 300ms, otherwise wait once;
		// pass 1 explicitly for exclusive fullscreen / compositor-less X11.
		// Independent of SetDriveMode, which only schedules frames by rate.
		void SetSwapInterval(int mode);

		// Schedules a one-shot timed wakeup repaint for self-animating content; request again each frame to keep animating.
		// afterMs: delay from now in ms; 0 or negative wakes on the next loop round.
		// Multiple pending requests keep the earliest deadline; thread-safe enqueue, no GPU touched.
		// Only meaningful in EventDriven mode.
		void RequestFrameWake(int afterMs);

		// Cancels a timed wakeup that has not expired (the undo of RequestFrameWake; no-op when none pending).
		void CancelFrameWake();

		// Library-driven periodic timers: callbacks run on the UI thread in message-loop idle time, never blocking.
		// Callbacks may mutate widgets directly; setters mark dirty and the next frame paints, no RequestRedraw needed.
		// Millisecond precision, no tick catch-up: an overrunning callback restarts timing from now, no stale backlog.

		// Timer task handle (ClearTimer uses it to cancel; 0 = invalid).
		using TimerId = uint64_t;

		// Registers a periodic task on the UI thread every intervalMs (min 1);
		// returns handle for ClearTimer, 0 = not registered.
		// Callbacks may ClearTimer (including themselves);
		// changing the same task's interval inside its callback is unsupported.
		TimerId SetInterval(int intervalMs, std::function<void()> fn);

		// Registers a ONE-SHOT task: runs on the UI thread once after delayMs milliseconds.
		// delayMs: delay (ms); fn: callback (UI thread).
		// Returns the handle (ClearTimer can cancel before it fires); 0 = not registered.
		TimerId SetTimeout(int delayMs, std::function<void()> fn);

		// Cancels a timer task that has not fired yet (periodic tasks stop running once cancelled).
		// id: the handle returned by SetInterval / SetTimeout. Idempotent: unknown ids / already-fired / 0 all fine, no error.
		// May be called from the task's OWN callback (cancelling itself); iteration uses a snapshot.
		void ClearTimer(TimerId id);

		// Posts a function from any thread onto the UI thread; runs exactly once eventually, not immediately.
		// Posts made after the window closed are dropped. Caller must not capture soon-to-dangling references.
		// This function IS thread-safe; SetInterval / SetTimeout / ClearTimer are NOT (UI-thread only).
		void Post(std::function<void()> fn);

		// File drag-drop: zone drop (Widget::SetAcceptFileDrop) accepts only those widgets;
		// window drop (SetOnFileDrop) accepts the whole window.
		// Both can be combined; priority is innermost widget, then window callback.
		// Cursor droppable state is decided only by Kit via Plat::IWindowHost::AcceptsFileDropAt;

		// Opens this window's drag-drop channel (default off; idempotent). on: true = open; false = close.
		// Must be open to receive drops; widget-level SetAcceptFileDrop() opens it automatically.
		// Only controls channel open state, not drop acceptance (see SetOnFileDrop); no-op on unsupported platforms.
		void SetAcceptFileDrop(bool on = true);
		// Whether this window's file drag-drop channel is open.
		bool acceptsFileDrop() const;

		// Window-level drop callback; registering it switches the window to "window drop" mode and auto-opens the channel.
		// cb: receives the dragged absolute paths (UTF-8), at least one. An open channel without a registered callback accepts nowhere.
		// Drop-point priority: innermost drop widget first, then this callback. No Enter/Over/Leave phases;
		// use Kit::FileDropZone for those.
		void SetOnFileDrop(std::function<void(const std::vector<std::string>&)> cb);

		// Widget-to-widget drag and drop (see ZeDragDrop.h). Window drives at most one active drag;
		// Esc cancels it. Cross-window and cross-process drags are not supported.

		/// @brief Whether a widget drag is currently active in this window
		bool IsDragging() const;
		/// @brief Active drag context, or nullptr when no drag is in progress
		const DragContext* ActiveDrag() const;
		/// @brief Cancels the active widget drag (if any); target receives OnDragLeave, no drop fires
		void CancelDrag();
		/// @brief Whether the active drag has a preview (custom painter or widget snapshot)
		bool hasDragPreview() const;
		/// @brief Cursor currently applied to the window (reflects the active drag effect while dragging)
		Cursor activeCursor() const;

		// Native file dialogs

		// Pops the system's native file dialog (synchronous / modal).
		// @return true = user confirmed (out has at least one); false = cancelled / platform unsupported.
		// Unsupported platforms return false and print one stderr line;
		// check Supports(Capability::NativeFileDialog) first to avoid that noise.
		bool ShowFileDialog(const FileDialogDesc& desc, std::vector<std::string>& out);

		// Minimizes to the taskbar.
		void Minimize();

		// Maximizes (restores first when minimized).
		void Maximize();

		// Restores from maximized / minimized to normal size.
		void Restore();

		// Whether the window is currently maximized (restored = false).
		// Reflects the native state; subscribe to SetOnStateChanged for change notifications.
		bool IsMaximized() const;

		// Topmost (true) / cancel topmost (false).
		// Toggling does not steal focus (NOACTIVATE).
		void SetTopmost(bool on);

		// Limits the window's minimum size (client-area pixels, same coordinate system as SetSize); (0, 0) removes the limit.
		// w,h: minimum size.
		// Affects both border dragging (WM_GETMINMAXINFO clamping) and SetSize (clamped when set);
		// no effect on minimized/maximized states.
		void SetMinimumSize(int w, int h);

		// Limits the window's maximum size (client-area pixels); (0, 0) removes it.
		// Only constrains user border dragging and programmatic SetSize; maximize and SetFullscreen are not limited.
		// Aero Snap is not constrained by this limit.
		void SetMaximumSize(int w, int h);

		// Allows (true) / forbids (false) the user resizing by dragging borders.
		// Toggles WS_THICKFRAME + WS_MAXIMIZEBOX; programmatic SetSize is unaffected.
		// If SetMaximizeButtonEnabled(false) was called, SetResizable(true) only adds WS_THICKFRAME and does not revive that button.
		void SetResizable(bool on);

		// Title bar / system buttons (works for drawn and system title bars alike).

		// Shows / hides the system title bar (title text + button area as a whole).
		// visible: true = show (default); false = hide (the window stays border-resizable).
		// While borderless or fullscreen, only state is recorded; it takes effect on exit.
		void SetTitleBarVisible(bool visible);

		// Enables / disables the minimize button.
		// Removing WS_MINIMIZEBOX hides the button and grays out SC_MINIMIZE;
		// WndProc also intercepts SC_MINIMIZE to cover Win+Down, system menu and SendMessage paths.
		// The style bit and the SC_MINIMIZE gate must agree; this API never affects taskbar membership.
		void SetMinimizeButtonEnabled(bool enabled);

		// Enables / disables the maximize button.
		// Shares the WS_MAXIMIZEBOX bit with SetResizable: after this turns it off, SetResizable(true) does not restore the button.
		// ChildKind::Owned child windows default to enabled (matching main windows).
		void SetMaximizeButtonEnabled(bool enabled);

		// Enables / disables the close button (X / Alt+F4 / Close() all become ineffective).
		// After disabling, programmatic Close() is ineffective too;
		// to force destruction, destruct the Window object directly.
		// @param enabled false grays out SC_CLOSE and intercepts HTCLOSE press, SC_CLOSE and WM_CLOSE.
		void SetCloseButtonEnabled(bool enabled);

		// Reads back the enable state of the three title bar buttons (modal takeover / restore needs it).
		bool MinimizeButtonEnabled() const;
		bool MaximizeButtonEnabled() const;
		bool CloseButtonEnabled() const;

		// Enable / disable (the ground truth of real modality)

		// Enables / disables this window; false = disable, true = restore. Idempotent.
		// While disabled the OS blocks mouse/keyboard to this window; owned child windows are unaffected.
		// On restore, foreground activation is handed back to this window. No-op on platforms without enable state.
		void SetEnabled(bool enabled);

		// Whether this window is currently enabled (default true).
		// Platforms without SetEnabled support always return true.
		bool isEnabled() const;

		// Sets the "window closed" callback, fired once when the native window is really gone;
		// cb receives this window, empty clears it.
		// Fires on any close path after IWindowHost::OnNativeClosed; IsClosed() is already true when it fires.
		// Do NOT destroy this window object inside the callback (still on the platform layer's callback stack).
		void SetOnClosed(std::function<void(Window&)> cb);

		// Sets the close-request callback, asked before the window actually closes.
		// cb: parameter is this window; return true to allow the close, false to block it; empty clears it (always allow).
		// X / Alt+F4 / Close() all consult it before the system destroys the window;
		// a disabled window receives no close requests.
		void SetOnCloseRequest(std::function<bool(Window&)> cb);

		// Returns the current close-request hook (empty if none installed).
		// Callers that temporarily take over close confirmation must save this value, install their own hook, then restore it on exit.
		std::function<bool(Window&)> OnCloseRequest() const;

		// Fires when the window's maximized/restore state changes (system menu, WM title-bar double-click, external resize included).
		// cb parameter: true = maximized, false = restored to normal. Empty clears it.
		void SetOnStateChanged(std::function<void(bool maximized)> cb);

		// Fires when the window moves to a monitor with a different DPI (Win32 WM_DPICHANGED).
		// scaleFactor = new DPI / 96.0 (e.g. 1.25 for 120 DPI). Empty clears it.
		// Layout and text-measurement caches are invalidated before the callback runs.
		void SetOnDpiChanged(std::function<void(float scaleFactor)> cb);

		// Widget-scoped state observer: used by built-in chrome (e.g. TitleBar) that must follow the native state.
		// The slot is removed automatically when `owner` is detached/destroyed. Returns a non-zero id, or 0 on failure.
		int AddStateObserver(const Widget& owner, std::function<void(bool maximized)> fn);
		// Removes a state observer by id (no-op for 0 / already removed).
		void RemoveStateObserver(int id);

		// Starts one window drag (companion of a drawn title bar); sends the cursor position as a system caption press
		// (WM_NCLBUTTONDOWN + HTCAPTION) and the system takes over dragging. Call from OnMousePress in your title bar area.
		// No effect while fullscreen / minimized / maximized.
		void StartWindowDrag() const;

		// Sets the window icon from a native icon handle (Windows HICON, passed as void*).
		// hIcon: caller owns and destroys it; nullptr restores the default icon.
		// Windows-only; new code should use SetWindowIcon(path).
		void SetIcon(void* hIcon);

		// Sets the window icon from a file (taskbar / title bar / Alt-Tab).
		// path: UTF-8 icon file path (.ico / .png / .jpg / .bmp; / separators auto-converted to \).
		// Icon handles are owned by this library;
		// replacement and window destruction free the old icon. On failure returns silently, icon unchanged.
		void SetWindowIcon(const std::string& path);

		// Sets the window icon from the executable's icon resources (taskbar / title bar / Alt-Tab).
		// resId: resource ID shared with the .rc file;
		// on non-Windows platforms the bytes must first be registered via Kit::RegisterEmbeddedResource.
		// Missing resource or unregistered ID: one log line, silent return, current icon unchanged.
		void SetWindowIconFromResource(int resId);

		// Whole-window opacity (0.0 fully transparent ~ 1.0 fully opaque).
		// Setting back 1.0 REMOVES the layered attribute underneath - an opaque window should not keep paying composition cost.
		// For fades, call this every frame (pair with RequestRedraw under EventDriven).
		void SetOpacity(float alpha);

		// Mouse click-through: this window stops receiving the mouse; clicks land on the windows below (true = pass through).
		// While pass-through is on, SetOpacity(1.0f) will not strip the layered bit;
		// check Supports(Capability::ClickThrough) for real support.
		// A pass-through window never receives the mouse, so "click to dismiss early" is impossible.
		void SetClickThrough(bool on);

		// Moves the window using HOST CLIENT-AREA coordinates (dependent windows only);
		// on top-level or inherited windows it equals SetPosition.
		// Embedded, Owned and Popup all use this one semantic; callers need not know which kind they built.
		// Same coordinate system as the x/y args of Window(Window&, x, y, ...);
		void SetPositionRelativeToHost(int x, int y);

		// Borderless mode (drawn-title-bar scenarios).
		// Removes the title bar and system frame (switches to WS_POPUP); restoring puts back the complete pre-entry style.
		// Does not record SetFullscreen's style snapshot; when mixing both, exit fullscreen before leaving borderless.
		void SetBorderless(bool on);

		// Enables drag-edge / drag-corner RESIZING in borderless mode (default off); only meaningful while borderless.
		// When on, the platform layer keeps an 8px hit band on all edges / corners and reports it to the system.
		// Harmless for normal windows; auto-inactive while maximized / fullscreen; silent no-op on unsupported platforms.
		void SetBorderlessResizable(bool on);
		// Returns whether borderless resizing is currently enabled; pairs with SetBorderlessResizable.
		bool IsBorderlessResizable() const;

		// Frameless fullscreen (fills the window's monitor, covering the taskbar too).
		// Remembers the original outer-frame position and style on entry, restores them verbatim on exit;
		// re-entering / exiting is idempotent; no effect while minimized.
		void SetFullscreen(bool on);

		// Returns Kit's own fullscreen bit, which SetFullscreen writes and mobile syncs to true at creation.
		// Do not track fullscreen with your own bool: mobile starts fullscreen, so external bookkeeping drifts from Kit.
		// Query this instead of pairing SetFullscreen with separate state.
		bool IsFullscreen() const;

		// Sets whether the window's four corners are rounded.
		// Win32: DWM rounding (Win11+); older systems fall back to a rounded window region.
		// X11: XShape rounded bounding + input region (clicks at the cut corners pass through).
		// Wayland: rounded input + opaque regions (xdg-shell cannot clip painted pixels, so
		// the corners are not visually cut without renderer margins).
		// on: true = rounded; false = square. Call SetBorderless(true) before
		// SetRoundedCorners(true) for borderless windows. Maximized / fullscreen windows
		// stay square until restored. Default off.
		void SetRoundedCorners(bool on);

		// Whether the window currently asks for rounded corners (default false).
		bool IsRoundedCorners() const;

		// Enables / disables the system drop shadow around the window.
		// Win32: DWM shadow; borderless top-level windows borrow WS_THICKFRAME while on
		// (hit testing still reports HTCLIENT unless borderless resizing is enabled).
		// X11: a compositor-blended ARGB shadow window kept directly below the window
		// (needs a running compositing manager; ignored without one).
		// Wayland: xdg-shell provides no server-side shadow, so the request is recorded
		// and reported by IsShadow() but has no visual effect.
		// Wayland / mobile: no-op besides recording the state.
		void SetShadow(bool on);

		// Whether the window currently asks for the system drop shadow.
		bool IsShadow() const;

		// Client-area coordinates of the last mouse event ((-1, -1) if no mouse message ever).
		// Under event-driven mode this reads the cached "last WM_MOUSEMOVE";
		// after a drag takes the cursor out of the window it stays at the edge, not a live global position (use IsMouseButtonDown for live checks).
		void GetMousePosition(int& x, int& y) const;

		// Returns whether the given mouse button is currently pressed;
		// queries physical key state asynchronously, independent of the message stream.
		// On mobile, MouseButton::Left returns whether a finger is touching right now.
		bool IsMouseButtonDown(MouseButton b) const;

		// Auto hover tooltips: widgets only store text via Widget::SetTooltip; the window owns the bubble.
		// On the next position-state recompute the window walks the parent chain for the innermost tip and
		// feeds the internal auto bubble (lazily created, fixed name __zekit_auto_tooltip).

		// How long to hover before the tooltip pops (ms; default 400, <= 0 = immediate).
		// Only affects AUTO tips (Widget::SetTooltip);
		// manual Tooltip::ShowFor always shows immediately, and Tooltip::SetShowDelay governs the Attach path.
		void SetTooltipDelay(int ms);
		int  tooltipDelay() const;

		// Auto-tooltip master switch (default on).
		// Turning it off also dismisses a currently shown bubble; manual Tooltips unaffected.
		void SetTooltipEnabled(bool on);
		bool isTooltipEnabled() const;

		// Platform capability queries: interfaces always exist and are callable;
		// unsupported ones degrade to no-op without crashing.
		// c: capability bits to check (combinable with |; a combination requires ALL). Returns true if live on this platform.
		// Calling an unsupported capability prints one stderr line per interface, so degradation is discoverable without querying.
		bool Supports(Capability c) const;

		// All capabilities of this platform (for one-shot dumps / logs).
		Capability capabilities() const;

		// Shows / hides the on-screen input method (soft keyboard).
		// InputBox already summons/dismisses it on focus/blur; call only for manual takeover. No-op on desktop.
		// on: true = show; false = hide.
		void ShowSoftKeyboard(bool on);

		// Whether the on-screen input method is currently visible.
		// Always false on desktop. Mobile is best-effort: without JNI this returns the last requested state.
		// Do not use it for critical decisions.
		bool IsSoftKeyboardVisible() const;

		// Safe-area insets (notch / rounded corners / gesture bar), logical pixels; mobile-only, always 0 on desktop.
		// Meaningful only when Supports(Capability::SafeArea);
		// reflects physical system-bar footprint, not current visibility.
		// Insets arrive async, so values at construction are often 0; pair with SetOnSafeAreaChanged.
		void GetSafeAreaInsets(float& left, float& top,
			float& right, float& bottom) const;

		// Sets the "safe area changed" callback (mobile); nullptr clears.
		// Android dispatches WindowInsets async, so read once at construction for an initial value, attach this callback, and re-apply margins when it fires.
		// Called on the UI thread inside the message loop; keep it light. Desktop never fires (safe area always 0).
		void SetOnSafeAreaChanged(std::function<void(float, float, float, float)> fn);

		// Client-area height currently occupied by the on-screen input method (logical pixels); 0 = none.
		// The UI uses it for avoidance (lifting the input box above the keyboard). Always 0 on desktop.
		// Android has no JNI path to the exact height, so it is 0;
		// SIZE avoidance still works via adjustResize and the Resize event.
		float softKeyboardHeight() const;

		// Sets the lifecycle callback; nullptr clears it.
		// Mandatory on mobile: persist state in AppLifecycle::Paused, since destructors never run when the process is killed.
		// Called on the UI thread inside the message loop; keep it light and do not re-enter the message loop.
		void SetOnAppLifecycle(std::function<void(AppLifecycle)> fn);

		// Render drive mode: all modes share RenderFrame; only when to draw differs.
		// EventDriven draws on events only (zero CPU idle); OnDemand adds frames while any widget wants animation;
		// Immediate repaints at SetFrameRate always.
		// Call SetFrameRate before selecting OnDemand or Immediate.
		enum class DriveMode {
			EventDriven,   // Event-driven (default): draw only on events, zero CPU when idle
			OnDemand,      // On-demand animation: event-driven + frame-rate scheduling while animating
			Immediate      // Immediate: continuous repaint at frameRate
		};

		// Switches the drive mode.
		// mode: EventDriven (default) / OnDemand / Immediate.
		// The mode is frozen when exec() enters the main loop - call BEFORE exec();
		// changes during a run only take effect at the next exec().
		void SetDriveMode(DriveMode mode);

		// Current drive mode (default EventDriven).
		DriveMode driveMode() const;

		// Sets the frame rate (Immediate's constant rate / OnDemand's animation rate).
		// fps: frames per second (default 60, clamped to a minimum of 1); no effect under EventDriven (no error;
		// takes effect when switching back).
		// The target rate is genuinely honored: the main loop schedules frames on an ALIGNED timeline (frame N at t0 + N/fps) and requests the high-precision system timer while in the frame-paced loop (Win32 = timeBeginPeriod(1)), returning it on exit. Measured 60fps frame-interval stddev ~1.6ms.
		void SetFrameRate(int fps);

		// Currently set target frame rate (default 60).
		int frameRate() const;

		// Debug inspector hotkey for this window (default Key::F12).
		// Pressing it toggles Kit::Inspector; pass Key::None to disable the shortcut.
		// The inspector overlay itself is global (Kit::Inspector::SetEnabled / Toggle).
		void SetInspectorHotkey(Key key);
		Key inspectorHotkey() const;
		// Alias spellings kept for convenience.
		void SetInspectorHotKey(Key key) { SetInspectorHotkey(key); }
		Key inspectorHotKey() const { return inspectorHotkey(); }
		void SetInspectorKey(Key key) { SetInspectorHotkey(key); }
		Key inspectorKey() const { return inspectorHotkey(); }
		void SetInspectorShortcut(Key key) { SetInspectorHotkey(key); }
		Key inspectorShortcut() const { return inspectorHotkey(); }

		// Moves a widget onto the window, which takes over its storage and lifetime; the subtree moves intact.
		// Only call on widgets not yet attached; the argument is moved-from, so use the returned stable reference.
		// Without SetSize, top-level widgets get their natural size at attach and before each frame's render.
		template<class T>
#if defined(__GNUC__) || defined(__clang__)
		__attribute__((noinline))
#endif
		T& AddWidget(T&& w) {
			static_assert(std::is_base_of_v<Widget, std::decay_t<T>>,
				"AddWidget requires a Kit::Widget-derived control");
			static_assert(!std::is_abstract_v<std::decay_t<T>>,
				"AddWidget cannot instantiate an abstract control (did you forget to implement Paint?)");
			using Plain = std::decay_t<T>;                // Strip references: T is T& for lvalue args
			if (rejectAttachWhenClosed(__func__, typeid(Plain)))
				return static_cast<Plain&>(w);
			if (!validateTopLevelIncoming(static_cast<const Widget&>(w)))
				return static_cast<Plain&>(w);
			auto p = std::make_unique<Plain>(std::move(w));   // The library moves internally; callers need not write it
			Plain& ref = *p;
			adoptTop(std::move(p));
			return ref;
		}

		// Detaches a widget from the window (its storage stays with the window until window destruction).
		// Called automatically at widget destruction; manual calls usually unnecessary.
		void RemoveWidget(Widget& widget);

		// Releases any weak pointer the window holds to this widget (hover / pressed / focus)
		// when the widget is being destroyed, so pointer resync cannot touch freed memory.
		void DetachWidget(const Widget& widget);

		// Releases any weak pointer the window holds to a widget inside the given subtree.
		// Called before a whole subtree is torn down, while the parent chain is still valid.
		void DetachSubtree(const Widget& root);

		// Find or replace a widget by objectName; use this to update existing UI from event callbacks.
		// FindWidget returns a reference without ownership;
		// SetWidget replaces a same-name widget in place (old destroyed) or adds it.
		// Neither API affects lifetime; the window owns widget life and death.

		// Finds a top-level widget by identity name.
		// name: the target widget's objectName (an empty string matches nothing).
		// Returns the first top-level widget with objectName == name; nullptr when missing.
		// Only the top-level table is searched;
		template<class T>
		T* FindWidget(const std::string& name) {
			Widget* w = findTopByName(name);        // Non-template bridge: Impl is incomplete in this header
			return dynamic_cast<T*>(w);             // Type mismatch -> nullptr
		}

		// Replaces-or-adds a top-level widget by identity name; empty name degrades to a plain AddWidget add.
		// Returns the in-tree reference (stable). Old same-name widget is destroyed first, never stacked.
		// Names are case-sensitive and type-sensitive: same name but different type does not replace.
		template<class T>
		T& SetWidget(const std::string& name, T&& w) {
			static_assert(std::is_base_of_v<Widget, std::decay_t<T>>,
				"SetWidget requires a Kit::Widget-derived control");
			static_assert(!std::is_abstract_v<std::decay_t<T>>,
				"SetWidget cannot instantiate an abstract control (did you forget to implement Paint?)");
			using Plain = std::decay_t<T>;

			if (rejectAttachWhenClosed(__func__, typeid(Plain)))
				return static_cast<Plain&>(w);
			if (!validateTopLevelIncoming(static_cast<const Widget&>(w)))
				return static_cast<Plain&>(w);

			// Contract: name is the lookup key for the old widget and is also stamped onto the new widget automatically.
			// Otherwise the second SetWidget's findTopByName never finds the previously attached one and degrades to "always add, always stack".
			w.SetObjectName(name);

			// A same-name same-type old widget -> destroy it first, then attach the new one
			// (replace semantics, never stack).
			if (Widget* victim = dynamic_cast<Plain*>(findTopByName(name))) {
				destroyTop(*victim);                    // Old widget and its subtree destroyed (lifetime still the window's)
				return AddWidget(std::move(w));         // The new widget inherits the identity
			}

			// No same-name match (or same name, different type) -> degrade to a plain add
			return AddWidget(std::move(w));
		}

		// Addressable (window level): recursive search / traversal of the whole widget tree.
		// Same as the Widget APIs but starts from all top-level widgets instead of one subtree.
		// Use these to grab any-depth widgets by name without hand-written layer-by-layer paths.

		// Recursively finds the first widget matching an identity name in the whole tree (pre-order).
		// name: the target widget's objectName (an empty string matches nothing).
		// Returns the first matching widget; nullptr when missing.
		template<class T>
		T* FindWidgetDeep(const std::string& name) {
			if (name.empty()) return nullptr;
			std::vector<Widget*> hits;
			forEachTop([&](Widget& top) { top.findDeepCollect(name, hits); });
			for (Widget* w : hits)
				if (T* t = dynamic_cast<T*>(w)) return t;
			return nullptr;
		}

		// Recursively finds all widgets matching an identity name in the whole tree.
		// name: target objectName (empty string returns an empty list); returns every widget matching name and type.
		// Pre-order: top-levels in add order, each subtree pre-order.
		template<class T>
		std::vector<T*> FindAll(const std::string& name) {
			std::vector<T*> out;
			if (name.empty()) return out;
			std::vector<Widget*> hits;
			forEachTop([&](Widget& top) { top.findDeepCollect(name, hits); });
			for (Widget* w : hits)
				if (T* t = dynamic_cast<T*>(w)) out.push_back(t);
			return out;
		}

		// Pre-order traverses ALL widgets in the window (top-levels and their whole subtrees), calling f once per widget.
		// f: callable with signature void(Widget&, int depth); top-level widgets have depth 0.
		// Do NOT add / remove widgets inside f (it invalidates the traversal); collect first, mutate after.
		template<class F>
		void VisitTree(F&& f) {
			forEachTop([&](Widget& top) { top.VisitTree([&](Widget& w, int d) { f(w, d); }); });
		}

		// Replaces this window's entire color scheme and immediately injects it into the whole widget tree (recursive Widget::ApplyTheme).
		// Injection overwrites styles set manually via Set;
		// it does not change dark/light polarity or isFollowingSystemDarkMode().
		// The theme's own polarity (bg luminance) syncs to isDarkMode() and the title bar.
		// Once called, this app theme wins over the automatic system theme
		// (Themes::System): later system-theme refreshes never replace its colors;
		// only its light/dark polarity still follows the system until
		// SetFollowSystemDarkMode(false). Global Kit::style<T> overrides fold on
		// top of this theme as before.
		// Font: an empty Theme::fontFile keeps the system default font
		// (Themes::SystemFont); set Theme::fontFile to force a specific font.
		void SetTheme(const Theme& theme);

		// Switches the theme by name (built-ins plus custom themes registered via Register()).
		// Returns false if the name is not registered; the theme stays as is.
		// Same semantics as SetTheme(const Theme&): takes over the scheme, blocks
		// the automatic system theme, and reinjects the whole tree.
		bool SetThemeByName(const std::string& name);

		// The currently active theme (widgets / drawing read it only).
		const Theme& theme() const;

		// Global per-type style overrides (see ZeGlobalStyle.h); process-wide, every live window re-injects on the spot.
		// RefreshGlobalStyles re-injects this whole window; RefreshWidgetStyle re-injects one subtree.
		// Injection has "start over" semantics: hand-set widget styles are overwritten.

		// Re-folds the global overrides into the active theme and re-injects the whole tree.
		// Call after changing the override table if a window was created before the change.
		// Normally not needed: Set/Patch/Reset already do this for every live window.
		void RefreshGlobalStyles();

		// Re-injects styles for `root` and its subtree, honouring each widget's usesGlobalStyle() flag.
		// Public because Widget::SetUseGlobalStyle needs it; also useful to style a subtree built off-tree.
		void RefreshWidgetStyle(Widget& root);

		// Dark mode follows the system by default: read the preference at startup, re-evaluate on system appearance change, and apply to canvas, title bar and widget styles.
		// Appearance (palette/accent) also comes from the system theme (Themes::System)
		// by default, falling back to Zekit's Light()/Dark() when unavailable.
		// SetTheme takes over the color scheme and blocks the system theme;
		// dark/light polarity still follows the system until SetFollowSystemDarkMode(false).
		// Platform detection differs per OS;

		// Sets whether to follow the system dark mode.
		// follow: true = follow (DEFAULT); false = SetDarkMode decides manually from now on.
		// Turning on refreshes once immediately from current system settings; turning off does not change the current mode.
		void SetFollowSystemDarkMode(bool follow);

		// Whether the system dark mode is currently followed (default true; SetTheme does not change it).
		bool isFollowingSystemDarkMode() const;

		// Manually specifies dark / light mode; dark: true = dark.
		// Disables "follow system": later system changes must not override this choice.
		// Applies to canvas / title bar / widget styles;
		// if SetTheme took over the scheme, switches that scheme's dark/light version.
		void SetDarkMode(bool dark);

		// Whether dark mode is currently active (the canvas's and widgets' actual mode).
		// This is THIS window's current mode;
		// after a manual SetDarkMode it decouples from the system and no longer reflects the system's preference (query SystemPrefersDarkMode()).
		// SetTheme aligns this to the theme's own polarity (bg luminance): a dark theme makes the window dark, title bar included.
		bool isDarkMode() const;

		// One-shot read of system settings: does the system currently prefer dark.
		// Read-only; does not change this window's state. For custom UI (e.g. drawing your own toggle switch).
		static bool SystemPrefersDarkMode();

		// Returns this window's native handle (HWND on Windows, X11 Window as an opaque pointer on Linux).
		// Returns nullptr when the window is not yet created or already closed.
		// The library treats it as opaque and only checks for nullptr; platform API calls belong to the Rhi backends.
		void* hwnd() const;

		// Whether this window is currently the foreground-active window (holds system keyboard focus).
		// Input boxes use it to decide caret drawing / IME activation (stop after Alt+Tab away).
		bool isWindowActive() const;

		// Reports the text caret position for the platform IME to place its composition/candidate windows.
		// x is the caret's left end; lineTop/lineBottom are the caret line's edges (candidate window goes below).
		// Call after caret moves; implementations cache and debounce, so calling every frame is fine.
		void reportImeSpot(float x, float lineTop, float lineBottom);

		// Reads the system clipboard's plain text (UTF-8); returns empty string when absent or unimplemented (not an error).
		// Synchronous: on return content is obtained or known absent;
		// X11 may do one XConvertSelection round trip with a wait cap.
		// Closed window / no platform object returns an empty string (safe).
		std::string GetClipboardText() const;

		// Writes plain text (UTF-8) into the system clipboard, replacing previous content; empty string clears it.
		// On X11 this takes selection ownership and delivers data only on request, so the platform layer must answer
		// SelectionRequest in its event loop or other programs' paste waits until timeout. Closed window: no-op.
		void SetClipboardText(const std::string& utf8);

		// Event filters
		// Filter handle returned by InstallEventFilter, used with RemoveEventFilter;
		// 0 means invalid (never a legal id, sentinel for "not installed").
		using FilterId = std::uint64_t;

		// Installs an event filter that intercepts events before they reach widgets; filters run in install order.
		// filter is non-owning and must not be copied or moved once installed; returns 0 on failure.
		// Idempotent: reinstalling the same filter returns its existing handle.
		FilterId InstallEventFilter(EventFilter& filter);

		// Uninstalls an event filter.
		// id: the handle returned by InstallEventFilter; invalid handles (0 or already removed) have no side effects.
		// Filters auto-uninstall on destruction; manual calls usually unnecessary.
		void RemoveEventFilter(FilterId id);

		// Selects this window's render backend; each window holds its own, independent of others.
		// Must be the first call after construction, before any SetSize / SetPosition / Show, since the default backend irreversibly claims the window.
		// Returns true on success; false on init failure with auto fallback (OpenGL, then Software) and the reason on stderr.
		bool UseRenderer(Rhi::Api api);

		// Swaps this window's renderer for your own implementation (none by default);
		// Kit still handles layout, hit testing, focus, hover, scrolling, IME, animation, theming and fragment caching.
		// Must be called before the first draw;
		// context/swap chain bindings on the HWND are irreversible, so swapping after the backend exists requires rebuilding the window.
		bool UseExternalRenderer(std::shared_ptr<Kit::ICanvasRenderer> renderer);

		// Queries the render backend this window actually uses.
		// Returns the current backend (an Rhi::Api value); after a failed-init fallback, the fallback value.
		// Returns OpenGL (the default) when the window is closed.
		Rhi::Api rendererApi() const;

		// Chooses which GPU renders this window; gpu is the device policy (see Rhi::Gpu).
		// Returns true when the policy is recorded (not necessarily in effect); false when the window is closed.
		// Must be called before backend initialization (after construction, before first Show()/exec()/draw); idempotent.
		// Runtime policy switching is only reliable on the Vulkan backend;
		bool UseGpu(Rhi::Gpu gpu);

		// Sets this window's canvas to a TRANSPARENT background (clear alpha = 0).
		// transparent: true = clear transparent (content primitives still draw with their own alpha);
		// false = opaque (default).
		// Must be set before the backend builds the swap chain (before Show); calling later leaves the window opaque.
		void SetClearAlpha(float alpha);

		// Queries this window's REQUESTED GPU policy.
		// Returns the last value passed to UseGpu (default Rhi::DefaultGpu() = Auto).
		// For the GPU actually in use, use deviceInfo() - the policy is intent, not fact.
		Rhi::Gpu gpuPreference() const;

		// Queries the render device this window actually uses;
		// valid == false when the backend is not ready, the query is unsupported, or the window is closed.
		// Does not trigger backend initialization;
		// after UseRenderer() values are available immediately, otherwise the first completed frame is needed.
		Rhi::DeviceInfo deviceInfo() const;

	private:
		friend struct WindowAccess;   // Lets Zekit.cpp's Impl call Window's private dispatch functions
		friend class EventFilter;     // Lets ~EventFilter unregister itself in reverse
		friend class Widget;          // Lets Widget::requestFocus/clearFocus go through focus
		                              // arbitration (the legal channel for modal widgets - ordinary
		                              // widgets never see those two doors)

		// Schedules exactly one frame without whole-tree invalidation; widget-level redraw requests take this path.
		// @param from initiating widget (null = app/platform side); diagnostics only, no logic depends on it.
		// Private so the "which entry invalidates everything" check has exactly one place.
		void requestFrameOnly(const Widget* from = nullptr);

		// Marks widget positions as changed so hover/cursor state is recomputed once next frame.
		// Only sets a flag; the recompute runs in RenderFrame after all layout settles and before frame collection.
		// Only library geometry paths should call it; apps never need it.
		void requestHoverResync();

		// —— 布局传播去抖（L3）——
		// 登记一个布局容器：其 onLayoutChanged 回调挪到下一帧开始时统一触发。
		// 去重登记（同一节点一帧只发一次）；触发时保持"无 sender 先、带 sender 后"语义。
		// 未挂载窗口的子树不走此路径（保持旧的同步触发）。
		void scheduleLayoutChanged(LayoutBase& lb);

		// 把登记的布局容器从"帧前统一触发"队列中摘除（容器析构时调用，避免悬挂指针）。
		void removeLayoutChanged(LayoutBase& lb);

		// 帧前统一触发所有登记的布局回调；回调里改树会重新登记，循环直到收敛。
		// 仅在 RenderFrame 开头调用（此时无树遍历在途，回调内改树安全）。
		void flushPendingLayoutCallbacks();

		// Recomputes the hovered widget and cursor shape from the cached pointer position (idempotent).
		// Same semantics as dispatchMouseMove edge detection: old hover Leaves first, new hover Enters after, both marked dirty.
		void resyncHover();

		// Invalidates the whole tree's fragment cache (next frame re-runs Paint everywhere).
		// Theme, backend, DPI change and app-side RequestRedraw all go through it;
		// one O(node count) traversal, low-frequency only.
		void invalidateAllPaint();

		// Built-in canvas surface support (internal, reached through WindowAccess).
		void prepareBuiltinCanvasSurface(Rhi::Api api, Rhi::Gpu gpu);
		void setBuiltinCanvasSource(Widget* root, float originX, float originY, const Color4f& clear);
		void clearBuiltinCanvasSource();

		// Texture-compositing support for CanvasView (internal, reached through WindowAccess).
		void* renderImageStoreHandle();
		bool makeRenderContextCurrent();

		// Takes over the widget handed to AddWidget(T&&): attach to table + setOwner + store.
		// Implementation in Zekit.cpp; storage lives in Impl, an incomplete type here.
		void adoptTop(std::unique_ptr<Widget> p);

		// Pushes the focused widget's IME wish (Widget::wantsIme()) to the platform
		// window (enable/disable IME context). Called on focus changes and from
		// Widget::SetImeEnabled when the widget already holds focus.
		void syncPlatformIme();

		// True after Close()/destruction (or while closing): widget-state edits stay allowed,
		// but redraw/layout requests are dropped and new top-level widgets are rejected.
		bool hostUnavailable() const;

		// Logs one DEF_LIFETIME Error and returns true when adding a widget to a closed window.
		bool rejectAttachWhenClosed(const char* what, const std::type_info& childType);

		// Validates a top-level AddWidget/SetWidget source before it is moved into window storage.
		bool validateTopLevelIncoming(const Widget& child);

		// UI 线程契约检查：控件树只能由创建窗口的线程访问；非 UI 线程调用改树入口时
		// 打印一次性告警并在 Debug 下断言。实现 in Zekit.cpp（Impl 完整定义所在处）。
		void checkTreeMutationThread() const;

		// Shows the child window once after the first widget is attached; only effective for CHILD windows.
		// Skipped when the user explicitly Hide()d. Implementation in Zekit.cpp.
		void primeChildDisplay();

		// Actually destroys a top-level widget (with its subtree) and frees its storage
		// (implementation in Zekit.cpp; called by SetWidget's "replace" semantics).
		// Unlike RemoveWidget, which only detaches from the tree, this frees the storage too.
		void destroyTop(Widget& w);

		// Finds the first top-level widget by identity name (type-agnostic); returns nullptr when missing or name empty.
		// Implementation in Zekit.cpp; called by the FindWidget / SetWidget templates.
		Widget* findTopByName(const std::string& name);

		// Calls fn for each top-level widget in order (non-template bridge; implementation in Zekit.cpp).
		// Window's top-level table lives in Impl, so this in-module walk door is needed by FindWidgetDeep / FindAll / VisitTree.
		// The template layer only converts the received Widget& into the user's type; the loop body compiles once.
		void forEachTopImpl(void (*fn)(Widget&, void*), void* ctx);

		// Template wrapper: makes forEachTop(callable) feel like VisitTree.
		template<class F>
		void forEachTop(F&& f) {
			struct Bridge {
				static void Thunk(Widget& w, void* ctx) { (*static_cast<F*>(ctx))(w); }
			};
			forEachTopImpl(&Bridge::Thunk, &f);
		}

		// Translates title bar / min-max button toggles into WS_* style bits bit-wise.
		// Implementation in Zekit.cpp; shared by SetTitleBarVisible & co and the borderless / fullscreen exit paths.
		// Bit-wise add/remove only; never touches SetResizable / SetBorderless's style bits.
		void applyTitleBarStyle();

		// Full injection: recursively applies the current theme to the whole subtree (theme change / dark-mode switch).
		void applyThemeToAll(Widget& w);

		// Conservative injection: themes only widgets the user never SetStyle'd (attach time).
		// Otherwise the "style first, AddWidget later" pattern would be washed out at attach.
		void applyThemeToPristine(Widget& w);

		// Refreshes dark mode from current system settings (follow switch on, or on WM_SETTINGCHANGE).
		// If the user took over the scheme via SetTheme, only the title bar updates, not the theme.
		void refreshDarkModeFromSystem();

		// Applies dark / light to the window title bar (DWM immersive dark; silent failure on old systems).
		void applyTitleBarDarkMode();

		struct Impl;
		std::unique_ptr<Impl> m_impl;

		// Widget drag internals (implemented in Zekit.cpp).
		bool beginWidgetDrag(Widget* source, float x, float y, KeyboardModifiers mods);
		void updateWidgetDrag(float x, float y, KeyboardModifiers mods);
		void resolveWidgetDragTarget(float x, float y);
		void finishWidgetDrag(bool cancelled);
		void abortWidgetDragSilently();
		void syncWidgetDragCursor();
		void tickWidgetDragAutoScroll();
		void paintWidgetDragOverlay(FrameCollector& fc);
		void captureDragPreviewFragment(const Widget& w, void* outFragment);

		// Input dispatch (triggered via WndProc; users never call these directly).
		// Builds a value-semantic event, hit tests the target, then bubbles up the parent chain until a widget returns true (consumed) or the top is reached (dropped).

		// Moves the mouse position, dispatching Enter/Leave when needed, then OnMouseMove.
		void dispatchMouseMove(float x, float y, KeyboardModifiers mods);

		// Dispatches a mouse press (hit test + bubbling).
		void dispatchMousePress(float x, float y, MouseButton button, KeyboardModifiers mods);

		// Dispatches a mouse release (hit test + bubbling; also clears the pressed record).
		void dispatchMouseRelease(float x, float y, MouseButton button, KeyboardModifiers mods);

		// Dispatches the mouse wheel.
		void dispatchMouseWheel(float x, float y, int wheelDelta, KeyboardModifiers mods);

		// Mobile pointers (touch / stylus) confluence with the mouse.
		// Platform sends Plat::EventKind::Pointer* only on mobile; state machine lives in Window::Impl, dispatch lands here.
		// Public header must not expose Plat types; dispatch knows only the public TouchEvent.

		// Dispatches one touch event (hit/capture + bubbling); coordinates already in client space.
		void dispatchTouch(TouchEvent& e);

		// Cancels the current pointer capture.
		// Must NOT go through dispatchMouseRelease, which would register a click;
		// instead remove the pressed state and send OnMouseLeave to clear pressed visuals.
		void cancelPointerCapture();

		// Dispatches key press / release / character input.
		// character is char32_t, not wchar_t: wchar_t is 16 bits on Windows and truncates code points beyond the BMP.
		void dispatchKey(EventType type, Key key, uint32_t virtualKey,
			uint32_t scanCode, bool isRepeat, KeyboardModifiers mods, char32_t ch);

		// Focus arbitration is handled by Window; widgets never grab focus themselves.
		// Clicking a focusable widget focuses it (blank click blurs);
		// keys go only to the focused chain, falling back to broadcast when nothing has focus.
		// Tab cycles to the next focusable widget within the focus chain.

	public:
		// Gives w focus (w == nullptr = clear focus); edge-notifies OnFocusIn/Out.
		// This is the only way to hand out focus: widgets must not grab it themselves
		// (Widget::setFocused is protected and reserved for this call).
		void setFocusedWidget(Widget* w);

		// Returns the current focused widget, or null if it was detached from the tree.
		Widget* focusedWidget() const;

		// Whether keyboard focus rings should be painted right now: true after keyboard
		// input, cleared by a mouse press so click-to-focus never leaves a permanent outline.
		// Widgets query this indirectly through Widget::showsFocusRing(theme).
		bool focusRingVisible() const;

	private:

		// Hit-test convenience entry: finds the topmost widget hit at this point among the window's top-level widgets.
		Widget* hitTestTopmost(float x, float y) const;

		// Clears hover / pressed state when the mouse leaves the window's client area.
		void clearMouseState();

		// Runs mouse events through the filters in order; returns true = intercepted by some filter.
		// ALL filters run (no short-circuit) so observers can coexist.
		bool runMouseFilters(MouseEvent& e);

		// Runs keyboard events through the filters in order; returns true = intercepted by some filter.
		bool runKeyFilters(KeyEvent& e);

		// Runs touch events through the filters in order; returns true = intercepted by some filter.
		bool runTouchFilters(TouchEvent& e);

		// Removes a filter by id (no visibility / logging; called back by ~EventFilter).
		void detachEventFilter(FilterId id);
	};

	// Bridge to Window's private dispatch functions (for Zekit.cpp's internal WndProc only).
	// WndProc is a C-style callback and cannot reach Window's private members;
	// this friend struct funnels "window -> dispatch" into one place.
	// User code should not use this struct.
	struct WindowAccess {
		static void MouseMove(Window& w, float x, float y, KeyboardModifiers m) {
			w.dispatchMouseMove(x, y, m);
		}
		static void MousePress(Window& w, float x, float y, MouseButton b, KeyboardModifiers m) {
			w.dispatchMousePress(x, y, b, m);
		}
		static void MouseRelease(Window& w, float x, float y, MouseButton b, KeyboardModifiers m) {
			w.dispatchMouseRelease(x, y, b, m);
		}
		static void MouseWheel(Window& w, float x, float y, int d, KeyboardModifiers m) {
			w.dispatchMouseWheel(x, y, d, m);
		}
		static void Key(Window& w, EventType t, Key k, uint32_t vk,
			uint32_t sc, bool rep, KeyboardModifiers m, char32_t ch) {
			w.dispatchKey(t, k, vk, sc, rep, m, ch);
		}
		static void ClearMouse(Window& w) { w.clearMouseState(); }

		// Recomputes hover / cursor shape from the cached pointer position; call once per frame.
		static void ResyncHover(Window& w) { w.resyncHover(); }
		// Hit test helper used by the built-in inspector picker.
		static Widget* HitTest(Window& w, float x, float y) { return w.hitTestTopmost(x, y); }
		static void Touch(Window& w, TouchEvent& e) { w.dispatchTouch(e); }
		static void CancelPointerCapture(Window& w) { w.cancelPointerCapture(); }

		// True while this window is inside its own RenderFrame (UI thread only).
		static bool IsInFrame(const Window& w);

		// —— 布局传播去抖（L3）的窗口侧通道（与上同理的内部桥）——
		// 经传播上下文（O(1) 窗口定位）直达，替代每层 window() 链查找。
		static void RequestFrameOnly(Window& w, const Widget* from) { w.requestFrameOnly(from); }
		static void RequestHoverResync(Window& w) { w.requestHoverResync(); }
		static void ScheduleLayoutChanged(Window& w, LayoutBase& lb) { w.scheduleLayoutChanged(lb); }
		static void RemoveLayoutChanged(Window& w, LayoutBase& lb) { w.removeLayoutChanged(lb); }

		// Built-in canvas surface internal bridge.
		static void PrepareBuiltinCanvasSurface(Window& w, Rhi::Api api, Rhi::Gpu gpu) {
			w.prepareBuiltinCanvasSurface(api, gpu);
		}
		static void SetBuiltinCanvasSource(Window& w, Widget* root, float ox, float oy,
			const Color4f& clear) {
			w.setBuiltinCanvasSource(root, ox, oy, clear);
		}
		static void ClearBuiltinCanvasSource(Window& w) { w.clearBuiltinCanvasSource(); }
		static void* RenderImageStore(Window& w) { return w.renderImageStoreHandle(); }
		static bool MakeRenderContextCurrent(Window& w) { return w.makeRenderContextCurrent(); }
	};

	// =====================================================================
	// Kit::Screen - monitor geometry (NO window instance needed)
	// =====================================================================
	// Process-level screen inventory;
	namespace Screen {

		// One monitor's geometry (physical pixels).
		struct Display {
			int x = 0;              // Monitor top-left (virtual-desktop coordinates; secondary
			                        // screens left of the primary are negative)
			int y = 0;
			int width = 0;          // Full monitor size (including the strip the taskbar occupies)
			int height = 0;

			int workX = 0;          // Work-area top-left
			int workY = 0;
			int workWidth = 0;      // Work-area size (taskbar / Dock EXCLUDED - where windows can live)
			int workHeight = 0;

			bool primary = false;   // Whether this is the primary monitor (the one with the taskbar)
		};

		// The primary monitor's geometry.
		// out: the result written back; left UNCHANGED on failure.
		// Returns true = got it; false = not implemented on this platform (or on X11 no window has been created yet).
		bool Primary(Display& out);

		// The number of all monitors.
		// Returns the count; 0 = enumeration unsupported on this platform.
		// Single-screen platforms (like the X11 implementation) return 1.
		int Count();

		// Enumerates all monitors.
		// out: result array (may be nullptr, which only counts); maxCount: array capacity.
		// Returns the TRUE total (may exceed maxCount; only the first maxCount entries were written).
		int List(Display* out, int maxCount);

		// Shortcut for the primary monitor's WORK AREA (the most common query).
		// x,y,w,h: the work-area rect. Returns true = got it.
		// Shares its implementation with Primary().
		bool PrimaryWorkArea(int& x, int& y, int& w, int& h);

	} // namespace Screen
}

// Aggregated widget header: Markdown rich-document control.
#include "ZeMarkdownUI.h"

// Application entry helpers (ZEKIT_GUI_APP / ZEKIT_CONSOLE_APP / Kit::RunApp).
// Included last: ZeApp.h includes this header when used standalone.
#include "ZeApp.h"