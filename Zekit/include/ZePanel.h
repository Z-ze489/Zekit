/**
 * @file ZePanel.h
 * @brief Kit::Panel -- the recommended base class for composite widgets (panels / containers)
 *
 * @details
 * When writing a composite widget that holds a set of child widgets and lets the library lay them out, which base class should you pick?
 * This class exists to make that question disappear: when in doubt, pick Kit::Panel.
 *
 * @par Why a dedicated convenience base class is needed
 * DoLayout() is a capability of Kit::LayoutBase; Kit::Widget has no concept of "layout" at all.
 * So code written on the intuition of common GUI libraries -- "class MyPanel : public Kit::Widget" plus AddWidget calls -- compiles fine but yields an all-white window:
 * the children are indeed added, but no step ever writes their geometry (a new widget is 0x0),
 * and an empty Paint() is a legal and required implementation -- the compiler says nothing.
 *
 * Panel solves three things at once:
 *   1. It is a LayoutBase branch (vertical stacking by default, switchable to horizontal at construction),
 *      so children are always laid out;
 *   2. As a top-level widget it automatically fills the client area (the implicit fill of the LayoutBase branch,
 *      no SetFillWindow() needed);
 *   3. It also provides a set of value-interface skeleton appearance (background color / corner radius / border) -- to give a panel
 *      a background color and rounded corners, you do not need to override Paint (that requires drawing primitives, and drawing
 *      primitives are currently not part of the delivery surface, see "19 Custom Widgets").
 *
 * @par Usage
 * @code
 * class MyPanel : public Kit::Panel {
 * public:
 *     MyPanel() {
 *         SetPadding(12.0f, 12.0f);                       // padding on all four sides
 *         SetGap(8.0f, 8.0f);                             // gap between children
 *         SetBackground(Kit::Color4f::FromHex(0xFFFFFF)); // background color
 *         SetRadius(10.0f);                               // corner radius
 *
 *         Kit::Label title("Title");
 *         AddChild(title);            // or AddWidget(title) -- the two are equivalent
 *         Kit::Button ok("OK");
 *         AddChild(ok);
 *     }
 * };
 *
 * MyPanel page;
 * win.AddWidget(page);                // top-level widget, automatically fills the client area
 * @endcode
 *
 * @par How it differs from deriving from VBoxLayout directly
 * The arrangement behavior is identical (Panel is VBoxLayout plus a skeleton background). The differences are only:
 *   - Clearer intent -- Panel reads as a "container" at a glance and is not mistaken for a leaf widget;
 *   - One less layer -- no need to override Paint for background / corner radius / border;
 *   - It is the recommended default answer -- when unsure which base class to pick, pick this one.
 *
 * @warning The background fills only this panel's own rectangle and does not participate in layout space: it does not push children aside;
 *          child indentation is determined by SetPadding / SetGap / SetMargin. For card-style
 *          containers with shadows, background images, or polymorphic colors, use the ready-made widgets of the BoxWidget branch.
 *
 * @see ZeLayoutBase.h   source of AddChild / SetPadding / SetGap / SetDirection
 * @see ZeVBoxLayout.h   the arrangement algorithm itself
 * @see 19 Custom Widgets.md  decision table for choosing a base class and per-pixel measurements
 */

#pragma once

#include "ZeVBoxLayout.h"   // All of Panel's arrangement capability comes from this branch (-> LayoutBase -> Widget)
#include "color4f.h"        // Color4f: the skeleton appearance accepts only this value type

namespace Kit {

    /// @brief Recommended base class for composite widgets (panels): a visible container that stacks vertically by default, with an optional skeleton background
    /// Inherits Kit::VBoxLayout: children are laid out by the layout (AddChild / AddWidget);
    /// SetDirection(FlexDirection::Row) switches to horizontal at any time.
    /// Adds the skeleton appearance (background color / corner radius / border) via value interfaces;
    class Panel : public VBoxLayout {
    public:
        /// @brief Default vertical panel (equivalent to the VBoxLayout arrangement direction)
        Panel() = default;

        /// @brief Panel with the specified main-axis direction
        /// @param direction FlexDirection::Column (vertical, same as default) or Row (horizontal)
        /// Use inherited SetDirection() to change it later; no need to rebuild the panel.
        explicit Panel(FlexDirection direction) { SetDirection(direction); }

        // Skeleton appearance setters (value interface, no drawing/primitive types exposed).
        // Each setter calls markStyled() to record that the user manually set a style; call before handing the panel over.
        // ApplyTheme is currently empty, so this marking has no visible effect yet.

        /// @brief Sets the panel background color (default fully transparent = no background painted)
        /// @param c Fill color; when alpha is 0 no primitive is produced
        void SetBackground(const Color4f& c);

        /// @brief Current background color
        const Color4f& backgroundColor() const { return background_; }

        /// @brief Sets the corner radius of the four corners (pixels)
        /// @param radius Radius; pass 0 or a negative value for square corners
        /// Clamped to no more than half the short side; applies to both background and border.
        void SetRadius(float radius);

        /// @brief Current corner radius (0 = square corners)
        float radius() const { return radius_; }

        /// @brief Sets the border in one call: line width + color
        /// @param width Line width (pixels); <= 0 means no border
        /// @param color Border color; also not painted when alpha is 0
        /// @note Painted inside the panel rectangle (background shrinks accordingly); never affects child positions.
        void SetBorder(float width, const Color4f& color);

        /// @brief Sets only the border line width (<= 0 = remove the border)
        void SetBorderWidth(float width);

        /// @brief Sets only the border color
        void SetBorderColor(const Color4f& color);

        /// @brief Current border line width (0 = no border)
        float borderWidth() const { return borderWidth_; }

        /// @brief Current border color
        const Color4f& borderColor() const { return borderColor_; }

        // Layout: dispatched by the current main-axis direction (the only substantive difference between Panel and VBoxLayout)
        /// @brief Dispatches to linear stacking by direction(): Column -> vertical, Row -> horizontal.
        /// Calls layoutLinear(vertical), which carries RestorePref + measureWidthDependentHeights;
        /// behavior matches VBoxLayout/HBoxLayout.
        void DoLayout() override;

        // Paint: draws only the panel's own appearance;
        // children are painted recursively by Window, as with all layout containers.
        /// @brief Describes the panel skeleton (border + background) into this frame
        /// @param fc In-frame collector
        /// Must be called before children are painted so the background stays beneath them.
        void Paint(FrameCollector& fc) const override;

    protected:
        // Library-internal theme injection: write the panel skeleton without calling markStyled().
        // ApplyTheme must never mark the widget as custom-styled; otherwise a widget whose constructor
        // calls ApplyTheme(Light()) looks user-styled and attach-time theme injection (dark mode) skips it.
        void SetPanelStyleForTheme(const Color4f& background, float borderWidth,
                                   const Color4f& borderColor) {
            if (rejectIfMovedFrom(__func__)) return;
            background_ = background;
            borderColor_ = borderColor;
            borderWidth_ = (borderWidth > 0.0f) ? borderWidth : 0.0f;
        }

    private:
        Color4f background_{ 0.0f, 0.0f, 0.0f, 0.0f };   /// < background color (default transparent = not painted)
        Color4f borderColor_{ 0.0f, 0.0f, 0.0f, 0.0f };  /// < border color (default transparent = not painted)
        float   radius_ = 0.0f;                           /// < corner radius (0 = square corners)
        float   borderWidth_ = 0.0f;                      /// < border line width (0 = no border)
    };

} // namespace Kit
