#pragma once
#include "ZeLayoutBase.h"

// Flow layout: arranges horizontally, wraps automatically when items do not fit (short items in a row are vertically centered)
// Only reads rowGap / columnGap / margin / padding; items in a row are fixed to left alignment + vertical centering.
// justifyContent, alignItems / alignSelf and flexGrow have no effect.

namespace Kit {
    class FlowLayout : public LayoutBase {
    public:
        FlowLayout();

        void DoLayout() override;
        void Paint(FrameCollector& fc) const override;

        // Measurement protocol override: Flow's height depends on the width it is given.
        /// @brief Returns the height this layout needs after wrapping at the given width
        /// @param availWidth content width the parent intends to give, excluding this layout's padding
        /// @return height after wrapping, including top and bottom padding
        /// Trial pass is read-only and must use effectiveWidth/Height with the same grouping as DoLayout, or measured and laid-out heights disagree.
        float hintHeightFor(float availWidth) const override;

        /// @brief Always true: the parent must fix the width before querying height, since Flow height depends on width.
        bool heightDependsOnWidth() const override { return true; }
    };
}
