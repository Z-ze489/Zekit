// ZeMarkdown.h - Markdown to HTML
#pragma once

#include <map>
#include <string>
#include <vector>

namespace Kit {

// Reference link definition
struct MarkdownRef {
    std::string dest;
    std::string title;
};

// Lightweight Markdown renderer: CommonMark core plus GFM tables, strikethrough and task lists
class Markdown {
public:
    Markdown();
    ~Markdown();

    // Render Markdown to an HTML fragment
    std::string ToHtml(const std::string& markdown);

    // Convert soft line breaks to <br>
    void SetSoftBreakAsBr(bool enable);

    // Pass raw HTML through unchanged
    void SetAllowRawHtml(bool enable);

    // GFM extension switches
    void SetEnableTables(bool enable);
    void SetEnableStrikethrough(bool enable);
    void SetEnableTaskList(bool enable);

    // Automatic bare-link detection
    void SetEnableAutolink(bool enable);

    // Maximum nesting depth
    void SetMaxNesting(int depth);

private:
    enum class BlockType {
        Paragraph,
        Heading,
        Blockquote,
        UnorderedList,
        OrderedList,
        CodeBlock,
        HorizontalRule,
        HtmlBlock,
        Table,
        ListItem
    };

    struct Block {
        BlockType type = BlockType::Paragraph;
        int level = 0;                 // Heading level
        bool ordered = false;          // Ordered list
        bool tight = true;             // Tight list
        std::string content;           // Block content
        std::string language;          // Code block language
        std::string startNumber = "1"; // Ordered list start number
        std::vector<Block> items;      // List items
        std::vector<Block> children;   // Child blocks
        std::vector<std::vector<std::string>> rows; // Table rows
        std::vector<int> align;        // Table alignment
    };

    using LinkRef = MarkdownRef;

    // Block parsing and rendering
    std::vector<Block> ParseBlocks(const std::vector<std::string>& lines, int depth,
                                   const std::vector<unsigned char>* lazy = nullptr,
                                   bool* sawBlankBetweenBlocks = nullptr);
    std::string RenderBlocks(const std::vector<Block>& blocks, bool tight);
    void RenderBlocksInto(const std::vector<Block>& blocks, bool tight, std::string& html);
    void RenderBlockInto(const Block& block, bool tight, std::string& html);
    bool TryParseList(const std::vector<std::string>& lines, size_t& i, int depth,
                      Block& out);
    bool TryParseBlockquote(const std::vector<std::string>& lines, size_t& i, int depth,
                            Block& out, const std::vector<unsigned char>* inLazy = nullptr);
    bool TryParseTable(const std::vector<std::string>& lines, size_t& i, Block& out);
    bool TryParseHtmlBlock(const std::vector<std::string>& lines, size_t& i, Block& out);
    bool TryParseFence(const std::vector<std::string>& lines, size_t& i, Block& out);
    bool TryParseIndentedCode(const std::vector<std::string>& lines, size_t& i, Block& out);
    bool TryParseLinkDefinition(const std::vector<std::string>& lines, size_t& i);
    bool TryParseSetextHeading(const std::string& paraContent,
                               const std::vector<std::string>& lines, size_t& i,
                               Block& out);

    // Inline rendering
    std::string RenderInline(const std::string& text, int depth) const;

    // Helpers
    static std::string Trim(const std::string& s);
    static std::string RTrim(const std::string& s);
    static std::string EscapeHtml(const std::string& text, bool inAttribute = false);
    static bool IsBlankLine(const std::string& line);

    bool m_softBreakAsBr = false;
    bool m_allowRawHtml = true;
    bool m_enableTables = true;
    bool m_enableStrikethrough = true;
    bool m_enableTaskList = true;
    bool m_enableAutolink = false;
    int m_maxNesting = 64;

    std::map<std::string, LinkRef> m_refs; // Reference link table
};

} // namespace Kit
