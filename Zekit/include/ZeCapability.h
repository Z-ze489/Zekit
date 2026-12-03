#pragma once
// Platform capability bits shared by Kit::Window::Supports() and Plat::IWindow::Capabilities().
// Namespace is Kit; the internal Plat layer aliases it.
// Add a bit only for a platform difference, not for features every platform has.

#include <cstdint>

namespace Kit {

	// Platform capability bits (combinable with `|`).
	// Bit set: capability is delivered on this platform. Bit clear: interface is a safe no-op that logs one note to stderr.
	// Query with Supports() instead of `#ifdef`.
	enum class Capability : uint64_t {
		None = 0,

		// ---- Window geometry ----
		WindowPosition = 1ull << 0,   // Can place the window at a screen coordinate
		WindowResize   = 1ull << 1,   // Can change the client area size from code
		WindowCenter   = 1ull << 2,   // Can center in the work area (resize centers too)

		// ---- Window state ----
		WindowMinimize = 1ull << 3,
		WindowMaximize = 1ull << 4,
		WindowTopmost  = 1ull << 5,
		WindowOpacity  = 1ull << 6,   // Whole-window opacity (layered/composited)

		// ---- Decoration ----
		WindowTitle    = 1ull << 7,   // Has a visible title concept
		WindowIcon     = 1ull << 8,   // Has a window icon concept (taskbar / Alt-Tab)
		TitleBar       = 1ull << 9,   // System title bar show/hide and system buttons
		Borderless     = 1ull << 10,
		WindowDrag     = 1ull << 11,  // System-handled drag (for custom title bars)
		Fullscreen     = 1ull << 12,
		DarkTitleBar   = 1ull << 13,  // Title bar can follow light/dark mode

		// ---- Input: pointer ----
		InputMouse     = 1ull << 14,  // Has a mouse (including buttons)
		InputWheel     = 1ull << 15,  // Has a wheel / scroll delta
		InputHover     = 1ull << 16,  // Has hover (Move fires with a still pointer)
		InputPen       = 1ull << 17,  // Has a stylus

		// ---- Input: touch ----
		InputTouch     = 1ull << 18,  // Has touch (single finger)
		InputMultiTouch= 1ull << 19,  // Reports several fingers at once (with pointerId)

		// ---- Input: keyboard and IME ----
		InputKeyboard  = 1ull << 20,  // Has a physical keyboard (built-in or external)
		InputIme       = 1ull << 21,  // Has IME composition (preedit string / candidates)
		InputOnScreenKeyboard = 1ull << 22,  // Has an on-screen keyboard that can be raised/dismissed
		ImeSpot        = 1ull << 23,  // Can tell the IME where the caret is (candidate placement)

		// ---- Misc ----
		Clipboard      = 1ull << 24,
		SystemDarkMode = 1ull << 25,  // Can read the system light/dark preference
		AppLifecycle   = 1ull << 26,  // Receives foreground/background/low-memory/terminate notices
		SafeArea       = 1ull << 27,  // Has notch/rounded corners/gesture bar; needs insets

		// ---- Window structure ----
		// Set: Kit::Window(parent,...) creates a real OS child window (Win32/X11);
		// clear: a library-internal renderer surrogate (Android/Harmony).
		// Same interface either way;
		ChildWindow    = 1ull << 28,

		// Borderless dependent window (popups: modal dialogs, drawers, message boxes).
		// `ChildWindow` = dependent window with system decoration, `PopupWindow` = without it, positioned relative to the host and drawn by the library.
		// Win32 delivers it (`WS_POPUP` + `WS_EX_TOOLWINDOW` + `WS_EX_NOACTIVATE`); X11 does not claim it yet;
		// mobile degrades to an in-canvas overlay.
		PopupWindow    = 1ull << 29,

		// Mouse click-through for the whole window: clicks land on the window below, for one-way hints (toasts, corner badges).
		// Widget-level `HitTest` cannot do this, because a native window still captures the mouse inside its rect.
		// Win32 only: `WS_EX_TRANSPARENT` with `WS_EX_LAYERED` (X11 would need `XShape` input shapes).
		ClickThrough   = 1ull << 30,

		// Accepting files dragged in from outside the window (drop target); in-window drags are pure library math.
		// File drops must be delivered by the OS (Win32 IDropTarget/WM_DROPFILES, X11 XDND, mobile share/drop entry points).
		// Two levels, both promised: full (Enter/Over/Leave/Drop) and degraded (Drop only). X11 does not claim it yet.
		FileDrop       = 1ull << 31,

		// Native system file open/save/directory dialogs. Without it, `Kit::FileDialog::Show*()` returns false and logs one line to stderr
		// instead of failing silently. Not reimplemented in-library: most of the value is OS integration, and that is the app's product choice.
		NativeFileDialog = 1ull << 32,

		// Per-pixel transparency (only drawn pixels are visible);
		// required for native popup windows for tooltips, dropdowns, drawers, menus and toasts.
		// Windows: `WS_EX_NOREDIRECTIONBITMAP` + composition swap chain (D3D12 only). X11: 32-bit ARGB visual plus a running compositor.
		// On X11 without a compositor the window paints black, so this bit must be 0 there.
		PerPixelTransparent = 1ull << 33,
	};

	inline constexpr Capability operator|(Capability a, Capability b) {
		return static_cast<Capability>(
			static_cast<uint64_t>(a) | static_cast<uint64_t>(b));
	}
	inline constexpr Capability operator&(Capability a, Capability b) {
		return static_cast<Capability>(
			static_cast<uint64_t>(a) & static_cast<uint64_t>(b));
	}
	inline constexpr Capability& operator|=(Capability& a, Capability b) { a = a | b; return a; }
	inline constexpr Capability& operator&=(Capability& a, Capability b) { a = a & b; return a; }

	// Capability query: `Has(caps, Capability::InputTouch)`.
	inline constexpr bool Has(Capability v, Capability bit) {
		return (static_cast<uint64_t>(v) & static_cast<uint64_t>(bit)) != 0;
	}

	// Whether `v` fully contains every bit of `bits` (`Supports(a|b)` semantics).
	inline constexpr bool HasAll(Capability v, Capability bits) {
		return (static_cast<uint64_t>(v) & static_cast<uint64_t>(bits))
			== static_cast<uint64_t>(bits);
	}

	// Clear the given bits: `Cleared(caps, Capability::SafeArea)`.
	// Named because `enum class` cannot be negated directly (`caps & ~Cap::X` does not compile).
	// Platform adapters use it to strip bits they cannot deliver from a baseline set.
	inline constexpr Capability Cleared(Capability v, Capability bits) {
		return static_cast<Capability>(
			static_cast<uint64_t>(v) & ~static_cast<uint64_t>(bits));
	}

	// Full capability set for desktop platforms with real movable windows (Win32 / X11), including native child windows.
	// One constant shared by both backends; a platform with real exceptions clears bits in its own `Capabilities()`.
	inline constexpr Capability kDesktopCapabilities =
		Capability::WindowPosition | Capability::WindowResize | Capability::WindowCenter |
		Capability::WindowMinimize | Capability::WindowMaximize |
		Capability::WindowTopmost | Capability::WindowOpacity |
		Capability::WindowTitle | Capability::WindowIcon | Capability::TitleBar |
		Capability::Borderless | Capability::WindowDrag | Capability::Fullscreen |
		Capability::DarkTitleBar |
		Capability::InputMouse | Capability::InputWheel | Capability::InputHover |
		Capability::InputPen | Capability::InputTouch | Capability::InputMultiTouch |
		Capability::InputKeyboard | Capability::InputIme | Capability::ImeSpot |
		Capability::Clipboard | Capability::SystemDarkMode |
		Capability::ChildWindow;

} // namespace Kit
