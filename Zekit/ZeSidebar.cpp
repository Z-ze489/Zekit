
#include "pch.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "include/ZeSidebar.h"
#include "include/Zekit.h"
#include "ZeValueAnim.h"

#include "ZeDrawUtil.h"
#include "ZeFrameCollector.h"

namespace Kit {

    namespace {
        constexpr float kDefaultRowHeight = 34.0f;
        constexpr float kDefaultHeadHeight = 36.0f;
        constexpr float kDefaultPad = 8.0f;
        constexpr float kRowTextPad = 12.0f;
        constexpr float kFallbackW = 180.0f;
        constexpr float kActiveRowAlpha = 0.14f;

        bool HasVisibleChild(const Panel& panel) {
            for (Widget* c : panel.children())
                if (c && c->isVisible()) return true;
            return false;
        }
    }

    Sidebar::Sidebar() {
        SetOrientation(StripOrientation::Vertical);

        Panel headerHost;
        headerHost.SetDirection(FlexDirection::Row);
        headerHost.SetAlign(AlignItems::Center);
        headerHost.SetGap(6.0f, 6.0f);
        headerPanel_ = &AddChild(std::move(headerHost));
        headerPanel_->SetVisible(false);

        Panel footerHost;
        footerHost.SetDirection(FlexDirection::Row);
        footerHost.SetAlign(AlignItems::Center);
        footerHost.SetGap(6.0f, 6.0f);
        footerPanel_ = &AddChild(std::move(footerHost));
        footerPanel_->SetVisible(false);

        ApplyTheme(Themes::Light());

        syncPadding();

        SetFocusable(true);

        SetDefaultSize(kFallbackW, 0.0f);
    }

    void Sidebar::ApplyTheme(const Theme& t) {
        ItemStripBase::ApplyTheme(t);

        bodyPad_ = (t.sidebar.padding > 0.0f) ? t.sidebar.padding : kDefaultPad;
        headerMinHeight_ = (t.sidebar.headerHeight > 0.0f)
            ? t.sidebar.headerHeight
            : ((t.ctrlHM > 0.0f) ? t.ctrlHM : kDefaultHeadHeight);
        footerMinHeight_ = (t.sidebar.footerHeight > 0.0f)
            ? t.sidebar.footerHeight
            : ((t.ctrlHM > 0.0f) ? t.ctrlHM : kDefaultHeadHeight);

        if (headerPanel_) {
            headerPanel_->SetPadding(t.sidebar.headerPadding, t.sidebar.headerPadding);
            headerPanel_->SetGap(t.sidebar.headerGap, t.sidebar.headerGap);
        }
        if (footerPanel_) {
            footerPanel_->SetPadding(t.sidebar.footerPadding, t.sidebar.footerPadding);
            footerPanel_->SetGap(t.sidebar.footerGap, t.sidebar.footerGap);
        }

        if (indicatorColor_.a <= 0.0f)
            indicatorColor_ = t.itemStrip.itemActiveColor.a > 0.0f
                ? t.itemStrip.itemActiveColor
                : t.primary;

        if (styleTheme_.itemActiveColor.a > 0.0f)
            styleTheme_.itemActiveColor.a =
                std::min(styleTheme_.itemActiveColor.a, kActiveRowAlpha);

        syncPadding();
        Invalidate();
    }

    void Sidebar::syncPadding() {
        const bool showHead = !collapsed_ && hasHeaderContent();
        const bool showFoot = !collapsed_ && hasFooterContent();

        headerHeight_ = showHead ? resolvedHeaderHeight() : 0.0f;
        footerHeight_ = showFoot ? resolvedFooterHeight() : 0.0f;

        const float top = bodyPad_ + headerHeight_;
        const float bottom = bodyPad_ + footerHeight_;
        SetPadding(bodyPad_, top, bodyPad_, bottom);
    }

    bool Sidebar::hasHeaderContent() const {
        if (!header_.empty()) return true;
        return headerPanel_ && HasVisibleChild(*headerPanel_);
    }

    bool Sidebar::hasFooterContent() const {
        if (!footer_.empty()) return true;
        return footerPanel_ && HasVisibleChild(*footerPanel_);
    }

    float Sidebar::resolvedHeaderHeight() const {
        if (headerHeightOverride_ > 0.0f) return headerHeightOverride_;

        float h = (headerMinHeight_ > 0.0f) ? headerMinHeight_ : kDefaultHeadHeight;
        if (headerPanel_ && HasVisibleChild(*headerPanel_))
            h = std::max(h, headerPanel_->hintHeight());
        return h;
    }

    float Sidebar::resolvedFooterHeight() const {
        if (footerHeightOverride_ > 0.0f) return footerHeightOverride_;

        float h = (footerMinHeight_ > 0.0f) ? footerMinHeight_ : kDefaultHeadHeight;
        if (footerPanel_ && HasVisibleChild(*footerPanel_))
            h = std::max(h, footerPanel_->hintHeight());
        return h;
    }

    int Sidebar::AddItem(std::string label, bool enabled) {
        return ItemStripBase::AddItem(std::move(label), enabled);
    }

    void Sidebar::SetItems(const std::vector<std::string>& labels) {
        ItemStripBase::SetItems(labels);
        RequestWindowRedraw();
    }

    void Sidebar::SetHeader(std::string text) {
        if (rejectIfMovedFrom(__func__)) return;
        header_ = std::move(text);
        if (headerPanel_) headerPanel_->ClearChildren();
        syncPadding();
        Invalidate();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void Sidebar::SetFooter(std::string text) {
        if (rejectIfMovedFrom(__func__)) return;
        footer_ = std::move(text);
        if (footerPanel_) footerPanel_->ClearChildren();
        syncPadding();
        Invalidate();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void Sidebar::SetHeaderHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        headerHeightOverride_ = (h > 0.0f) ? h : -1.0f;
        syncPadding();
        Invalidate();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void Sidebar::SetFooterHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        footerHeightOverride_ = (h > 0.0f) ? h : -1.0f;
        syncPadding();
        Invalidate();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void Sidebar::SetCollapsed(bool collapsed) {
        if (collapsed_ == collapsed) return;
        collapsed_ = collapsed;

        float target = 0.0f;
        if (collapsed_) {
            const float w = width();
            expandedWidth_ = (w > collapsedWidth_) ? w : 0.0f;
            target = collapsedWidth_;
        }
        else {
            target = (expandedWidth_ > 0.0f) ? expandedWidth_ : kFallbackW;
        }

        if (animated_) {
            startWidthAnimation(target);
        }
        else {
            if (collapsed_) {
                SetDefaultSize(collapsedWidth_, 0.0f);
                SetWidth(collapsedWidth_);
            }
            else {
                SetDefaultSize(kFallbackW, 0.0f);
                SetWidth(target);
            }
        }

        syncPadding();

        Invalidate();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void Sidebar::SetAnimation(bool on) {
        if (animated_ == on) {
            RequestWindowRedraw();
            return;
        }
        animated_ = on;
        if (!on && animating_) {
            const float target = animToW_;
            applyFinalWidth(target);
            Invalidate();
            notifyLayoutInputChanged();
        }
        RequestWindowRedraw();
    }

    void Sidebar::SetAnimationDuration(int ms) {
        animMs_ = (ms < 1) ? 1 : ms;
        RequestWindowRedraw();
    }

    float Sidebar::animatedWidthNow() const {
        const long long now = detail::NowMs();
        if (now == animSampleMs_) return animSampleW_;

        const long long elapsed = now - animStartMs_;
        const float dur = static_cast<float>(animMs_);
        float t = (dur <= 0.0f) ? 1.0f : static_cast<float>(elapsed) / dur;
        if (t < 0.0f) t = 0.0f;
        if (t >= 1.0f) {
            animSampleMs_ = now;
            animSampleW_ = animToW_;
            return animSampleW_;
        }
        const float e = 1.0f - std::pow(1.0f - t, 3.0f);
        animSampleMs_ = now;
        animSampleW_ = animFromW_ + (animToW_ - animFromW_) * e;
        return animSampleW_;
    }

    void Sidebar::applyFinalWidth(float target) {
        animating_ = false;
        animSampleMs_ = -1;

        const float wantDefault = collapsed_ ? collapsedWidth_ : kFallbackW;
        if (std::fabs(defaultWidth() - wantDefault) > 0.01f)
            SetDefaultSize(wantDefault, 0.0f);
        if (std::fabs(width() - target) > 0.01f || std::fabs(prefWidth() - target) > 0.01f)
            SetWidth(target);
    }

    void Sidebar::startWidthAnimation(float target) {
        const float from = (width() > 0.0f) ? width() : target;
        animFromW_ = from;
        animToW_ = target;
        animStartMs_ = detail::NowMs();
        animSampleMs_ = -1;
        animSampleW_ = from;

        const float wantDefault = collapsed_ ? collapsedWidth_ : kFallbackW;
        if (std::fabs(defaultWidth() - wantDefault) > 0.01f)
            SetDefaultSize(wantDefault, 0.0f);

        if (std::fabs(from - target) <= 0.5f) {
            applyFinalWidth(target);
            return;
        }

        animating_ = true;
        // Clear the pref width so layout asks hintWidth() (our eased width) each frame,
        // while keeping the widget's current width unchanged right after the call.
        Widget::SetWidth(0.0f);
        LayoutAccess::SetActual(*this, from, height());
    }

    void Sidebar::stepAnimation() const {
        if (!animating_) return;

        const long long now = detail::NowMs();
        const long long elapsed = now - animStartMs_;
        if (elapsed >= animMs_) {
            animating_ = false;
            Sidebar* self = const_cast<Sidebar*>(this);
            self->applyFinalWidth(animToW_);
            return;
        }

        // Keep the parent layout ticking (width changes every frame) and request the next frame.
        const_cast<Sidebar*>(this)->notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void Sidebar::SetCollapsedWidth(float w) {
        collapsedWidth_ = (w > 0.0f) ? w : 0.0f;
        if (collapsed_) {
            SetWidth(collapsedWidth_);
            Invalidate();
            notifyLayoutInputChanged();
        }
        RequestWindowRedraw();
    }

    void Sidebar::SetIndicatorWidth(float w) {
        indicatorWidth_ = (w > 0.0f) ? w : 0.0f;
        markStyled();
        RequestWindowRedraw();
    }

    void Sidebar::SetIndicatorColor(const Color4f& c) {
        indicatorColor_ = c;
        markStyled();
        RequestWindowRedraw();
    }

    bool Sidebar::includesChildInLayout(const Widget* child) const {
        return child != headerPanel_ && child != footerPanel_;
    }

    void Sidebar::DoLayout() {
        syncPadding();

        // Arrange any ordinary children in the item area, then place the rich chrome bands manually.
        Panel::DoLayout();

        const bool showHead = !collapsed_ && !animating_ && hasHeaderContent();
        const bool showFoot = !collapsed_ && !animating_ && hasFooterContent();

        auto placeBand = [this](Panel* panel, bool shown, float bandH, bool top) {
            if (!panel) return;
            panel->SetVisible(shown);
            if (!shown || bandH <= 0.0f) return;

            const float px = x() + bodyPad_;
            const float py = top ? (y() + bodyPad_) : (y() + height() - bodyPad_ - bandH);
            const float pw = std::max(0.0f, width() - bodyPad_ * 2.0f);
            LayoutAccess::SetActualPosition(*panel, px, py);
            LayoutAccess::SetActual(*panel, pw, bandH);
        };

        placeBand(headerPanel_, showHead, headerHeight_, true);
        placeBand(footerPanel_, showFoot, footerHeight_, false);
    }

    bool Sidebar::clipChildrenRect(float& x, float& y, float& w, float& h) const {
        // The rich header/footer panels live in the header/footer bands, which sit outside
        // the item area. The inherited LayoutBase clip (content area minus padding) would cull
        // them, so expose the whole sidebar; each band panel clips its own content.
        x = this->x();
        y = this->y();
        w = width();
        h = height();
        return true;
    }

    float Sidebar::measureStripItem(int index) const {
        (void)index;
        if (styleTheme_.itemHeight > 0.0f) return styleTheme_.itemHeight;
        return kDefaultRowHeight;
    }

    void Sidebar::paintStripItem(FrameCollector& fc, int index, const ItemRect& r) const {
        if (index < 0 || index >= static_cast<int>(itemCount())) return;
        if (r.w <= 0.0f || r.h <= 0.0f) return;

        const bool active = (index == currentIndex());
        const bool enabled = isItemEnabled(index);
        const bool hovered = enabled && (index == hoverIndex());

        Color4f bg{ 0.0f, 0.0f, 0.0f, 0.0f };
        if (active)          bg = styleTheme_.itemActiveColor;
        else if (hovered)    bg = styleTheme_.itemHoverColor;
        if (bg.a > 0.0f)
            drawutil::PaintRoundedRect(fc, r.x, r.y, r.w, r.h, styleTheme_.radius, bg);

        if (active && indicatorWidth_ > 0.0f && indicatorColor_.a > 0.0f) {
            const float barH = r.h * 0.62f;
            drawutil::PaintRoundedRect(fc, r.x, r.y + (r.h - barH) * 0.5f,
                indicatorWidth_, barH, indicatorWidth_ * 0.5f, indicatorColor_);
        }

        const TextStyle& ts = itemTextStyle(index);
        const FontDesc& font = ts.font;

        Color4f fg = ts.colors.get(WidgetState::Normal).text;
        if (!enabled && styleTheme_.disabledColor.a > 0.0f) fg = styleTheme_.disabledColor;

        const std::string& label = itemLabel(index);
        const float textX = r.x + kRowTextPad + (active ? indicatorWidth_ : 0.0f);
        const float textW = std::max(0.0f, r.x + r.w - textX - kRowTextPad);
        if (textW <= 0.0f) return;

        std::string shown = label;
        TextMetrics tm = fc.MeasureText(shown, font);
        if (tm.width > textW) {
            shown = drawutil::Ellipsize(fc, label, font, textW);
            tm = fc.MeasureText(shown, font);
        }
        if (tm.width <= 0.0f) return;

        const float ty = r.y + (r.h - tm.height) * 0.5f;
        fc.AddText(shown, font, textX, ty + tm.ascent, fg);
    }

    void Sidebar::OnCurrentChangedByUser(int index) {
        WidgetHandle<Sidebar> self(*this);
        {
            auto cb = onActivated_;
            if (cb) cb(*this, index);
        }
        if (!self) return;
        {
            auto cb = onActivatedSelf_;
            if (cb) cb(*self);
        }
    }

    float Sidebar::hintWidth() const {
        if (animating_) return animatedWidthNow();
        if (prefWidth() > 0.0f) return prefWidth();
        if (collapsed_) return collapsedWidth_;

        float w = ItemStripBase::hintWidth();

        if (Window* win = window()) {
            if (!header_.empty())
                w = std::max(w, win->MeasureText(header_, styleTheme_.item.font).width + bodyPad_ * 2.0f);
            if (!footer_.empty())
                w = std::max(w, win->MeasureText(footer_, styleTheme_.item.font).width + bodyPad_ * 2.0f);
        }

        if (headerPanel_ && HasVisibleChild(*headerPanel_))
            w = std::max(w, headerPanel_->hintWidth() + bodyPad_ * 2.0f);
        if (footerPanel_ && HasVisibleChild(*footerPanel_))
            w = std::max(w, footerPanel_->hintWidth() + bodyPad_ * 2.0f);

        return w;
    }

    float Sidebar::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();

        const LayoutPadding& p = padding();
        const float rowHeight = ItemStripBase::hintHeight() - p.top - p.bottom;

        const bool showHead = !collapsed_ && hasHeaderContent();
        const bool showFoot = !collapsed_ && hasFooterContent();
        const float top = bodyPad_ + (showHead ? resolvedHeaderHeight() : 0.0f);
        const float bottom = bodyPad_ + (showFoot ? resolvedFooterHeight() : 0.0f);
        return rowHeight + top + bottom;
    }

    bool Sidebar::HitTest(float px, float py) const {
        return Widget::HitTest(px, py);
    }

    void Sidebar::Paint(FrameCollector& fc) const {
        stepAnimation();

        const float w = width();
        const float h = height();
        if (w <= 0.0f || h <= 0.0f) return;

        const Theme& t = fc.GetTheme();
        const SurfaceStyle& ss = t.sidebar;

        if (ss.background.a > 0.0f)
            drawutil::PaintRoundedRect(fc, x(), y(), w, h, 0.0f, ss.background);
        if (ss.borderWidth > 0.0f && ss.borderColor.a > 0.0f)
            drawutil::PaintBox(fc, x(), y(), w, h, 0.0f, ss.borderWidth, ss.borderColor,
                Color4f{ 0.0f, 0.0f, 0.0f, 0.0f });

        // Content (divider / header / items / footer) stays off while the collapse/expand animation runs.
        if (animating_) return;

        if (ss.dividerColor.a > 0.0f && !collapsed_) {
            const float dw = (ss.dividerWidth > 0.0f) ? ss.dividerWidth : 1.0f;
            drawutil::PaintVLine(fc, x() + w - dw, y(), h, dw, ss.dividerColor);
        }

        if (!header_.empty() && headerHeight_ > 0.0f && !collapsed_) {
            const TextStyle& ts = ss.title;
            const TextMetrics tm = fc.MeasureText(header_, ts.font);
            if (tm.width > 0.0f) {
                const float tx = x() + bodyPad_;
                const float ty = y() + bodyPad_ + (headerHeight_ - tm.height) * 0.5f;
                fc.AddText(header_, ts.font, tx, ty + tm.ascent,
                    ts.colors.get(WidgetState::Normal).text);
            }
        }

        ItemStripBase::Paint(fc);

        if (!footer_.empty() && footerHeight_ > 0.0f && !collapsed_) {
            const TextStyle& ts = ss.title;
            const TextMetrics tm = fc.MeasureText(footer_, ts.font);
            if (tm.width > 0.0f) {
                const float tx = std::max(x() + bodyPad_, x() + w - bodyPad_ - tm.width);
                const float fy = y() + h - bodyPad_ - footerHeight_;
                const float ty = fy + (footerHeight_ - tm.height) * 0.5f;
                fc.AddText(footer_, ts.font, tx, ty + tm.ascent,
                    ts.colors.get(WidgetState::Normal).text);
            }
        }
    }

}
