#pragma once
#include "ZeLayoutBase.h"

#include <vector>

// Horizontal layout: children are arranged in a single row from left to right

namespace Kit {
    class HBoxLayout : public LayoutBase {
    public:
        HBoxLayout();

        /// @brief Enables wrapping button-row mode (natural button widths, cap, 2+ rows when overflowing).
        /// @param maxItemWidth Per-button maximum natural width (default 180px)
        /// @param rowGap Gap between button edges of adjacent rows (default 8px)
        /// @param stackBelowWidth When > 0 and the row's inner width is below this threshold, 2+ buttons split into two rows
        void SetButtonRowWrap(float maxItemWidth = 180.0f, float rowGap = 8.0f, float stackBelowWidth = 0.0f);
        bool buttonRowWrap() const { return wrap_; }

        void DoLayout() override;
        void Paint(FrameCollector& fc) const override;

        float hintHeightFor(float availWidth) const override;
        bool heightDependsOnWidth() const override { return wrap_; }

    private:
        struct WrapRow {
            std::vector<Widget*> items;
            std::vector<float>   widths;     // outer width including margins
            float width = 0.0f;
            float maxContentH = 0.0f;
            float boxH = 0.0f;
        };

        std::vector<WrapRow> computeWrapRows(float availWidth) const;
        void layoutButtonWrap();

        bool  wrap_ = false;
        float wrapMaxItemWidth_ = 180.0f;
        float wrapRowGap_ = 8.0f;
        float wrapStackBelowWidth_ = 0.0f;
        float wrapRowMinH_ = 0.0f;
    };
}
