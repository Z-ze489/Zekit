/// @file ZeTextStyle.h
/// @brief Text visual style: typography fields shared by all text-bearing widgets (Button/Label/Input/TextArea);
/// layout containers and cards do not use it.
/// @note FontDesc only describes which font is wanted;

#pragma once
#include "color4f.h"
#include "FontDesc.h"
#include "ZeBoxStyle.h"   // Reuses MultiStateColors (the single structure for per-state colors)

namespace Kit {

    // Enums: pick one from a few fixed options

    /// @brief Text horizontal alignment
    enum class TextHAlign {
        Left,
        Center,
        Right
    };

    /// @brief Text vertical alignment
    enum class TextVAlign {
        Top,
        Middle,
        Bottom
    };

    /// @brief Text decoration lines (only the three used by GUI)
    enum class TextDecoration {
        None,
        Underline,      /// < underline
        LineThrough,    /// < strikethrough
        Overline        /// < overline
    };

    // Main structure: text visual style

    /// @brief Text typography style
    /// Colors are per state;
    /// the remaining fields are single-valued. Default construction is invisible text (all colors transparent);
    /// Theme injects visual values.
    struct TextStyle {
        // ---- Font ----
        FontDesc font;

        // ---- Colors (per state) ----
        MultiStateColors colors;

        // ---- Alignment ----
        TextHAlign hAlign = TextHAlign::Center;
        TextVAlign vAlign = TextVAlign::Middle;

        // ---- Decoration ----
        TextDecoration decoration = TextDecoration::None;

        // ---- Line height / letter spacing ----
        float lineHeight = 0.0f;   /// < 0 = auto (follows font size)
        float letterSpacing = 0.0f;   /// < 0 = default letter spacing
    };

} // namespace Kit