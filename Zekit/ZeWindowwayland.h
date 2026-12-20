#pragma once

// =====================================================================
// Plat::WaylandWindow -- window implementation for Linux (Wayland)
// =====================================================================
// Symmetric with ZeWindowX11.h: holds wl_display / wl_surface / xdg_toplevel
// / wl_seat etc. entirely inside Impl in the .cpp -- this header exposes
// no Wayland types, so including it does not pollute the caller's macro
// environment (wl_array / wl_list / wl_surface would clash just like Xlib's
// Window / None / Success once leaked).
//
// Compiles only on Linux at compile time (see the #if dispatch in
// ZeWindow.cpp), and only when ZEKIT_HAS_WAYLAND is defined by the build.
// =====================================================================

#include "ZePlatformWindow.h"
#include <memory>

namespace Plat {

	class WaylandWindow final : public IWindow {
	public:
		WaylandWindow();
		~WaylandWindow() override;

		WaylandWindow(const WaylandWindow&) = delete;
		WaylandWindow& operator=(const WaylandWindow&) = delete;

		bool Create(const WindowDesc& desc, IWindowHost& host) override;

		/// @brief False until the first xdg_surface.configure has been acked.
		/// @details A buffer committed before that is a protocol error, so the
		///          renderer skips frames while this is false; the configure
		///          handler emits EventKind::Redraw to paint the skipped frame.
		///          A wl_subsurface (child) has no configure and is always ready.
		bool SurfaceReady() const override;

		/// @brief Wayland capability set -- honest about what the protocol
		///        actually allows, not what X11 happens to provide.
		///
		/// - `Minimize` / `Maximize` / `Fullscreen` : yes, xdg_toplevel state requests.
		/// - `SetResizable`  : yes via min/max size hints, compositor may ignore.
		/// - `SetTopmost`    : NO direct protocol. xdg_activation can *request*
		///                     focus but cannot guarantee stacking order. Cleared.
		/// - `SetPosition` / `CenterOnScreen` / `SetOpacity` / `SetDarkTitleBar`
		///   : NO -- Wayland clients do not control global position,
		///     window-level alpha, or decoration colours.
		/// - `ChildWindow`   : yes, via wl_subsurface.
		/// - `PopupWindow`   : yes, via xdg_popup + xdg_positioner.
		/// - `ClickThrough`  : NO -- wl_surface_set_input_region can make the
		///                     surface ignore input, but the compositor will
		///                     not route those clicks to the window below.
		/// - `PerPixelTransparent` : only if the compositor actually blends
		///                           alpha; probed at runtime, not a constant.
		Cap Capabilities() const override;

		void Show() override;
		void Hide() override;
		void Destroy() override;

		bool PollEvent() override;
		void WaitEvents(int timeoutMs) override;
		int  ExitCode() const override;

		void GetClientSize(int& w, int& h) const override;
		void SetClientSize(int w, int h) override;
		void SetCenterOnResize(bool on) override;
		void SetPosition(int x, int y) override;
		void SetPositionRelativeToHost(int x, int y) override;
		void CenterOnScreen() override;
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
		/// @brief Enables edge/corner resizing for a borderless window (8px hit band, xdg_toplevel_resize)
		void SetBorderlessResizable(bool on) override;
		/// @brief Returns whether borderless edge resizing is enabled
		bool IsBorderlessResizable() const override;
		/// @brief Rounded corners via opaque/input regions (xdg-shell cannot clip painted pixels)
		void SetRoundedCorners(bool on) override;
		bool IsRoundedCorners() const override;
		/// @brief Records the shadow request; xdg-shell has no server-side shadow
		void SetShadow(bool on) override;
		bool IsShadow() const override;
		void ApplyTitleBar(bool titleBarVisible,
			bool minBtn, bool maxBtn, bool closeBtn) override;
		void SetIconFromFile(const std::string& utf8Path) override;
		void SetIconFromResource(int resId) override;
		void SetIconFromHandle(void* hIcon) override;
		void SetOpacity(float alpha) override;
		void SetPerPixelTransparent(bool on) override;
		void SetClickThrough(bool on) override;
		void SetMouseCursor(Kit::Cursor c) override;
		bool GetScreenWorkArea(int& x, int& y, int& w, int& h) const override;
		void ClientOriginToScreen(int& x, int& y) const override;
		void GetFrameInsets(int& left, int& top, int& right, int& bottom) const override;
		void SetEnabled(bool on) override;
		void SetDarkTitleBar(bool dark) override;
		void SetBackdropColor(unsigned int rgb) override;
		void SetImeSpot(float x, float lineTop, float lineBottom) override;
		void SetImeEnabled(bool on) override;

		std::string GetClipboardText() override;
		void        SetClipboardText(const std::string& utf8) override;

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

		void SetAcceptFileDrop(bool on) override;
		bool ShowFileDialog(const FileDialogDesc& desc,
			std::vector<std::string>& out) override;

		void* NativeHandle() const override;

		// Wayland's C listeners are free functions (not Impl members as on X11),
		// so they need to name Impl to cast the `void* data` back. Keep the type
		// visible; the pointer itself is still only reachable through m_impl.
		struct Impl;
		std::unique_ptr<Impl> m_impl;
	};

	/// @brief Returns the process-shared wl_display (for the Linux render backend)
	/// @return wl_display* as void*; nullptr if no window has been created yet.
	void* WaylandDisplayHandle();

	/// @brief Returns the wl_surface of a native window (for EGL / Vulkan)
	/// @param nativeHandle return value of IWindow::NativeHandle
	/// @return wl_surface* as void*; nullptr = invalid
	void* WaylandSurfaceHandle(void* nativeHandle);

	/// @brief True if a usable wl_display connection exists.
	bool WaylandIsReady();

	/// @brief True if `nativeHandle` is a wl_surface owned by a Zekit window.
	/// Used by the render backend to pick the Wayland GL/Vulkan/Software path
	/// instead of casting the handle to an X11 XID.
	bool IsWaylandSurface(void* nativeHandle);

	/// @brief The process-shared `wl_shm*` (for the software renderer's buffers)
	void* WaylandShmHandle();

} // namespace Plat