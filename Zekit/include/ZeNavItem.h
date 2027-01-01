/// @file ZeNavItem.h
/// @brief NavigationItem: standalone navigation row with selected state and left indicator bar.
/// A Button with a selected state; colors come from the theme's `navItem` section.

#pragma once
#include <string>

#include "ZeButton.h"
#include "ZeTheme.h"   // NavItemStyle (the StyleSlot return type)

namespace Kit {

    /// @brief Standalone navigation item
    /// Supports SetSelected(bool), a left selection indicator and per-state colors from NavItemStyle.
    /// Focused is the selected slot; Hover and Pressed keep their own slots.
    /// Can be placed freely and combined with any layout or container.
    class NavItem : public Button {
    public:
        // Theme section patched by Kit::style<NavItem>;
        // declared by the widget so a type is never given a section it does not read.
        static NavItemStyle& StyleSlot(Theme& t) { return t.navItem; }

        /// @brief Constructs a navigation item
        /// @param text initial label
        explicit NavItem(std::string text = std::string());

        // Selection state

        /// @brief Selects or clears the selected state (programmatic; does not fire a click callback)
        /// @note Selection is state, not a style override; ApplyTheme keeps it.
        void SetSelected(bool selected);

        /// @brief Whether the item is currently selected
        bool isSelected() const { return selected_; }

        // Indicator

        /// @brief Width of the left selection indicator (pixels; 0 = no indicator)
        void SetIndicatorWidth(float w);
        /// @brief Current indicator width
        float indicatorWidth() const { return indicatorWidth_; }

        /// @brief Color of the left selection indicator (default follows navItem.indicatorColor)
        void SetIndicatorColor(const Color4f& c);
        /// @brief Current indicator color
        const Color4f& indicatorColor() const { return indicatorColor_; }

        /// @brief Re-injects the `navItem` section while preserving explicit indicator overrides
        void ApplyTheme(const Theme& t) override;

    protected:
        /// @brief State mapping: selected reuses Focused; focus alone does not light the row
        WidgetState currentState() const override;

        /// @brief The navItem section supplies the box style
        const BoxStyle& themeBox(const Theme& t) const override;

        /// @brief The navItem section supplies the text style
        const TextStyle& themeText(const Theme& t) const override;

        /// @brief Paints the left indicator bar before the icon / text content
        void paintContent(FrameCollector& fc) const override;

    private:
        bool    selected_ = false;
        float   indicatorWidth_ = 3.0f;
        float   indicatorHeight_ = 0.62f;
        Color4f indicatorColor_{ 0.0f, 0.0f, 0.0f, 0.0f };
        bool    indicatorWidthCustom_ = false;
        bool    indicatorColorCustom_ = false;
    };

} // namespace Kit
