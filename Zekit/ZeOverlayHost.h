/// @brief Library-internal header: OverlaySurface + OverlayHost, one carrier per host window and layer, hidden and reused.
/// Carriers are shared per host window x layer; position sync relies only on IWindowHost::OnHostGeometryChanged.
/// Requires the ChildWindow && PopupWindow capability bits; callers otherwise fall back to the paintsOnTop path.

#pragma once
#include "include/ZeOverlayWindow.h"   // OverlayLayer / OverlayContent (the public surface is defined right here)
#include "ZePanel.h"

#include <functional>
#include <memory>

namespace Kit {

    class OverlaySurface;

    // Carrier pool: one per host window (static facade; registered internally by host).

    /// @brief One carrier pool per host window (static facade; registered internally by host)
    /// @note All interfaces are called on the UI thread only (same discipline as `Window`).
    class OverlayHost {
    public:
        /// @brief Whether native carriers can be created on this host (capability-bit check, not platform macros)
        static bool Supports(const Window& host);

        /// @brief Gets the carrier for a layer (creates the window on first call; reuses the same one afterwards)
        /// @return The carrier; null if capability is insufficient / the host is closed
        /// @note The returned carrier may already be occupied;
        /// call `SetOwner()` to take it over, which notifies the previous occupant.
        static std::shared_ptr<OverlaySurface> Acquire(Window& host, OverlayLayer layer);

        /// @brief Host geometry changed: repositions all visible carriers by anchor
        /// @note Called by `Window::Impl::OnHostGeometryChanged` (message-driven).
        static void NotifyGeometryChanged(Window& host);

        /// @brief Host received a mouse press: lets visible carriers decide whether this press is outside
        /// @note Called by `Window::dispatchMousePress` before dispatch.
        static void NotifyHostPressed(Window& host, float x, float y);

        /// @brief Host is closing (not yet destructed): hides every lit carrier of this host
        /// @note Must be called before the native window is destroyed, while the carrier window is still alive.
        /// @note Unlike `Forget`, this hides only and keeps the registration; both are idempotent.
        static void Dismiss(Window& host);

        /// @brief Host destructed: removes all carrier registrations of this host
        /// Called by `Window::~Window` after the widget table is cleared and before the native window is destroyed.
        static void Forget(Window& host);
    };

    // Carrier

    /// @brief A reusable overlay carrier (ChildKind::Popup child window).
    /// The window is created on the first Show() (hidden after creation);
    /// later Show/Hide only toggle visibility, reusing the window and swap chain.
    /// Widget tree bottom to top: Root Panel > Background, SurfacePane (OverlayContent::paint), Container Panel (container overlays).
    class OverlaySurface : public std::enable_shared_from_this<OverlaySurface> {
    public:
        OverlaySurface(Window& host, OverlayLayer layer);
        ~OverlaySurface();

        OverlaySurface(const OverlaySurface&) = delete;
        OverlaySurface& operator=(const OverlaySurface&) = delete;

        // @brief Ensures the carrier window is created (idempotent; returns false if creation fails)
        // Show is the creation point; callers need not call content() to trigger creation.
        bool ensureReady();
        bool isReady() const;                    /// < Carrier window created and not closed
        bool isVisible() const { return visible_; }
        Window* nativeWindow();                  /// < Carrier window (nullptr = not created)
        OverlayLayer layer() const { return layer_; }

        // ---- Occupancy ----
        // @brief Takes over this carrier; the previous occupant receives `onEvict`.
        void SetOwner(void* owner, std::function<void()> onEvict);
        /// @brief Releases this carrier; only the current occupant can release it, and it does not hide the carrier.
        void ReleaseOwner(void* owner);
        /// @brief Whether this occupant still holds this carrier
        /// @note After takeover by a later occupant of the same layer, the old occupant's `Hide()` must be a no-op, or it closes the new occupant's popup.
        bool ownedBy(const void* owner) const { return owner_ == owner; }

        // ---- Content ----
        // @brief Sets the self-painted content (paint / mouse); passing an empty struct = clear
        void SetContent(OverlayContent content);
        /// @brief Container-form content root (holds real widgets; `Panel` fills the whole carrier)
        Panel& content();
        /// @brief Repaints the carrier (repaints only this window, does not touch the host)
        void Repaint();

        // ---- Show / Hide ----
        // @param hostX,hostY Anchor (host client-area coordinates)
        void Show(float hostX, float hostY, float width, float height);
        void Hide();

        // ---- Appearance / Behavior ----
        // @brief Background color: alpha=0 fully transparent / 0<alpha<1 semi-transparent / alpha=1 solid
        void SetBackground(const Color4f& bg);
        /// @brief Follows host move / resize (default on)
        void SetFollowHost(bool on) { followHost_ = on; }
        /// @brief Mouse click-through for the whole window (for bubble types)
        void SetClickThrough(bool on);
        /// @brief Whether always on top (default on; this is what puts it above the CanvasView canvas)
        void SetTopmost(bool on);
        /// @brief Theme (content and carrier re-skin together; the host theme is passed in by the caller)
        void SetTheme(const Theme& t);
        /// @brief Callback on host geometry change (for overlays that must recompute geometry, such as drawers / full-window previews)
        /// @note Called before repositioning: the callback may call `Show()` again with the new geometry.
        void SetOnHostGeometryChanged(std::function<void()> cb) { onHostGeom_ = std::move(cb); }

        // Carrier internal protocol: called by the carrier's own proxy widgets; widget side does not touch it.

        /// @brief Paints background + self-painted content (origin = overlay top-left)
        void paintInto(FrameCollector& fc) const;
        /// @brief Hit test inside the carrier (the whole area counts as this overlay)
        bool hitTestAt(float x, float y) const;
        /// @brief Host press notification (forwarded to `OverlayContent::onHostPress`)
        void notifyHostPressed(float x, float y);

        /// @brief Mouse dispatch; coordinates are converted back to host space before being handed to `OverlayContent`.
        bool dispatchPress(MouseEvent& e);
        bool dispatchRelease(MouseEvent& e);
        bool dispatchMove(MouseEvent& e);
        bool dispatchWheel(MouseEvent& e);
        void dispatchLeave();

    private:
        friend class OverlayHost;

        /// @brief Lazy window creation (idempotent)
        void ensureWindow();
        /// @brief The actual on-screen show (second half of `Show`; geometry taken from pendW_/pendH_)
        void showNow();
        /// @brief Fulfills the deferred on-screen show at frame end (nested-frame guard of `Show`, see .cpp)
        void flushDeferredShow();
        /// @brief Positions the carrier at host client-area coordinates (anchorX_, anchorY_) by anchor
        void reposition();
        /// @brief Host geometry change: first asks content whether to recompute, then repositions
        void followHost();

        Window& host_;                                   /// < Host (must outlive the carrier)
        OverlayLayer layer_ = OverlayLayer::Panel;
        std::shared_ptr<Window> popup_;                  /// < Carrier window (self-owned, see section 28 pitfall 1)
        Panel*  root_ = nullptr;                          /// < Carrier root panel
        Widget* pane_ = nullptr;                          /// < Self-painted content proxy
        Panel*  contentHost_ = nullptr;                    /// < Container content panel
        void*   owner_ = nullptr;                          /// < Current occupant
        std::function<void()> onEvict_;                    /// < Notifies the previous occupant on eviction
        OverlayContent content_;                           /// < Self-painted content
        Color4f background_{ 0.0f, 0.0f, 0.0f, 0.0f };    /// < Background (fully transparent by default)
        bool    visible_ = false;
        bool    followHost_ = true;
        bool    clickThrough_ = false;
        // Nested-frame guard: defers on-screen show when Show is called inside a render frame.
        bool    showDeferred_ = false;                     /// < An on-screen show is waiting for frame end
        bool    deferQueued_ = false;                      /// < Fulfillment callback already scheduled (0ms timer)
        float   pendW_ = 0.0f, pendH_ = 0.0f;              /// < Latest geometry recorded during deferral
        float   anchorX_ = 0.0f;                           /// < Anchor (host client-area coordinates)
        float   anchorY_ = 0.0f;
        std::function<void()> onHostGeom_;                 /// < Host geometry callback
    };

    // Cleanup on host close: the host is gone but its stuff is still on screen.
    // Also tears down the notification center attached to that host.

    /// @brief Host close: also tears down the notification center attached to that host.
    /// Notifications are separate windows not owned by the host, so they must be dismissed one by one here, looked up by host.
    /// Implemented in `ZeToastNotifier.cpp`; called on the UI thread only.
    void NotifyToastHostClosing(Window& host);

} // namespace Kit
