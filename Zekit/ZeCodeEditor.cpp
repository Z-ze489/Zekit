#include "pch.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <vector>

#include "include/ZeCodeEditor.h"
#include "include/ZeIcon.h"
#include "include/Zekit.h"
#include "ZeFrameCollector.h"
#include "ZeDrawUtil.h"

namespace Kit {

    namespace {

        const char* const kCppKeywords[] = {
            "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor",
            "bool", "break", "case", "catch", "char", "char8_t", "char16_t", "char32_t",
            "class", "compl", "concept", "const", "consteval", "constexpr", "constinit",
            "const_cast", "continue", "co_await", "co_return", "co_yield", "decltype",
            "default", "delete", "do", "double", "dynamic_cast", "else", "enum",
            "explicit", "export", "extern", "false", "float", "for", "friend", "goto",
            "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept",
            "not", "not_eq", "nullptr", "operator", "or", "or_eq", "private", "protected",
            "public", "register", "reinterpret_cast", "requires", "return", "short",
            "signed", "sizeof", "static", "static_assert", "static_cast", "struct",
            "switch", "template", "this", "thread_local", "throw", "true", "try",
            "typedef", "typeid", "typename", "union", "unsigned", "using", "virtual",
            "void", "volatile", "wchar_t", "while", "xor", "xor_eq",
            "include", "define", "ifdef", "ifndef", "endif", "elif", "pragma", "undef"
        };

        bool isKeyword(std::string_view w) {
            for (const char* kw : kCppKeywords) {
                if (w == std::string_view(kw)) return true;
            }
            return false;
        }

        bool isIdentStart(unsigned char c) {
            return std::isalpha(c) || c == '_';
        }
        bool isIdentChar(unsigned char c) {
            return std::isalnum(c) || c == '_';
        }
        bool isDigit(unsigned char c) {
            return std::isdigit(c);
        }

        std::string encodeUtf8Cp(char32_t c) {
            const uint32_t cp = static_cast<uint32_t>(c);
            if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return {};
            std::string out;
            if (cp < 0x80) {
                out.push_back(static_cast<char>(cp));
            } else if (cp < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else if (cp < 0x10000) {
                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            return out;
        }

        // Colors / metrics of the find bar (widget-local geometry constants).
        constexpr float kFindInset = 12.0f;
        constexpr float kFindFieldW = 260.0f;
        constexpr float kFindFieldH = 28.0f;
        constexpr float kFindBarH = 40.0f;
        constexpr float kFindPadX = 6.0f;
        constexpr float kFindPadY = 6.0f;
        constexpr float kFindCountW = 46.0f;
        constexpr float kFindCaseW = 28.0f;
        constexpr float kFindBtn = 26.0f;
        constexpr float kFindGap1 = 6.0f;
        constexpr float kFindGap2 = 4.0f;
        constexpr float kFindGap3 = 2.0f;

        // Completion popup metrics (widget-local geometry constants).
        constexpr float kCplRowH = 24.0f;
        constexpr float kCplMinW = 160.0f;
        constexpr float kCplMaxW = 320.0f;
        constexpr float kCplPadX = 8.0f;
        constexpr float kCplPadY = 4.0f;
        constexpr float kCplIconW = 14.0f;
        constexpr float kCplIconGap = 6.0f;
        constexpr float kCplDetailGap = 12.0f;
        constexpr float kCplGap = 2.0f;
        constexpr float kCplRadius = 6.0f;

        bool isCompletionIdentChar(unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '_' || c == '$';
        }
        bool isCompletionIdentChar(char32_t c) {
            return c < 0x80 && isCompletionIdentChar(static_cast<unsigned char>(c));
        }

        // Window-level key filter installed only while the completion popup is open:
        // the window consumes Tab for focus traversal before widget dispatch, so Tab-to-accept
        // must be caught here first.
        class CompletionKeyFilter final : public EventFilter {
        public:
            explicit CompletionKeyFilter(std::function<bool(Window&, KeyEvent&)> fn)
                : fn_(std::move(fn)) {}
            bool onKey(Window& win, KeyEvent& e) override {
                return fn_ ? fn_(win, e) : false;
            }
        private:
            std::function<bool(Window&, KeyEvent&)> fn_;
        };

        Color4f findErrorColor(const Theme& th) {
            if (Themes::Luminance(th.bg) < 0.5f) return th.danger;
            return Color4f::FromHex(0xEF4444);
        }

        // ---- Code folding detection helpers ----

        struct FoldLineSpan {
            std::size_t begin = 0;
            std::size_t end = 0;
        };

        using FoldMap = std::map<int, int>;   // head line -> tail line (inclusive)

        std::vector<FoldLineSpan> splitLogicalLines(const std::string& text) {
            std::vector<FoldLineSpan> out;
            std::size_t start = 0;
            for (;;) {
                const std::size_t nl = text.find('\n', start);
                FoldLineSpan s;
                s.begin = start;
                s.end = (nl == std::string::npos) ? text.size() : nl;
                out.push_back(s);
                if (nl == std::string::npos) break;
                start = nl + 1;
            }
            return out;
        }

        bool isBlankView(std::string_view s) {
            for (char c : s) {
                if (c != ' ' && c != '\t' && c != '\r') return false;
            }
            return true;
        }

        int lineIndentColumns(std::string_view s) {
            int col = 0;
            for (char c : s) {
                if (c == ' ') ++col;
                else if (c == '\t') col = ((col / 4) + 1) * 4;
                else break;
            }
            return col;
        }

        bool bracketsMatch(char open, char close) {
            return (open == '{' && close == '}') ||
                   (open == '[' && close == ']') ||
                   (open == '(' && close == ')');
        }

        // Detects foldable blocks:
        //  1) matching bracket pairs spanning multiple lines (the line of the opening bracket
        //     through the line of the matching closing bracket);
        //  2) indentation blocks (head + more-indented following lines, at least 2 lines).
        // Brackets take priority: a line with a bracket range is not given an indentation range,
        // and indentation ranges are suppressed inside bracket blocks. This makes indentation a
        // fallback for bracket-less sources while keeping brace languages precise.
        FoldMap detectFoldRanges(const std::string& text) {
            const std::vector<FoldLineSpan> lines = splitLogicalLines(text);
            FoldMap braceByHead;

            struct OpenBracket { char ch; int line; };
            std::vector<OpenBracket> stack;
            bool blockComment = false;

            for (int li = 0; li < static_cast<int>(lines.size()); ++li) {
                const std::string_view view(text.data() + lines[li].begin,
                    lines[li].end - lines[li].begin);
                const std::size_t n = view.size();
                char quote = 0;
                for (std::size_t i = 0; i < n;) {
                    const char c = view[i];
                    if (blockComment) {
                        if (c == '*' && i + 1 < n && view[i + 1] == '/') {
                            blockComment = false;
                            i += 2;
                        } else {
                            ++i;
                        }
                        continue;
                    }
                    if (quote) {
                        if (c == '\\') { i += (i + 1 < n) ? 2 : 1; continue; }
                        if (c == quote) quote = 0;
                        ++i;
                        continue;
                    }
                    if (c == '/' && i + 1 < n && view[i + 1] == '/') break;
                    if (c == '/' && i + 1 < n && view[i + 1] == '*') {
                        blockComment = true;
                        i += 2;
                        continue;
                    }
                    if (c == '"' || c == '\'') { quote = c; ++i; continue; }
                    if (c == '{' || c == '[' || c == '(') {
                        stack.push_back({ c, li });
                    } else if (c == '}' || c == ']' || c == ')') {
                        if (!stack.empty() && bracketsMatch(stack.back().ch, c)) {
                            const OpenBracket o = stack.back();
                            stack.pop_back();
                            if (li > o.line) {
                                auto it = braceByHead.find(o.line);
                                if (it == braceByHead.end() || li > it->second)
                                    braceByHead[o.line] = li;
                            }
                        }
                    }
                    ++i;
                }
            }

            FoldMap indentByHead;
            const int lineCount = static_cast<int>(lines.size());
            for (int i = 0; i + 1 < lineCount; ++i) {
                const std::string_view cur(text.data() + lines[i].begin,
                    lines[i].end - lines[i].begin);
                const std::string_view next(text.data() + lines[i + 1].begin,
                    lines[i + 1].end - lines[i + 1].begin);
                if (isBlankView(cur) || isBlankView(next)) continue;
                const int base = lineIndentColumns(cur);
                if (lineIndentColumns(next) <= base) continue;
                int tail = i + 1;
                for (int j = i + 2; j < lineCount; ++j) {
                    const std::string_view v(text.data() + lines[j].begin,
                        lines[j].end - lines[j].begin);
                    if (isBlankView(v)) continue;
                    if (lineIndentColumns(v) > base) tail = j;
                    else break;
                }
                indentByHead[i] = tail;
            }

            FoldMap result = braceByHead;
            for (const auto& kv : indentByHead) {
                if (braceByHead.count(kv.first)) continue;   // bracket priority on the same head
                bool insideBrace = false;
                for (const auto& br : braceByHead) {
                    if (kv.first > br.first && kv.first <= br.second) {
                        insideBrace = true;
                        break;
                    }
                    if (br.first > kv.first) break;
                }
                if (insideBrace) continue;
                result[kv.first] = kv.second;
            }
            return result;
        }
    }

    void CppHighlighter::highlight(std::string_view line,
        std::vector<SyntaxToken>& out) const {
        out.clear();

        const std::size_t n = line.size();
        std::size_t i = 0;

        {
            std::size_t j = 0;
            while (j < n && (line[j] == ' ' || line[j] == '\t')) ++j;
            if (j < n && line[j] == '#') {
                out.push_back({ 0, n, SyntaxTokenKind::Preprocessor });
                return;
            }
        }

        while (i < n) {
            const unsigned char c = static_cast<unsigned char>(line[i]);

            if (c == '/' && i + 1 < n && line[i + 1] == '/') {
                out.push_back({ i, n, SyntaxTokenKind::Comment });
                i = n;
                break;
            }

            if (c == '/' && i + 1 < n && line[i + 1] == '*') {
                std::size_t end = line.find("*/", i + 2);
                if (end == std::string_view::npos) end = n;
                else end += 2;
                out.push_back({ i, end, SyntaxTokenKind::Comment });
                i = end;
                continue;
            }

            if (c == '"' || c == '\'') {
                const char q = static_cast<char>(c);
                std::size_t j = i + 1;
                while (j < n) {
                    if (line[j] == '\\') { j += 2; continue; }
                    if (line[j] == q) { ++j; break; }
                    ++j;
                }
                out.push_back({ i, j, SyntaxTokenKind::String });
                i = j;
                continue;
            }

            if (isDigit(c)) {
                std::size_t j = i;
                while (j < n && (std::isalnum(static_cast<unsigned char>(line[j]))
                    || line[j] == '.' || line[j] == '_')) ++j;
                out.push_back({ i, j, SyntaxTokenKind::Number });
                i = j;
                continue;
            }

            if (isIdentStart(c)) {
                std::size_t j = i;
                while (j < n && isIdentChar(static_cast<unsigned char>(line[j]))) ++j;
                const bool kw = isKeyword(line.substr(i, j - i));
                out.push_back({ i, j, kw ? SyntaxTokenKind::Keyword
                                         : SyntaxTokenKind::Identifier });
                i = j;
                continue;
            }

            ++i;
        }

        std::vector<SyntaxToken> merged;
        merged.reserve(out.size() + 4);
        std::size_t cursor = 0;
        for (const SyntaxToken& t : out) {
            if (t.begin > cursor)
                merged.push_back({ cursor, t.begin, SyntaxTokenKind::Default });
            merged.push_back(t);
            cursor = t.end;
        }
        if (cursor < n)
            merged.push_back({ cursor, n, SyntaxTokenKind::Default });
        out.swap(merged);
    }

    CodeEditor::CodeEditor(std::string placeholder)
        : TextEditBase(std::move(placeholder)) {
        SetDefaultSize(480.0f, 240.0f);

        textStyle_.hAlign = TextHAlign::Left;
        textStyle_.vAlign = TextVAlign::Top;

        tokenColor_[static_cast<int>(SyntaxTokenKind::Default)]      = Color4f::FromHex(0x0F172A);
        tokenColor_[static_cast<int>(SyntaxTokenKind::Keyword)]      = Color4f::FromHex(0x7C3AED);
        tokenColor_[static_cast<int>(SyntaxTokenKind::String)]       = Color4f::FromHex(0x16A34A);
        tokenColor_[static_cast<int>(SyntaxTokenKind::Number)]       = Color4f::FromHex(0xEA580C);
        tokenColor_[static_cast<int>(SyntaxTokenKind::Comment)]      = Color4f::FromHex(0x64748B);
        tokenColor_[static_cast<int>(SyntaxTokenKind::Preprocessor)] = Color4f::FromHex(0x2563EB);
        tokenColor_[static_cast<int>(SyntaxTokenKind::Identifier)]   = Color4f::FromHex(0x0F172A);
    }

    void CodeEditor::SetHighlighter(std::shared_ptr<SyntaxHighlighter> h) {
        if (rejectIfMovedFrom(__func__)) return;
        highlighter_ = std::move(h);
        RequestWindowRedraw();
    }

    void CodeEditor::SetTokenColor(SyntaxTokenKind kind, const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        const int i = static_cast<int>(kind);
        if (i < 0 || i >= static_cast<int>(SyntaxTokenKind::Count)) return;
        tokenColor_[i] = c;
        tokenCustom_[i] = true;
        RequestWindowRedraw();
    }

    void CodeEditor::SetWordWrap(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (wordWrap_ == on) return;
        wordWrap_ = on;
        markLayoutDirty();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void CodeEditor::SetTabWidth(int spaces) {
        if (rejectIfMovedFrom(__func__)) return;
        tabWidth_ = std::max(1, spaces);
        RequestWindowRedraw();
    }

    void CodeEditor::SetVisibleLines(int lines) {
        if (rejectIfMovedFrom(__func__)) return;
        visibleLines_ = std::max(1, lines);
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void CodeEditor::SetAutoHeight(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (autoHeight_ == on) return;
        autoHeight_ = on;
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void CodeEditor::SetShowLineNumbers(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (showLineNumbers_ == on) return;
        showLineNumbers_ = on;
        markLayoutDirty();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void CodeEditor::SetCurrentLineHighlight(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (currentLineHighlight_ == on) return;
        currentLineHighlight_ = on;
        RequestWindowRedraw();
    }

    void CodeEditor::SetIndentGuides(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (indentGuides_ == on) return;
        indentGuides_ = on;
        RequestWindowRedraw();
    }

    void CodeEditor::SetBracketMatch(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (bracketMatch_ == on) return;
        bracketMatch_ = on;
        RequestWindowRedraw();
    }

    float CodeEditor::leadingContentInset() const {
        float inset = (foldable_ && foldColumn_) ? 14.0f : 0.0f;
        if (!showLineNumbers_) return inset;
        int lines = 1;
        for (char c : text_) if (c == '\n') ++lines;
        int digits = 1;
        for (int n = lines; n >= 10; n /= 10) ++digits;
        if (digits < 2) digits = 2;
        const float digitW = std::max(6.0f, static_cast<float>(textStyle_.font.pixelSize) * 0.62f);
        return inset + std::ceil(static_cast<float>(digits) * digitW) + 14.0f;
    }

    // ---- Code folding -------------------------------------------------------------

    void CodeEditor::SetFoldable(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        const bool changedState = (foldable_ != on) || (foldColumn_ != on);
        foldable_ = on;
        foldColumn_ = on;   // the fold column follows SetFoldable by default
        if (!on) {
            folded_.clear();
            foldHoverLine_ = -1;
        }
        if (changedState) {
            markLayoutDirty();
            notifyLayoutInputChanged();
        }
        RequestWindowRedraw();
    }

    void CodeEditor::SetFoldColumn(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (foldColumn_ == on) return;
        foldColumn_ = on;
        foldHoverLine_ = -1;
        markLayoutDirty();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    std::vector<int> CodeEditor::foldableLines() const {
        std::vector<int> out;
        if (!foldable_) return out;
        const FoldMap ranges = detectFoldRanges(text_);
        out.reserve(ranges.size());
        for (const auto& kv : ranges) out.push_back(kv.first);
        return out;
    }

    std::pair<int, int> CodeEditor::foldRangeAt(int line) const {
        if (foldable_) {
            const FoldMap ranges = detectFoldRanges(text_);
            auto it = ranges.find(line);
            if (it != ranges.end()) return { it->first, it->second };
        }
        return { line, line };
    }

    bool CodeEditor::isFolded(int headLine) const {
        return folded_.find(headLine) != folded_.end();
    }

    void CodeEditor::SetFold(int headLine, bool folded) {
        if (rejectIfMovedFrom(__func__)) return;
        if (!foldable_) return;
        if (!folded) {
            auto it = folded_.find(headLine);
            if (it == folded_.end()) return;
            folded_.erase(it);
            markLayoutDirty();
            RequestWindowRedraw();
            return;
        }
        const FoldMap ranges = detectFoldRanges(text_);
        auto rit = ranges.find(headLine);
        if (rit == ranges.end()) return;
        const int tail = rit->second;
        auto existing = folded_.find(headLine);
        if (existing != folded_.end() && existing->second == tail) return;
        folded_[headLine] = tail;
        // A caret or selection inside the collapsed block would end up on hidden lines:
        // move the caret to the end of the head line and collapse the selection.
        const int caretLn = logicalLineOfByte(caretByte());
        const int anchorLn = logicalLineOfByte(selectionAnchorByte());
        if ((caretLn > headLine && caretLn <= tail) ||
            (anchorLn > headLine && anchorLn <= tail)) {
            setCaret(lineEndByte(headLine), false);
        }
        markLayoutDirty();
        RequestWindowRedraw();
    }

    std::vector<int> CodeEditor::visibleLineNumbers() const {
        std::vector<int> out;
        const int total = static_cast<int>(splitLogicalLines(text_).size());
        if (!foldable_) {
            out.reserve(static_cast<std::size_t>(std::max(0, total)));
            for (int i = 0; i < total; ++i) out.push_back(i + 1);
            return out;
        }
        const std::vector<int> vis = visibleLogicalLines(folded_);
        out.reserve(vis.size());
        for (int ln : vis) out.push_back(ln + 1);
        return out;
    }

    int CodeEditor::caretLine() const {
        return logicalLineOfByte(caretByte());
    }

    int CodeEditor::logicalLineOfByte(std::size_t byte) const {
        const std::size_t limit = std::min(byte, text_.size());
        int line = 0;
        for (std::size_t i = 0; i < limit; ++i) {
            if (text_[i] == '\n') ++line;
        }
        return line;
    }

    std::size_t CodeEditor::lineStartByte(int line) const {
        if (line <= 0) return 0;
        std::size_t pos = 0;
        int cur = 0;
        while (cur < line) {
            const std::size_t nl = text_.find('\n', pos);
            if (nl == std::string::npos) return text_.size();
            pos = nl + 1;
            ++cur;
        }
        return std::min(pos, text_.size());
    }

    std::size_t CodeEditor::lineEndByte(int line) const {
        const std::size_t start = lineStartByte(line);
        const std::size_t nl = text_.find('\n', start);
        return (nl == std::string::npos) ? text_.size() : nl;
    }

    bool CodeEditor::isLineHidden(int line, const std::map<int, int>& folded) const {
        for (const auto& kv : folded) {
            if (kv.first > line) break;
            if (line > kv.first && line <= kv.second) return true;
        }
        return false;
    }

    std::vector<int> CodeEditor::visibleLogicalLines(const std::map<int, int>& folded) const {
        std::vector<int> out;
        const int total = static_cast<int>(splitLogicalLines(text_).size());
        for (int i = 0; i < total; ++i) {
            if (!isLineHidden(i, folded)) out.push_back(i);
        }
        return out;
    }

    int CodeEditor::foldHeadAtPoint(float ax, float ay) const {
        if (!foldable_ || !foldColumn_) return -1;
        const EditLayout& L = layout();
        if (!L.valid || L.lines.empty() || L.lineHeight <= 0.0f) return -1;
        const float bl = box_.border.width[Border::Left];
        const float bt = box_.border.width[Border::Top];
        const float bb = box_.border.width[Border::Bottom];
        const float gutterX = x() + bl;
        if (ax < gutterX || ax >= gutterX + 14.0f) return -1;
        if (ay < y() + bt || ay >= y() + height() - bb) return -1;
        const float localY = ay - L.areaY + scrollY();
        const std::vector<int> vis = visibleLogicalLines(folded_);
        const FoldMap ranges = detectFoldRanges(text_);
        std::size_t visIdx = 0;
        for (std::size_t i = 0; i < L.lines.size(); ++i) {
            const EditLine& ln = L.lines[i];
            const bool newLogical = (i == 0) || L.lines[i - 1].hard;
            if (!newLogical) continue;
            const int logical = (visIdx < vis.size()) ? vis[visIdx] : -1;
            ++visIdx;
            if (logical < 0) continue;
            if (localY >= ln.top && localY < ln.top + L.lineHeight) {
                auto it = ranges.find(logical);
                if (it != ranges.end() && it->second > it->first) return logical;
                return -1;
            }
        }
        return -1;
    }

    void CodeEditor::clampCaretVisible() {
        if (!foldable_ || folded_.empty()) return;
        const int cl = logicalLineOfByte(caretByte());
        if (!isLineHidden(cl)) return;
        int bestHead = -1;
        for (const auto& kv : folded_) {
            if (kv.first > cl) break;
            if (cl > kv.first && cl <= kv.second) { bestHead = kv.first; break; }
        }
        if (bestHead < 0) return;
        setCaret(lineEndByte(bestHead), HasSelection());
    }

    void CodeEditor::revealCaretLine(int line) {
        if (!foldable_ || folded_.empty()) return;
        bool changedFold = false;
        for (;;) {
            if (!isLineHidden(line)) break;
            int bestHead = -1;
            for (const auto& kv : folded_) {
                if (kv.first > line) break;
                if (line > kv.first && line <= kv.second) { bestHead = kv.first; break; }
            }
            if (bestHead < 0) break;
            folded_.erase(bestHead);
            changedFold = true;
        }
        if (changedFold) {
            markLayoutDirty();
            RequestWindowRedraw();
        }
    }

    void CodeEditor::onTextMutated() {
        if (completionOpen_) CloseCompletion();
        if (!foldable_) {
            folded_.clear();
            return;
        }
        if (!folded_.empty()) {
            const FoldMap ranges = detectFoldRanges(text_);
            for (auto it = folded_.begin(); it != folded_.end();) {
                auto rit = ranges.find(it->first);
                if (rit == ranges.end() || rit->second != it->second)
                    it = folded_.erase(it);
                else
                    ++it;
            }
            markLayoutDirty();
        }
        clampCaretVisible();
    }

    void CodeEditor::paintLineOverlay(FrameCollector& fc, const EditLine& ln,
        std::string_view body, float lx, float ly,
        const TextMetrics& tm, const ColorSet& cs) const {
        (void)body;
        if (!foldable_ || folded_.empty()) return;
        const int line = logicalLineOfByte(ln.begin);
        if (folded_.find(line) == folded_.end()) return;
        if (ln.end != lineEndByte(line)) return;   // only on the last wrapped segment
        const Theme& th = fc.GetTheme();
        const std::string_view dots = "\xE2\x8B\xAF";   // U+22EF
        const TextMetrics dtm = fc.MeasureText(dots, textStyle_.font);
        ColorSet dcs = cs;
        dcs.text = th.muted;
        paintTextAt(fc, dots, lx + tm.width + 6.0f, ly, dtm, dcs);
    }

    void CodeEditor::ApplyTheme(const Theme& t) {
        TextEditBase::ApplyTheme(t);
        textStyle_.hAlign = TextHAlign::Left;
        textStyle_.vAlign = TextVAlign::Top;

        const Color4f* src[static_cast<int>(SyntaxTokenKind::Count)] = {
            &t.code.tokenDefault,
            &t.code.tokenKeyword,
            &t.code.tokenString,
            &t.code.tokenNumber,
            &t.code.tokenComment,
            &t.code.tokenPreprocessor,
            &t.code.tokenIdentifier,
        };
        for (int i = 0; i < static_cast<int>(SyntaxTokenKind::Count); ++i)
            if (!tokenCustom_[i]) tokenColor_[i] = *src[i];

        memoW_ = -1.0f;
    }

    const BoxStyle& CodeEditor::themeBox(const Theme& t) const {
        return t.code.box;
    }

    const TextStyle& CodeEditor::themeText(const Theme& t) const {
        return t.code.text;
    }

    void CodeEditor::buildLayout(FrameCollector& fc, EditLayout& out) const {
        wrapAll([&fc, this](std::string_view s) {
            return fc.MeasureText(s, textStyle_.font, textStyle_.letterSpacing).width; }, out.areaW, out);
    }

    void CodeEditor::wrapAll(const WidthFn& measure, float availW, EditLayout& out) const {
        const std::string_view all(text_);
        const float avail = std::max(0.0f, availW);
        const std::size_t n = all.size();

        std::size_t paraBegin = 0;
        int lineIdx = 0;
        for (;;) {
            const std::size_t nl = all.find('\n', paraBegin);
            const bool hard = (nl != std::string_view::npos);
            const std::size_t paraEnd = hard ? nl : n;
            if (!(foldable_ && isLineHidden(lineIdx)))
                wrapParagraph(measure, all, paraBegin, paraEnd, hard, avail, out);
            if (!hard) break;
            paraBegin = paraEnd + 1;
            ++lineIdx;
            if (paraBegin > n) break;
        }
    }

    void CodeEditor::wrapParagraph(const WidthFn& measure, std::string_view all,
        std::size_t begin, std::size_t end, bool hard,
        float avail, EditLayout& out) const {
        const std::string_view body = all.substr(begin, end - begin);

        std::size_t lineStart = 0;
        bool pushed = false;

        if (body.empty() || !wordWrap_ || avail <= 0.0f) {
            EditLine ln;
            ln.begin = begin;
            ln.end = end;
            ln.hard = hard;
            ln.width = body.empty() ? 0.0f : measure(body);
            out.lines.push_back(ln);
            return;
        }

        const float wholeW = measure(body);
        if (wholeW <= avail) {
            EditLine ln;
            ln.begin = begin;
            ln.end = end;
            ln.hard = hard;
            ln.width = wholeW;
            out.lines.push_back(ln);
            return;
        }

        const std::vector<std::size_t> b = Utf8Boundaries(body);
        const std::size_t count = b.size() - 1;
        std::vector<float> cw(count, 0.0f);
        for (std::size_t i = 0; i < count; ++i)
            cw[i] = measure(body.substr(b[i], b[i + 1] - b[i]));

        auto isSpace = [&](std::size_t i) {
            return (b[i + 1] - b[i] == 1) && body[b[i]] == ' ';
        };

        auto pushLine = [&](std::size_t charEnd, bool isLast) {
            EditLine ln;
            ln.begin = begin + b[lineStart];
            ln.end   = begin + b[charEnd];
            ln.hard  = isLast ? hard : false;
            ln.width = measure(all.substr(ln.begin, ln.end - ln.begin));
            out.lines.push_back(ln);
            pushed = true;
        };

        constexpr std::size_t kNone = static_cast<std::size_t>(-1);
        std::size_t lastSpace = kNone;
        float w = 0.0f;

        for (std::size_t i = 0; i < count; ++i) {
            const bool space = isSpace(i);
            if (i > lineStart && w + cw[i] > avail) {
                std::size_t cut = i;
                if (!space && lastSpace != kNone && lastSpace > lineStart)
                    cut = lastSpace + 1;
                if (cut <= lineStart) cut = i;
                pushLine(cut, false);
                lineStart = cut;
                w = 0.0f;
                lastSpace = kNone;
                while (lineStart < count && isSpace(lineStart)) ++lineStart;
                i = (lineStart == 0) ? 0 : lineStart - 1;
                continue;
            }
            w += cw[i];
            if (space) lastSpace = i;
        }

        if (lineStart < count || !pushed) pushLine(count, true);
    }

    float CodeEditor::hintWidth() const {
        if (prefWidth() > 0.0f) return prefWidth();
        constexpr float kDefaultW = 480.0f;
        return kDefaultW
             + leadingContentInset()
             + box_.padding.left + box_.padding.right
             + box_.border.width[1] + box_.border.width[3];
    }

    float CodeEditor::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();
        const float h = linesHintHeight(visibleLines_);
        return (h > 0.0f) ? h : Widget::hintHeight();
    }

    std::size_t CodeEditor::textHash() const {
        std::size_t h = 1469598103934665603ull;
        for (unsigned char c : text_) {
            h ^= static_cast<std::size_t>(c);
            h *= 1099511628211ull;
        }
        if (foldable_) {
            h ^= 0x9E3779B97F4A7C15ull;
            for (const auto& kv : folded_) {
                h ^= static_cast<std::size_t>(kv.first) * 1099511628211ull;
                h *= 1099511628211ull;
                h ^= static_cast<std::size_t>(kv.second) * 1099511628211ull;
                h *= 1099511628211ull;
            }
        }
        return h ^ text_.size();
    }

    float CodeEditor::hintHeightFor(float availWidth) const {
        if (prefHeight() > 0.0f) return prefHeight();

        Window* win = window();
        if (!win || !autoHeight_ || !wordWrap_ || availWidth <= 0.0f)
            return hintHeight();

        const std::size_t h = textHash();
        const unsigned    px = textStyle_.font.pixelSize;
        const float       lh = textStyle_.lineHeight;
        if (memoW_ == availWidth && memoHash_ == h &&
            memoFontPx_ == px && memoLineH_ == lh)
            return memoH_;

        const float innerW = std::max(0.0f,
            availWidth - box_.padding.left - box_.padding.right - leadingContentInset()
                      - box_.border.width[Border::Left] - box_.border.width[Border::Right]);

        EditLayout tmp;
        wrapAll([win, this](std::string_view s) {
            return win->MeasureText(s, textStyle_.font, textStyle_.letterSpacing).width; }, innerW, tmp);

        const TextMetrics probe = win->MeasureText(std::string_view("Ag"), textStyle_.font);
        const float lineH = (textStyle_.lineHeight > 0.0f)
            ? textStyle_.lineHeight : probe.height;

        const float rows = static_cast<float>(std::max<std::size_t>(tmp.lines.size(), 1));
        const float h2 = lineH * rows
             + box_.padding.top + box_.padding.bottom
             + box_.border.width[Border::Top] + box_.border.width[Border::Bottom];

        memoW_ = availWidth; memoHash_ = h; memoFontPx_ = px;
        memoLineH_ = lh; memoH_ = h2;
        return h2;
    }

    void CodeEditor::paintLineToken(FrameCollector& fc, std::string_view body,
        float lx, float ly, const TextMetrics& tm, const ColorSet& cs) const {
        if (!highlighter_) {
            paintTextAt(fc, body, lx, ly, tm, cs);
            return;
        }

        thread_local std::vector<SyntaxToken> tokens;
        highlighter_->highlight(body, tokens);

        float x = lx;
        for (const SyntaxToken& tk : tokens) {
            const std::size_t len = tk.end - tk.begin;
            if (len == 0) continue;
            const std::string_view seg = body.substr(tk.begin, len);

            ColorSet tcs = cs;
            tcs.text = isEnabled() ? tokenColor_[static_cast<int>(tk.kind)] : cs.text;

            const TextMetrics segTm = fc.MeasureText(seg, textStyle_.font, textStyle_.letterSpacing);
            paintTextAt(fc, seg, x, ly, segTm, tcs);
            x += segTm.width;
            if (tk.end < body.size()) x += textStyle_.letterSpacing;
        }
    }

    void CodeEditor::paintBackdrop(FrameCollector& fc,
        float blockOffsetX, float blockOffsetY) const {
        (void)blockOffsetX;
        if (!layout().valid || layout().lines.empty() || layout().lineHeight <= 0.0f) return;
        paintCurrentLine(fc, blockOffsetY);
        paintIndentGuides(fc, blockOffsetY);
        paintBracketMatch(fc, blockOffsetY);
    }

    void CodeEditor::paintCurrentLine(FrameCollector& fc, float offY) const {
        if (!currentLineHighlight_) return;
        const Theme& th = fc.GetTheme();
        const bool dark = Themes::Luminance(th.bg) < 0.5f;
        const Color4f band = th.primary.withAlpha(dark ? 0.08f : 0.06f);
        const EditLine& ln = layout().lines[caretLineIndex()];
        const float ly = layout().areaY + offY + ln.top - scrollY();
        if (ly + layout().lineHeight < layout().areaY || ly > layout().areaY + layout().areaH) return;
        const float x = layout().areaX + 4.0f;
        const float w = layout().areaW - 8.0f;
        if (w <= 0.0f) return;
        fc.AddRect(x, ly, w, layout().lineHeight, band, 3.0f);
    }

    void CodeEditor::paintIndentGuides(FrameCollector& fc, float offY) const {
        if (!indentGuides_) return;
        const Theme& th = fc.GetTheme();
        const Color4f guideCol = th.border.withAlpha(0.55f);
        const int tw = std::max(1, tabWidth_);
        const float stepW = fc.MeasureText(std::string(static_cast<std::size_t>(tw), ' '),
            textStyle_.font).width;
        if (stepW <= 0.0f) return;
        const float viewTop = layout().areaY;
        const float viewBottom = layout().areaY + layout().areaH;
        const std::string_view all(text_);

        for (const EditLine& ln : layout().lines) {
            const float ly = layout().areaY + offY + ln.top - scrollY();
            if (ly + layout().lineHeight < viewTop || ly > viewBottom) continue;
            int cols = 0;
            bool hasContent = false;
            for (std::size_t i = ln.begin; i < ln.end; ++i) {
                const char c = all[i];
                if (c == ' ') {
                    ++cols;
                } else if (c == '\t') {
                    cols = ((cols / tw) + 1) * tw;
                } else {
                    hasContent = true;
                    break;
                }
            }
            if (!hasContent) continue;               // blank / whitespace-only segment
            const int levels = cols / tw;
            if (levels <= 0) continue;
            const float lx = layout().areaX
                + drawutil::LineAlignX(textStyle_.hAlign, layout().areaW, ln.width) - scrollX();
            for (int lv = 1; lv <= levels; ++lv) {
                const float gx = std::floor(lx + static_cast<float>(lv) * stepW);
                if (gx < layout().areaX - 1.0f || gx > layout().areaX + layout().areaW) continue;
                fc.AddRect(gx, ly, 1.0f, layout().lineHeight, guideCol);
            }
        }
    }

    bool CodeEditor::findBracketPair(std::size_t& openOff, std::size_t& closeOff) const {
        const std::size_t n = text_.size();
        const std::size_t caret = std::min(caretByte(), n);
        auto isOpen = [](char c) { return c == '(' || c == '[' || c == '{'; };
        auto isClose = [](char c) { return c == ')' || c == ']' || c == '}'; };
        auto isBracket = [&](char c) { return isOpen(c) || isClose(c); };
        auto matches = [](char o, char c) {
            return (o == '(' && c == ')') || (o == '[' && c == ']') || (o == '{' && c == '}');
        };

        std::size_t target = n;
        if (caret > 0 && isBracket(text_[caret - 1]))
            target = caret - 1;
        else if (caret < n && isBracket(text_[caret]))
            target = caret;
        if (target == n) return false;

        enum class State { Code, LineComment, BlockComment, String, Char };
        State st = State::Code;
        struct OpenBracket { char ch; std::size_t off; };
        std::vector<OpenBracket> stack;

        for (std::size_t i = 0; i < n; ++i) {
            const char c = text_[i];
            const char next = (i + 1 < n) ? text_[i + 1] : '\0';
            if (st == State::LineComment) {
                if (c == '\n') st = State::Code;
                continue;
            }
            if (st == State::BlockComment) {
                if (c == '*' && next == '/') { st = State::Code; ++i; }
                continue;
            }
            if (st == State::String || st == State::Char) {
                if (c == '\\') { ++i; continue; }
                if (c == '\n') { st = State::Code; continue; }
                if ((st == State::String && c == '"') || (st == State::Char && c == '\''))
                    st = State::Code;
                continue;
            }
            if (c == '/' && next == '/') { st = State::LineComment; ++i; continue; }
            if (c == '/' && next == '*') { st = State::BlockComment; ++i; continue; }
            if (c == '"') { st = State::String; continue; }
            if (c == '\'') { st = State::Char; continue; }
            if (isOpen(c)) {
                stack.push_back({ c, i });
                continue;
            }
            if (isClose(c)) {
                if (!stack.empty() && matches(stack.back().ch, c)) {
                    const OpenBracket ob = stack.back();
                    stack.pop_back();
                    if (ob.off == target || i == target) {
                        openOff = ob.off;
                        closeOff = i;
                        return true;
                    }
                }
            }
        }
        return false;
    }

    void CodeEditor::paintBracketMatch(FrameCollector& fc, float offY) const {
        if (!bracketMatch_) return;
        std::size_t openOff = 0, closeOff = 0;
        if (!findBracketPair(openOff, closeOff)) return;

        const Theme& th = fc.GetTheme();
        const Color4f blockCol = th.primary.withAlpha(0.25f);
        const Color4f edgeCol = th.primary.withAlpha(0.30f);
        const float viewTop = layout().areaY;
        const float viewBottom = layout().areaY + layout().areaH;
        const std::string_view all(text_);

        const std::size_t offs[2] = { openOff, closeOff };
        for (std::size_t oi = 0; oi < 2; ++oi) {
            const std::size_t off = offs[oi];
            if (off >= text_.size()) continue;
            for (const EditLine& ln : layout().lines) {
                if (off < ln.begin || off >= ln.end) continue;
                const float ly = layout().areaY + offY + ln.top - scrollY();
                if (ly + layout().lineHeight < viewTop || ly > viewBottom) break;
                const float lx = layout().areaX
                    + drawutil::LineAlignX(textStyle_.hAlign, layout().areaW, ln.width) - scrollX();
                const float x = lx + linePrefixWidth(fc, ln, off);
                const float cw = std::max(1.0f, fc.MeasureText(
                    all.substr(off, 1), textStyle_.font).width);
                const float lh = layout().lineHeight;
                const float edgeH = std::min(2.0f, lh);
                // Keep the block and the bottom edge from overlapping (alpha would stack up).
                if (lh > edgeH)
                    fc.AddRect(x, ly, cw, lh - edgeH, blockCol, 2.0f);
                fc.AddRect(x, ly + lh - edgeH, cw, edgeH, edgeCol);
                break;
            }
        }
    }

    void CodeEditor::paintContent(FrameCollector& fc) const {
        TextEditBase::paintContent(fc);
        const bool showFoldCol = foldable_ && foldColumn_;
        if (showLineNumbers_ || showFoldCol) {
            const float inset = leadingContentInset();
            if (inset > 0.0f) {
                float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
                contentRect(cx, cy, cw, ch);
                const float bl = box_.border.width[Border::Left];
                const float bt = box_.border.width[Border::Top];
                const float bb = box_.border.width[Border::Bottom];

                const float gutterX = x() + bl;
                const float gutterY = y() + bt;
                const float gutterH = std::max(0.0f, height() - bt - bb);
                const float gutterRight = cx + inset;          // code text starts here
                const float gutterW = std::max(0.0f, gutterRight - gutterX);
                if (gutterW > 0.0f && gutterH > 0.0f) {
                    const Theme& th = fc.GetTheme();
                    fc.AddRect(gutterX, gutterY, gutterW, gutterH, th.code.gutterBackground);

                    const EditLayout& L = layout();
                    if (L.valid && !L.lines.empty()) {
                        const Color4f numColor = isEnabled()
                            ? th.code.lineNumber : resolvedTextColors(WidgetState::Disabled).text;
                        const FontDesc& font = textStyle_.font;
                        const float numRight = gutterRight - 6.0f;
                        const float baseY = L.areaY - scrollY();
                        const std::vector<int> vis = visibleLogicalLines(folded_);
                        FoldMap foldRanges;
                        if (showFoldCol) foldRanges = detectFoldRanges(text_);

                        fc.PushClip(gutterX, gutterY, gutterW, gutterH);
                        std::size_t visIdx = 0;
                        for (std::size_t i = 0; i < L.lines.size(); ++i) {
                            const EditLine& ln = L.lines[i];
                            const bool newLogical = (i == 0) || L.lines[i - 1].hard;
                            if (!newLogical) continue;
                            const int lineIdx = (visIdx < vis.size())
                                ? vis[visIdx] : static_cast<int>(visIdx);
                            ++visIdx;
                            const float ly = baseY + ln.top;
                            if (ly + L.lineHeight < L.areaY || ly > L.areaY + L.areaH) continue;
                            if (showLineNumbers_) {
                                const std::string num = std::to_string(lineIdx + 1);
                                const TextMetrics tm = fc.MeasureText(num, font);
                                fc.AddText(num, font, numRight - tm.width, ly + tm.ascent, numColor);
                            }
                            if (showFoldCol) {
                                auto rit = foldRanges.find(lineIdx);
                                if (rit != foldRanges.end() && rit->second > rit->first) {
                                    const bool collapsed = folded_.find(lineIdx) != folded_.end();
                                    const Color4f baseCol = isEnabled()
                                        ? th.icon.color
                                        : resolvedTextColors(WidgetState::Disabled).text;
                                    const Color4f arrowCol = (foldHoverLine_ == lineIdx)
                                        ? baseCol.darken(0.38f) : baseCol;
                                    const float stroke = std::max(1.0f, th.icon.stroke);
                                    DrawIconGlyph(fc,
                                        collapsed ? IconGlyph::ChevronRight : IconGlyph::ChevronDown,
                                        gutterX + 7.0f, ly + L.lineHeight * 0.5f,
                                        10.0f, stroke, arrowCol);
                                }
                            }
                        }
                        fc.PopClip();
                    }
                }
            }
        }
        if (findOpen_) paintFindBar(fc);
        if (completionOpen_) paintCompletionPopup(fc);
    }

    // ---- Completion popup ---------------------------------------------------------

    void CodeEditor::SetCompletionProvider(CompletionProvider p) {
        if (rejectIfMovedFrom(__func__)) return;
        completionProvider_ = std::move(p);
        if (!completionProvider_) CloseCompletion();
        RequestWindowRedraw();
    }

    bool CodeEditor::isCompletionOpen() const {
        return completionOpen_ && completionProvider_ && !findOpen_ && isEnabled() && !isReadOnly();
    }

    int CodeEditor::completionIndex() const {
        return isCompletionOpen() ? completionIndex_ : -1;
    }

    void CodeEditor::SetCompletionMinChars(int n) {
        if (rejectIfMovedFrom(__func__)) return;
        completionMinChars_ = std::max(0, n);
        RequestWindowRedraw();
    }

    void CodeEditor::SetCompletionMaxVisible(int n) {
        if (rejectIfMovedFrom(__func__)) return;
        completionMaxVisible_ = std::max(1, n);
        clampCompletionScroll();
        ensureCompletionVisible();
        RequestWindowRedraw();
    }

    bool CodeEditor::completionPopupRect(float& px, float& py, float& pw, float& ph) const {
        if (!isCompletionOpen() || !completionRectValid_) return false;
        px = completionX_;
        py = completionY_;
        pw = completionW_;
        ph = completionH_;
        return true;
    }

    int CodeEditor::completionVisibleCount() const {
        const int total = static_cast<int>(completionItems_.size());
        const int maxVis = std::max(1, completionMaxVisible_);
        return std::min(total, maxVis);
    }

    void CodeEditor::clampCompletionScroll() {
        const int total = static_cast<int>(completionItems_.size());
        const int vis = completionVisibleCount();
        const int maxScroll = std::max(0, total - vis);
        completionScroll_ = std::clamp(completionScroll_, 0, maxScroll);
    }

    void CodeEditor::ensureCompletionVisible() {
        const int vis = completionVisibleCount();
        if (vis <= 0) return;
        if (completionIndex_ < 0) completionIndex_ = 0;
        if (completionIndex_ >= static_cast<int>(completionItems_.size()))
            completionIndex_ = static_cast<int>(completionItems_.size()) - 1;
        if (completionIndex_ < completionScroll_)
            completionScroll_ = completionIndex_;
        if (completionIndex_ >= completionScroll_ + vis)
            completionScroll_ = completionIndex_ - vis + 1;
        clampCompletionScroll();
    }

    void CodeEditor::extractCompletionPrefix(std::string& prefix, int& line, int& col) const {
        const std::size_t caret = std::min(caretByte(), text_.size());
        line = logicalLineOfByte(caret);
        const std::size_t ls = lineStartByte(line);
        col = 0;
        for (std::size_t i = ls; i < caret;) {
            const unsigned char c = static_cast<unsigned char>(text_[i]);
            std::size_t step = 1;
            if ((c & 0xE0) == 0xC0) step = 2;
            else if ((c & 0xF0) == 0xE0) step = 3;
            else if ((c & 0xF8) == 0xF0) step = 4;
            if (i + step > caret) step = caret - i;
            i += step;
            ++col;
        }
        std::size_t start = caret;
        while (start > ls && isCompletionIdentChar(static_cast<unsigned char>(text_[start - 1])))
            --start;
        prefix.assign(text_, start, caret - start);
    }

    void CodeEditor::ensureCompletionFilter() const {
        if (!completionOpen_) return;
        Window* win = window();
        if (!win) return;
        CodeEditor* self = const_cast<CodeEditor*>(this);
        if (!completionFilter_) {
            completionFilter_ = std::make_shared<CompletionKeyFilter>(
                [self](Window& w, KeyEvent& e) {
                    if (!self->isCompletionOpen() || self->window() != &w || !self->hasFocus())
                        return false;
                    if (e.type == EventType::KeyPress && e.key == Key::Tab) {
                        self->acceptCompletion();
                        e.accept();
                        return true;
                    }
                    return false;
                });
        }
        if (completionFilterId_ == 0)
            completionFilterId_ = win->InstallEventFilter(*completionFilter_);
    }

    void CodeEditor::removeCompletionFilter() {
        if (completionFilterId_ != 0) {
            if (Window* win = window()) win->RemoveEventFilter(completionFilterId_);
            completionFilterId_ = 0;
        }
    }

    void CodeEditor::queryCompletion(bool requireMinChars) {
        if (!completionProvider_ || !isEnabled() || isReadOnly() || findOpen_) {
            CloseCompletion();
            return;
        }
        std::string prefix;
        int line = 0, col = 0;
        extractCompletionPrefix(prefix, line, col);
        if (requireMinChars && static_cast<int>(prefix.size()) < completionMinChars_) {
            CloseCompletion();
            return;
        }
        std::vector<CompletionItem> items = completionProvider_(prefix, line, col);
        if (items.empty()) {
            CloseCompletion();
            return;
        }
        completionItems_ = std::move(items);
        completionIndex_ = 0;
        completionScroll_ = 0;
        completionOpen_ = true;
        completionPressInside_ = false;
        completionRectValid_ = false;
        ensureCompletionFilter();
        RequestWindowRedraw();
    }

    void CodeEditor::OpenCompletion() {
        queryCompletion(false);
    }

    void CodeEditor::CloseCompletion() {
        removeCompletionFilter();
        completionPressInside_ = false;
        completionRectValid_ = false;
        if (!completionOpen_) return;
        completionOpen_ = false;
        completionItems_.clear();
        completionIndex_ = 0;
        completionScroll_ = 0;
        completionVisibleRows_ = 0;
        RequestWindowRedraw();
    }

    void CodeEditor::moveCompletionIndex(int delta) {
        if (!completionOpen_ || completionItems_.empty()) return;
        const int n = static_cast<int>(completionItems_.size());
        completionIndex_ = std::clamp(completionIndex_ + delta, 0, n - 1);
        ensureCompletionVisible();
        RequestWindowRedraw();
    }

    void CodeEditor::acceptCompletion() {
        if (!isCompletionOpen() || completionItems_.empty()) return;
        if (completionIndex_ < 0 || completionIndex_ >= static_cast<int>(completionItems_.size()))
            return;
        const std::string label = completionItems_[static_cast<std::size_t>(completionIndex_)].label;
        const std::size_t caret = std::min(caretByte(), text_.size());
        std::size_t start = caret;
        while (start > 0 && isCompletionIdentChar(static_cast<unsigned char>(text_[start - 1])))
            --start;
        CloseCompletion();
        if (label.empty()) return;
        if (start != caret) SelectRange(start, caret);
        insertText(label);
    }

    int CodeEditor::completionRowAt(float px, float py) const {
        if (!completionOpen_ || !completionRectValid_) return -1;
        if (!drawutil::HitRect(px, py, completionX_, completionY_, completionW_, completionH_))
            return -1;
        const float rowsTop = completionY_ + kCplPadY;
        const float localY = py - rowsTop;
        if (localY < 0.0f) return -1;
        const int visRow = static_cast<int>(std::floor(localY / kCplRowH));
        if (visRow < 0 || visRow >= completionVisibleRows_) return -1;
        const int idx = completionScroll_ + visRow;
        if (idx < 0 || idx >= static_cast<int>(completionItems_.size())) return -1;
        return idx;
    }

    void CodeEditor::paintCompletionPopup(FrameCollector& fc) const {
        if (!isCompletionOpen() || completionItems_.empty()) {
            completionRectValid_ = false;
            return;
        }
        const int total = static_cast<int>(completionItems_.size());
        const int visible = completionVisibleCount();
        if (visible <= 0) {
            completionRectValid_ = false;
            return;
        }
        const int scroll = std::clamp(completionScroll_, 0, std::max(0, total - visible));

        const Theme& th = fc.GetTheme();
        const FontDesc& font = textStyle_.font;

        float contentW = 0.0f;
        for (const CompletionItem& it : completionItems_) {
            const float lw = fc.MeasureText(it.label, font).width;
            const float dw = it.detail.empty() ? 0.0f : fc.MeasureText(it.detail, font).width;
            float iw = kCplPadX * 2.0f + kCplIconW + kCplIconGap + lw;
            if (dw > 0.0f) iw += kCplDetailGap + dw;
            contentW = std::max(contentW, iw);
        }
        float w = std::clamp(contentW, kCplMinW, kCplMaxW);
        const float editorW = std::max(0.0f, width());
        const float editorH = std::max(0.0f, height());
        if (w > editorW) w = editorW;
        const float h = static_cast<float>(visible) * kCplRowH + kCplPadY * 2.0f;

        const float minX = x();
        const float maxX = x() + editorW;
        const float minY = y();
        const float maxY = y() + editorH;

        float ax = caretPixelX();
        float ay = caretPixelY() + std::max(caretLineHeight(), 1.0f) + kCplGap;
        if (ax + w > maxX) ax = maxX - w;
        if (ax < minX) ax = minX;
        if (ay + h > maxY) {
            ay = caretPixelY() - kCplGap - h;
            if (ay < minY) ay = minY;
        }
        if (ay + h > maxY) ay = maxY - h;
        if (ay < minY) ay = minY;

        completionX_ = ax;
        completionY_ = ay;
        completionW_ = w;
        completionH_ = h;
        completionVisibleRows_ = visible;
        completionRectValid_ = true;

        const BoxStyle& ps = th.combo.popup;
        Color4f bg = ps.colors.get(WidgetState::Normal).background;
        if (bg.a <= 0.0f) bg = th.card.box.colors.get(WidgetState::Normal).background;
        if (bg.a <= 0.0f) bg = th.surface;
        Color4f border = ps.colors.get(WidgetState::Normal).border;
        if (border.a <= 0.0f) border = th.border;

        fc.PushClip(minX, minY, editorW, editorH);
        if (ps.shadow.enabled)
            drawutil::PaintBoxShadow(fc, ps, ax, ay, w, h, kCplRadius);
        else
            drawutil::PaintShadow(fc, ax, ay, w, h, kCplRadius,
                th.shadow.withAlpha(0.18f), 0.0f, 3.0f, 1.0f);
        drawutil::PaintBox(fc, ax, ay, w, h, kCplRadius, 1.0f, border, bg);

        fc.PushClip(ax + 1.0f, ay + 1.0f,
            std::max(0.0f, w - 2.0f), std::max(0.0f, h - 2.0f));
        Color4f iconColor = th.icon.color;
        if (iconColor.a <= 0.0f) iconColor = th.muted;
        const float iconStroke = std::max(1.0f, th.icon.stroke);
        for (int r = 0; r < visible; ++r) {
            const int idx = scroll + r;
            if (idx < 0 || idx >= total) break;
            const CompletionItem& it = completionItems_[static_cast<std::size_t>(idx)];
            const float ry = ay + kCplPadY + static_cast<float>(r) * kCplRowH;
            if (idx == completionIndex_) {
                drawutil::PaintRoundedRect(fc, ax + 3.0f, ry, std::max(0.0f, w - 6.0f),
                    kCplRowH, 4.0f, th.primary.withAlpha(0.12f));
            }
            if (it.icon != IconGlyph::None) {
                DrawIconGlyph(fc, it.icon,
                    ax + kCplPadX + kCplIconW * 0.5f, ry + kCplRowH * 0.5f,
                    12.0f, iconStroke, iconColor);
            }
            const float labelX = ax + kCplPadX + kCplIconW + kCplIconGap;
            const float rightEdge = ax + w - kCplPadX;
            const TextMetrics ltm = fc.MeasureText(it.label, font);
            const float detailW = it.detail.empty() ? 0.0f : fc.MeasureText(it.detail, font).width;
            const float labelRight = it.detail.empty()
                ? rightEdge : rightEdge - detailW - kCplDetailGap;
            if (labelRight > labelX && ltm.width > 0.0f) {
                fc.PushClip(labelX, ry, labelRight - labelX, kCplRowH);
                fc.AddText(it.label, font, labelX,
                    ry + (kCplRowH - ltm.height) * 0.5f + ltm.ascent, th.text);
                fc.PopClip();
            }
            if (!it.detail.empty()) {
                const TextMetrics dtm = fc.MeasureText(it.detail, font);
                fc.AddText(it.detail, font, rightEdge - dtm.width,
                    ry + (kCplRowH - dtm.height) * 0.5f + dtm.ascent, th.muted);
            }
        }
        fc.PopClip();
        fc.PopClip();
    }

    // ---- Find bar -----------------------------------------------------------------

    void CodeEditor::computeFindBarLayout(float& bx, float& by, float& bw, float& bh,
        float& fx, float& fy, float& fw, float& fh,
        float& caseX, float& prevX, float& nextX, float& closeX,
        float& btnY, float& btnS, float& countX, float& countW) const {
        bw = kFindPadX + kFindFieldW + kFindGap1 + kFindCountW + kFindGap2
           + kFindCaseW + kFindGap3 + kFindBtn + kFindGap3 + kFindBtn + kFindGap3 + kFindBtn + kFindPadX;
        bh = kFindBarH;
        bx = width() - kFindInset - bw;
        if (bx < 2.0f) bx = 2.0f;
        by = kFindInset;

        // Keep the first-line caret uncovered: if the caret sits underneath the default card position,
        // push the card down below that line (still right-aligned).
        const float localCaretX = caretPixelX() - x();
        const float localCaretY = caretPixelY() - y();
        const float lineH = caretLineHeight();
        if (!layout().lines.empty() && caretLineIndex() == 0 && lineH > 0.0f) {
            const bool overlapY = localCaretY < by + bh && localCaretY + lineH > by;
            const bool overlapX = localCaretX >= bx && localCaretX <= bx + bw;
            if (overlapY && overlapX) {
                const float cand = localCaretY + lineH + 4.0f;
                if (cand + bh <= height() - 2.0f) by = cand;
            }
        }

        fx = bx + kFindPadX;
        fy = by + kFindPadY;
        fw = kFindFieldW;
        fh = kFindFieldH;

        float cur = fx + fw + kFindGap1;
        countX = cur;
        countW = kFindCountW;
        cur += countW + kFindGap2;
        caseX = cur;
        cur += kFindCaseW + kFindGap3;
        prevX = cur;
        cur += kFindBtn + kFindGap3;
        nextX = cur;
        cur += kFindBtn + kFindGap3;
        closeX = cur;
        btnS = kFindBtn;
        btnY = by + (bh - kFindBtn) * 0.5f;
    }

    void CodeEditor::FindBarRect(float& x0, float& y0, float& w, float& h) const {
        float fx, fy, fw, fh, caseX, prevX, nextX, closeX, btnY, btnS, countX, countW;
        computeFindBarLayout(x0, y0, w, h, fx, fy, fw, fh,
            caseX, prevX, nextX, closeX, btnY, btnS, countX, countW);
    }

    void CodeEditor::FindFieldRect(float& x0, float& y0, float& w, float& h) const {
        float bx, by, bw, bh, caseX, prevX, nextX, closeX, btnY, btnS, countX, countW;
        computeFindBarLayout(bx, by, bw, bh, x0, y0, w, h,
            caseX, prevX, nextX, closeX, btnY, btnS, countX, countW);
    }

    std::string CodeEditor::FindCountText() const {
        if (findQuery_.empty() || findMatches_.empty()) return "0/0";
        const int cur = (findCurrent_ >= 0) ? findCurrent_ + 1 : 0;
        return std::to_string(cur) + "/" + std::to_string(findMatches_.size());
    }

    void CodeEditor::OpenFindBar() {
        CloseCompletion();
        if (findOpen_) {
            // Already open: just focus the field, do not rebuild query / matches / saved selection.
            findFieldFocused_ = true;
            RequestWindowRedraw();
            return;
        }
        findOpen_ = true;
        findFieldFocused_ = true;
        findPressInBar_ = false;
        findHover_ = 0;
        findSavedCaret_ = caretByte();
        findSavedAnchor_ = selectionAnchorByte();
        findOriginCaret_ = caretByte();
        findQuery_.clear();
        findFieldCursor_ = 0;
        findCaseSensitive_ = false;
        findMatches_.clear();
        findCurrent_ = -1;
        ClearMatchHighlights();
        RequestWindowRedraw();
    }

    void CodeEditor::restoreFindSelection() {
        const std::vector<std::size_t> b = Utf8Boundaries(text_);
        auto snap = [&b](std::size_t byte, std::size_t size) {
            const std::size_t v = std::min(byte, size);
            std::size_t best = 0;
            for (std::size_t x : b) {
                if (x <= v) best = x;
                else break;
            }
            return best;
        };
        setSelectionBytes(snap(findSavedAnchor_, text_.size()),
            snap(findSavedCaret_, text_.size()));
        cancelVerticalPending();
        breakTypingCoalesce();
        resetBlink();
        requestCaretVisible();
        RequestWindowRedraw();
    }

    void CodeEditor::CloseFindBar() {
        if (!findOpen_) return;
        findOpen_ = false;
        findFieldFocused_ = false;
        findPressInBar_ = false;
        findHover_ = 0;
        ClearMatchHighlights();
        findMatches_.clear();
        findCurrent_ = -1;
        findQuery_.clear();
        findFieldCursor_ = 0;
        restoreFindSelection();
        RequestWindowRedraw();
    }

    void CodeEditor::refreshFindMatches(bool selectCurrent) {
        findMatches_ = FindMatches(findQuery_, findCaseSensitive_);
        if (findQuery_.empty() || findMatches_.empty()) {
            findCurrent_ = -1;
            SetMatchHighlights(findMatches_, -1);
            if (selectCurrent && findOpen_) restoreFindSelection();
            RequestWindowRedraw();
            return;
        }
        int idx = 0;
        bool found = false;
        for (std::size_t i = 0; i < findMatches_.size(); ++i) {
            if (findMatches_[i].begin >= findOriginCaret_) {
                idx = static_cast<int>(i);
                found = true;
                break;
            }
        }
        if (!found) idx = 0;   // wrap to the first match
        findCurrent_ = idx;
        SetMatchHighlights(findMatches_, findCurrent_);
        if (selectCurrent) {
            const MatchRange& m = findMatches_[static_cast<std::size_t>(findCurrent_)];
            if (foldable_) revealCaretLine(logicalLineOfByte(m.begin));
            SelectRange(m.begin, m.end);
        }
        RequestWindowRedraw();
    }

    void CodeEditor::FindNext() {
        if (!findOpen_ || findMatches_.empty()) return;
        const int n = static_cast<int>(findMatches_.size());
        findCurrent_ = (findCurrent_ < 0) ? 0 : (findCurrent_ + 1) % n;
        SetMatchHighlights(findMatches_, findCurrent_);
        const MatchRange& m = findMatches_[static_cast<std::size_t>(findCurrent_)];
        if (foldable_) revealCaretLine(logicalLineOfByte(m.begin));
        SelectRange(m.begin, m.end);
        RequestWindowRedraw();
    }

    void CodeEditor::FindPrev() {
        if (!findOpen_ || findMatches_.empty()) return;
        const int n = static_cast<int>(findMatches_.size());
        findCurrent_ = (findCurrent_ <= 0) ? (n - 1) : (findCurrent_ - 1);
        SetMatchHighlights(findMatches_, findCurrent_);
        const MatchRange& m = findMatches_[static_cast<std::size_t>(findCurrent_)];
        if (foldable_) revealCaretLine(logicalLineOfByte(m.begin));
        SelectRange(m.begin, m.end);
        RequestWindowRedraw();
    }

    void CodeEditor::ToggleFindCaseSensitive() {
        if (rejectIfMovedFrom(__func__)) return;
        findCaseSensitive_ = !findCaseSensitive_;
        refreshFindMatches(true);
    }

    void CodeEditor::insertFindText(const std::string& utf8) {
        if (utf8.empty()) return;
        findQuery_.insert(findFieldCursor_, utf8);
        findFieldCursor_ += utf8.size();
        refreshFindMatches(true);
    }

    void CodeEditor::eraseFindFieldChar(bool before) {
        const std::vector<std::size_t> b = Utf8Boundaries(findQuery_);
        std::size_t pos = 0;
        while (pos < b.size() && b[pos] != findFieldCursor_) ++pos;
        if (pos >= b.size()) {
            pos = b.size() - 1;
            findFieldCursor_ = findQuery_.size();
        }
        if (before) {
            if (pos == 0) return;
            const std::size_t from = b[pos - 1];
            findQuery_.erase(from, findFieldCursor_ - from);
            findFieldCursor_ = from;
        } else {
            if (pos + 1 >= b.size()) return;
            const std::size_t to = b[pos + 1];
            findQuery_.erase(findFieldCursor_, to - findFieldCursor_);
        }
        refreshFindMatches(true);
    }

    void CodeEditor::moveFindFieldCursor(int dir) {
        const std::vector<std::size_t> b = Utf8Boundaries(findQuery_);
        std::size_t pos = 0;
        while (pos < b.size() && b[pos] != findFieldCursor_) ++pos;
        if (pos >= b.size()) pos = b.size() - 1;
        if (dir < 0) {
            if (pos == 0) return;
            findFieldCursor_ = b[pos - 1];
        } else {
            if (pos + 1 >= b.size()) return;
            findFieldCursor_ = b[pos + 1];
        }
        RequestWindowRedraw();
    }

    void CodeEditor::paintFindBar(FrameCollector& fc) const {
        if (!findOpen_) return;
        const Theme& th = fc.GetTheme();
        float bx, by, bw, bh, fx, fy, fw, fh, caseX, prevX, nextX, closeX, btnY, btnS, countX, countW;
        computeFindBarLayout(bx, by, bw, bh, fx, fy, fw, fh,
            caseX, prevX, nextX, closeX, btnY, btnS, countX, countW);
        const float ax = x(), ay = y();
        const float barAbsX = ax + bx, barAbsY = ay + by;

        // Card: truly translucent surface background, then a 1px border ring on top
        // (drawing an opaque border rect underneath would tint the translucent fill).
        drawutil::PaintRoundedRect(fc, barAbsX, barAbsY, bw, bh, th.radiusM,
            th.surface.withAlpha(0.94f));
        fc.AddDashedRect(barAbsX, barAbsY, bw, bh, th.radiusM, 1.0f,
            1.0e6f, 1.0f, th.border);

        // Single-line input field
        const bool noMatch = !findQuery_.empty() && findMatches_.empty();
        const Color4f borderCol = noMatch ? findErrorColor(th)
            : (findFieldFocused_ ? th.primary : th.border);
        findFieldBorderColor_ = borderCol;
        Color4f fieldBg = th.input.box.colors.get(WidgetState::Normal).background;
        if (fieldBg.a <= 0.0f) fieldBg = th.surface;
        drawutil::PaintBox(fc, ax + fx, ay + fy, fw, fh, th.radiusS, 1.0f, borderCol, fieldBg);

        // Field text / placeholder / caret
        const FontDesc fieldFont = th.input.text.font;
        fc.PushClip(ax + fx + 1.0f, ay + fy + 1.0f, fw - 2.0f, fh - 2.0f);
        {
            const float textTopPad = 0.0f;
            if (findQuery_.empty()) {
                const std::string_view ph = "Find";
                const TextMetrics ptm = fc.MeasureText(ph, fieldFont);
                const float ty = ay + fy + (fh - ptm.height) * 0.5f;
                if (ptm.width > 0.0f) {
                    fc.AddText(ph, fieldFont, ax + fx + 8.0f, ty + ptm.ascent, th.muted);
                }
            } else {
                const TextMetrics tm = fc.MeasureText(findQuery_, fieldFont);
                const float cursorX = fc.MeasureText(
                    std::string_view(findQuery_).substr(0, findFieldCursor_), fieldFont).width;
                const float maxTextW = std::max(1.0f, fw - 16.0f);
                const float shift = (cursorX > maxTextW) ? (cursorX - maxTextW) : 0.0f;
                const float tx = ax + fx + 8.0f - shift;
                const float ty = ay + fy + (fh - tm.height) * 0.5f;
                if (tm.width > 0.0f) {
                    fc.AddText(findQuery_, fieldFont, tx, ty + tm.ascent, th.text);
                }
                if (findFieldFocused_) {
                    fc.AddRect(tx + cursorX, ty + textTopPad, 1.5f,
                        std::max(1.0f, tm.height), th.primary);
                }
            }
            if (findQuery_.empty() && findFieldFocused_) {
                const TextMetrics ptm = fc.MeasureText("Ag", fieldFont);
                const float ty = ay + fy + (fh - ptm.height) * 0.5f;
                fc.AddRect(ax + fx + 8.0f, ty, 1.5f, std::max(1.0f, ptm.height), th.primary);
            }
        }
        fc.PopClip();

        // Counter
        FontDesc smallFont = fieldFont;
        if (th.fontS > 0) smallFont.pixelSize = th.fontS;
        const std::string countText = FindCountText();
        const Color4f countColor = noMatch ? th.muted : th.text;
        drawutil::PaintTextCentered(fc, countText, smallFont,
            ax + countX, ay + by, countW, bh, countColor);

        // Aa case toggle
        if (findCaseSensitive_) {
            drawutil::PaintRoundedRect(fc, ax + caseX, ay + btnY, kFindCaseW, btnS,
                th.radiusS, th.primary.withAlpha(0.16f));
        } else if (findHover_ == 2) {
            drawutil::PaintRoundedRect(fc, ax + caseX, ay + btnY, kFindCaseW, btnS,
                th.radiusS, th.text.withAlpha(0.06f));
        }
        drawutil::PaintTextCentered(fc, "Aa", smallFont,
            ax + caseX, ay + btnY, kFindCaseW, btnS,
            findCaseSensitive_ ? th.primary : (findHover_ == 2 ? th.text : th.muted));

        // Prev / Next chevrons
        const Color4f arrowBase = findMatches_.empty() ? th.disabled : th.muted;
        auto drawChevron = [&](float lx, bool right, int hoverId) {
            if (findHover_ == hoverId) {
                drawutil::PaintRoundedRect(fc, ax + lx, ay + btnY, btnS, btnS,
                    th.radiusS, th.text.withAlpha(0.06f));
            }
            const Color4f c = (findHover_ == hoverId && !findMatches_.empty()) ? th.text : arrowBase;
            const float cx = ax + lx + btnS * 0.5f;
            const float cy = ay + btnY + btnS * 0.5f;
            const float tipX = cx + (right ? 4.0f : -4.0f);
            const float tailX = cx + (right ? -3.0f : 3.0f);
            drawutil::PaintThickSegment(fc, tailX, cy - 5.0f, tipX, cy, 1.6f, c);
            drawutil::PaintThickSegment(fc, tipX, cy, tailX, cy + 5.0f, 1.6f, c);
        };
        drawChevron(prevX, false, 3);
        drawChevron(nextX, true, 4);

        // Close X
        if (findHover_ == 5) {
            drawutil::PaintRoundedRect(fc, ax + closeX, ay + btnY, btnS, btnS,
                th.radiusS, th.text.withAlpha(0.06f));
        }
        {
            const Color4f c = (findHover_ == 5) ? th.text : th.muted;
            const float cx = ax + closeX + btnS * 0.5f;
            const float cy = ay + btnY + btnS * 0.5f;
            drawutil::PaintThickSegment(fc, cx - 4.0f, cy - 4.0f, cx + 4.0f, cy + 4.0f, 1.5f, c, false);
            drawutil::PaintThickSegment(fc, cx + 4.0f, cy - 4.0f, cx - 4.0f, cy + 4.0f, 1.5f, c, false);
        }
    }

    bool CodeEditor::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        const bool ctrl = hasModifier(e.modifiers, KeyboardModifiers::Control);
        const bool shift = hasModifier(e.modifiers, KeyboardModifiers::Shift);

        if (ctrl && e.key == Key::F && !e.isRepeat) {
            if (!hasFocus()) return false;
            OpenFindBar();
            return true;
        }
        if (findOpen_) {
            if (e.key == Key::Escape && !ctrl) {
                CloseFindBar();
                return true;
            }
            if (findFieldFocused_) {
                if (ctrl && e.key == Key::F) return true;
                if (e.key == Key::Enter) {
                    if (shift) FindPrev(); else FindNext();
                    return true;
                }
                if (e.key == Key::Backspace) { eraseFindFieldChar(true); return true; }
                if (e.key == Key::Delete)    { eraseFindFieldChar(false); return true; }
                if (e.key == Key::LeftArrow) { moveFindFieldCursor(-1); return true; }
                if (e.key == Key::RightArrow){ moveFindFieldCursor(+1); return true; }
                if (e.key == Key::Home) { findFieldCursor_ = 0; RequestWindowRedraw(); return true; }
                if (e.key == Key::End)  { findFieldCursor_ = findQuery_.size(); RequestWindowRedraw(); return true; }
                if (ctrl && e.key == Key::V) {
                    if (Window* win = window()) {
                        std::string clip = win->GetClipboardText();
                        std::string clean;
                        for (char ch : clip) {
                            const unsigned char uc = static_cast<unsigned char>(ch);
                            clean.push_back((uc < 0x20 || uc == 0x7F) ? ' ' : ch);
                        }
                        if (!clean.empty()) insertFindText(clean);
                    }
                    return true;
                }
                // While the find field owns input, swallow every other key so the document is untouched.
                e.accept();
                return true;
            }
        }

        // Manual completion trigger (Ctrl+Space) and popup navigation/accept.
        if (ctrl && e.key == Key::Space) {
            if (!e.isRepeat) OpenCompletion();
            return true;
        }
        if (completionOpen_) {
            if (e.key == Key::Escape && !ctrl) {
                CloseCompletion();
                return true;
            }
            if (!ctrl && e.key == Key::UpArrow) { moveCompletionIndex(-1); return true; }
            if (!ctrl && e.key == Key::DownArrow) { moveCompletionIndex(+1); return true; }
            if (!ctrl && (e.key == Key::PageUp || e.key == Key::PageDown)) {
                const int page = std::max(1, completionVisibleCount());
                moveCompletionIndex((e.key == Key::PageUp) ? -page : page);
                return true;
            }
            if (!ctrl && (e.key == Key::Enter || e.key == Key::Tab)) {
                acceptCompletion();
                return true;
            }
            if (e.key == Key::Backspace) {
                const bool handled = TextEditBase::OnKeyPress(e);
                if (completionProvider_ && !isReadOnly() && !findOpen_) {
                    std::string prefix;
                    int line = 0, col = 0;
                    extractCompletionPrefix(prefix, line, col);
                    if (prefix.empty()) CloseCompletion();
                    else queryCompletion(false);
                }
                return handled;
            }
        }

        // Folding-aware navigation: vertical moves already skip hidden lines because the layout
        // only contains visible lines; Left/Right cross logical line boundaries over hidden blocks.
        if (foldable_ && !folded_.empty() && !ctrl &&
            (e.key == Key::LeftArrow || e.key == Key::RightArrow)) {
            const std::size_t cur = caretByte();
            const int line = logicalLineOfByte(cur);
            if (e.key == Key::RightArrow) {
                if (cur == lineEndByte(line)) {
                    const int total = static_cast<int>(splitLogicalLines(text_).size());
                    int next = line + 1;
                    while (next < total && isLineHidden(next)) ++next;
                    if (next < total) setCaret(lineStartByte(next), shift);
                    return true;
                }
            } else if (cur == lineStartByte(line) && line > 0) {
                int prev = line - 1;
                while (prev >= 0 && isLineHidden(prev)) --prev;
                if (prev >= 0) {
                    setCaret(lineEndByte(prev), shift);
                    return true;
                }
            }
        }
        if (foldable_ && !folded_.empty() &&
            (e.key == Key::PageUp || e.key == Key::PageDown)) {
            const EditLayout& L = layout();
            int rows = 1;
            if (L.valid && L.lineHeight > 0.0f && L.areaH > 0.0f)
                rows = std::max(1, static_cast<int>(std::floor(L.areaH / L.lineHeight)));
            beginVerticalMove((e.key == Key::PageUp) ? -rows : rows, shift);
            return true;
        }

        const bool handled = TextEditBase::OnKeyPress(e);
        if (completionOpen_) CloseCompletion();
        if (handled && foldable_ && !folded_.empty()) clampCaretVisible();
        return handled;
    }

    bool CodeEditor::OnCharInput(KeyEvent& e) {
        if (!isEnabled()) return false;
        if (findOpen_ && findFieldFocused_) {
            const char32_t ch = e.character;
            if (ch < 0x20 || ch == 0x7F) return true;
            const std::string utf8 = encodeUtf8Cp(ch);
            if (!utf8.empty()) insertFindText(utf8);
            return true;
        }
        if (hasModifier(e.modifiers, KeyboardModifiers::Control) && e.character == U' ')
            return true;
        const bool wasOpen = completionOpen_;
        const bool handled = TextEditBase::OnCharInput(e);
        if (!handled) return false;
        if (completionProvider_ && !isReadOnly() && !findOpen_) {
            if (isCompletionIdentChar(e.character))
                queryCompletion(!wasOpen);
            else
                CloseCompletion();
        }
        return handled;
    }

    bool CodeEditor::OnMousePress(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (findOpen_) {
            float bx, by, bw, bh, fx, fy, fw, fh, caseX, prevX, nextX, closeX, btnY, btnS, countX, countW;
            computeFindBarLayout(bx, by, bw, bh, fx, fy, fw, fh,
                caseX, prevX, nextX, closeX, btnY, btnS, countX, countW);
            const float lx = e.x - x();
            const float ly = e.y - y();
            if (drawutil::HitRect(lx, ly, bx, by, bw, bh)) {
                findPressInBar_ = true;
                if (e.button != MouseButton::Left) return true;
                if (drawutil::HitRect(lx, ly, closeX, btnY, btnS, btnS)) {
                    CloseFindBar();
                    return true;
                }
                if (drawutil::HitRect(lx, ly, caseX, btnY, kFindCaseW, btnS)) {
                    ToggleFindCaseSensitive();
                    return true;
                }
                if (drawutil::HitRect(lx, ly, prevX, btnY, btnS, btnS)) {
                    findFieldFocused_ = true;
                    FindPrev();
                    RequestWindowRedraw();
                    return true;
                }
                if (drawutil::HitRect(lx, ly, nextX, btnY, btnS, btnS)) {
                    findFieldFocused_ = true;
                    FindNext();
                    RequestWindowRedraw();
                    return true;
                }
                if (drawutil::HitRect(lx, ly, fx, fy, fw, fh)) {
                    findFieldFocused_ = true;
                    findFieldCursor_ = findQuery_.size();
                    RequestWindowRedraw();
                    return true;
                }
                return true;
            }
            if (findFieldFocused_) {
                findFieldFocused_ = false;
                RequestWindowRedraw();
            }
        }
        if (completionOpen_ && completionRectValid_ &&
            drawutil::HitRect(e.x, e.y, completionX_, completionY_, completionW_, completionH_)) {
            completionPressInside_ = true;
            if (e.button == MouseButton::Left) {
                const int row = completionRowAt(e.x, e.y);
                if (row >= 0) {
                    completionIndex_ = row;
                    acceptCompletion();
                }
            }
            return true;
        }
        if (completionOpen_) CloseCompletion();
        if (foldable_ && foldColumn_ && e.button == MouseButton::Left) {
            const int head = foldHeadAtPoint(e.x, e.y);
            if (head >= 0) {
                ToggleFold(head);
                return true;
            }
        }
        return TextEditBase::OnMousePress(e);
    }

    bool CodeEditor::OnMouseMove(MouseEvent& e) {
        if (isEnabled() && completionOpen_ && completionRectValid_ &&
            drawutil::HitRect(e.x, e.y, completionX_, completionY_, completionW_, completionH_)) {
            const int row = completionRowAt(e.x, e.y);
            if (row >= 0) {
                if (row != completionIndex_) {
                    completionIndex_ = row;
                    ensureCompletionVisible();
                    RequestWindowRedraw();
                }
                return true;
            }
        }
        const int foldHover = isEnabled() ? foldHeadAtPoint(e.x, e.y) : -1;
        if (foldHover != foldHoverLine_) {
            foldHoverLine_ = foldHover;
            RequestWindowRedraw();
        }
        if (findOpen_) {
            float bx, by, bw, bh, fx, fy, fw, fh, caseX, prevX, nextX, closeX, btnY, btnS, countX, countW;
            computeFindBarLayout(bx, by, bw, bh, fx, fy, fw, fh,
                caseX, prevX, nextX, closeX, btnY, btnS, countX, countW);
            const float lx = e.x - x();
            const float ly = e.y - y();
            int hover = 0;
            if (drawutil::HitRect(lx, ly, bx, by, bw, bh)) {
                if (drawutil::HitRect(lx, ly, closeX, btnY, btnS, btnS)) hover = 5;
                else if (drawutil::HitRect(lx, ly, nextX, btnY, btnS, btnS)) hover = 4;
                else if (drawutil::HitRect(lx, ly, prevX, btnY, btnS, btnS)) hover = 3;
                else if (drawutil::HitRect(lx, ly, caseX, btnY, kFindCaseW, btnS)) hover = 2;
                else if (drawutil::HitRect(lx, ly, fx, fy, fw, fh)) hover = 1;
            }
            if (hover != findHover_) {
                findHover_ = hover;
                RequestWindowRedraw();
            }
            if (hover != 0) return true;
        }
        return TextEditBase::OnMouseMove(e);
    }

    bool CodeEditor::OnMouseRelease(MouseEvent& e) {
        if (completionPressInside_) {
            completionPressInside_ = false;
            return true;
        }
        if (findPressInBar_) {
            findPressInBar_ = false;
            return true;
        }
        return TextEditBase::OnMouseRelease(e);
    }

    void CodeEditor::OnMouseLeave() {
        TextEditBase::OnMouseLeave();
        if (foldHoverLine_ != -1) {
            foldHoverLine_ = -1;
            RequestWindowRedraw();
        }
    }

    bool CodeEditor::OnMouseWheel(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (completionOpen_ && completionRectValid_ &&
            drawutil::HitRect(e.x, e.y, completionX_, completionY_, completionW_, completionH_)) {
            const int total = static_cast<int>(completionItems_.size());
            const int vis = completionVisibleCount();
            if (total > vis) {
                int steps = e.wheelDelta / 120;
                if (steps == 0 && e.wheelDelta != 0) steps = (e.wheelDelta > 0) ? 1 : -1;
                if (steps != 0) {
                    const int dir = (steps > 0) ? -1 : 1;
                    completionScroll_ = std::clamp(completionScroll_ + dir * std::abs(steps),
                        0, std::max(0, total - vis));
                    RequestWindowRedraw();
                }
            }
            e.accept();
            return true;
        }
        return TextEditBase::OnMouseWheel(e);
    }

    void CodeEditor::OnFocusOut() {
        if (completionOpen_) CloseCompletion();
        TextEditBase::OnFocusOut();
    }

}
