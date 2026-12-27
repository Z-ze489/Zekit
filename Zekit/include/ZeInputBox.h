/// @file ZeInputBox.h
/// @brief Single-line input box: layout, sizing and default size only; all editing behavior comes from TextEditBase.
/// Enter submits and pasted newlines fold into spaces;
/// Tab is not consumed so it reaches the window for focus traversal.

#pragma once
#include "ZeTextEditBase.h"

#include <string>

namespace Kit {

    /// @brief Single-line input box
    /// Theme uses the input section (t.input.box / t.input.text);
    /// focus turns the border primary, disabled grays it out, handled in TextEditBase.
    class InputBox : public TextEditBase {
    public:
        /// @brief Constructs the input box (focusable: `SetFocusable(true)` is declared in TextEditBase)
        /// @param placeholder Placeholder text (shown when content is empty, uses the theme muted color)
        explicit InputBox(std::string placeholder = std::string());

    protected:
        // Layout: the whole text is one line.

        /// @brief Single-line layout: produces one line `[0, Text().size())`
        /// @note When content is empty, the line width uses the placeholder text width, so the placeholder is not aligned as a zero-width line.
        void buildLayout(FrameCollector& fc, EditLayout& out) const override;

        // Natural size reporting (measurement protocol)

        /// @brief Natural width = text (or placeholder) width + caret width + padding + border
        /// @note Returns the explicit value if `SetSize` was called explicitly;
        /// when content is empty, measures by the placeholder text; if both are empty, falls back to the default width.
        /// Adds one caret width so the trailing caret is not clipped.
        float hintWidth() const override;

        /// @brief Natural height = one line of text height + padding + border
        /// The input box is always single-line, so the height is constant regardless of content or placeholder.
        float hintHeight() const override;
    };

} // namespace Kit
