/// @file ZeTextArea.h
/// @brief Multi-line text box: soft wrap, vertical scroll, up/down lines, Tab indent;
/// editing kernel is in TextEditBase.
/// Enter inserts a line break (Ctrl+Enter submits); Tab inserts indent;

#pragma once
#include "ZeTextEditBase.h"

#include <string>
#include <string_view>

namespace Kit {

    /// @brief Multi-line text box
    /// Inherits Widget -> BoxWidget -> TextWidget -> TextEditBase -> TextArea;
    /// theme uses t.input.box / t.input.text, same as the input box.
    /// Text block is always top-left aligned (see ApplyTheme).
    class TextArea : public TextEditBase {
    public:
        /// @brief Constructs a multi-line text box (focusable: `SetFocusable(true)` is declared in TextEditBase)
        /// @param placeholder Placeholder text (shown when content is empty, uses the theme muted color)
        explicit TextArea(std::string placeholder = std::string());

        // Layout switches

        /// @brief Soft wrap switch (default on)
        /// @param on true = overwide text wraps to the next line; false = no wrap, overwide text scrolls horizontally
        void SetWordWrap(bool on);
        bool isWordWrap() const { return wordWrap_; }

        /// @brief How many spaces one Tab equals (default 4, minimum 1)
        /// Only affects the indent inserted by the Tab key and expansion of pasted '\t';
        /// no literal '\t' is stored in the text.
        void SetTabWidth(int spaces);
        int tabWidth() const { return tabWidth_; }

        /// @brief Whether the Tab key inserts an indent (default true)
        /// @param on false = Tab returns to the window for focus traversal (disable it when keyboard navigation is wanted in a form)
        void SetTabInsertsIndent(bool on) {
            if (rejectIfMovedFrom(__func__)) return;
                tabInsertsIndent_ = on;  RequestWindowRedraw();}        bool isTabInsertsIndent() const { return tabInsertsIndent_; }

        /// @brief How many lines the self-reported natural height counts (default 4 lines)
        /// @note Only affects natural height when no explicit SetSize is given; an explicit size takes precedence.
        void SetVisibleLines(int lines);
        int visibleLines() const { return visibleLines_; }

        // -------------------------------------------------------------------
        // Theme
        // -------------------------------------------------------------------

        /// @brief Injects the theme, then pins the text block to top-left alignment.
        /// @note The theme's input section is tuned for the single-line box (vAlign = Middle);
        /// copying it to the multi-line box would float the block in the middle.
        /// Runs again on theme change, so the top alignment is not overwritten by the theme.
        void ApplyTheme(const Theme& t) override;

    protected:
        // Layout

        /// @brief Multi-line layout: split by `'\n'` into paragraphs, then soft-wrap within each paragraph (see class comment)
        void buildLayout(FrameCollector& fc, EditLayout& out) const override;

        /// @brief Natural width = default width + padding + border; an explicit `SetSize` takes precedence.
        float hintWidth() const override;
        /// @brief Natural height = line height x visible lines + padding + border (an explicit `SetSize` takes precedence)
        float hintHeight() const override;

        /// @brief Enter inserts a line break; Ctrl+Enter submits.
        bool acceptsNewline() const override { return true; }
        /// @brief Whether Tab inserts an indent (default yes); when disabled, Tab returns to the window for focus traversal.
        bool acceptsTab() const override { return tabInsertsIndent_; }
        /// @brief How many spaces one Tab equals
        int tabSpaces() const override { return tabWidth_; }

        /// @brief Up/Down: delegates to the editing kernel's remembered-column up-down movement;
        /// conversion happens at paint time.
        bool keyVerticalMove(int delta, bool select) override {
            return beginVerticalMove(delta, select);
        }

    private:
        /// @brief Paragraph wrapping: splits the segment `[begin, end)` into lines appended to `out.lines`
        /// @param all View of the whole text (used to slice substrings by absolute index)
        /// @param avail Available width (content area width; <= 0 degrades to "one line per paragraph")
        void wrapParagraph(FrameCollector& fc, std::string_view all,
            std::size_t begin, std::size_t end, bool hard,
            float avail, EditLayout& out) const;

        bool wordWrap_ = true;              /// < soft wrap switch
        bool tabInsertsIndent_ = true;      /// < whether Tab inserts an indent
        int  tabWidth_ = 4;                 /// < one Tab = how many spaces
        int  visibleLines_ = 4;             /// < how many lines the natural height counts
    };

} // namespace Kit
