// ZeDrawUtil.h - internal drawing helpers shared by new widgets (not part of the public API).
// Lives in Zekit/ because it knows FrameCollector / RoundedRectShape;
// new widgets must call these instead of copying the rounded-rect SDF code.
// All functions are inline; see ZeFrameCollector.h for the AddShape / AddText / PushClip contracts.

#pragma once

#include "ZeFrameCollector.h"
#include "ZeRoundedRectShape.h"
#include "ZeCircleShape.h"      // Color-picker dots / step nodes / round arrow caps
#include "ZePolygonShape.h"     // Chevron arms (AddGeometry only accepts Triangles)
#include "include/color4f.h"
#include "include/ZeBoxStyle.h"     // BoxInsets / PaintBoxShadow (box shadow and padding)
#include "include/ZeTextStyle.h"    // AlignOffsetX/Y (text alignment enums)

#include <algorithm>
#include <cmath>        // std::fabs / std::fmod (hue strip math)
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Kit {
    namespace drawutil {

        // Geometry helpers that fit an axis-aligned image rectangle inside a rounded or circular container.
        // The render pipeline has no rounded/circular masking for images, so callers must inset the rect themselves.
        // Use these instead of hard-coded magic numbers like 0.2929 / 0.7071.

        // Returns the inset from each side for the largest axis-aligned rectangle inscribed in a rounded rect.
        // radius <= 0 returns 0; for radius r the inset is r * (1 - 1/sqrt(2)) ≈ 0.2929r.
        // Do not use a rounded container for "fill to the edge" behavior.
        inline float CornerInset(float radius) {
            if (radius <= 0.0f) return 0.0f;
            constexpr float kOneMinusInvSqrt2 = 1.0f - 0.70710678118f;   // ≈ 0.2928932
            return radius * kOneMinusInvSqrt2;
        }

        // Largest axis-aligned inscribed rectangle inside a rounded rect (four out params).
        // x,y,w,h: outer rect; radius clamped to half the short side. Caller decides whether to inset by border first.
        // Degenerate sizes (w/h <= 0) return a zero-size rect; check ow/oh > 0.
        inline void InscribedRect(float x, float y, float w, float h, float radius,
            float& ox, float& oy, float& ow, float& oh) {
            if (w <= 0.0f || h <= 0.0f) {
                ox = x; oy = y; ow = 0.0f; oh = 0.0f;
                return;
            }
            const float r = std::clamp(radius, 0.0f, std::min(w, h) * 0.5f);
            const float inset = CornerInset(r);
            ox = x + inset;
            oy = y + inset;
            ow = std::max(0.0f, w - inset * 2.0f);
            oh = std::max(0.0f, h - inset * 2.0f);
        }

        // Computes the largest axis-aligned square inscribed in a circle centered at cx,cy.
        // radius is the circle's radius, not the bounding rect half-width; for a star pass the inner radius (0.42R here).
        // Outputs square top-left corner ox,oy and side length (side = sqrt(2) * r).
        inline void InscribedSquare(float cx, float cy, float radius,
            float& ox, float& oy, float& side) {
            const float r = (radius > 0.0f) ? radius : 0.0f;
            side = r * 1.41421356237f;      // √2 · r
            ox = cx - side * 0.5f;
            oy = cy - side * 0.5f;
        }

        // Paint a rounded rectangle.
        // fc: frame collector; x,y: top-left; w,h: size; radius: corner radius (clamped to half the short side);
        // color: fill color (alpha 0 produces no primitives).
        // All five SDF params (center x/y, half-width, half-height, corner radius) MUST be passed;
        inline void PaintRoundedRect(FrameCollector& fc, float x, float y, float w, float h,
            float radius, const Color4f& color) {
            if (w <= 0.0f || h <= 0.0f || color.a <= 0.0f) return;

            // Uses the 4-vertex SDF fast path (FrameCollector::AddRect with radius) instead of building a RoundedRectShape.
            // SDF supports only one radius for all four corners;
            // fall back to fc.AddShape(RoundedRectShape(...)) only when per-corner radii differ.
            fc.AddRect(x, y, w, h, color, radius);
        }

        // Paint a circle.
        // cx,cy: center; r: radius.
        // Used by the color-picker dots / hue-strip end caps and step-bar nodes.
        inline void PaintCircle(FrameCollector& fc, float cx, float cy, float r,
            const Color4f& color) {
            if (r <= 0.0f || color.a <= 0.0f) return;
            fc.AddShape(CircleShape(Vec2{ cx, cy }, r), color, cx, cy, r, r, r);
        }


        // Paint a box as border underneath + background inset;
        // transparent background builds the ring from four non-overlapping edges.
        // borderWidth <= 0 or transparent borderColor = no border; background alpha 0 = border ring only, no fill.
        // Inner rect must use radius - borderWidth so the two arcs stay aligned.
        inline void PaintBox(FrameCollector& fc, float x, float y, float w, float h,
            float radius, float borderWidth,
            const Color4f& borderColor, const Color4f& background) {
            if (w <= 0.0f || h <= 0.0f) return;

            const bool hasBorder = (borderWidth > 0.0f && borderColor.a > 0.0f);
            if (!hasBorder) {
                PaintRoundedRect(fc, x, y, w, h, radius, background);
                return;
            }

            // Transparent background = outline only: build the ring from four edges.
            if (background.a <= 0.0f) {
                const float bw = std::min(borderWidth, std::min(w, h) * 0.5f);
                PaintRoundedRect(fc, x, y, w, bw, 0.0f, borderColor);                            // top
                PaintRoundedRect(fc, x, y + h - bw, w, bw, 0.0f, borderColor);                   // bottom
                PaintRoundedRect(fc, x, y + bw, bw, h - bw * 2.0f, 0.0f, borderColor);           // left
                PaintRoundedRect(fc, x + w - bw, y + bw, bw, h - bw * 2.0f, 0.0f, borderColor);  // right
                return;
            }

            // Outer layer = border color fills the whole rect
            PaintRoundedRect(fc, x, y, w, h, radius, borderColor);

            // Inner layer = background inset (inner corner radius shrunk in sync)
            const float iw = w - borderWidth * 2.0f;
            const float ih = h - borderWidth * 2.0f;
            if (iw <= 0.0f || ih <= 0.0f) return;
            const float ri = std::max(0.0f, radius - borderWidth);
            PaintRoundedRect(fc, x + borderWidth, y + borderWidth, iw, ih, ri, background);
        }

        // Paint a thin horizontal line (separators / step connector lines / breadcrumb slash base).
        // Uses a rounded rect, not LineShape: at 1-2px widths a rounded rect has natural antialiased edges.
        inline void PaintHLine(FrameCollector& fc, float x, float y, float w, float thickness,
            const Color4f& color) {
            PaintRoundedRect(fc, x, y, w, thickness, thickness * 0.5f, color);
        }

        // Paint a thin vertical line (sidebar / toolbar separators).
        inline void PaintVLine(FrameCollector& fc, float x, float y, float h, float thickness,
            const Color4f& color) {
            PaintRoundedRect(fc, x, y, thickness, h, thickness * 0.5f, color);
        }

        // Thick segments / arcs: the single implementation of "line" primitives.
        // FrameCollector::AddGeometry only accepts TRIANGLES, so LineShape / LineStrip / LineLoop draw nothing;
        // a thick line is decomposed into a quad plus round caps at both ends.

        // Paint a thick line with round caps (a quad + two circles of radius = half the line width).
        // roundCaps: true = round caps at both ends (default); false = flat (saves two circles).
        // Zero-length ends (x1==x2 && y1==y2) degenerate to a single dot.
        inline void PaintThickSegment(FrameCollector& fc, float x1, float y1, float x2, float y2,
            float thickness, const Color4f& color, bool roundCaps = true) {
            if (thickness <= 0.0f || color.a <= 0.0f) return;

            const float dx = x2 - x1;
            const float dy = y2 - y1;
            const float len = std::sqrt(dx * dx + dy * dy);
            const float h = thickness * 0.5f;

            if (len <= 0.0001f) {
                PaintCircle(fc, x1, y1, h, color);
                return;
            }

            const float nx = -dy / len * h;
            const float ny = dx / len * h;

            const std::vector<Vec2> quad{
                Vec2{ x1 + nx, y1 + ny },
                Vec2{ x2 + nx, y2 + ny },
                Vec2{ x2 - nx, y2 - ny },
                Vec2{ x1 - nx, y1 - ny },
            };
            fc.AddShape(PolygonShape(quad, true), color, 0.f, 0.f, 0.f, 0.f, 0.f);

            if (roundCaps) {
                PaintCircle(fc, x1, y1, h, color);
                PaintCircle(fc, x2, y2, h, color);
            }
        }

        // Paint an arc (a0 -> a1; screen coordinates: angles grow clockwise, 0 = right).
        // a1 < a0 draws reversed; caps are added by PaintThickSegment.
        // For a full circle use PaintCircleOutline (it saves the two duplicated end caps).
        inline void PaintArc(FrameCollector& fc, float cx, float cy, float r,
            float a0, float a1, float thickness, const Color4f& color, int segs = 0) {
            if (r <= 0.0f || thickness <= 0.0f || color.a <= 0.0f) return;

            const float sweep = std::fabs(a1 - a0);
            if (sweep <= 0.0001f) return;

            if (segs <= 0) {
                // One segment per ~15 degrees; at least 3, at most 96 (more is visually indistinguishable)
                segs = static_cast<int>(std::ceil(sweep / 0.2618f));
            }
            segs = std::max(2, std::min(segs, 96));

            float px = cx + r * std::cos(a0);
            float py = cy + r * std::sin(a0);
            for (int i = 1; i <= segs; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(segs);
                const float a = a0 + (a1 - a0) * t;
                const float nx = cx + r * std::cos(a);
                const float ny = cy + r * std::sin(a);
                PaintThickSegment(fc, px, py, nx, ny, thickness, color);
                px = nx;
                py = ny;
            }
        }

        // Paint a closed ring outline as thick segments; the caps fill the joints.
        // Equivalent to PaintArc(0, 2pi) but skips one duplicated pair of caps.
        inline void PaintCircleOutline(FrameCollector& fc, float cx, float cy, float r,
            float thickness, const Color4f& color, int segs = 24) {
            if (r <= 0.0f || thickness <= 0.0f || color.a <= 0.0f) return;
            segs = std::max(3, std::min(segs, 96));

            constexpr float kTau = 6.2831853071795865f;
            float px = cx + r;
            float py = cy;
            for (int i = 1; i <= segs; ++i) {
                const float a = kTau * static_cast<float>(i) / static_cast<float>(segs);
                const float nx = cx + r * std::cos(a);
                const float ny = cy + r * std::sin(a);
                PaintThickSegment(fc, px, py, nx, ny, thickness, color);
                px = nx;
                py = ny;
            }
        }

        // Pi (shared by several angle conversions in this header).
        constexpr float kPi = 3.14159265358979323846f;
        // 2 * pi.
        constexpr float kTau = 6.28318530717958647692f;

        // Paint one line of text centered in [x, x+w) x [y, y+h); fc is used for both measuring and drawing.
        // Returns false for empty text, zero size, or font not ready. No ellipsis truncation;
        // callers must truncate or clip first.
        inline bool PaintTextCentered(FrameCollector& fc, std::string_view text,
            const FontDesc& font, float x, float y, float w, float h,
            const Color4f& color) {
            if (text.empty() || w <= 0.0f || h <= 0.0f || color.a <= 0.0f) return false;

            const TextMetrics tm = fc.MeasureText(text, font);
            if (tm.width <= 0.0f || tm.height <= 0.0f) return false;

            const float tx = x + (w - tm.width) * 0.5f;
            const float ty = y + (h - tm.height) * 0.5f;
            fc.AddText(text, font, tx, ty + tm.ascent, color);   // AddText's y is the baseline
            return true;
        }

        // Paint one line of left-aligned text at (x, y) (y = top of the text block).
        // Returns the painted text width (0 when the font is not ready).
        inline float PaintTextAt(FrameCollector& fc, std::string_view text,
            const FontDesc& font, float x, float y, const Color4f& color) {
            if (text.empty() || color.a <= 0.0f) return 0.0f;
            const TextMetrics tm = fc.MeasureText(text, font);
            if (tm.width <= 0.0f) return 0.0f;
            fc.AddText(text, font, x, y + tm.ascent, color);
            return tm.width;
        }

        // Linearly interpolate two colors (palette gradients, step "done -> pending" transitions).
        // t: 0 = a, 1 = b (clamped to the endpoints when out of range).
        inline Color4f LerpColor(const Color4f& a, const Color4f& b, float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return Color4f{ a.r + (b.r - a.r) * t,
                            a.g + (b.g - a.g) * t,
                            a.b + (b.b - a.b) * t,
                            a.a + (b.a - a.a) * t };
        }

        // Scale a color's RGB by a factor (darken / brighten, alpha kept).
        // Only for tweaks like "same hue one step darker"; for precision, use LerpColor toward black / white instead.
        inline Color4f ScaleRgb(const Color4f& c, float k) {
            return Color4f{ std::clamp(c.r * k, 0.0f, 1.0f),
                            std::clamp(c.g * k, 0.0f, 1.0f),
                            std::clamp(c.b * k, 0.0f, 1.0f),
                            c.a };
        }

        // Point-in-rect test using half-open ranges [x, x+w) x [y, y+h), matching hit testing.
        inline bool HitRect(float px, float py, float x, float y, float w, float h) {
            return px >= x && px < x + w && py >= y && py < y + h;
        }

        // Gradients are drawn as a series of thin strips, each one interpolated color; the caller gives the strip count.
        // Too few strips shows banding, too many burns vertices for nothing;
        // 28x18 strips (~500 quads) is enough in both looks and cost.

        // Paint a horizontal linear gradient (left to right).
        // from,to: the two end colors.
        // steps: strip count (>= 2; effectively rounded against the width).
        inline void PaintHGradient(FrameCollector& fc, float x, float y, float w, float h,
            const Color4f& from, const Color4f& to, int steps) {
            if (w <= 0.0f || h <= 0.0f) return;
            if (steps < 2) steps = 2;
            if (steps > 64) steps = 64;      // cap: more is visually indistinguishable, wasted vertices

            const float bw = w / static_cast<float>(steps);
            for (int i = 0; i < steps; ++i) {
                const float t0 = static_cast<float>(i) / static_cast<float>(steps - 1);
                // Each strip uses its left-edge color and is drawn half a strip wider to avoid seams between strips (neighbors overlap slightly)
                const Color4f c = LerpColor(from, to, t0);
                PaintRoundedRect(fc, x + bw * static_cast<float>(i), y, bw + 0.5f, h, 0.0f, c);
            }
        }

        // Paint a vertical linear gradient (top to bottom).
        inline void PaintVGradient(FrameCollector& fc, float x, float y, float w, float h,
            const Color4f& from, const Color4f& to, int steps) {
            if (w <= 0.0f || h <= 0.0f) return;
            if (steps < 2) steps = 2;
            if (steps > 64) steps = 64;

            const float bh = h / static_cast<float>(steps);
            for (int i = 0; i < steps; ++i) {
                const float t0 = static_cast<float>(i) / static_cast<float>(steps - 1);
                const Color4f c = LerpColor(from, to, t0);
                PaintRoundedRect(fc, x, y + bh * static_cast<float>(i), w, bh + 0.5f, 0.0f, c);
            }
        }

        // Paint a horizontal hue strip (red -> yellow -> green -> cyan -> blue -> magenta -> red).
        // saturation/value: which S/V level to render at (a pure hue strip = 1/1).
        // H is cyclic, so this uses 6 hardcoded segments instead of a two-color PaintHGradient.
        inline void PaintHueStrip(FrameCollector& fc, float x, float y, float w, float h,
            float saturation, float value, int steps) {
            if (w <= 0.0f || h <= 0.0f) return;
            if (steps < 6) steps = 6;
            if (steps > 64) steps = 64;

            const float bw = w / static_cast<float>(steps);
            for (int i = 0; i < steps; ++i) {
                const float hue = 360.0f * static_cast<float>(i) / static_cast<float>(steps);
                // HSV -> RGB (used only here, written inline instead of exposing a public API)
                const float c = value * saturation;
                const float hp = hue / 60.0f;
                const float xx = c * (1.0f - std::fabs(std::fmod(hp, 2.0f) - 1.0f));
                const float m = value - c;
                float r = 0.0f, g = 0.0f, b = 0.0f;
                if (hp < 1.0f)      { r = c; g = xx; b = 0.0f; }
                else if (hp < 2.0f) { r = xx; g = c; b = 0.0f; }
                else if (hp < 3.0f) { r = 0.0f; g = c; b = xx; }
                else if (hp < 4.0f) { r = 0.0f; g = xx; b = c; }
                else if (hp < 5.0f) { r = xx; g = 0.0f; b = c; }
                else                { r = c; g = 0.0f; b = xx; }

                const Color4f col{ r + m, g + m, b + m, 1.0f };
                PaintRoundedRect(fc, x + bw * static_cast<float>(i), y, bw + 0.5f, h, 0.0f, col);
            }
        }

        // UTF-8 character boundary indices: 0, each character's start, ..., size().
        // Per-character operations must fetch this table first; slicing by bytes would cut CJK/emoji into invalid sequences.
        inline std::vector<std::size_t> Utf8Boundaries(std::string_view s) {
            std::vector<std::size_t> out;
            out.reserve(s.size() + 1);
            std::size_t i = 0;
            const std::size_t n = s.size();
            while (i < n) {
                out.push_back(i);
                const unsigned char c = static_cast<unsigned char>(s[i]);
                std::size_t len = 1;
                if ((c & 0x80u) == 0x00u)      len = 1;   // 0xxxxxxx
                else if ((c & 0xE0u) == 0xC0u) len = 2;   // 110xxxxx
                else if ((c & 0xF0u) == 0xE0u) len = 3;   // 1110xxxx
                else if ((c & 0xF8u) == 0xF0u) len = 4;   // 11110xxx
                i += len;
            }
            out.push_back(n);
            return out;
        }

        // Shared text-overflow helper (the single implementation used by all widgets):
        // truncates one line of text to the available width, keeping the HEAD and appending U+2026 ("…").
        // fc: measurer (same glyph metrics as drawing); line: whole original line (UTF-8); font: the font;
        // avail: available width.
        // - Ellipsis width is measured with the real font metrics (never estimated by character count).
        // - Cuts only at UTF-8 character boundaries, so a glyph is never split in half.
        // - Returns the truncated string (ellipsis included), or empty when even the ellipsis does not fit.
        // Call only when it does NOT fit (EllipsizeToWidth below does the fit check).
        inline std::string Ellipsize(FrameCollector& fc, std::string_view line,
            const FontDesc& font, float avail, float letterSpacing = 0.0f) {
            if (line.empty() || avail <= 0.0f) return std::string();

            const std::string kEllipsis = "\xE2\x80\xA6";   // U+2026
            const float ellipsisW = fc.MeasureText(kEllipsis, font).width;
            if (ellipsisW > avail) return std::string();    // even the ellipsis does not fit

            const std::vector<std::size_t> b = Utf8Boundaries(line);
            if (b.size() <= 1) return std::string();

            // 二分查找能容纳 "前缀 + 省略号" 的最后一个字符边界（宽度随字符数单调增）。
            // b[0] = 0，b.back() = line.size()；最多只能取到 b.size()-2 对应的整字符。
            std::size_t lo = 0;
            std::size_t hi = (b.size() >= 2) ? (b.size() - 2) : 0;
            while (lo < hi) {
                const std::size_t mid = lo + (hi - lo + 1) / 2;
                const float w = fc.MeasureText(line.substr(0, b[mid]), font, letterSpacing).width + ellipsisW;
                if (w <= avail) lo = mid;
                else            hi = mid - 1;
            }

            std::string out(line.substr(0, b[lo]));
            while (!out.empty() && out.back() == ' ') out.pop_back();   // eat trailing spaces
            out += kEllipsis;
            return out;
        }

        // Paint a "box shadow" (the same rounded rect, expanded and translated).
        // Call before painting the box;
        // the expanded part falls outside the widget rect, so call fc.ResetClip() first if the parent would clip it.
        // fc: frame collector; x,y,w,h: box rect; radius: corner radius; color: shadow color (alpha = intensity);
        inline void PaintShadow(FrameCollector& fc, float x, float y, float w, float h,
            float radius, const Color4f& color,
            float offsetX, float offsetY, float spread, float opacity = 1.0f) {
            if (w <= 0.0f || h <= 0.0f) return;
            if (color.a <= 0.0f || opacity <= 0.0f) return;
            if (spread <= 0.0f && offsetX == 0.0f && offsetY == 0.0f) return;

            Color4f c = color;
            c.a *= opacity;
            if (c.a <= 0.0f) return;

            // Spread applies to all four sides, so width/height each add 2 * spread;
            // the corner radius must grow with it, otherwise the expanded corners look squarer than the box's (the two arcs misalign).
            const float r = (radius > 0.0f) ? (radius + spread) : 0.0f;
            PaintRoundedRect(fc, x + offsetX - spread, y + offsetY - spread,
                w + spread * 2.0f, h + spread * 2.0f, r, c);
        }

        // Chevron direction (pager prev/next, collapse indicator, drawer handle, step bars).
        enum class ChevronDir { Left, Right, Up, Down };

        // Paint a "V" chevron pointing at dir;
        // cx,cy is the center, size the half spread of the arms, thickness the arm width.
        // Draws one four-point polygon plus two endpoint circles for round caps; the tip side stays sharp.
        // Must use triangles only: FrameCollector::AddGeometry skips line modes, so nothing would be drawn.
        inline void PaintChevron(FrameCollector& fc, float cx, float cy, float size,
            float thickness, ChevronDir dir, const Color4f& color) {
            if (size <= 0.0f || thickness <= 0.0f || color.a <= 0.0f) return;

            // Direction unit vector (screen coordinates, Y axis down)
            float ax = 0.0f, ay = 0.0f;
            switch (dir) {
            case ChevronDir::Left:  ax = -1.0f; ay = 0.0f;  break;
            case ChevronDir::Right: ax = 1.0f;  ay = 0.0f;  break;
            case ChevronDir::Up:    ax = 0.0f;  ay = -1.0f; break;
            case ChevronDir::Down:  ax = 0.0f;  ay = 1.0f;  break;
            }

            const float ux = -ax, uy = -ay;   // "Backward" direction (the arms spread from the center backward)
            const float px = -ay, py = ax;    // Perpendicular vector

            // Two arm endpoints (center + backward * size ± perpendicular * size)
            const float e1x = cx + ux * size + px * size;
            const float e1y = cy + uy * size + py * size;
            const float e2x = cx + ux * size - px * size;
            const float e2y = cy + uy * size - py * size;

            // Two convex quads (one per arm), not one concave hexagon: a thick V's notch-side vertices can numerically degenerate.
            // Each quad = center outer/inner two points + endpoint outer/inner two points, ordered so it does not self-intersect.
            const float h = thickness * 0.5f;

            const auto armQuad = [&](float ex, float ey) {
                const std::vector<Vec2> q{
                    Vec2{ cx + px * h, cy + py * h },   // center outer
                    Vec2{ ex + px * h, ey + py * h },   // endpoint outer
                    Vec2{ ex - px * h, ey - py * h },   // endpoint inner
                    Vec2{ cx - px * h, cy - py * h },   // center inner
                };
                fc.AddShape(PolygonShape(q, true), color, 0.f, 0.f, 0.f, 0.f, 0.f);
            };

            armQuad(e1x, e1y);
            armQuad(e2x, e2y);

            // Round caps: a circle of radius h at each end (quad endpoints are right-angle cuts)
            PaintCircle(fc, e1x, e1y, h, color);
            PaintCircle(fc, e2x, e2y, h, color);
        }

        // Alignment / box geometry / ellipsis helpers, consolidated so all widgets share one semantics.
        // Horizontal alignment conversion: within leftover space rest, Left = 0 / Center = rest/2 / Right = rest.
        // TextWidget::alignOffsetX forwards here (that protected interface stays).

        // Horizontal alignment conversion: within leftover space rest, Left = 0 / Center = rest/2 / Right = rest.
        // TextWidget::alignOffsetX forwards here; that protected interface stays for derived classes.
        inline float AlignOffsetX(TextHAlign a, float rest) {
            switch (a) {
            case TextHAlign::Left:   return 0.0f;
            case TextHAlign::Center: return rest * 0.5f;
            case TextHAlign::Right:  return rest;
            }
            return 0.0f;
        }

        // Vertical alignment conversion: within leftover space rest, Top = 0 / Middle = rest/2 / Bottom = rest.
        inline float AlignOffsetY(TextVAlign a, float rest) {
            switch (a) {
            case TextVAlign::Top:    return 0.0f;
            case TextVAlign::Middle: return rest * 0.5f;
            case TextVAlign::Bottom: return rest;
            }
            return 0.0f;
        }

        // Horizontal offset of one line inside its own row (rest = available width - line width).
        // Returns 0 when the line does not fit (flush left, clipping finishes the job).
        // Do NOT stack this on top of the whole text block's offset - that would center twice.
        inline float LineAlignX(TextHAlign a, float availW, float lineW) {
            const float rest = availW - lineW;
            return (rest > 0.0f) ? AlignOffsetX(a, rest) : 0.0f;
        }

        // Content area "extra space" = padding + border (self-described sizes must add it).
        // box: box style; dx,dy: out params, how much to add horizontally / vertically.
        inline void BoxInsets(const BoxStyle& box, float& dx, float& dy) {
            const float bt = std::max({ box.border.width[0], box.border.width[1],
                                        box.border.width[2], box.border.width[3] });
            dx = box.padding.left + box.padding.right + bt * 2.0f;
            dy = box.padding.top + box.padding.bottom + bt * 2.0f;
        }

        // Capsule radius = half the short side (clamped to the short side so edges match the geometry).
        inline float CapsuleRadius(float w, float h) {
            return 0.5f * std::min(w, h);
        }

        // Paint one shadow using the box's own shadow params (same rounded rect, expanded + translated).
        // box: provides shadow (enabled / offset / spread / color) and opacity.
        // For boxes that are NOT this widget's box_ (popover boxes etc.); the base class only paints its own.
        inline void PaintBoxShadow(FrameCollector& fc, const BoxStyle& box,
            float x, float y, float w, float h, float radius) {
            const Shadow& sh = box.shadow;
            if (!sh.enabled || w <= 0.0f || h <= 0.0f) return;

            Color4f sc = sh.color;
            sc.a *= box.opacity;
            if (sc.a <= 0.0f) return;

            const float ex = sh.spread;
            PaintRoundedRect(fc, x + sh.offsetX - ex, y + sh.offsetY - ex,
                w + 2.0f * ex, h + 2.0f * ex, radius, sc);
        }

        // Split by '\n' (keeps empty lines; returns at least one line).
        inline std::vector<std::string> SplitLines(std::string_view s) {
            std::vector<std::string> out;
            std::size_t start = 0;
            while (true) {
                const std::size_t at = s.find('\n', start);
                if (at == std::string_view::npos) { out.emplace_back(s.substr(start)); break; }
                out.emplace_back(s.substr(start, at - start));
                start = at + 1;
            }
            if (out.empty()) out.emplace_back();
            return out;
        }

        // Truncate one line of text to the available width; appends U+2026 when it does not fit.
        // fc: frame collector (measuring and drawing share one source); avail <= 0 returns an empty string.
        // Returns the truncated text; an empty string when even the ellipsis does not fit.
        inline std::string EllipsizeToWidth(FrameCollector& fc, std::string_view text,
            const FontDesc& font, float avail, float letterSpacing = 0.0f) {
            if (avail <= 0.0f) return std::string();
            if (text.empty()) return std::string();
            if (fc.MeasureText(text, font, letterSpacing).width <= avail) return std::string(text);
            return Ellipsize(fc, text, font, avail, letterSpacing);
        }

    } // namespace drawutil
} // namespace Kit
