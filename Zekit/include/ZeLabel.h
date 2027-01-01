/// @file ZeLabel.h
/// @brief Label: read-only text (multi-line, optional overflow handling)
/// Multi-line breaks at explicit \n; no automatic wrapping. Overflow handled per TextOverflow (default Ellipsis).
/// hintWidth/hintHeight measure text via Window::MeasureText();

#pragma once
#include "ZeTextWidget.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <string>

namespace Kit {

    class Label : public TextWidget {
    public:
        // Which Theme section `Kit::style<Label>` patches. Declared by the widget
        // itself: a type must never be handed a section it does not read.
        static LabelStyle& StyleSlot(Theme& t) { return t.label; }
        /// @brief Constructs a label
        /// @param text Initial text (may contain '\n' line breaks)
        /// @note Defaults to the built-in light theme's label section and a 120x24 fallback size (via SetDefaultSize, does not write pref);
        /// natural size takes priority once computable, otherwise the fallback keeps it visible.
        explicit Label(std::string text = std::string());

        /// @brief Label uses TextWidget::ApplyTheme, which restores only the
        /// fields the user set explicitly (per-slot text colors, font, ...)
        /// and lets everything else follow the injected theme, so theme
        /// injection may re-theme custom-styled labels safely.
        bool rethemeMergesUserStyle() const override { return true; }

        /// @brief How to handle text that does not fit
        /// @param mode Default TextOverflow::Ellipsis (truncate + "...")
        void SetOverflow(TextOverflow mode) {
            if (rejectIfMovedFrom(__func__)) return;
                overflow_ = mode;  RequestWindowRedraw();}        /// @brief Current overflow handling mode
        TextOverflow overflow() const { return overflow_; }

        // @brief Natural width = text width of the longest line + padding + border
        // @note Returns the explicit value when width was set via SetSize. For multi-line text, takes the max across lines, not the sum.
        float hintWidth() const override;

        /// @brief Natural height = line count x line height + padding + border
        /// Line height comes from `lineHeight` (0 uses the font-measured line height);
        /// line count is the number of `\n` (no automatic wrapping).
        float hintHeight() const override;

    protected:
        /// @brief Default box style takes the theme label section (no border, no background, no padding)
        const BoxStyle& themeBox(const Theme& t) const override;
        /// @brief Default text style takes the theme label section
        const TextStyle& themeText(const Theme& t) const override;

        /// @brief Paints: splits lines by '\n' + overflow handling + per-line alignment
        void paintContent(FrameCollector& fc) const override;

        // Widget-level clipping is always on (BoxWidget default), so text never paints outside the outer border.
        // overflow only controls how the content-area layer handles text that does not fit:
        // Visible -> no truncation; Clip -> hard clip at content edge; Ellipsis -> truncate + "...".

    private:
        TextOverflow overflow_ = TextOverflow::Ellipsis;
    };

} // namespace Kit
