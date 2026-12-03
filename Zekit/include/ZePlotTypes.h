/// @file ZePlotTypes.h
/// @brief Plot data contract: PlotVertex (vertex) and PlotText (text annotation)
/// Coordinates are local pixel coordinates of the widget content area: origin top-left, X right, Y down, no DPI scaling.

#pragma once

#include "color4f.h"      // Color4f (the default color source for PlotText)

#include <cstddef>
#include <string>

namespace Kit {

    /// @brief A plot vertex: position + color
    /// Every three consecutive vertices form one triangle; the batch is drawn as appended, no index needed.
    /// The six fields are tightly packed with no padding, so the batch can be passed as contiguous memory.
    struct PlotVertex {
        float x = 0.0f;   /// < X coordinate (widget content area pixels, origin at top-left)
        float y = 0.0f;   /// < Y coordinate (widget content area pixels, Y axis downward)
        float r = 0.0f;   /// < Red component (0.0 ~ 1.0)
        float g = 0.0f;   /// < Green component (0.0 ~ 1.0)
        float b = 0.0f;   /// < Blue component (0.0 ~ 1.0)
        float a = 1.0f;   /// < Opacity (0.0 = fully transparent, 1.0 = fully opaque)
    };

    static_assert(sizeof(PlotVertex) == 6 * sizeof(float),
        "PlotVertex must be exactly 6 tightly packed floats");

    /// @brief Horizontal alignment of the text anchor relative to x
    /// Determines which edge the passed-in `x` refers to: price axis labels are usually right-aligned, time axis dates centered.
    enum class PlotTextAlign {
        Left,     /// < x is the left edge of the text
        Center,   /// < x is the horizontal midpoint of the text
        Right,    /// < x is the right edge of the text
    };

    /// @brief A piece of annotation text
    /// @note `y` is the top edge of the text, not the baseline or center;
    /// the render layer converts it to a baseline internally.
    /// @note The font exposes only font size and bold; for other fonts, place a Kit::Label widget directly.
    struct PlotText {
        std::string   text;                            /// < Text content (UTF-8, may contain '\n' line breaks)
        float         x = 0.0f;                        /// < Anchor X coordinate (meaning determined by align)
        float         y = 0.0f;                        /// < Y coordinate of the text top edge
        unsigned      pixelSize = 12;                  /// < Font size (pixels)
        bool          bold = false;                    /// < Whether bold
        PlotTextAlign align = PlotTextAlign::Left;     /// < Which edge of the text x refers to
        Color4f       color = Color4f(0.0f, 0.0f, 0.0f, 1.0f);   /// < Text color (default opaque black)
    };

} // namespace Kit
