
#include "pch.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "include/ZeIcon.h"
#include "include/Zekit.h"
#include "ZeDrawUtil.h"

namespace Kit {

    namespace {

        // Paints an arrow head at (tx,ty) pointing along (dx,dy) (unit vector).
        // dir is the direction the tip points to; the two barbs trail behind at ±spread.
        inline void PaintArrowHead(FrameCollector& fc, float tx, float ty,
            float dx, float dy, float size, float th, const Color4f& c) {
            const float bx = tx - dx * size;
            const float by = ty - dy * size;
            const float px = -dy, py = dx;      // perpendicular
            const float spread = size * 0.52f;
            drawutil::PaintThickSegment(fc, bx + px * spread, by + py * spread, tx, ty, th, c);
            drawutil::PaintThickSegment(fc, bx - px * spread, by - py * spread, tx, ty, th, c);
        }

        // Paints an outline (hollow) rounded rectangle via four thick segments.
        // Uses a modest corner radius so corners look soft like the reference icons.
        inline void PaintOutlineRoundedRect(FrameCollector& fc, float x, float y,
            float w, float h, float r, float th, const Color4f& c) {
            r = std::min(r, std::min(w, h) * 0.5f);
            // top edge
            drawutil::PaintThickSegment(fc, x + r, y, x + w - r, y, th, c);
            drawutil::PaintArc(fc, x + w - r, y + r, r, -drawutil::kPi * 0.5f, 0.0f, th, c);
            // right edge
            drawutil::PaintThickSegment(fc, x + w, y + r, x + w, y + h - r, th, c);
            drawutil::PaintArc(fc, x + w - r, y + h - r, r, 0.0f, drawutil::kPi * 0.5f, th, c);
            // bottom edge
            drawutil::PaintThickSegment(fc, x + w - r, y + h, x + r, y + h, th, c);
            drawutil::PaintArc(fc, x + r, y + h - r, r, drawutil::kPi * 0.5f, drawutil::kPi, th, c);
            // left edge
            drawutil::PaintThickSegment(fc, x, y + h - r, x, y + r, th, c);
            drawutil::PaintArc(fc, x + r, y + r, r, drawutil::kPi, drawutil::kPi * 1.5f, th, c);
        }

        void DrawGlyph(FrameCollector& fc, IconGlyph g, float cx, float cy,
            float s, float t, const Color4f& c, const Color4f* parts) {
            if (g == IconGlyph::None || s <= 0.0f || c.a <= 0.0f) return;
            const float h = s * 0.5f;
            const float th = std::max(t, 1.0f);
            // Part colors (slots 1..3). paintContent has already resolved each one
            // to the primary color when unset, so all three are safe to draw with.
            const Color4f& c1 = parts[0];
            const Color4f& c2 = parts[1];
            const Color4f& c3 = parts[2];

            switch (g) {
            case IconGlyph::Check:
                drawutil::PaintThickSegment(fc, cx - h * 0.60f, cy + h * 0.02f, cx - h * 0.15f, cy + h * 0.46f, th, c1);
                drawutil::PaintThickSegment(fc, cx - h * 0.15f, cy + h * 0.46f, cx + h * 0.62f, cy - h * 0.48f, th, c2);
                break;

            case IconGlyph::Close:
                drawutil::PaintThickSegment(fc, cx - h * 0.5f, cy - h * 0.5f, cx + h * 0.5f, cy + h * 0.5f, th, c1);
                drawutil::PaintThickSegment(fc, cx - h * 0.5f, cy + h * 0.5f, cx + h * 0.5f, cy - h * 0.5f, th, c2);
                break;

            case IconGlyph::Plus:
                drawutil::PaintThickSegment(fc, cx - h * 0.62f, cy, cx + h * 0.62f, cy, th, c1);
                drawutil::PaintThickSegment(fc, cx, cy - h * 0.62f, cx, cy + h * 0.62f, th, c2);
                break;

            case IconGlyph::Minus:
                drawutil::PaintThickSegment(fc, cx - h * 0.62f, cy, cx + h * 0.62f, cy, th, c1);
                break;

            case IconGlyph::ChevronUp:
                drawutil::PaintChevron(fc, cx, cy - h * 0.18f, h * 0.42f, th,
                    drawutil::ChevronDir::Up, c1);
                break;
            case IconGlyph::ChevronDown:
                drawutil::PaintChevron(fc, cx, cy + h * 0.18f, h * 0.42f, th,
                    drawutil::ChevronDir::Down, c1);
                break;
            case IconGlyph::ChevronLeft:
                drawutil::PaintChevron(fc, cx - h * 0.18f, cy, h * 0.42f, th,
                    drawutil::ChevronDir::Left, c1);
                break;
            case IconGlyph::ChevronRight:
                drawutil::PaintChevron(fc, cx + h * 0.18f, cy, h * 0.42f, th,
                    drawutil::ChevronDir::Right, c1);
                break;

            case IconGlyph::ArrowUp: {
                const std::vector<Vec2> tri{
                    Vec2{ cx, cy - h * 0.62f },
                    Vec2{ cx - h * 0.55f, cy + h * 0.52f },
                    Vec2{ cx + h * 0.55f, cy + h * 0.52f },
                };
                fc.AddShape(PolygonShape(tri, true), c1, 0.f, 0.f, 0.f, 0.f, 0.f);
                break;
            }
            case IconGlyph::ArrowDown: {
                const std::vector<Vec2> tri{
                    Vec2{ cx, cy + h * 0.62f },
                    Vec2{ cx - h * 0.55f, cy - h * 0.52f },
                    Vec2{ cx + h * 0.55f, cy - h * 0.52f },
                };
                fc.AddShape(PolygonShape(tri, true), c1, 0.f, 0.f, 0.f, 0.f, 0.f);
                break;
            }

            case IconGlyph::Search: {
                const float r = h * 0.52f;
                const float ox = cx - h * 0.12f;
                const float oy = cy - h * 0.12f;
                drawutil::PaintCircleOutline(fc, ox, oy, r, th, c1);
                const float k = 0.7071f;
                drawutil::PaintThickSegment(fc, ox + r * k, oy + r * k, cx + h * 0.72f, cy + h * 0.72f, th, c2);
                break;
            }

            case IconGlyph::More: {
                const float r = std::max(th * 0.8f, s * 0.075f);
                drawutil::PaintCircle(fc, cx - h * 0.52f, cy, r, c1);
                drawutil::PaintCircle(fc, cx, cy, r, c2);
                drawutil::PaintCircle(fc, cx + h * 0.52f, cy, r, c3);
                break;
            }

            case IconGlyph::Info: {
                const float r = h * 0.62f;
                drawutil::PaintCircleOutline(fc, cx, cy, r, th, c1);
                const float dot = std::max(th * 0.8f, s * 0.07f);
                drawutil::PaintCircle(fc, cx, cy - h * 0.26f, dot, c2);
                drawutil::PaintThickSegment(fc, cx, cy - h * 0.04f, cx, cy + h * 0.30f, th, c3);
                break;
            }

            case IconGlyph::Warning: {
                const float topY = cy - h * 0.62f;
                const float botY = cy + h * 0.52f;
                const float lx = cx - h * 0.62f;
                const float rx = cx + h * 0.62f;
                drawutil::PaintThickSegment(fc, cx, topY, rx, botY, th, c1);
                drawutil::PaintThickSegment(fc, rx, botY, lx, botY, th, c1);
                drawutil::PaintThickSegment(fc, lx, botY, cx, topY, th, c1);
                const float dot = std::max(th * 0.8f, s * 0.07f);
                drawutil::PaintCircle(fc, cx, cy + h * 0.22f, dot, c2);
                drawutil::PaintThickSegment(fc, cx, cy - h * 0.24f, cx, cy + h * 0.02f, th, c3);
                break;
            }

            case IconGlyph::Maximize: {
                // 空心方框：四条边、方角帽，线宽与 Minus/Close 一致。
                const float r = h * 0.50f;
                const bool squareCaps = false;
                drawutil::PaintThickSegment(fc, cx - r, cy - r, cx + r, cy - r, th, c1, squareCaps);
                drawutil::PaintThickSegment(fc, cx + r, cy - r, cx + r, cy + r, th, c1, squareCaps);
                drawutil::PaintThickSegment(fc, cx + r, cy + r, cx - r, cy + r, th, c1, squareCaps);
                drawutil::PaintThickSegment(fc, cx - r, cy + r, cx - r, cy - r, th, c1, squareCaps);
                break;
            }

            case IconGlyph::Restore: {
                // 还原：两个错位叠层方框。后框（右上）只露顶边与右边，前框（左下）完整四边。
                const bool squareCaps = false;
                const float r = h * 0.36f;
                const float dx = h * 0.16f;
                const float bx = cx + dx, by = cy - dx;
                drawutil::PaintThickSegment(fc, bx - r, by - r, bx + r, by - r, th, c1, squareCaps);
                drawutil::PaintThickSegment(fc, bx + r, by - r, bx + r, by + r, th, c1, squareCaps);
                const float fx = cx - dx * 0.75f, fy = cy + dx * 0.75f;
                drawutil::PaintThickSegment(fc, fx - r, fy - r, fx + r, fy - r, th, c2, squareCaps);
                drawutil::PaintThickSegment(fc, fx + r, fy - r, fx + r, fy + r, th, c2, squareCaps);
                drawutil::PaintThickSegment(fc, fx + r, fy + r, fx - r, fy + r, th, c2, squareCaps);
                drawutil::PaintThickSegment(fc, fx - r, fy + r, fx - r, fy - r, th, c2, squareCaps);
                break;
            }

            case IconGlyph::File: {
                // 文件：竖长圆角矩形，右上角折角。
                const float w = h * 0.96f;
                const float top = cy - h * 0.68f;
                const float bot = cy + h * 0.68f;
                const float l = cx - w * 0.5f;
                const float r = cx + w * 0.5f;
                const float fold = h * 0.30f;                 // 折角边长
                const bool square = false;                    // 方角帽，保持直线端点利落
                // 左、下、右（右到折角上方截止）
                drawutil::PaintThickSegment(fc, l, top, l, bot, th, c1, square);
                drawutil::PaintThickSegment(fc, l, bot, r, bot, th, c1, square);
                drawutil::PaintThickSegment(fc, r, bot, r, top + fold, th, c1, square);
                // 顶部到折角起点，再斜切到右边
                drawutil::PaintThickSegment(fc, l, top, r - fold, top, th, c1, square);
                drawutil::PaintThickSegment(fc, r - fold, top, r, top + fold, th, c2, square);
                // 折角内的小 L（横+竖），形成折纸效果
                drawutil::PaintThickSegment(fc, r - fold, top + fold, r - fold + fold * 0.60f, top + fold, th, c2, square);
                drawutil::PaintThickSegment(fc, r - fold + fold * 0.60f, top + fold, r - fold + fold * 0.60f, top, th, c2, square);
                break;
            }

            case IconGlyph::Folder: {
                // 文件夹：下方主体大圆角矩形 + 左上角标签凸起。
                const float l = cx - h * 0.72f;
                const float r = cx + h * 0.72f;
                const float top = cy - h * 0.34f;
                const float bot = cy + h * 0.68f;
                const bool square = false;
                PaintOutlineRoundedRect(fc, l, top, r - l, bot - top, h * 0.10f, th, c1);
                // 标签：左上凸起的短折线
                const float tabTop = cy - h * 0.66f;
                const float tabX = cx - h * 0.18f;
                drawutil::PaintThickSegment(fc, l, top, l, tabTop + h * 0.12f, th, c2, square);
                drawutil::PaintThickSegment(fc, l, tabTop + h * 0.12f, l + h * 0.14f, tabTop, th, c2, square);
                drawutil::PaintThickSegment(fc, l + h * 0.14f, tabTop, tabX, tabTop, th, c2, square);
                drawutil::PaintThickSegment(fc, tabX, tabTop, tabX + h * 0.10f, top, th, c2, square);
                break;
            }

            case IconGlyph::Save: {
                // 软盘：外框圆角矩形 + 顶部标签窗 + 下方主体分隔。
                const float l = cx - h * 0.66f;
                const float r = cx + h * 0.66f;
                const float top = cy - h * 0.70f;
                const float bot = cy + h * 0.70f;
                PaintOutlineRoundedRect(fc, l, top, r - l, bot - top, h * 0.10f, th, c1);
                // 顶部标签小窗（右上）
                const float lw = h * 0.52f;
                const float lh = h * 0.44f;
                const float lx = r - h * 0.14f - lw;
                const float ly = top + h * 0.14f;
                PaintOutlineRoundedRect(fc, lx, ly, lw, lh, h * 0.06f, th, c2);
                // 中部横分隔线（软盘主体）
                drawutil::PaintThickSegment(fc, l + h * 0.12f, cy + h * 0.10f,
                    r - h * 0.12f, cy + h * 0.10f, th, c3, false);
                break;
            }

            case IconGlyph::Undo:
            case IconGlyph::Redo: {
                // 圆形箭头：约 300° 的开口圆弧 + 端点箭头。
                // Undo 逆时针（箭头在起点，指向角度减小方向）；Redo 顺时针（箭头在终点）。
                const bool undo = (g == IconGlyph::Undo);
                const float rr = h * 0.58f;
                const float a0 = 0.15f * drawutil::kPi;      // 27°
                const float a1 = 1.85f * drawutil::kPi;      // 333°
                drawutil::PaintArc(fc, cx, cy, rr, a0, a1, th, c1, 30);
                const float tipA = undo ? a0 : a1;
                const float tx = cx + rr * std::cos(tipA);
                const float ty = cy + rr * std::sin(tipA);
                // 切线方向：逆时针 = -(切线)，顺时针 = +切线
                float dx = -std::sin(tipA);
                float dy = std::cos(tipA);
                if (undo) { dx = -dx; dy = -dy; }
                PaintArrowHead(fc, tx, ty, dx, dy, h * 0.34f, th, c2);
                break;
            }

            case IconGlyph::Image: {
                // 图片：圆角矩形外框 + 左上小太阳 + 底部山峰折线。
                const float l = cx - h * 0.74f;
                const float r = cx + h * 0.74f;
                const float top = cy - h * 0.62f;
                const float bot = cy + h * 0.62f;
                PaintOutlineRoundedRect(fc, l, top, r - l, bot - top, h * 0.12f, th, c1);
                // 太阳
                const float sunR = std::max(th * 0.9f, h * 0.13f);
                drawutil::PaintCircle(fc, l + h * 0.34f, top + h * 0.32f, sunR, c2);
                // 山峰折线：左下 -> 峰1 -> 谷 -> 峰2 -> 右下
                const float baseY = bot - h * 0.10f;
                drawutil::PaintThickSegment(fc, l + h * 0.10f, baseY,
                    cx - h * 0.16f, cy + h * 0.06f, th, c3);
                drawutil::PaintThickSegment(fc, cx - h * 0.16f, cy + h * 0.06f,
                    cx + h * 0.14f, cy + h * 0.44f, th, c3);
                drawutil::PaintThickSegment(fc, cx + h * 0.14f, cy + h * 0.44f,
                    cx + h * 0.42f, cy + h * 0.20f, th, c3);
                drawutil::PaintThickSegment(fc, cx + h * 0.42f, cy + h * 0.20f,
                    r - h * 0.10f, baseY, th, c3);
                break;
            }

            case IconGlyph::TriangleDown: {
                // 空心倒三角：水平顶边 + 两条斜边，尖朝下。
                const float halfW = h * 0.66f;
                const float top = cy - h * 0.36f;
                const float tipY = cy + h * 0.52f;
                const bool square = false;
                drawutil::PaintThickSegment(fc, cx - halfW, top, cx + halfW, top, th, c1, square);
                drawutil::PaintThickSegment(fc, cx - halfW, top, cx, tipY, th, c1, square);
                drawutil::PaintThickSegment(fc, cx + halfW, top, cx, tipY, th, c1, square);
                break;
            }

            case IconGlyph::Sparkles: {
                // 闪光：一大两小四角星。半宽与半高保持约 1:2.3 的菱形比例，
                // 旧版 wid=h*0.16/0.07/0.06、len=h*0.72/0.30/0.24 宽高比约 1:4.5，
                // 细长菱形在像素栅格化后退化成 1~2px 宽的竖条，这里收窄长宽比并
                // 把大星半高提到 0.82h，确保 40px 下星形高度达到约 28px。
                const auto star = [&](float sx, float sy, float len, float wid, const Color4f& col) {
                    const std::vector<Vec2> v{
                        Vec2{ sx, sy - len }, Vec2{ sx + wid, sy },
                        Vec2{ sx, sy + len }, Vec2{ sx - wid, sy },
                    };
                    fc.AddShape(PolygonShape(v, true), col, 0.f, 0.f, 0.f, 0.f, 0.f);
                };
                star(cx, cy, h * 0.82f, h * 0.36f, c1);
                star(cx + h * 0.56f, cy - h * 0.50f, h * 0.34f, h * 0.14f, c2);
                star(cx - h * 0.52f, cy + h * 0.46f, h * 0.27f, h * 0.11f, c3);
                break;
            }

            case IconGlyph::Square: {
                // 空心正方形：四条边，方角帽。
                const float r = h * 0.52f;
                const bool square = false;
                drawutil::PaintThickSegment(fc, cx - r, cy - r, cx + r, cy - r, th, c1, square);
                drawutil::PaintThickSegment(fc, cx + r, cy - r, cx + r, cy + r, th, c1, square);
                drawutil::PaintThickSegment(fc, cx + r, cy + r, cx - r, cy + r, th, c1, square);
                drawutil::PaintThickSegment(fc, cx - r, cy + r, cx - r, cy - r, th, c1, square);
                break;
            }

            case IconGlyph::Zekit: {
                // Zekit 标志：实心六边形 + 镂空 Z（与官方 logo 一致）。
                // 六边形用 slot1（c1）填充；Z 用 slot2（c2）绘制。把 slot2 设为背景色
                // 即形成"负空间"镂空效果；默认单色时 c2 回退到 c1，Z 与六边形同色。
                const float R = h * 0.72f;                   // 六边形外接半径
                // 尖顶六边形：顶点从正上方开始，每 60° 一个。
                Vec2 hex[6];
                for (int i = 0; i < 6; ++i) {
                    const float a = -drawutil::kPi * 0.5f + i * drawutil::kPi / 3.0f;
                    hex[i] = Vec2{ cx + R * std::cos(a), cy + R * std::sin(a) };
                }
                // 实心六边形（slot1）
                const std::vector<Vec2> hexPts{ hex[0], hex[1], hex[2], hex[3], hex[4], hex[5] };
                fc.AddShape(PolygonShape(hexPts, true), c1, 0.f, 0.f, 0.f, 0.f, 0.f);
                // 镂空 Z（slot2）：上横条 + 斜条 + 下横条。
                // 比例对齐官方 logo：Z 宽≈0.57×六边形宽、高≈0.51×六边形高；
                // 斜条明显比横条粗（水平厚≈2.3×bar），且右上/左下端与横条端部齐平。
                const float zw = h * 0.36f;                  // Z 半宽
                const float zh = h * 0.37f;                  // Z 半高
                const float bar = std::max(th, h * 0.14f);   // 笔画粗细
                const float diagW = bar * 2.3f;              // 斜条水平厚度（粗壮感的来源）
                // 上横条
                const std::vector<Vec2> top{
                    Vec2{ cx - zw, cy - zh }, Vec2{ cx + zw, cy - zh },
                    Vec2{ cx + zw, cy - zh + bar }, Vec2{ cx - zw, cy - zh + bar },
                };
                fc.AddShape(PolygonShape(top, true), c2, 0.f, 0.f, 0.f, 0.f, 0.f);
                // 斜条：右上端与上横条右端齐平，左下端与下横条左端齐平
                const std::vector<Vec2> diag{
                    Vec2{ cx + zw - diagW, cy - zh + bar },
                    Vec2{ cx + zw,         cy - zh + bar },
                    Vec2{ cx - zw + diagW, cy + zh - bar },
                    Vec2{ cx - zw,         cy + zh - bar },
                };
                fc.AddShape(PolygonShape(diag, true), c2, 0.f, 0.f, 0.f, 0.f, 0.f);
                // 下横条
                const std::vector<Vec2> bot{
                    Vec2{ cx - zw, cy + zh - bar }, Vec2{ cx + zw, cy + zh - bar },
                    Vec2{ cx + zw, cy + zh }, Vec2{ cx - zw, cy + zh },
                };
                fc.AddShape(PolygonShape(bot, true), c2, 0.f, 0.f, 0.f, 0.f, 0.f);
                break;
            }

            default:
                break;
            }
        }

    }

    void DrawIconGlyph(FrameCollector& fc, IconGlyph g, float cx, float cy,
        float size, float stroke, const Color4f& c) {
        const Color4f parts[Icon::PartSlotCount] = { c, c, c };
        DrawGlyph(fc, g, cx, cy, size, stroke, c, parts);
    }

    Icon::Icon(IconGlyph glyph)
        : glyph_(glyph) {
        ApplyTheme(Themes::Light());
        SetFocusable(false);
        SetDefaultSize(16.0f, 16.0f);
    }

    void Icon::SetGlyph(IconGlyph glyph) {
        if (rejectIfMovedFrom(__func__)) return;
        glyph_ = glyph;
        imagePath_.clear();
        imageResId_ = 0;
        RequestWindowRedraw();
    }

    void Icon::SetImage(std::string path) {
        if (rejectIfMovedFrom(__func__)) return;
        imagePath_ = std::move(path);
        imageResId_ = 0;
        RequestWindowRedraw();
    }

    void Icon::SetImageFromResource(int resId) {
        if (rejectIfMovedFrom(__func__)) return;
        imageResId_ = resId;
        imagePath_.clear();
        RequestWindowRedraw();
    }

    void Icon::ClearImage() {
        if (rejectIfMovedFrom(__func__)) return;
        imagePath_.clear();
        imageResId_ = 0;
        RequestWindowRedraw();
    }

    void Icon::ClearImageResource() {
        if (rejectIfMovedFrom(__func__)) return;
        imageResId_ = 0;
        RequestWindowRedraw();
    }

    void Icon::SetImageTint(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        imageTint_ = c;
        RequestWindowRedraw();
    }

    void Icon::SetIconSize(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        sizeOverride_ = (px > 0.0f) ? px : 0.0f;
        markStyled();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void Icon::SetColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        color_ = c;
        glyphSet_ = true;
        markStyled();
        RequestWindowRedraw();
    }

    void Icon::SetPartColor(int slot, const Color4f& col) {
        if (rejectIfMovedFrom(__func__)) return;
        if (slot < 1 || slot > PartSlotCount) return;
        partColors_[slot - 1] = col;
        partSet_[slot - 1] = true;
        markStyled();
        RequestWindowRedraw();
    }

    bool Icon::hasPartColor(int slot) const {
        if (slot < 1 || slot > PartSlotCount) return false;
        return partSet_[slot - 1];
    }

    Color4f Icon::partColor(int slot) const {
        if (slot >= 1 && slot <= PartSlotCount && partSet_[slot - 1])
            return partColors_[slot - 1];
        return color_;   // unset -> fall back to primary color
    }

    void Icon::ClearPartColors() {
        if (rejectIfMovedFrom(__func__)) return;
        for (int i = 0; i < PartSlotCount; ++i) partSet_[i] = false;
        RequestWindowRedraw();
    }

    void Icon::SetStroke(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        strokeOverride_ = (px > 0.0f) ? px : 0.0f;
        markStyled();
        RequestWindowRedraw();
    }

    void Icon::ApplyTheme(const Theme& t) {
        if (!glyphSet_) color_ = t.icon.color;
        themeSize_ = (t.icon.size > 0.0f) ? t.icon.size : 16.0f;
        themeStroke_ = (t.icon.stroke > 0.0f) ? t.icon.stroke : 1.6f;

        box_.colors = MultiStateColors{};
        box_.border = Border{};
        box_.padding = Padding{};
        box_.radiusMode = RadiusMode::None;
        box_.shadow.enabled = false;
        box_.outline.enabled = false;
        box_.opacity = 1.0f;
    }

    float Icon::resolvedSize() const {
        return sizeOverride_ > 0.0f ? sizeOverride_ : themeSize_;
    }

    float Icon::resolvedStroke() const {
        return strokeOverride_ > 0.0f ? strokeOverride_ : themeStroke_;
    }

    float Icon::hintWidth() const { return prefWidth() > 0.0f ? prefWidth() : resolvedSize(); }
    float Icon::hintHeight() const { return prefHeight() > 0.0f ? prefHeight() : resolvedSize(); }

    void Icon::paintContent(FrameCollector& fc) const {
        const float s = std::min(width(), height());
        if (s <= 0.0f) return;
        // disabled 整体淡出（默认 0.45，theme.disabledOpacity 可配置）；normal 状态倍率 1，不入栈。
        const FrameCollector::OpacityGuard disabledFade(fc,
            isEnabled() ? 1.0f : fc.GetTheme().disabledOpacity);

        const float cx = x() + width() * 0.5f;
        const float cy = y() + height() * 0.5f;

        if (hasImage() || hasResourceImage()) {
            Color4f tint = imageTint_;
            tint.a *= box_.opacity;
            if (hasResourceImage())
                fc.AddImageResource(imageResId_, cx - s * 0.5f, cy - s * 0.5f, s, s,
                    BgImageDrawMode::Fit, BgImageHAlign::Center, BgImageVAlign::Middle, tint);
            else
                fc.AddImage(imagePath_, cx - s * 0.5f, cy - s * 0.5f, s, s,
                    BgImageDrawMode::Fit, BgImageHAlign::Center, BgImageVAlign::Middle, tint);
            return;
        }

        Color4f c = color_;
        c.a *= box_.opacity;
        // Resolve part colors: each unset slot falls back to the (opacity-scaled) primary
        // color, so a glyph stays single-color until the user colors individual parts.
        Color4f parts[PartSlotCount];
        for (int i = 0; i < PartSlotCount; ++i) {
            parts[i] = partColor(i + 1);
            parts[i].a *= box_.opacity;
        }
        DrawGlyph(fc, glyph_, cx, cy, s * 0.86f, resolvedStroke(), c, parts);
    }

}
