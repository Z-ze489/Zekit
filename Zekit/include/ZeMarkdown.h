// ZeMarkdown.h - Markdown 转 HTML
#pragma once

#include <map>
#include <string>
#include <vector>

namespace Kit {

// 引用式链接定义
struct MarkdownRef {
    std::string dest;
    std::string title;
};

// 轻量 Markdown 渲染器，支持 CommonMark 主体与 GFM 表格、删除线、任务列表
class Markdown {
public:
    Markdown();
    ~Markdown();

    // Markdown 转 HTML 片段
    std::string ToHtml(const std::string& markdown);

    // 软换行是否转为 <br>
    void SetSoftBreakAsBr(bool enable);

    // 是否透传原始 HTML
    void SetAllowRawHtml(bool enable);

    // GFM 扩展开关
    void SetEnableTables(bool enable);
    void SetEnableStrikethrough(bool enable);
    void SetEnableTaskList(bool enable);

    // 裸链接自动识别
    void SetEnableAutolink(bool enable);

    // 最大嵌套层数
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
        int level = 0;                 // 标题等级
        bool ordered = false;          // 有序列表
        bool tight = true;             // 紧凑列表
        std::string content;           // 块内容
        std::string language;          // 代码块语言
        std::string startNumber = "1"; // 有序列表起始编号
        std::vector<Block> items;      // 列表项
        std::vector<Block> children;   // 子块
        std::vector<std::vector<std::string>> rows; // 表格行
        std::vector<int> align;        // 表格对齐
    };

    using LinkRef = MarkdownRef;

    // 块级解析与渲染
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

    // 行内渲染
    std::string RenderInline(const std::string& text, int depth) const;

    // 工具函数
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

    std::map<std::string, LinkRef> m_refs; // 引用式链接表
};

} // namespace Kit
