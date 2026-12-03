/// @file ZeIndicator.h
/// @brief Appearance vocabulary for indicators: container shape / check mark / radio mark
/// Enums only;
/// paint implementation lives in ZeIndicatorPaint.h. Defaults: Checkbox Square+Tick, RadioButton Circle+Dot.

#pragma once

namespace Kit {

    /// @brief Shape of the indicator container (shared by checkbox and radio button)
    /// The container is the ring/box around the mark; the shape affects only the container, not the mark drawn inside.
    /// Square is the checkbox default, Circle the radio button default.
    enum class IndicatorShape {
        Square,     /// < square (small corner radius, about 22% of the side length) -- checkbox default
        Rounded,    /// < square (large corner radius, about 34% of the side length)
        Circle,     /// < circle -- radio button default
        Diamond     /// < diamond (square rotated 45 degrees)
    };

    /// @brief Mark drawn inside the container when a checkbox is checked
    /// Drawn only when checked; the indeterminate state always draws a horizontal bar regardless of this enum.
    /// Mark color is chosen automatically by the container during paint.
    enum class CheckMark {
        Tick,       /// < tick (two-segment polyline) -- default
        Cross,      /// < cross (two diagonals)
        Plus,       /// < plus (horizontal and vertical segments)
        Dot,        /// < solid dot
        Bar,        /// < a thick horizontal bar (the "switch is on" feel)
        Fill,       /// < no symbol, the whole container is filled with the accent color
        Star        /// < five-pointed star
    };

    /// @brief Mark drawn inside the container when a radio button is selected
    /// Unselected: hollow ring/box in stroke color; selected: filled with accent color and the mark is drawn.
    /// Kept separate from `CheckMark` because only a few symbols make sense in a square container.
    enum class RadioMark {
        Dot,        /// < solid dot at the center -- default (the classic donut plus core look)
        Fill,       /// < no symbol, the whole container is filled ("solid circle")
        Ring,       /// < thick ring (the center keeps the background color, forming a "hollow thick ring")
        Tick,       /// < tick (same line set as the checkbox)
        Bar         /// < a thick horizontal bar
    };

} // namespace Kit
