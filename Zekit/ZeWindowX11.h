#pragma once

// Plat::X11Window -- window implementation for the Linux (X11 / Xlib) platform.
// Compiled only on Linux; holds Display*/Window/XIC inside Impl so no Xlib types leak into this header.
// @brief Native window wrapper; including this header does not pollute the caller's macro environment.

#include "ZePlatformWindow.h"
#include <memory>

namespace Plat {

	class X11Window final : public IWindow {
	public:
		X11Window();
		~X11Window() override;

		X11Window(const X11Window&) = delete;
		X11Window& operator=(const X11Window&) = delete;

		bool Create(const WindowDesc& desc, IWindowHost& host) override;

  /// @brief X11 capability set: full desktop set plus PopupWindow, ClickThrough and PerPixelTransparent.
  /// PerPixelTransparent is set at runtime only when a compositor exists; without one an ARGB window paints black.
  /// ChildWindow is set because Create handles WindowDesc::parent via the XCreateWindow child path.
		Cap Capabilities() const override;

		void Show() override;
		void Hide() override;
		void Destroy() override;
		void Activate() override;

		bool PollEvent() override;
		void WaitEvents(int timeoutMs) override;
		int  ExitCode() const override;

		void GetClientSize(int& w, int& h) const override;
		bool CachedClientSize(int& w, int& h) const override;
		void SetClientSize(int w, int h) override;
		void SetCenterOnResize(bool on) override;
		void SetPosition(int x, int y) override;
		void SetPositionRelativeToHost(int x, int y) override;
		void CenterOnScreen() override;
  /// @brief Removes WM_TRANSIENT_FOR, promoting a dependent window to an independent top-level window (child windows inherit from the host)
  /// @note `Owned` / `Free` can be released; `Child` (X child window) and `Popup` return false.
		bool ReleaseFromHost() override;

		float ScaleFactor() const override;
		int   Dpi() const override;

		void Minimize() override;
		void Maximize() override;
		void Restore() override;
		bool IsMinimized() const override;
		bool IsMaximized() const override;
		void SetTopmost(bool on) override;

		void SetResizable(bool on) override;
		void SetSizeLimits(int minW, int minH, int maxW, int maxH) override;
		void SetFullscreen(bool on) override;
		void SetBorderless(bool on) override;
  /// @brief Enables edge/corner resizing for a borderless window (8px hit band, client-driven via _NET_WM_MOVERESIZE)
		void SetBorderlessResizable(bool on) override;
  /// @brief Returns whether borderless edge resizing is enabled
		bool IsBorderlessResizable() const override;
  /// @brief Rounded window corners via XShape (bounding + input shape; clicks pass through the cut corners)
		void SetRoundedCorners(bool on) override;
		bool IsRoundedCorners() const override;
  /// @brief Soft drop shadow drawn by a compositor-backed ARGB helper window below this window
		void SetShadow(bool on) override;
		bool IsShadow() const override;
		void ApplyTitleBar(bool titleBarVisible,
			bool minBtn, bool maxBtn, bool closeBtn) override;
		void SetIconFromFile(const std::string& utf8Path) override;
		void SetIconFromResource(int resId) override;
		void SetIconFromHandle(void* hIcon) override;
		void SetOpacity(float alpha) override;
  /// @brief Per-pixel transparency (X11 = 32-bit ARGB visual;
  /// effective only at window creation, see the note in the implementation)
		void SetPerPixelTransparent(bool on) override;
  /// @brief Mouse click-through for the whole window (XShape input shape set empty, clicks fall through to the window below)
		void SetClickThrough(bool on) override;
  /// @brief Mouse cursor (X11 cursor font; mapping in the table in the implementation)
		void SetMouseCursor(Kit::Cursor c) override;
  /// @brief Screen work area (`_NET_WORKAREA` / `_NET_CURRENT_DESKTOP`; falls back to the full screen if unreadable)
		bool GetScreenWorkArea(int& x, int& y, int& w, int& h) const override;
  /// @brief Client area origin -> absolute screen coordinates (asks the server via XTranslateCoordinates)
		void ClientOriginToScreen(int& x, int& y) const override;
  /// @brief Edges occupied by window decorations (`_NET_FRAME_EXTENTS`; 0 if the WM does not provide it)
		void GetFrameInsets(int& left, int& top, int& right, int& bottom) const override;
  /// @brief Enables / disables the whole window;
  /// when disabled, the platform layer drops mouse and keyboard events directly.
		void SetEnabled(bool on) override;
		void SetDarkTitleBar(bool dark) override;
		void SetBackdropColor(unsigned int rgb) override;
		void SetImeSpot(float x, float lineTop, float lineBottom) override;
		void SetImeEnabled(bool on) override;

  // ---- Clipboard (X11 Selection protocol; see implementation notes in ZeWindowX11.cpp) ----
		std::string GetClipboardText() override;
		void        SetClipboardText(const std::string& utf8) override;

		void SetTitle(const std::string& utf8) override;
		bool IsClosed() const override;
		bool IsActive() const override;
		void RequestRedraw() override;
		void RequestWakeup(int afterMs) override;
		void CancelWakeup() override;
		void PostWake() override;
		void SetTimerPrecision(bool on) override;
		void PostClose() override;

		void RequestQuit(int exitCode) override;

		void StartWindowDrag() override;
		bool IsMouseButtonDown(MouseButton b) const override;

  // ---- File drag and drop (XDND) / file dialog (external dialog program) ----
  // These were previously unimplemented on X11 (base class default = do nothing), so FileDropZone did not react to a drop and FileDialog did nothing when clicked.
		void SetAcceptFileDrop(bool on) override;
		bool ShowFileDialog(const FileDialogDesc& desc,
			std::vector<std::string>& out) override;

		void* NativeHandle() const override;

	private:
		struct Impl;
		std::unique_ptr<Impl> m_impl;

  // Message pump internals;
  // they share process-level state between PollEvent/WaitEvents and are members only because their signatures name the private X11Window::Impl.
  // The first two return true right after dispatching one event;
  // the host callback may destroy a window, so the caller must return immediately and never keep iterating.

  /// @brief Dispatches one due timer wakeup (synthetic event 1, highest priority)
  /// @return true = one EventKind::Redraw was dispatched;
  /// caller must return immediately and not keep iterating after dispatching
		static bool DeliverDueWakeup();

  /// @brief Dispatches one pending repaint (synthetic event 2, lowest priority)
  /// @return true = one EventKind::Redraw was dispatched
		static bool DeliverPendingRedraw();

  /// @brief Computes how long this select should sleep (X11 has no SetTimer;
  /// wakeups are implemented by changing the timeout)
  /// @param requestedMs timeout requested by the caller (< 0 = wait indefinitely)
  /// @return actual milliseconds; 0 = do not sleep (synthetic events are waiting to be dispatched);
		static int ComputeWaitTimeoutMs(int requestedMs);

  /// @brief Marks wakeups past their deadline on the window; dispatch is left to the next PollEvent round.
		static void MarkExpiredWakeups();
	};

 /// @brief Returns the process-shared X11 Display connection (for the Linux render backend of the Rhi layer)
 /// @return Display connection; nullptr if no window has been created yet.
 /// @note Must be called after at least one window has been created; closed automatically on process exit.
	void* X11DisplayHandle();

 /// @brief Returns the XID of a native window on X11 (also for the render backend)
 /// @param nativeHandle return value of @ref IWindow::NativeHandle
 /// @return XID (returned as `unsigned long` to avoid pulling in Xlib types); 0 = invalid
	unsigned long X11WindowId(void* nativeHandle);

 /// @brief Returns the visual id of an existing X11 window (for EGL config selection)
 /// @param nativeHandle return value of @ref IWindow::NativeHandle
 /// @return visual id; 0 = invalid window or connection not established
 /// The EGLConfig visual must match the window's visual or eglCreateWindowSurface fails with EGL_BAD_MATCH.
	unsigned long X11VisualId(void* nativeHandle);

} // namespace Plat
