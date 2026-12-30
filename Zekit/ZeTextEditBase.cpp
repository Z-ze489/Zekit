#include "pch.h"

#ifdef _WIN32
#include <Windows.h>
#include <imm.h>
#pragma comment(lib, "imm32.lib")
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

#include "include/ZeTextEditBase.h"
#include "include/Zekit.h"
#include "ZeFrameCollector.h"
#include "ZeDrawUtil.h"

namespace {

    std::size_t Utf8CharCount(std::string_view s) {
        std::size_t n = 0;
        for (char ch : s) {
            if ((static_cast<unsigned char>(ch) & 0xC0) != 0x80) ++n;
        }
        return n;
    }

    std::size_t Utf8ByteLimit(std::string_view s, std::size_t maxChars) {
        if (maxChars == 0) return 0;
        std::size_t n = 0;
        for (std::size_t i = 0; i < s.size(); ++i) {
            if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
                if (n == maxChars) return i;
                ++n;
            }
        }
        return s.size();
    }

    std::string CleanInputText(std::string_view utf8, bool keepNewline, int tabSpaces) {
        const int spaces = std::max(1, tabSpaces);
        std::string clean;
        clean.reserve(utf8.size());
        for (std::size_t i = 0; i < utf8.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(utf8[i]);
            if (c == '\r') {
                if (!keepNewline) { clean.push_back(' '); continue; }
                clean.push_back('\n');
                if (i + 1 < utf8.size() && utf8[i + 1] == '\n') ++i;
                continue;
            }
            if (c == '\n') { clean.push_back(keepNewline ? '\n' : ' '); continue; }
            if (c == '\t') {
                if (!keepNewline) { clean.push_back(' '); continue; }
                clean.append(static_cast<std::size_t>(spaces), ' ');
                continue;
            }
            clean.push_back((c >= 0x20 && c != 0x7F) ? static_cast<char>(c) : ' ');
        }
        return clean;
    }
}

namespace Kit {

    namespace {
        constexpr long long kCaretHalfPeriodMs = 530;
        constexpr float     kCaretWidth = 1.5f;

        inline unsigned long long nowMs() {
            return static_cast<unsigned long long>(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count());
        }

        std::string CodepointToUtf8(char32_t c) {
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

#ifdef _WIN32
        std::string Utf16ToUtf8(const wchar_t* s, int len) {
            if (!s || len <= 0) return {};
            const int n = WideCharToMultiByte(CP_UTF8, 0, s, len, nullptr, 0, nullptr, nullptr);
            std::string out(n >= 0 ? n : 0, '\0');
            if (n > 0)
                WideCharToMultiByte(CP_UTF8, 0, s, len, out.data(), n, nullptr, nullptr);
            return out;
        }

        [[maybe_unused]]
        std::wstring Utf8ToUtf16(const std::string& s) {
            if (s.empty()) return {};
            const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
            std::wstring out(n > 0 ? n : 0, L'\0');
            if (n > 0)
                MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
            return out;
        }
#else
        std::string Utf16ToUtf8(const wchar_t* s, int len) {
            if (!s || len <= 0) return {};
            std::string out;
            out.reserve(static_cast<std::size_t>(len));
            for (int i = 0; i < len; ++i) {
                uint32_t cp = static_cast<uint32_t>(s[i]);
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < len) {
                    const uint32_t lo = static_cast<uint32_t>(s[i + 1]);
                    if (lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        ++i;
                    }
                }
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
            }
            return out;
        }

        [[maybe_unused]]
        std::wstring Utf8ToUtf16(const std::string& s) {
            std::wstring out;
            out.reserve(s.size());
            std::size_t i = 0, n = s.size();
            while (i < n) {
                const unsigned char c = static_cast<unsigned char>(s[i]);
                uint32_t cp = 0;
                std::size_t extra = 0;
                if (c < 0x80) { cp = c;            extra = 0; }
                else if ((c >> 5) == 0x6) { cp = c & 0x1F; extra = 1; }
                else if ((c >> 4) == 0xE) { cp = c & 0x0F; extra = 2; }
                else if ((c >> 3) == 0x1E) { cp = c & 0x07; extra = 3; }
                else { ++i; continue; }
                for (std::size_t k = 1; k <= extra; ++k) {
                    if (i + k >= n) { cp = 0; break; }
                    cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
                }
                i += extra + 1;
                if (cp == 0) continue;
                if (cp < 0x10000) {
                    out.push_back(static_cast<wchar_t>(cp));
                } else {
                    cp -= 0x10000;
                    out.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
                    out.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
                }
            }
            return out;
        }
#endif

        [[maybe_unused]]
        std::u32string Utf16ToCodepoints(const wchar_t* s, int len) {
            std::u32string out;
            if (!s || len <= 0) return out;
            out.reserve(static_cast<std::size_t>(len));
            for (int i = 0; i < len; ++i) {
                uint32_t cp = static_cast<uint32_t>(s[i]);
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < len) {
                    const uint32_t lo = static_cast<uint32_t>(s[i + 1]);
                    if (lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        ++i;
                    }
                }
                if (cp == 0) continue;
                out.push_back(static_cast<char32_t>(cp));
            }
            return out;
        }

        std::size_t snapToBoundary(const std::vector<std::size_t>& b, std::size_t byte) {
            std::size_t best = 0;
            for (std::size_t i = 0; i < b.size(); ++i) {
                if (b[i] <= byte) best = b[i];
                else break;
            }
            return best;
        }

        // ---- Word segmentation helpers (double-click / Ctrl+arrows / Ctrl+Backspace|Delete) ----
        constexpr long long kDoubleClickMs = 400;
        constexpr float     kDoubleClickSlop = 4.0f;

        std::vector<std::size_t> utf8Offsets(std::string_view s) {
            std::vector<std::size_t> b;
            b.push_back(0);
            std::size_t i = 0;
            while (i < s.size()) {
                const unsigned char c = static_cast<unsigned char>(s[i]);
                std::size_t len = 1;
                if (c < 0x80) len = 1;
                else if ((c >> 5) == 0x6) len = 2;
                else if ((c >> 4) == 0xE) len = 3;
                else if ((c >> 3) == 0x1E) len = 4;
                i += len;
                if (i > s.size()) i = s.size();
                b.push_back(i);
            }
            return b;
        }

        char32_t decodeAt(std::string_view s, const std::vector<std::size_t>& b, std::size_t i) {
            if (i + 1 >= b.size()) return 0;
            const std::size_t p = b[i];
            const std::size_t n = b[i + 1] - p;
            const unsigned char c = static_cast<unsigned char>(s[p]);
            if (n <= 1) return c;
            if (n == 2) return ((c & 0x1F) << 6) | (static_cast<unsigned char>(s[p + 1]) & 0x3F);
            if (n == 3) return ((c & 0x0F) << 12)
                | ((static_cast<unsigned char>(s[p + 1]) & 0x3F) << 6)
                | (static_cast<unsigned char>(s[p + 2]) & 0x3F);
            return ((c & 0x07) << 18)
                | ((static_cast<unsigned char>(s[p + 1]) & 0x3F) << 12)
                | ((static_cast<unsigned char>(s[p + 2]) & 0x3F) << 6)
                | (static_cast<unsigned char>(s[p + 3]) & 0x3F);
        }

        enum class CharKind { Space, Punct, Word, Cjk };

        bool isUnicodeSpace(char32_t c) {
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') return true;
            if (c < 0x80) return false;
            return c == 0x00A0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A)
                || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
        }

        bool isCjkIdeograph(char32_t c) {
            return (c >= 0x3400 && c <= 0x4DBF) || (c >= 0x4E00 && c <= 0x9FFF)
                || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0x20000 && c <= 0x2FA1F);
        }

        bool isUnicodePunct(char32_t c) {
            if (c < 0x80) return false;
            return (c >= 0x00A1 && c <= 0x00BF) || (c >= 0x2000 && c <= 0x206F)
                || (c >= 0x2E00 && c <= 0x2E7F) || (c >= 0x3001 && c <= 0x303F)
                || (c >= 0xFE10 && c <= 0xFE1F) || (c >= 0xFE30 && c <= 0xFE4F)
                || (c >= 0xFF01 && c <= 0xFF0F) || (c >= 0xFF1A && c <= 0xFF20)
                || (c >= 0xFF3B && c <= 0xFF40) || (c >= 0xFF5B && c <= 0xFF65);
        }

        CharKind classifyCp(char32_t c) {
            if (isUnicodeSpace(c)) return CharKind::Space;
            if (c < 0x20 || c == 0x7F) return CharKind::Space;
            if (c < 0x80) {
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
                    return CharKind::Word;
                return CharKind::Punct;
            }
            if (isCjkIdeograph(c)) return CharKind::Cjk;
            if (isUnicodePunct(c)) return CharKind::Punct;
            return CharKind::Word;
        }

        bool isSeparatorKind(CharKind k) { return k == CharKind::Space || k == CharKind::Punct; }

        // Character index containing byte (byte == size picks the last character).
        std::size_t charIndexAtByte(const std::vector<std::size_t>& b, std::size_t byte) {
            const std::size_t n = b.size() - 1;
            if (n == 0) return 0;
            if (byte >= b[n]) return n - 1;
            std::size_t lo = 0, hi = n - 1;
            while (lo < hi) {
                const std::size_t mid = lo + (hi - lo + 1) / 2;
                if (b[mid] <= byte) lo = mid; else hi = mid - 1;
            }
            return lo;
        }

        // Boundary index k with b[k] <= byte (largest such k).
        std::size_t boundaryIndexAtByte(const std::vector<std::size_t>& b, std::size_t byte) {
            const std::size_t n = b.size() - 1;
            if (byte >= b[n]) return n;
            std::size_t lo = 0, hi = n;
            while (lo < hi) {
                const std::size_t mid = lo + (hi - lo + 1) / 2;
                if (b[mid] <= byte) lo = mid; else hi = mid - 1;
            }
            return lo;
        }

        // [lo, hi) byte range of the word/run containing byte.
        std::pair<std::size_t, std::size_t> wordRangeAt(std::string_view text, std::size_t byte) {
            const std::vector<std::size_t> b = utf8Offsets(text);
            const std::size_t n = b.size() - 1;
            if (n == 0) return { 0, 0 };
            const std::size_t i = charIndexAtByte(b, byte);
            const char32_t cp = decodeAt(text, b, i);
            const CharKind k = classifyCp(cp);
            auto sameRun = [&](std::size_t j) -> bool {
                const char32_t c = decodeAt(text, b, j);
                const CharKind ck = classifyCp(c);
                if (ck != k) return false;
                if (k == CharKind::Cjk) return c == cp;  // adjacent identical CJK chars form a run
                return true;
            };
            std::size_t lo = i, hi = i + 1;
            while (lo > 0 && sameRun(lo - 1)) --lo;
            while (hi < n && sameRun(hi)) ++hi;
            return { b[lo], b[hi] };
        }

        std::size_t wordRunStart(std::string_view text, const std::vector<std::size_t>& b, std::size_t i) {
            const std::size_t n = b.size() - 1;
            if (i >= n) return i;
            const char32_t cp = decodeAt(text, b, i);
            const CharKind k = classifyCp(cp);
            std::size_t lo = i;
            while (lo > 0) {
                const char32_t c = decodeAt(text, b, lo - 1);
                if (classifyCp(c) != k) break;
                if (k == CharKind::Cjk && c != cp) break;
                --lo;
            }
            return lo;
        }

        std::size_t wordRunEnd(std::string_view text, const std::vector<std::size_t>& b, std::size_t i) {
            const std::size_t n = b.size() - 1;
            if (i >= n) return i;
            const char32_t cp = decodeAt(text, b, i);
            const CharKind k = classifyCp(cp);
            std::size_t hi = i + 1;
            while (hi < n) {
                const char32_t c = decodeAt(text, b, hi);
                if (classifyCp(c) != k) break;
                if (k == CharKind::Cjk && c != cp) break;
                ++hi;
            }
            return hi;
        }

        // Byte index to the start of the next word (right). Separator runs are skipped.
        std::size_t nextWordBoundary(std::string_view text, std::size_t byte) {
            const std::vector<std::size_t> b = utf8Offsets(text);
            const std::size_t n = b.size() - 1;
            if (n == 0) return 0;
            const std::size_t k = boundaryIndexAtByte(b, byte);
            if (k >= n) return text.size();
            CharKind ck = classifyCp(decodeAt(text, b, k));
            if (isSeparatorKind(ck)) {
                std::size_t j = k;
                while (j < n && isSeparatorKind(classifyCp(decodeAt(text, b, j)))) ++j;
                return b[j];
            }
            std::size_t j = wordRunEnd(text, b, k);
            while (j < n && isSeparatorKind(classifyCp(decodeAt(text, b, j)))) ++j;
            return b[j];
        }

        // Byte index to the start of the previous word (left). Separator runs are skipped.
        std::size_t prevWordBoundary(std::string_view text, std::size_t byte) {
            const std::vector<std::size_t> b = utf8Offsets(text);
            const std::size_t n = b.size() - 1;
            if (n == 0) return 0;
            std::size_t k = boundaryIndexAtByte(b, byte);
            if (k == 0) return 0;
            if (isSeparatorKind(classifyCp(decodeAt(text, b, k - 1)))) {
                while (k > 0 && isSeparatorKind(classifyCp(decodeAt(text, b, k - 1)))) --k;
                if (k == 0) return 0;
            }
            const std::size_t s = wordRunStart(text, b, k - 1);
            return b[s];
        }

        // End of the word/run deleted by Ctrl+Delete starting at byte (includes trailing separators).
        std::size_t rightDeleteBoundary(std::string_view text, std::size_t byte) {
            const std::vector<std::size_t> b = utf8Offsets(text);
            const std::size_t n = b.size() - 1;
            if (n == 0) return 0;
            const std::size_t k = boundaryIndexAtByte(b, byte);
            if (k >= n) return text.size();
            if (isSeparatorKind(classifyCp(decodeAt(text, b, k)))) {
                std::size_t j = k;
                while (j < n && isSeparatorKind(classifyCp(decodeAt(text, b, j)))) ++j;
                if (j >= n) return text.size();
                return nextWordBoundary(text, b[j]);
            }
            return nextWordBoundary(text, b[k]);
        }

        // ---- Find helpers (UTF-8 code-point walking; no byte cutting) ----
        struct Utf8CharPos {
            std::size_t byte = 0;
            char32_t    cp = 0;
        };

        // Decodes UTF-8 into (byte offset, code point) pairs and appends a sentinel at s.size().
        std::vector<Utf8CharPos> decodeUtf8Chars(std::string_view s) {
            std::vector<Utf8CharPos> out;
            out.reserve(s.size() + 1);
            std::size_t i = 0;
            const std::size_t n = s.size();
            while (i < n) {
                const unsigned char c = static_cast<unsigned char>(s[i]);
                std::size_t len = 1;
                char32_t cp = c;
                if (c < 0x80) {
                    len = 1; cp = c;
                } else if ((c >> 5) == 0x6) {
                    len = 2; cp = c & 0x1F;
                } else if ((c >> 4) == 0xE) {
                    len = 3; cp = c & 0x0F;
                } else if ((c >> 3) == 0x1E) {
                    len = 4; cp = c & 0x07;
                } else {
                    len = 1; cp = c;
                }
                if (i + len > n) {
                    len = 1;
                    cp = c;
                } else {
                    bool ok = true;
                    for (std::size_t k = 1; k < len; ++k) {
                        const unsigned char cc = static_cast<unsigned char>(s[i + k]);
                        if ((cc & 0xC0) != 0x80) { ok = false; break; }
                        cp = (cp << 6) | (cc & 0x3F);
                    }
                    if (!ok) { len = 1; cp = c; }
                }
                out.push_back(Utf8CharPos{ i, cp });
                i += len;
            }
            out.push_back(Utf8CharPos{ n, 0 });
            return out;
        }

        char32_t foldCaseCp(char32_t c) {
            if (c >= 'A' && c <= 'Z') return c + 32;
            // Latin-1 Supplement uppercase (À-Ö, Ø-Þ)
            if (c >= 0x00C0 && c <= 0x00DE && c != 0x00D7) return c + 0x20;
            // Greek uppercase (Α-Ω minus final sigma gap)
            if (c >= 0x0391 && c <= 0x03AB && c != 0x03A2) return c + 0x20;
            // Cyrillic uppercase (А-Я)
            if (c >= 0x0410 && c <= 0x042F) return c + 0x20;
            return c;
        }
    }

    TextEditBase::TextEditBase(std::string placeholder) : TextWidget(std::string()) {
        ApplyTheme(Themes::Light());
        placeholder_ = std::move(placeholder);
        SetFocusable(true);
        SetCursor(Cursor::Text);
        caretAnchor_ = std::chrono::steady_clock::now();
    }

    const BoxStyle& TextEditBase::themeBox(const Theme& t) const { return t.input.box; }
    const TextStyle& TextEditBase::themeText(const Theme& t) const { return t.input.text; }

    void TextEditBase::ApplyTheme(const Theme& t) {
        TextWidget::ApplyTheme(t);
        if (contentPaddingCustom_) box_.padding = savedContentPadding_;
    }

    void TextEditBase::SetPadding(float top, float right, float bottom, float left) {
        if (rejectIfMovedFrom(__func__)) return;
        BoxWidget::SetPadding(top, right, bottom, left);
        savedContentPadding_ = box_.padding;
        contentPaddingCustom_ = true;
    }

    void TextEditBase::SetPadding(float horizontal, float vertical) {
        if (rejectIfMovedFrom(__func__)) return;
        BoxWidget::SetPadding(horizontal, vertical);
        savedContentPadding_ = box_.padding;
        contentPaddingCustom_ = true;
    }

    void TextEditBase::SetPadding(float all) {
        if (rejectIfMovedFrom(__func__)) return;
        BoxWidget::SetPadding(all);
        savedContentPadding_ = box_.padding;
        contentPaddingCustom_ = true;
    }

    void TextEditBase::SetText(const std::string& text) {
        if (rejectIfMovedFrom(__func__)) return;
        std::string clean = CleanInputText(text, acceptsNewline(), tabSpaces());
        if (maxLength_ > 0) {
            const std::size_t keep = Utf8ByteLimit(clean, maxLength_);
            if (keep < clean.size()) clean.resize(keep);
        }
        TextWidget::SetText(clean);
        caret_ = text_.size();
        selAnchor_ = caret_;
        cancelVerticalPending();
        resetBlink();
        if (hasFocus()) {
            requestCaretVisible();
        } else {
            scrollX_ = 0.0f;
            scrollY_ = 0.0f;
            ensureCaretVisible_ = false;
        }
        ClearUndoHistory();
        changed();
        RequestWindowRedraw();
    }

    void TextEditBase::changed() {
        layoutDirty_ = true;
        onTextMutated();
        // L1：文本内容变化（行数/行宽都可能改变 hint 测量结果）→ 推进布局轮使缓存失效
        BumpLayoutEpoch();
        WidgetHandle<TextEditBase> self(*this);
        {
            auto cb = onTextChanged_;
            if (cb) cb(text_);
        }
        if (!self) return;
        {
            auto cb = selfOnTextChanged_;
            if (cb) cb(*self, self->text_);
        }

        if (self) self->RequestWindowRedraw();
    }

    void TextEditBase::Submit() {
        WidgetHandle<TextEditBase> self(*this);
        {
            auto cb = onReturn_;
            if (cb) cb(text_);
        }
        if (!self) return;
        {
            auto cb = selfOnReturn_;
            if (cb) cb(*self, self->text_);
        }
    }

    std::size_t TextEditBase::TextLength() const {
        return Utf8CharCount(text_);
    }

    void TextEditBase::insertText(const std::string& utf8) {
        insertTextImpl(utf8, false);
    }

    void TextEditBase::AppendText(const std::string& utf8) {
        if (readOnly_ || utf8.empty()) return;
        const std::size_t oldCaret = caret_;
        const std::size_t oldAnchor = selAnchor_;
        caret_ = text_.size();
        selAnchor_ = caret_;
        const std::size_t before = text_.size();
        insertText(utf8);
        if (text_.size() == before) {
            // Nothing inserted (e.g. max length reached): restore the original caret/selection.
            caret_ = oldCaret;
            selAnchor_ = oldAnchor;
        }
    }

    void TextEditBase::insertTextImpl(const std::string& utf8, bool coalesce, int coalesceKind) {
        if (readOnly_) return;
        if (utf8.empty()) return;
        cancelVerticalPending();
        bool recorded = false;
        if (hasSelection()) {
            pushUndoState(coalesce, coalesceKind);
            recorded = true;
            deleteSelectionRaw();
        }

        const bool keepNewline = acceptsNewline();
        std::string clean = CleanInputText(utf8, keepNewline, tabSpaces());

        if (maxLength_ > 0) {
            const std::size_t cur = Utf8CharCount(text_);
            if (cur >= maxLength_) return;
            const std::size_t room = maxLength_ - cur;
            if (Utf8CharCount(clean) > room) {
                clean.resize(Utf8ByteLimit(clean, room));
                if (clean.empty()) return;
            }
        }

        if (!recorded) pushUndoState(coalesce, coalesceKind);
        text_.insert(caret_, clean);
        caret_ += clean.size();
        selAnchor_ = caret_;
        resetBlink();
        requestCaretVisible();
        changed();
    }

    void TextEditBase::deleteSelectionRaw() {
        if (readOnly_) return;
        if (!hasSelection()) return;
        const std::size_t lo = std::min(selAnchor_, caret_);
        const std::size_t hi = std::max(selAnchor_, caret_);
        text_.erase(lo, hi - lo);
        caret_ = lo;
        selAnchor_ = lo;
        resetBlink();
        requestCaretVisible();
        changed();
    }

    void TextEditBase::deleteSelection() {
        if (readOnly_) return;
        if (!hasSelection()) return;
        pushUndoState(false);
        deleteSelectionRaw();
    }

    void TextEditBase::eraseChars(bool before, std::size_t count) {
        if (readOnly_) return;
        if (text_.empty() || count == 0) return;
        if (hasSelection()) { deleteSelection(); return; }
        cancelVerticalPending();
        const std::vector<std::size_t> b = Utf8Boundaries(text_);

        std::size_t pos = 0;
        while (pos < b.size() && b[pos] != caret_) ++pos;
        if (pos >= b.size()) { caret_ = text_.size(); return; }

        if (before) {
            if (pos == 0) return;
            if (count > pos) count = pos;
            const std::size_t from = b[pos - count];
            eraseRange(from, caret_, true, 2);   // consecutive Backspace merges within 500 ms
        }
        else {
            if (pos + count >= b.size()) count = b.size() - 1 - pos;
            if (count == 0) return;
            eraseRange(caret_, b[pos + count], true, 3);   // consecutive Delete merges within 500 ms
        }
    }

    void TextEditBase::eraseRange(std::size_t lo, std::size_t hi, bool coalesce, int coalesceKind) {
        if (readOnly_ || text_.empty()) return;
        const std::vector<std::size_t> b = Utf8Boundaries(text_);
        lo = snapToBoundary(b, std::min(lo, text_.size()));
        hi = snapToBoundary(b, std::min(hi, text_.size()));
        if (hi <= lo) return;
        cancelVerticalPending();
        pushUndoState(coalesce, coalesceKind);
        text_.erase(lo, hi - lo);
        caret_ = lo;
        selAnchor_ = lo;
        resetBlink();
        requestCaretVisible();
        changed();
    }

    void TextEditBase::moveWord(int dir, bool select) {
        const std::vector<std::size_t> b = Utf8Boundaries(text_);
        const std::size_t cur = snapToBoundary(b, std::min(caret_, text_.size()));
        const std::size_t target = (dir < 0) ? prevWordBoundary(text_, cur)
            : nextWordBoundary(text_, cur);
        setCaret(target, select);
    }

    void TextEditBase::deleteWord(bool before) {
        if (readOnly_) return;
        if (hasSelection()) { deleteSelection(); return; }
        if (text_.empty()) return;
        const std::size_t cur = snapToBoundary(Utf8Boundaries(text_), std::min(caret_, text_.size()));
        if (before) {
            const std::size_t lo = prevWordBoundary(text_, cur);
            if (lo >= cur) return;
            eraseRange(lo, cur, false, 0);
        } else {
            const std::size_t hi = rightDeleteBoundary(text_, cur);
            if (hi <= cur) return;
            eraseRange(cur, hi, false, 0);
        }
    }

    void TextEditBase::setCaret(std::size_t byte, bool select) {
        cancelVerticalPending();
        breakTypingCoalesce();
        const std::vector<std::size_t> b = Utf8Boundaries(text_);
        caret_ = snapToBoundary(b, std::min(byte, text_.size()));
        if (!select) selAnchor_ = caret_;
        resetBlink();
        requestCaretVisible();
    }

    void TextEditBase::SelectAll() {
        if (text_.empty()) return;
        cancelVerticalPending();
        breakTypingCoalesce();
        selAnchor_ = 0;
        caret_ = text_.size();
        resetBlink();
        requestCaretVisible();
        RequestWindowRedraw();
    }

    void TextEditBase::ClearSelection() {
        if (rejectIfMovedFrom(__func__)) return;
        if (!hasSelection()) return;
        breakTypingCoalesce();
        selAnchor_ = caret_;
        RequestWindowRedraw();
    }

    std::string TextEditBase::SelectedText() const {
        if (!hasSelection()) return {};
        const std::size_t lo = std::min(selAnchor_, caret_);
        const std::size_t hi = std::max(selAnchor_, caret_);
        return text_.substr(lo, hi - lo);
    }

    std::vector<MatchRange> TextEditBase::FindMatches(const std::string& needle,
        bool caseSensitive) const {
        std::vector<MatchRange> result;
        if (needle.empty() || text_.empty()) return result;

        const std::vector<Utf8CharPos> hay = decodeUtf8Chars(text_);
        const std::vector<Utf8CharPos> pat = decodeUtf8Chars(needle);
        const std::size_t hn = hay.size() - 1;   // sentinel excluded
        const std::size_t pn = pat.size() - 1;
        if (pn == 0 || pn > hn) return result;

        auto eq = [caseSensitive](char32_t a, char32_t b) {
            if (a == b) return true;
            if (caseSensitive) return false;
            return foldCaseCp(a) == foldCaseCp(b);
        };

        std::size_t i = 0;
        while (i + pn <= hn) {
            bool match = true;
            for (std::size_t k = 0; k < pn; ++k) {
                if (!eq(hay[i + k].cp, pat[k].cp)) { match = false; break; }
            }
            if (match) {
                result.push_back(MatchRange{ hay[i].byte, hay[i + pn].byte });
                i += pn;   // non-overlapping, ascending
            } else {
                ++i;
            }
        }
        return result;
    }

    void TextEditBase::SetMatchHighlights(const std::vector<MatchRange>& all, int currentIndex) {
        if (rejectIfMovedFrom(__func__)) return;
        matchHighlights_ = all;
        matchCurrent_ = (currentIndex >= 0 && static_cast<std::size_t>(currentIndex) < all.size())
            ? currentIndex : -1;
        RequestWindowRedraw();
    }

    void TextEditBase::ClearMatchHighlights() {
        if (rejectIfMovedFrom(__func__)) return;
        if (matchHighlights_.empty() && matchCurrent_ < 0) return;
        matchHighlights_.clear();
        matchCurrent_ = -1;
        RequestWindowRedraw();
    }

    void TextEditBase::SelectRange(std::size_t begin, std::size_t end) {
        std::size_t lo = std::min(begin, end);
        std::size_t hi = std::max(begin, end);
        const std::vector<std::size_t> b = Utf8Boundaries(text_);
        lo = snapToBoundary(b, std::min(lo, text_.size()));
        hi = snapToBoundary(b, std::min(hi, text_.size()));
        cancelVerticalPending();
        breakTypingCoalesce();
        selAnchor_ = lo;
        caret_ = hi;
        resetBlink();
        requestCaretVisible();
        RequestWindowRedraw();
    }

    bool TextEditBase::Copy() const {
        if (text_.empty()) return false;
        Kit::Window* w = window();
        if (!w) return false;

        if (hasSelection()) {
            w->SetClipboardText(SelectedText());
        } else {
            w->SetClipboardText(text_);
        }
        return true;
    }

    bool TextEditBase::Cut() {
        if (readOnly_) return false;
        if (!hasSelection()) return false;
        if (!Copy()) return false;
        deleteSelection();
        return true;
    }

    bool TextEditBase::Paste() {
        if (readOnly_) return false;
        Kit::Window* w = window();
        if (!w) return false;

        const std::string clip = w->GetClipboardText();
        if (clip.empty()) return false;

        insertText(clip);
        return true;
    }

    float TextEditBase::linePrefixWidth(FrameCollector& fc, const EditLine& line,
        std::size_t byteIdx) const {
        if (byteIdx <= line.begin || text_.empty()) return 0.0f;
        const std::size_t hi = std::min(byteIdx, line.end);
        if (hi <= line.begin) return 0.0f;
        return fc.MeasureText(
            std::string_view(text_).substr(line.begin, hi - line.begin), textStyle_.font,
            textStyle_.letterSpacing).width;
    }

    std::size_t TextEditBase::byteAtXInLine(FrameCollector& fc, const EditLine& line,
        float x) const {
        if (line.end <= line.begin) return line.begin;
        const std::string_view whole(text_);
        const std::string_view body = whole.substr(line.begin, line.end - line.begin);
        const std::vector<std::size_t> b = Utf8Boundaries(body);
        if (b.size() < 2) return line.begin;

        std::size_t lo = 0, hi = b.size() - 1;
        while (lo < hi) {
            const std::size_t mid = lo + (hi - lo + 1) / 2;
            const float w = fc.MeasureText(whole.substr(line.begin, b[mid]), textStyle_.font,
                textStyle_.letterSpacing).width;
            if (w <= x) lo = mid; else hi = mid - 1;
        }
        if (lo + 1 < b.size()) {
            const float wLo = fc.MeasureText(whole.substr(line.begin, b[lo]), textStyle_.font,
                textStyle_.letterSpacing).width;
            const float wHi = fc.MeasureText(whole.substr(line.begin, b[lo + 1]), textStyle_.font,
                textStyle_.letterSpacing).width;
            if (std::fabs(wHi - x) < std::fabs(wLo - x)) ++lo;
        }
        return line.begin + b[lo];
    }

    std::size_t TextEditBase::caretLineIndex() const {
        const auto& L = layout_.lines;
        if (L.empty()) return 0;
        for (std::size_t i = 0; i < L.size(); ++i) {
            if (caret_ < L[i].end) return i;
            if (caret_ == L[i].end) {
                if (i + 1 < L.size() && L[i + 1].begin == L[i].end) return i + 1;
                return i;
            }
        }
        return L.size() - 1;
    }

    std::size_t TextEditBase::pointToCaret(FrameCollector& fc, float localX, float localY) const {
        const auto& L = layout_.lines;
        if (L.empty()) return text_.size();
        float offX = 0.0f, offY = 0.0f;
        blockOffsets(offX, offY);
        (void)offX;

        int idx = 0;
        if (layout_.lineHeight > 0.0f)
            idx = static_cast<int>(std::floor((localY - offY) / layout_.lineHeight));
        if (idx < 0) idx = 0;
        if (idx >= static_cast<int>(L.size())) idx = static_cast<int>(L.size()) - 1;

        {
            const EditLine& ln = L[static_cast<std::size_t>(idx)];
            const float lineOff = drawutil::LineAlignX(textStyle_.hAlign, layout_.areaW, ln.width);
            return byteAtXInLine(fc, ln, localX - lineOff);
        }
    }

    float TextEditBase::linesHintHeight(int visibleLines) const {
        Window* win = window();
        if (!win) return 0.0f;

        const TextMetrics tm = win->MeasureText(std::string_view("Ag"), textStyle_.font);
        const float lineH = (textStyle_.lineHeight > 0.0f) ? textStyle_.lineHeight : tm.height;

        return lineH * static_cast<float>(std::max(1, visibleLines))
            + box_.padding.top + box_.padding.bottom
            + box_.border.width[0] + box_.border.width[2];
    }

    void TextEditBase::blockOffsets(float& offsetX, float& offsetY) const {
        const float restX = layout_.areaW - layout_.maxWidth;
        const float restY = layout_.areaH - layout_.totalH;
        offsetX = (restX > 0.0f) ? alignOffsetX(textStyle_.hAlign, restX) : 0.0f;
        offsetY = (restY > 0.0f) ? alignOffsetY(textStyle_.vAlign, restY) : 0.0f;
    }

    void TextEditBase::ensureLayout(FrameCollector& fc, float cx, float cy,
        float cw, float ch) const {
        const TextMetrics probe = fc.MeasureText(std::string_view("Ag"), textStyle_.font);
        const float effLineH = (textStyle_.lineHeight > 0.0f)
            ? textStyle_.lineHeight : probe.height;

        if (!layoutDirty_ && layout_.valid &&
            layout_.areaW == cw && layout_.areaH == ch &&
            layout_.lineHeight == effLineH) {
            layout_.areaX = cx;
            layout_.areaY = cy;
            return;
        }

        layout_.lines.clear();
        layout_.areaX = cx;
        layout_.areaY = cy;
        layout_.areaW = cw;
        layout_.areaH = ch;
        layout_.lineHeight = effLineH;
        buildLayout(fc, layout_);

        if (layout_.lines.empty())
            layout_.lines.push_back(EditLine{ 0, text_.size(), true, 0.0f, 0.0f });

        float top = 0.0f;
        layout_.maxWidth = 0.0f;
        for (EditLine& ln : layout_.lines) {
            ln.begin = std::min(ln.begin, text_.size());
            ln.end = std::min(std::max(ln.end, ln.begin), text_.size());
            ln.top = top;
            top += layout_.lineHeight;
            layout_.maxWidth = std::max(layout_.maxWidth, ln.width);
        }
        layout_.totalH = top;
        layout_.caretLine = caretLineIndex();
        layout_.valid = true;
        layoutDirty_ = false;
        if (hasFocus()) ensureCaretVisible_ = true;
    }

    void TextEditBase::applyPendingInputs(FrameCollector& fc) const {
        if (hasPress_) {
            hasPress_ = false;
            const_cast<TextEditBase*>(this)->breakTypingCoalesce();
            const std::size_t p = pointToCaret(fc, pressX_, pressY_);
            caret_ = p;
            selAnchor_ = p;
            ensureCaretVisible_ = true;
        }
        if (hasClickSelect_) {
            hasClickSelect_ = false;
            const_cast<TextEditBase*>(this)->breakTypingCoalesce();
            const std::size_t p = pointToCaret(fc, pressX_, pressY_);
            if (pendingClickCount_ >= 3) {
                if (!acceptsNewline()) {
                    selAnchor_ = 0;
                    caret_ = text_.size();
                } else {
                    // Select the whole logical line; include the trailing newline when present.
                    std::size_t lineStart = 0;
                    if (p > 0) {
                        const std::size_t nl = text_.rfind('\n', p - 1);
                        lineStart = (nl == std::string::npos) ? 0 : nl + 1;
                    }
                    std::size_t lineEnd = text_.find('\n', p);
                    if (lineEnd != std::string::npos) ++lineEnd;
                    else lineEnd = text_.size();
                    if (lineEnd < lineStart) lineEnd = lineStart;
                    selAnchor_ = lineStart;
                    caret_ = lineEnd;
                }
                dragByWord_ = false;
            } else {
                const auto range = wordRangeAt(text_, p);
                wordAnchorLo_ = range.first;
                wordAnchorHi_ = range.second;
                selAnchor_ = wordAnchorLo_;
                caret_ = wordAnchorHi_;
                dragByWord_ = true;
            }
            const_cast<TextEditBase*>(this)->resetBlink();
            ensureCaretVisible_ = true;
            RequestWindowRedraw();
        }
        if (hasDrag_) {
            hasDrag_ = false;
            const_cast<TextEditBase*>(this)->breakTypingCoalesce();
            if (dragByWord_) {
                const std::size_t dp = pointToCaret(fc, dragX_, dragY_);
                const auto range = wordRangeAt(text_, dp);
                if (dp <= wordAnchorLo_) {
                    selAnchor_ = wordAnchorHi_;
                    caret_ = range.first;
                } else if (dp >= wordAnchorHi_) {
                    selAnchor_ = wordAnchorLo_;
                    caret_ = range.second;
                } else {
                    selAnchor_ = wordAnchorLo_;
                    caret_ = wordAnchorHi_;
                }
            } else {
                caret_ = pointToCaret(fc, dragX_, dragY_);
            }
            ensureCaretVisible_ = true;
            RequestWindowRedraw();
        }
        applyPendingVertical(fc);
    }

    void TextEditBase::applyPendingVertical(FrameCollector& fc) const {
        if (pendingVertDelta_ == 0) return;
        const int  delta = pendingVertDelta_;
        const bool select = pendingVertSelect_;
        pendingVertDelta_ = 0;

        const auto& L = layout_.lines;
        if (L.empty()) return;

        float offX = 0.0f, offY = 0.0f;
        blockOffsets(offX, offY);
        (void)offX;

        const int cur = static_cast<int>(caretLineIndex());
        const int last = static_cast<int>(L.size()) - 1;
        int target = cur + delta;
        if (target < 0) target = 0;
        if (target > last) target = last;

        if (target == cur) {
            const EditLine& ln = L[static_cast<std::size_t>(cur)];
            caret_ = (delta < 0) ? ln.begin : ln.end;
        } else {
            const EditLine& ln = L[static_cast<std::size_t>(target)];
            const float lineStartX = layout_.areaX
                + drawutil::LineAlignX(textStyle_.hAlign, layout_.areaW, ln.width) - scrollX_;
            caret_ = byteAtXInLine(fc, ln, vertGoalX_ - lineStartX);
        }
        if (!select) selAnchor_ = caret_;
        const_cast<TextEditBase*>(this)->breakTypingCoalesce();
        ensureCaretVisible_ = true;
    }

    void TextEditBase::clampScroll(FrameCollector& fc) const {
        float offX = 0.0f, offY = 0.0f;
        blockOffsets(offX, offY);
        const float cw = layout_.areaW;
        const float ch = layout_.areaH;

        const float maxY = std::max(0.0f, layout_.totalH + offY - ch);
        const float maxX = std::max(0.0f, layout_.maxWidth + offX - cw);

        if (ensureCaretVisible_) {
            ensureCaretVisible_ = false;
            const std::size_t cl = caretLineIndex();
            const EditLine& ln = layout_.lines[cl];
            const float caretX = linePrefixWidth(fc, ln, caret_);

            if (offY + ln.top - scrollY_ < 0.0f) scrollY_ = offY + ln.top;
            if (offY + ln.top + layout_.lineHeight - scrollY_ > ch)
                scrollY_ = offY + ln.top + layout_.lineHeight - ch;

            if (offX + caretX - scrollX_ < 0.0f) scrollX_ = offX + caretX;
            if (offX + caretX - scrollX_ > cw) scrollX_ = offX + caretX - cw;
        }
        scrollY_ = std::min(std::max(scrollY_, 0.0f), maxY);
        scrollX_ = std::min(std::max(scrollX_, 0.0f), maxX);
    }

    void TextEditBase::paintMatchHighlights(FrameCollector& fc,
        float offX, float offY) const {
        (void)offX;
        if (matchHighlights_.empty() || text_.empty()) return;
        if (layout_.lines.empty() || layout_.lineHeight <= 0.0f) return;

        const Theme& th = fc.GetTheme();
        const Color4f allColor = th.primary.withAlpha(0.12f);
        const Color4f curColor = th.primary.withAlpha(0.32f);
        const float lh = layout_.lineHeight;
        const float baseY = layout_.areaY + offY - scrollY_;
        const float viewTop = layout_.areaY;
        const float viewBottom = layout_.areaY + layout_.areaH;

        for (std::size_t mi = 0; mi < matchHighlights_.size(); ++mi) {
            const MatchRange& m = matchHighlights_[mi];
            if (m.end <= m.begin) continue;
            const bool current = (static_cast<int>(mi) == matchCurrent_);
            for (const EditLine& ln : layout_.lines) {
                if (ln.end <= m.begin) continue;
                if (ln.begin >= m.end) break;
                const float ly = baseY + ln.top;
                if (ly + lh < viewTop || ly > viewBottom) continue;
                const std::size_t a = std::max(m.begin, ln.begin);
                const std::size_t b = std::min(m.end, ln.end);
                if (b <= a) continue;
                const float baseX = layout_.areaX
                    + drawutil::LineAlignX(textStyle_.hAlign, layout_.areaW, ln.width) - scrollX_;
                const float x0 = baseX + linePrefixWidth(fc, ln, a);
                const float x1 = baseX + linePrefixWidth(fc, ln, b);
                if (x1 <= x0) continue;
                fc.AddRect(x0, ly, x1 - x0, lh, current ? curColor : allColor);
                if (current && a == m.begin) {
                    const float barW = std::min(2.0f, x1 - x0);
                    fc.AddRect(x0, ly, barW, lh, th.primary);
                }
            }
        }
    }

    void TextEditBase::paintSelection(FrameCollector& fc,
        float offX, float offY) const {
        (void)offX;
        if (!hasFocus()) return;
        if (!hasSelection() || text_.empty()) return;

        const std::size_t lo = std::min(selAnchor_, caret_);
        const std::size_t hi = std::max(selAnchor_, caret_);
        // The current find match is already painted by paintMatchHighlights; avoid double-blending.
        if (!matchHighlights_.empty() && matchCurrent_ >= 0 &&
            static_cast<std::size_t>(matchCurrent_) < matchHighlights_.size()) {
            const MatchRange& cm = matchHighlights_[static_cast<std::size_t>(matchCurrent_)];
            if (lo == cm.begin && hi == cm.end) return;
        }
        const float lh = layout_.lineHeight;
        const float baseY = layout_.areaY + offY - scrollY_;
        const Color4f hl(0.15f, 0.45f, 0.95f, 0.24f);

        for (const EditLine& ln : layout_.lines) {
            const float ly = baseY + ln.top;
            if (ly + lh < layout_.areaY || ly > layout_.areaY + layout_.areaH) continue;

            const std::size_t a = std::max(lo, ln.begin);
            const std::size_t b = std::min(hi, ln.end);
            if (b < a) continue;
            const float baseX = layout_.areaX
                + drawutil::LineAlignX(textStyle_.hAlign, layout_.areaW, ln.width) - scrollX_;
            float sx = baseX + linePrefixWidth(fc, ln, a);
            float sw = linePrefixWidth(fc, ln, b) - linePrefixWidth(fc, ln, a);
            if (sw <= 0.0f) {
                if (!(lo <= ln.begin && hi >= ln.end)) continue;
                sw = lh * 0.4f;
            }
            fc.AddRect(sx, ly, sw, lh, hl);
        }
    }

    void TextEditBase::paintLines(FrameCollector& fc, float offX, float offY) const {
        const FontDesc& font = textStyle_.font;
        const Theme& theme = fc.GetTheme();
        (void)offX;
        const float baseY = layout_.areaY + offY - scrollY_;

        const bool showingComposition = imeComposing_ && !imeCompText_.empty();
        if (text_.empty() && !showingComposition) {
            if (placeholder_.empty()) return;
            ColorSet pcs = resolvedTextColors(currentState());
            pcs.text = !isEnabled() ? theme.muted
                : (placeholderColorSet_ ? placeholderColor_ : theme.muted);
            const TextMetrics tm = fc.MeasureText(placeholder_, font, textStyle_.letterSpacing);
            const float px = layout_.areaX
                + drawutil::LineAlignX(textStyle_.hAlign, layout_.areaW, tm.width) - scrollX_;
            paintTextAt(fc, placeholder_, px, baseY, tm, pcs);
            return;
        }

        const ColorSet cs = resolvedTextColors(currentState());
        const float viewTop = layout_.areaY;
        const float viewBottom = layout_.areaY + layout_.areaH;
        for (const EditLine& ln : layout_.lines) {
            if (ln.end <= ln.begin) continue;
            const float ly = baseY + ln.top;
            if (ly + layout_.lineHeight < viewTop) continue;
            if (ly > viewBottom) continue;
            const std::string_view body = std::string_view(text_).substr(ln.begin, ln.end - ln.begin);
            const TextMetrics tm = fc.MeasureText(body, font, textStyle_.letterSpacing);
            const float lx = layout_.areaX
                + drawutil::LineAlignX(textStyle_.hAlign, layout_.areaW, ln.width) - scrollX_;
            paintLineToken(fc, body, lx, ly, tm, cs);
            paintLineOverlay(fc, ln, body, lx, ly, tm, cs);
        }
    }

    void TextEditBase::paintLineToken(FrameCollector& fc, std::string_view body,
        float lx, float ly, const TextMetrics& tm, const ColorSet& cs) const {
        paintTextAt(fc, body, lx, ly, tm, cs);
    }

    void TextEditBase::paintComposition(FrameCollector& fc, float offX, float offY) const {
        (void)offX; (void)offY;
        if (!imeComposing_ || imeCompText_.empty()) return;

        const std::string comp8 = Utf16ToUtf8(imeCompText_.data(), (int)imeCompText_.size());
        if (comp8.empty()) return;
        const TextMetrics cm = fc.MeasureText(comp8, textStyle_.font, textStyle_.letterSpacing);
        if (cm.width <= 0.0f) return;

        const ColorSet cs = resolvedTextColors(currentState());
        paintTextAt(fc, comp8, caretPixelX_, caretPixelY_, cm, cs);
        const float baseline = caretPixelY_ + cm.ascent;
        fc.AddRect(caretPixelX_, baseline + cm.descent * 0.25f, cm.width,
            std::max(1.0f, textStyle_.font.pixelSize * 0.08f), cs.text);
    }

    void TextEditBase::paintCaret(FrameCollector& fc, float offX, float offY) const {
        (void)offX; (void)offY;
        const auto now = std::chrono::steady_clock::now();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            now - caretAnchor_).count();

        if (Window* w = window()) {
            const long long remain = kCaretHalfPeriodMs - (ms % kCaretHalfPeriodMs);
            w->RequestFrameWake(static_cast<int>(remain));
        }

        const long long phase = ms / kCaretHalfPeriodMs;
        if (phase % 2 != 0) return;

        const Color4f cc = caretColorSet_ ? caretColor_ : fc.GetTheme().primary;
        fc.AddRect(caretPixelX_ - kCaretWidth * 0.5f, caretPixelY_, kCaretWidth,
            std::max(caretLineH_, 1.0f), cc);
    }

    void TextEditBase::paintContent(FrameCollector& fc) const {
        float cx = 0.f, cy = 0.f, cw = 0.f, ch = 0.f;
        contentRect(cx, cy, cw, ch);
        const float inset = leadingContentInset();
        if (inset > 0.0f) {
            cx += inset;
            cw = std::max(0.0f, cw - inset);
        }
        if (cw <= 0.0f || ch <= 0.0f) return;

        ensureLayout(fc, cx, cy, cw, ch);
        applyPendingInputs(fc);
        clampScroll(fc);

        float offX = 0.f, offY = 0.f;
        blockOffsets(offX, offY);

        const EditLine& caretLine = layout_.lines[caretLineIndex()];
        caretPixelX_ = layout_.areaX
            + drawutil::LineAlignX(textStyle_.hAlign, layout_.areaW, caretLine.width)
            + linePrefixWidth(fc, caretLine, caret_) - scrollX_;
        caretPixelY_ = layout_.areaY + offY + caretLine.top - scrollY_;
        caretLineH_ = layout_.lineHeight;

        // Clip to the content rect (inside padding and any leading gutter): horizontal/vertical
        // scrolling must never draw text into the padding or over the border.
        fc.PushClip(cx, cy, cw, ch);
        paintBackdrop(fc, offX, offY);
        paintMatchHighlights(fc, offX, offY);
        paintSelection(fc, offX, offY);
        paintLines(fc, offX, offY);
        paintComposition(fc, offX, offY);

        if (isEnabled() && hasFocus()) {
            updateImeCaretRect();
            if (!imeComposing_) paintCaret(fc, offX, offY);
        }
        fc.PopClip();
    }

    bool TextEditBase::OnMousePress(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (e.button != MouseButton::Left) return false;
        breakTypingCoalesce();

        // Click counting (independent of paint): double = word, triple = line.
        const unsigned long long now = nowMs();
        int count = 1;
        if (lastClickCount_ > 0 && lastClickCount_ < 3 && now - lastClickMs_ <= kDoubleClickMs
            && std::fabs(e.x - lastClickX_) <= kDoubleClickSlop
            && std::fabs(e.y - lastClickY_) <= kDoubleClickSlop) {
            count = lastClickCount_ + 1;
        }
        lastClickX_ = e.x;
        lastClickY_ = e.y;
        lastClickMs_ = now;
        lastClickCount_ = count;

        float cx = 0.f, cy = 0.f, cw = 0.f, ch = 0.f;
        contentRect(cx, cy, cw, ch);
        cx += leadingContentInset();
        pressX_ = e.x - cx + scrollX_;
        pressY_ = e.y - cy + scrollY_;
        cancelVerticalPending();

        if (count >= 2) {
            // Double/triple click: selection applies at paint time (needs the text measurer).
            hasPress_ = false;
            hasClickSelect_ = true;
            pendingClickCount_ = count;
            dragging_ = (count == 2);
            dragByWord_ = (count == 2);
            hasDrag_ = false;
            return true;
        }

        hasClickSelect_ = false;
        pendingClickCount_ = 0;
        dragByWord_ = false;
        hasPress_ = true;
        dragging_ = true;
        return true;
    }

    bool TextEditBase::OnMouseMove(MouseEvent& e) {
        if (!isEnabled() || !dragging_) return false;
        float cx = 0.f, cy = 0.f, cw = 0.f, ch = 0.f;
        contentRect(cx, cy, cw, ch);
        cx += leadingContentInset();
        dragX_ = e.x - cx + scrollX_;
        dragY_ = e.y - cy + scrollY_;
        hasDrag_ = true;
        return true;
    }

    bool TextEditBase::OnMouseRelease(MouseEvent& e) {
        (void)e;
        dragging_ = false;
        return true;
    }

    bool TextEditBase::OnMouseWheel(MouseEvent& e) {
        if (!isEnabled()) return false;
        // Single-line inputs never scroll themselves vertically; compact rows (e.g. a list row
        // holding an InputBox) must let the wheel reach the enclosing ScrollView instead of
        // silently consuming half of every notch on a few pixels of padding overflow.
        // Multi-line editors only consume the wheel while focused, so an unfocused editor
        // inside a scrolling container does not steal the scroll gesture.
        if (!hasFocus()) return false;

        const float maxY = std::max(0.0f, layout_.totalH - layout_.areaH);
        const float maxX = std::max(0.0f, layout_.maxWidth - layout_.areaW);
        const bool canScrollY = acceptsNewline() && maxY > 0.0f;
        const bool canScrollX = maxX > 0.0f && hasModifier(e.modifiers, KeyboardModifiers::Shift);
        if (!canScrollY && !canScrollX) return false;

        const float steps = static_cast<float>(e.wheelDelta) / 120.0f;

        if (canScrollY) {
            const float before = scrollY_;
            const float dy = steps * layout_.lineHeight * 2.0f;
            scrollY_ = std::min(std::max(scrollY_ - dy, 0.0f), maxY);
            if (scrollY_ == before) return false;
        } else {
            const float before = scrollX_;
            scrollX_ = std::min(std::max(scrollX_ - steps * 40.0f, 0.0f), maxX);
            if (scrollX_ == before) return false;
        }

        ensureCaretVisible_ = false;
        e.accept();
        return true;
    }

    bool TextEditBase::OnKeyPress(KeyEvent& e) {
        if (!hasFocus()) return false;
        if (!isEnabled()) return false;

        if (imeComposing_) {
            if (e.key == Key::Escape) {
                cancelComposition();
                return true;
            }
            return true;
        }

        const bool ctrl = hasModifier(e.modifiers, KeyboardModifiers::Control);
        const bool shift = hasModifier(e.modifiers, KeyboardModifiers::Shift);

        if (ctrl && !e.isRepeat) {
            switch (e.key) {
            case Key::Z:
                if (shift) Redo(); else Undo();
                return true;
            case Key::Y:
                Redo();
                return true;
            case Key::V: Paste(); return true;
            case Key::C: Copy();  return true;
            case Key::X: Cut();   return true;
            case Key::A: SelectAll(); return true;
            default: break;
            }
        }

        // Word-wise movement/deletion and document boundaries (repeat allowed while held).
        if (ctrl) {
            switch (e.key) {
            case Key::LeftArrow:
                moveWord(-1, shift);
                return true;
            case Key::RightArrow:
                moveWord(+1, shift);
                return true;
            case Key::Home:
                setCaret(0, shift);
                return true;
            case Key::End:
                setCaret(text_.size(), shift);
                return true;
            case Key::Backspace:
                if (!readOnly_) deleteWord(true);
                return true;
            case Key::Delete:
                if (!readOnly_) deleteWord(false);
                return true;
            default:
                break;
            }
        }

        switch (e.key) {
        case Key::Backspace:
            if (!readOnly_) eraseChars(true, 1);
            return true;
        case Key::Delete:
            if (!readOnly_) eraseChars(false, 1);
            return true;

        case Key::LeftArrow:
        case Key::RightArrow: {
            const auto b = Utf8Boundaries(text_);
            std::size_t pos = 0;
            while (pos < b.size() && b[pos] != caret_) ++pos;
            if (pos >= b.size()) return true;
            if (e.key == Key::LeftArrow) { if (pos > 0) setCaret(b[pos - 1], shift); }
            else { if (pos + 1 < b.size()) setCaret(b[pos + 1], shift); }
            return true;
        }
        case Key::Home:
        case Key::End: {
            if (layout_.lines.empty()) {
                setCaret(e.key == Key::Home ? 0 : text_.size(), shift);
            } else {
                const EditLine& ln = layout_.lines[caretLineIndex()];
                setCaret(e.key == Key::Home ? ln.begin : ln.end, shift);
            }
            return true;
        }
        case Key::UpArrow:
            return keyVerticalMove(-1, shift);
        case Key::DownArrow:
            return keyVerticalMove(+1, shift);

        case Key::Tab:
            if (ctrl || !acceptsTab()) return false;
            if (readOnly_) return false;
            if (shift) outdentLine(); else insertTabIndent();
            return true;

        case Key::Enter: {
            const bool newline = acceptsNewline() && !ctrl;
            if (newline) {
                if (!readOnly_) insertText("\n");
                return true;
            }
            Submit();
            return true;
        }
        default:
            return false;
        }
    }

    bool TextEditBase::OnCharInput(KeyEvent& e) {
        if (!hasFocus() || !isEnabled() || readOnly_) return false;
        if (imeComposing_) return true;
        const char32_t ch = e.character;
        if (ch < 0x20 || ch == 0x7F) return true;

        if (consumePendingImeChar(ch)) return true;

        const std::string utf8 = CodepointToUtf8(ch);
        if (utf8.empty()) return true;
        insertTextImpl(utf8, true);
        return true;
    }

    void TextEditBase::OnFocusIn() {
        breakTypingCoalesce();
        resetBlink();
        requestCaretVisible();
        // Platform IME enable/disable is driven by Window::syncPlatformIme()
        // on every focus change, using Widget::wantsIme().
    }

    void TextEditBase::OnFocusOut() {
        breakTypingCoalesce();
        cancelComposition();
    }

    void TextEditBase::cancelVerticalPending() {
        pendingVertDelta_ = 0;
        vertRun_ = false;
    }

    void TextEditBase::insertTabIndent() {
        const int n = std::max(1, tabSpaces());
        insertText(std::string(static_cast<std::size_t>(n), ' '));
    }

    void TextEditBase::outdentLine() {
        const std::size_t nl = (caret_ == 0) ? std::string::npos
            : text_.rfind('\n', caret_ - 1);
        const std::size_t lineBegin = (nl == std::string::npos) ? 0 : nl + 1;
        const std::size_t maxN = static_cast<std::size_t>(std::max(1, tabSpaces()));
        std::size_t remove = 0;
        while (remove < maxN && lineBegin + remove < caret_ &&
            text_[lineBegin + remove] == ' ')
            ++remove;
        if (remove == 0) return;
        pushUndoState(false);
        text_.erase(lineBegin, remove);
        caret_ -= remove;
        selAnchor_ = caret_;
        resetBlink();
        requestCaretVisible();
        changed();
    }

    bool TextEditBase::beginVerticalMove(int delta, bool select) {
        breakTypingCoalesce();
        if (!vertRun_) {
            vertGoalX_ = caretPixelX_;
            vertRun_ = true;
        }
        pendingVertDelta_ += delta;
        pendingVertSelect_ = select;
        return true;
    }

    void TextEditBase::cancelComposition() {
#ifdef _WIN32
        Window* win = window();
        HWND h = win ? static_cast<HWND>(win->hwnd()) : nullptr;
        if (h) {
            HIMC himc = ImmGetContext(h);
            if (himc) {
                ImmNotifyIME(himc, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
                ImmReleaseContext(h, himc);
            }
        }
#endif
        imeComposing_ = false;
        imeCompText_.clear();
        imePending_.clear();
        imePendingMs_ = 0;
        RequestWindowRedraw();
    }

    bool TextEditBase::OnImeStartComposition() {
        if (!hasFocus() || !isEnabled() || readOnly_ || !isImeEnabled()) return false;
        breakTypingCoalesce();
        imeComposing_ = true;
        imeCompText_.clear();
        if (hasSelection()) deleteSelection();
        RequestWindowRedraw();
        return true;
    }

    bool TextEditBase::OnImeComposition(uint32_t flags, uintptr_t lParam) {
        (void)lParam;
        if (!hasFocus() || !isEnabled() || readOnly_ || !isImeEnabled()) return true;
#ifdef _WIN32
        Window* win = window();
        HWND h = win ? static_cast<HWND>(win->hwnd()) : nullptr;
        HIMC himc = ImmGetContext(h);
        if (!himc) return true;

        if (flags & GCS_COMPSTR) {
            const LONG len = ImmGetCompositionStringW(himc, GCS_COMPSTR, nullptr, 0);
            if (len > 0) {
                imeCompText_.resize(static_cast<size_t>(len) / sizeof(wchar_t));
                ImmGetCompositionStringW(himc, GCS_COMPSTR, &imeCompText_[0], len);
            } else {
                imeCompText_.clear();
            }
            while (!imeCompText_.empty() && imeCompText_.back() == L'\0')
                imeCompText_.pop_back();
        }

        if (flags & GCS_RESULTSTR) {
            const LONG len = ImmGetCompositionStringW(himc, GCS_RESULTSTR, nullptr, 0);
            if (len > 0) {
                std::wstring result(static_cast<size_t>(len) / sizeof(wchar_t), L'\0');
                ImmGetCompositionStringW(himc, GCS_RESULTSTR, &result[0], len);
                while (!result.empty() && result.back() == L'\0')
                    result.pop_back();

                if (!result.empty()) {
                    const unsigned long long t = nowMs();
                    if (!(result == imeLastCommit_ && t - imeLastCommitMs_ < 50)) {
                        imeLastCommit_ = result;
                        imeLastCommitMs_ = t;
                        imePending_ = Utf16ToCodepoints(result.data(), (int)result.size());
                        imePendingMs_ = t;
                        insertText(Utf16ToUtf8(result.data(), (int)result.size()));
                    }
                    imeCompText_.clear();
                }
            }
        }

        ImmReleaseContext(h, himc);
#else
        (void)flags;
#endif
        RequestWindowRedraw();
        return true;
    }

    bool TextEditBase::OnImeEndComposition() {
        breakTypingCoalesce();
        if (!isImeEnabled()) {
            imeComposing_ = false;
            imeCompText_.clear();
            RequestWindowRedraw();
            return true;
        }
        imeComposing_ = false;
        imeCompText_.clear();
        RequestWindowRedraw();
        return true;
    }

    // Platform-neutral preedit: shares imeCompText_ with the Windows path, which
    // is the state Paint draws as the inline composition.
    bool TextEditBase::OnImeCompositionText(const std::string& text) {
        if (!hasFocus() || !isEnabled() || readOnly_ || !isImeEnabled()) return true;

        if (text.empty()) {
            // Composition cleared; ImeEnd from the platform layer resets the flag.
            imeCompText_.clear();
        } else {
            imeComposing_ = true;
            imeCompText_ = Utf8ToUtf16(text);
        }
        RequestWindowRedraw();
        return true;
    }

    bool TextEditBase::OnImeChar(wchar_t ch) {
        if (!hasFocus() || !isEnabled() || readOnly_ || !isImeEnabled()) return false;
        if (imeComposing_) return true;

        if (consumePendingImeChar(static_cast<char32_t>(ch))) return true;

        // Consecutive OnImeChar commits belong to the same IME segment: merge
        // them into one undo step (kind 4), independent of adjacent typing (kind 1).
        insertTextImpl(Utf16ToUtf8(&ch, 1), true, 4);
        return true;
    }

    bool TextEditBase::wantsIme() const {
        return Widget::wantsIme() && !readOnly_;
    }

    // Platform-neutral whole-string IME commit (X11/Wayland).
    // The preedit is cleared first, then the whole committed string is inserted
    // through the non-coalescing path: one cursor insertion, one undo snapshot,
    // so Ctrl+Z undoes the entire committed segment in a single step even when
    // typing happened right before it.
    bool TextEditBase::OnImeCommitText(const std::string& text) {
        if (!hasFocus() || !isEnabled() || readOnly_ || !isImeEnabled()) return true;

        imeComposing_ = false;
        imeCompText_.clear();
        imePending_.clear();
        imePendingMs_ = 0;
        breakTypingCoalesce();

        if (!text.empty())
            insertText(text);
        RequestWindowRedraw();
        return true;
    }

    bool TextEditBase::consumePendingImeChar(char32_t ch) {
        if (imePending_.empty()) return false;
        if (nowMs() - imePendingMs_ >= 500) {
            imePending_.clear();
            return false;
        }
        if (imePending_.front() != ch) {
            imePending_.clear();
            return false;
        }
        imePending_.erase(0, 1);
        if (imePending_.empty()) imePendingMs_ = 0;
        return true;
    }

    // ---- Undo / redo history ----

    void TextEditBase::trimUndoStack(std::vector<UndoSnapshot>& stack) {
        const std::size_t limit = static_cast<std::size_t>(std::max(1, undoLimit_));
        if (stack.size() > limit)
            stack.erase(stack.begin(), stack.begin() + static_cast<std::ptrdiff_t>(stack.size() - limit));
    }

    void TextEditBase::breakTypingCoalesce() {
        coalesceActive_ = false;
        coalesceKind_ = 0;
    }

    void TextEditBase::ClearUndoHistory() {
        if (rejectIfMovedFrom(__func__)) return;
        undoStack_.clear();
        redoStack_.clear();
        coalesceActive_ = false;
        coalesceKind_ = 0;
        coalesceTimeMs_ = 0;
    }

    void TextEditBase::SetUndoLimit(int n) {
        if (rejectIfMovedFrom(__func__)) return;
        undoLimit_ = std::max(1, n);
        trimUndoStack(undoStack_);
        trimUndoStack(redoStack_);
    }

    void TextEditBase::pushUndoState(bool coalesce, int coalesceKind) {
        const unsigned long long now = nowMs();
        if (coalesce && coalesceActive_ && coalesceKind_ == coalesceKind
            && now - coalesceTimeMs_ < 500) {
            coalesceTimeMs_ = now;
            return;
        }
        undoStack_.push_back(UndoSnapshot{ text_, caret_, selAnchor_ });
        trimUndoStack(undoStack_);
        redoStack_.clear();
        coalesceActive_ = coalesce;
        coalesceKind_ = coalesce ? coalesceKind : 0;
        coalesceTimeMs_ = now;
    }

    void TextEditBase::restoreUndoState(UndoSnapshot s) {
        text_ = std::move(s.text);
        const std::vector<std::size_t> b = Utf8Boundaries(text_);
        caret_ = snapToBoundary(b, std::min(s.caret, text_.size()));
        selAnchor_ = snapToBoundary(b, std::min(s.selAnchor, text_.size()));
        cancelVerticalPending();
        breakTypingCoalesce();
        resetBlink();
        if (hasFocus()) {
            requestCaretVisible();
        } else {
            scrollX_ = 0.0f;
            scrollY_ = 0.0f;
            ensureCaretVisible_ = false;
        }
        changed();
        RequestWindowRedraw();
    }

    bool TextEditBase::Undo() {
        if (readOnly_ || undoStack_.empty()) return false;
        redoStack_.push_back(UndoSnapshot{ text_, caret_, selAnchor_ });
        trimUndoStack(redoStack_);
        UndoSnapshot s = std::move(undoStack_.back());
        undoStack_.pop_back();
        restoreUndoState(std::move(s));
        return true;
    }

    bool TextEditBase::Redo() {
        if (readOnly_ || redoStack_.empty()) return false;
        undoStack_.push_back(UndoSnapshot{ text_, caret_, selAnchor_ });
        trimUndoStack(undoStack_);
        UndoSnapshot s = std::move(redoStack_.back());
        redoStack_.pop_back();
        restoreUndoState(std::move(s));
        return true;
    }

    void TextEditBase::updateImeCaretRect() const {
        Window* win = window();
        if (!win || !win->isWindowActive()) return;
        // caretPixelX/Y are in this widget's layout coordinates. Ancestor scroll
        // containers translate children only at paint/hit time, so convert the caret
        // into client coordinates before handing it to the platform IME (otherwise
        // the candidate window stays at the unscrolled position).
        float scrollX = 0.0f, scrollY = 0.0f;
        contentShift(scrollX, scrollY);
        const float clientX = caretPixelX_ - scrollX;
        const float clientTop = caretPixelY_ - scrollY;
        // Platform-neutral: all platforms receive the caret line box in client
        // pixels. X11 pushes XNSpotLocation, Wayland set_cursor_rectangle+commit,
        // Win32 converts to screen coordinates for IMM and pushes composition /
        // candidate window positions. When the host has no IME this is a silent no-op.
        win->reportImeSpot(clientX, clientTop,
            clientTop + std::max(caretLineH_, 1.0f));
    }
}
