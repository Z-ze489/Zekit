#include "pch.h"

#include <algorithm>
#include <cctype>
#include <vector>

#include "include/ZeCodeEditor.h"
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

        Color4f findErrorColor(const Theme& th) {
            if (Themes::Luminance(th.bg) < 0.5f) return th.danger;
            return Color4f::FromHex(0xEF4444);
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
        highlighter_ = std::move(h);
        RequestWindowRedraw();
    }

    void CodeEditor::SetTokenColor(SyntaxTokenKind kind, const Color4f& c) {
        const int i = static_cast<int>(kind);
        if (i < 0 || i >= static_cast<int>(SyntaxTokenKind::Count)) return;
        tokenColor_[i] = c;
        tokenCustom_[i] = true;
        RequestWindowRedraw();
    }

    void CodeEditor::SetWordWrap(bool on) {
        if (wordWrap_ == on) return;
        wordWrap_ = on;
        markLayoutDirty();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void CodeEditor::SetTabWidth(int spaces) {
        tabWidth_ = std::max(1, spaces);
        RequestWindowRedraw();
    }

    void CodeEditor::SetVisibleLines(int lines) {
        visibleLines_ = std::max(1, lines);
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void CodeEditor::SetAutoHeight(bool on) {
        if (autoHeight_ == on) return;
        autoHeight_ = on;
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void CodeEditor::SetShowLineNumbers(bool on) {
        if (showLineNumbers_ == on) return;
        showLineNumbers_ = on;
        markLayoutDirty();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    float CodeEditor::leadingContentInset() const {
        if (!showLineNumbers_) return 0.0f;
        int lines = 1;
        for (char c : text_) if (c == '\n') ++lines;
        int digits = 1;
        for (int n = lines; n >= 10; n /= 10) ++digits;
        if (digits < 2) digits = 2;
        const float digitW = std::max(6.0f, static_cast<float>(textStyle_.font.pixelSize) * 0.62f);
        return std::ceil(static_cast<float>(digits) * digitW) + 14.0f;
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
            return fc.MeasureText(s, textStyle_.font).width; }, out.areaW, out);
    }

    void CodeEditor::wrapAll(const WidthFn& measure, float availW, EditLayout& out) const {
        const std::string_view all(text_);
        const float avail = std::max(0.0f, availW);
        const std::size_t n = all.size();

        std::size_t paraBegin = 0;
        for (;;) {
            const std::size_t nl = all.find('\n', paraBegin);
            const bool hard = (nl != std::string_view::npos);
            const std::size_t paraEnd = hard ? nl : n;
            wrapParagraph(measure, all, paraBegin, paraEnd, hard, avail, out);
            if (!hard) break;
            paraBegin = paraEnd + 1;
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
            return win->MeasureText(s, textStyle_.font).width; }, innerW, tmp);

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

            const TextMetrics segTm = fc.MeasureText(seg, textStyle_.font);
            paintTextAt(fc, seg, x, ly, segTm, tcs);
            x += segTm.width;
        }
    }

    void CodeEditor::paintContent(FrameCollector& fc) const {
        TextEditBase::paintContent(fc);
        if (showLineNumbers_) {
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

                        fc.PushClip(gutterX, gutterY, gutterW, gutterH);
                        int lineNo = 1;
                        for (std::size_t i = 0; i < L.lines.size(); ++i) {
                            const EditLine& ln = L.lines[i];
                            const bool newLogical = (i == 0) || L.lines[i - 1].hard;
                            if (i > 0 && L.lines[i - 1].hard) ++lineNo;
                            if (!newLogical) continue;
                            const float ly = baseY + ln.top;
                            if (ly + L.lineHeight < L.areaY || ly > L.areaY + L.areaH) continue;
                            const std::string num = std::to_string(lineNo);
                            const TextMetrics tm = fc.MeasureText(num, font);
                            fc.AddText(num, font, numRight - tm.width, ly + tm.ascent, numColor);
                        }
                        fc.PopClip();
                    }
                }
            }
        }
        if (findOpen_) paintFindBar(fc);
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
        SelectRange(m.begin, m.end);
        RequestWindowRedraw();
    }

    void CodeEditor::FindPrev() {
        if (!findOpen_ || findMatches_.empty()) return;
        const int n = static_cast<int>(findMatches_.size());
        findCurrent_ = (findCurrent_ <= 0) ? (n - 1) : (findCurrent_ - 1);
        SetMatchHighlights(findMatches_, findCurrent_);
        const MatchRange& m = findMatches_[static_cast<std::size_t>(findCurrent_)];
        SelectRange(m.begin, m.end);
        RequestWindowRedraw();
    }

    void CodeEditor::ToggleFindCaseSensitive() {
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
            if (!findFieldFocused_) {
                return TextEditBase::OnKeyPress(e);
            }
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
        return TextEditBase::OnKeyPress(e);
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
        return TextEditBase::OnCharInput(e);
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
        return TextEditBase::OnMousePress(e);
    }

    bool CodeEditor::OnMouseMove(MouseEvent& e) {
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
        if (findPressInBar_) {
            findPressInBar_ = false;
            return true;
        }
        return TextEditBase::OnMouseRelease(e);
    }

}
