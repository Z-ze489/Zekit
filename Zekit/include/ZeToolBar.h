/// @file ZeToolBar.h
/// @brief Toolbar: a horizontal action bar at the top of a window / panel (or any position)
/// Children are vertically centered by default;
/// AddSeparator() and AddSpacer() insert placeholder children that follow the layout automatically.

#pragma once
#include "ZePanel.h"
#include "ZeTheme.h"

#include <cstddef>
#include <vector>

namespace Kit {

    class Button;

    /// @brief Toolbar
    /// Reads the `toolbar` theme section: `background`, `borderColor`, `dividerColor`, `padding`, `body`.
    class ToolBar : public Panel {
    public:
        /// @brief Overflow policy when children do not fit the toolbar width.
        /// Clip (default) keeps the legacy single-row clipped behaviour; Wrap folds extra items
        /// onto following rows; More moves the items that do not fit into a `»` overflow menu.
        enum class Overflow {
            Clip,   /// < legacy: single row, children beyond the right edge are clipped
            Wrap,   /// < wrap onto multiple rows; toolbar height grows with the row count
            More    /// < keep one row and put overflowing children into a `»` MenuModal
        };

        // Theme section patched by Kit::style<ToolBar>;
        // declared by the widget so a type is never given a section it does not read.
        static SurfaceStyle& StyleSlot(Theme& t) { return t.toolbar; }
        ToolBar();

        // Overflow

        /// @brief Sets the overflow policy (default Clip, preserving legacy behaviour)
        void SetOverflow(Overflow mode);
        /// @brief Current overflow policy
        Overflow overflow() const { return overflow_; }
        /// @brief Alias of overflow()
        Overflow overflowStrategy() const { return overflow_; }

        // Content

        /// @brief Inserts a vertical divider line (not hit-testable -- it should not be treated as clickable)
        /// @return the separator index (0-based, for use with `SetSeparatorWidth`)
        int AddSeparator();

        /// @brief Inserts a flexible blank: pushes the following children to the other end
        /// @param grow flex weight; default 1 (multiple blanks share the remaining space by weight)
        /// @return reference to the blank widget (usually not needed)
        Widget& AddSpacer(float grow = 1.0f);

        /// @brief Changes the line width of a separator (pixels)
        /// @param index the return value of `AddSeparator()`; out-of-range is silently ignored
        void SetSeparatorWidth(int index, float width);

        /// @brief Number of separators
        std::size_t separatorCount() const { return separators_.size(); }

        // Measurement protocol: width = sum of children + spacing + padding;
        // height = tallest visible child + top/bottom padding.
        // Both hintWidth and hintHeight are overridden because LayoutBase's default hint is computed for vertical layout.
        float hintWidth() const override;
        float hintHeight() const override;
        float hintHeightFor(float availWidth) const override;
        bool heightDependsOnWidth() const override;

        /// @brief Arranges children according to the active overflow policy
        void DoLayout() override;

        /// @brief Resizing the toolbar also invalidates its overflow layout and requests a redraw
        // Internal hook for Widget::SetSize (public SetSize guards liveness first).
        void onSetSize(float width, float height) override;

        // @brief Re-injects from the `toolbar` theme section (base color / border / divider / padding)
        void ApplyTheme(const Theme& t) override;

        // @brief Skeleton (border + base color + bottom divider line); children are painted recursively by the window
        void Paint(FrameCollector& fc) const override;

    private:
        /// @brief Placeholder child widget: only occupies a position in the layout and draws a line itself
        /// @note Derives from `Widget` and does not lay out children;
        /// add it via `AddWidgetUnchecked` to signal that layout is handled by the parent.
        class Strip : public Widget {
        public:
            /// @param vertical true = vertical line (for toolbars), false = horizontal line (for status bars)
            explicit Strip(bool vertical) : vertical_(vertical) {}

            void Paint(FrameCollector& fc) const override;
            void ApplyTheme(const Theme& t) override;

            /// @param thickness line width (pixels)
            void SetThickness(float thickness);
            float thickness() const { return thickness_; }
            bool isVertical() const { return vertical_; }

        private:
            bool  vertical_ = true;
            float thickness_ = 1.0f;
            float ratio_ = 0.85f;      /// < ratio of line length to cross-axis length (blank at both ends)
        };

        /// @brief Flexible blank: draws nothing, only contributes `flexGrow`
        class Spacer : public Widget {
        public:
            void Paint(FrameCollector& fc) const override { (void)fc; }
            void ApplyTheme(const Theme&) override {}
        };

        /// @brief Whether c is one of the separator strips
        bool isSeparator(const Widget* c) const;
        /// @brief Whether c is currently hidden because of the overflow policy
        bool isOverflowHidden(const Widget* c) const;
        /// @brief Hides / restores a child under the overflow policy
        void setOverflowHidden(Widget* c, bool hidden);
        /// @brief Restores all children hidden by the overflow policy
        void restoreOverflowHidden();
        /// @brief Opens the `»` overflow menu built from the currently overflowed children
        void openOverflowMenu();

        std::vector<Strip*> separators_;   /// < separator child widgets (borrowed; addresses are stable)
        SurfaceStyle styleTheme_;          /// < skeleton style injected by the theme (plain value)

        Overflow overflow_ = Overflow::Clip;
        Button*  moreButton_ = nullptr;           /// < internal `»` button (child, hidden unless More overflows)
        std::vector<Widget*> hiddenByOverflow_;   /// < children hidden by Wrap/More overflow rules
    };

} // namespace Kit
