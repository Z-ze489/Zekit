/// @file ZeFlexStyle.h
/// @brief Flex layout style: rules for how a container arranges its child widgets.
/// Holds only container properties;
/// child item properties (alignSelf/flexGrow) and display/visibility/overflow belong to Widget.

#pragma once

namespace Kit {

    // Enums: pick one from a few fixed options

    /// @brief Main axis direction
    /// @note One direction only; reverse ordering is expressed by the order in which child items are added.
    enum class FlexDirection {
        Row,            /// < Horizontal: left to right
        Column          /// < Vertical: top to bottom
    };

    /// @brief Main axis alignment (how remaining space is distributed along the direction)
    enum class JustifyContent {
        Start,          /// < Align to start
        End,            /// < Align to end
        Center,         /// < Center
        SpaceBetween,   /// < Space between, evenly distributed in the middle
        SpaceAround,    /// < Half spacing on each side of every item
        SpaceEvenly     /// < Evenly distribute all spacing (including both ends)
    };

    /// @brief Cross axis alignment (how to align perpendicular to the direction)
    enum class AlignItems {
        Start,      /// < Align to start
        End,        /// < Align to end
        Center,     /// < Center
        Stretch,    /// < Stretch to fill the cross axis
        Baseline    /// < Align by text baseline
    };

    // Main structure: container flex layout style

    /// @brief Flex layout style
    /// Container-level rules shared by all child items; per-child overrides use Widget child properties.
    /// Default construction is horizontal arrangement, start alignment, no spacing.
    struct FlexStyle {
        // ---- Main axis ----
        FlexDirection direction = FlexDirection::Row;

        // ---- Alignment ----
        JustifyContent justifyContent = JustifyContent::Start;   /// < Main axis alignment
        AlignItems     alignItems = AlignItems::Stretch;     /// < Cross axis alignment

        // ---- Spacing ----
        float rowGap = 0.0f;   /// < Row spacing (effective for FlowLayout / multiple lines)
        float columnGap = 0.0f;   /// < Column spacing

        // ---- Convenience read/write ----
        // @brief Sets row and column spacing at once (rowGap = columnGap = g)
        void SetGap(float g) { rowGap = columnGap = g; }
    };

} // namespace Kit