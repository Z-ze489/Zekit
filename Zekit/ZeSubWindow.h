/// @file ZeSubWindow.h
/// @brief Library internal: the painted rectangle standing in for a child window on mobile;
/// not public API, used only by Zekit.cpp.
/// Painted with the host canvas, no independent render context; it claims the whole window in HitTest for modality.

#pragma once
#include "ZePanel.h"
#include "ZeSelfAction.h"
#include "ZeTextStyle.h"

#include <string>
#include <utility>

namespace Kit {

    /// @brief Creation parameters of the child window
    struct SubWindowDesc {
        std::string title;              /// < Title bar text
        float x = 0.0f;                 /// < Top-left corner (host client-area coordinates)
        float y = 0.0f;
        float width = 420.0f;           /// < Window width
        float height = 280.0f;          /// < Window height
        bool  closable = true;          /// < Whether to paint the close button
        bool  movable = true;           /// < Whether the title bar can be dragged
    };

    /// @brief In-app child window (floating panel)
    class SubWindow : public Panel {
    public:
        explicit SubWindow(SubWindowDesc desc = SubWindowDesc());

        // Title / geometry

        /// @brief Sets the title bar text
        void SetTitle(std::string title);
        /// @brief Current title
        const std::string& title() const { return title_; }

        /// @brief Places it at the given coordinates in the host client area
        void SetWindowPosition(float x, float y);
        /// @brief Translates relative to the current position (dragging calls this)
        void MoveBy(float dx, float dy);
        /// @brief Changes the window size (also locks "not implicitly filled by the top level")
        void SetWindowSize(float w, float h);

        /// @brief Current top-left corner
        float windowX() const { return x(); }
        float windowY() const { return y(); }

        // Open / close

        /// @brief Shows it (and takes keyboard focus)
        virtual void Open();
        /// @brief Hides it + emits `OnClosed` (idempotent no-op when already hidden)
        virtual void Close();
        /// @brief Whether it is currently shown
        bool isOpen() const { return isVisible(); }

        /// @brief Whether to paint the close button (when off, the right side of the title bar is left empty)
        void SetClosable(bool on);
        /// @brief Whether the title bar can be dragged
        void SetMovable(bool on) { movable_ = on;  RequestWindowRedraw();}

        // Callbacks (lifecycle notifications, also emitted on programmatic paths)
        // @brief Close notification (emitted on close button click / programmatic `Close()`;
        // inside the callback it is already "hidden")
        void SetOnClosed(SelfAction cb) { onClosed_ = std::move(cb); }

        // Appearance

        /// @brief Title bar height (pixels; 0 hides the title bar); also updates the container's top padding
        void SetTitleBarHeight(float h);
        float titleBarHeight() const { return titleBarHeight_; }

        void SetTitleBarBackground(const Color4f& c);
        void SetTitleColor(const Color4f& c);
        /// @brief Close button color (normal state; hover uses the theme's hover color)
        void SetCloseButtonColor(const Color4f& c);
        /// @brief Padding on all four sides of the content area (indented further below the title bar)
        void SetContentPadding(float all);

        // Overlay / hit test
        // @brief True for a top-level shown window: Window defers it (with its subtree) to the second paint pass.
        // A SubWindow embedded in another widget behaves like an ordinary child and respects ancestor clips.
        bool paintsOnTop() const override;
        /// @brief Claims only the window rectangle; clicks outside pass through to the widgets below.
        bool HitTest(float x, float y) const override;

        // Interaction
        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseMove(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;
        void OnMouseLeave() override;

        // @brief Paints shadow + outer frame + background + title bar + title + close button (takes over entirely)
        void Paint(FrameCollector& fc) const override;

        /// @brief Re-injects from the theme's `subwindow` section
        void ApplyTheme(const Theme& t) override;

        /// @brief Requests a repaint (silently skipped when there is no window)
        void requestRepaint();

    protected:
        /// @brief A rectangle (the ones shared by paint and hit test)
        struct Rect { float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f; };

        /// @brief Title bar rectangle (= the widget's top edge strip, height `titleBarHeight_`)
        Rect titleBarRect() const;
        /// @brief Close button square attached to the right side of the title bar; degenerate rectangle when not closable
        Rect closeButtonRect() const;

        /// @brief Side length of the close button square
        float closeButtonSize() const { return 22.0f; }

    private:
        void clampToHost(float& px, float& py) const;
        void applyContentPadding();

        std::string title_;
        float   titleBarHeight_ = 30.0f;
        bool    titleBarHeightCustom_ = false;
        float   contentPadding_ = 0.0f;
        bool    contentPaddingCustom_ = false;
        bool    closable_ = true;
        bool    movable_ = true;

        // ---- Dragging ----
        bool  dragging_ = false;
        float dragOffsetX_ = 0.0f;   /// < Offset of "pointer - window top-left" at press time
        float dragOffsetY_ = 0.0f;

        // ---- Hover state (close button) ----
        bool hoverClose_ = false;

        // ---- Appearance (theme-injected, user-overridable) ----
        Color4f titleBarBg_{ 0, 0, 0, 0 };
        Color4f titleColor_{ 0, 0, 0, 1 };
        Color4f closeColor_{ 0, 0, 0, 1 };
        Color4f closeHoverColor_{ 0, 0, 0, 1 };
        bool    titleBarBgCustom_ = false;
        bool    titleColorCustom_ = false;
        bool    closeColorCustom_ = false;
        Color4f background_{ 0, 0, 0, 0 };
        Color4f borderColor_{ 0, 0, 0, 0 };
        Color4f shadowColor_{ 0, 0, 0, 0 };
        float   shadowOffsetY_ = 6.0f;
        float   shadowSpread_ = 2.0f;
        float   radius_ = 8.0f;
        TextStyle titleTextStyle_;

        SelfAction onClosed_;
    };

} // namespace Kit
