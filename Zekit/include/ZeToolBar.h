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

    /// @brief Toolbar
    /// Reads the `toolbar` theme section: `background`, `borderColor`, `dividerColor`, `padding`, `body`.
    class ToolBar : public Panel {
    public:
        // Theme section patched by Kit::style<ToolBar>;
        // declared by the widget so a type is never given a section it does not read.
        static SurfaceStyle& StyleSlot(Theme& t) { return t.toolbar; }
        ToolBar();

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
            float ratio_ = 0.62f;      /// < ratio of line length to cross-axis length (blank at both ends)
        };

        /// @brief Flexible blank: draws nothing, only contributes `flexGrow`
        class Spacer : public Widget {
        public:
            void Paint(FrameCollector& fc) const override { (void)fc; }
            void ApplyTheme(const Theme&) override {}
        };

        std::vector<Strip*> separators_;   /// < separator child widgets (borrowed; addresses are stable)
        SurfaceStyle styleTheme_;          /// < skeleton style injected by the theme (plain value)
    };

} // namespace Kit
