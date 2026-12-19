/// @file ZeCodeEditor.h
/// @brief Code editor: multi-line text editing plus pluggable syntax highlighting.
/// Overrides TextEditBase::paintLineToken to split each line via the highlighter and color each token;
/// editing core, cursor, selection and IME are untouched.

#pragma once
#include "ZeTextEditBase.h"
#include "ZeIcon.h"     // IconGlyph for completion items
#include "ZeTheme.h"    // the StyleSlot return type

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Kit {

    class EventFilter;

    /// @brief The category of a syntax token
    /// Semantic label only; CodeEditor maps it to a color via the active theme, so tokens carry no hard-coded colors.
    enum class SyntaxTokenKind {
        Default,     /// < plain text
        Keyword,     /// < keyword (if / for / class / int ...)
        String,      /// < string literal
        Number,      /// < numeric literal
        Comment,     /// < comment
        Preprocessor,/// < preprocessor directive (#include / #define ...)
        Identifier,  /// < identifier / function name / type name (optional, the highlighter may subdivide)
        Count        /// < sentinel (always last)
    };

    /// @brief A colored range within one line
    /// @details `begin`/`end` are UTF-8 byte indices (half-open `[begin, end)`) and must fall on character boundaries.
    /// Use `Utf8Boundaries` to get the boundaries when scanning by character.
    struct SyntaxToken {
        std::size_t     begin = 0;                 /// < start byte index
        std::size_t     end = 0;                   /// < end byte index (exclusive)
        SyntaxTokenKind kind = SyntaxTokenKind::Default;  /// < category
    };

    /// @brief Syntax highlighter interface (called once per line, no cross-line state)
    /// Tokens in `out` must be ascending, non-overlapping, cover `[0, line.size())`, and fall on UTF-8 boundaries.
    /// No cross-line state; multi-line constructs like block comments are left to the caller.
    class SyntaxHighlighter {
    public:
        virtual ~SyntaxHighlighter() = default;

        /// @brief Highlights one line of text
        /// @param line this line's text (UTF-8, without the trailing `'\n'`)
        /// @param out  output token list (cleared before the call)
        virtual void highlight(std::string_view line,
            std::vector<SyntaxToken>& out) const = 0;
    };

    /// @brief Built-in C/C++ highlighter (reference implementation)
    /// Stateless per-line: block comments are not tracked across lines, so a line starting with slash star is treated as a comment.
    /// Copy this class and replace the keyword table and scanning rules to add a language.
    class CppHighlighter : public SyntaxHighlighter {
    public:
        void highlight(std::string_view line,
            std::vector<SyntaxToken>& out) const override;
    };

    /// @brief One completion candidate shown in the completion popup.
    struct CompletionItem {
        std::string label;                  /// < Displayed and inserted text
        std::string detail;                 /// < Right-aligned secondary text (optional)
        IconGlyph   icon = IconGlyph::None; /// < Leading glyph (optional)
    };

    /// @brief Candidate source supplied by the host widget.
    /// @param prefix Identifier fragment immediately before the caret
    /// @param line   Zero-based logical line containing the caret
    /// @param col    Zero-based character column within that line
    using CompletionProvider = std::function<std::vector<CompletionItem>(
        std::string_view prefix, int line, int col)>;

    /// @brief Code editor widget: TextArea behavior plus syntax highlighting.
    /// Box, font and token colors come from the theme's `code` section;
    /// re-inject token colors on theme change, or identifiers stay near-black under a dark theme.
    /// The built-in light fallback is only the pre-theme initial value and is not readable under a dark theme.
    class CodeEditor : public TextEditBase {
    public:
        // Theme section patched by Kit::style<CodeEditor>;
        // declared by the widget so a type is never given a section it does not read.
        static CodeStyle& StyleSlot(Theme& t) { return t.code; }
        /// @brief Constructs a focusable editor with no highlighter attached (plain text).
        /// @param placeholder text shown when content is empty.
        explicit CodeEditor(std::string placeholder = std::string());

        // Syntax highlighting

        /// @brief Sets the syntax highlighter (`nullptr` = turn off highlighting, back to single color)
        /// @note Shared ownership: the same highlighter can be shared by multiple editors, avoiding duplicate allocation.
        void SetHighlighter(std::shared_ptr<SyntaxHighlighter> h);
        std::shared_ptr<SyntaxHighlighter> Highlighter() const { return highlighter_; }

        /// @brief Color of each token category, applied after the highlighter splits tokens.
        /// @details Initialized from the light theme; re-injected from `Theme::code.tokenXxx` on attach or theme change.
        /// @note A category set via `SetTokenColor` is flagged as overridden and no longer changed by theme switches.
        void SetTokenColor(SyntaxTokenKind kind, const Color4f& c);

        // Layout switches (aligned with TextArea: soft wrap / Tab indent / visible lines)

        /// @brief Soft wrap switch (on by default)
        void SetWordWrap(bool on);
        bool isWordWrap() const { return wordWrap_; }

        /// @brief How many spaces one Tab equals (default 4)
        void SetTabWidth(int spaces);
        int tabWidth() const { return tabWidth_; }

        /// @brief How many lines the natural height is based on (default 8 lines, more than the text box)
        /// @note After `SetAutoHeight(true)` is enabled, this only serves as a fallback when the parent container gives no width.
        void SetVisibleLines(int lines);

        /// @brief Height adapts to content: grows by the actual wrapped line count (off by default).
        /// When on, the parent must give a width first, then query height; requires SetWordWrap(true) to take effect.
        /// When off, height is fixed by SetVisibleLines and overflow scrolls inside.
        void SetAutoHeight(bool on);
        bool isAutoHeight() const { return autoHeight_; }

        /// @brief Theme injection: sets the background to the code area colors + re-injects each token color
        void ApplyTheme(const Theme& t) override;

        // Visual polish switches (all on by default; with all three off the painted result is unchanged).

        /// @brief Highlights the caret's row across the text area (default true)
        void SetCurrentLineHighlight(bool on);
        bool isCurrentLineHighlight() const { return currentLineHighlight_; }

        /// @brief Draws one 1px vertical guide per indentation level (default true)
        void SetIndentGuides(bool on);
        bool isIndentGuides() const { return indentGuides_; }

        /// @brief Highlights the bracket pair adjacent to the caret (default true)
        void SetBracketMatch(bool on);
        bool isBracketMatch() const { return bracketMatch_; }

        // Line-number gutter (default on): painted in the leading strip with theme code.gutterBackground /
        // code.lineNumber, separated from the code area (a soft-wrapped logical line shows one number).

        /// @brief Shows / hides the line-number gutter (default true)
        void SetShowLineNumbers(bool on);
        bool isShowLineNumbers() const { return showLineNumbers_; }

        /// @brief Paints the code text (with the content inset for the gutter), then the gutter background + numbers
        void paintContent(FrameCollector& fc) const override;

        // ---- Code folding (line indices are 0-based logical lines) ----
        // Brace blocks ({}, [], ()) fold from the line containing an opening bracket to the line
        // containing its matching closing bracket. Consecutive indentation blocks are used as a
        // fallback for brace-less sources (Python/YAML): a line is foldable when the next non-blank
        // line is more indented, and the block runs until indentation returns to the base level.
        // A line that has a brace range uses it; indentation ranges are not added on brace heads or
        // inside brace blocks.

        /// @brief Enables / disables folding detection (default off). Turning it on also turns on the fold column.
        void SetFoldable(bool on);
        bool isFoldable() const { return foldable_; }

        /// @brief Shows / hides the 14px fold column (default follows SetFoldable).
        /// The column sits to the left of the line-number gutter, or at the far left when numbers are hidden.
        void SetFoldColumn(bool on);
        bool isFoldColumn() const { return foldColumn_; }
        float FoldColumnWidth() const { return 14.0f; }

        /// @brief All foldable start lines in ascending order (empty when folding is off).
        std::vector<int> foldableLines() const;
        /// @brief Fold range [head, tail] (inclusive) for a foldable start line; non-foldable returns {line, line}.
        std::pair<int, int> foldRangeAt(int line) const;
        /// @brief Collapses / expands the block starting at `headLine` (no-op when not foldable).
        void SetFold(int headLine, bool folded);
        /// @brief Toggles the block starting at `headLine`.
        void ToggleFold(int headLine) { SetFold(headLine, !isFolded(headLine)); }
        bool isFolded(int headLine) const;

        /// @brief Display line numbers (1-based) currently visible, skipping lines hidden by folds.
        std::vector<int> visibleLineNumbers() const;
        /// @brief 0-based logical line containing the caret, and the caret byte offset.
        int caretLine() const;
        std::size_t caretOffset() const { return caretByte(); }

        // ---- Find bar (Ctrl+F) ----
        // Overlay card at the widget's top-right (12px inset from right/top, 260px single-line input).
        // Typing filters live without touching the document text or the undo stack.
        // Esc restores the selection that existed before the bar was opened and clears highlights.

        /// @brief Opens the find bar (or, if already open, just focuses its input field without rebuilding state).
        void OpenFindBar();
        /// @brief Closes the find bar, clears match highlights and restores the pre-open selection.
        void CloseFindBar();
        bool isFindBarOpen() const { return findOpen_; }
        bool isFindFieldFocused() const { return findOpen_ && findFieldFocused_; }
        const std::string& FindQuery() const { return findQuery_; }
        bool isFindCaseSensitive() const { return findCaseSensitive_; }
        /// @brief Current match index (0-based) or -1 when there is no match.
        int FindCurrentMatch() const { return findCurrent_; }
        std::size_t FindMatchCount() const { return findMatches_.size(); }
        /// @brief Counter text shown in the bar ("3/17", "0/0").
        std::string FindCountText() const;
        /// @brief Moves the current match forward (wraps) and scrolls it into view.
        void FindNext();
        /// @brief Moves the current match backward (wraps) and scrolls it into view.
        void FindPrev();
        /// @brief Toggles the Aa case-sensitive switch and recomputes matches.
        void ToggleFindCaseSensitive();
        /// @brief Width of the single-line find input in pixels (260).
        float FindInputWidth() const { return 260.0f; }
        /// @brief Distance from the widget's right/top edges to the find bar (12).
        float FindBarInset() const { return 12.0f; }
        /// @brief Find bar card rect in widget-local coordinates.
        void FindBarRect(float& x, float& y, float& w, float& h) const;
        /// @brief Find input field rect in widget-local coordinates.
        void FindFieldRect(float& x, float& y, float& w, float& h) const;
        /// @brief Border color used for the find input on the last painted frame.
        Color4f FindInputBorderColor() const { return findFieldBorderColor_; }

        // ---- Completion popup ----
        // Triggered while typing an identifier (or forced with Ctrl+Space). The popup lists the
        // provider's candidates below the caret, flips above when it would leave the editor, and
        // accepts with Enter/Tab or a mouse click. Esc closes without reaching the editor.

        /// @brief Installs the candidate provider (empty = completion disabled and popup closed).
        void SetCompletionProvider(CompletionProvider p);
        /// @brief Whether the completion popup is currently shown.
        bool isCompletionOpen() const;
        /// @brief Index of the highlighted candidate (-1 when closed).
        int completionIndex() const;
        /// @brief Minimum identifier length that opens the popup on typing (default 2; 0 = every input).
        void SetCompletionMinChars(int n);
        /// @brief Maximum number of visible rows (default 8); extras scroll inside the popup.
        void SetCompletionMaxVisible(int n);
        /// @brief Opens the popup for the current prefix, ignoring the minimum-length threshold.
        void OpenCompletion();
        /// @brief Closes the popup without modifying the text.
        void CloseCompletion();

        /// @brief Number of candidates currently held by the open popup (0 when closed).
        int completionItemCount() const { return completionOpen_ ? static_cast<int>(completionItems_.size()) : 0; }
        /// @brief First visible candidate row index (0 when the list fits).
        int completionScrollOffset() const { return completionOpen_ ? completionScroll_ : 0; }
        /// @brief Last painted popup rect in window client coordinates; false when closed or not painted yet.
        bool completionPopupRect(float& px, float& py, float& pw, float& ph) const;

    protected:
        // Layout (same as TextArea: segmentation + soft wrap)
        void buildLayout(FrameCollector& fc, EditLayout& out) const override;
        float hintWidth() const override;
        float hintHeight() const override;

        /// @brief Real height at a given width; effective only when SetAutoHeight(true) is set.
        float hintHeightFor(float availWidth) const override;
        /// @brief Whether height depends on width (only when auto height is on and soft wrap is on)
        bool heightDependsOnWidth() const override {
            return autoHeight_ && wordWrap_;
        }

        /// @brief Leading line-number gutter width inside the content rect (0 when line numbers are off)
        float leadingContentInset() const override;

        bool acceptsNewline() const override { return true; }
        bool acceptsTab() const override { return true; }
        int tabSpaces() const override { return tabWidth_; }
        bool keyVerticalMove(int delta, bool select) override {
            return beginVerticalMove(delta, select);
        }

        // Find-bar event handling (field typing/keys and bar hit testing)
        bool OnKeyPress(KeyEvent& e) override;
        bool OnCharInput(KeyEvent& e) override;
        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseMove(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;
        void OnMouseLeave() override;
        bool OnMouseWheel(MouseEvent& e) override;
        void OnFocusOut() override;

        // Folding hooks into the editing core
        void onTextMutated() override;
        void paintLineOverlay(FrameCollector& fc, const EditLine& ln,
            std::string_view body, float lx, float ly,
            const TextMetrics& tm, const ColorSet& cs) const override;

        /// @brief Current-line band, indent guides and bracket-pair decoration (painted behind text)
        void paintBackdrop(FrameCollector& fc,
            float blockOffsetX, float blockOffsetY) const override;

        /// @brief Theme box takes the codeEditor section
        const BoxStyle& themeBox(const Theme& t) const override;
        /// @brief Theme text takes the codeEditor section
        const TextStyle& themeText(const Theme& t) const override;

        /// @brief Highlight coloring: hands the whole line to the highlighter to split into tokens, colors each segment
        void paintLineToken(FrameCollector& fc, std::string_view body,
            float lx, float ly, const TextMetrics& tm, const ColorSet& cs) const override;

    private:
        /// @brief Text width measurement function (`std::string_view` -> pixel width)
        /// Shared by paint time (via `FrameCollector`) and `hintHeightFor` (via `window()->MeasureText`), so the wrapping algorithm is not duplicated.
        /// Callers must supply a width function appropriate to their context.
        using WidthFn = std::function<float(std::string_view)>;

        /// @brief Wraps the whole text: splits by `'\n'`, hands each segment to `wrapParagraph`
        void wrapAll(const WidthFn& measure, float availW, EditLayout& out) const;

        /// @brief Text content hash (FNV-1a), used as the key for the `hintHeightFor` memo
        std::size_t textHash() const;

        /// @brief Paragraph wrapping (same algorithm as TextArea::wrapParagraph, width measurement injected)
        void wrapParagraph(const WidthFn& measure, std::string_view all,
            std::size_t begin, std::size_t end, bool hard,
            float avail, EditLayout& out) const;

        // ---- Folding internals ----
        // Maps every logical line byte offset helper used by folding/layout/painting.
        int logicalLineOfByte(std::size_t byte) const;
        std::size_t lineStartByte(int line) const;
        std::size_t lineEndByte(int line) const;
        std::vector<int> visibleLogicalLines(const std::map<int, int>& folded) const;
        bool isLineHidden(int line, const std::map<int, int>& folded) const;
        bool isLineHidden(int line) const { return isLineHidden(line, folded_); }
        int foldHeadAtPoint(float ax, float ay) const;
        void clampCaretVisible();
        void revealCaretLine(int line);

        // ---- Visual polish internals ----
        void paintCurrentLine(FrameCollector& fc, float offY) const;
        void paintIndentGuides(FrameCollector& fc, float offY) const;
        void paintBracketMatch(FrameCollector& fc, float offY) const;
        bool findBracketPair(std::size_t& openOff, std::size_t& closeOff) const;

        // ---- Find bar internals ----
        void refreshFindMatches(bool selectCurrent);
        void restoreFindSelection();
        void eraseFindFieldChar(bool before);
        void moveFindFieldCursor(int dir);
        void insertFindText(const std::string& utf8);
        void paintFindBar(FrameCollector& fc) const;
        void computeFindBarLayout(float& bx, float& by, float& bw, float& bh,
            float& fx, float& fy, float& fw, float& fh,
            float& caseX, float& prevX, float& nextX, float& closeX,
            float& btnY, float& btnS, float& countX, float& countW) const;

        bool        findOpen_ = false;
        bool        findFieldFocused_ = false;
        bool        findCaseSensitive_ = false;
        bool        findPressInBar_ = false;
        int         findHover_ = 0;                 // 0 none, 1 field, 2 Aa, 3 prev, 4 next, 5 close
        std::string findQuery_;
        std::size_t findFieldCursor_ = 0;           // Byte offset inside findQuery_
        std::vector<MatchRange> findMatches_;
        int         findCurrent_ = -1;              // 0-based current match index (-1 = none)
        std::size_t findSavedCaret_ = 0;            // Caret before the bar opened
        std::size_t findSavedAnchor_ = 0;           // Selection anchor before the bar opened
        std::size_t findOriginCaret_ = 0;           // Search origin ("nearest match after cursor")
        mutable Color4f findFieldBorderColor_{ 0.0f, 0.0f, 0.0f, 0.0f }; // Last painted input border

        std::shared_ptr<SyntaxHighlighter> highlighter_;   /// < syntax highlighter (nullable)
        Color4f tokenColor_[static_cast<int>(SyntaxTokenKind::Count)]; /// < color of each category
        /// Whether each category has been taken over by `SetTokenColor` (true = not overwritten on theme change)
        bool    tokenCustom_[static_cast<int>(SyntaxTokenKind::Count)] = {};
        bool    wordWrap_ = true;              /// < soft wrap switch
        bool    showLineNumbers_ = true;       /// < paint the leading line-number gutter
        bool    autoHeight_ = false;           /// < height adapts to wrapping result (fixed line count by default)
        bool    currentLineHighlight_ = true;  /// < highlight the caret row
        bool    indentGuides_ = true;          /// < draw indentation guides
        bool    bracketMatch_ = true;          /// < highlight the bracket pair next to the caret
        bool    foldable_ = false;             /// < folding enabled (default off; off state is pixel-identical)
        bool    foldColumn_ = false;           /// < 14px fold column left of the number gutter
        std::map<int, int> folded_;            /// < collapsed blocks: head line -> tail line (inclusive)
        int     foldHoverLine_ = -1;           /// < logical line whose fold arrow is hovered (-1 = none)

        // ---- Completion internals ----
        void extractCompletionPrefix(std::string& prefix, int& line, int& col) const;
        void queryCompletion(bool requireMinChars);
        void acceptCompletion();
        void moveCompletionIndex(int delta);
        void ensureCompletionVisible();
        void clampCompletionScroll();
        int  completionRowAt(float px, float py) const;
        int  completionVisibleCount() const;
        void paintCompletionPopup(FrameCollector& fc) const;
        void ensureCompletionFilter() const;
        void removeCompletionFilter();

        CompletionProvider completionProvider_;
        std::vector<CompletionItem> completionItems_;
        bool completionOpen_ = false;
        bool completionPressInside_ = false;
        int  completionIndex_ = 0;
        int  completionScroll_ = 0;
        int  completionMinChars_ = 2;
        int  completionMaxVisible_ = 8;
        mutable bool completionRectValid_ = false;
        mutable float completionX_ = 0.0f;
        mutable float completionY_ = 0.0f;
        mutable float completionW_ = 0.0f;
        mutable float completionH_ = 0.0f;
        mutable int   completionVisibleRows_ = 0;
        mutable std::shared_ptr<EventFilter> completionFilter_;
        mutable std::uint64_t completionFilterId_ = 0;

        // ---- `hintHeightFor` memo ----
        // Caches height by width + text hash + font size + line height; recompute when any key changes.
        // Needed because scrolling marks the parent dirty each frame, re-querying height of every code block.
        mutable float       memoW_ = -1.0f;    /// < last queried available width (-1 = invalid)
        mutable std::size_t memoHash_ = 0;     /// < last text hash
        mutable unsigned    memoFontPx_ = 0;   /// < last font size
        mutable float       memoLineH_ = -1.0f;/// < last `TextStyle::lineHeight`
        mutable float       memoH_ = 0.0f;     /// < last computed height
        int     tabWidth_ = 4;                 /// < how many spaces one Tab equals
        int     visibleLines_ = 8;             /// < how many lines the natural height is based on
    };

} // namespace Kit
