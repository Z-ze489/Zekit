/// @file ZeTitleBar.h
/// @brief Title bar: the top control strip of a borderless window.
///
/// Layout, left to right: a leading brand area, a stretchable middle body
/// (menu bar / search / custom widgets can live there), an optional centered
/// title, and the window control buttons (minimize / maximize·restore / close).
///
/// Pressing an empty area drags the whole window (`Window::StartWindowDrag`);
/// button children consume their own presses, so they do not trigger a drag.
///
/// The bar reads the `titleBar` theme section. Button actions default to the
/// owning window's Minimize / Maximize·Restore / Close; each can be overridden
/// with a callback.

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

        // ---- Content zones -------------------------------------------------

        /// @brief Appends a widget to the leading (left) brand area
        template <class T> T& AddLeading(T&& child) {
            return leading_->AddChild(std::forward<T>(child));
        }

        /// @brief Appends a widget to the stretchable middle body (menu bar / search / ...)
        template <class T> T& AddBody(T&& child) {
            return body_->AddChild(std::forward<T>(child));
        }

        /// @brief Sets the centered title text; an empty string hides the label
        void SetTitle(std::string text);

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
        float hintHeight() const override;
        void Paint(FrameCollector& fc) const override;

    protected:
        /// @brief Empty-area press starts a window drag; button children consume their own press
        bool OnMousePress(MouseEvent& e) override;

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
        Action  onMinimize_;
        Action  onMaximize_;
        Action  onClose_;
        TitleBarStyle style_;

        // Window-state observer slot id (0 = not registered); cleared by the window when this widget detaches.
        int     stateSlotId_ = 0;

        // Internal action wiring shared by the built-in buttons, double-click, and Request* entry points.
        void fireMinimize();
        void fireToggleMaximize();
        void fireClose();

        // Lazily subscribes to the owning window's state-change events and pulls the current maximized state.
        void bindStateObserver();

        // Double-click detection on the empty bar area (timestamp + small move threshold).
        long long lastPressMs_ = 0;
        float     lastPressX_ = 0.0f;
        float     lastPressY_ = 0.0f;
    };

} // namespace Kit
