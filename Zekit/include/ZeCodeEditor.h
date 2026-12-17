/// @file ZeCodeEditor.h
/// @brief Code editor: multi-line text editing plus pluggable syntax highlighting.
/// Overrides TextEditBase::paintLineToken to split each line via the highlighter and color each token;
/// editing core, cursor, selection and IME are untouched.

#pragma once
#include "ZeTextEditBase.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <cstddef>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace Kit {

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

        // Line-number gutter (default on): painted in the leading strip with theme code.gutterBackground /
        // code.lineNumber, separated from the code area (a soft-wrapped logical line shows one number).

        /// @brief Shows / hides the line-number gutter (default true)
        void SetShowLineNumbers(bool on);
        bool isShowLineNumbers() const { return showLineNumbers_; }

        /// @brief Paints the code text (with the content inset for the gutter), then the gutter background + numbers
        void paintContent(FrameCollector& fc) const override;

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

        std::shared_ptr<SyntaxHighlighter> highlighter_;   /// < syntax highlighter (nullable)
        Color4f tokenColor_[static_cast<int>(SyntaxTokenKind::Count)]; /// < color of each category
        /// Whether each category has been taken over by `SetTokenColor` (true = not overwritten on theme change)
        bool    tokenCustom_[static_cast<int>(SyntaxTokenKind::Count)] = {};
        bool    wordWrap_ = true;              /// < soft wrap switch
        bool    showLineNumbers_ = true;       /// < paint the leading line-number gutter
        bool    autoHeight_ = false;           /// < height adapts to wrapping result (fixed line count by default)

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
