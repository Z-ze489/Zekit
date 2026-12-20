// ZeSvgCodec.cpp
// SVG decoder built on a vendored nanosvg + nanosvgrast.
//
// Security model: every input passes through a small, bounded XML/CSS
// sanitizer and validator before nanosvg sees it. The sanitizer strips
// scripts, embedded/external resources, entity declarations and unsafe
// attributes, enforces nesting/use/numeric/complexity limits, and resolves
// currentColor to the caller-supplied tint. nanosvg then only ever parses a
// well-formed subset with bounded numbers.

#include "ZeImageCodec.h"
#include "include/ZeLog.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wfloat-equal"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif
#define NANOSVG_IMPLEMENTATION
#define NANOSVGRAST_IMPLEMENTATION
#include "../third_party/nanosvg/nanosvg.h"
#include "../third_party/nanosvg/nanosvgrast.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace Kit {
namespace detail {

namespace {

constexpr std::size_t kMaxSourceBytes = 4u * 1024u * 1024u;
constexpr double kMaxDimension = 16384.0;
constexpr double kMaxNumberMagnitude = 1e9;
constexpr uint64_t kPixelBudget = 4096ull * 4096ull;
constexpr int kMaxSvgNesting = 32;
constexpr int kMaxElementDepth = 64;
constexpr int kMaxUseDepth = 16;
constexpr uint32_t kMaxPathNumbers = 4096;
constexpr uint32_t kMaxTotalNumbers = 16384;
constexpr std::size_t kMaxElements = 100000;
constexpr std::size_t kMaxCleanBytes = 8u * 1024u * 1024u;
constexpr double kMaxScaledCoordinate = 8192.0;
constexpr double kMaxScaledStroke = 4096.0;
constexpr long long kWatchdogMs = 3000;

inline char LowerAscii(char c) {
    return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
}

bool IEquals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (LowerAscii(a[i]) != LowerAscii(b[i])) return false;
    }
    return true;
}

bool StartsWithI(std::string_view s, std::string_view prefix) {
    return s.size() >= prefix.size() && IEquals(s.substr(0, prefix.size()), prefix);
}

std::string_view TrimView(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\n' ||
                     s[a] == '\r' || s[a] == '\f' || s[a] == '\v')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\n' ||
                     s[b - 1] == '\r' || s[b - 1] == '\f' || s[b - 1] == '\v')) --b;
    return s.substr(a, b - a);
}

std::string TrimCopy(std::string_view s) {
    return std::string(TrimView(s));
}

bool IsSpaceChar(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

bool IsValidName(std::string_view s, bool allowColon) {
    if (s.empty()) return false;
    for (char c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        const bool ok = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') ||
                        (u >= '0' && u <= '9') || c == '_' || c == '-' || c == '.' ||
                        (allowColon && c == ':');
        if (!ok) return false;
    }
    return true;
}

std::size_t FindCaseInsensitive(std::string_view hay, std::size_t from, std::string_view needle) {
    if (needle.empty() || hay.size() < needle.size()) return std::string_view::npos;
    for (std::size_t i = from; i + needle.size() <= hay.size(); ++i) {
        bool ok = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (LowerAscii(hay[i + j]) != LowerAscii(needle[j])) { ok = false; break; }
        }
        if (ok) return i;
    }
    return std::string_view::npos;
}

bool IsNumericAttr(std::string_view name) {
    static const char* const kNames[] = {
        "width", "height", "x", "y", "x1", "y1", "x2", "y2",
        "cx", "cy", "r", "rx", "ry", "d", "points", "viewBox",
        "transform", "gradientTransform", "stroke-width",
        "stroke-dasharray", "stroke-dashoffset", "font-size", "offset",
        "opacity", "fill-opacity", "stroke-opacity", "stop-opacity",
        "miterlimit", "markerWidth", "markerHeight", "refX", "refY"
    };
    for (const char* n : kNames) {
        if (IEquals(name, n)) return true;
    }
    return false;
}

void ReplaceCurrentColor(std::string& value, const std::string& hex) {
    static const char* kWord = "currentcolor";
    for (std::size_t i = 0; i + 12 <= value.size();) {
        bool match = true;
        for (std::size_t j = 0; j < 12; ++j) {
            if (LowerAscii(value[i + j]) != kWord[j]) { match = false; break; }
        }
        if (match) {
            value.replace(i, 12, hex);
            i += hex.size();
        } else {
            ++i;
        }
    }
}

std::string EscapeAttrValue(std::string_view v) {
    std::string out;
    out.reserve(v.size());
    for (char c : v) {
        if (c == '\0') out.push_back(' ');
        else if (c == '"') out += "&quot;";
        else if (c == '>') out += "&gt;";
        else if (c == '<') out += "&lt;";
        else out.push_back(c);
    }
    return out;
}

// Reject a hard limit and emit the required category warning.
bool RejectLimit(std::string& err, const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    ZEKIT_LOGW("image", "svg rejected: %s", buf);
    err = buf;
    return false;
}

bool RejectMalformed(std::string& err, const char* msg) {
    err = msg;
    return false;
}

struct SvgHeader {
    bool hasRoot = false;
    bool rootSelfClosing = false;
    bool hasViewBox = false;
    double vbX = 0.0, vbY = 0.0, vbW = 0.0, vbH = 0.0;
    double declW = 0.0, declH = 0.0;
    double baseW = 256.0, baseH = 256.0;
};

struct Attr {
    std::string name;
    std::string value;
};

struct ParsedTag {
    bool isClose = false;
    bool selfClosing = false;
    std::string name;
    std::vector<Attr> attrs;
};

// Locate the '>' that closes a tag, honoring single/double quotes.
bool FindTagEnd(std::string_view raw, std::size_t lt, std::size_t& gt) {
    char quote = 0;
    for (std::size_t i = lt + 1; i < raw.size(); ++i) {
        const char c = raw[i];
        if (quote) {
            if (c == quote) quote = 0;
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '>') {
            gt = i;
            return true;
        }
    }
    return false;
}

bool ParseTag(std::string_view raw, std::size_t lt, std::size_t gt, ParsedTag& out, std::string& err) {
    out = ParsedTag{};
    const std::size_t end = gt; // exclusive, points at '>'
    std::size_t i = lt + 1;
    auto skipWs = [&]() {
        while (i < end && IsSpaceChar(raw[i])) ++i;
    };
    skipWs();
    if (i >= end) return RejectMalformed(err, "svg: empty tag");

    if (raw[i] == '/') {
        out.isClose = true;
        ++i;
        skipWs();
    }

    // Trailing '/' marks a self-closing element.
    std::size_t contentEnd = end;
    while (contentEnd > lt + 1 && IsSpaceChar(raw[contentEnd - 1])) --contentEnd;
    if (!out.isClose && contentEnd > lt + 1 && raw[contentEnd - 1] == '/') {
        out.selfClosing = true;
    }

    const std::size_t nameStart = i;
    while (i < end && !IsSpaceChar(raw[i]) && raw[i] != '/' && raw[i] != '=') ++i;
    if (i == nameStart) return RejectMalformed(err, "svg: empty tag name");
    out.name.assign(raw.substr(nameStart, i - nameStart));
    if (!IsValidName(out.name, true)) return RejectMalformed(err, "svg: invalid tag name");

    while (i < contentEnd) {
        while (i < contentEnd && IsSpaceChar(raw[i])) ++i;
        if (i >= contentEnd) break;
        if (raw[i] == '/' ) { ++i; continue; }

        const std::size_t anStart = i;
        while (i < contentEnd && !IsSpaceChar(raw[i]) && raw[i] != '=' && raw[i] != '/') ++i;
        if (i == anStart) { ++i; continue; }
        std::string an(raw.substr(anStart, i - anStart));
        if (!IsValidName(an, true)) return RejectMalformed(err, "svg: invalid attribute name");

        while (i < contentEnd && IsSpaceChar(raw[i])) ++i;
        std::string av;
        if (i < contentEnd && raw[i] == '=') {
            ++i;
            while (i < contentEnd && IsSpaceChar(raw[i])) ++i;
            if (i < contentEnd && (raw[i] == '"' || raw[i] == '\'')) {
                const char q = raw[i++];
                const std::size_t vStart = i;
                while (i < contentEnd && raw[i] != q) ++i;
                if (i >= contentEnd) return RejectMalformed(err, "svg: unterminated attribute quote");
                av.assign(raw.substr(vStart, i - vStart));
                ++i;
            } else {
                const std::size_t vStart = i;
                while (i < contentEnd && !IsSpaceChar(raw[i]) && raw[i] != '/') ++i;
                av.assign(raw.substr(vStart, i - vStart));
            }
        }
        out.attrs.push_back(Attr{ std::move(an), std::move(av) });
    }
    return true;
}

// Scan numeric tokens in a geometry/CSS value. Rejects NaN, inf and values
// with magnitude >= 1e9, and counts tokens so complexity bombs are bounded.
bool ScanNumericValue(std::string_view value, bool isPath, uint32_t& totalNumbers,
                      std::string& err) {
    const std::string tmp(value);
    const char* base = tmp.c_str();
    const std::size_t n = tmp.size();
    uint32_t localCount = 0;
    std::size_t i = 0;
    while (i < n) {
        const char c = base[i];
        const char lc = LowerAscii(c);
        // Word-form NaN / inf.
        if ((lc == 'n' || lc == 'i') &&
            ((lc == 'n' && i + 3 <= n && IEquals(std::string_view(base + i, 3), "nan")) ||
             (lc == 'i' && i + 3 <= n && IEquals(std::string_view(base + i, 3), "inf")))) {
            std::size_t wordLen = 3;
            if (lc == 'i' && i + 8 <= n && IEquals(std::string_view(base + i, 8), "infinity")) {
                wordLen = 8;
            }
            const bool leftOk = (i == 0) || !(std::isalnum(static_cast<unsigned char>(base[i - 1])));
            const bool rightOk = (i + wordLen >= n) ||
                !(std::isalnum(static_cast<unsigned char>(base[i + wordLen])));
            if (leftOk && rightOk) {
                return RejectLimit(err, "non-finite SVG number (nan/inf)");
            }
        }

        bool startsNumber = false;
        if (c >= '0' && c <= '9') startsNumber = true;
        else if ((c == '+' || c == '-' || c == '.') && i + 1 < n) {
            const char d = base[i + 1];
            if ((d >= '0' && d <= '9') || (c == '.' && d == '.')) startsNumber = true;
        }
        if (!startsNumber) { ++i; continue; }

        char* endp = nullptr;
        const double v = std::strtod(base + i, &endp);
        if (!endp || endp == base + i) { ++i; continue; }
        const std::size_t consumed = static_cast<std::size_t>(endp - (base + i));
        if (!std::isfinite(v) || std::fabs(v) >= kMaxNumberMagnitude) {
            return RejectLimit(err, "SVG numeric value out of range");
        }
        ++localCount;
        ++totalNumbers;
        if (isPath && localCount > kMaxPathNumbers) {
            return RejectLimit(err, "SVG path has too many coordinates");
        }
        if (totalNumbers > kMaxTotalNumbers) {
            return RejectLimit(err, "SVG has too many numeric tokens");
        }
        i += consumed;
    }
    return true;
}

std::string SanitizeCssFragment(std::string_view css, bool block);

// Strip @import/at-rules without blocks and neutralize external url(...).
std::string SanitizeCssFragment(std::string_view css, bool /*block*/) {
    std::string out;
    out.reserve(css.size());
    std::size_t i = 0;
    while (i < css.size()) {
        const char c = css[i];
        if (c == '\0') { out.push_back(' '); ++i; continue; }
        if (c == '<') { out.push_back(' '); ++i; continue; }
        // Remove @import ... ; and similar at-rule statements without a block.
        if (c == '@' && StartsWithI(css.substr(i), "@import")) {
            std::size_t j = i;
            while (j < css.size() && css[j] != ';' && css[j] != '}') ++j;
            if (j < css.size() && css[j] == ';') ++j;
            i = j;
            continue;
        }
        // Neutralize url(...) that does not target a local fragment.
        if ((c == 'u' || c == 'U') && i + 4 <= css.size() &&
            IEquals(css.substr(i, 4), "url(")) {
            std::size_t j = i + 4;
            while (j < css.size() && IsSpaceChar(css[j])) ++j;
            const bool local = (j < css.size() && css[j] == '#');
            if (!local) {
                out += "none";
                while (i < css.size() && css[i] != ')') ++i;
                if (i < css.size()) ++i;
                continue;
            }
        }
        out.push_back(c);
        ++i;
    }
    return out;
}

std::string SanitizeStyleAttribute(std::string_view value, const std::string& tintHex,
                                   uint32_t& totalNumbers, std::string& err, bool& ok) {
    std::string result;
    result.reserve(value.size());
    std::size_t start = 0;
    while (start <= value.size()) {
        std::size_t semi = value.find(';', start);
        if (semi == std::string_view::npos) semi = value.size();
        const std::string_view decl = value.substr(start, semi - start);
        const std::size_t colon = decl.find(':');
        if (colon != std::string_view::npos) {
            const std::string_view prop = TrimView(decl.substr(0, colon));
            const std::string_view val = TrimView(decl.substr(colon + 1));
            if (IsNumericAttr(prop)) {
                if (!ScanNumericValue(val, false, totalNumbers, err)) { ok = false; return {}; }
            }
            std::string v(val);
            ReplaceCurrentColor(v, tintHex);
            v = SanitizeCssFragment(v, false);
            if (!result.empty()) result.push_back(';');
            result.append(prop.data(), prop.size());
            result.push_back(':');
            result += v;
        } else if (!TrimView(decl).empty()) {
            // Unknown/broken declaration: keep only safe characters.
            std::string v(decl);
            v = SanitizeCssFragment(v, false);
            if (!result.empty()) result.push_back(';');
            result += v;
        }
        if (semi == value.size()) break;
        start = semi + 1;
    }
    return result;
}

bool ParseLength(std::string_view raw, double& outPx, bool& isPercent, std::string& err) {
    outPx = 0.0;
    isPercent = false;
    std::string_view s = TrimView(raw);
    if (s.empty()) return false;
    const std::string tmp(s);
    char* endp = nullptr;
    const double v = std::strtod(tmp.c_str(), &endp);
    if (!endp || endp == tmp.c_str()) return false;
    if (!std::isfinite(v) || std::fabs(v) >= kMaxNumberMagnitude) {
        return RejectLimit(err, "SVG dimension out of range");
    }
    std::string_view unit = TrimView(std::string_view(endp));
    double mult = 1.0;
    if (unit.empty() || IEquals(unit, "px")) mult = 1.0;
    else if (IEquals(unit, "pt")) mult = 96.0 / 72.0;
    else if (IEquals(unit, "pc")) mult = 16.0;
    else if (IEquals(unit, "mm")) mult = 96.0 / 25.4;
    else if (IEquals(unit, "cm")) mult = 96.0 / 2.54;
    else if (IEquals(unit, "in")) mult = 96.0;
    else if (IEquals(unit, "em")) mult = 16.0;
    else if (IEquals(unit, "ex")) mult = 8.0;
    else if (unit == "%") { isPercent = true; outPx = v; return true; }
    else return false;
    outPx = v * mult;
    if (!std::isfinite(outPx)) return RejectLimit(err, "SVG dimension out of range");
    return true;
}

bool ParseViewBox(std::string_view raw, SvgHeader& hdr, std::string& err) {
    const std::string tmp(TrimView(raw));
    const char* p = tmp.c_str();
    double vals[4] = {0, 0, 0, 0};
    int n = 0;
    while (*p && n < 4) {
        while (*p && (IsSpaceChar(*p) || *p == ',')) ++p;
        if (!*p) break;
        char* endp = nullptr;
        const double v = std::strtod(p, &endp);
        if (!endp || endp == p) return RejectMalformed(err, "svg: malformed viewBox");
        if (!std::isfinite(v) || std::fabs(v) >= kMaxNumberMagnitude) {
            return RejectLimit(err, "SVG viewBox number out of range");
        }
        vals[n++] = v;
        p = endp;
    }
    while (*p && (IsSpaceChar(*p) || *p == ',')) ++p;
    if (n != 4 || *p != '\0') return RejectMalformed(err, "svg: malformed viewBox");
    if (!(vals[2] > 0.0) || !(vals[3] > 0.0)) {
        return RejectLimit(err, "SVG viewBox has non-positive size");
    }
    if (vals[2] > kMaxDimension || vals[3] > kMaxDimension) {
        return RejectLimit(err, "SVG viewBox exceeds 16384");
    }
    hdr.hasViewBox = true;
    hdr.vbX = vals[0];
    hdr.vbY = vals[1];
    hdr.vbW = vals[2];
    hdr.vbH = vals[3];
    return true;
}

struct SanitizeOutcome {
    std::string clean;
    SvgHeader header;
};

bool SanitizeSvg(const uint8_t* data, std::size_t size, const Color4f& tint,
                 SanitizeOutcome& out, std::string& err) {
    if (!data || size == 0) return RejectMalformed(err, "empty svg");
    if (size > kMaxSourceBytes) {
        return RejectLimit(err, "SVG source exceeds 4 MB");
    }

    char tbuf[16];
    auto clampByte = [](float v) { return int(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    std::snprintf(tbuf, sizeof(tbuf), "#%02x%02x%02x",
                  clampByte(tint.r), clampByte(tint.g), clampByte(tint.b));
    const std::string tintHex(tbuf);

    std::string_view raw(reinterpret_cast<const char*>(data), size);
    std::size_t pos = 0;
    if (size >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) pos = 3;
    if (size >= 2 && ((data[0] == 0xFF && data[1] == 0xFE) ||
                      (data[0] == 0xFE && data[1] == 0xFF))) {
        return RejectMalformed(err, "svg: UTF-16 input is not supported");
    }

    SanitizeOutcome result;
    std::string& clean = result.clean;
    clean.reserve(std::min<std::size_t>(size + 64, kMaxCleanBytes));

    struct StackEntry {
        std::string tag;
        std::string id;
        bool isSvg = false;
    };
    std::vector<StackEntry> stack;
    std::unordered_map<std::string, std::vector<std::string>> useEdges;
    useEdges["$root"];
    int svgDepth = 0;
    uint32_t totalNumbers = 0;
    std::size_t numElements = 0;
    bool hasRoot = false;

    auto failLimit = [&](const std::string& msg) {
        err = msg;
        ZEKIT_LOGW("image", "svg rejected: %s", msg.c_str());
        return false;
    };
    auto failMalformed = [&](const char* msg) {
        err = msg;
        return false;
    };
    auto appendClean = [&](std::string_view s) -> bool {
        if (clean.size() + s.size() > kMaxCleanBytes) {
            if (!failLimit("SVG sanitized size exceeds 8 MB")) return false;
        }
        clean.append(s.data(), s.size());
        return true;
    };

    auto isSvgTag = [](const std::string& n) { return IEquals(n, "svg"); };
    auto isStrippedTag = [](const std::string& n) {
        return IEquals(n, "script") || IEquals(n, "image") ||
               IEquals(n, "foreignObject") || IEquals(n, "iframe") ||
               IEquals(n, "object") || IEquals(n, "embed");
    };

    while (pos < raw.size()) {
        if (raw[pos] != '<') {
            const std::size_t next = raw.find('<', pos);
            const std::size_t end = (next == std::string_view::npos) ? raw.size() : next;
            for (std::size_t i = pos; i < end; ++i) {
                char c = raw[i];
                if (c == '\0') c = ' ';
                clean.push_back(c);
            }
            pos = end;
            continue;
        }

        // Comment.
        if (pos + 4 <= raw.size() && raw.substr(pos, 4) == "<!--") {
            const std::size_t end = raw.find("-->", pos + 4);
            if (end == std::string_view::npos) return failMalformed("svg: unterminated comment");
            pos = end + 3;
            continue;
        }
        // CDATA: dropped (unsupported by nanosvg).
        if (pos + 9 <= raw.size() && raw.substr(pos, 9) == "<![CDATA[") {
            const std::size_t end = raw.find("]]>", pos + 9);
            if (end == std::string_view::npos) return failMalformed("svg: unterminated CDATA");
            pos = end + 3;
            continue;
        }
        // Processing instruction / XML declaration.
        if (pos + 2 <= raw.size() && raw[pos + 1] == '?') {
            const std::size_t end = raw.find("?>", pos + 2);
            if (end == std::string_view::npos) return failMalformed("svg: unterminated XML declaration");
            pos = end + 2;
            continue;
        }
        // DOCTYPE / declarations.
        if (pos + 2 <= raw.size() && raw[pos + 1] == '!') {
            if (pos + 9 <= raw.size() && IEquals(raw.substr(pos, 9), "<!DOCTYPE")) {
                // Scan to the matching '>' accounting for an internal subset [...]
                // and quoted strings.
                int bracket = 0;
                char quote = 0;
                std::size_t end = pos + 9;
                bool closed = false;
                for (; end < raw.size(); ++end) {
                    const char c = raw[end];
                    if (quote) {
                        if (c == quote) quote = 0;
                    } else if (c == '"' || c == '\'') {
                        quote = c;
                    } else if (c == '[') {
                        ++bracket;
                    } else if (c == ']') {
                        if (bracket > 0) --bracket;
                    } else if (c == '>' && bracket == 0) {
                        closed = true;
                        break;
                    }
                }
                if (!closed) return failMalformed("svg: unterminated DOCTYPE");
                const std::string_view doctype = raw.substr(pos, end - pos);
                if (FindCaseInsensitive(doctype, 0, "<!ENTITY") != std::string_view::npos) {
                    return failLimit("SVG entity declarations are rejected");
                }
                pos = end + 1;
                continue;
            }
            if (pos + 8 <= raw.size() && IEquals(raw.substr(pos, 8), "<!ENTITY")) {
                return failLimit("SVG entity declarations are rejected");
            }
            std::size_t end = pos + 2;
            char quote = 0;
            bool closed = false;
            for (; end < raw.size(); ++end) {
                const char c = raw[end];
                if (quote) { if (c == quote) quote = 0; }
                else if (c == '"' || c == '\'') quote = c;
                else if (c == '>') { closed = true; break; }
            }
            if (!closed) return failMalformed("svg: unterminated declaration");
            pos = end + 1;
            continue;
        }

        // Closing or opening tag.
        std::size_t gt = 0;
        if (!FindTagEnd(raw, pos, gt)) return failMalformed("svg: unterminated tag");
        ParsedTag tag;
        if (!ParseTag(raw, pos, gt, tag, err)) return false;
        const std::size_t nextPos = gt + 1;

        if (tag.isClose) {
            if (IEquals(tag.name, "svg") && svgDepth > 0) --svgDepth;
            // Pop to the matching open element when present.
            for (std::size_t k = stack.size(); k > 0; --k) {
                if (IEquals(stack[k - 1].tag, tag.name)) {
                    stack.resize(k - 1);
                    break;
                }
            }
            if (!appendClean("</" + tag.name + ">")) return false;
            pos = nextPos;
            continue;
        }

        // Elements whose entire subtree is discarded.
        if (isStrippedTag(tag.name)) {
            if (!tag.selfClosing) {
                const std::string closing = "</" + tag.name;
                const std::size_t closePos = FindCaseInsensitive(raw, nextPos, closing);
                if (closePos == std::string_view::npos) {
                    pos = raw.size();
                } else {
                    std::size_t closeGt = 0;
                    if (FindTagEnd(raw, closePos, closeGt)) pos = closeGt + 1;
                    else pos = raw.size();
                }
            } else {
                pos = nextPos;
            }
            continue;
        }

        if (++numElements > kMaxElements) {
            return failLimit("SVG has too many elements");
        }

        const bool svgTag = isSvgTag(tag.name);
        if (svgTag && svgDepth + 1 > kMaxSvgNesting) {
            return failLimit("SVG nesting depth exceeds 32");
        }
        if (stack.size() + 1 > static_cast<std::size_t>(kMaxElementDepth)) {
            return failLimit("SVG element nesting depth exceeds 64");
        }

        std::string idVal;
        std::string hrefTarget;
        bool hasInternalHref = false;
        std::vector<Attr> kept;
        kept.reserve(tag.attrs.size());

        for (Attr& a : tag.attrs) {
            for (char& c : a.value) {
                if (c == '\0') c = ' ';
            }
            bool keep = true;
            const bool isHref = IEquals(a.name, "href") || IEquals(a.name, "xlink:href");
            if (IEquals(a.name, "id")) {
                idVal = a.value;
            } else if (isHref) {
                const std::string trimmed = TrimCopy(a.value);
                if (!trimmed.empty() && trimmed[0] == '#' && trimmed.size() > 1) {
                    hrefTarget = trimmed.substr(1);
                    hasInternalHref = true;
                    a.value = trimmed;
                } else {
                    // External or empty references are dropped: the decoder
                    // never fetches external resources.
                    keep = false;
                }
            }
            if (StartsWithI(a.name, "on")) {
                keep = false;
            }
            if (keep && IEquals(a.name, "style")) {
                bool ok = true;
                a.value = SanitizeStyleAttribute(a.value, tintHex, totalNumbers, err, ok);
                if (!ok) return false;
            } else if (keep && IsNumericAttr(a.name)) {
                const bool isPath = IEquals(a.name, "d") ||
                                    IEquals(a.name, "points") ||
                                    IEquals(a.name, "viewBox") ||
                                    IEquals(a.name, "transform") ||
                                    IEquals(a.name, "gradientTransform");
                if (!ScanNumericValue(a.value, isPath, totalNumbers, err)) return false;
            }
            if (keep && !isHref && !IEquals(a.name, "id") && !IEquals(a.name, "class")) {
                ReplaceCurrentColor(a.value, tintHex);
            }
            if (keep) kept.push_back(std::move(a));
        }

        // Capture root <svg> geometry.
        if (svgTag && !hasRoot) {
            hasRoot = true;
            result.header.hasRoot = true;
            result.header.rootSelfClosing = tag.selfClosing;
            std::string widthAttr, heightAttr, viewBoxAttr;
            for (const Attr& a : kept) {
                if (IEquals(a.name, "width")) widthAttr = a.value;
                else if (IEquals(a.name, "height")) heightAttr = a.value;
                else if (IEquals(a.name, "viewBox")) viewBoxAttr = a.value;
            }
            if (!viewBoxAttr.empty()) {
                if (!ParseViewBox(viewBoxAttr, result.header, err)) return false;
            }
            if (!widthAttr.empty()) {
                double v = 0.0; bool pct = false;
                if (ParseLength(widthAttr, v, pct, err)) {
                    if (pct) { /* percentage: leave declW at 0 */ }
                    else {
                        if (!(v > 0.0)) return failLimit("SVG width must be positive");
                        if (v > kMaxDimension) return failLimit("SVG width exceeds 16384");
                        result.header.declW = v;
                    }
                } else if (!err.empty()) {
                    return false;
                }
            }
            if (!heightAttr.empty()) {
                double v = 0.0; bool pct = false;
                if (ParseLength(heightAttr, v, pct, err)) {
                    if (pct) { /* percentage */ }
                    else {
                        if (!(v > 0.0)) return failLimit("SVG height must be positive");
                        if (v > kMaxDimension) return failLimit("SVG height exceeds 16384");
                        result.header.declH = v;
                    }
                } else if (!err.empty()) {
                    return false;
                }
            }
        }

        // Record <use> graph edges. Only fragment references were kept.
        if (IEquals(tag.name, "use") && hasInternalHref) {
            useEdges["$root"].push_back(hrefTarget);
            for (const StackEntry& e : stack) {
                if (!e.id.empty()) useEdges[e.id].push_back(hrefTarget);
            }
            if (!idVal.empty()) useEdges[idVal].push_back(hrefTarget);
        }

        // Emit the sanitized tag.
        std::string emitted = "<" + tag.name;
        for (const Attr& a : kept) {
            emitted.push_back(' ');
            emitted += a.name;
            emitted += "=\"";
            emitted += EscapeAttrValue(a.value);
            emitted.push_back('"');
        }
        if (tag.selfClosing) emitted += "/";
        emitted += ">";
        if (!appendClean(emitted)) return false;

        if (IEquals(tag.name, "style") && !tag.selfClosing) {
            // Style text is handled as raw text up to </style> so CSS braces
            // and '@' rules never pass through as XML tags.
            const std::size_t closePos = FindCaseInsensitive(raw, nextPos, "</style");
            if (closePos == std::string_view::npos) {
                return failMalformed("svg: unterminated style element");
            }
            std::size_t closeGt = 0;
            if (!FindTagEnd(raw, closePos, closeGt)) {
                return failMalformed("svg: unterminated style element");
            }
            std::string css = SanitizeCssFragment(raw.substr(nextPos, closePos - nextPos), true);
            ReplaceCurrentColor(css, tintHex);
            if (!appendClean(css)) return false;
            if (!appendClean("</style>")) return false;
            pos = closeGt + 1;
            continue;
        }

        if (!tag.selfClosing) {
            stack.push_back(StackEntry{ tag.name, idVal, svgTag });
            if (svgTag) ++svgDepth;
        }
        pos = nextPos;
    }

    if (!hasRoot) return failMalformed("svg: missing <svg> root element");
    if (!result.header.rootSelfClosing && !stack.empty()) {
        return failMalformed("svg: truncated document (unclosed element)");
    }

    // Validate the <use> reference graph: cycles and depth > 16 are rejected.
    {
        std::unordered_map<std::string, int> state; // 0 unvisited, 1 visiting, 2 done
        struct Frame {
            std::string node;
            std::size_t nextChild = 0;
            int depth = 0;
        };
        auto rootIt = useEdges.find("$root");
        if (rootIt == useEdges.end()) rootIt = useEdges.emplace("$root", std::vector<std::string>{}).first;
        // Iterative DFS from every node reachable from $root.
        std::vector<Frame> frames;
        for (const std::string& child : rootIt->second) {
            if (state[child] == 2) continue;
            if (state[child] == 1) return failLimit("SVG <use> reference cycle detected");
            state[child] = 1;
            frames.push_back(Frame{ child, 0, 1 });
            if (1 > kMaxUseDepth) return failLimit("SVG <use> reference chain exceeds 16");
            while (!frames.empty()) {
                Frame& top = frames.back();
                auto it = useEdges.find(top.node);
                if (it == useEdges.end() || top.nextChild >= it->second.size()) {
                    state[top.node] = 2;
                    frames.pop_back();
                    continue;
                }
                const std::string& nxt = it->second[top.nextChild++];
                const int nd = top.depth + 1;
                if (nd > kMaxUseDepth) {
                    return failLimit("SVG <use> reference chain exceeds 16");
                }
                auto st = state.find(nxt);
                const int stv = (st == state.end()) ? 0 : st->second;
                if (stv == 1) return failLimit("SVG <use> reference cycle detected");
                if (stv == 2) continue;
                if (useEdges.find(nxt) == useEdges.end()) continue;
                state[nxt] = 1;
                frames.push_back(Frame{ nxt, 0, nd });
            }
        }
    }

    // Compute the intrinsic size: declared width/height, else viewBox, else 256.
    const SvgHeader& h = result.header;
    double baseW = 0.0, baseH = 0.0;
    if (h.declW > 0.0 && h.declH > 0.0) {
        baseW = h.declW;
        baseH = h.declH;
    } else if (h.hasViewBox) {
        baseW = h.vbW;
        baseH = h.vbH;
    } else if (h.declW > 0.0) {
        baseW = h.declW;
        baseH = h.declW;
    } else if (h.declH > 0.0) {
        baseW = h.declH;
        baseH = h.declH;
    } else {
        baseW = 256.0;
        baseH = 256.0;
    }
    if (!(baseW > 0.0) || !(baseH > 0.0) || !std::isfinite(baseW) || !std::isfinite(baseH)) {
        return failLimit("SVG has invalid intrinsic size");
    }
    result.header.baseW = baseW;
    result.header.baseH = baseH;
    out = std::move(result);
    return true;
}

bool ComputeTargetSize(double logicalW, double logicalH, const ImageDecodeOptions& options,
                       int& outW, int& outH, std::string& err) {
    double w = 0.0, h = 0.0;
    const double tw = static_cast<double>(options.targetWidth);
    const double th = static_cast<double>(options.targetHeight);
    if (options.targetWidth == 0 && options.targetHeight == 0) {
        const double sc = std::min(1.0, 256.0 / std::max(logicalW, logicalH));
        w = logicalW * sc;
        h = logicalH * sc;
    } else if (options.targetWidth > 0 && options.targetHeight > 0) {
        const double sc = std::min(tw / logicalW, th / logicalH);
        w = logicalW * sc;
        h = logicalH * sc;
    } else if (options.targetWidth > 0) {
        w = tw;
        h = tw * logicalH / logicalW;
    } else {
        h = th;
        w = th * logicalW / logicalH;
    }
    if (!std::isfinite(w) || !std::isfinite(h) || !(w > 0.0) || !(h > 0.0)) {
        return RejectLimit(err, "SVG target size is invalid");
    }

    long long iw = std::llround(w);
    long long ih = std::llround(h);
    iw = std::max(1LL, iw);
    ih = std::max(1LL, ih);

    // Pixel budget (4096 x 4096): shrink proportionally when exceeded.
    if (static_cast<uint64_t>(iw) * static_cast<uint64_t>(ih) > kPixelBudget) {
        const double scale = std::sqrt(static_cast<double>(kPixelBudget) /
                                       (static_cast<double>(iw) * static_cast<double>(ih)));
        iw = std::max(1LL, static_cast<long long>(std::floor(iw * scale)));
        ih = std::max(1LL, static_cast<long long>(std::floor(ih * scale)));
        while (static_cast<uint64_t>(iw) * static_cast<uint64_t>(ih) > kPixelBudget) {
            if (iw >= ih) --iw; else --ih;
            if (iw < 1) iw = 1;
            if (ih < 1) ih = 1;
        }
        ZEKIT_LOGW("image", "svg pixel budget exceeded; clamped to %lldx%lld", iw, ih);
    }
    if (iw > static_cast<long long>(kMaxDimension) || ih > static_cast<long long>(kMaxDimension)) {
        return RejectLimit(err, "SVG output size exceeds 16384");
    }
    const uint64_t pixels = static_cast<uint64_t>(iw) * static_cast<uint64_t>(ih);
    if (options.maxPixels != 0 && pixels > options.maxPixels) {
        err = "image exceeds the pixel limit";
        return false;
    }
    outW = static_cast<int>(iw);
    outH = static_cast<int>(ih);
    return true;
}

struct ImageDeleter {
    void operator()(NSVGimage* p) const { if (p) nsvgDelete(p); }
};
struct RasterDeleter {
    void operator()(NSVGrasterizer* p) const { if (p) nsvgDeleteRasterizer(p); }
};

} // namespace

bool DecodeSvg(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               std::vector<uint8_t>& outRgba, int& outW, int& outH, std::string& err) {
    const auto t0 = std::chrono::steady_clock::now();
    outRgba.clear();
    outW = 0;
    outH = 0;
    err.clear();

    auto elapsedMs = [&]() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count();
    };

    SanitizeOutcome doc;
    if (!SanitizeSvg(data, size, options.tint, doc, err)) return false;

    // nanosvg modifies the input buffer in place; give it a private, padded,
    // null-terminated copy.
    std::string mutableXml = doc.clean;
    mutableXml.append(256, '\0');

    std::unique_ptr<NSVGimage, ImageDeleter> image(
        nsvgParse(mutableXml.data(), "px", 96.0f));
    if (!image) {
        err = "svg parse failed";
        return false;
    }
    if (elapsedMs() > kWatchdogMs) {
        return RejectLimit(err, "SVG decode exceeded the 3000 ms watchdog");
    }

    double logicalW = static_cast<double>(image->width);
    double logicalH = static_cast<double>(image->height);
    if (!(logicalW > 0.0) || !std::isfinite(logicalW)) logicalW = doc.header.baseW;
    if (!(logicalH > 0.0) || !std::isfinite(logicalH)) logicalH = doc.header.baseH;
    if (!(logicalW > 0.0) || !(logicalH > 0.0) ||
        !std::isfinite(logicalW) || !std::isfinite(logicalH)) {
        return RejectLimit(err, "SVG has invalid parsed dimensions");
    }
    if (logicalW > kMaxDimension || logicalH > kMaxDimension) {
        return RejectLimit(err, "SVG parsed size exceeds 16384");
    }

    int w = 0, h = 0;
    if (!ComputeTargetSize(logicalW, logicalH, options, w, h, err)) return false;
    const double renderScale = static_cast<double>(w) / logicalW;
    if (!std::isfinite(renderScale) || !(renderScale > 0.0)) {
        return RejectLimit(err, "SVG render scale is invalid");
    }

    // Validate parsed geometry before handing it to the rasterizer. This keeps
    // non-finite values and absurd coordinates/stroke widths out of the
    // scanline conversion (which assumes sane ranges).
    std::size_t totalPathPoints = 0;
    for (const NSVGshape* shape = image->shapes; shape; shape = shape->next) {
        const bool fillGrad = shape->fill.type == NSVG_PAINT_LINEAR_GRADIENT ||
                              shape->fill.type == NSVG_PAINT_RADIAL_GRADIENT;
        const bool strokeGrad = shape->stroke.type == NSVG_PAINT_LINEAR_GRADIENT ||
                                shape->stroke.type == NSVG_PAINT_RADIAL_GRADIENT;
        if ((fillGrad && !shape->fill.gradient) || (strokeGrad && !shape->stroke.gradient)) {
            return RejectLimit(err, "SVG gradient reference is malformed");
        }
        const double sw = static_cast<double>(shape->strokeWidth) * renderScale;
        if (!std::isfinite(sw) || std::fabs(sw) > kMaxScaledStroke) {
            return RejectLimit(err, "SVG stroke width out of range");
        }
        for (const NSVGpath* path = shape->paths; path; path = path->next) {
            if (path->npts < 0 || (path->npts > 0 && !path->pts)) {
                return RejectLimit(err, "SVG path is malformed");
            }
            totalPathPoints += static_cast<std::size_t>(path->npts);
            if (totalPathPoints > 200000) {
                return RejectLimit(err, "SVG path complexity limit exceeded");
            }
            for (int i = 0; i < path->npts; ++i) {
                const double x = static_cast<double>(path->pts[i * 2]) * renderScale;
                const double y = static_cast<double>(path->pts[i * 2 + 1]) * renderScale;
                if (!std::isfinite(x) || !std::isfinite(y) ||
                    std::fabs(x) > kMaxScaledCoordinate || std::fabs(y) > kMaxScaledCoordinate) {
                    return RejectLimit(err, "SVG coordinate out of range");
                }
            }
        }
    }

    std::vector<uint8_t> pixels(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u, 0);
    std::unique_ptr<NSVGrasterizer, RasterDeleter> rast(nsvgCreateRasterizer());
    if (!rast) {
        err = "svg rasterizer allocation failed";
        return false;
    }
    nsvgRasterize(rast.get(), image.get(), 0.0f, 0.0f, static_cast<float>(renderScale),
                  pixels.data(), w, h, w * 4);
    if (elapsedMs() > kWatchdogMs) {
        return RejectLimit(err, "SVG decode exceeded the 3000 ms watchdog");
    }

    outRgba = std::move(pixels);
    outW = w;
    outH = h;
    return true;
}

bool ProbeSvg(const uint8_t* data, std::size_t size, ImageInfo& info) {
    std::string err;
    SanitizeOutcome doc;
    if (!SanitizeSvg(data, size, Color4f{ 0.0f, 0.0f, 0.0f, 1.0f }, doc, err)) return false;
    info.format = ImageFormat::Svg;
    info.width = static_cast<uint32_t>(std::max(1.0, std::round(doc.header.baseW)));
    info.height = static_cast<uint32_t>(std::max(1.0, std::round(doc.header.baseH)));
    info.channels = 4;
    info.bitDepth = 8;
    info.interlaced = false;
    return true;
}

} // namespace detail

// Convenience entry point in the Kit namespace, forwarding to detail.
bool DecodeSvg(const uint8_t* data, std::size_t size, const ImageDecodeOptions& options,
               std::vector<uint8_t>& outRgba, int& outW, int& outH, std::string& err) {
    return detail::DecodeSvg(data, size, options, outRgba, outW, outH, err);
}

} // namespace Kit
