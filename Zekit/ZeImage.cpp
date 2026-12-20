
#include "pch.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "include/ZeImage.h"
#include "include/Zekit.h"
#include "ZeDrawUtil.h"

namespace Kit {

    namespace {
        constexpr float kDefaultW = 160.0f;
        constexpr float kDefaultH = 120.0f;
    }

    Image::Image(std::string path)
        : path_(std::move(path)) {
        ApplyTheme(Themes::Light());
        SetFocusable(false);
        SetDefaultSize(kDefaultW, kDefaultH);
    }

    void Image::clearFrame() {
        if (!frameCleared_) placeholderBox_ = box_;
        frameCleared_ = true;
        box_.colors = MultiStateColors{};
        box_.border = Border{};
        box_.shadow.enabled = false;
        box_.outline.enabled = false;
    }

    void Image::restoreFrame() {
        if (!frameCleared_) return;
        box_ = placeholderBox_;
        frameCleared_ = false;
    }

    bool Image::sourceFileExists() const {
        if (path_.empty()) return false;
        std::error_code ec;
        return std::filesystem::exists(path_, ec)
            && !std::filesystem::is_directory(path_, ec);
    }

    void Image::SetSource(std::string path) {
        if (rejectIfMovedFrom(__func__)) return;
        path_ = std::move(path);
        if (hasSource() && sourceFileExists()) clearFrame();
        else restoreFrame();
        RequestWindowRedraw();
    }

    void Image::SetDrawMode(BgImageDrawMode mode) {
        if (rejectIfMovedFrom(__func__)) return;
        drawMode_ = mode;
        RequestWindowRedraw();
    }

    void Image::SetImageAlign(BgImageHAlign h, BgImageVAlign v) {
        if (rejectIfMovedFrom(__func__)) return;
        hAlign_ = h;
        vAlign_ = v;
        RequestWindowRedraw();
    }

    void Image::SetTint(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        tint_ = c;
        RequestWindowRedraw();
    }

    void Image::SetAspectRatio(float ratio) {
        if (rejectIfMovedFrom(__func__)) return;
        aspectRatio_ = (ratio > 0.0f) ? ratio : 0.0f;
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void Image::SetCornerRadius(float radius) {
        if (rejectIfMovedFrom(__func__)) return;
        box_.radiusMode = RadiusMode::Custom;
        box_.customRadius = (radius > 0.0f) ? radius : 0.0f;
        markStyled();
        RequestWindowRedraw();
    }

    void Image::SetPlaceholderColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        placeholderSet_ = true;
        placeholderColor_ = c;
        markStyled();
        RequestWindowRedraw();
    }

    const BoxStyle& Image::themeBox(const Theme& t) const {
        return t.image.box;
    }

    WidgetState Image::currentState() const {
        return isEnabled() ? WidgetState::Normal : WidgetState::Disabled;
    }

    void Image::ApplyTheme(const Theme& t) {
        BoxWidget::ApplyTheme(t);

        // Placeholder state always shows a visible 1px frame using the dedicated token.
        // Fallback chain: placeholderBorder -> t.border -> image.box border -> card border.
        Color4f pb = t.image.placeholderBorder;
        if (pb.a <= 0.0f) pb = t.border;
        if (pb.a <= 0.0f) pb = t.image.box.colors.get(WidgetState::Normal).border;
        if (pb.a <= 0.0f) pb = t.card.box.colors.get(WidgetState::Normal).border;
        if (pb.a > 0.0f) {
            box_.colors.get(WidgetState::Normal).border = pb;
            Border& b = box_.border;
            if (b.width[Border::Top] <= 0.0f && b.width[Border::Right] <= 0.0f &&
                b.width[Border::Bottom] <= 0.0f && b.width[Border::Left] <= 0.0f) {
                b.width[Border::Top] = b.width[Border::Right] =
                    b.width[Border::Bottom] = b.width[Border::Left] = 1.0f;
            }
        }

        if (!placeholderSet_) placeholderColor_ = t.image.placeholderColor;
        placeholderGlyph_ = t.image.placeholderGlyph;
        placeholderBox_ = box_;
        frameCleared_ = false;
        if (hasSource() && sourceFileExists()) clearFrame();
    }

    float Image::hintWidth() const {
        if (prefWidth() > 0.0f) return prefWidth();
        if (aspectRatio_ > 0.0f && prefHeight() > 0.0f) return prefHeight() * aspectRatio_;
        return kDefaultW;
    }

    float Image::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();
        if (aspectRatio_ > 0.0f && prefWidth() > 0.0f) return prefWidth() / aspectRatio_;
        return kDefaultH;
    }

    void Image::paintContent(FrameCollector& fc) const {
        const float w = width();
        const float h = height();
        if (w <= 0.0f || h <= 0.0f) return;

        // disabled 整体淡出（默认 0.45，theme.disabledOpacity 可配置）；normal 状态倍率 1，不入栈。
        const FrameCollector::OpacityGuard disabledFade(fc,
            isEnabled() ? 1.0f : fc.GetTheme().disabledOpacity);

        const BoxStyle* frame = &box_;
        if (hasSource()) {
            const float bl = box_.border.width[Border::Left];
            const float bt = box_.border.width[Border::Top];
            const float br = box_.border.width[Border::Right];
            const float bb = box_.border.width[Border::Bottom];
            const float cx = x() + bl + box_.padding.left;
            const float cy = y() + bt + box_.padding.top;
            const float cw = std::max(0.0f, w - bl - br - box_.padding.left - box_.padding.right);
            const float ch = std::max(0.0f, h - bt - bb - box_.padding.top - box_.padding.bottom);
            if (cw <= 0.0f || ch <= 0.0f) return;

            Color4f tint = tint_;
            tint.a *= box_.opacity;
            bool isSvg = false;
            if (path_.size() >= 4) {
                const std::string_view tail = std::string_view(path_).substr(path_.size() - 4);
                auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; };
                isSvg = lower(tail[0]) == '.' && lower(tail[1]) == 's' &&
                        lower(tail[2]) == 'v' && lower(tail[3]) == 'g';
            }
            bool painted = false;
            if (isSvg) {
                const uint32_t tw = static_cast<uint32_t>(std::clamp<long>(std::lround(cw), 1, 16384));
                const uint32_t th = static_cast<uint32_t>(std::clamp<long>(std::lround(ch), 1, 16384));
                painted = fc.AddImageSized(path_, cx, cy, cw, ch, tw, th,
                    drawMode_, hAlign_, vAlign_, tint);
            } else {
                painted = fc.AddImage(path_, cx, cy, cw, ch, drawMode_, hAlign_, vAlign_, tint);
            }
            if (painted) {
                return;
            }
            // Load failure falls through to the same placeholder state as an empty
            // source. If the box frame was dropped for the sourced state, repaint the
            // saved placeholder chrome here (BoxWidget::Paint already ran).
            if (!frameCleared_) {
                // Frame was already painted by BoxWidget::Paint.
            }
            else {
                const BoxStyle& pb = placeholderBox_;
                const Color4f body = pb.colors.get(WidgetState::Normal).background;
                const Color4f border = pb.colors.get(WidgetState::Normal).border;
                const float bw = std::max(std::max(pb.border.width[Border::Left], pb.border.width[Border::Right]),
                    std::max(pb.border.width[Border::Top], pb.border.width[Border::Bottom]));
                const float radius = resolveRadius(pb, fc.GetTheme());
                drawutil::PaintBox(fc, x(), y(), w, h, radius, bw,
                    Color4f{ border.r, border.g, border.b, border.a * pb.opacity },
                    Color4f{ body.r, body.g, body.b, body.a * pb.opacity });
                frame = &pb;
            }
        }

        const float bl = frame->border.width[Border::Left];
        const float bt = frame->border.width[Border::Top];
        const float br = frame->border.width[Border::Right];
        const float bb = frame->border.width[Border::Bottom];
        const float cx = x() + bl + frame->padding.left;
        const float cy = y() + bt + frame->padding.top;
        const float cw = std::max(0.0f, w - bl - br - frame->padding.left - frame->padding.right);
        const float ch = std::max(0.0f, h - bt - bb - frame->padding.top - frame->padding.bottom);
        if (cw <= 0.0f || ch <= 0.0f) return;

        Color4f ph = placeholderColor_;
        ph.a *= box_.opacity;
        // Placeholder fill follows the same corner radius as the frame minus the border.
        float outerRadius = resolveRadius(*frame, fc.GetTheme());
        if (frame->radiusMode == RadiusMode::Capsule)
            outerRadius = 0.5f * std::min(w, h);
        const float maxBorder = std::max(std::max(bl, bt), std::max(br, bb));
        const float innerRadius = std::max(0.0f, outerRadius - maxBorder);
        drawutil::PaintRoundedRect(fc, cx, cy, cw, ch, innerRadius, ph);

        Color4f g = placeholderGlyph_;
        g.a *= box_.opacity;
        if (g.a > 0.0f) {
            const float s = std::min(cw, ch) * 0.5f;
            const float midX = cx + cw * 0.5f;
            const float baseY = cy + ch * 0.5f + s * 0.42f;

            const std::vector<Vec2> leftTri{
                Vec2{ midX - s * 0.62f, baseY },
                Vec2{ midX - s * 0.16f, baseY - s * 0.80f },
                Vec2{ midX + s * 0.22f, baseY },
            };
            const std::vector<Vec2> rightTri{
                Vec2{ midX - s * 0.06f, baseY },
                Vec2{ midX + s * 0.42f, baseY - s * 1.05f },
                Vec2{ midX + s * 0.96f, baseY },
            };
            fc.AddShape(PolygonShape(leftTri, true), g, 0.f, 0.f, 0.f, 0.f, 0.f);
            fc.AddShape(PolygonShape(rightTri, true), g, 0.f, 0.f, 0.f, 0.f, 0.f);
            drawutil::PaintCircle(fc, midX + s * 0.52f, baseY - s * 0.92f, s * 0.15f, g);
        }
    }

}
