// ZeMarkdownUI.h: self-contained Markdown rich-document widget.
//
// Blocks: headings h1-h6, paragraphs, block quotes, ordered/unordered lists
// (nested, GFM task lists), fenced code blocks with a language label, GFM
// tables, horizontal rules, image blocks and HTML blocks degraded to
// monospace text.
// Inlines: bold, italic, strikethrough, inline code, links, inline images and
// soft line breaks.
//
// The widget owns an internal ScrollView (it derives from ScrollView), an
// internal document child, layout/selection/rendering state and asynchronous
// image decoding through ImageStore; callers do not wrap it in another scroller.

#pragma once

#include "ZeScrollView.h"
#include "ZeTheme.h"
#include "FontDesc.h"
#include "color4f.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace Kit {

    // Logical block category (used for per-block style overrides).
    enum class BlockKind {
        Paragraph = 0,
        Heading,
        Heading1,
        Heading2,
        Heading3,
        Heading4,
        Heading5,
        Heading6,
        Code,
        Quote,
        Table,
        List,
        Image,
        HorizontalRule,
        Html
    };

    // Per-block override layer applied on top of MarkdownUIStyle.
    // Sentinel values mean "inherit":
    //   colors with alpha == 0, font.pixelSize == 0, fontSize == 0, padding < 0,
    //   spacingBefore / spacingAfter < 0, radius < 0.
    inline FontDesc EmptyBlockFont() {
        FontDesc f;
        f.pixelSize = 0;
        return f;
    }

    struct BlockStyle {
        Color4f  background{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f  textColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f  borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f  accentColor{ 0.0f, 0.0f, 0.0f, 0.0f };   // quote bar / code language label / list marker / rule
        FontDesc font = EmptyBlockFont();                 // pixelSize 0 = inherit
        float    fontSize = 0.0f;
        float    padding = -1.0f;
        float    spacingBefore = -1.0f;
        float    spacingAfter = -1.0f;
        float    radius = -1.0f;
    };

    // Visual style of the whole document. All fields are plain values so the
    // structure can be copied, compared and edited by callers.
    struct MarkdownUIStyle {
        // Body typography
        FontDesc bodyFont{};
        float    bodyFontSize = 15.0f;      // pixels
        float    lineHeight = 1.55f;        // multiplier of the font's natural line height
        Color4f  textColor{ 0.06f, 0.09f, 0.16f, 1.0f };
        Color4f  backgroundColor{ 1.0f, 1.0f, 1.0f, 1.0f };

        // Headings
        Color4f  headingColor{ 0.06f, 0.09f, 0.16f, 1.0f };
        float    headingScale = 1.25f;      // global multiplier for heading sizes (1.25 = default proportions)

        // Paragraph / block spacing
        float    paragraphSpacing = 12.0f;
        float    blockSpacing = 10.0f;

        // Block quote
        Color4f  quoteBarColor{ 0.15f, 0.39f, 0.92f, 1.0f };
        Color4f  quoteBgColor{ 0.95f, 0.96f, 0.98f, 1.0f };
        Color4f  quoteTextColor{ 0.22f, 0.27f, 0.36f, 1.0f };
        float    quoteBarWidth = 3.0f;
        float    quotePadding = 12.0f;

        // Inline code
        Color4f  inlineCodeColor{ 0.75f, 0.14f, 0.28f, 1.0f };
        Color4f  inlineCodeBgColor{ 0.93f, 0.94f, 0.96f, 1.0f };
        float    inlineCodePaddingX = 4.0f;

        // Fenced code block
        FontDesc codeFont{};
        float    codeFontSize = 13.0f;
        Color4f  codeTextColor{ 0.06f, 0.09f, 0.16f, 1.0f };
        Color4f  codeBgColor{ 0.95f, 0.96f, 0.98f, 1.0f };
        Color4f  codeBorderColor{ 0.86f, 0.88f, 0.92f, 1.0f };
        Color4f  codeLangColor{ 0.39f, 0.45f, 0.55f, 1.0f };
        Color4f  codeBg{ 0.95f, 0.96f, 0.98f, 1.0f };      // alias of codeBgColor
        float    codeBorderWidth = 1.0f;
        float    codePadding = 12.0f;
        float    codeLineHeight = 1.45f;
        bool     codeWrap = false;

        // Links
        Color4f  linkColor{ 0.15f, 0.39f, 0.92f, 1.0f };
        Color4f  linkHoverColor{ 0.12f, 0.29f, 0.72f, 1.0f };

        // Table
        Color4f  tableBorderColor{ 0.86f, 0.88f, 0.92f, 1.0f };
        Color4f  tableGrid{ 0.86f, 0.88f, 0.92f, 1.0f };   // alias of tableBorderColor
        Color4f  tableHeaderBgColor{ 0.95f, 0.96f, 0.98f, 1.0f };
        Color4f  tableHeaderBg{ 0.95f, 0.96f, 0.98f, 1.0f }; // alias of tableHeaderBgColor
        Color4f  tableTextColor{ 0.06f, 0.09f, 0.16f, 1.0f };
        Color4f  tableHeaderTextColor{ 0.06f, 0.09f, 0.16f, 1.0f };
        float    tableCellPaddingX = 10.0f;
        float    tableCellPaddingY = 6.0f;
        float    tableBorderWidth = 1.0f;

        // Lists
        Color4f  listMarkerColor{ 0.39f, 0.45f, 0.55f, 1.0f };
        float    listIndent = 22.0f;

        // Horizontal rule
        Color4f  hrColor{ 0.86f, 0.88f, 0.92f, 1.0f };
        float    hrThickness = 1.0f;

        // Selection
        Color4f  selectionColor{ 0.15f, 0.39f, 0.92f, 0.28f };

        // Image block placeholder / failure state
        Color4f  imagePlaceholderColor{ 0.95f, 0.96f, 0.98f, 1.0f };
        Color4f  imagePlaceholderBorderColor{ 0.84f, 0.87f, 0.92f, 1.0f };
        Color4f  imageAltColor{ 0.39f, 0.45f, 0.55f, 1.0f };

        // Layout
        float    maxContentWidth = 720.0f;  // 0 or negative = unlimited; content is centered when narrower
        float    maxWidth = 720.0f;         // alias of maxContentWidth
        float    padding = 16.0f;           // outer document padding

        // Builds the light/dark defaults for a Theme. Text colors are adjusted
        // to keep at least a 4.5:1 WCAG contrast against their own background.
        static MarkdownUIStyle FromTheme(const Theme& theme);
    };

    // Copy mode used by Ctrl+C / Copy().
    enum class CopyMode {
        PlainText,   // rendered plain text (paragraph breaks, list markers, code source)
        Markdown     // original Markdown fragment for the selected blocks
    };

    // Internal document child (painted only; hit testing is done by MarkdownUI).
    class MarkdownUIDocument;
    struct MarkdownUIData;

    // Markdown rich-document widget.
    //
    // Derives from ScrollView so vertical scrolling (scrollbar, mouse wheel,
    // touch drag) is built in. The document itself is one internal child whose
    // height is measured from the laid-out blocks.
    class MarkdownUI : public ScrollView {
    public:
        using BlockKind = ::Kit::BlockKind;
        using BlockStyle = ::Kit::BlockStyle;
        using CopyMode = ::Kit::CopyMode;

        // Statistics of the parsed document (useful for diagnostics/tests).
        struct DocumentStats {
            int headings = 0;
            int paragraphs = 0;
            int lists = 0;         // number of list groups
            int listItems = 0;
            int nestedLists = 0;   // items at depth > 0
            int tasks = 0;         // GFM task items
            int codeBlocks = 0;
            int tables = 0;
            int quotes = 0;
            int images = 0;        // image blocks
            int rules = 0;
            int htmlBlocks = 0;
            int bold = 0;
            int italic = 0;
            int strike = 0;
            int inlineCode = 0;
            int links = 0;
            int breaks = 0;
            int inlineImages = 0;
            std::size_t blocks = 0;
        };

        // Image decode states.
        struct ImageStats {
            int total = 0;
            int pending = 0;
            int loaded = 0;
            int failed = 0;
        };

        MarkdownUI();
        explicit MarkdownUI(std::string markdown);

        // ---- Content ----
        // Parses the Markdown and schedules layout. Calling it again with the
        // same content is a hash hit and returns without reparsing or relayout.
        void SetMarkdown(std::string markdown);
        const std::string& markdown() const;
        void Clear();

        // Base directory for relative image paths (empty = process cwd).
        void SetBasePath(std::string basePath);
        const std::string& basePath() const;

        // ---- Style ----
        void SetStyle(const MarkdownUIStyle& style);
        const MarkdownUIStyle& style() const;
        // Per-block override (Heading1..Heading6 override Heading; Heading is the shared base).
        void SetBlockStyle(BlockKind kind, const BlockStyle& style);
        void ClearBlockStyle(BlockKind kind);
        bool blockStyleOverridden(BlockKind kind) const;
        // Resolves the effective text color of a block type (applies block overrides).
        Color4f effectiveTextColor(BlockKind kind, int headingLevel = 1) const;

        // Code block wrapping switch (default off = horizontal scrolling).
        void SetCodeWrap(bool on);
        bool codeWrap() const;

        // ---- Selection / copy ----
        void SetSelectable(bool on);
        bool isSelectable() const;
        bool hasSelection() const;
        std::string selectedText() const;
        void SelectAll();
        void ClearSelection();
        bool Copy() const;
        void SetCopyMode(CopyMode mode);
        CopyMode copyMode() const;
        void SetOnCopied(std::function<void(const std::string&)> cb);

        // ---- Scrolling ----
        void SetScrollY(float y);
        float scrollY() const;
        float contentHeight() const;
        float contentWidth() const;
        // Scrolls a heading anchor into view. Returns false when the anchor is unknown.
        bool ScrollToAnchor(const std::string& id);
        // Optional edge callbacks (fired when the viewport reaches the top / bottom).
        void SetOnScrollTop(std::function<void()> cb);
        void SetOnScrollBottom(std::function<void()> cb);

        // ---- Links ----
        // Click callback; external links are reported here and never opened automatically.
        void SetOnLinkClick(std::function<void(std::string)> cb);
        std::string hoveredLink() const;

        // ---- Diagnostics ----
        DocumentStats documentStats() const;
        ImageStats imageStats() const;
        int parseCount() const;
        int layoutCount() const;
        int blockCount() const;
        // Block bounds in document-content coordinates (origin at the document
        // child's top-left, before scrolling; x/y already include padding/centering).
        bool blockBounds(int index, float& x, float& y, float& width, float& height) const;
        // Heading auto-slug helper (exposed so callers can compute anchor ids).
        static std::string SlugifyHeading(const std::string& text);

        // ---- Widget overrides ----
        void ApplyTheme(const Theme& theme) override;
        void SetEnabled(bool enabled) override;
        void Paint(FrameCollector& fc) const override;
        void DoLayout() override;
        bool fadesWhenDisabled() const override { return true; }
        Cursor cursorAt(float x, float y) const override;

        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;
        bool OnMouseMove(MouseEvent& e) override;
        bool OnMouseWheel(MouseEvent& e) override;
        void OnMouseLeave() override;
        bool OnKeyPress(KeyEvent& e) override;
        void OnFocusOut() override;
        bool OnTouchBegin(TouchEvent& e) override;
        bool OnTouchUpdate(TouchEvent& e) override;
        bool OnTouchEnd(TouchEvent& e) override;
        bool OnTouchCancel(TouchEvent& e) override;

    private:
        std::shared_ptr<MarkdownUIData> data_;
        MarkdownUIDocument* doc_ = nullptr;
    };

} // namespace Kit
