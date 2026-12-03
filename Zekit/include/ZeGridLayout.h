#pragma once
#include "ZeLayoutBase.h"

// Grid layout: equal-width columns, equal height within a row, filled row by row from top to bottom.
// Only reads column count / columnGap / rowGap / padding;
// justifyContent, alignItems, alignSelf, flexGrow and margin have no effect.
// Item spacing is controlled uniformly by columnGap / rowGap.

namespace Kit {
    class GridLayout : public LayoutBase {
    public:
        GridLayout();

        /// @brief Sets the column count (items fill row by row in add order)
        /// @param columns Column count (treated as 1 when < 1)
        void SetColumns(int columns);
        int columns() const { return columns_; }

        void DoLayout() override;
        void Paint(FrameCollector& fc) const override;

    private:
        int columns_ = 1;
    };
}
