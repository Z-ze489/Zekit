/// @file ZeOverlayWindow.h
/// @brief Kit::OverlayWindow: overlay carrier handle that moves overlay content onto an independent undecorated owned Popup window, shared and reused per layer.
/// Position sync relies on host geometry notifications (WM_WINDOWPOSCHANGED);
/// library timers do not run in the modal drag/resize loop.

#pragma once
#include "Zekit.h"
#include "ZePanel.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace Kit {

    // Layers

    /// @brief Overlay layer; the layer number is the z order, larger is higher. One occupant per layer at a time.
    enum class OverlayLayer {
        Panel = 0,   /// < interactive overlays: picker popups / drawers / image preview / menu modals
        Toast = 1,   /// < toast bar
        Tooltip = 2  /// < hover tooltip (click-through)
    };

    // Self-painted content contract: the carrier only places this window and routes clicks back.

    /// @brief Overlay content (self-painted form): the carrier only places this window and routes clicks back
    /// paint: the FrameCollector origin is the overlay top-left corner (widgets subtract the overlay origin from host coordinates).
    /// mouse callbacks: MouseEvent x/y are already converted to host client-area coordinates, so widgets hit-test with their own geometry.
    struct OverlayContent {
        /// @brief Paints (origin = overlay top-left corner)
        std::function<void(FrameCollector&)> paint;
        /// @brief Left button press / release / move / wheel (coordinates already converted back to host frame)
        std::function<bool(MouseEvent&)> onPress;
        std::function<bool(MouseEvent&)> onRelease;
        std::function<bool(MouseEvent&)> onMove;
        std::function<bool(MouseEvent&)> onWheel;
        /// @brief Pointer leaves the carrier
        std::function<void()> onLeave;
        /// @brief The host window received a mouse press (coordinates = host client-area frame)
        /// @details The carrier is an independent window, so host clicks do not reach it;
        /// the carrier calls this on every host press.
        /// The widget uses it to decide whether the press is on itself (ignore) or outside (collapse).
        std::function<void(float hostX, float hostY)> onHostPress;
    };

    class OverlaySurface;   /// < library-internal implementation (ZeOverlayHost.h): a reusable carrier

    /// @brief Handle to one overlay carrier; the real window is shared per layer and not owned by this handle.
    /// When another occupant takes over the same layer, isVisible() becomes false;
    /// register SetOnTakenOver to collapse your own popup.
    /// Destroying the handle returns the layer; the window stays for the next user.
    class OverlayWindow {
    public:
        /// @brief Whether a native overlay carrier can be created on this host
        /// @return true = `Show()` lands on an independent Popup window;
        /// false = caller should fall back to the `paintsOnTop` path
        /// @param host host window
        static bool SupportsNative(const Window& host);

        /// @brief Attaches to the host window; the carrier is created on first `Show()`.
        /// @param host host window. Must outlive this object
        /// @param layer layer (see `OverlayLayer`; default `Panel`)
        explicit OverlayWindow(Window& host, OverlayLayer layer = OverlayLayer::Panel);

        /// @brief Destructor: hides the overlay and returns this layer to the pool for reuse.
        ~OverlayWindow();

        OverlayWindow(const OverlayWindow&) = delete;
        OverlayWindow& operator=(const OverlayWindow&) = delete;

        // Content

        /// @brief Sets self-painted content (paint / mouse callbacks; empty struct = clear)
        void SetContent(OverlayContent content);

        /// @brief Container-form content root (`Panel`, automatically fills the whole carrier on Show)
        /// @note First call creates the carrier window (hidden after creation);
        /// container content paints above self-painted content.
        Panel& content();

        /// @brief Whether the carrier window has been created (and not closed)
        bool isReady() const;

        /// @brief Whether the overlay is currently shown; becomes false after a later occupant of the same layer takes over.
        bool isVisible() const;

        /// @brief The carrier window (nullptr if not created). Use it to call Popup-specific interfaces
        Window* nativeWindow();

        // Show / hide

        /// @brief Shows the overlay
        /// @param hostX,hostY anchor, in host client-area coordinates (the popup top-left corner lands here)
        /// @param width,height overlay client-area size; content fills it automatically
        void Show(float hostX, float hostY, float width, float height);

        /// @brief Hides the overlay; the window is kept and reused by the next `Show`, so toggling has no creation overhead.
        void Hide();

        /// @brief Repaints only this carrier region (use when content changed but size did not)
        void Repaint();

        // Behavior / appearance

        /// @brief Background: alpha=0 fully transparent / 0<alpha<1 semi-transparent / alpha=1 solid
        /// @note Only affects the rectangle the carrier paints itself, does not recreate the swap chain;
        /// can be changed at any time.
        void SetBackground(const Color4f& bg);

        /// @brief Whether to follow host move / resize while shown (default true)
        void SetFollowHost(bool on);

        /// @brief Whole-window opacity (0.0 ~ 1.0; 0 = disable the effect and restore opaque)
        /// Uses the platform layered window (`Capability::WindowOpacity`); silently no-op on platforms that do not support it.
        void SetOpacity(float alpha);

        /// @brief Mouse click-through for the whole window (clicks land on the window below the overlay; used by tooltips;
        /// off by default)
        void SetClickThrough(bool on);

        /// @brief Whether topmost (`WS_EX_TOPMOST`; on by default, this is what beats the CanvasView canvas)
        void SetTopmost(bool on);

        /// @brief Changes theme for overlay content and carrier together; forward it once when the host changes theme.
        void SetTheme(const Theme& theme);

        /// @brief Callback when a later occupant takes over the same layer; the widget must collapse itself here.
        /// On receipt, close your own popup (do not call Hide(); that window is no longer yours).
        /// In the callback only change state and request a host repaint; do not call Show() again.
        void SetOnTakenOver(std::function<void()> cb);

        /// @brief Host geometry change callback for overlays that recompute geometry, such as drawers or whole-window previews.
        /// @note Called before repositioning; in the callback just call `Show()` again with the new geometry.
        void SetOnHostGeometryChanged(std::function<void()> cb);

    private:
        /// @brief Claims occupancy (and wires "taken over" to `onTakenOver_`)
        void attachOwner();

        std::shared_ptr<OverlaySurface> surface_;   /// < borrowed carrier (shared in the pool)
        //  * There is deliberately no cached "I remember I am shown" flag here (`shown_` was removed
        //    2026-11-10). `Show` is deferred to screen by the carrier within the render frame, so the
        //    cached value can only record false at that moment, and the deferred present never comes back
        //    to update it -- so the widget always thinks "not shown", falls back to host self-painting, and
        //    two copies of content stack on screen. Visibility has only one reliable source: ask the
        //    carrier now (see `isVisible`).
        std::function<void()>            onTakenOver_;   /// < notification when pushed out by a later occupant of the same layer

        /// @brief The content this handle last set, reinstalled before every `Show`.
        /// The carrier is shared, so after takeover `content_` holds another handle's callback;
        /// resetting it on open is required.
        /// @note Reinstall ownContent_ before Show, otherwise a stale callback from another handle is displayed.
        std::optional<OverlayContent>    ownContent_;
    };

} // namespace Kit
