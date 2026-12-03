/// @file ZeDivider.h
/// @brief Divider: a thin line (horizontal / vertical), optionally with a line of text in the middle
/// @details Draws the line via paintContent using drawutil::PaintHLine/PaintVLine;
/// BoxWidget appearance is transparent with padding 0.

#pragma once
#include "ZeBoxWidget.h"
#include "ZeTextStyle.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <string>

namespace Kit {

    /// @brief Divider orientation
    enum class DividerOrientation {
        Horizontal,   /// < Horizontal (default): width fills, height = line width
        Vertical      /// < Vertical: height fills, width = line width
    };

    /// @brief Divider widget
    class Divider : public BoxWidget {
    public:
        // Theme section patched by Kit::style<Divider>;
        // declared by the widget so a type is never given a section it does not read.
        static DividerStyle& StyleSlot(Theme& t) { return t.divider; }
        /// @brief Constructs
        /// @param orientation Orientation (default horizontal)
        explicit Divider(DividerOrientation orientation = DividerOrientation::Horizontal);

        // Orientation

        /// @brief Sets the orientation; requests relayout, swapping the meaning of main and cross axis.
        void SetOrientation(DividerOrientation o);
        DividerOrientation orientation() const { return orientation_; }

        /// @brief Whether horizontal
        bool isHorizontal() const { return orientation_ == DividerOrientation::Horizontal; }

        // Appearance (value interface)

        /// @brief Line color
        void SetColor(const Color4f& c);
        const Color4f& color() const { return color_; }

        /// @brief Line width (pixels); <= 0 is treated as 1
        void SetThickness(float px);
        float thickness() const { return thickness_; }

        /// @brief With text, the gap on both sides of the text (horizontal) / above and below (meaningless for vertical lines)
        void SetGap(float gap);
        float gap() const { return gap_; }

        // Text (horizontal dividers only)

        /// @brief Sets the line of text in the middle (empty string = a plain line)
        /// @note Vertical dividers ignore text.
        void SetLabel(std::string text);
        const std::string& label() const { return label_; }

        /// @brief Text style (color / font size / weight can be changed)
        TextStyle& labelStyle() { return labelStyle_; }
        const TextStyle& labelStyle() const { return labelStyle_; }

        // Measurement protocol: required for leaf widgets, otherwise they silently collapse in layouts.
        float hintWidth() const override;
        float hintHeight() const override;

        // @brief Injects from the theme `divider` section (line color / line width / gap / text style)
        void ApplyTheme(const Theme& t) override;

    protected:
        /// @brief Paints the line (with a gap for the middle text)
        void paintContent(FrameCollector& fc) const override;

    private:
        DividerOrientation orientation_ = DividerOrientation::Horizontal;
        Color4f color_{ 0.0f, 0.0f, 0.0f, 1.0f };
        float   thickness_ = 1.0f;
        float   gap_ = 8.0f;
        std::string label_;
        TextStyle   labelStyle_;
    };

} // namespace Kit
