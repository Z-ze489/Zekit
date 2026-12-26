#include "pch.h"

#include "include/ZeMarkdownUI.h"
#include "include/Zekit.h"
#include "include/ZeImageDecoder.h"
#include "include/ZeTheme.h"

#include "ZeFrameCollector.h"
#include "ZeImageStore.h"
#include "ZeFreeTypeWrapper.h"
#include "ZeIndicatorPaint.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <memory>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Kit {

// ===========================================================================
//  Internal data model
// ===========================================================================

struct MarkdownUIData {
    static constexpr unsigned FlagBold   = 1u << 0;
    static constexpr unsigned FlagItalic = 1u << 1;
    static constexpr unsigned FlagStrike = 1u << 2;
    static constexpr unsigned FlagCode   = 1u << 3;
    static constexpr unsigned FlagLink   = 1u << 4;
    static constexpr unsigned FlagImage  = 1u << 5;
    static constexpr unsigned FlagBreak  = 1u << 6;

    // 0 = not started, 1 = decoding, 2 = decoded, 3 = failed
    struct AsyncImage {
        std::string originalPath;
        std::string resolvedPath;
        std::string cacheKey;
        std::atomic<int> state{ 0 };
        int seenState = 0;
        std::mutex mtx;
        int width = 0;
        int height = 0;
        std::vector<unsigned char> rgba;
        ImageHandle handle = 0;   // UI thread only
        bool uploadTried = false;
    };

    struct InlineRun {
        std::string text;
        unsigned flags = 0;
        std::string href;
        std::string title;
        size_t sourceStart = 0;
        size_t sourceEnd = 0;
        size_t plainOffset = 0;   // offset in the owning plain string (block or cell)
    };

    struct Cell {
        std::vector<InlineRun> runs;
        std::string plain;
        size_t plainOffset = 0;   // offset of this cell's plain inside Block::plain
    };

    struct Block {
        BlockKind kind = BlockKind::Paragraph;
        int level = 0;            // heading level 1..6
        int listDepth = 0;
        bool ordered = false;
        int orderNumber = 1;
        int taskState = -1;       // -1 = not a task item, 0 = unchecked, 1 = checked
        std::string markerPrefix; // display/copy prefix of a list item ("- ", "1. ", "[x] ")
        std::string lang;
        std::string anchorId;
        std::string rawSource;
        std::string srcText;      // code/html raw content
        std::string plain;        // rendered plain text for selection
        std::vector<InlineRun> runs;
        std::vector<std::vector<Cell>> rows;
        std::vector<int> aligns;  // 0 = left, 1 = center, 2 = right
        std::string imageSrc, imageAlt, imageTitle;
        size_t sourceStart = 0, sourceEnd = 0;
        size_t flatStart = 0, flatEnd = 0;
        float hScroll = 0.0f;     // inner horizontal scroll of code/table blocks
    };

    struct TextPiece {
        std::string text;
        FontDesc font;
        Color4f color;
        unsigned flags = 0;
        std::string href;
        AsyncImage* image = nullptr;
        float x = 0.0f;
        float width = 0.0f;
        float ascent = 0.0f;
        float descent = 0.0f;
        float height = 0.0f;
        size_t flat = 0;          // global flat offset of the first byte
        float bgPadX = 0.0f;
        int taskState = -1;       // -1 = normal, 0 = unchecked task box, 1 = checked task box
    };

    struct LayoutLine {
        std::vector<TextPiece> pieces;
        float x = 0.0f;           // relative to block left
        float top = 0.0f;         // relative to block top (or cell top)
        float width = 0.0f;
        float ascent = 0.0f;
        float height = 0.0f;
        size_t flatStart = 0;     // global flat offset at line start
    };

    struct TableCellLayout {
        int row = 0;
        int col = 0;
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f; // relative to table (block) left/top
        std::vector<LayoutLine> lines;
    };

    struct EffectiveBlock {
        Color4f background{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f textColor{ 0.0f, 0.0f, 0.0f, 1.0f };
        Color4f borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f accentColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f markerColor{ 0.0f, 0.0f, 0.0f, 1.0f };
        Color4f headerTextColor{ 0.0f, 0.0f, 0.0f, 1.0f };
        Color4f headerBgColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        FontDesc baseFont;
        float padding = 0.0f;
        float radius = 4.0f;
        float spacingBefore = -1.0f;
        float spacingAfter = -1.0f;
        float tablePadX = 10.0f;
        float tablePadY = 6.0f;
        float lineHeightMul = 1.55f;
    };

    struct BlockLayout {
        BlockKind kind = BlockKind::Paragraph;
        int level = 0;
        bool ordered = false;
        int listDepth = 0;
        int taskState = -1;
        std::string lang;
        std::string anchorId;
        float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
        float spacingAfter = 10.0f;

        Color4f background{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f textColor{ 0.0f, 0.0f, 0.0f, 1.0f };
        Color4f borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f accentColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f markerColor{ 0.0f, 0.0f, 0.0f, 1.0f };
        Color4f headerTextColor{ 0.0f, 0.0f, 0.0f, 1.0f };
        Color4f headerBgColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        FontDesc baseFont;
        float padding = 0.0f;
        float radius = 4.0f;

        std::vector<LayoutLine> lines;

        // Code block
        float hScroll = 0.0f;
        float maxHScroll = 0.0f;
        float contentWidth = 0.0f;
        float codeLineHeight = 0.0f;
        float codeLabelHeight = 0.0f;

        // Table
        std::vector<float> colX, colW;
        std::vector<float> rowY, rowH;
        std::vector<TableCellLayout> cells;
        float tableWidth = 0.0f, tableHeight = 0.0f;

        // Image block
        AsyncImage* image = nullptr;
        std::string imageAlt;
        float imageX = 0.0f, imageY = 0.0f, imageW = 0.0f, imageH = 0.0f;
        int imageState = 0; // 0 pending, 2 loaded, 3 failed

        size_t flatStart = 0, flatEnd = 0;
        int blockIndex = 0;
    };

    // ---- MarkdownUI text atlas ----
    // Whole styled text runs are rasterized into shared RGBA coverage pages and
    // drawn as one quad per run (grayscale coverage path), so a viewport of text
    // turns into a handful of vertices/batches instead of one draw call per glyph.
    struct AtlasFaceSet {
        std::vector<std::unique_ptr<ftw::FontFace>> faces;
    };
    struct AtlasRun {
        int page = -1;
        int x = 0, y = 0, w = 0, h = 0;
        int offX = 0, offY = 0;
        int lastFrame = -1;
        bool empty = false;
    };
    struct AtlasPage {
        ImageHandle handle = 0;
        int w = 0, h = 0;
        int cx = 0, cy = 0, rowH = 0;
        int lastFrame = -1;
        std::vector<std::string> keys;
        std::vector<unsigned char> pixels;
        int dirtyX0 = 0, dirtyY0 = 0, dirtyX1 = 0, dirtyY1 = 0;
        bool dirty = false;
    };
    struct TextAtlas {
        std::unordered_map<unsigned, std::unique_ptr<AtlasFaceSet>> sets;
        std::unordered_map<std::string, AtlasRun> runs;
        std::vector<AtlasPage> pages;
        ImageStore* store = nullptr;
        float scale = 1.0f;
        uint32_t fontEpoch = 0;   // ftw::DefaultFontEpoch() faces were built with
        int frame = 0;
        bool disabled = false;
    };
    TextAtlas atlas;
    float textScale = 1.0f;

    // ---- Content ----
    std::string source;
    uint64_t sourceHash = 0;
    bool parsed = false;
    int parseCount = 0;
    int layoutCount = 0;
    MarkdownUI::DocumentStats stats;
    std::vector<Block> blocks;

    // ---- Style ----
    MarkdownUIStyle style;
    bool styleOverridden = false;
    std::map<BlockKind, BlockStyle> blockOverrides;
    int styleRev = 0;

    // ---- Layout cache ----
    bool layoutValid = false;
    int layoutStyleRev = -1;
    int layoutContentRev = -1;
    int contentRev = 0;
    float layoutWidth = -1.0f;
    const Window* layoutWindow = nullptr;
    uint64_t layoutImageSig = 0;
    std::vector<BlockLayout> layouts;
    std::string flatText;
    float contentHeight = 0.0f;
    float contentWidth = 0.0f;
    float contentLeftX = 0.0f;
    float contentColumnW = 0.0f;
    std::map<std::string, size_t> anchors; // anchor id -> block index

    // ---- Selection / copy ----
    size_t selAnchor = 0;
    size_t selCaret = 0;
    bool selectable = true;
    CopyMode copyMode = CopyMode::PlainText;
    bool dragging = false;
    bool pressConsumed = false;
    int clickCount = 0;
    double lastClickTime = 0.0;
    float lastClickX = 0.0f, lastClickY = 0.0f;

    // ---- Hover / link ----
    int hoverBlock = -1;
    std::string hoverHref;

    // ---- Callbacks ----
    std::function<void(std::string)> onLinkClick;
    std::function<void(const std::string&)> onCopied;
    std::function<void()> onScrollTop;
    std::function<void()> onScrollBottom;
    bool wasAtTop = true;
    bool wasAtBottom = false;

    // ---- Async images ----
    std::map<std::string, std::shared_ptr<AsyncImage>> imageJobs;
    std::vector<std::shared_ptr<AsyncImage>> jobOrder;
    std::string basePath;

    // ---- Inner horizontal scrollbar drag ----
    int hDragBlock = -1;
    bool hDragThumb = false;
    float hDragGrab = 0.0f;
};

// ===========================================================================
//  Small text/UTF-8 helpers
// ===========================================================================

namespace {

    inline unsigned DecodeUtf8(std::string_view s, size_t i, size_t& len) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80u) { len = 1; return c; }
        if ((c & 0xE0u) == 0xC0u && i + 1 < s.size()) {
            len = 2;
            return ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
        }
        if ((c & 0xF0u) == 0xE0u && i + 2 < s.size()) {
            len = 3;
            return ((c & 0x0Fu) << 12)
                 | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6)
                 | (static_cast<unsigned char>(s[i + 2]) & 0x3Fu);
        }
        if ((c & 0xF8u) == 0xF0u && i + 3 < s.size()) {
            len = 4;
            return ((c & 0x07u) << 18)
                 | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 12)
                 | ((static_cast<unsigned char>(s[i + 2]) & 0x3Fu) << 6)
                 | (static_cast<unsigned char>(s[i + 3]) & 0x3Fu);
        }
        len = 1;
        return c;
    }

    inline void AppendUtf8(std::string& out, unsigned cp) {
        if (cp < 0x80u) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800u) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp < 0x10000u) {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else {
            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }

    inline bool IsSpaceCp(unsigned cp) {
        return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r'
            || cp == 0x000Bu || cp == 0x000Cu || cp == 0x3000u;
    }

    inline bool IsWideCp(unsigned cp) {
        return (cp >= 0x1100u && cp <= 0x115Fu)
            || (cp >= 0x2E80u && cp <= 0x303Eu)
            || (cp >= 0x3041u && cp <= 0x33FFu)
            || (cp >= 0x3400u && cp <= 0x4DBFu)
            || (cp >= 0x4E00u && cp <= 0x9FFFu)
            || (cp >= 0xA000u && cp <= 0xA4CFu)
            || (cp >= 0xAC00u && cp <= 0xD7A3u)
            || (cp >= 0xF900u && cp <= 0xFAFFu)
            || (cp >= 0xFF00u && cp <= 0xFF60u)
            || (cp >= 0x20000u && cp <= 0x3FFFBu);
    }

    inline bool IsAsciiAlnum(unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    }

    inline bool IsWordCp(unsigned cp) {
        if (cp < 128u) {
            const unsigned char c = static_cast<unsigned char>(cp);
            return IsAsciiAlnum(c) || c == '_';
        }
        return !IsSpaceCp(cp);
    }

    inline std::string TrimCopy(std::string_view s) {
        size_t b = 0, e = s.size();
        while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
        while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
        return std::string(s.substr(b, e - b));
    }

    inline std::string TrimLeftCopy(std::string_view s) {
        size_t b = 0;
        while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r')) ++b;
        return std::string(s.substr(b));
    }

    inline std::string TrimRightCopy(std::string_view s) {
        size_t e = s.size();
        while (e > 0 && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r')) --e;
        return std::string(s.substr(0, e));
    }

    inline bool StartsWith(std::string_view s, std::string_view p) {
        return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
    }

    inline int IndentWidth(std::string_view s) {
        int w = 0;
        for (char c : s) {
            if (c == ' ') ++w;
            else if (c == '\t') w += 4;
            else break;
        }
        return w;
    }

    inline bool IsBlankLine(std::string_view s) {
        for (char c : s) if (c != ' ' && c != '\t' && c != '\r') return false;
        return true;
    }

    inline uint64_t Fnv1a(const std::string& s) {
        uint64_t h = 1469598103934665603ull;
        for (unsigned char c : s) {
            h ^= static_cast<uint64_t>(c);
            h *= 1099511628211ull;
        }
        return h;
    }

    inline TextMetrics FallbackMeasure(std::string_view s, const FontDesc& f) {
        const float px = static_cast<float>(f.pixelSize ? f.pixelSize : 14u);
        float w = 0.0f;
        size_t i = 0;
        while (i < s.size()) {
            size_t len = 1;
            const unsigned cp = DecodeUtf8(s, i, len);
            w += IsWideCp(cp) ? px : px * 0.56f;
            i += len;
        }
        TextMetrics tm;
        tm.width = w;
        tm.height = px * 1.25f;
        tm.ascent = px;
        tm.descent = px * 0.25f;
        return tm;
    }

    struct MeasureCtx {
        const Window* win = nullptr;
        const FrameCollector* fc = nullptr;

        TextMetrics operator()(std::string_view s, const FontDesc& f) const {
            if (s.empty()) return TextMetrics{};
            if (fc) return const_cast<FrameCollector*>(fc)->MeasureText(s, f);
            if (win) {
                TextMetrics tm = win->MeasureText(s, f);
                if (tm.height > 0.0f) return tm;
            }
            return FallbackMeasure(s, f);
        }
    };

    inline float PrefixWidth(const MeasureCtx& mc, std::string_view text, size_t n, const FontDesc& font) {
        if (text.empty() || n == 0) return 0.0f;
        if (n >= text.size()) return mc(text, font).width;
        return mc(text.substr(0, n), font).width;
    }

    template <class Measure>
    size_t BoundaryAtX(const Measure& measure, std::string_view text, const FontDesc& font, float x) {
        if (text.empty() || x <= 0.0f) return 0;
        if (x >= measure(text, font).width) return text.size();

        std::vector<size_t> bounds;
        bounds.reserve(text.size() + 1);
        size_t i = 0;
        while (i < text.size()) {
            bounds.push_back(i);
            size_t len = 1;
            DecodeUtf8(text, i, len);
            i += len;
        }
        bounds.push_back(text.size());

        size_t lo = 0, hi = bounds.size() - 1;
        while (lo < hi) {
            const size_t mid = lo + (hi - lo + 1) / 2;
            const float w = (bounds[mid] >= text.size())
                ? measure(text, font).width
                : measure(text.substr(0, bounds[mid]), font).width;
            if (w <= x) lo = mid;
            else hi = mid - 1;
        }
        if (lo + 1 < bounds.size()) {
            const float wLo = (bounds[lo] >= text.size())
                ? measure(text, font).width
                : measure(text.substr(0, bounds[lo]), font).width;
            const float wHi = (bounds[lo + 1] >= text.size())
                ? measure(text, font).width
                : measure(text.substr(0, bounds[lo + 1]), font).width;
            if ((wHi - x) < (x - wLo)) return bounds[lo + 1];
        }
        return bounds[lo];
    }

    inline size_t PrevCharPos(const std::string& s, size_t pos) {
        if (pos == 0 || s.empty()) return 0;
        if (pos > s.size()) pos = s.size();
        size_t i = pos - 1;
        while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0u) == 0x80u) --i;
        return i;
    }

    inline size_t NextCharPos(const std::string& s, size_t pos) {
        if (pos >= s.size()) return s.size();
        size_t len = 1;
        DecodeUtf8(s, pos, len);
        return std::min(pos + len, s.size());
    }

    inline FontDesc BodyFont(const MarkdownUIStyle& st) {
        FontDesc f = st.bodyFont;
        f.pixelSize = static_cast<unsigned>(std::max(1.0f, std::round(st.bodyFontSize)));
        if (f.weight == 0) f.weight = FontWeight::Normal;
        return f;
    }

    inline FontDesc MonoFont(const MarkdownUIStyle& st, float px) {
        FontDesc f = st.codeFont;
        if (f.file.empty()) f.file = st.bodyFont.file;
        f.pixelSize = static_cast<unsigned>(std::max(1.0f, std::round(px)));
        f.weight = FontWeight::Normal;
        f.italic = false;
        return f;
    }

    inline float HeadingFactor(int level, float scale) {
        static const float kBase[6] = { 1.8f, 1.5f, 1.28f, 1.14f, 1.05f, 1.0f };
        const int idx = std::clamp(level - 1, 0, 5);
        const float k = (scale > 0.1f) ? (scale / 1.25f) : 1.0f;
        return kBase[idx] * k;
    }

    inline float Clampf(float v, float lo, float hi) {
        return v < lo ? lo : (v > hi ? hi : v);
    }

} // namespace

// ===========================================================================
//  Image job helpers
// ===========================================================================

namespace {

    std::string ResolveImagePath(const std::string& src, const std::string& basePath) {
        std::string p = TrimCopy(src);
        if (p.empty()) return std::string();
        if (StartsWith(p, "file://")) p = p.substr(7);
        if (StartsWith(p, "http://") || StartsWith(p, "https://") || StartsWith(p, "data:"))
            return std::string(); // not fetched from the network / decoded inline
        if (!p.empty() && p[0] != '/' && !basePath.empty()) {
            std::string b = basePath;
            if (!b.empty() && b.back() != '/') b.push_back('/');
            return b + p;
        }
        return p;
    }

    std::shared_ptr<MarkdownUIData::AsyncImage> EnsureImageJob(
        MarkdownUIData& d, const std::string& src) {
        if (src.empty()) return nullptr;
        auto it = d.imageJobs.find(src);
        if (it != d.imageJobs.end()) return it->second;
        auto job = std::make_shared<MarkdownUIData::AsyncImage>();
        job->originalPath = src;
        job->resolvedPath = ResolveImagePath(src, d.basePath);
        if (job->resolvedPath.empty()) job->state.store(3, std::memory_order_release);
        d.imageJobs[src] = job;
        d.jobOrder.push_back(job);
        return job;
    }

    MarkdownUIData::AsyncImage* FindImageJob(MarkdownUIData& d, const std::string& src) {
        auto it = d.imageJobs.find(src);
        return it == d.imageJobs.end() ? nullptr : it->second.get();
    }

    uint64_t ImageSignature(const MarkdownUIData& d) {
        if (d.jobOrder.empty()) return 0;
        uint64_t h = 1469598103934665603ull;
        auto mix = [&](uint64_t v) {
            h ^= v;
            h *= 1099511628211ull;
        };
        for (const auto& j : d.jobOrder) {
            mix(Fnv1a(j->originalPath));
            int st = j->state.load(std::memory_order_acquire);
            if (st < 2) st = 0;
            mix(static_cast<uint64_t>(st));
            if (st >= 2) {
                std::lock_guard<std::mutex> lk(j->mtx);
                mix(static_cast<uint64_t>(j->width));
                mix(static_cast<uint64_t>(j->height));
            }
        }
        return h;
    }

    void StartDecodeJob(const std::shared_ptr<MarkdownUIData::AsyncImage>& job) {
        int expected = 0;
        if (!job->state.compare_exchange_strong(expected, 1, std::memory_order_acq_rel))
            return;
        if (job->resolvedPath.empty()) {
            job->state.store(3, std::memory_order_release);
            return;
        }
        std::shared_ptr<MarkdownUIData::AsyncImage> j = job;
        std::thread([j]() {
            Bitmap bmp;
            ImageDecodeOptions opts;
            opts.want = PixelFormat::RGBA8888;
            std::string err;
            bool ok = ImageDecoder::DecodeFile(j->resolvedPath, opts, bmp, &err);
            if (ok && !bmp.empty()) {
                if (bmp.format != PixelFormat::RGBA8888)
                    bmp.ConvertTo(PixelFormat::RGBA8888);
                const uint32_t w = bmp.width;
                const uint32_t h = bmp.height;
                if (w == 0 || h == 0) {
                    j->state.store(3, std::memory_order_release);
                    return;
                }
                std::vector<unsigned char> tight(static_cast<size_t>(w) * h * 4u);
                for (uint32_t y = 0; y < h; ++y) {
                    std::memcpy(tight.data() + static_cast<size_t>(y) * w * 4u,
                                bmp.data() + static_cast<size_t>(y) * bmp.stride,
                                static_cast<size_t>(w) * 4u);
                }
                {
                    std::lock_guard<std::mutex> lk(j->mtx);
                    j->width = static_cast<int>(w);
                    j->height = static_cast<int>(h);
                    j->rgba = std::move(tight);
                }
                j->state.store(2, std::memory_order_release);
            } else {
                j->state.store(3, std::memory_order_release);
            }
        }).detach();
    }

} // namespace

// ===========================================================================
//  Inline parser
// ===========================================================================

namespace {

    struct RefDef {
        std::string dest;
        std::string title;
    };

    void SplitTableRow(const std::string& line, std::vector<std::string>& out) {
        out.clear();
        std::string cur;
        bool esc = false;
        std::vector<std::string> raw;
        for (size_t i = 0; i < line.size(); ++i) {
            const char c = line[i];
            if (esc) { cur.push_back(c); esc = false; continue; }
            if (c == '\\') { cur.push_back(c); esc = true; continue; }
            if (c == '|') { raw.push_back(cur); cur.clear(); continue; }
            cur.push_back(c);
        }
        raw.push_back(cur);
        size_t b = 0, e = raw.size();
        // Strip one leading/trailing empty cell produced by outer pipes.
        if (b < e && TrimCopy(raw[b]).empty() && line.find('|') != std::string::npos) ++b;
        if (e > b && TrimCopy(raw[e - 1]).empty() && line.find('|') != std::string::npos) --e;
        for (size_t i = b; i < e; ++i) {
            std::string cell = TrimCopy(raw[i]);
            // Unescape \| inside cells.
            std::string un;
            for (size_t k = 0; k < cell.size(); ++k) {
                if (cell[k] == '\\' && k + 1 < cell.size() && cell[k + 1] == '|') {
                    un.push_back('|'); ++k;
                } else un.push_back(cell[k]);
            }
            out.push_back(std::move(un));
        }
        if (out.empty()) out.push_back(std::string());
    }

    bool ParseTableDelimiter(const std::string& line, std::vector<int>& aligns) {
        if (line.find('|') == std::string::npos && line.find('-') == std::string::npos)
            return false;
        std::vector<std::string> cells;
        SplitTableRow(line, cells);
        if (cells.empty()) return false;
        aligns.clear();
        for (const std::string& raw : cells) {
            const std::string c = TrimCopy(raw);
            if (c.empty()) return false;
            size_t b = 0, e = c.size();
            bool left = false, right = false;
            if (b < e && c[b] == ':') { left = true; ++b; }
            if (e > b && c[e - 1] == ':') { right = true; --e; }
            if (b >= e) return false;
            for (size_t i = b; i < e; ++i)
                if (c[i] != '-') return false;
            aligns.push_back(left && right ? 1 : (right ? 2 : 0));
        }
        return true;
    }

    std::string LowerAscii(std::string s) {
        for (char& c : s)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return s;
    }

    std::string NormalizeRefLabel(std::string s) {
        s = TrimCopy(s);
        s = LowerAscii(s);
        std::string out;
        bool space = false;
        for (char c : s) {
            if (c == ' ' || c == '\t' || c == '\n') { space = true; continue; }
            if (space && !out.empty()) out.push_back(' ');
            space = false;
            out.push_back(c);
        }
        return out;
    }

    class InlineParser {
    public:
        InlineParser(const std::map<std::string, RefDef>& refs,
                     MarkdownUI::DocumentStats& stats)
            : refs_(refs), stats_(stats) {}

        void Parse(const std::string& text, size_t baseSrc, unsigned flags,
                   const std::string& href, std::vector<MarkdownUIData::InlineRun>& out) {
            ParseRange(text, 0, text.size(), baseSrc, flags, href, out);
        }

    private:
        void PushRun(std::vector<MarkdownUIData::InlineRun>& out, std::string text,
                     unsigned flags, const std::string& href,
                     size_t srcStart, size_t srcEnd) {
            if (text.empty() && !(flags & MarkdownUIData::FlagBreak)) return;
            if (!out.empty() && out.back().flags == flags && out.back().href == href
                && !(flags & (MarkdownUIData::FlagImage | MarkdownUIData::FlagBreak))
                && out.back().sourceEnd <= srcStart
                && srcStart - out.back().sourceEnd <= 2 && out.back().sourceEnd == srcStart) {
                out.back().text += text;
                out.back().sourceEnd = srcEnd;
                return;
            }
            MarkdownUIData::InlineRun r;
            r.text = std::move(text);
            r.flags = flags;
            r.href = href;
            r.sourceStart = srcStart;
            r.sourceEnd = srcEnd;
            out.push_back(std::move(r));
        }

        static bool IsEscapable(char c) {
            return c == '\\' || c == '`' || c == '*' || c == '_' || c == '{' || c == '}'
                || c == '[' || c == ']' || c == '(' || c == ')' || c == '#' || c == '+'
                || c == '-' || c == '.' || c == '!' || c == '~' || c == '|' || c == '>'
                || c == '<';
        }

        static bool TryParseEntity(const std::string& t, size_t pos, size_t& consumed, std::string& utf8) {
            if (pos >= t.size() || t[pos] != '&') return false;
            const size_t semi = t.find(';', pos + 1);
            if (semi == std::string::npos || semi - pos > 12) return false;
            const std::string name = t.substr(pos + 1, semi - pos - 1);
            if (name.empty()) return false;
            if (name[0] == '#') {
                unsigned cp = 0;
                if (name.size() > 2 && (name[1] == 'x' || name[1] == 'X')) {
                    for (size_t i = 2; i < name.size(); ++i) {
                        const char c = name[i];
                        if (!isxdigit(static_cast<unsigned char>(c))) return false;
                        cp = cp * 16u + static_cast<unsigned>((c >= '0' && c <= '9') ? c - '0'
                            : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : c - 'A' + 10);
                    }
                } else {
                    for (size_t i = 1; i < name.size(); ++i) {
                        if (name[i] < '0' || name[i] > '9') return false;
                        cp = cp * 10u + static_cast<unsigned>(name[i] - '0');
                    }
                }
                if (cp == 0 || cp > 0x10FFFFu) return false;
                utf8.clear();
                AppendUtf8(utf8, cp);
                consumed = semi - pos + 1;
                return true;
            }
            static const struct { const char* n; const char* v; } kNamed[] = {
                { "amp", "&" }, { "lt", "<" }, { "gt", ">" }, { "quot", "\"" },
                { "apos", "'" }, { "nbsp", "\xC2\xA0" }, { "copy", "\xC2\xA9" },
                { "mdash", "\xE2\x80\x94" }, { "ndash", "\xE2\x80\x93" },
                { "hellip", "\xE2\x80\xA6" }, { "times", "\xC3\x97" }
            };
            for (const auto& e : kNamed) {
                if (name == e.n) {
                    utf8 = e.v;
                    consumed = semi - pos + 1;
                    return true;
                }
            }
            return false;
        }

        static size_t FindClosingBracket(const std::string& t, size_t open) {
            int depth = 0;
            for (size_t i = open; i < t.size(); ++i) {
                if (t[i] == '\\' && i + 1 < t.size()) { ++i; continue; }
                if (t[i] == '[') ++depth;
                else if (t[i] == ']') {
                    --depth;
                    if (depth == 0) return i;
                }
            }
            return std::string::npos;
        }

        static size_t FindClosingParen(const std::string& t, size_t open) {
            int depth = 0;
            for (size_t i = open; i < t.size(); ++i) {
                if (t[i] == '\\' && i + 1 < t.size()) { ++i; continue; }
                if (t[i] == '(') ++depth;
                else if (t[i] == ')') {
                    --depth;
                    if (depth == 0) return i;
                }
            }
            return std::string::npos;
        }

        static void ParseDestTitle(const std::string& inside, std::string& dest, std::string& title) {
            std::string s = TrimCopy(inside);
            dest.clear();
            title.clear();
            if (s.empty()) return;
            size_t i = 0;
            if (s[0] == '<') {
                const size_t gt = s.find('>');
                if (gt != std::string::npos) {
                    dest = s.substr(1, gt - 1);
                    i = gt + 1;
                }
            } else {
                size_t start = 0;
                while (i < s.size() && s[i] != ' ' && s[i] != '\t' && s[i] != '\n') ++i;
                dest = s.substr(start, i - start);
            }
            std::string rest = TrimCopy(std::string_view(s).substr(std::min(i, s.size())));
            if (rest.size() >= 2) {
                const char q = rest.front();
                if ((q == '"' || q == '\'' || q == '(') && rest.back() == (q == '(' ? ')' : q)) {
                    title = rest.substr(1, rest.size() - 2);
                }
            }
        }

        static size_t FindDelim(const std::string& t, size_t from, const char* delim,
                                size_t dlen, bool requireNonSpaceAfter) {
            for (size_t i = from; i + dlen <= t.size(); ++i) {
                if (t[i] == '\\') { ++i; continue; }
                if (std::string_view(t).compare(i, dlen, delim, dlen) == 0) {
                    if (i == from) continue;
                    if (requireNonSpaceAfter && i + dlen < t.size() && IsSpaceCp(static_cast<unsigned char>(t[i]))) continue;
                    return i;
                }
            }
            return std::string::npos;
        }

        void ParseRange(const std::string& t, size_t begin, size_t end, size_t baseSrc,
                        unsigned flags, const std::string& href,
                        std::vector<MarkdownUIData::InlineRun>& out) {
            size_t i = begin;
            std::string pending;
            size_t pendingStart = i;
            auto flushPending = [&]() {
                if (!pending.empty()) {
                    PushRun(out, pending, flags, href, baseSrc + pendingStart, baseSrc + i);
                    pending.clear();
                }
                pendingStart = i;
            };

            while (i < end) {
                const char c = t[i];
                if (c == '\n') {
                    flushPending();
                    stats_.breaks++;
                    PushRun(out, std::string("\n"),
                            flags | MarkdownUIData::FlagBreak, href, baseSrc + i, baseSrc + i + 1);
                    ++i;
                    pendingStart = i;
                    continue;
                }
                if (c == '\\' && i + 1 < end) {
                    if (t[i + 1] == '\n') {
                        flushPending();
                        stats_.breaks++;
                        PushRun(out, std::string("\n"),
                                flags | MarkdownUIData::FlagBreak, href, baseSrc + i, baseSrc + i + 2);
                        i += 2;
                        pendingStart = i;
                        continue;
                    }
                    if (IsEscapable(t[i + 1])) {
                        if (pending.empty()) pendingStart = i;
                        pending.push_back(t[i + 1]);
                        i += 2;
                        continue;
                    }
                }
                if (c == '`') {
                    size_t n = 0;
                    while (i + n < end && t[i + n] == '`') ++n;
                    size_t close = std::string::npos;
                    size_t j = i + n;
                    while (j < end) {
                        if (t[j] == '`') {
                            size_t m = 0;
                            while (j + m < end && t[j + m] == '`') ++m;
                            if (m == n) { close = j; break; }
                            j += m;
                        } else ++j;
                    }
                    if (close != std::string::npos) {
                        flushPending();
                        std::string code = t.substr(i + n, close - (i + n));
                        for (char& ch : code) if (ch == '\n') ch = ' ';
                        if (code.size() >= 2 && code.front() == ' ' && code.back() == ' '
                            && code.find_first_not_of(' ') != std::string::npos) {
                            code = code.substr(1, code.size() - 2);
                        }
                        stats_.inlineCode++;
                        PushRun(out, std::move(code), flags | MarkdownUIData::FlagCode, href,
                                baseSrc + i, baseSrc + close + n);
                        i = close + n;
                        pendingStart = i;
                        continue;
                    }
                    if (pending.empty()) pendingStart = i;
                    pending.append(t, i, n);
                    i += n;
                    continue;
                }
                if (c == '!' && i + 1 < end && t[i + 1] == '[') {
                    size_t consumed = 0;
                    flushPending();
                    if (TryParseLinkOrImage(t, i, end, true, flags, href, consumed, out, baseSrc)) {
                        i = consumed;
                        pendingStart = i;
                        continue;
                    }
                    pendingStart = i;
                }
                if (c == '[') {
                    size_t consumed = 0;
                    flushPending();
                    if (TryParseLinkOrImage(t, i, end, false, flags, href, consumed, out, baseSrc)) {
                        i = consumed;
                        pendingStart = i;
                        continue;
                    }
                    pendingStart = i;
                }
                if (c == '<') {
                    const size_t gt = t.find('>', i + 1);
                    if (gt != std::string::npos && gt < end) {
                        const std::string inner = t.substr(i + 1, gt - i - 1);
                        if (LowerAscii(inner) == "br" || LowerAscii(inner) == "br/") {
                            flushPending();
                            stats_.breaks++;
                            PushRun(out, std::string("\n"),
                                    flags | MarkdownUIData::FlagBreak, href, baseSrc + i, baseSrc + gt + 1);
                            i = gt + 1;
                            pendingStart = i;
                            continue;
                        }
                        std::string linkTarget;
                        if (StartsWith(inner, "http://") || StartsWith(inner, "https://")
                            || StartsWith(inner, "mailto:")) {
                            linkTarget = inner;
                        } else if (inner.find('@') != std::string::npos
                                   && inner.find(' ') == std::string::npos
                                   && inner.find("://") == std::string::npos) {
                            linkTarget = "mailto:" + inner;
                        }
                        if (!linkTarget.empty()) {
                            flushPending();
                            stats_.links++;
                            PushRun(out, inner, flags | MarkdownUIData::FlagLink, linkTarget,
                                    baseSrc + i, baseSrc + gt + 1);
                            i = gt + 1;
                            pendingStart = i;
                            continue;
                        }
                    }
                }
                if (c == '&') {
                    size_t consumed = 0;
                    std::string utf8;
                    if (TryParseEntity(t, i, consumed, utf8)) {
                        if (pending.empty()) pendingStart = i;
                        pending += utf8;
                        i += consumed;
                        continue;
                    }
                }
                if (c == '*' || c == '_' || c == '~') {
                    const bool tilde = (c == '~');
                    const bool underscore = (c == '_');
                    size_t run = 0;
                    while (i + run < end && t[i + run] == c) ++run;
                    if (tilde) {
                        if (run >= 2) {
                            const size_t close = FindDelim(t, i + 2, "~~", 2, true);
                            if (close != std::string::npos && close < end) {
                                flushPending();
                                stats_.strike++;
                                ParseRange(t, i + 2, close, baseSrc, flags | MarkdownUIData::FlagStrike,
                                           href, out);
                                i = close + 2;
                                pendingStart = i;
                                continue;
                            }
                        }
                    } else {
                        // Word-internal underscores are literal.
                        const bool prevAlnum = (i > begin) && IsAsciiAlnum(static_cast<unsigned char>(t[i - 1]));
                        const bool nextAlnum = (i + 1 < end) && IsAsciiAlnum(static_cast<unsigned char>(t[i + 1]));
                        if (!underscore || !(prevAlnum && nextAlnum)) {
                            if (run >= 3) {
                                const std::string d3(3, c);
                                const size_t close = FindDelim(t, i + 3, d3.c_str(), 3, true);
                                if (close != std::string::npos && close < end) {
                                    flushPending();
                                    stats_.bold++;
                                    stats_.italic++;
                                    ParseRange(t, i + 3, close, baseSrc,
                                               flags | MarkdownUIData::FlagBold | MarkdownUIData::FlagItalic,
                                               href, out);
                                    i = close + 3;
                                    pendingStart = i;
                                    continue;
                                }
                            }
                            if (run >= 2) {
                                const std::string d2(2, c);
                                const size_t close = FindDelim(t, i + 2, d2.c_str(), 2, true);
                                if (close != std::string::npos && close < end) {
                                    flushPending();
                                    stats_.bold++;
                                    ParseRange(t, i + 2, close, baseSrc,
                                               flags | MarkdownUIData::FlagBold, href, out);
                                    i = close + 2;
                                    pendingStart = i;
                                    continue;
                                }
                            }
                            if (run >= 1) {
                                const std::string d1(1, c);
                                const size_t close = FindDelim(t, i + 1, d1.c_str(), 1, true);
                                if (close != std::string::npos && close < end) {
                                    flushPending();
                                    stats_.italic++;
                                    ParseRange(t, i + 1, close, baseSrc,
                                               flags | MarkdownUIData::FlagItalic, href, out);
                                    i = close + 1;
                                    pendingStart = i;
                                    continue;
                                }
                            }
                        }
                    }
                    // Literal marker character(s).
                    if (pending.empty()) pendingStart = i;
                    pending.append(t, i, run);
                    i += run;
                    continue;
                }
                if (pending.empty()) pendingStart = i;
                pending.push_back(c);
                ++i;
            }
            flushPending();
        }

        bool TryParseLinkOrImage(const std::string& t, size_t pos, size_t end, bool isImage,
                                 unsigned flags, const std::string& href,
                                 size_t& consumedOut,
                                 std::vector<MarkdownUIData::InlineRun>& out, size_t baseSrc) {
            const size_t open = isImage ? pos + 1 : pos;
            if (open >= end || t[open] != '[') return false;
            const size_t close = FindClosingBracket(t, open);
            if (close == std::string::npos || close >= end) return false;
            const std::string label = t.substr(open + 1, close - open - 1);
            size_t after = close + 1;
            if (after < end && t[after] == '(') {
                const size_t pclose = FindClosingParen(t, after);
                if (pclose == std::string::npos || pclose >= end) return false;
                const std::string inside = t.substr(after + 1, pclose - after - 1);
                std::string dest, title;
                ParseDestTitle(inside, dest, title);
                if (dest.empty() && label.empty()) return false;
                if (isImage) {
                    MarkdownUIData::InlineRun r;
                    r.text = label;
                    r.flags = flags | MarkdownUIData::FlagImage;
                    r.href = dest;
                    r.title = title;
                    r.sourceStart = baseSrc + pos;
                    r.sourceEnd = baseSrc + pclose + 1;
                    out.push_back(std::move(r));
                    stats_.inlineImages++;
                } else {
                    stats_.links++;
                    if (!label.empty()) {
                        InlineParser nested = *this;
                        nested.ParseRange(t, open + 1, close, baseSrc, flags | MarkdownUIData::FlagLink,
                                          dest, out);
                    } else {
                        PushRun(out, dest, flags | MarkdownUIData::FlagLink, dest,
                                baseSrc + pos, baseSrc + pclose + 1);
                    }
                }
                consumedOut = pclose + 1;
                return true;
            }
            // Reference link: [label][ref] or [label][]
            std::string refKey;
            size_t endPos = after;
            if (after < end && t[after] == '[') {
                const size_t rclose = FindClosingBracket(t, after);
                if (rclose != std::string::npos && rclose < end) {
                    const std::string ref = t.substr(after + 1, rclose - after - 1);
                    refKey = NormalizeRefLabel(ref.empty() ? label : ref);
                    endPos = rclose + 1;
                }
            }
            if (refKey.empty()) refKey = NormalizeRefLabel(label);
            auto it = refs_.find(refKey);
            if (it == refs_.end()) return false;
            if (isImage) {
                MarkdownUIData::InlineRun r;
                r.text = label;
                r.flags = flags | MarkdownUIData::FlagImage;
                r.href = it->second.dest;
                r.title = it->second.title;
                r.sourceStart = baseSrc + pos;
                r.sourceEnd = baseSrc + endPos;
                out.push_back(std::move(r));
                stats_.inlineImages++;
            } else {
                stats_.links++;
                if (!label.empty()) {
                    InlineParser nested = *this;
                    nested.ParseRange(t, open + 1, close, baseSrc, flags | MarkdownUIData::FlagLink,
                                      it->second.dest, out);
                }
            }
            consumedOut = endPos;
            return true;
        }

        const std::map<std::string, RefDef>& refs_;
        MarkdownUI::DocumentStats& stats_;
    };

} // namespace

// ===========================================================================
//  Block parser
// ===========================================================================

namespace {

    struct SrcLine {
        std::string text;
        size_t start = 0;
        size_t end = 0;
    };

    std::vector<SrcLine> SplitSourceLines(const std::string& src) {
        std::vector<SrcLine> lines;
        size_t pos = 0;
        while (pos < src.size()) {
            const size_t nl = src.find('\n', pos);
            const size_t rawEnd = (nl == std::string::npos) ? src.size() : nl;
            size_t textEnd = rawEnd;
            if (textEnd > pos && src[textEnd - 1] == '\r') --textEnd;
            SrcLine l;
            l.text = src.substr(pos, textEnd - pos);
            l.start = pos;
            l.end = textEnd;
            lines.push_back(std::move(l));
            if (nl == std::string::npos) break;
            pos = nl + 1;
        }
        if (src.empty()) lines.push_back(SrcLine{});
        return lines;
    }

    std::string StripLineIndent(const std::string& s, int n) {
        int i = 0;
        while (i < static_cast<int>(s.size()) && i < n && s[i] == ' ') ++i;
        return s.substr(static_cast<size_t>(i));
    }

    bool IsSetextUnderline(const std::string& line, int& level) {
        const std::string t = TrimCopy(line);
        if (t.empty()) return false;
        char c = t[0];
        if (c != '=' && c != '-') return false;
        for (char ch : t) if (ch != c && ch != ' ') return false;
        level = (c == '=') ? 1 : 2;
        return true;
    }

    bool IsHorizontalRule(const std::string& line) {
        const std::string t = TrimCopy(line);
        if (t.size() < 3) return false;
        char mark = 0;
        int count = 0;
        for (char c : t) {
            if (c == ' ' || c == '\t') continue;
            if (c != '-' && c != '*' && c != '_') return false;
            if (!mark) mark = c;
            if (c != mark) return false;
            ++count;
        }
        return count >= 3;
    }

    bool IsFenceStart(const std::string& line, int& indent, char& fenceChar,
                      int& fenceLen, std::string& info) {
        indent = 0;
        while (indent < static_cast<int>(line.size()) && indent < 3 && line[indent] == ' ') ++indent;
        if (indent >= static_cast<int>(line.size())) return false;
        const char c = line[indent];
        if (c != '`' && c != '~') return false;
        int n = 0;
        while (indent + n < static_cast<int>(line.size()) && line[indent + n] == c) ++n;
        if (n < 3) return false;
        fenceChar = c;
        fenceLen = n;
        info = TrimCopy(std::string_view(line).substr(indent + n));
        if (c == '`' && info.find('`') != std::string::npos) return false;
        return true;
    }

    bool IsFenceClose(const std::string& line, char fenceChar, int fenceLen) {
        int indent = 0;
        while (indent < static_cast<int>(line.size()) && indent < 3 && line[indent] == ' ') ++indent;
        int n = 0;
        while (indent + n < static_cast<int>(line.size()) && line[indent + n] == fenceChar) ++n;
        if (n < fenceLen) return false;
        for (int i = indent + n; i < static_cast<int>(line.size()); ++i) {
            if (line[i] != ' ' && line[i] != '\t') return false;
        }
        return true;
    }

    bool IsHtmlBlockStart(const std::string& line) {
        const std::string t = TrimLeftCopy(line);
        if (t.size() < 2 || t[0] != '<') return false;
        const char n = t[1];
        if (n == '!' || n == '?') return true;
        if (n == '/') return t.size() >= 3 && (std::isalpha(static_cast<unsigned char>(t[2])) != 0);
        if (std::isalpha(static_cast<unsigned char>(n)) == 0) return false;
        // Common block-level tags and comments; inline tags in paragraphs stay inline.
        std::string name;
        size_t i = 1;
        while (i < t.size() && (std::isalnum(static_cast<unsigned char>(t[i])) ||
                                t[i] == '-' || t[i] == '_')) {
            name.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(t[i]))));
            ++i;
        }
        static const char* const kBlockTags[] = {
            "address", "article", "aside", "base", "blockquote", "body", "caption",
            "center", "col", "colgroup", "dd", "details", "dialog", "dir", "div",
            "dl", "dt", "fieldset", "figcaption", "figure", "footer", "form",
            "frame", "frameset", "h1", "h2", "h3", "h4", "h5", "h6", "head",
            "header", "hr", "html", "iframe", "legend", "li", "link", "main",
            "menu", "menuitem", "nav", "noframes", "ol", "optgroup", "option",
            "p", "param", "pre", "script", "section", "source", "style", "summary",
            "table", "tbody", "td", "tfoot", "th", "thead", "title", "tr", "track", "ul"
        };
        for (const char* tag : kBlockTags) {
            if (name == tag) return true;
        }
        return false;
    }

    bool TryParseListMarker(const std::string& line, int& indent, bool& ordered,
                            int& number, std::string& rest) {
        indent = IndentWidth(line);
        size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i >= line.size()) return false;
        const char c = line[i];
        ordered = false;
        number = 1;
        size_t markerEnd = 0;
        if (c == '-' || c == '*' || c == '+') {
            markerEnd = i + 1;
        } else if (c >= '0' && c <= '9') {
            size_t j = i;
            int val = 0;
            while (j < line.size() && line[j] >= '0' && line[j] <= '9' && j - i < 9) {
                val = val * 10 + (line[j] - '0');
                ++j;
            }
            if (j >= line.size() || (line[j] != '.' && line[j] != ')')) return false;
            markerEnd = j + 1;
            ordered = true;
            number = val;
        } else {
            return false;
        }
        if (markerEnd < line.size() && line[markerEnd] != ' ' && line[markerEnd] != '\t')
            return false;
        // Horizontal rules are not list items.
        if (!ordered && IsHorizontalRule(line)) return false;
        size_t r = markerEnd;
        while (r < line.size() && (line[r] == ' ' || line[r] == '\t')) ++r;
        rest = line.substr(r);
        return true;
    }

    bool IsRefDefinition(const std::string& line, std::string& label, RefDef& def) {
        const std::string t = TrimLeftCopy(line);
        if (t.empty() || t[0] != '[') return false;
        const size_t close = t.find(']');
        if (close == std::string::npos || close + 1 >= t.size() || t[close + 1] != ':')
            return false;
        label = NormalizeRefLabel(t.substr(1, close - 1));
        if (label.empty()) return false;
        std::string rest = TrimCopy(std::string_view(t).substr(close + 2));
        if (rest.empty()) return false;
        size_t i = 0;
        if (rest[0] == '<') {
            const size_t gt = rest.find('>');
            if (gt == std::string::npos) return false;
            def.dest = rest.substr(1, gt - 1);
            i = gt + 1;
        } else {
            while (i < rest.size() && rest[i] != ' ' && rest[i] != '\t') ++i;
            def.dest = rest.substr(0, i);
        }
        std::string titlePart = TrimCopy(std::string_view(rest).substr(std::min(i, rest.size())));
        if (titlePart.size() >= 2) {
            const char q = titlePart.front();
            if ((q == '"' || q == '\'' || q == '(') && titlePart.back() == (q == '(' ? ')' : q))
                def.title = titlePart.substr(1, titlePart.size() - 2);
        }
        return !def.dest.empty();
    }

    bool TryParseStandaloneImage(const std::string& line, std::string& alt,
                                 std::string& src, std::string& title) {
        const std::string t = TrimCopy(line);
        if (t.size() < 5 || t[0] != '!' || t[1] != '[') return false;
        int depth = 0;
        size_t close = std::string::npos;
        for (size_t i = 1; i < t.size(); ++i) {
            if (t[i] == '\\' && i + 1 < t.size()) { ++i; continue; }
            if (t[i] == '[') ++depth;
            else if (t[i] == ']') {
                --depth;
                if (depth == 0) { close = i; break; }
            }
        }
        if (close == std::string::npos || close + 1 >= t.size() || t[close + 1] != '(')
            return false;
        const size_t pclose = t.rfind(')');
        if (pclose == std::string::npos || pclose <= close + 1) return false;
        for (size_t i = pclose + 1; i < t.size(); ++i)
            if (t[i] != ' ' && t[i] != '\t') return false;
        alt = t.substr(2, close - 2);
        const std::string inside = t.substr(close + 2, pclose - close - 2);
        // Reuse the same destination/title rules.
        std::string s = TrimCopy(inside);
        src.clear();
        title.clear();
        if (s.empty()) return false;
        size_t i = 0;
        if (s[0] == '<') {
            const size_t gt = s.find('>');
            if (gt == std::string::npos) return false;
            src = s.substr(1, gt - 1);
            i = gt + 1;
        } else {
            while (i < s.size() && s[i] != ' ' && s[i] != '\t') ++i;
            src = s.substr(0, i);
        }
        const std::string rest = TrimCopy(std::string_view(s).substr(std::min(i, s.size())));
        if (rest.size() >= 2) {
            const char q = rest.front();
            if ((q == '"' || q == '\'' || q == '(') && rest.back() == (q == '(' ? ')' : q))
                title = rest.substr(1, rest.size() - 2);
        }
        return !src.empty();
    }

    void BuildPlainForRuns(std::vector<MarkdownUIData::InlineRun>& runs,
                           std::string& plainOut, bool withListPrefix,
                           const std::string& prefix) {
        std::string content;
        for (auto& r : runs) {
            r.plainOffset = content.size();
            content += r.text;
        }
        if (withListPrefix) {
            plainOut = prefix + content;
            const size_t shift = prefix.size();
            for (auto& r : runs) r.plainOffset += shift;
        } else {
            plainOut = std::move(content);
        }
    }

    void BuildPlainForBlock(MarkdownUIData::Block& b) {
        if (b.kind == BlockKind::Table) {
            b.plain.clear();
            for (size_t r = 0; r < b.rows.size(); ++r) {
                for (size_t c = 0; c < b.rows[r].size(); ++c) {
                    auto& cell = b.rows[r][c];
                    cell.plainOffset = b.plain.size();
                    b.plain += cell.plain;
                    if (c + 1 < b.rows[r].size()) b.plain += " | ";
                }
                if (r + 1 < b.rows.size()) b.plain.push_back('\n');
            }
        } else if (b.kind == BlockKind::Code || b.kind == BlockKind::Html) {
            b.plain = b.srcText;
        } else if (b.kind == BlockKind::Image) {
            b.plain = b.imageAlt;
        } else if (b.kind == BlockKind::List) {
            BuildPlainForRuns(b.runs, b.plain, true, b.markerPrefix);
        } else if (b.kind == BlockKind::Quote) {
            BuildPlainForRuns(b.runs, b.plain, false, std::string());
        } else {
            BuildPlainForRuns(b.runs, b.plain, false, std::string());
        }
    }

    void RegisterInlineImages(MarkdownUIData& d,
                              const std::vector<MarkdownUIData::InlineRun>& runs) {
        for (const auto& r : runs) {
            if ((r.flags & MarkdownUIData::FlagImage) && !r.href.empty())
                EnsureImageJob(d, r.href);
        }
    }

    void ParseDocument(MarkdownUIData& d, const std::string& src) {
        d.blocks.clear();
        d.stats = MarkdownUI::DocumentStats{};
        d.anchors.clear();
        d.imageJobs.clear();
        d.jobOrder.clear();
        d.parseCount++;

        const std::vector<SrcLine> lines = SplitSourceLines(src);
        const size_t n = lines.size();

        // Pre-scan reference definitions.
        std::map<std::string, RefDef> refs;
        for (size_t i = 0; i < n; ++i) {
            if (IndentWidth(lines[i].text) >= 4) continue;
            std::string label;
            RefDef def;
            if (IsRefDefinition(lines[i].text, label, def))
                refs[label] = def;
        }

        auto makeInline = [&](const std::string& text, size_t baseSrc,
                              std::vector<MarkdownUIData::InlineRun>& out) {
            InlineParser p(refs, d.stats);
            p.Parse(text, baseSrc, 0u, std::string(), out);
        };

        std::set<std::string> usedAnchors;
        auto uniqueAnchor = [&](std::string slug) {
            if (slug.empty()) slug = "section";
            std::string candidate = slug;
            int k = 2;
            while (!usedAnchors.insert(candidate).second) {
                candidate = slug + "-" + std::to_string(k++);
            }
            return candidate;
        };

        auto slice = [&](size_t start, size_t end) -> std::string {
            if (start >= src.size() || end <= start) return std::string();
            return src.substr(start, end - start);
        };

        // A fence lookahead for skipping lines while pre-scanning references.
        size_t i = 0;
        bool inList = false;
        (void)inList;
        while (i < n) {
            const std::string& line = lines[i].text;
            if (IsBlankLine(line)) { ++i; continue; }

            int fenceIndent = 0, fenceLen = 0;
            char fenceChar = 0;
            std::string fenceInfo;
            if (IsFenceStart(line, fenceIndent, fenceChar, fenceLen, fenceInfo)) {
                const size_t startLine = i;
                const size_t startOff = lines[i].start;
                ++i;
                std::vector<std::string> content;
                size_t endOff = lines[startLine].end;
                while (i < n) {
                    if (IsFenceClose(lines[i].text, fenceChar, fenceLen)) {
                        endOff = lines[i].end;
                        ++i;
                        break;
                    }
                    content.push_back(StripLineIndent(lines[i].text, fenceIndent));
                    endOff = lines[i].end;
                    ++i;
                }
                MarkdownUIData::Block b;
                b.kind = BlockKind::Code;
                // First word of the info string is the language label.
                std::string infoTrim = TrimCopy(fenceInfo);
                size_t sp = 0;
                while (sp < infoTrim.size() && infoTrim[sp] != ' ' && infoTrim[sp] != '\t') ++sp;
                b.lang = infoTrim.substr(0, sp);
                for (size_t k = 0; k < content.size(); ++k) {
                    if (k) b.srcText.push_back('\n');
                    b.srcText += content[k];
                }
                b.rawSource = slice(startOff, endOff);
                b.sourceStart = startOff;
                b.sourceEnd = endOff;
                BuildPlainForBlock(b);
                d.stats.codeBlocks++;
                d.blocks.push_back(std::move(b));
                continue;
            }

            // ATX heading
            {
                int sp = 0;
                while (sp < static_cast<int>(line.size()) && sp < 3 && line[sp] == ' ') ++sp;
                int hashes = 0;
                while (sp + hashes < static_cast<int>(line.size()) && line[sp + hashes] == '#') ++hashes;
                if (hashes >= 1 && hashes <= 6 &&
                    (sp + hashes >= static_cast<int>(line.size()) ||
                     line[sp + hashes] == ' ' || line[sp + hashes] == '\t')) {
                    std::string content = line.substr(static_cast<size_t>(sp + hashes));
                    content = TrimLeftCopy(content);
                    // Strip optional closing hashes.
                    {
                        std::string r = TrimRightCopy(content);
                        size_t e = r.size();
                        size_t h = 0;
                        while (e > 0 && r[e - 1] == '#') { --e; ++h; }
                        if (h > 0 && (e == 0 || r[e - 1] == ' ' || r[e - 1] == '\t')) {
                            content = TrimRightCopy(std::string_view(r).substr(0, e));
                        } else {
                            content = r;
                        }
                    }
                    std::string anchor;
                    {
                        std::string trimmed = TrimRightCopy(content);
                        if (trimmed.size() >= 4 && trimmed.back() == '}') {
                            const size_t lb = trimmed.rfind("{#");
                            if (lb != std::string::npos) {
                                anchor = trimmed.substr(lb + 2, trimmed.size() - lb - 3);
                                content = TrimRightCopy(std::string_view(trimmed).substr(0, lb));
                            }
                        }
                    }
                    MarkdownUIData::Block b;
                    b.kind = BlockKind::Heading;
                    b.level = hashes;
                    makeInline(content, lines[i].start + static_cast<size_t>(sp + hashes), b.runs);
                    // Compute plain before slug.
                    std::string plain;
                    BuildPlainForRuns(b.runs, plain, false, std::string());
                    if (anchor.empty()) anchor = MarkdownUI::SlugifyHeading(plain);
                    b.anchorId = uniqueAnchor(anchor);
                    BuildPlainForRuns(b.runs, b.plain, false, std::string());
                    b.rawSource = slice(lines[i].start, lines[i].end);
                    b.sourceStart = lines[i].start;
                    b.sourceEnd = lines[i].end;
                    d.stats.headings++;
                    d.blocks.push_back(std::move(b));
                    ++i;
                    continue;
                }
            }

            // Setext heading
            if (i + 1 < n) {
                int lvl = 0;
                std::string dummyLabel;
                RefDef dummyDef;
                if (!IsBlankLine(line) && IsSetextUnderline(lines[i + 1].text, lvl)
                    && !IsHorizontalRule(line) && !IsRefDefinition(line, dummyLabel, dummyDef)) {
                    MarkdownUIData::Block b;
                    b.kind = BlockKind::Heading;
                    b.level = lvl;
                    makeInline(TrimCopy(line), lines[i].start, b.runs);
                    std::string plain;
                    BuildPlainForRuns(b.runs, plain, false, std::string());
                    b.anchorId = uniqueAnchor(MarkdownUI::SlugifyHeading(plain));
                    BuildPlainForRuns(b.runs, b.plain, false, std::string());
                    b.rawSource = slice(lines[i].start, lines[i + 1].end);
                    b.sourceStart = lines[i].start;
                    b.sourceEnd = lines[i + 1].end;
                    d.stats.headings++;
                    d.blocks.push_back(std::move(b));
                    i += 2;
                    continue;
                }
            }

            // Reference definition line
            {
                std::string label;
                RefDef def;
                if (IndentWidth(line) < 4 && IsRefDefinition(line, label, def)) { ++i; continue; }
            }

            // Horizontal rule
            if (IsHorizontalRule(line)) {
                MarkdownUIData::Block b;
                b.kind = BlockKind::HorizontalRule;
                b.rawSource = slice(lines[i].start, lines[i].end);
                b.sourceStart = lines[i].start;
                b.sourceEnd = lines[i].end;
                d.stats.rules++;
                d.blocks.push_back(std::move(b));
                ++i;
                continue;
            }

            // Block quote
            if (TrimLeftCopy(line).rfind(">", 0) == 0 && IndentWidth(line) < 4) {
                const size_t startOff = lines[i].start;
                size_t endOff = lines[i].end;
                MarkdownUIData::Block b;
                b.kind = BlockKind::Quote;
                bool firstLine = true;
                while (i < n) {
                    const std::string& l = lines[i].text;
                    int sp = 0;
                    while (sp < static_cast<int>(l.size()) && sp < 3 && l[sp] == ' ') ++sp;
                    if (sp >= static_cast<int>(l.size()) || l[sp] != '>') break;
                    std::string inner = l.substr(static_cast<size_t>(sp + 1));
                    if (!inner.empty() && inner[0] == ' ') inner.erase(0, 1);
                    if (!firstLine) {
                        MarkdownUIData::InlineRun br;
                        br.text = "\n";
                        br.flags = MarkdownUIData::FlagBreak;
                        b.runs.push_back(br);
                    }
                    firstLine = false;
                    makeInline(inner, lines[i].start + static_cast<size_t>(sp + 1), b.runs);
                    endOff = lines[i].end;
                    ++i;
                }
                BuildPlainForBlock(b);
                b.rawSource = slice(startOff, endOff);
                b.sourceStart = startOff;
                b.sourceEnd = endOff;
                d.stats.quotes++;
                d.blocks.push_back(std::move(b));
                continue;
            }

            // GFM table
            if (i + 1 < n && line.find('|') != std::string::npos) {
                std::vector<int> aligns;
                if (ParseTableDelimiter(lines[i + 1].text, aligns)) {
                    std::vector<std::string> header;
                    SplitTableRow(line, header);
                    if (!header.empty()) {
                        MarkdownUIData::Block b;
                        b.kind = BlockKind::Table;
                        b.aligns = aligns;
                        auto addRow = [&](const std::vector<std::string>& cells) {
                            std::vector<MarkdownUIData::Cell> row;
                            for (const std::string& cellText : cells) {
                                MarkdownUIData::Cell cell;
                                makeInline(cellText, 0, cell.runs);
                                BuildPlainForRuns(cell.runs, cell.plain, false, std::string());
                                row.push_back(std::move(cell));
                            }
                            b.rows.push_back(std::move(row));
                        };
                        addRow(header);
                        const size_t startOff = lines[i].start;
                        size_t endOff = lines[i + 1].end;
                        i += 2;
                        while (i < n && !IsBlankLine(lines[i].text)
                               && lines[i].text.find('|') != std::string::npos) {
                            std::vector<std::string> cells;
                            SplitTableRow(lines[i].text, cells);
                            addRow(cells);
                            endOff = lines[i].end;
                            ++i;
                        }
                        BuildPlainForBlock(b);
                        b.rawSource = slice(startOff, endOff);
                        b.sourceStart = startOff;
                        b.sourceEnd = endOff;
                        d.stats.tables++;
                        d.blocks.push_back(std::move(b));
                        continue;
                    }
                }
            }

            // Standalone image block
            {
                std::string alt, imgSrc, imgTitle;
                if (TryParseStandaloneImage(line, alt, imgSrc, imgTitle)) {
                    MarkdownUIData::Block b;
                    b.kind = BlockKind::Image;
                    b.imageAlt = alt;
                    b.imageSrc = imgSrc;
                    b.imageTitle = imgTitle;
                    BuildPlainForBlock(b);
                    b.rawSource = slice(lines[i].start, lines[i].end);
                    b.sourceStart = lines[i].start;
                    b.sourceEnd = lines[i].end;
                    EnsureImageJob(d, imgSrc);
                    d.stats.images++;
                    d.blocks.push_back(std::move(b));
                    ++i;
                    continue;
                }
            }

            // List (unordered / ordered / nested / GFM tasks)
            {
                int indent = 0, number = 0;
                bool ordered = false;
                std::string rest;
                if (TryParseListMarker(line, indent, ordered, number, rest)) {
                    const int baseIndent = indent;
                    const bool groupOrdered = ordered;
                    d.stats.lists++;
                    std::vector<int> indentStack;
                    indentStack.push_back(baseIndent);

                    std::vector<std::string> itemLines;
                    size_t itemSourceStart = 0;
                    size_t itemSourceEnd = 0;
                    int itemDepth = 0;
                    bool itemOrdered = false;
                    int itemNumber = 1;
                    int itemIndent = 0;
                    bool itemOpen = false;

                    auto flushItem = [&]() {
                        if (!itemOpen) return;
                        MarkdownUIData::Block b;
                        b.kind = BlockKind::List;
                        b.listDepth = itemDepth;
                        b.ordered = itemOrdered;
                        b.orderNumber = itemNumber;
                        b.sourceStart = itemSourceStart;
                        b.sourceEnd = itemSourceEnd;

                        std::string first = itemLines.empty() ? std::string() : itemLines[0];
                        int task = -1;
                        if (first.size() >= 3 && first[0] == '[' && first[2] == ']'
                            && (first[1] == ' ' || first[1] == 'x' || first[1] == 'X')
                            && (first.size() == 3 || first[3] == ' ' || first[3] == '\t')) {
                            task = (first[1] == 'x' || first[1] == 'X') ? 1 : 0;
                            size_t k = 3;
                            while (k < first.size() && (first[k] == ' ' || first[k] == '\t')) ++k;
                            first = first.substr(k);
                            if (!itemLines.empty()) itemLines[0] = first;
                            d.stats.tasks++;
                        }
                        b.taskState = task;
                        if (task >= 0) {
                            b.markerPrefix = task ? "[x] " : "[ ] ";
                        } else if (itemOrdered) {
                            b.markerPrefix = std::to_string(itemNumber) + ". ";
                        } else {
                            b.markerPrefix = "\xE2\x80\xA2 "; // bullet
                        }
                        std::string joined;
                        for (size_t k = 0; k < itemLines.size(); ++k) {
                            if (k) joined.push_back('\n');
                            joined += itemLines[k];
                        }
                        makeInline(joined, itemSourceStart, b.runs);
                        BuildPlainForBlock(b);
                        b.rawSource = slice(itemSourceStart, itemSourceEnd);
                        if (itemDepth > 0) d.stats.nestedLists++;
                        d.stats.listItems++;
                        d.blocks.push_back(std::move(b));
                        itemOpen = false;
                    };

                    while (i < n) {
                        const std::string& l = lines[i].text;
                        if (IsBlankLine(l)) {
                            size_t j = i + 1;
                            while (j < n && IsBlankLine(lines[j].text)) ++j;
                            if (j >= n) { i = j; break; }
                            int ni = 0, nn = 0;
                            bool no = false;
                            std::string nr;
                            const bool nextItem = TryParseListMarker(lines[j].text, ni, no, nn, nr);
                            if (nextItem && ni >= baseIndent) {
                                i = j;
                                continue;
                            }
                            break;
                        }
                        int li = 0, ln = 0;
                        bool lo = false;
                        std::string lr;
                        if (TryParseListMarker(l, li, lo, ln, lr)) {
                            // A different top-level list type starts a new list group.
                            if (li <= baseIndent && lo != groupOrdered) break;
                            flushItem();
                            // Update depth stack
                            while (indentStack.size() > 1 && li < indentStack.back())
                                indentStack.pop_back();
                            if (li > indentStack.back())
                                indentStack.push_back(li);
                            else if (li < indentStack.back()) {
                                // Find matching outer indent.
                                while (indentStack.size() > 1 && li < indentStack.back())
                                    indentStack.pop_back();
                                if (li != indentStack.back() && li > indentStack.back())
                                    indentStack.push_back(li);
                            }
                            itemDepth = static_cast<int>(indentStack.size()) - 1;
                            itemOrdered = lo;
                            itemNumber = ln;
                            itemIndent = li;
                            itemSourceStart = lines[i].start;
                            itemSourceEnd = lines[i].end;
                            itemLines.clear();
                            itemLines.push_back(lr);
                            itemOpen = true;
                            ++i;
                            continue;
                        }
                        // Continuation line of the current item.
                        const int liIndent = IndentWidth(l);
                        if (itemOpen && liIndent >= itemIndent + 2) {
                            itemLines.push_back(TrimLeftCopy(l));
                            itemSourceEnd = lines[i].end;
                            ++i;
                            continue;
                        }
                        break;
                    }
                    flushItem();
                    continue;
                }
            }

            // Indented code block
            if (IndentWidth(line) >= 4) {
                const size_t startOff = lines[i].start;
                size_t endOff = lines[i].end;
                std::vector<std::string> content;
                while (i < n) {
                    if (IsBlankLine(lines[i].text)) {
                        content.push_back(std::string());
                        endOff = lines[i].end;
                        ++i;
                        continue;
                    }
                    if (IndentWidth(lines[i].text) < 4) break;
                    std::string s = lines[i].text;
                    int cut = 0;
                    while (cut < static_cast<int>(s.size()) && cut < 4 && (s[cut] == ' ' || s[cut] == '\t')) ++cut;
                    content.push_back(s.substr(static_cast<size_t>(cut)));
                    endOff = lines[i].end;
                    ++i;
                }
                while (!content.empty() && content.back().empty()) content.pop_back();
                MarkdownUIData::Block b;
                b.kind = BlockKind::Code;
                for (size_t k = 0; k < content.size(); ++k) {
                    if (k) b.srcText.push_back('\n');
                    b.srcText += content[k];
                }
                BuildPlainForBlock(b);
                b.rawSource = slice(startOff, endOff);
                b.sourceStart = startOff;
                b.sourceEnd = endOff;
                d.stats.codeBlocks++;
                d.blocks.push_back(std::move(b));
                continue;
            }

            // HTML block
            if (IsHtmlBlockStart(line)) {
                const size_t startOff = lines[i].start;
                size_t endOff = lines[i].end;
                std::vector<std::string> content;
                while (i < n && !IsBlankLine(lines[i].text)) {
                    content.push_back(lines[i].text);
                    endOff = lines[i].end;
                    ++i;
                }
                MarkdownUIData::Block b;
                b.kind = BlockKind::Html;
                for (size_t k = 0; k < content.size(); ++k) {
                    if (k) b.srcText.push_back('\n');
                    b.srcText += content[k];
                }
                BuildPlainForBlock(b);
                b.rawSource = slice(startOff, endOff);
                b.sourceStart = startOff;
                b.sourceEnd = endOff;
                d.stats.htmlBlocks++;
                d.blocks.push_back(std::move(b));
                continue;
            }

            // Paragraph
            {
                const size_t startOff = lines[i].start;
                std::string para;
                std::vector<std::string> paraLines;
                size_t endOff = lines[i].end;
                while (i < n) {
                    const std::string& l = lines[i].text;
                    if (IsBlankLine(l)) break;
                    if (!paraLines.empty()) {
                        int fi = 0, fl = 0;
                        char fc = 0;
                        std::string finfo;
                        if (IsFenceStart(l, fi, fc, fl, finfo)) break;
                        if (IsHorizontalRule(l) && TrimCopy(l).size() >= 3) break;
                        if (TrimLeftCopy(l).rfind(">", 0) == 0 && IndentWidth(l) < 4) break;
                        std::string rl;
                        RefDef rd;
                        if (IsRefDefinition(l, rl, rd)) break;
                        if (IsHtmlBlockStart(l)) break;
                        int il = 0, inum = 0;
                        bool io = false;
                        std::string ir;
                        if (TryParseListMarker(l, il, io, inum, ir)) break;
                        int sp = 0;
                        while (sp < static_cast<int>(l.size()) && sp < 3 && l[sp] == ' ') ++sp;
                        int hashes = 0;
                        while (sp + hashes < static_cast<int>(l.size()) && l[sp + hashes] == '#') ++hashes;
                        if (hashes >= 1 && hashes <= 6 &&
                            (sp + hashes >= static_cast<int>(l.size()) || l[sp + hashes] == ' '))
                            break;
                    }
                    paraLines.push_back(l);
                    endOff = lines[i].end;
                    ++i;
                }
                for (size_t k = 0; k < paraLines.size(); ++k) {
                    if (k) para.push_back('\n');
                    para += paraLines[k];
                }
                MarkdownUIData::Block b;
                b.kind = BlockKind::Paragraph;
                makeInline(para, startOff, b.runs);
                BuildPlainForBlock(b);
                // Single image paragraph -> image block.
                bool onlyImage = false;
                std::vector<MarkdownUIData::InlineRun> nonEmpty;
                for (const auto& r : b.runs) {
                    if (r.flags & MarkdownUIData::FlagBreak) { nonEmpty.push_back(r); continue; }
                    if (TrimCopy(r.text).empty()) continue;
                    nonEmpty.push_back(r);
                }
                if (paraLines.size() == 1 && nonEmpty.size() == 1
                    && (nonEmpty[0].flags & MarkdownUIData::FlagImage)) {
                    onlyImage = true;
                    b.kind = BlockKind::Image;
                    b.imageAlt = nonEmpty[0].text;
                    b.imageSrc = nonEmpty[0].href;
                    b.imageTitle = nonEmpty[0].title;
                    b.runs.clear();
                    if (d.stats.inlineImages > 0) d.stats.inlineImages--;
                    d.stats.images++;
                    EnsureImageJob(d, b.imageSrc);
                    BuildPlainForBlock(b);
                }
                (void)onlyImage;
                b.rawSource = slice(startOff, endOff);
                b.sourceStart = startOff;
                b.sourceEnd = endOff;
                if (b.kind == BlockKind::Paragraph) d.stats.paragraphs++;
                d.blocks.push_back(std::move(b));
            }
        }

        // Register async image jobs for inline images and compute block flat offsets later.
        for (const auto& b : d.blocks) {
            RegisterInlineImages(d, b.runs);
            for (const auto& row : b.rows)
                for (const auto& cell : row)
                    RegisterInlineImages(d, cell.runs);
        }
        d.stats.blocks = d.blocks.size();
        d.parsed = true;
    }

} // namespace

// ===========================================================================
//  Layout helpers
// ===========================================================================

namespace {

    MarkdownUIData::EffectiveBlock ResolveEffectiveBlock(const MarkdownUIData& d,
                                                         const MarkdownUIData::Block& b) {
        const MarkdownUIStyle& st = d.style;
        MarkdownUIData::EffectiveBlock e;
        e.lineHeightMul = st.lineHeight;
        e.baseFont = BodyFont(st);

        auto apply = [&](BlockKind k) {
            auto it = d.blockOverrides.find(k);
            if (it == d.blockOverrides.end()) return;
            const BlockStyle& ov = it->second;
            if (ov.background.a > 0.0f) e.background = ov.background;
            if (ov.textColor.a > 0.0f) e.textColor = ov.textColor;
            if (ov.borderColor.a > 0.0f) e.borderColor = ov.borderColor;
            if (ov.accentColor.a > 0.0f) e.accentColor = ov.accentColor;
            if (ov.font.pixelSize > 0) {
                e.baseFont = ov.font;
            } else {
                if (!ov.font.file.empty()) e.baseFont.file = ov.font.file;
                if (ov.font.weight != FontWeight::Normal) e.baseFont.weight = ov.font.weight;
                if (ov.font.italic) e.baseFont.italic = true;
            }
            if (ov.fontSize > 0.0f)
                e.baseFont.pixelSize = static_cast<unsigned>(std::max(1.0f, std::round(ov.fontSize)));
            if (ov.padding >= 0.0f) e.padding = ov.padding;
            if (ov.spacingBefore >= 0.0f) e.spacingBefore = ov.spacingBefore;
            if (ov.spacingAfter >= 0.0f) e.spacingAfter = ov.spacingAfter;
            if (ov.radius >= 0.0f) e.radius = ov.radius;
        };

        switch (b.kind) {
        case BlockKind::Heading: {
            const int lvl = std::clamp(b.level, 1, 6);
            e.baseFont.pixelSize = static_cast<unsigned>(std::max(1.0f, std::round(
                st.bodyFontSize * HeadingFactor(lvl, st.headingScale))));
            e.baseFont.weight = std::max<uint16_t>(e.baseFont.weight, FontWeight::Bold);
            e.textColor = st.headingColor;
            e.spacingAfter = st.paragraphSpacing;
            apply(BlockKind::Heading);
            apply(static_cast<BlockKind>(
                static_cast<int>(BlockKind::Heading1) + (lvl - 1)));
            // Heading overrides may carry their own color/font; these are honored above.
            break;
        }
        case BlockKind::Paragraph:
            e.textColor = st.textColor;
            e.spacingAfter = st.paragraphSpacing;
            apply(BlockKind::Paragraph);
            break;
        case BlockKind::List:
            e.textColor = st.textColor;
            e.markerColor = st.listMarkerColor;
            e.spacingAfter = st.paragraphSpacing * 0.35f;
            apply(BlockKind::List);
            if (d.blockOverrides.find(BlockKind::List) != d.blockOverrides.end()) {
                const BlockStyle& ov = d.blockOverrides.at(BlockKind::List);
                if (ov.accentColor.a > 0.0f) e.markerColor = ov.accentColor;
            }
            break;
        case BlockKind::Quote:
            e.textColor = st.quoteTextColor;
            e.background = st.quoteBgColor;
            e.accentColor = st.quoteBarColor;
            e.padding = st.quotePadding;
            e.radius = 2.0f;
            e.spacingAfter = st.blockSpacing;
            apply(BlockKind::Quote);
            break;
        case BlockKind::Code:
            e.baseFont = MonoFont(st, st.codeFontSize > 0.0f ? st.codeFontSize : st.bodyFontSize * 0.9f);
            e.textColor = st.codeTextColor;
            e.background = st.codeBgColor;
            e.borderColor = st.codeBorderColor;
            e.accentColor = st.codeLangColor;
            e.padding = st.codePadding;
            e.radius = 4.0f;
            e.spacingAfter = st.blockSpacing;
            apply(BlockKind::Code);
            break;
        case BlockKind::Table:
            e.textColor = st.tableTextColor;
            e.headerTextColor = st.tableHeaderTextColor;
            e.headerBgColor = st.tableHeaderBgColor;
            e.borderColor = st.tableBorderColor;
            e.tablePadX = st.tableCellPaddingX;
            e.tablePadY = st.tableCellPaddingY;
            e.spacingAfter = st.blockSpacing;
            apply(BlockKind::Table);
            if (d.blockOverrides.find(BlockKind::Table) != d.blockOverrides.end()) {
                const BlockStyle& ov = d.blockOverrides.at(BlockKind::Table);
                if (ov.accentColor.a > 0.0f) e.headerBgColor = ov.accentColor;
                if (ov.padding >= 0.0f) {
                    e.tablePadX = ov.padding;
                    e.tablePadY = std::max(2.0f, ov.padding * 0.6f);
                }
            }
            break;
        case BlockKind::HorizontalRule:
            e.accentColor = st.hrColor;
            e.spacingAfter = st.blockSpacing;
            apply(BlockKind::HorizontalRule);
            break;
        case BlockKind::Image:
            e.textColor = st.imageAltColor;
            e.spacingAfter = st.blockSpacing;
            apply(BlockKind::Image);
            break;
        case BlockKind::Html:
            e.baseFont = MonoFont(st, st.codeFontSize > 0.0f ? st.codeFontSize : st.bodyFontSize * 0.9f);
            e.textColor = st.textColor;
            e.spacingAfter = st.blockSpacing;
            apply(BlockKind::Html);
            break;
        default:
            e.textColor = st.textColor;
            e.spacingAfter = st.paragraphSpacing;
            break;
        }
        return e;
    }

    struct ResolvedInline {
        FontDesc font;
        Color4f color;
        bool code = false;
    };

    ResolvedInline ResolveInline(const MarkdownUIData& d, const MarkdownUIData::InlineRun& r,
                                 const MarkdownUIData::EffectiveBlock& e) {
        const MarkdownUIStyle& st = d.style;
        ResolvedInline o;
        o.font = e.baseFont;
        o.color = e.textColor;
        if (r.flags & MarkdownUIData::FlagCode) {
            o.code = true;
            o.font = MonoFont(st, static_cast<float>(e.baseFont.pixelSize) * 0.92f);
            o.color = st.inlineCodeColor;
            return o;
        }
        if (r.flags & MarkdownUIData::FlagBold)
            o.font.weight = std::max<uint16_t>(o.font.weight, FontWeight::Bold);
        if (r.flags & MarkdownUIData::FlagItalic) o.font.italic = true;
        if (r.flags & MarkdownUIData::FlagLink) o.color = st.linkColor;
        return o;
    }

    void FinalizeLine(MarkdownUIData::LayoutLine& line, float lineHeightMul, float fallbackH) {
        float asc = 0.0f, desc = 0.0f, rawH = 0.0f, right = 0.0f;
        for (const auto& p : line.pieces) {
            asc = std::max(asc, p.ascent);
            desc = std::max(desc, p.descent);
            rawH = std::max(rawH, p.height);
            right = std::max(right, p.x + p.width);
        }
        if (rawH <= 0.0f) rawH = fallbackH;
        if (asc + desc <= 0.0f) {
            asc = rawH * 0.8f;
            desc = rawH * 0.2f;
        }
        const float lh = std::max(1.0f, rawH * lineHeightMul);
        line.ascent = asc + (lh - rawH) * 0.5f;
        line.height = lh;
        line.width = right;
    }

    void AddPiece(MarkdownUIData::LayoutLine& line, MarkdownUIData::TextPiece piece, float& curRight) {
        // Merge adjacent plain text pieces sharing all visual attributes.
        if (!line.pieces.empty() && !piece.image && !(piece.flags & MarkdownUIData::FlagCode)) {
            auto& last = line.pieces.back();
            if (!last.image && last.flags == piece.flags && last.href == piece.href
                && last.font == piece.font && last.color == piece.color
                && std::fabs((last.x + last.width) - piece.x) < 0.01f
                && last.flat + last.text.size() == piece.flat) {
                last.text += piece.text;
                last.width += piece.width;
                curRight = last.x + last.width;
                return;
            }
        }
        piece.width = std::max(0.0f, piece.width);
        line.pieces.push_back(std::move(piece));
        curRight = std::max(curRight, line.pieces.back().x + line.pieces.back().width);
    }

    void FlowRuns(const std::vector<MarkdownUIData::InlineRun>& runs,
                  size_t contentFlatStart,
                  const MarkdownUIData::EffectiveBlock& eff,
                  const MarkdownUIData& d,
                  float availW,
                  const MeasureCtx& mc,
                  float lineHeightMul,
                  std::vector<MarkdownUIData::LayoutLine>& out) {
        out.clear();
        if (availW < 8.0f) availW = 8.0f;
        const MarkdownUIStyle& st = d.style;
        const float fallbackH = std::max(1.0f, mc("Ag", eff.baseFont).height);

        MarkdownUIData::LayoutLine cur;
        float curRight = 0.0f;
        float accTop = 0.0f;
        cur.flatStart = contentFlatStart;

        auto flush = [&]() {
            FinalizeLine(cur, lineHeightMul, fallbackH);
            cur.top = accTop;
            accTop += cur.height;
            out.push_back(std::move(cur));
            cur = MarkdownUIData::LayoutLine{};
            curRight = 0.0f;
        };

        auto put = [&](std::string text, const FontDesc& font, const Color4f& color,
                       unsigned flags, const std::string& href, MarkdownUIData::AsyncImage* img,
                       const TextMetrics& tm, float width, float x, size_t flat,
                       float ascent, float descent, float height) {
            MarkdownUIData::TextPiece p;
            p.text = std::move(text);
            p.font = font;
            p.color = color;
            p.flags = flags;
            p.href = href;
            p.image = img;
            p.x = x;
            p.width = width;
            p.ascent = ascent;
            p.descent = descent;
            p.height = height;
            p.flat = flat;
            p.bgPadX = (flags & MarkdownUIData::FlagCode) ? st.inlineCodePaddingX : 0.0f;
            AddPiece(cur, std::move(p), curRight);
            (void)tm;
        };

        for (const auto& run : runs) {
            if (run.flags & MarkdownUIData::FlagBreak) {
                flush();
                cur.flatStart = contentFlatStart + run.plainOffset + run.text.size();
                continue;
            }
            if (run.text.empty()) continue;
            const ResolvedInline ri = ResolveInline(d, run, eff);

            if (run.flags & MarkdownUIData::FlagImage) {
                const float imgH = std::max(8.0f, static_cast<float>(ri.font.pixelSize) * 1.25f);
                float imgW = imgH;
                MarkdownUIData::AsyncImage* job = FindImageJob(const_cast<MarkdownUIData&>(d), run.href);
                if (job) {
                    const int state = job->state.load(std::memory_order_acquire);
                    if (state == 2) {
                        std::lock_guard<std::mutex> lk(job->mtx);
                        if (job->width > 0 && job->height > 0)
                            imgW = imgH * static_cast<float>(job->width) / static_cast<float>(job->height);
                    }
                }
                if (imgW > availW) imgW = availW;
                if (!cur.pieces.empty() && curRight + imgW > availW) flush();
                const float ascent = imgH * 0.85f;
                const float descent = imgH - ascent;
                const size_t flat = contentFlatStart + run.plainOffset;
                put(run.text, ri.font, ri.color, run.flags, run.href, job,
                    TextMetrics{ imgW, imgH, ascent, descent }, imgW, curRight, flat,
                    ascent, descent, imgH);
                curRight = std::max(curRight, cur.pieces.back().x + cur.pieces.back().width);
                continue;
            }

            const std::string& s = run.text;
            const size_t n = s.size();
            size_t i = 0;
            while (i < n) {
                size_t len = 1;
                const unsigned cp = DecodeUtf8(s, i, len);
                const size_t b = i;
                size_t e = i + len;
                const bool spaceAtom = (cp == ' ' || cp == '\t');
                const bool codeRun = (run.flags & MarkdownUIData::FlagCode) != 0;
                if (!spaceAtom && !IsWideCp(cp)) {
                    size_t j = e;
                    while (j < n) {
                        size_t l2 = 1;
                        const unsigned c2 = DecodeUtf8(s, j, l2);
                        if (c2 == ' ' || c2 == '\t' || IsWideCp(c2)) break;
                        j += l2;
                    }
                    e = j;
                }
                i = e;
                if (spaceAtom && cur.pieces.empty() && !codeRun) continue;

                std::string atom = s.substr(b, e - b);
                if (spaceAtom && atom == "\t") atom = " ";
                const TextMetrics tm = mc(atom, ri.font);
                const size_t flat = contentFlatStart + run.plainOffset + b;

                if (!cur.pieces.empty() && curRight + tm.width > availW) {
                    if (spaceAtom) continue;
                    flush();
                    cur.flatStart = flat;
                }
                if (tm.width > availW && cur.pieces.empty() && !spaceAtom) {
                    // Break a too-long word per character.
                    size_t k = b;
                    while (k < e) {
                        size_t cl = 1;
                        DecodeUtf8(s, k, cl);
                        const std::string ch = s.substr(k, cl);
                        const TextMetrics cm = mc(ch, ri.font);
                        if (!cur.pieces.empty() && curRight + cm.width > availW) {
                            flush();
                            cur.flatStart = contentFlatStart + run.plainOffset + k;
                        }
                        put(ch, ri.font, ri.color, run.flags, run.href, nullptr, cm,
                            cm.width, curRight, contentFlatStart + run.plainOffset + k,
                            cm.ascent, cm.descent, cm.height);
                        k += cl;
                    }
                    continue;
                }
                put(atom, ri.font, ri.color, run.flags, run.href, nullptr, tm,
                    tm.width, curRight, flat, tm.ascent, tm.descent,
                    tm.height > 0.0f ? tm.height : fallbackH);
            }
        }
        if (!cur.pieces.empty()) flush();
    }

    void LayoutCodeContent(const std::string& content, size_t blockFlatStart,
                           const FontDesc& font, float lineHeightMul,
                           bool wrap, float availW, const MeasureCtx& mc,
                           std::vector<MarkdownUIData::LayoutLine>& out,
                           float& maxWidthOut, float& totalHeightOut) {
        out.clear();
        maxWidthOut = 0.0f;
        totalHeightOut = 0.0f;
        const float fontH = std::max(1.0f, mc("Ag", font).height);
        const float lineH = std::max(1.0f, fontH * lineHeightMul);
        const float avail = std::max(8.0f, availW);
        float top = 0.0f;

        size_t lineStart = 0;
        size_t idx = 0;
        while (idx <= content.size()) {
            const size_t nl = content.find('\n', idx);
            const size_t lineEnd = (nl == std::string::npos) ? content.size() : nl;
            const std::string line = content.substr(idx, lineEnd - idx);

            if (!wrap) {
                MarkdownUIData::LayoutLine ll;
                ll.top = top;
                ll.height = lineH;
                ll.flatStart = blockFlatStart + idx;
                const TextMetrics tm = line.empty() ? TextMetrics{} : mc(line, font);
                ll.width = tm.width;
                if (!line.empty()) {
                    MarkdownUIData::TextPiece p;
                    p.text = line;
                    p.font = font;
                    p.x = 0.0f;
                    p.width = tm.width;
                    p.ascent = tm.ascent;
                    p.descent = tm.descent;
                    p.height = tm.height > 0.0f ? tm.height : fontH;
                    p.flat = blockFlatStart + idx;
                    ll.pieces.push_back(std::move(p));
                }
                ll.ascent = (tm.height > 0.0f ? tm.ascent : fontH * 0.8f);
                maxWidthOut = std::max(maxWidthOut, ll.width);
                out.push_back(std::move(ll));
                top += lineH;
            } else {
                // Wrap while preserving all characters (including leading indentation).
                size_t k = 0;
                const size_t len = line.size();
                do {
                    size_t segStart = k;
                    float w = 0.0f;
                    size_t last = k;
                    while (last < len) {
                        size_t cl = 1;
                        DecodeUtf8(line, last, cl);
                        const TextMetrics cm = mc(std::string_view(line).substr(last, cl), font);
                        if (k < last && w + cm.width > avail) break;
                        w += cm.width;
                        last += cl;
                        if (w > avail) break;
                    }
                    if (last == k && k < len) {
                        size_t cl = 1;
                        DecodeUtf8(line, k, cl);
                        last = static_cast<size_t>(std::min<size_t>(len, k + cl));
                    }
                    const std::string seg = line.substr(segStart, last - segStart);
                    MarkdownUIData::LayoutLine ll;
                    ll.top = top;
                    ll.height = lineH;
                    ll.flatStart = blockFlatStart + idx + segStart;
                    const TextMetrics tm = seg.empty() ? TextMetrics{} : mc(seg, font);
                    ll.width = tm.width;
                    if (!seg.empty()) {
                        MarkdownUIData::TextPiece p;
                        p.text = seg;
                        p.font = font;
                        p.x = 0.0f;
                        p.width = tm.width;
                        p.ascent = tm.ascent;
                        p.descent = tm.descent;
                        p.height = tm.height > 0.0f ? tm.height : fontH;
                        p.flat = blockFlatStart + idx + segStart;
                        ll.pieces.push_back(std::move(p));
                    }
                    ll.ascent = (tm.height > 0.0f ? tm.ascent : fontH * 0.8f);
                    maxWidthOut = std::max(maxWidthOut, ll.width);
                    out.push_back(std::move(ll));
                    top += lineH;
                    k = last;
                } while (k < len);
            }
            if (nl == std::string::npos) break;
            idx = nl + 1;
            (void)lineStart;
        }
        totalHeightOut = top;
    }

} // namespace

// ===========================================================================
//  Atlas face prewarm (called from layout)
// ===========================================================================

void PrewarmAtlasFaces(MarkdownUIData& d) {
    if (d.atlas.disabled) return;
    const uint32_t fontEpoch = ftw::DefaultFontEpoch();
    if (d.atlas.fontEpoch != fontEpoch) {
        d.atlas.sets.clear();
        d.atlas.runs.clear();
        d.atlas.pages.clear();
        d.atlas.fontEpoch = fontEpoch;
    }
    std::set<unsigned> sizes;
    for (const auto& bl : d.layouts) {
        for (const auto& ln : bl.lines) {
            for (const auto& p : ln.pieces)
                if (p.font.pixelSize > 0) sizes.insert(p.font.pixelSize);
        }
        for (const auto& cell : bl.cells) {
            for (const auto& ln : cell.lines) {
                for (const auto& p : ln.pieces)
                    if (p.font.pixelSize > 0) sizes.insert(p.font.pixelSize);
            }
        }
        if (!bl.lang.empty() && bl.baseFont.pixelSize > 0) {
            sizes.insert(static_cast<unsigned>(std::max(10.0f,
                std::round(static_cast<float>(bl.baseFont.pixelSize) * 0.8f))));
        }
        if (bl.kind == BlockKind::Image && bl.baseFont.pixelSize > 0)
            sizes.insert(bl.baseFont.pixelSize);
    }
    const float scale = (d.textScale > 0.0f) ? d.textScale : 1.0f;
    for (unsigned sz : sizes) {
        const unsigned pxPhys = static_cast<unsigned>(std::max(1.0f, std::round(sz * scale)));
        if (d.atlas.sets.find(pxPhys) != d.atlas.sets.end()) continue;
        auto fs = std::make_unique<MarkdownUIData::AtlasFaceSet>();
        try {
            fs->faces = ftw::createDefaultFontFaces(pxPhys);
        } catch (...) {
            fs->faces.clear();
        }
        if (!fs->faces.empty())
            d.atlas.sets.emplace(pxPhys, std::move(fs));
    }
}

// ===========================================================================
//  Document child widget
// ===========================================================================

class MarkdownUIDocument final : public Widget {
public:
    explicit MarkdownUIDocument(std::shared_ptr<MarkdownUIData> data)
        : data_(std::move(data)) {}
    MarkdownUIDocument(MarkdownUIDocument&&) noexcept = default;
    MarkdownUIDocument(const MarkdownUIDocument&) = delete;
    MarkdownUIDocument& operator=(const MarkdownUIDocument&) = delete;
    MarkdownUIDocument& operator=(MarkdownUIDocument&&) = delete;

    ~MarkdownUIDocument() override {
        if (isMovedFrom()) return;
        if (alive_) alive_->store(false, std::memory_order_release);
        if (pollTimer_ != 0) {
            if (Window* w = window()) w->ClearTimer(pollTimer_);
            pollTimer_ = 0;
        }
    }

    bool heightDependsOnWidth() const override { return true; }
    bool HitTest(float, float) const override { return false; }
    bool arrangesChildren() const override { return false; }

    float hintWidth() const override {
        if (prefWidth() > 0.0f) return prefWidth();
        return 320.0f;
    }
    float hintHeight() const override { return data_ ? data_->contentHeight : 0.0f; }
    float hintHeightFor(float availWidth) const override {
        EnsureLayout(availWidth);
        return data_ ? data_->contentHeight : 0.0f;
    }

    void InvalidateContent() {
        EnsureSomethingDirty();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void EnsureLayout(float availWidth) const;
    void Paint(FrameCollector& fc) const override;

    size_t HitTestFlat(float lx, float ly, bool* blank) const;
    bool HitTestLinkAt(size_t flat, std::string* href, size_t* startFlat, size_t* endFlat) const;
    bool HScrollBarAt(float lx, float ly, int& blockIdx, bool& onThumb, float& grab) const;
    void ScrollBlockH(int blockIdx, float newScroll) const;

    void StartImageJobs() const;
    void PollImages() const;
    uint64_t ComputeImageSignature() const;

private:
    void ComputeLayout(float availWidth) const;
    void EnsureSomethingDirty() { /* style/content revision bumped by callers */ }

    std::shared_ptr<MarkdownUIData> data_;
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
    mutable Window::TimerId pollTimer_ = 0;
};

void MarkdownUIDocument::PollImages() const {
    if (!data_) return;
    bool changed = false;
    bool anyPending = false;
    for (const auto& job : data_->jobOrder) {
        const int st = job->state.load(std::memory_order_acquire);
        if (st == 0 || st == 1) anyPending = true;
        if (st != job->seenState) {
            if (job->seenState != 0 || st == 2 || st == 3) changed = true;
            job->seenState = st;
        }
    }
    if (changed) {
        data_->layoutValid = false;
        const_cast<MarkdownUIDocument*>(this)->notifyLayoutInputChanged();
        RequestWindowRedraw();
    }
    if (!anyPending && pollTimer_ != 0) {
        if (Window* w = const_cast<MarkdownUIDocument*>(this)->window()) {
            w->ClearTimer(pollTimer_);
        }
        pollTimer_ = 0;
    }
}

void MarkdownUIDocument::StartImageJobs() const {
    if (!data_ || data_->jobOrder.empty()) return;
    bool spawned = false;
    for (const auto& job : data_->jobOrder) {
        if (job->state.load(std::memory_order_acquire) == 0) {
            StartDecodeJob(job);
            spawned = true;
        }
    }
    if (spawned && pollTimer_ == 0) {
        if (Window* w = const_cast<MarkdownUIDocument*>(this)->window()) {
            auto alive = alive_;
            pollTimer_ = w->SetInterval(20, [this, alive]() {
                if (!alive || !alive->load(std::memory_order_acquire)) return;
                PollImages();
            });
        }
    }
}

uint64_t MarkdownUIDocument::ComputeImageSignature() const {
    return data_ ? ImageSignature(*data_) : 0;
}

void MarkdownUIDocument::EnsureLayout(float availWidth) const {
    if (!data_) return;
    if (!data_->parsed) return;
    const float w = std::max(0.0f, availWidth);
    const Window* win = window();
    const uint64_t sig = ComputeImageSignature();
    if (data_->layoutValid && data_->layoutWidth == w && data_->layoutWindow == win
        && data_->layoutStyleRev == data_->styleRev
        && data_->layoutContentRev == data_->contentRev
        && data_->layoutImageSig == sig) {
        return;
    }
    ComputeLayout(w);
}

void MarkdownUIDocument::ScrollBlockH(int blockIdx, float newScroll) const {
    if (!data_ || blockIdx < 0 || blockIdx >= static_cast<int>(data_->layouts.size())) return;
    auto& bl = data_->layouts[static_cast<size_t>(blockIdx)];
    const float s = Clampf(newScroll, 0.0f, bl.maxHScroll);
    bl.hScroll = s;
    if (blockIdx < static_cast<int>(data_->blocks.size()))
        data_->blocks[static_cast<size_t>(blockIdx)].hScroll = s;
}

void MarkdownUIDocument::ComputeLayout(float availWidth) const {
    if (!data_) return;
    MarkdownUIData& d = *data_;
    const MarkdownUIStyle& st = d.style;
    const float pad = std::max(0.0f, st.padding);
    const float innerAvail = std::max(0.0f, availWidth - 2.0f * pad);
    float colW = innerAvail;
    if (st.maxContentWidth > 0.0f) colW = std::min(colW, st.maxContentWidth);
    colW = std::max(0.0f, colW);
    const float colX = pad + (innerAvail - colW) * 0.5f;
    d.contentLeftX = colX;
    d.contentColumnW = colW;
    d.contentWidth = colW;

    // Build the flattened plain text and assign block flat offsets.
    d.flatText.clear();
    d.flatText.reserve(d.source.size() + d.blocks.size());
    for (size_t i = 0; i < d.blocks.size(); ++i) {
        auto& b = d.blocks[i];
        if (!d.flatText.empty() && !b.plain.empty()) d.flatText.push_back('\n');
        b.flatStart = d.flatText.size();
        d.flatText += b.plain;
        b.flatEnd = d.flatText.size();
    }

    d.layouts.clear();
    d.layouts.reserve(d.blocks.size());
    d.anchors.clear();

    MeasureCtx mc;
    mc.win = window();

    float y = pad;
    float prevAfter = 0.0f;
    bool hasPrev = false;

    for (size_t bi = 0; bi < d.blocks.size(); ++bi) {
        const auto& b = d.blocks[bi];
        const MarkdownUIData::EffectiveBlock eff = ResolveEffectiveBlock(d, b);

        MarkdownUIData::BlockLayout bl;
        bl.kind = b.kind;
        bl.level = b.level;
        bl.ordered = b.ordered;
        bl.listDepth = b.listDepth;
        bl.taskState = b.taskState;
        bl.lang = b.lang;
        bl.anchorId = b.anchorId;
        bl.x = colX;
        bl.width = colW;
        bl.baseFont = eff.baseFont;
        bl.padding = eff.padding;
        bl.radius = eff.radius;
        bl.background = eff.background;
        bl.textColor = eff.textColor;
        bl.borderColor = eff.borderColor;
        bl.accentColor = eff.accentColor;
        bl.markerColor = eff.markerColor;
        bl.headerTextColor = eff.headerTextColor;
        bl.headerBgColor = eff.headerBgColor;
        bl.flatStart = b.flatStart;
        bl.flatEnd = b.flatEnd;
        bl.blockIndex = static_cast<int>(bi);
        bl.spacingAfter = (eff.spacingAfter >= 0.0f) ? eff.spacingAfter : st.blockSpacing;

        if (hasPrev) {
            float gap = std::max(prevAfter, eff.spacingBefore >= 0.0f ? eff.spacingBefore : 0.0f);
            if (gap < 0.0f) gap = 0.0f;
            y += gap;
        } else if (eff.spacingBefore > 0.0f) {
            y += eff.spacingBefore;
        }
        hasPrev = true;
        prevAfter = bl.spacingAfter;

        const float fallbackH = std::max(1.0f, mc("Ag", bl.baseFont).height);
        const float lineHMul = (b.kind == BlockKind::Heading || b.kind == BlockKind::Paragraph
                                || b.kind == BlockKind::List || b.kind == BlockKind::Quote)
            ? st.lineHeight : eff.lineHeightMul;

        switch (b.kind) {
        case BlockKind::Heading:
        case BlockKind::Paragraph: {
            FlowRuns(b.runs, b.flatStart, eff, d, colW, mc, lineHMul, bl.lines);
            float total = 0.0f;
            for (const auto& ln : bl.lines) total += ln.height;
            if (bl.lines.empty()) total = fallbackH * lineHMul;
            bl.height = total;
            if (b.kind == BlockKind::Heading && !b.anchorId.empty())
                d.anchors[b.anchorId] = bi;
            break;
        }
        case BlockKind::List: {
            const FontDesc markerFont = bl.baseFont;
            const TextMetrics mtm = mc(b.markerPrefix, markerFont);
            float markerW = mtm.width;
            if (b.taskState >= 0) {
                const float boxSide = std::max(10.0f,
                    std::round(static_cast<float>(markerFont.pixelSize) * 0.82f));
                markerW = std::max(markerW, boxSide + 6.0f);
            }
            const float depthIndent = static_cast<float>(bl.listDepth) * st.listIndent;
            const float contentIndent = depthIndent + markerW;
            const float avail = std::max(16.0f, colW - contentIndent);
            FlowRuns(b.runs, b.flatStart, eff, d, avail, mc, lineHMul, bl.lines);
            if (bl.lines.empty()) {
                MarkdownUIData::LayoutLine ll;
                ll.height = fallbackH * lineHMul;
                ll.ascent = fallbackH * 0.8f;
                ll.flatStart = b.flatStart + b.markerPrefix.size();
                bl.lines.push_back(std::move(ll));
            }
            // Shift content lines and prepend the marker on the first line.
            for (size_t li = 0; li < bl.lines.size(); ++li) {
                auto& ln = bl.lines[li];
                if (li == 0) {
                    ln.x = depthIndent;
                    for (auto& p : ln.pieces) p.x += markerW;
                    MarkdownUIData::TextPiece mp;
                    mp.text = b.markerPrefix;
                    mp.font = markerFont;
                    mp.color = bl.markerColor;
                    mp.x = 0.0f;
                    mp.width = markerW;
                    mp.ascent = mtm.ascent;
                    mp.descent = mtm.descent;
                    mp.height = mtm.height > 0.0f ? mtm.height : fallbackH;
                    mp.flat = b.flatStart;
                    mp.taskState = b.taskState;
                    // Insert marker at the front (keep sorted by x).
                    ln.pieces.insert(ln.pieces.begin(), std::move(mp));
                    ln.width += markerW;
                    // Recompute line metrics with marker included.
                    FinalizeLine(ln, lineHMul, fallbackH);
                } else {
                    ln.x = contentIndent;
                }
            }
            float total = 0.0f;
            for (const auto& ln : bl.lines) total += ln.height;
            bl.height = total;
            break;
        }
        case BlockKind::Quote: {
            const float barW = std::max(1.0f, st.quoteBarWidth);
            const float qpad = std::max(2.0f, bl.padding);
            const float indent = barW + qpad;
            const float avail = std::max(16.0f, colW - indent - qpad);
            FlowRuns(b.runs, b.flatStart, eff, d, avail, mc, lineHMul, bl.lines);
            const float topPad = std::max(4.0f, qpad * 0.5f);
            float total = 0.0f;
            for (auto& ln : bl.lines) {
                ln.x += indent;
                ln.top += topPad;
                total += ln.height;
            }
            if (bl.lines.empty()) total = fallbackH * lineHMul;
            bl.height = total + topPad * 2.0f;
            break;
        }
        case BlockKind::Code: {
            const float borderW = st.codeBorderWidth;
            const float padding = bl.padding;
            const float innerAvail = std::max(16.0f, colW - 2.0f * padding - 2.0f * borderW);
            const FontDesc cf = bl.baseFont;
            const float labelH = b.lang.empty() ? 0.0f
                : std::max(1.0f, mc("Ag", FontDesc{ cf.file, static_cast<unsigned>(
                    std::max(10.0f, std::round(static_cast<float>(cf.pixelSize) * 0.8f))),
                    FontWeight::Normal, false }).height);
            // Update effective line height from codeLineHeight.
            float maxW = 0.0f, linesH = 0.0f;
            LayoutCodeContent(b.srcText, b.flatStart, cf, st.codeLineHeight,
                              st.codeWrap, st.codeWrap ? innerAvail : 1e9f, mc,
                              bl.lines, maxW, linesH);
            bl.contentWidth = maxW;
            bl.codeLineHeight = (bl.lines.empty() ? 0.0f : bl.lines.front().height);
            bl.codeLabelHeight = labelH > 0.0f ? labelH + 4.0f : 0.0f;
            bl.maxHScroll = st.codeWrap ? 0.0f : std::max(0.0f, maxW - innerAvail);
            bl.hScroll = Clampf(b.hScroll, 0.0f, bl.maxHScroll);
            if (bi < d.blocks.size()) d.blocks[bi].hScroll = bl.hScroll;
            const float topContent = padding + bl.codeLabelHeight;
            for (auto& ln : bl.lines) {
                ln.x = padding;
                ln.top += topContent;
            }
            const float barArea = bl.maxHScroll > 0.0f ? 10.0f : 0.0f;
            bl.height = padding + bl.codeLabelHeight + linesH + padding + barArea;
            break;
        }
        case BlockKind::Html: {
            const float cfPx = bl.baseFont.pixelSize;
            float maxW = 0.0f, linesH = 0.0f;
            LayoutCodeContent(b.srcText, b.flatStart, bl.baseFont, st.lineHeight,
                              true, colW, mc, bl.lines, maxW, linesH);
            for (auto& ln : bl.lines) ln.top += bl.padding;
            bl.height = linesH + 2.0f * bl.padding;
            (void)cfPx;
            break;
        }
        case BlockKind::HorizontalRule: {
            bl.height = std::max(1.0f, st.hrThickness);
            break;
        }
        case BlockKind::Image: {
            auto* job = FindImageJob(d, b.imageSrc);
            bl.image = job;
            bl.imageAlt = b.imageAlt;
            int state = (job ? job->state.load(std::memory_order_acquire) : 3);
            bl.imageState = state;
            float placeholderH = Clampf(colW * 0.32f, 96.0f, 180.0f);
            if (state == 2 && job) {
                int iw = 0, ih = 0;
                {
                    std::lock_guard<std::mutex> lk(job->mtx);
                    iw = job->width;
                    ih = job->height;
                }
                if (iw > 0 && ih > 0) {
                    float dw = std::min(colW, static_cast<float>(iw));
                    float dh = dw * static_cast<float>(ih) / static_cast<float>(iw);
                    const float maxH = 480.0f;
                    if (dh > maxH) {
                        dh = maxH;
                        dw = dh * static_cast<float>(iw) / static_cast<float>(ih);
                        if (dw > colW) {
                            dw = colW;
                            dh = dw * static_cast<float>(ih) / static_cast<float>(iw);
                        }
                    }
                    bl.imageX = std::max(0.0f, (colW - dw) * 0.5f);
                    bl.imageY = 0.0f;
                    bl.imageW = std::max(1.0f, dw);
                    bl.imageH = std::max(1.0f, dh);
                    bl.height = bl.imageH;
                } else {
                    bl.imageX = 0.0f;
                    bl.imageW = colW;
                    bl.imageH = placeholderH;
                    bl.height = placeholderH;
                }
            } else {
                bl.imageX = 0.0f;
                bl.imageY = 0.0f;
                bl.imageW = colW;
                bl.imageH = placeholderH;
                bl.height = placeholderH;
            }
            break;
        }
        case BlockKind::Table: {
            const size_t rowCount = b.rows.size();
            size_t colCount = 0;
            for (const auto& row : b.rows) colCount = std::max(colCount, row.size());
            bl.colW.assign(colCount, 24.0f);
            bl.colX.assign(colCount, 0.0f);
            bl.rowY.assign(rowCount, 0.0f);
            bl.rowH.assign(rowCount, 0.0f);
            if (rowCount == 0 || colCount == 0) { bl.height = 0.0f; break; }

            const float padX = eff.tablePadX;
            const float padY = eff.tablePadY;
            const float cellLineH = fallbackH * st.lineHeight;

            struct TempCell {
                std::vector<MarkdownUIData::LayoutLine> lines;
                float naturalW = 0.0f;
                float naturalH = 0.0f;
            };
            std::vector<std::vector<TempCell>> temp(rowCount);
            for (size_t r = 0; r < rowCount; ++r) {
                temp[r].resize(colCount);
                for (size_t c = 0; c < colCount; ++c) {
                    MarkdownUIData::EffectiveBlock ceff = eff;
                    if (r == 0) {
                        ceff.textColor = eff.headerTextColor;
                        ceff.baseFont.weight = std::max<uint16_t>(ceff.baseFont.weight, FontWeight::Bold);
                    }
                    const MarkdownUIData::Cell emptyCell;
                    const MarkdownUIData::Cell& cell =
                        (c < b.rows[r].size()) ? b.rows[r][c] : emptyCell;
                    const size_t cellFlat = b.flatStart + cell.plainOffset;
                    FlowRuns(cell.runs, cellFlat, ceff, d, 1e9f, mc, st.lineHeight, temp[r][c].lines);
                    if (temp[r][c].lines.empty()) {
                        MarkdownUIData::LayoutLine ll;
                        ll.height = cellLineH;
                        ll.ascent = fallbackH * 0.8f;
                        ll.flatStart = cellFlat;
                        temp[r][c].lines.push_back(std::move(ll));
                    }
                    float wMax = 0.0f, hSum = 0.0f;
                    for (const auto& ln : temp[r][c].lines) {
                        wMax = std::max(wMax, ln.width);
                        hSum += ln.height;
                    }
                    temp[r][c].naturalW = wMax;
                    temp[r][c].naturalH = hSum;
                    bl.colW[c] = std::max(bl.colW[c], wMax + 2.0f * padX);
                }
            }
            float xAcc = 0.0f;
            for (size_t c = 0; c < colCount; ++c) {
                bl.colX[c] = xAcc;
                xAcc += bl.colW[c];
            }
            bl.tableWidth = xAcc;
            float yAcc = 0.0f;
            for (size_t r = 0; r < rowCount; ++r) {
                float rh = 0.0f;
                for (size_t c = 0; c < colCount; ++c)
                    rh = std::max(rh, temp[r][c].naturalH + 2.0f * padY);
                if (rh <= 0.0f) rh = cellLineH + 2.0f * padY;
                bl.rowY[r] = yAcc;
                bl.rowH[r] = rh;
                yAcc += rh;
            }
            bl.tableHeight = yAcc;
            bl.maxHScroll = std::max(0.0f, bl.tableWidth - colW);
            bl.hScroll = Clampf(b.hScroll, 0.0f, bl.maxHScroll);
            if (bi < d.blocks.size()) d.blocks[bi].hScroll = bl.hScroll;

            bl.cells.reserve(rowCount * colCount);
            for (size_t r = 0; r < rowCount; ++r) {
                for (size_t c = 0; c < colCount; ++c) {
                    MarkdownUIData::TableCellLayout cellL;
                    cellL.row = static_cast<int>(r);
                    cellL.col = static_cast<int>(c);
                    cellL.x = bl.colX[c];
                    cellL.y = bl.rowY[r];
                    cellL.w = bl.colW[c];
                    cellL.h = bl.rowH[r];
                    // Center-align / right-align cells horizontally when requested.
                    const int align = (c < b.aligns.size()) ? b.aligns[c] : 0;
                    for (auto& ln : temp[r][c].lines) {
                        const float spare = cellL.w - 2.0f * padX - ln.width;
                        float off = 0.0f;
                        if (align == 1) off = spare * 0.5f;
                        else if (align == 2) off = spare;
                        ln.x = padX + std::max(0.0f, off);
                        ln.top += padY;
                        cellL.lines.push_back(std::move(ln));
                    }
                    bl.cells.push_back(std::move(cellL));
                }
            }
            const float barArea = bl.maxHScroll > 0.0f ? 8.0f : 0.0f;
            bl.height = bl.tableHeight + barArea;
            break;
        }
        default:
            break;
        }

        bl.y = y;
        y += bl.height;
        d.layouts.push_back(std::move(bl));
    }

    PrewarmAtlasFaces(d);
    d.contentHeight = (d.blocks.empty() ? 0.0f : (y + pad));
    d.layoutWidth = availWidth;
    d.layoutWindow = window();
    d.layoutStyleRev = d.styleRev;
    d.layoutContentRev = d.contentRev;
    d.layoutImageSig = ComputeImageSignature();
    d.layoutValid = true;
    d.layoutCount++;
    if (d.selAnchor > d.flatText.size()) d.selAnchor = d.flatText.size();
    if (d.selCaret > d.flatText.size()) d.selCaret = d.flatText.size();
}

// ===========================================================================
//  Hit testing
// ===========================================================================

size_t MarkdownUIDocument::HitTestFlat(float lx, float ly, bool* blank) const {
    if (blank) *blank = false;
    if (!data_) return 0;
    const MarkdownUIData& d = *data_;
    if (d.layouts.empty()) return 0;

    if (ly < d.layouts.front().y) {
        if (blank) *blank = true;
        return 0;
    }
    const auto& last = d.layouts.back();
    if (ly >= last.y + last.height) {
        if (blank) *blank = true;
        return d.flatText.size();
    }

    const MarkdownUIData::BlockLayout* bl = nullptr;
    for (const auto& b : d.layouts) {
        if (ly >= b.y && ly < b.y + b.height) { bl = &b; break; }
        if (ly < b.y) {
            if (blank) *blank = true;
            return b.flatStart;
        }
    }
    if (!bl) {
        if (blank) *blank = true;
        return d.flatText.size();
    }

    const MeasureCtx mc{ window(), nullptr };

    if (bl->kind == BlockKind::Image) {
        const float ix = bl->x + bl->imageX;
        if (lx < ix + bl->imageW * 0.5f) return bl->flatStart;
        return bl->flatEnd;
    }
    if (bl->kind == BlockKind::HorizontalRule) {
        if (blank) *blank = true;
        return bl->flatStart;
    }
    if (bl->kind == BlockKind::Table) {
        float ty = ly - bl->y;
        for (const auto& cell : bl->cells) {
            if (ty < cell.y || ty >= cell.y + cell.h) continue;
            const float cx = lx - bl->x + bl->hScroll - cell.x;
            if (cx < 0.0f) return bl->flatStart;
            if (cx > cell.w) continue;
            for (const auto& ln : cell.lines) {
                if (ty < cell.y + ln.top || ty >= cell.y + ln.top + ln.height) continue;
                const float x = cx - ln.x;
                if (ln.pieces.empty()) return ln.flatStart;
                for (size_t pi = 0; pi < ln.pieces.size(); ++pi) {
                    const auto& p = ln.pieces[pi];
                    if (x < p.x) return p.flat;
                    if (x < p.x + p.width + p.bgPadX * 2.0f || pi + 1 == ln.pieces.size()) {
                        const float localX = x - p.x - p.bgPadX;
                        const size_t off = BoundaryAtX(
                            [&mc](std::string_view s, const FontDesc& f) { return mc(s, f); },
                            p.text, p.font, localX);
                        return p.flat + off;
                    }
                }
                return ln.flatStart;
            }
            // Fall through to cell bottom: return end of last line.
            if (!cell.lines.empty()) {
                const auto& ln = cell.lines.back();
                if (!ln.pieces.empty()) {
                    const auto& p = ln.pieces.back();
                    return p.flat + p.text.size();
                }
                return ln.flatStart;
            }
            return bl->flatStart;
        }
        if (blank) *blank = true;
        return bl->flatStart;
    }

    const float localY = ly - bl->y;
    const float hScroll = (bl->kind == BlockKind::Code || bl->kind == BlockKind::Html) ? bl->hScroll : 0.0f;
    if (bl->lines.empty()) return bl->flatStart;
    for (const auto& ln : bl->lines) {
        if (localY < ln.top || localY >= ln.top + ln.height) continue;
        const float x = lx - bl->x + hScroll - ln.x;
        if (ln.pieces.empty()) return ln.flatStart;
        for (size_t pi = 0; pi < ln.pieces.size(); ++pi) {
            const auto& p = ln.pieces[pi];
            if (x < p.x) return p.flat;
            if (x < p.x + p.width + p.bgPadX * 2.0f || pi + 1 == ln.pieces.size()) {
                if (p.image) return p.flat + (x < p.x + p.width * 0.5f ? 0 : p.text.size());
                const float localX = x - p.x - p.bgPadX;
                size_t off = BoundaryAtX(
                    [&mc](std::string_view s, const FontDesc& f) { return mc(s, f); },
                    p.text, p.font, localX);
                if (pi + 1 == ln.pieces.size() && x > p.x + p.width) off = p.text.size();
                return p.flat + off;
            }
        }
        if (!ln.pieces.empty()) {
            const auto& p = ln.pieces.back();
            return p.flat + p.text.size();
        }
        return ln.flatStart;
    }
    // Below the last line of the block.
    if (localY >= 0.0f) {
        if (!bl->lines.empty() && !bl->lines.back().pieces.empty()) {
            const auto& p = bl->lines.back().pieces.back();
            return p.flat + p.text.size();
        }
        return bl->flatEnd;
    }
    return bl->flatStart;
}

bool MarkdownUIDocument::HitTestLinkAt(size_t flat, std::string* href,
                                       size_t* startFlat, size_t* endFlat) const {
    if (!data_) return false;
    const MarkdownUIData& d = *data_;
    for (const auto& bl : d.layouts) {
        if (bl.kind == BlockKind::Table) {
            for (const auto& cell : bl.cells) {
                for (const auto& ln : cell.lines) {
                    for (const auto& p : ln.pieces) {
                        if ((p.flags & MarkdownUIData::FlagLink) && !p.href.empty()
                            && flat >= p.flat && flat <= p.flat + p.text.size()) {
                            if (href) *href = p.href;
                            if (startFlat) *startFlat = p.flat;
                            if (endFlat) *endFlat = p.flat + p.text.size();
                            return true;
                        }
                    }
                }
            }
            continue;
        }
        if (flat < bl.flatStart || flat > bl.flatEnd) continue;
        for (const auto& ln : bl.lines) {
            for (const auto& p : ln.pieces) {
                if ((p.flags & MarkdownUIData::FlagLink) && !p.href.empty()
                    && flat >= p.flat && flat <= p.flat + p.text.size()) {
                    if (href) *href = p.href;
                    if (startFlat) *startFlat = p.flat;
                    if (endFlat) *endFlat = p.flat + p.text.size();
                    return true;
                }
            }
        }
    }
    return false;
}

bool MarkdownUIDocument::HScrollBarAt(float lx, float ly, int& blockIdx,
                                      bool& onThumb, float& grab) const {
    blockIdx = -1;
    onThumb = false;
    grab = 0.0f;
    if (!data_) return false;
    for (const auto& bl : data_->layouts) {
        if (bl.maxHScroll <= 0.0f) continue;
        float barY = 0.0f;
        if (bl.kind == BlockKind::Code) {
            barY = bl.y + bl.height - 8.0f;
        } else if (bl.kind == BlockKind::Table) {
            barY = bl.y + bl.tableHeight + 1.0f;
        } else continue;
        if (ly < barY - 2.0f || ly > barY + 9.0f) continue;
        if (lx < bl.x || lx > bl.x + bl.width) continue;
        const float trackX = bl.x + bl.padding;
        const float trackW = std::max(10.0f, bl.width - 2.0f * bl.padding);
        const float total = trackW + bl.maxHScroll;
        const float thumbW = std::max(20.0f, trackW * (trackW / total));
        const float t = bl.hScroll / bl.maxHScroll;
        const float thumbX = trackX + (trackW - thumbW) * t;
        blockIdx = bl.blockIndex;
        if (lx >= thumbX && lx <= thumbX + thumbW) {
            onThumb = true;
            grab = lx - thumbX;
        } else {
            onThumb = false;
            grab = thumbW * 0.5f;
        }
        return true;
    }
    return false;
}

// ===========================================================================
//  Text atlas (MarkdownUI-only; other widgets keep the shared glyph pipeline)
// ===========================================================================

namespace {

    void ResetAtlasIfNeeded(MarkdownUIData& d, ImageStore* store, float scale) {
        const uint32_t fontEpoch = ftw::DefaultFontEpoch();
        const bool fontChanged = d.atlas.fontEpoch != fontEpoch;
        if (!fontChanged && d.atlas.store == store && std::fabs(d.atlas.scale - scale) < 0.001f) return;
        d.atlas.store = store;
        d.atlas.scale = scale;
        d.atlas.fontEpoch = fontEpoch;
        if (fontChanged) d.atlas.sets.clear();
        d.atlas.pages.clear();
        d.atlas.runs.clear();
        d.atlas.frame = 0;
        d.atlas.disabled = false;
    }

    bool AtlasEnsureFaceSet(MarkdownUIData& d, unsigned pxPhys,
                            MarkdownUIData::AtlasFaceSet*& out) {
        auto it = d.atlas.sets.find(pxPhys);
        if (it == d.atlas.sets.end()) {
            auto fs = std::make_unique<MarkdownUIData::AtlasFaceSet>();
            try {
                fs->faces = ftw::createDefaultFontFaces(pxPhys);
            } catch (...) {
                fs->faces.clear();
            }
            if (fs->faces.empty()) {
                d.atlas.disabled = true;
                return false;
            }
            it = d.atlas.sets.emplace(pxPhys, std::move(fs)).first;
        }
        out = it->second.get();
        return out != nullptr;
    }

    bool AtlasCreatePage(MarkdownUIData& d) {
        if (!d.atlas.store) return false;
        const int kPageW = 1024;
        const int kPageH = 1024;
        MarkdownUIData::AtlasPage page;
        page.handle = d.atlas.store->CreateMutableRgba(kPageW, kPageH);
        if (!page.handle) return false;
        page.w = kPageW;
        page.h = kPageH;
        page.lastFrame = -1;
        page.pixels.assign(static_cast<size_t>(kPageW) * kPageH * 4u, 0);
        d.atlas.pages.push_back(std::move(page));
        return true;
    }

    // Finds/creates the atlas page rect for a run bitmap (first-fit across the pool).
    int AtlasAllocateRect(MarkdownUIData& d, int w, int h,
                          int& outX, int& outY) {
        if (w <= 0 || h <= 0) return -1;
        const int pad = 2;
        if (w + pad > 1024 || h + pad > 1024) return -2;
        if (d.atlas.pages.empty() && !AtlasCreatePage(d)) return -1;
        auto& pages = d.atlas.pages;
        for (int i = 0; i < static_cast<int>(pages.size()); ++i) {
            MarkdownUIData::AtlasPage& p = pages[static_cast<size_t>(i)];
            if (p.cx + w + pad > p.w) {
                if (p.cy + p.rowH + h + pad > p.h) continue;
                p.cx = 0;
                p.cy += p.rowH + pad;
                p.rowH = 0;
            }
            if (p.cy + h + pad > p.h) continue;
            outX = p.cx + 1;
            outY = p.cy + 1;
            p.cx += w + pad;
            p.rowH = std::max(p.rowH, h + pad);
            p.lastFrame = d.atlas.frame;
            return i;
        }
        if (static_cast<int>(pages.size()) < 8 && AtlasCreatePage(d)) {
            MarkdownUIData::AtlasPage& p = pages.back();
            p.lastFrame = d.atlas.frame;
            outX = 1;
            outY = 1;
            p.cx += w + pad;
            p.rowH = std::max(p.rowH, h + pad);
            return static_cast<int>(pages.size()) - 1;
        }
        return -1;
    }

    // Rasterizes a styled run into a coverage bitmap. Returns false when the
    // shared per-glyph pipeline should be used instead (color glyphs, errors).
    bool RasterizeRunMask(MarkdownUIData& d, unsigned pxPhys, std::string_view text,
                          bool bold, bool italic,
                          int& outW, int& outH, int& outOffX, int& outOffY,
                          std::vector<unsigned char>& outRgba) {
        MarkdownUIData::AtlasFaceSet* set = nullptr;
        if (!AtlasEnsureFaceSet(d, pxPhys, set)) return false;

        struct GlyphRef { ftw::FontFace* face = nullptr; const ftw::GlyphBitmap* bmp = nullptr; int adv = 0; };
        std::vector<GlyphRef> refs;
        refs.reserve(text.size());
        {
            ftw::CodePointCursor cursor(text);
            char32_t cp = 0;
            while (cursor.next(cp)) {
                if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F)) continue;
                ftw::FontFace* face = nullptr;
                for (auto& f : set->faces) {
                    if (f->hasGlyph(cp)) { face = f.get(); break; }
                }
                if (!face) {
                    refs.push_back(GlyphRef{});
                    continue;
                }
                const ftw::GlyphBitmap* bmp = nullptr;
                try {
                    bmp = &face->loadGlyph(cp);
                } catch (...) {
                    return false;
                }
                if (bmp && bmp->isColor) return false;
                GlyphRef r;
                r.face = face;
                r.bmp = bmp;
                try { r.adv = face->advanceOf(cp); } catch (...) { r.adv = 0; }
                refs.push_back(r);
            }
        }
        constexpr float kItalicShear = 0.22f;
        int pen = 0;
        int minX = 0x7fffffff, minY = 0x7fffffff;
        int maxX = -0x7fffffff, maxY = -0x7fffffff;
        for (const GlyphRef& r : refs) {
            if (r.bmp && r.face) {
                const ftw::GlyphBitmap& b = *r.bmp;
                if (b.width > 0 && b.height > 0 && !b.buffer.empty()) {
                    const int gx = pen + b.bearingX;
                    const int gy = -b.bearingY;
                    int dxA = 0, dxB = 0;
                    if (italic) {
                        dxA = static_cast<int>(std::lround(-static_cast<float>(gy) * kItalicShear));
                        dxB = static_cast<int>(std::lround(-static_cast<float>(gy + b.height - 1) * kItalicShear));
                    }
                    const int dxMin = std::min({ 0, dxA, dxB });
                    const int dxMax = std::max({ 0, dxA, dxB });
                    minX = std::min(minX, gx + dxMin);
                    maxX = std::max(maxX, gx + b.width + dxMax + (bold ? 1 : 0));
                    minY = std::min(minY, gy);
                    maxY = std::max(maxY, gy + b.height);
                }
                pen += r.adv;
            }
        }
        if (maxX <= minX || maxY <= minY) {
            outW = outH = 0;
            outOffX = outOffY = 0;
            outRgba.clear();
            return true;
        }
        outW = maxX - minX;
        outH = maxY - minY;
        outOffX = minX;
        outOffY = minY;
        if (outW > 4096 || outH > 4096) return false;
        outRgba.assign(static_cast<size_t>(outW) * outH * 4u, 0);
        auto blit = [&](int px, int py, unsigned char cov) {
            if (px < 0 || py < 0 || px >= outW || py >= outH || cov == 0) return;
            unsigned char* dst = outRgba.data()
                + (static_cast<size_t>(py) * outW + px) * 4u;
            if (cov > dst[0]) dst[0] = cov;
            dst[1] = 0;
            dst[2] = 0;
            dst[3] = 255;
        };
        pen = 0;
        for (const GlyphRef& r : refs) {
            if (!r.bmp || !r.face) continue;
            const ftw::GlyphBitmap& b = *r.bmp;
            if (b.width > 0 && b.height > 0 && !b.buffer.empty()) {
                for (int row = 0; row < b.height; ++row) {
                    const int gy = -b.bearingY + row;
                    const int dx = italic
                        ? static_cast<int>(std::lround(-static_cast<float>(gy) * kItalicShear)) : 0;
                    const int ox = pen + b.bearingX + dx - minX;
                    const int oy = gy - minY;
                    const unsigned char* src = b.buffer.data() + static_cast<size_t>(row) * b.pitch;
                    for (int col = 0; col < b.width; ++col) {
                        const unsigned char cov = src[col];
                        if (cov == 0) continue;
                        blit(ox + col, oy, cov);
                        if (bold) blit(ox + col + 1, oy, cov);
                    }
                }
            }
            pen += r.adv;
        }
        return true;
    }

    void DrawAtlasText(MarkdownUIData& d, FrameCollector& fc,
                       std::string_view text, const FontDesc& font,
                       float x, float y, const Color4f& color) {
        if (text.empty()) return;
        ImageStore* store = fc.GetImageStore();
        if (!store) {
            fc.AddText(text, font, x, y, color);
            return;
        }
        ResetAtlasIfNeeded(d, store, d.textScale);
        if (d.atlas.disabled) {
            fc.AddText(text, font, x, y, color);
            return;
        }
        if (!store->SupportsTextureUpdate()) {
            d.atlas.disabled = true;
            fc.AddText(text, font, x, y, color);
            return;
        }
        const float s = (d.atlas.scale > 0.0f) ? d.atlas.scale : 1.0f;
        const unsigned px = font.pixelSize ? font.pixelSize : 1u;
        const unsigned pxPhys = static_cast<unsigned>(std::max(1.0f, std::round(px * s)));
        const bool bold = font.weight >= FontWeight::SemiBold;
        const bool italic = font.italic;
        std::string key = std::to_string(pxPhys);
        key.push_back(bold ? 'b' : 'r');
        key.push_back(italic ? 'i' : 'n');
        key.push_back('|');
        key.append(text.data(), text.size());

        auto it = d.atlas.runs.find(key);
        MarkdownUIData::AtlasRun run;
        if (it != d.atlas.runs.end()) {
            run = it->second;
        } else {
            int w = 0, h = 0, offX = 0, offY = 0;
            std::vector<unsigned char> rgba;
            if (!RasterizeRunMask(d, pxPhys, text, bold, italic, w, h, offX, offY, rgba)) {
                fc.AddText(text, font, x, y, color);
                return;
            }
            run.lastFrame = d.atlas.frame;
            run.offX = offX;
            run.offY = offY;
            if (w <= 0 || h <= 0) {
                run.empty = true;
                d.atlas.runs.emplace(std::move(key), run);
                return;
            }
            int ax = 0, ay = 0;
            const int pageIdx = AtlasAllocateRect(d, w, h, ax, ay);
            if (pageIdx < 0) {
                if (pageIdx == -2) {
                    fc.AddText(text, font, x, y, color);
                    return;
                }
                d.atlas.disabled = true;
                fc.AddText(text, font, x, y, color);
                return;
            }
            MarkdownUIData::AtlasPage& page = d.atlas.pages[static_cast<size_t>(pageIdx)];
            for (int row = 0; row < h; ++row) {
                std::memcpy(page.pixels.data()
                                + (static_cast<size_t>(ay + row) * page.w + ax) * 4u,
                            rgba.data() + static_cast<size_t>(row) * w * 4u,
                            static_cast<size_t>(w) * 4u);
            }
            if (!page.dirty) {
                page.dirtyX0 = ax; page.dirtyY0 = ay;
                page.dirtyX1 = ax + w; page.dirtyY1 = ay + h;
                page.dirty = true;
            } else {
                page.dirtyX0 = std::min(page.dirtyX0, ax);
                page.dirtyY0 = std::min(page.dirtyY0, ay);
                page.dirtyX1 = std::max(page.dirtyX1, ax + w);
                page.dirtyY1 = std::max(page.dirtyY1, ay + h);
            }
            run.page = pageIdx;
            run.x = ax;
            run.y = ay;
            run.w = w;
            run.h = h;
            auto ins = d.atlas.runs.emplace(key, run);
            (void)page;
            it = ins.first;
        }
        if (run.empty) return;
        if (run.page < 0 || run.page >= static_cast<int>(d.atlas.pages.size())) return;
        const MarkdownUIData::AtlasPage& pg = d.atlas.pages[static_cast<size_t>(run.page)];
        if (pg.handle == 0) return;
        const float qx = (std::round(x * s) + static_cast<float>(run.offX)) / s;
        const float qy = (std::round(y * s) + static_cast<float>(run.offY)) / s;
        const float qw = static_cast<float>(run.w) / s;
        const float qh = static_cast<float>(run.h) / s;
        const float u0 = static_cast<float>(run.x) / static_cast<float>(pg.w);
        const float v0 = static_cast<float>(run.y) / static_cast<float>(pg.h);
        const float u1 = static_cast<float>(run.x + run.w) / static_cast<float>(pg.w);
        const float v1 = static_cast<float>(run.y + run.h) / static_cast<float>(pg.h);
        fc.AddCoverageQuad(pg.handle, qx, qy, qw, qh, u0, v0, u1, v1, color);
    }

    void FlushAtlasUploads(MarkdownUIData& d) {
        if (d.atlas.disabled || !d.atlas.store) return;
        for (auto& page : d.atlas.pages) {
            if (!page.dirty) continue;
            if (!d.atlas.store->UpdateTextureRgba(page.handle,
                    page.dirtyX0, page.dirtyY0,
                    page.dirtyX1 - page.dirtyX0, page.dirtyY1 - page.dirtyY0,
                    page.pixels.data()
                        + (static_cast<size_t>(page.dirtyY0) * page.w + page.dirtyX0) * 4u,
                    page.w * 4)) {
                d.atlas.disabled = true;
            }
            page.dirty = false;
        }
    }

} // namespace

// ===========================================================================
//  Painting
// ===========================================================================

namespace {

    void PaintLineBackgrounds(FrameCollector& fc, const MarkdownUIData::LayoutLine& ln,
                              float absX, float absY, const Color4f& inlineCodeBg) {
        if (inlineCodeBg.a <= 0.0f) return;
        for (const auto& p : ln.pieces) {
            if (p.image || p.bgPadX <= 0.0f) continue;
            const float px = absX + ln.x + p.x;
            const float by = absY + (ln.height - p.height) * 0.5f;
            fc.AddRect(px - p.bgPadX, by, p.width + p.bgPadX * 2.0f, p.height,
                       inlineCodeBg, 3.0f);
        }
    }

    void PaintSelectionForLine(FrameCollector& fc, const MarkdownUIData::LayoutLine& ln,
                               float absX, float absY, size_t selLo, size_t selHi,
                               const Color4f& selColor, const MeasureCtx& mc) {
        for (const auto& p : ln.pieces) {
            if (p.text.empty() && !p.image) continue;
            const size_t pEnd = p.flat + p.text.size();
            if (selHi <= p.flat || selLo >= pEnd) continue;
            const size_t lo = std::max(selLo, p.flat) - p.flat;
            const size_t hi = std::min(selHi, pEnd) - p.flat;
            if (lo >= hi && p.image == nullptr) continue;
            float x0 = 0.0f, x1 = p.width;
            if (p.image) {
                x0 = 0.0f; x1 = p.width;
            } else {
                x0 = PrefixWidth(mc, p.text, lo, p.font);
                x1 = PrefixWidth(mc, p.text, hi, p.font);
            }
            if (x1 > x0) {
                const float pad = p.bgPadX;
                fc.AddFlatRect(absX + ln.x + p.x + x0 - pad, absY + (ln.height - p.height) * 0.5f,
                               (x1 - x0) + pad * 2.0f, p.height, selColor);
            }
        }
    }

    void PaintLinePieces(FrameCollector& fc, MarkdownUIData& d,
                         const MarkdownUIData::BlockLayout& bl,
                         const MarkdownUIData::LayoutLine& ln,
                         float absX, float absY, const MeasureCtx& mc,
                         bool clipToBlock, float clipX, float clipY, float clipW, float clipH) {
        const MarkdownUIStyle& st = d.style;
        if (clipToBlock) fc.PushClip(clipX, clipY, clipW, clipH);
        for (const auto& p : ln.pieces) {
            const float px = absX + ln.x + p.x;
            const float baseline = absY + ln.ascent;
            if (p.taskState >= 0) {
                const float side = std::max(10.0f,
                    std::round(static_cast<float>(p.font.pixelSize) * 0.82f));
                const float bx = px;
                const float by = absY + (ln.height - side) * 0.5f;
                const Color4f accent = fc.GetTheme().primary;
                const Color4f mark = p.color;
                if (p.taskState == 1) {
                    indicator::PaintContainer(fc, IndicatorShape::Square,
                        bx, by, side, accent, accent, 0.0f);
                    indicator::PaintTick(fc, bx, by, side, fc.GetTheme().onPrimary);
                } else {
                    const float bw = std::max(1.2f, side * 0.10f);
                    fc.AddFlatRect(bx, by, side, bw, mark);
                    fc.AddFlatRect(bx, by + side - bw, side, bw, mark);
                    fc.AddFlatRect(bx, by, bw, side, mark);
                    fc.AddFlatRect(bx + side - bw, by, bw, side, mark);
                }
                continue;
            }
            if (p.image) {
                const float iw = p.width;
                const float ih = p.height;
                const float iy = absY + (ln.height - ih) * 0.5f;
                MarkdownUIData::AsyncImage* job = p.image;
                bool drew = false;
                const int js = job->state.load(std::memory_order_acquire);
                if (js == 2 && fc.GetImageStore()) {
                    if (job->handle == 0 && !job->uploadTried) {
                        job->uploadTried = true;
                        std::lock_guard<std::mutex> lk(job->mtx);
                        if (!job->rgba.empty() && job->width > 0 && job->height > 0) {
                            if (job->cacheKey.empty()) {
                                job->cacheKey = ":mdui:" + job->resolvedPath + "#" +
                                    std::to_string(job->width) + "x" + std::to_string(job->height);
                            }
                            job->handle = fc.GetImageStore()->LoadDecodedRgba(
                                job->cacheKey, job->width, job->height,
                                job->rgba.data(), job->width * 4);
                        }
                    }
                    if (job->handle != 0) {
                        drew = fc.AddImageHandle(job->handle, px, iy, iw, ih,
                            BgImageDrawMode::Fit, BgImageHAlign::Center, BgImageVAlign::Middle);
                    }
                }
                if (!drew) {
                    fc.AddRect(px, iy, iw, ih, st.imagePlaceholderColor, 3.0f);
                    fc.AddFlatRect(px, iy, iw, 1.0f, st.imagePlaceholderBorderColor);
                    fc.AddFlatRect(px, iy + ih - 1.0f, iw, 1.0f, st.imagePlaceholderBorderColor);
                    fc.AddFlatRect(px, iy, 1.0f, ih, st.imagePlaceholderBorderColor);
                    fc.AddFlatRect(px + iw - 1.0f, iy, 1.0f, ih, st.imagePlaceholderBorderColor);
                }
                continue;
            }
            Color4f col = p.color;
            const bool isLink = (p.flags & MarkdownUIData::FlagLink) && !p.href.empty();
            const bool hovered = isLink && bl.blockIndex == d.hoverBlock && p.href == d.hoverHref;
            if (isLink && hovered) col = st.linkHoverColor;
            if (!p.text.empty())
                DrawAtlasText(d, fc, p.text, p.font, px, baseline, col);
            const bool strike = (p.flags & MarkdownUIData::FlagStrike) != 0;
            if (strike) {
                const float thick = std::max(1.0f, static_cast<float>(p.font.pixelSize) * 0.08f);
                const float ly = baseline - p.ascent * 0.45f;
                fc.AddFlatRect(px, ly, p.width, thick, col);
            }
            if (isLink && hovered) {
                const float thick = std::max(1.0f, static_cast<float>(p.font.pixelSize) * 0.08f);
                const float ly = baseline + p.descent * 0.25f;
                fc.AddFlatRect(px, ly, p.width, thick, col);
            }
        }
        if (clipToBlock) fc.PopClip();
    }

} // namespace

void MarkdownUIDocument::Paint(FrameCollector& fc) const {
    if (!data_) return;
    PollImages();
    MarkdownUIData& d = *data_;
    d.textScale = (window() && window()->GetScaleFactor() > 0.0f)
        ? window()->GetScaleFactor() : 1.0f;
    // Start a new atlas frame; entries from earlier frames are evictable.
    {
        d.atlas.frame++;
        if (d.atlas.frame == 0) d.atlas.frame = 1;
    }
    if (ImageStore* atlasStore = fc.GetImageStore()) {
        ResetAtlasIfNeeded(d, atlasStore, d.textScale);
        if (!d.atlas.disabled && atlasStore->SupportsTextureUpdate()) {
            // Pre-create the page pool once; each painted frame re-rasterizes
            // only its visible runs into the pool and uploads once per page.
            if (d.atlas.pages.empty()) {
                AtlasCreatePage(d);
                AtlasCreatePage(d);
            }
            for (auto& pg : d.atlas.pages) {
                pg.cx = 0;
                pg.cy = 0;
                pg.rowH = 0;
                pg.dirty = false;
            }
            d.atlas.runs.clear();
        }
    }

    const float avail = (width() > 0.0f) ? width() : hintWidth();
    const uint64_t sig = ComputeImageSignature();
    bool deferLayout = false;
    if (d.layoutImageSig != sig && d.layoutStyleRev == d.styleRev
        && d.layoutContentRev == d.contentRev && d.layoutWidth == avail) {
        if (d.layoutValid) {
            d.layoutValid = false;
            const_cast<MarkdownUIDocument*>(this)->notifyLayoutInputChanged();
            RequestWindowRedraw();
        }
        deferLayout = true;
    }
    if (!d.layoutValid && !deferLayout) {
        EnsureLayout(avail);
    }

    const float absX = x();
    const float absY = y();
    const MeasureCtx mc{ window(), &fc };
    const MarkdownUIStyle& st = d.style;

    float clipX = 0.0f, clipY = 0.0f, clipW = 0.0f, clipH = 0.0f;
    const bool hasClip = fc.CurrentClip(clipX, clipY, clipW, clipH);
    const float viewTop = hasClip ? (clipY - absY) : -1e9f;
    const float viewBottom = hasClip ? (clipY + clipH - absY) : 1e9f;

    const bool hasSel = (d.selAnchor != d.selCaret);
    const size_t selLo = hasSel ? std::min(d.selAnchor, d.selCaret) : 0;
    const size_t selHi = hasSel ? std::max(d.selAnchor, d.selCaret) : 0;

    for (const auto& bl : d.layouts) {
        const float top = bl.y;
        if (top + bl.height < viewTop - 2.0f) continue;
        if (top > viewBottom + 2.0f) break;
        const float bx = absX + bl.x;
        const float by = absY + bl.y;

        switch (bl.kind) {
        case BlockKind::Code: {
            const float bw = bl.width;
            const float bh = bl.height;
            if (st.codeBorderWidth > 0.0f && bl.borderColor.a > 0.0f) {
                fc.AddRect(bx, by, bw, bh, bl.borderColor, bl.radius);
                fc.AddRect(bx + st.codeBorderWidth, by + st.codeBorderWidth,
                           std::max(0.0f, bw - 2.0f * st.codeBorderWidth),
                           std::max(0.0f, bh - 2.0f * st.codeBorderWidth),
                           bl.background, std::max(0.0f, bl.radius - st.codeBorderWidth));
            } else if (bl.background.a > 0.0f) {
                fc.AddRect(bx, by, bw, bh, bl.background, bl.radius);
            }
            // Language label
            if (!bl.lang.empty()) {
                FontDesc lf = bl.baseFont;
                lf.pixelSize = static_cast<unsigned>(std::max(10.0f,
                    std::round(static_cast<float>(lf.pixelSize) * 0.8f)));
                lf.weight = FontWeight::Normal;
                const TextMetrics ltm = mc(bl.lang, lf);
                const float lx = bx + bl.padding;
                const float ly = by + bl.padding * 0.5f + ltm.ascent;
                DrawAtlasText(d, fc, bl.lang, lf, lx, ly, bl.accentColor);
            }
            const float innerX = bx + bl.padding;
            const float innerY = by + bl.padding + bl.codeLabelHeight;
            const float innerW = std::max(0.0f, bw - 2.0f * bl.padding);
            const float innerH = std::max(0.0f, bh - (bl.padding + bl.codeLabelHeight) - bl.padding
                                          - (bl.maxHScroll > 0.0f ? 10.0f : 0.0f));
            if (hasSel) {
                fc.PushClip(bx + st.codeBorderWidth, by + st.codeBorderWidth,
                            std::max(0.0f, bw - 2.0f * st.codeBorderWidth),
                            std::max(0.0f, bh - 2.0f * st.codeBorderWidth));
                for (const auto& ln : bl.lines) {
                    const float ltop = by + ln.top;
                    if (ltop + ln.height < clipY || ltop > clipY + clipH) continue;
                    PaintSelectionForLine(fc, ln, bx - bl.hScroll, ltop, selLo, selHi,
                                          st.selectionColor, mc);
                }
                fc.PopClip();
            }
            fc.PushClip(innerX, innerY, innerW, innerH);
            for (const auto& ln : bl.lines) {
                const float ltop = by + ln.top;
                if (ltop + ln.height < innerY - 1.0f) continue;
                if (ltop > innerY + innerH + 1.0f) break;
                PaintLinePieces(fc, d, bl, ln, bx - bl.hScroll, ltop, mc, false, 0, 0, 0, 0);
            }
            fc.PopClip();
            // Horizontal scrollbar
            if (bl.maxHScroll > 0.0f) {
                const float trackX = bx + bl.padding;
                const float trackW = std::max(10.0f, bw - 2.0f * bl.padding);
                const float trackY = by + bh - 8.0f;
                const Theme& th = fc.GetTheme();
                fc.AddRect(trackX, trackY, trackW, 4.0f, th.scrollbarTrack.withAlpha(0.6f), 2.0f);
                const float total = trackW + bl.maxHScroll;
                const float thumbW = std::max(20.0f, trackW * (trackW / total));
                const float t = bl.maxHScroll > 0.0f ? bl.hScroll / bl.maxHScroll : 0.0f;
                fc.AddRect(trackX + (trackW - thumbW) * t, trackY, thumbW, 4.0f,
                           th.scrollbarThumb, 2.0f);
            }
            break;
        }
        case BlockKind::Quote: {
            const float bw = bl.width;
            const float bh = bl.height;
            if (bl.background.a > 0.0f)
                fc.AddRect(bx, by, bw, bh, bl.background, bl.radius);
            const float barW = std::max(1.0f, st.quoteBarWidth);
            if (bl.accentColor.a > 0.0f)
                fc.AddFlatRect(bx, by, barW, bh, bl.accentColor);
            for (const auto& ln : bl.lines)
                PaintLineBackgrounds(fc, ln, bx, by + ln.top, st.inlineCodeBgColor);
            if (hasSel) {
                for (const auto& ln : bl.lines) {
                    PaintSelectionForLine(fc, ln, bx, by + ln.top, selLo, selHi,
                                          st.selectionColor, mc);
                }
            }
            for (const auto& ln : bl.lines) {
                PaintLinePieces(fc, d, bl, ln, bx, by + ln.top, mc, false, 0, 0, 0, 0);
            }
            break;
        }
        case BlockKind::Table: {
            const float tx = bx - bl.hScroll;
            const float ty = by;
            fc.PushClip(bx, by, bl.width, bl.height);
            // Table background (block override) and header row background.
            if (bl.background.a > 0.0f)
                fc.AddRect(tx, ty, bl.tableWidth, bl.tableHeight, bl.background, 0.0f);
            if (bl.headerBgColor.a > 0.0f && !bl.rowH.empty())
                fc.AddRect(tx, ty, bl.tableWidth, bl.rowH[0], bl.headerBgColor, 0.0f);
            for (const auto& cell : bl.cells)
                for (const auto& ln : cell.lines)
                    PaintLineBackgrounds(fc, ln, tx + cell.x, ty + cell.y + ln.top,
                                         st.inlineCodeBgColor);
            if (hasSel) {
                for (const auto& cell : bl.cells) {
                    for (const auto& ln : cell.lines) {
                        PaintSelectionForLine(fc, ln, tx + cell.x, ty + cell.y + ln.top,
                                              selLo, selHi, st.selectionColor, mc);
                    }
                }
            }
            for (const auto& cell : bl.cells) {
                for (const auto& ln : cell.lines) {
                    PaintLinePieces(fc, d, bl, ln, tx + cell.x, ty + cell.y + ln.top, mc,
                                    false, 0, 0, 0, 0);
                }
            }
            // Borders (outer frame + inner grid lines), always closed.
            const Color4f bc = bl.borderColor;
            const float bw = std::max(1.0f, st.tableBorderWidth);
            if (bc.a > 0.0f) {
                const float W = bl.tableWidth;
                const float H = bl.tableHeight;
                fc.AddFlatRect(tx, ty, W, bw, bc);
                fc.AddFlatRect(tx, ty + H - bw, W, bw, bc);
                fc.AddFlatRect(tx, ty, bw, H, bc);
                fc.AddFlatRect(tx + W - bw, ty, bw, H, bc);
                for (size_t c = 1; c < bl.colX.size(); ++c)
                    fc.AddFlatRect(tx + bl.colX[c], ty, bw, H, bc);
                for (size_t r = 1; r < bl.rowY.size(); ++r)
                    fc.AddFlatRect(tx + bw, ty + bl.rowY[r], std::max(0.0f, W - 2.0f * bw), bw, bc);
            }
            fc.PopClip();
            if (bl.maxHScroll > 0.0f) {
                const float trackX = bx + bl.padding;
                const float trackW = std::max(10.0f, bl.width - 2.0f * bl.padding);
                const float trackY = by + bl.tableHeight + 1.0f;
                const Theme& th = fc.GetTheme();
                fc.AddRect(trackX, trackY, trackW, 4.0f, th.scrollbarTrack.withAlpha(0.6f), 2.0f);
                const float total = trackW + bl.maxHScroll;
                const float thumbW = std::max(20.0f, trackW * (trackW / total));
                const float t = bl.maxHScroll > 0.0f ? bl.hScroll / bl.maxHScroll : 0.0f;
                fc.AddRect(trackX + (trackW - thumbW) * t, trackY, thumbW, 4.0f,
                           th.scrollbarThumb, 2.0f);
            }
            break;
        }
        case BlockKind::Image: {
            const float ix = bx + bl.imageX;
            const float iy = by + bl.imageY;
            const float iw = bl.imageW;
            const float ih = bl.imageH;
            bool drew = false;
            if (bl.image && bl.imageState == 2 && fc.GetImageStore()) {
                auto* job = bl.image;
                if (job->handle == 0 && !job->uploadTried) {
                    job->uploadTried = true;
                    std::lock_guard<std::mutex> lk(job->mtx);
                    if (!job->rgba.empty() && job->width > 0 && job->height > 0) {
                        if (job->cacheKey.empty()) {
                            job->cacheKey = ":mdui:" + job->resolvedPath + "#" +
                                std::to_string(job->width) + "x" + std::to_string(job->height);
                        }
                        job->handle = fc.GetImageStore()->LoadDecodedRgba(
                            job->cacheKey, job->width, job->height,
                            job->rgba.data(), job->width * 4);
                    }
                }
                if (job->handle != 0) {
                    drew = fc.AddImageHandle(job->handle, ix, iy, iw, ih,
                        BgImageDrawMode::Fit, BgImageHAlign::Center, BgImageVAlign::Middle);
                }
            }
            if (!drew) {
                fc.AddRect(ix, iy, iw, ih, st.imagePlaceholderColor, 4.0f);
                const Color4f bc = st.imagePlaceholderBorderColor;
                fc.AddFlatRect(ix, iy, iw, 1.0f, bc);
                fc.AddFlatRect(ix, iy + ih - 1.0f, iw, 1.0f, bc);
                fc.AddFlatRect(ix, iy, 1.0f, ih, bc);
                fc.AddFlatRect(ix + iw - 1.0f, iy, 1.0f, ih, bc);
                if (!bl.imageAlt.empty()) {
                    const FontDesc af = BodyFont(st);
                    const TextMetrics atm = mc(bl.imageAlt, af);
                    const float maxW = std::max(0.0f, iw - 16.0f);
                    float tx = ix + 8.0f;
                    if (atm.width < maxW) tx = ix + (iw - atm.width) * 0.5f;
                    const float ty = iy + (ih - atm.height) * 0.5f + atm.ascent;
                    fc.PushClip(ix + 2.0f, iy + 2.0f, std::max(0.0f, iw - 4.0f), std::max(0.0f, ih - 4.0f));
                    DrawAtlasText(d, fc, bl.imageAlt, af, tx, ty, st.imageAltColor);
                    fc.PopClip();
                }
            }
            break;
        }
        case BlockKind::HorizontalRule: {
            const float th = std::max(1.0f, st.hrThickness);
            const float ly = by + (bl.height - th) * 0.5f;
            fc.AddFlatRect(bx, ly, bl.width, th, bl.accentColor);
            break;
        }
        case BlockKind::Html:
        case BlockKind::List:
        case BlockKind::Heading:
        case BlockKind::Paragraph:
        default: {
            if (bl.background.a > 0.0f)
                fc.AddRect(bx, by, bl.width, bl.height, bl.background, bl.radius);
            for (const auto& ln : bl.lines)
                PaintLineBackgrounds(fc, ln, bx, by + ln.top, st.inlineCodeBgColor);
            if (hasSel) {
                for (const auto& ln : bl.lines) {
                    PaintSelectionForLine(fc, ln, bx, by + ln.top, selLo, selHi,
                                          st.selectionColor, mc);
                }
            }
            for (const auto& ln : bl.lines) {
                PaintLinePieces(fc, d, bl, ln, bx, by + ln.top, mc, false, 0, 0, 0, 0);
            }
            break;
        }
        }
    }

    FlushAtlasUploads(d);

    // Start pending image decodes after the first frame has recorded placeholders.
    StartImageJobs();
}

// ===========================================================================
//  MarkdownUIStyle::FromTheme
// ===========================================================================

namespace {

    Color4f EnsureContrast(Color4f fg, const Color4f& bg, float minRatio = 4.5f) {
        fg.a = 1.0f;
        if (Themes::WcagContrast(fg, bg) >= minRatio) return fg;
        const bool darkBg = Themes::WcagLuminance(bg) < 0.5f;
        const Color4f pole = darkBg ? Color4f(1.0f, 1.0f, 1.0f, 1.0f)
                                    : Color4f(0.0f, 0.0f, 0.0f, 1.0f);
        for (int i = 1; i <= 32; ++i) {
            Color4f c = fg.mix(pole, static_cast<float>(i) / 32.0f);
            c.a = 1.0f;
            if (Themes::WcagContrast(c, bg) >= minRatio) return c;
        }
        return pole;
    }

} // namespace

MarkdownUIStyle MarkdownUIStyle::FromTheme(const Theme& t) {
    MarkdownUIStyle s;
    s.bodyFont = t.label.text.font;
    s.bodyFont.pixelSize = 15;
    s.bodyFont.weight = FontWeight::Normal;
    s.bodyFont.italic = false;
    s.bodyFontSize = 15.0f;
    s.lineHeight = 1.55f;

    // Transparent by default so the document blends with its host surface;
    // the RGB still carries the window background (used for contrast checks).
    s.backgroundColor = t.bg;
    s.backgroundColor.a = 0.0f;
    s.textColor = EnsureContrast(t.text, t.bg);
    s.headingColor = EnsureContrast(t.text, t.bg);
    s.headingScale = 1.25f;

    s.paragraphSpacing = 12.0f;
    s.blockSpacing = 10.0f;

    const Color4f codeBg = t.surface.mix(t.border, 0.35f);
    s.codeBgColor = codeBg;
    s.codeBg = codeBg;
    s.codeTextColor = EnsureContrast(t.text, codeBg);
    s.codeBorderColor = t.border;
    s.codeLangColor = EnsureContrast(t.muted, codeBg, 4.5f);
    s.codeFont = s.bodyFont;
    s.codeFont.pixelSize = 13;
    s.codeFontSize = 13.0f;
    s.codeBorderWidth = 1.0f;
    s.codePadding = 12.0f;
    s.codeLineHeight = 1.45f;
    s.codeWrap = false;

    const Color4f inlineBg = t.surface.mix(t.border, 0.55f);
    s.inlineCodeBgColor = inlineBg;
    s.inlineCodeColor = EnsureContrast(t.text.mix(t.primary, 0.35f), inlineBg);
    s.inlineCodePaddingX = 4.0f;

    const Color4f quoteBg = t.surface.mix(t.border, 0.22f);
    s.quoteBgColor = quoteBg;
    s.quoteTextColor = EnsureContrast(t.text.mix(t.muted, 0.35f), quoteBg);
    s.quoteBarColor = t.primary;
    s.quoteBarWidth = 3.0f;
    s.quotePadding = 12.0f;

    s.linkColor = EnsureContrast(t.primary, t.bg);
    s.linkHoverColor = EnsureContrast(t.primaryHover, t.bg);

    s.tableBorderColor = t.border;
    s.tableGrid = t.border;
    s.tableHeaderBgColor = t.surface.mix(t.border, 0.30f);
    s.tableHeaderBg = s.tableHeaderBgColor;
    s.tableTextColor = EnsureContrast(t.text, t.bg);
    s.tableHeaderTextColor = EnsureContrast(t.text, s.tableHeaderBgColor);
    s.tableCellPaddingX = 10.0f;
    s.tableCellPaddingY = 6.0f;
    s.tableBorderWidth = 1.0f;

    s.listMarkerColor = EnsureContrast(t.muted, t.bg, 4.5f);
    s.listIndent = 22.0f;

    s.hrColor = t.border;
    s.hrThickness = 1.0f;

    s.selectionColor = t.primary.withAlpha(0.28f);

    s.imagePlaceholderColor = t.surface.mix(t.border, 0.30f);
    s.imagePlaceholderBorderColor = t.border;
    s.imageAltColor = EnsureContrast(t.muted, s.imagePlaceholderColor, 4.5f);

    s.maxContentWidth = 720.0f;
    s.maxWidth = s.maxContentWidth;
    s.padding = 16.0f;
    return s;
}

// ===========================================================================
//  MarkdownUI public API
// ===========================================================================

MarkdownUI::MarkdownUI() {
    data_ = std::make_shared<MarkdownUIData>();
    data_->style = MarkdownUIStyle::FromTheme(Themes::Light());

    SetScrollDirection(ScrollDirection::Vertical);
    SetPadding(0.0f, 0.0f, 0.0f, 0.0f);
    SetGap(0.0f, 0.0f);
    SetSizePolicy(SizePolicy::Expanding, SizePolicy::Expanding);
    SetFocusable(true);
    SetCursor(Cursor::Text);
    data_->selectable = true;

    MarkdownUIDocument& ref = AddChild(MarkdownUIDocument(data_));
    doc_ = &ref;
    ref.SetSizePolicy(SizePolicy::Expanding, SizePolicy::Fixed);
}

MarkdownUI::MarkdownUI(std::string markdown) : MarkdownUI() {
    SetMarkdown(std::move(markdown));
}

void MarkdownUI::SetMarkdown(std::string markdown) {
    if (rejectIfMovedFrom(__func__)) return;
    if (!data_) return;
    const uint64_t h = Fnv1a(markdown);
    if (data_->parsed && h == data_->sourceHash && markdown == data_->source)
        return; // hash + content hit: no reparse, no relayout
    data_->source = std::move(markdown);
    data_->sourceHash = h;
    ParseDocument(*data_, data_->source);
    data_->contentRev++;
    data_->layoutValid = false;
    data_->selAnchor = 0;
    data_->selCaret = 0;
    data_->hoverBlock = -1;
    data_->hoverHref.clear();
    data_->dragging = false;
    if (doc_) doc_->InvalidateContent();
    RequestWindowRedraw();
}

const std::string& MarkdownUI::markdown() const {
    static const std::string kEmpty;
    return data_ ? data_->source : kEmpty;
}

void MarkdownUI::Clear() {
    if (rejectIfMovedFrom(__func__)) return;
    if (data_ && data_->parsed && data_->source.empty()) return;
    SetMarkdown(std::string());
}

void MarkdownUI::SetBasePath(std::string basePath) {
    if (rejectIfMovedFrom(__func__)) return;
    if (!data_) return;
    data_->basePath = std::move(basePath);
    // Re-resolve already known jobs so a base path set after parsing still works.
    for (auto& kv : data_->imageJobs) {
        kv.second->resolvedPath = ResolveImagePath(kv.second->originalPath, data_->basePath);
        kv.second->state.store(kv.second->resolvedPath.empty() ? 3 : 0, std::memory_order_release);
        kv.second->seenState = 0;
        kv.second->handle = 0;
        kv.second->uploadTried = false;
    }
    data_->layoutValid = false;
    if (doc_) doc_->InvalidateContent();
    RequestWindowRedraw();
}

const std::string& MarkdownUI::basePath() const {
    static const std::string kEmpty;
    return data_ ? data_->basePath : kEmpty;
}

void MarkdownUI::SetStyle(const MarkdownUIStyle& style) {
    if (rejectIfMovedFrom(__func__)) return;
    if (!data_) return;
    MarkdownUIStyle s = style;
    const MarkdownUIStyle& old = data_->style;
    const MarkdownUIStyle def{};
    // Reconcile the convenience aliases with the canonical fields so callers
    // can set either spelling.
    if (s.codeBg != old.codeBg && s.codeBgColor == old.codeBgColor) s.codeBgColor = s.codeBg;
    else if (s.codeBgColor == def.codeBgColor && s.codeBg != def.codeBg) s.codeBgColor = s.codeBg;
    s.codeBg = s.codeBgColor;
    if (s.tableGrid != old.tableGrid && s.tableBorderColor == old.tableBorderColor) s.tableBorderColor = s.tableGrid;
    else if (s.tableBorderColor == def.tableBorderColor && s.tableGrid != def.tableGrid) s.tableBorderColor = s.tableGrid;
    s.tableGrid = s.tableBorderColor;
    if (s.tableHeaderBg != old.tableHeaderBg && s.tableHeaderBgColor == old.tableHeaderBgColor) s.tableHeaderBgColor = s.tableHeaderBg;
    else if (s.tableHeaderBgColor == def.tableHeaderBgColor && s.tableHeaderBg != def.tableHeaderBg) s.tableHeaderBgColor = s.tableHeaderBg;
    s.tableHeaderBg = s.tableHeaderBgColor;
    if (s.maxWidth != old.maxWidth && s.maxContentWidth == old.maxContentWidth) s.maxContentWidth = s.maxWidth;
    else if (s.maxContentWidth == def.maxContentWidth && s.maxWidth != def.maxWidth) s.maxContentWidth = s.maxWidth;
    s.maxWidth = s.maxContentWidth;
    data_->style = s;
    data_->styleOverridden = true;
    data_->styleRev++;
    data_->layoutValid = false;
    if (doc_) doc_->InvalidateContent();
    RequestWindowRedraw();
}

const MarkdownUIStyle& MarkdownUI::style() const {
    static const MarkdownUIStyle kFallback;
    return data_ ? data_->style : kFallback;
}

void MarkdownUI::SetBlockStyle(BlockKind kind, const BlockStyle& style) {
    if (rejectIfMovedFrom(__func__)) return;
    if (!data_) return;
    data_->blockOverrides[kind] = style;
    data_->styleRev++;
    data_->layoutValid = false;
    if (doc_) doc_->InvalidateContent();
    RequestWindowRedraw();
}

void MarkdownUI::ClearBlockStyle(BlockKind kind) {
    if (rejectIfMovedFrom(__func__)) return;
    if (!data_) return;
    if (data_->blockOverrides.erase(kind) == 0) return;
    data_->styleRev++;
    data_->layoutValid = false;
    if (doc_) doc_->InvalidateContent();
    RequestWindowRedraw();
}

bool MarkdownUI::blockStyleOverridden(BlockKind kind) const {
    return data_ && data_->blockOverrides.find(kind) != data_->blockOverrides.end();
}

Color4f MarkdownUI::effectiveTextColor(BlockKind kind, int headingLevel) const {
    if (!data_) return Color4f{};
    MarkdownUIData::Block tmp;
    tmp.kind = kind;
    if (kind == BlockKind::Heading || (static_cast<int>(kind) >= static_cast<int>(BlockKind::Heading1)
        && static_cast<int>(kind) <= static_cast<int>(BlockKind::Heading6))) {
        tmp.kind = BlockKind::Heading;
        tmp.level = headingLevel;
        if (static_cast<int>(kind) >= static_cast<int>(BlockKind::Heading1))
            tmp.level = static_cast<int>(kind) - static_cast<int>(BlockKind::Heading1) + 1;
    }
    const auto eff = ResolveEffectiveBlock(*data_, tmp);
    return eff.textColor;
}

void MarkdownUI::SetCodeWrap(bool on) {
    if (rejectIfMovedFrom(__func__)) return;
    if (!data_ || data_->style.codeWrap == on) return;
    data_->style.codeWrap = on;
    data_->styleRev++;
    data_->layoutValid = false;
    if (doc_) doc_->InvalidateContent();
    RequestWindowRedraw();
}

bool MarkdownUI::codeWrap() const {
    return data_ && data_->style.codeWrap;
}

void MarkdownUI::SetSelectable(bool on) {
    if (rejectIfMovedFrom(__func__)) return;
    if (!data_) return;
    data_->selectable = on;
    if (!on) {
        data_->selAnchor = data_->selCaret;
        data_->dragging = false;
    }
    RequestWindowRedraw();
}

bool MarkdownUI::isSelectable() const {
    return data_ && data_->selectable;
}

bool MarkdownUI::hasSelection() const {
    return data_ && data_->selAnchor != data_->selCaret;
}

std::string MarkdownUI::selectedText() const {
    if (!data_) return std::string();
    const auto& d = *data_;
    if (d.selAnchor == d.selCaret || d.flatText.empty()) return std::string();
    const size_t lo = std::min(d.selAnchor, d.selCaret);
    const size_t hi = std::min(std::max(d.selAnchor, d.selCaret), d.flatText.size());
    if (lo >= hi) return std::string();
    return d.flatText.substr(lo, hi - lo);
}

void MarkdownUI::SelectAll() {
    if (!data_) return;
    if (doc_) {
        const float aw = (doc_->width() > 0.0f) ? doc_->width() : width();
        doc_->EnsureLayout(aw);
    }
    data_->selAnchor = 0;
    data_->selCaret = data_->flatText.size();
    RequestWindowRedraw();
}

void MarkdownUI::ClearSelection() {
    if (rejectIfMovedFrom(__func__)) return;
    if (!data_) return;
    if (data_->selAnchor == 0 && data_->selCaret == 0) return;
    data_->selAnchor = 0;
    data_->selCaret = 0;
    data_->dragging = false;
    if (doc_) doc_->RequestWindowRedraw();
    RequestWindowRedraw();
}

namespace {

    std::string InlineMarkdownForRange(const MarkdownUIData& d,
                                       const std::vector<MarkdownUIData::InlineRun>& runs,
                                       size_t rangeLo, size_t rangeHi) {
        std::string out;
        for (const auto& r : runs) {
            if (r.flags & MarkdownUIData::FlagBreak) {
                const size_t rpos = r.plainOffset;
                if (rpos >= rangeLo && rpos < rangeHi) out.push_back('\n');
                continue;
            }
            const size_t rs = r.plainOffset;
            const size_t re = rs + r.text.size();
            if (re <= rangeLo || rs >= rangeHi) continue;
            const size_t lo = std::max(rangeLo, rs) - rs;
            const size_t hi = std::min(rangeHi, re) - rs;
            if (lo >= hi) continue;
            std::string piece = r.text.substr(lo, hi - lo);
            const bool whole = (lo == 0 && hi == r.text.size());
            if (r.flags & MarkdownUIData::FlagImage) {
                out += "![" + piece + "](" + r.href + ")";
                continue;
            }
            if (r.flags & MarkdownUIData::FlagCode) {
                piece = "`" + piece + "`";
            } else {
                if (r.flags & MarkdownUIData::FlagStrike) piece = "~~" + piece + "~~";
                if (r.flags & MarkdownUIData::FlagBold) piece = "**" + piece + "**";
                if (r.flags & MarkdownUIData::FlagItalic) piece = "*" + piece + "*";
            }
            if (r.flags & MarkdownUIData::FlagLink)
                piece = "[" + piece + "](" + r.href + ")";
            (void)whole;
            (void)d;
            out += piece;
        }
        return out;
    }

} // namespace

std::string MarkdownUI::hoveredLink() const {
    return data_ ? data_->hoverHref : std::string();
}

void MarkdownUI::SetCopyMode(CopyMode mode) {
    if (rejectIfMovedFrom(__func__)) return;
    if (data_) data_->copyMode = mode;
}

CopyMode MarkdownUI::copyMode() const {
    return data_ ? data_->copyMode : CopyMode::PlainText;
}

void MarkdownUI::SetOnCopied(std::function<void(const std::string&)> cb) {
    if (rejectIfMovedFrom(__func__)) return;
    if (data_) data_->onCopied = std::move(cb);
}

bool MarkdownUI::Copy() const {
    if (!data_) return false;
    MarkdownUIData& d = *data_;
    if (d.flatText.empty()) return false;
    Window* w = const_cast<MarkdownUI*>(this)->window();
    if (!w) return false;

    size_t lo = 0, hi = d.flatText.size();
    if (d.selAnchor != d.selCaret) {
        lo = std::min(d.selAnchor, d.selCaret);
        hi = std::min(std::max(d.selAnchor, d.selCaret), d.flatText.size());
    }
    std::string text;
    if (d.copyMode == CopyMode::PlainText) {
        text = d.flatText.substr(lo, hi - lo);
    } else {
        if (d.layouts.empty()) {
            if (doc_) {
                const float aw = (doc_->width() > 0.0f) ? doc_->width() : width();
                doc_->EnsureLayout(aw);
            }
        }
        for (const auto& bl : d.layouts) {
            const auto& b = d.blocks[static_cast<size_t>(bl.blockIndex)];
            if (b.flatEnd <= lo || b.flatStart >= hi) continue;
            const bool wholeBlock = (lo <= b.flatStart && hi >= b.flatEnd);
            if (wholeBlock) {
                if (!text.empty() && text.back() != '\n') text.push_back('\n');
                text += b.rawSource;
                continue;
            }
            const size_t localLo = (lo > b.flatStart) ? lo - b.flatStart : 0;
            const size_t localHi = std::min(hi - b.flatStart, b.plain.size());
            if (!text.empty() && text.back() != '\n') text.push_back('\n');
            if (b.kind == BlockKind::Code || b.kind == BlockKind::Html) {
                text += b.plain.substr(localLo, localHi - localLo);
            } else if (b.kind == BlockKind::Table) {
                for (const auto& row : b.rows) {
                    for (const auto& cell : row) {
                        const size_t cs = cell.plainOffset;
                        const size_t ce = cs + cell.plain.size();
                        if (ce <= localLo || cs >= localHi) continue;
                        const size_t clo = std::max(localLo, cs) - cs;
                        const size_t chi = std::min(localHi, ce) - cs;
                        text += InlineMarkdownForRange(d, cell.runs, clo, chi);
                        if (&cell != &row.back()) text += " | ";
                    }
                    if (&row != &b.rows.back()) text.push_back('\n');
                }
            } else if (b.kind == BlockKind::List) {
                const size_t prefix = b.markerPrefix.size();
                if (localLo < prefix) {
                    text += b.markerPrefix.substr(localLo, std::min(prefix, localHi) - localLo);
                }
                if (localHi > prefix) {
                    const size_t rlo = localLo > prefix ? localLo - prefix : 0;
                    const size_t rhi = localHi - prefix;
                    text += InlineMarkdownForRange(d, b.runs, rlo, rhi);
                }
            } else {
                text += InlineMarkdownForRange(d, b.runs, localLo, localHi);
            }
        }
    }
    w->SetClipboardText(text);
    if (d.onCopied) d.onCopied(text);
    return true;
}

void MarkdownUI::SetOnLinkClick(std::function<void(std::string)> cb) {
    if (rejectIfMovedFrom(__func__)) return;
    if (data_) data_->onLinkClick = std::move(cb);
}

void MarkdownUI::SetOnScrollTop(std::function<void()> cb) {
    if (rejectIfMovedFrom(__func__)) return;
    if (data_) data_->onScrollTop = std::move(cb);
}

void MarkdownUI::SetOnScrollBottom(std::function<void()> cb) {
    if (rejectIfMovedFrom(__func__)) return;
    if (data_) data_->onScrollBottom = std::move(cb);
}

void MarkdownUI::SetScrollY(float y) {
    if (rejectIfMovedFrom(__func__)) return;
    ScrollView::SetScrollY(y);
    // Detect edge transitions immediately for programmatic calls.
    if (data_) {
        const float maxY = maxScrollY();
        const float cur = Clampf(ScrollView::scrollY(), 0.0f, maxY);
        const bool atTop = (cur <= 0.5f);
        const bool atBottom = (maxY > 0.0f && cur >= maxY - 0.5f);
        if (atTop && !data_->wasAtTop && data_->onScrollTop) data_->onScrollTop();
        if (atBottom && !data_->wasAtBottom && data_->onScrollBottom) data_->onScrollBottom();
        data_->wasAtTop = atTop;
        data_->wasAtBottom = atBottom;
    }
}

float MarkdownUI::scrollY() const {
    return ScrollView::scrollY();
}

float MarkdownUI::contentHeight() const {
    if (!data_) return 0.0f;
    if (doc_) {
        const float aw = (doc_->width() > 0.0f) ? doc_->width() : std::max(0.0f, width());
        if (aw > 0.0f) doc_->EnsureLayout(aw);
    }
    return data_->contentHeight;
}

float MarkdownUI::contentWidth() const {
    return data_ ? data_->contentWidth : 0.0f;
}

bool MarkdownUI::ScrollToAnchor(const std::string& id) {
    if (!data_ || id.empty()) return false;
    if (doc_) {
        const float aw = (doc_->width() > 0.0f) ? doc_->width() : std::max(0.0f, width());
        if (aw > 0.0f) doc_->EnsureLayout(aw);
    }
    auto it = data_->anchors.find(id);
    if (it == data_->anchors.end()) {
        const std::string slug = SlugifyHeading(id);
        it = data_->anchors.find(slug);
        if (it == data_->anchors.end()) {
            const std::string lower = LowerAscii(id);
            for (const auto& kv : data_->anchors) {
                if (LowerAscii(kv.first) == lower) { it = data_->anchors.find(kv.first); break; }
            }
        }
    }
    if (it == data_->anchors.end()) return false;
    const size_t bi = it->second;
    if (bi >= data_->layouts.size()) return false;
    const float target = std::max(0.0f, data_->layouts[bi].y - 8.0f);
    SetScrollY(target);
    return true;
}

void MarkdownUI::ApplyTheme(const Theme& theme) {
    if (!data_) return;
    if (!data_->styleOverridden) {
        data_->style = MarkdownUIStyle::FromTheme(theme);
        data_->styleRev++;
        data_->layoutValid = false;
        if (doc_) doc_->InvalidateContent();
    }
    RequestWindowRedraw();
}

void MarkdownUI::SetEnabled(bool enabled) {
    if (rejectIfMovedFrom(__func__)) return;
    ScrollView::SetEnabled(enabled);
    if (!enabled) {
        if (data_) {
            data_->dragging = false;
            data_->hoverBlock = -1;
            data_->hoverHref.clear();
        }
    }
    if (doc_) doc_->SetEnabled(enabled);
    RequestWindowRedraw();
}

void MarkdownUI::DoLayout() {
    ScrollView::DoLayout();
    if (data_) {
        const float maxY = maxScrollY();
        const float cur = Clampf(effectiveScrollY(), 0.0f, maxY);
        const bool atTop = (cur <= 0.5f);
        const bool atBottom = (maxY > 0.0f && cur >= maxY - 0.5f);
        if (atTop && !data_->wasAtTop && data_->onScrollTop) data_->onScrollTop();
        if (atBottom && !data_->wasAtBottom && data_->onScrollBottom) data_->onScrollBottom();
        data_->wasAtTop = atTop;
        data_->wasAtBottom = atBottom;
    }
}

void MarkdownUI::Paint(FrameCollector& fc) const {
    if (!data_) { ScrollView::Paint(fc); return; }
    const Theme& th = fc.GetTheme();
    const bool focused = showsFocusRing(th);
    if (width() > 0.0f && height() > 0.0f) {
        if (data_->style.backgroundColor.a > 0.0f)
            fc.AddFlatRect(x(), y(), width(), height(), data_->style.backgroundColor);
        if (focused) {
            Color4f ring = FocusRingColor(th);
            ring.a *= 0.55f;
            const float t = th.focusRing.width;
            fc.AddFlatRect(x(), y(), width(), t, ring);
            fc.AddFlatRect(x(), y() + height() - t, width(), t, ring);
            fc.AddFlatRect(x(), y(), t, height(), ring);
            fc.AddFlatRect(x() + width() - t, y(), t, height(), ring);
        }
    }
    ScrollView::Paint(fc);
}

namespace {
    struct HitPoint { float lx = 0.0f, ly = 0.0f; };
}

Cursor MarkdownUI::cursorAt(float x, float y) const {
    if (!data_ || !isEnabled()) return Cursor::Arrow;
    if (!doc_) return Cursor::Text;
    const float aw = (doc_->width() > 0.0f) ? doc_->width() : contentAvailableW();
    doc_->EnsureLayout(aw);
    const float lx = x - contentLeft();
    const float ly = y - contentTop() + effectiveScrollY();
    bool blank = false;
    const size_t flat = doc_->HitTestFlat(lx, ly, &blank);
    std::string href;
    if (!blank && doc_->HitTestLinkAt(flat, &href, nullptr, nullptr) && !href.empty())
        return Cursor::Pointer;
    return Cursor::Text;
}

bool MarkdownUI::OnMousePress(MouseEvent& e) {
    if (!data_ || !isEnabled()) return false;
    if (e.button != MouseButton::Left) return false;
    if (doc_) {
        const float aw = (doc_->width() > 0.0f) ? doc_->width() : contentAvailableW();
        doc_->EnsureLayout(aw);
    }
    const HitPoint hp{ e.x - contentLeft(), e.y - contentTop() + effectiveScrollY() };

    if (ScrollView::OnMousePress(e)) return true;

    // Inner horizontal scrollbar drag?
    if (doc_) {
        int blockIdx = -1;
        bool onThumb = false;
        float grab = 0.0f;
        if (doc_->HScrollBarAt(hp.lx, hp.ly, blockIdx, onThumb, grab)) {
            data_->hDragBlock = blockIdx;
            data_->hDragThumb = onThumb;
            data_->hDragGrab = grab;
            // Track click jumps one page.
            if (!onThumb && blockIdx >= 0 && blockIdx < static_cast<int>(data_->layouts.size())) {
                const auto& bl = data_->layouts[static_cast<size_t>(blockIdx)];
                const float trackW = std::max(10.0f, bl.width - 2.0f * bl.padding);
                const float total = trackW + bl.maxHScroll;
                const float thumbW = std::max(20.0f, trackW * (trackW / total));
                const float t = Clampf((hp.lx - (bl.x + bl.padding) - thumbW * 0.5f)
                                       / std::max(1.0f, trackW - thumbW), 0.0f, 1.0f);
                doc_->ScrollBlockH(blockIdx, t * bl.maxHScroll);
                data_->hDragGrab = thumbW * 0.5f;
            }
            data_->pressConsumed = true;
            RequestWindowRedraw();
            return true;
        }
    }

    bool blank = false;
    size_t flat = doc_ ? doc_->HitTestFlat(hp.lx, hp.ly, &blank) : 0;

    // Double / triple click detection.
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const double nowMs = std::chrono::duration<double, std::milli>(now).count();
    if (nowMs - data_->lastClickTime <= 450.0
        && std::fabs(e.x - data_->lastClickX) <= 5.0f
        && std::fabs(e.y - data_->lastClickY) <= 5.0f) {
        data_->clickCount = std::min(data_->clickCount + 1, 3);
    } else {
        data_->clickCount = 1;
    }
    data_->lastClickTime = nowMs;
    data_->lastClickX = e.x;
    data_->lastClickY = e.y;

    if (data_->selectable) {
        const std::string& ft = data_->flatText;
        if (data_->clickCount == 2 && !ft.empty() && !blank) {
            size_t p = std::min(flat, ft.size());
            if (p == ft.size()) p = PrevCharPos(ft, p);
            size_t len = 1;
            const unsigned cp = DecodeUtf8(ft, p, len);
            size_t lo = p, hi = p + len;
            if (IsWordCp(cp)) {
                while (lo > 0) {
                    const size_t pp = PrevCharPos(ft, lo);
                    size_t l2 = 1;
                    const unsigned c2 = DecodeUtf8(ft, pp, l2);
                    if (!IsWordCp(c2)) break;
                    lo = pp;
                }
                while (hi < ft.size()) {
                    size_t l2 = 1;
                    const unsigned c2 = DecodeUtf8(ft, hi, l2);
                    if (!IsWordCp(c2)) break;
                    hi += l2;
                }
            }
            data_->selAnchor = lo;
            data_->selCaret = hi;
            data_->dragging = false;
            data_->pressConsumed = true;
            RequestWindowRedraw();
            if (doc_) doc_->RequestWindowRedraw();
            return true;
        }
        if (data_->clickCount >= 3 && !blank) {
            // Select the whole block containing this offset.
            size_t lo = flat, hi = flat;
            for (const auto& bl : data_->layouts) {
                if (flat >= bl.flatStart && flat <= bl.flatEnd) {
                    lo = bl.flatStart;
                    hi = bl.flatEnd;
                    break;
                }
            }
            data_->selAnchor = lo;
            data_->selCaret = hi;
            data_->dragging = false;
            data_->pressConsumed = true;
            data_->clickCount = 0;
            RequestWindowRedraw();
            if (doc_) doc_->RequestWindowRedraw();
            return true;
        }
    }

    // Link click takes precedence over starting a selection.
    if (!blank && doc_) {
        std::string href;
        if (doc_->HitTestLinkAt(flat, &href, nullptr, nullptr) && !href.empty()) {
            if (data_->onLinkClick) data_->onLinkClick(href);
            data_->pressConsumed = true;
            data_->dragging = false;
            RequestWindowRedraw();
            return true;
        }
    }

    if (blank || !data_->selectable) {
        data_->selAnchor = 0;
        data_->selCaret = 0;
        data_->dragging = false;
        data_->pressConsumed = true;
        RequestWindowRedraw();
        if (doc_) doc_->RequestWindowRedraw();
        return true;
    }

    data_->selAnchor = flat;
    data_->selCaret = flat;
    data_->dragging = true;
    data_->pressConsumed = true;
    RequestWindowRedraw();
    if (doc_) doc_->RequestWindowRedraw();
    return true;
}

bool MarkdownUI::OnMouseMove(MouseEvent& e) {
    if (!data_ || !isEnabled()) return false;
    if (ScrollView::OnMouseMove(e)) return true;
    if (data_->hDragBlock >= 0 && doc_) {
        const HitPoint hp{ e.x - contentLeft(), e.y - contentTop() + effectiveScrollY() };
        const auto& bl = data_->layouts[static_cast<size_t>(data_->hDragBlock)];
        const float trackX = bl.x + bl.padding;
        const float trackW = std::max(10.0f, bl.width - 2.0f * bl.padding);
        const float total = trackW + bl.maxHScroll;
        const float thumbW = std::max(20.0f, trackW * (trackW / total));
        const float travel = std::max(1.0f, trackW - thumbW);
        const float t = Clampf((hp.lx - trackX - data_->hDragGrab) / travel, 0.0f, 1.0f);
        doc_->ScrollBlockH(data_->hDragBlock, t * bl.maxHScroll);
        RequestWindowRedraw();
        if (doc_) doc_->RequestWindowRedraw();
        e.accept();
        return true;
    }
    if (!doc_) return false;
    const float aw = (doc_->width() > 0.0f) ? doc_->width() : contentAvailableW();
    doc_->EnsureLayout(aw);
    const HitPoint hp{ e.x - contentLeft(), e.y - contentTop() + effectiveScrollY() };

    if (data_->dragging && data_->selectable) {
        bool blank = false;
        size_t flat = doc_->HitTestFlat(hp.lx, hp.ly, &blank);
        if (flat != data_->selCaret) {
            data_->selCaret = flat;
            RequestWindowRedraw();
            doc_->RequestWindowRedraw();
        }
        e.accept();
        return true;
    }

    // Hover link detection.
    bool blank = false;
    const size_t flat = doc_->HitTestFlat(hp.lx, hp.ly, &blank);
    std::string href;
    int hoverBlock = -1;
    if (!blank && doc_->HitTestLinkAt(flat, &href, nullptr, nullptr) && !href.empty()) {
        for (const auto& bl : data_->layouts) {
            if (flat >= bl.flatStart && flat <= bl.flatEnd) { hoverBlock = bl.blockIndex; break; }
        }
    }
    if (href != data_->hoverHref || hoverBlock != data_->hoverBlock) {
        data_->hoverHref = href;
        data_->hoverBlock = href.empty() ? -1 : hoverBlock;
        SetCursor(href.empty() ? Cursor::Text : Cursor::Pointer);
        RequestWindowRedraw();
        if (doc_) doc_->RequestWindowRedraw();
    }
    return false;
}

bool MarkdownUI::OnMouseRelease(MouseEvent& e) {
    if (!data_) return false;
    if (e.button != MouseButton::Left) return false;
    if (ScrollView::OnMouseRelease(e)) {
        data_->pressConsumed = false;
        data_->dragging = false;
        return true;
    }
    const bool consumed = data_->pressConsumed || data_->dragging || data_->hDragBlock >= 0;
    data_->pressConsumed = false;
    data_->dragging = false;
    data_->hDragBlock = -1;
    data_->hDragThumb = false;
    if (consumed) e.accept();
    return consumed;
}

void MarkdownUI::OnMouseLeave() {
    if (!data_) return;
    if (!data_->hoverHref.empty()) {
        data_->hoverHref.clear();
        data_->hoverBlock = -1;
        SetCursor(Cursor::Text);
        RequestWindowRedraw();
        if (doc_) doc_->RequestWindowRedraw();
    }
}

bool MarkdownUI::OnMouseWheel(MouseEvent& e) {
    if (!data_ || !isEnabled()) return true; // consume without scrolling while disabled
    if (doc_ && hasModifier(e.modifiers, KeyboardModifiers::Shift)) {
        const float aw = (doc_->width() > 0.0f) ? doc_->width() : contentAvailableW();
        doc_->EnsureLayout(aw);
        const HitPoint hp{ e.x - contentLeft(), e.y - contentTop() + effectiveScrollY() };
        for (const auto& bl : data_->layouts) {
            if (bl.maxHScroll <= 0.0f) continue;
            if (hp.ly < bl.y || hp.ly >= bl.y + bl.height) continue;
            if (hp.lx < bl.x || hp.lx > bl.x + bl.width) continue;
            const float delta = static_cast<float>(e.wheelDelta) / 120.0f * 40.0f;
            const float before = bl.hScroll;
            doc_->ScrollBlockH(bl.blockIndex, before - delta);
            const float after = data_->layouts[static_cast<size_t>(bl.blockIndex)].hScroll;
            if (after != before) {
                RequestWindowRedraw();
                doc_->RequestWindowRedraw();
                e.accept();
                return true;
            }
            break;
        }
    }
    const bool changed = ScrollView::OnMouseWheel(e);
    if (changed) {
        RequestWindowRedraw();
        if (doc_) doc_->RequestWindowRedraw();
        if (data_ && (data_->onScrollTop || data_->onScrollBottom)) {
            const float maxY = maxScrollY();
            const float cur = Clampf(ScrollView::scrollY(), 0.0f, maxY);
            const bool atTop = (cur <= 0.5f);
            const bool atBottom = (maxY > 0.0f && cur >= maxY - 0.5f);
            if (atTop && !data_->wasAtTop && data_->onScrollTop) data_->onScrollTop();
            if (atBottom && !data_->wasAtBottom && data_->onScrollBottom) data_->onScrollBottom();
            data_->wasAtTop = atTop;
            data_->wasAtBottom = atBottom;
        }
    }
    return changed;
}

bool MarkdownUI::OnKeyPress(KeyEvent& e) {
    if (!data_ || !isEnabled()) return false;
    const bool ctrl = hasModifier(e.modifiers, KeyboardModifiers::Control);
    if (ctrl && e.key == Key::A) {
        SelectAll();
        e.accept();
        return true;
    }
    if (ctrl && e.key == Key::C) {
        Copy();
        e.accept();
        return true;
    }
    switch (e.key) {
    case Key::Escape:
        if (hasSelection()) { ClearSelection(); e.accept(); return true; }
        return false;
    case Key::PageUp:
    case Key::PageDown: {
        if (doc_) {
            const float aw = (doc_->width() > 0.0f) ? doc_->width() : contentAvailableW();
            doc_->EnsureLayout(aw);
        }
        const float maxY = std::max(maxScrollY(), std::max(0.0f, contentHeight() - height()));
        const float page = std::max(40.0f, (height() > 0.0f ? height() : 300.0f) * 0.9f);
        const float dir = (e.key == Key::PageUp) ? -1.0f : 1.0f;
        SetScrollY(Clampf(ScrollView::scrollY() + dir * page, 0.0f, maxY));
        RequestWindowRedraw();
        if (doc_) doc_->RequestWindowRedraw();
        e.accept();
        return true;
    }
    case Key::Home:
        SetScrollY(0.0f);
        RequestWindowRedraw();
        if (doc_) doc_->RequestWindowRedraw();
        e.accept();
        return true;
    case Key::End: {
        if (doc_) {
            const float aw = (doc_->width() > 0.0f) ? doc_->width() : contentAvailableW();
            doc_->EnsureLayout(aw);
        }
        const float maxY = std::max(maxScrollY(), std::max(0.0f, contentHeight() - height()));
        SetScrollY(maxY);
        RequestWindowRedraw();
        if (doc_) doc_->RequestWindowRedraw();
        e.accept();
        return true;
    }
    case Key::UpArrow:
    case Key::DownArrow:
    case Key::LeftArrow:
    case Key::RightArrow: {
        float dy = 0.0f, dx = 0.0f;
        if (e.key == Key::UpArrow) dy = -48.0f;
        else if (e.key == Key::DownArrow) dy = 48.0f;
        else if (e.key == Key::LeftArrow) dx = -40.0f;
        else dx = 40.0f;
        if (dy != 0.0f) {
            if (doc_) {
                const float aw = (doc_->width() > 0.0f) ? doc_->width() : contentAvailableW();
                doc_->EnsureLayout(aw);
            }
            const float maxY = std::max(maxScrollY(), std::max(0.0f, contentHeight() - height()));
            SetScrollY(Clampf(ScrollView::scrollY() + dy, 0.0f, maxY));
            RequestWindowRedraw();
            if (doc_) doc_->RequestWindowRedraw();
        } else if (doc_) {
            const float aw = (doc_->width() > 0.0f) ? doc_->width() : contentAvailableW();
            doc_->EnsureLayout(aw);
            // Move the first horizontally scrollable block.
            for (auto& bl : data_->layouts) {
                if (bl.maxHScroll > 0.0f) {
                    doc_->ScrollBlockH(bl.blockIndex, bl.hScroll + dx);
                    RequestWindowRedraw();
                    doc_->RequestWindowRedraw();
                    break;
                }
            }
        }
        e.accept();
        return true;
    }
    default:
        break;
    }
    return false;
}

void MarkdownUI::OnFocusOut() {
    // Selection persists across focus loss; only transient drag state is cleared.
    if (data_) data_->dragging = false;
}

bool MarkdownUI::OnTouchBegin(TouchEvent& e) {
    if (!isEnabled()) { e.accept(); return true; }
    return ScrollView::OnTouchBegin(e);
}

bool MarkdownUI::OnTouchUpdate(TouchEvent& e) {
    if (!isEnabled()) { e.accept(); return true; }
    return ScrollView::OnTouchUpdate(e);
}

bool MarkdownUI::OnTouchEnd(TouchEvent& e) {
    if (!isEnabled()) { e.accept(); return true; }
    return ScrollView::OnTouchEnd(e);
}

bool MarkdownUI::OnTouchCancel(TouchEvent& e) {
    return ScrollView::OnTouchCancel(e);
}

MarkdownUI::DocumentStats MarkdownUI::documentStats() const {
    return data_ ? data_->stats : DocumentStats{};
}

MarkdownUI::ImageStats MarkdownUI::imageStats() const {
    ImageStats s;
    if (!data_) return s;
    for (const auto& j : data_->jobOrder) {
        ++s.total;
        const int st = j->state.load(std::memory_order_acquire);
        if (st == 0 || st == 1) ++s.pending;
        else if (st == 2) ++s.loaded;
        else ++s.failed;
    }
    return s;
}

int MarkdownUI::parseCount() const { return data_ ? data_->parseCount : 0; }
int MarkdownUI::layoutCount() const { return data_ ? data_->layoutCount : 0; }

int MarkdownUI::blockCount() const {
    if (!data_) return 0;
    if (doc_) {
        const float aw = (doc_->width() > 0.0f) ? doc_->width() : std::max(0.0f, width());
        if (aw > 0.0f) doc_->EnsureLayout(aw);
    }
    return static_cast<int>(data_->layouts.size());
}

bool MarkdownUI::blockBounds(int index, float& outX, float& outY, float& outW, float& outH) const {
    if (!data_) return false;
    if (doc_) {
        const float aw = (doc_->width() > 0.0f) ? doc_->width() : std::max(0.0f, width());
        if (aw > 0.0f) doc_->EnsureLayout(aw);
    }
    if (index < 0 || index >= static_cast<int>(data_->layouts.size())) return false;
    const auto& bl = data_->layouts[static_cast<size_t>(index)];
    outX = bl.x; outY = bl.y; outW = bl.width; outH = bl.height;
    return true;
}

std::string MarkdownUI::SlugifyHeading(const std::string& text) {
    std::string out;
    bool lastDash = false;
    size_t i = 0;
    while (i < text.size()) {
        size_t len = 1;
        const unsigned cp = DecodeUtf8(text, i, len);
        if (cp < 128u) {
            const char c = static_cast<char>(cp);
            if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')) {
                out.push_back(c);
                lastDash = false;
            } else if (c >= 'A' && c <= 'Z') {
                out.push_back(static_cast<char>(c - 'A' + 'a'));
                lastDash = false;
            } else if (c == ' ' || c == '-' || c == '_' || c == '\t') {
                if (!out.empty() && !lastDash) { out.push_back('-'); lastDash = true; }
            }
        } else {
            out.append(text, i, len);
            lastDash = false;
        }
        i += len;
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out;
}

} // namespace Kit
