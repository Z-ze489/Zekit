/// @file ZeTitleBar.h
/// @brief Title bar: the top control strip of a borderless window.
///
/// Layout, left to right: a leading brand area, a stretchable middle body
/// (menu bar / search / custom widgets can live there), an optional centered
/// title, and the window control buttons (minimize / maximize·restore / close).
/// SetTitleAtLeading(true) moves the title into the leading area instead
/// (used by dock pane title bars: title on the left, close button on the right).
///
/// Pressing an empty area drags the whole window (`Window::StartWindowDrag`);
/// button children consume their own presses, so they do not trigger a drag.
///
/// The bar reads the `titleBar` theme section. Button actions default to the
/// owning window's Minimize / Maximize·Restore / Close; each can be overridden
/// with a callback.
///
/// Attaching a TitleBar grants the owning borderless window edge-resize ability
/// (drag its edges/corners to resize). This is on by default and controllable
/// via SetWindowResizeEnabled.

#pragma once
#include "ZePanel.h"
#include "ZeTheme.h"
#include "ZeIcon.h"

#include <functional>
#include <string>

namespace Kit {

    class Label;   // `SetTitle` returns the owned label (forward declaration suffices)

    class TitleBar : public Panel {
    public:
        // Theme section patched by Kit::style<TitleBar>;
        // declared by the widget so a type is never given a section it does not read.
        static TitleBarStyle& StyleSlot(Theme& t) { return t.titleBar; }

        TitleBar();

        /// @brief Click action type (no parameters)
        using Action = std::function<void()>;

        /// @brief Press handler for the bar's empty area.
        /// Return true to consume the press and suppress the default window drag
        /// (e.g. a dock pane title bar starts a pane drag instead).
        using BarPressHandler = std::function<bool(float x, float y)>;
        /// @brief Pointer handler forwarded while a custom bar press is held.
        using BarPointerHandler = std::function<void(float x, float y)>;

        // ---- Content zones -------------------------------------------------

        /// @brief Appends a widget to the leading (left) brand area
        template <class T> T& AddLeading(T&& child) {
            return leading_->AddChild(std::forward<T>(child));
        }

        /// @brief Appends a widget to the stretchable middle body (menu bar / search / ...)
        template <class T> T& AddBody(T&& child) {
            return body_->AddChild(std::forward<T>(child));
        }

        /// @brief Sets the title text; an empty string hides the label
        void SetTitle(std::string text);

        /// @brief Places the title at the leading (left) edge instead of between
        /// the body and the window buttons (window-title-bar default).
        /// In leading mode the label becomes the first child of the leading zone,
        /// so content added with AddLeading follows it. Call before adding the bar
        /// to a window when toggling at runtime.
        void SetTitleAtLeading(bool on);
        bool isTitleAtLeading() const { return titleAtLeading_; }

        /// @brief Direct access to the title label (to restyle / align it)
        Label& titleLabel() { return *title_; }

        // ---- Window control buttons ---------------------------------------

        /// @brief Shows / hides the minimize button (default visible)
        void SetMinimizeEnabled(bool on);
        /// @brief Shows / hides the maximize·restore button (default visible)
        void SetMaximizeEnabled(bool on);
        /// @brief Shows / hides the close button (default visible)
        void SetCloseEnabled(bool on);

        /// @brief Synchronizes the maximize/restore glyph with the window state
        /// @param maximized true = show Restore; false = show Maximize
        void SetMaximized(bool maximized);
        bool maximized() const { return maximized_; }

        /// @brief Overrides the minimize action; pass empty to fall back to the default
        void SetOnMinimize(Action cb);
        /// @brief Overrides the maximize/restore action; pass empty to fall back to the default
        void SetOnMaximize(Action cb);
        /// @brief Overrides the close action; pass empty to fall back to the default
        void SetOnClose(Action cb);

        // ---- Borderless window resize -------------------------------------
        // Attaching a TitleBar grants the owning borderless window edge-resize
        // ability. Toggle it off for windows that must not be resized by dragging.

        /// @brief Enables / disables borderless edge-resize on the owning window.
        /// Default is on. The choice is remembered across theme/attach cycles;
        /// works whether called before or after the bar is attached to a window.
        void SetWindowResizeEnabled(bool on);
        /// @brief Returns whether the bar currently grants borderless edge-resize
        bool isWindowResizeEnabled() const { return windowResizeEnabled_; }

        // ---- Window shadow / rounded corners ------------------------------
        // Opt-in window-level appearance. Both stay unset until the first setter
        // call, so attaching a TitleBar never changes a window whose shadow /
        // corner state the application already chose. The choice is remembered
        // across theme/attach cycles and works before or after attach (like
        // SetWindowResizeEnabled).

        /// @brief Turns the system drop shadow of the owning window on / off.
        /// Win32: DWM shadow (borderless windows gain the frame shadow while on).
        /// X11: compositor-drawn ARGB shadow under the window (needs a compositing manager).
        /// Wayland: xdg-shell has no server-side shadow; recorded and reported, no visual effect.
        void SetWindowShadowEnabled(bool on);
        /// @brief Whether the bar currently asks for the owning window's shadow (default false)
        bool isWindowShadowEnabled() const { return windowShadowEnabled_; }

        /// @brief Turns rounded corners of the owning window on / off.
        /// Win32: DWM rounding (Win11+) or a rounded window region fallback (Win10).
        /// X11: XShape rounded bounding / input region.
        /// Wayland: rounded input / opaque regions (the protocol cannot clip painted pixels).
        void SetWindowRoundedCornersEnabled(bool on);
        /// @brief Whether the bar currently asks for the owning window's rounded corners (default false)
        bool isWindowRoundedCornersEnabled() const { return windowRoundedCornersEnabled_; }

        // ---- Embedded bar drag hooks --------------------------------------
        // Optional handlers for pressing / dragging / releasing the bar's empty area.
        // When a press handler consumes the press, the bar no longer calls
        // Window::StartWindowDrag and double-click maximize is skipped; move and
        // release events are forwarded to the registered handlers while held.

        /// @brief Overrides what an empty-area press does; return false to fall back to window drag
        void SetOnBarPress(BarPressHandler cb);
        /// @brief Pointer movement while a custom bar press is held
        void SetOnBarMove(BarPointerHandler cb);
        /// @brief Pointer release ending a custom bar press
        void SetOnBarRelease(BarPointerHandler cb);

        // ---- Externally triggered actions --------------------------------
        // These run the same wiring as the built-in buttons (custom callback when set,
        // otherwise the owning window's action). Useful for closing a window from code
        // even when the close button is hidden, or for driving the bar from other UI.

        /// @brief Fires the minimize action (callback or default window minimize)
        void RequestMinimize();
        /// @brief Fires the maximize/restore toggle (callback or default)
        void RequestToggleMaximize();
        /// @brief Fires the close action (callback or default window close)
        void RequestClose();

        // ---- Widget protocol ----------------------------------------------

        void ApplyTheme(const Theme& t) override;
        void DoLayout() override;
        float hintHeight() const override;
        void Paint(FrameCollector& fc) const override;
        bool fadesWhenDisabled() const override { return true; }

    protected:
        /// @brief Empty-area press starts a window drag (or a custom press handler); button children consume their own press
        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseMove(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;

    private:
        // Window control button: square hit area, vector glyph, hover (red for close).
        class Button : public Panel {
        public:
            Button(IconGlyph glyph, bool danger);

            void SetGlyph(IconGlyph glyph);
            void SetOnClick(Action cb);
            void ApplyTheme(const Theme& t) override;

        protected:
            void OnMouseEnter() override;
            void OnMouseLeave() override;
            bool OnMousePress(MouseEvent& e) override;
            bool OnMouseRelease(MouseEvent& e) override;

        private:
            bool inside(float px, float py) const;
            void refreshVisual();

            bool            danger_;
            bool            hovered_ = false;
            bool            pressed_ = false;
            Action          onClick_;
            Icon*           icon_ = nullptr;
            TitleBarStyle   style_;
        };

        Panel*  leading_  = nullptr;
        Panel*  body_     = nullptr;
        Label*  title_    = nullptr;
        Panel*  buttons_  = nullptr;
        Button* minBtn_   = nullptr;
        Button* maxBtn_   = nullptr;
        Button* closeBtn_ = nullptr;

        bool    maximized_ = false;
        bool    titleAtLeading_ = false; // Title label moved into the leading zone
        bool    titleWidthClamped_ = false; // DoLayout pinned the title width to fit
        bool    barPressed_ = false;   // A custom bar press is currently held
        bool    dragPending_ = false;  // 空白区已按下，等待移动超过阈值后再启动窗口拖动
        float   dragPendingX_ = 0.0f;
        float   dragPendingY_ = 0.0f;
        Action  onMinimize_;
        Action  onMaximize_;
        Action  onClose_;
        BarPressHandler   onBarPress_;
        BarPointerHandler onBarMove_;
        BarPointerHandler onBarRelease_;
        TitleBarStyle style_;

        // Window-state observer slot id (0 = not registered); cleared by the window when this widget detaches.
        int     stateSlotId_ = 0;

        // Whether attaching this bar grants the owning window borderless edge-resize.
        bool    windowResizeEnabled_ = true;

        // Shadow / rounded-corner choices: tri-state (Set flag = user explicitly
        // configured; unset = leave the owning window untouched).
        bool    windowShadowSet_ = false;
        bool    windowShadowEnabled_ = false;
        bool    windowRoundedSet_ = false;
        bool    windowRoundedCornersEnabled_ = false;

        // Internal action wiring shared by the built-in buttons, double-click, and Request* entry points.
        void fireMinimize();
        void fireToggleMaximize();
        void fireClose();

        // Lazily subscribes to the owning window's state-change events and pulls the current maximized state.
        void bindStateObserver();

        // Applies windowResizeEnabled_ to the owning window; no-op when unattached.
        void syncWindowResize();
        // Applies the explicit shadow / rounded-corner choices to the owning window; no-op when unattached.
        void syncWindowChrome();

        // Double-click detection on the empty bar area (timestamp + small move threshold).
        long long lastPressMs_ = 0;
        float     lastPressX_ = 0.0f;
        float     lastPressY_ = 0.0f;
    };

} // namespace Kit
