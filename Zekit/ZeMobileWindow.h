#pragma once
// ZeMobileWindow.h: shared mobile abstraction layer (Android / iOS, one copy).
// MobileWindow implements Plat::IWindow and delegates to IMobileBackend;
// this .cpp uses no platform macros and compiles on all platforms.
// Platform-specific code belongs only in IMobileBackend implementations;

#include "ZePlatformWindow.h"

#include <memory>
#include <string>

namespace Plat {

	// Capability baseline shared by mobile platforms and deliverable with pure NDK.
	// Adapters start from it and adjust per reality; InputIme/ImeSpot, SafeArea, Clipboard and InputHover are excluded.
	// Do not set InputIme without a JNI InputConnection, or InputBox waits forever for an ImeCompose.
	inline constexpr Cap kMobileBaseCapabilities =
		Cap::Fullscreen |                                   // Downgraded to "hide system bars".
		Cap::InputTouch | Cap::InputMultiTouch |
		Cap::InputKeyboard | Cap::InputOnScreenKeyboard |
		Cap::AppLifecycle |
		Cap::SystemDarkMode;

	// Mobile event vocabulary: the only data channel shared by Android / iOS.
	// MobileEvent is a literal translation of the native event; adapters produce only MobileEvent.
	// MobileWindow translates MobileEvent into Plat::Event.
	enum class MobileEventKind : uint32_t {
		None = 0,

		// Touch events are multi-pointer: one native event may carry any number of fingers.
		TouchBegin,     // A pointer went down.
		TouchMove,      // A pointer moved.
		TouchEnd,       // A pointer lifted.
		TouchCancel,    // The whole gesture was stolen by the system.

		// ---- Native surface carrying the window ----
		// New surface handed to us (Android: APP_CMD_INIT_WINDOW);
		// rendering may start, but every GPU resource bound to the old surface is now invalid.
		// SurfaceReady
		SurfaceReady,
		// The surface is gone (Android: APP_CMD_TERM_WINDOW) - stop drawing.
		SurfaceLost,

		// ---- Size / configuration ----
		Resized,          // Content area size changed (rotation / keyboard intrusion / split screen).
		ConfigChanged,    // Dark mode, font scale, language, etc.

		// ---- Soft keyboard ----
		SoftKeyboardShown,
		SoftKeyboardHidden,

		// ---- Lifecycle ----
		AppResumed,
		AppPaused,
		AppLowMemory,
		AppTerminating,

		// ---- Focus ----
		FocusGained,
		FocusLost,

		// ---- Keys (physical keyboard AND soft keyboard both take this path) ----
		// Under the pure-NDK path the soft keyboard is not IME composition: each character arrives as a key press in AInputQueue (with unicodeChar).
		// Same event group as the physical keyboard, different source.
		KeyDown,
		KeyUp,
		// Pure character input (post-IME / post-case) - maps to Plat::EventKind::CharInput.
		// Versus KeyDown: KeyDown reports which key was pressed, this reports which character came out.
		// One physical press usually emits both.
		TextInput,

		// ---- Quit ----
		// The system asks the process to shut down (Android: android_app::destroyRequested).
		QuitRequested,
	};

	// A coordinate snapshot of one finger (or stylus).
	// Coordinates are logical pixels (dp), not physical; see IMobileBackend::QuerySurface for the two coordinate systems.
	struct MobileTouchPoint {
		uint32_t id = 0;      // Platform pointer id (Android: finger index, reused after lifting).
		float    x = 0.0f;
		float    y = 0.0f;
	};

	// One mobile native event (literal translation, no Kit decisions yet).
	struct MobileEvent {
		MobileEventKind kind = MobileEventKind::None;

		// Pointers pressed simultaneously (filled only for Touch* events).
		// 10 = Android's de facto limit for simultaneous touch points.
		static constexpr uint32_t kMaxPointers = 10;
		uint32_t         pointerCount = 0;
		MobileTouchPoint pointers[kMaxPointers]{};
		// Index in pointers[] of the finger that changed in this event; decodes Android's ACTION_POINTER_DOWN/UP.
		// For ACTION_MOVE several may move at once; index 0 is fine since the snapshot has all of them.
		uint32_t         changedIndex = 0;

		// Content area size (pixels) - filled only for Resized / SurfaceReady.
		int   width = 0;
		int   height = 0;
		// Soft keyboard height (pixels) - filled only for SoftKeyboard*, 0 = hidden.
		int   keyboardHeight = 0;

		// Semantic key (Kit::Key numbering), used only by KeyDown/KeyUp/TextInput.
		// The platform adapter must translate raw codes (AKEYCODE_*, UIKeyboardHIDUsage) into it;
		// MobileWindow does no translation.
		uint32_t key = 0;
		// Platform raw key code (escape hatch; Android = AKEYCODE_*).
		uint32_t rawKeyCode = 0;
		// Character produced by the key (UTF-32 code point; 0 = none).
		uint32_t unicodeChar = 0;
		// Modifier bits (already translated by the adapter into Plat::Modifiers).
		Modifiers mods = Modifiers::None;
		bool     isRepeat = false;
	};

	// Platform adapter: each mobile platform implements only this interface.
	// Carries native data only;
	// all capability and degradation decisions live in MobileWindow, so the adapter must contain no business judgment.
	class IMobileBackend {
	public:
		virtual ~IMobileBackend() = default;

		// The capability set this adapter can actually deliver.
		// Start from kMobileBaseCapabilities (the pure-NDK shared set) and adjust per this platform's reality.
		// Report a capability only if it truly works; claiming support that returns 0 causes undebuggable caller failures.
		virtual Cap MobileCapabilities() const = 0;

		// ---- Window and surface ----

		// Fetches the native surface handle and PHYSICAL pixel size of the surface currently carrying the window.
		// Returns false when no surface is available (before INIT_WINDOW or after TERM_WINDOW); do NOT cache the handle.
		// Reports PHYSICAL pixels; MobileEvent and GetClientSize use LOGICAL pixels (dp). Do not mix the two.
		virtual bool QuerySurface(void*& nativeSurface, int& widthPx, int& heightPx) = 0;

		// ---- Event pump ----

		// Pops one native event and translates it literally into a MobileEvent.
		// Returns true when an event was popped, false when the queue is empty.
		// The only entry of the message pump; must not block (timeout is WaitMobileEvents' job).
		virtual bool PollMobileEvent(MobileEvent& out) = 0;

		// Blocks until a native event arrives or the timeout expires.
		// timeoutMs < 0 = wait forever; >= 0 = wait at most that long.
		virtual void WaitMobileEvents(int timeoutMs) = 0;

		// Pushes "time to quit" into the event queue (for in-process quit requests).
		// Maps to Android's ALooper_wake plus a self-posted event.
		virtual void WakeEventLoop() = 0;

		// ---- Soft keyboard ----
		virtual void ShowSoftKeyboard(bool on) = 0;
		virtual bool IsSoftKeyboardVisible() const = 0;

		// ---- Display info ----
		// Display density (1.0 = mdpi/160dpi; Android = dpi/160, iOS = scale).
		virtual float Density() const = 0;

		// Sets the window background color before the first frame (ARGB 0xRRGGBB, no alpha).
		// Must be called before the first frame to avoid a flash of the default background; default impl is a no-op.
		virtual void SetWindowBackground(unsigned int /*rgb*/) {}
		// Safe area insets (notch / rounded corners / gesture bar), logical pixels.
		virtual void GetSafeAreaInsets(float& left, float& top,
			float& right, float& bottom) const = 0;

		// ---- Lifecycle / focus ----
		virtual bool HasFocus() const = 0;
		// Requests the whole app to quit (Android = ANativeActivity_finish).
		virtual void RequestAppQuit() = 0;

		// ---- System preferences ----
		virtual bool SystemPrefersDark() const = 0;

		// ---- Fullscreen / immersive (optional) ----
		// Hides / restores the system bars (status bar + navigation bar);
		// defaults to false (bars visible), matching Android app convention.
		// SetImmersive is the mobile equivalent of desktop SetFullscreen.
		virtual void SetImmersive(bool on) { (void)on; }
		virtual bool IsImmersive() const { return false; }

		// Light/dark of system bar icons (follows the app theme).
		// dark true = dark theme, so icons must be light; false = light theme, icons dark.
		// Unwired platforms fall back to system-decided icon colors.
		virtual void SetDarkSystemBar(bool dark) { (void)dark; }

		// ---- Clipboard (optional) ----
		// Not supported by default: Android needs JNI (ClipboardManager), iOS uses UIPasteboard.
		// Unwired platforms return empty text, consistent with Plat::IWindow::GetClipboardText.
		virtual std::string GetClipboardText() { return std::string(); }
		virtual void SetClipboardText(const std::string&) {}

		// ---- Keep screen on (optional) ----
		virtual void SetKeepScreenOn(bool on) { (void)on; }

		// Mobile landing points of desktop semantics (internal, not for apps).
		// Default impls are empty, so unimplemented platforms make the desktop API a silent no-op.
		// Generalizes the SetFullscreen -> SetImmersive and SetDarkTitleBar -> SetDarkSystemBar pattern.

		// Requests the app to move to the background (desktop Minimize).
		// Android = Activity.moveTaskToBack(true); the app stays in recent tasks and is not killed.
		// Call only from the UI thread.
		virtual void RequestAppMoveToBack() {}

		// Sets the Activity / app title (desktop SetTitle).
		// utf8: title (UTF-8). Android = Activity.setTitle(...), shown in the recent-tasks list and system-level dialogs.
		// No window title bar on mobile, but "what the app is called" still matters.
		virtual void SetActivityTitle(const std::string& utf8) { (void)utf8; }

		// Sets the window alpha (desktop SetOpacity), 0.0 transparent to 1.0 opaque.
		// Not all platforms support it; the default impl is a silent no-op.
		virtual void SetWindowAlpha(float alpha) { (void)alpha; }
	};

	// Mobile implementation of IWindow: translates IMobileBackend native events into Plat::Event.
	// Desktop-only calls map to a mobile equivalent (SetFullscreen -> SetImmersive) or are silent no-ops.
	// Downgrades never report, diagnose, or log; callers must not rely on Supports() to detect them.
	class MobileWindow final : public IWindow {
	public:
		// Takes ownership of a platform adapter. backend must not be nullptr.
		explicit MobileWindow(IMobileBackend* backend);
		~MobileWindow() override;

		MobileWindow(const MobileWindow&) = delete;
		MobileWindow& operator=(const MobileWindow&) = delete;

		Cap Capabilities() const override;

		// Mobile is always "buildable a bit later": the system delivers the surface asynchronously.
		// RenderBackendPending() returns true so a failed backend build at Show() time is normal sequencing.
		// Kit must not give up on drawing forever.
		bool RenderBackendPending() const override { return true; }

		bool Create(const WindowDesc& desc, IWindowHost& host) override;

		void Show() override;
		void Hide() override;
		void Destroy() override;

		bool PollEvent() override;
		void WaitEvents(int timeoutMs) override;
		int  ExitCode() const override;

		void GetClientSize(int& w, int& h) const override;
		void SetClientSize(int w, int h) override;
		void SetPosition(int x, int y) override;
		void CenterOnScreen() override;
		void SetCenterOnResize(bool on) override;
		void SetSizeLimits(int minW, int minH, int maxW, int maxH) override;

		float ScaleFactor() const override;
		int   Dpi() const override;

		// Render scale = density (e.g. 3.5): logical unit = dp, physical pixel = dp * density.
		// Must be the exact inverse of GetClientSize()'s conversion (physical / density);
		// both must draw from the same source (IMobileBackend::Density()) or glyphs and UI geometry will misalign.
		float RenderScale() const override;

		// A mobile window is born with the system bars visible (platform convention).
		// Only seeds Kit's m_fullscreen initial value; returns false ("not born fullscreen").
		bool StartsImmersive() const override;

		void Minimize() override;
		void Maximize() override;
		void Restore() override;
		bool IsMinimized() const override;
		bool IsMaximized() const override;
		void SetTopmost(bool on) override;

		void SetResizable(bool on) override;
		void SetFullscreen(bool on) override;
		void SetBorderless(bool on) override;
		void ApplyTitleBar(bool titleBarVisible,
			bool minBtn, bool maxBtn, bool closeBtn) override;
		void SetIconFromFile(const std::string& utf8Path) override;
		void SetIconFromResource(int resId) override;
		void SetIconFromHandle(void* hIcon) override;
		void SetOpacity(float alpha) override;
		void SetDarkTitleBar(bool dark) override;
		void SetBackdropColor(unsigned int rgb) override;

		std::string GetClipboardText() override;
		void        SetClipboardText(const std::string& utf8) override;

		void SetImeSpot(float x, float lineTop, float lineBottom) override;
		void ShowSoftKeyboard(bool on) override;
		bool IsSoftKeyboardVisible() const override;
		void GetSafeAreaInsets(float& left, float& top,
			float& right, float& bottom) const override;

		void SetTitle(const std::string& utf8) override;
		bool IsClosed() const override;
		bool IsActive() const override;
		void RequestRedraw() override;
		void RequestWakeup(int afterMs) override;
		void CancelWakeup() override;
		void SetTimerPrecision(bool on) override;
		void PostClose() override;
		void RequestQuit(int exitCode) override;

		void StartWindowDrag() override;
		bool IsMouseButtonDown(MouseButton b) const override;

		void* NativeHandle() const override;

	private:
		struct Impl;
		std::unique_ptr<Impl> m_impl;
	};

} // namespace Plat
