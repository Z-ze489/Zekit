#include "pch.h"
#include "include/ZeScrollView.h"
#include "include/Zekit.h"
#include "include/ZeTheme.h"

#include "ZeFrameCollector.h"
#include "ZePaintCache.h"

#include <algorithm>
#include <cmath>

namespace Kit {

    namespace {
        double ClampScroll(double value, double upper) {
            return std::min(std::max(value, 0.0), std::max(upper, 0.0));
        }

        constexpr float kWheelStep = 40.0f;

        constexpr float kPageOverlap = 0.9f;

        bool InRect(float rx, float ry, float rw, float rh, float px, float py) {
            return px >= rx && px < rx + rw && py >= ry && py < ry + rh;
        }
    }

    ScrollView::ScrollView() {
        style_.direction = FlexDirection::Column;
        syncSizePolicy();
    }

    void ScrollView::OnChildRemoved(Widget& child) {
        if (anchorChild_ == &child) {
            anchorChild_ = nullptr;
            anchorValid_ = false;
        }
    }

    void ScrollView::SetScrollDirection(ScrollDirection dir) {
        if (rejectIfMovedFrom(__func__)) return;
        if (scrollDir_ == dir) return;
        scrollDir_ = dir;
        syncSizePolicy();
        notifyLayoutInputChanged();
        Invalidate();
        RequestWindowRedraw();
    }

    // ---- Scroll bar visibility & style ----

    void ScrollView::SetScrollBarVisible(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (barsVisible_ == on) return;
        barsVisible_ = on;
        notifyLayoutInputChanged();   // Reserved width changed: the outer layer re-distributes
        Invalidate();
        RequestWindowRedraw();
    }

    void ScrollView::SetBarThickness(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        const float v = std::max(px, 4.0f);
        if (barThickness_ == v) return;
        barThickness_ = v;
        notifyLayoutInputChanged();   // Reserved width follows the thickness: relayout
        Invalidate();
        RequestWindowRedraw();
    }

    void ScrollView::SetBarMinThumb(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        const float v = std::max(px, 12.0f);
        if (barMinThumb_ == v) return;
        barMinThumb_ = v;
        Invalidate();
        RequestWindowRedraw();
    }

    void ScrollView::SetBarRadius(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        const float v = std::max(px, 0.0f);
        if (barRadius_ == v) return;
        barRadius_ = v;
        Invalidate();
        RequestWindowRedraw();
    }

    void ScrollView::SetBarTrackColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        barTrackSet_  = true;
        barTrackColor_ = c;
        Invalidate();
        RequestWindowRedraw();
    }

    void ScrollView::SetBarThumbColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        barThumbSet_  = true;
        barThumbColor_ = c;
        Invalidate();
        RequestWindowRedraw();
    }

    void ScrollView::ResetBarColors() {
        if (rejectIfMovedFrom(__func__)) return;
        if (!barTrackSet_ && !barThumbSet_) return;
        barTrackSet_ = barThumbSet_ = false;
        Invalidate();
        RequestWindowRedraw();
    }

    void ScrollView::syncSizePolicy() {
        switch (scrollDir_) {
        case ScrollDirection::Vertical:
            SetSizePolicy(SizePolicy::Preferred, SizePolicy::Expanding);
            break;
        case ScrollDirection::Horizontal:
            SetSizePolicy(SizePolicy::Expanding, SizePolicy::Preferred);
            break;
        case ScrollDirection::Both:
            SetSizePolicy(SizePolicy::Expanding, SizePolicy::Expanding);
            break;
        }
    }

    float ScrollView::scrollX() const {
        if (rejectIfMovedFrom(__func__)) return 0.0f;
        return static_cast<float>(scrollX_);
    }

    float ScrollView::scrollY() const {
        if (rejectIfMovedFrom(__func__)) return 0.0f;
        return static_cast<float>(scrollY_);
    }

    void ScrollView::SetScrollX(float x) {
        if (rejectIfMovedFrom(__func__)) return;
        setScrollXValue(static_cast<double>(x));
    }

    void ScrollView::SetScrollY(float y) {
        if (rejectIfMovedFrom(__func__)) return;
        setScrollYValue(static_cast<double>(y));
    }

    void ScrollView::SetScrollXExact(double x) {
        if (rejectIfMovedFrom(__func__)) return;
        setScrollXValue(x);
    }

    void ScrollView::SetScrollYExact(double y) {
        if (rejectIfMovedFrom(__func__)) return;
        setScrollYValue(y);
    }

    void ScrollView::setScrollXValue(double x) {
        const double v = (std::isfinite(x) && x > 0.0) ? x : 0.0;
        if (scrollX_ == v) return;
        scrollX_ = v;
        anchorValid_ = false;
        // Scrolling is a translation, not a layout change: update the effective offset
        // immediately (clamped by the last layout's upper bound) and repaint.
        const double eff = ClampScroll(v, maxScrollX_);
        if (eff != effScrollX_) {
            effScrollX_ = eff;
            setScrollOffset(static_cast<float>(effScrollX_), static_cast<float>(effScrollY_));
            PaintCacheAccess::MarkDirty(*this);
            WidgetHandle<ScrollView> self(*this);
            notifyScrolled(effScrollX_, effScrollY_);
            if (!self) return;
            noteHoverResync();
        }
        RequestWindowRedraw();
    }

    void ScrollView::setScrollYValue(double y) {
        const double v = (std::isfinite(y) && y > 0.0) ? y : 0.0;
        if (scrollY_ == v) return;
        scrollY_ = v;
        anchorValid_ = false;
        const double eff = ClampScroll(v, maxScrollY_);
        if (eff != effScrollY_) {
            effScrollY_ = eff;
            setScrollOffset(static_cast<float>(effScrollX_), static_cast<float>(effScrollY_));
            PaintCacheAccess::MarkDirty(*this);
            WidgetHandle<ScrollView> self(*this);
            notifyScrolled(effScrollX_, effScrollY_);
            if (!self) return;
            noteHoverResync();
        }
        RequestWindowRedraw();
    }

    void ScrollView::notifyScrolled(double x, double y) {
        WidgetHandle<ScrollView> self(*this);
        onScrollOffsetChanged(x, y);
        if (!self) return;
        const float fx = static_cast<float>(x);
        const float fy = static_cast<float>(y);
        // Copy callbacks before invoking: a callback may destroy this ScrollView,
        // which would otherwise destroy the std::function while it is executing.
        {
            ScrollAction cb = onScroll_;
            if (cb) cb(fx, fy);
        }
        if (!self) return;
        {
            SelfAction2<float, float> cb = selfOnScroll_;
            if (cb) cb(*self, fx, fy);
        }
    }

    void ScrollView::applyScrollBounds(double maxX, double maxY) {
        if (rejectIfMovedFrom(__func__)) return;
        maxScrollX_ = std::max(maxX, 0.0);
        maxScrollY_ = std::max(maxY, 0.0);
        const double prevEffX = effScrollX_;
        const double prevEffY = effScrollY_;
        effScrollX_ = ClampScroll(scrollX_, maxScrollX_);
        effScrollY_ = ClampScroll(scrollY_, maxScrollY_);
        setScrollOffset(static_cast<float>(effScrollX_), static_cast<float>(effScrollY_));
        if (effScrollX_ != prevEffX || effScrollY_ != prevEffY) {
            WidgetHandle<ScrollView> self(*this);
            notifyScrolled(effScrollX_, effScrollY_);
        }
    }

    bool ScrollView::OnMouseWheel(MouseEvent& e) {
        const double delta = static_cast<double>(e.wheelDelta) / 120.0 * kWheelStep;

        bool horizontal = false;
        switch (scrollDir_) {
        case ScrollDirection::Horizontal: horizontal = true;  break;
        case ScrollDirection::Vertical:   horizontal = false; break;
        case ScrollDirection::Both:
            if (hasModifier(e.modifiers, KeyboardModifiers::Shift))
                horizontal = true;
            else
                horizontal = (maxScrollY_ <= 0.0 && maxScrollX_ > 0.0);
            break;
        }

        WidgetHandle<ScrollView> self(*this);
        if (horizontal) {
            const double before = scrollX_;
            const double target = std::min(std::max(scrollX_ - delta, 0.0), maxScrollX_);
            setScrollXValue(target);
            if (!self) { e.accept(); return true; }
            if (scrollX_ == before) return false;
        }
        else {
            const double before = scrollY_;
            const double target = std::min(std::max(scrollY_ - delta, 0.0), maxScrollY_);
            setScrollYValue(target);
            if (!self) { e.accept(); return true; }
            if (scrollY_ == before) return false;
        }

        e.accept();
        return true;
    }

    float ScrollView::reservedRight() const {
        if (!barsVisible_) return 0.0f;   // Bars hidden: content spans the full width
        return (scrollDir_ == ScrollDirection::Vertical ||
                scrollDir_ == ScrollDirection::Both) ? barThickness_ : 0.0f;
    }

    float ScrollView::reservedBottom() const {
        if (!barsVisible_) return 0.0f;   // Bars hidden: content spans the full width
        return (scrollDir_ == ScrollDirection::Horizontal ||
                scrollDir_ == ScrollDirection::Both) ? barThickness_ : 0.0f;
    }

    bool ScrollView::clipChildrenRect(float& x, float& y, float& w, float& h) const {
        x = contentLeft();
        y = contentTop();
        w = contentAvailableW();
        h = contentAvailableH();
        return true;
    }

    void ScrollView::DoLayout() {
        Widget* anchorChild = anchorValid_ ? anchorChild_ : nullptr;
        const float anchorTY = anchorTY_;
        const float anchorTX = anchorTX_;

        const float prevContentW = contentW_;
        const float prevContentH = contentH_;
        const bool  hadLayout    = (prevContentW > 0.0f || prevContentH > 0.0f);

        // Children are laid out in unscrolled content coordinates; the scroll offset is
        // applied as a translation at paint/hit time (childContentOffset), so a single
        // layout pass is enough and scrolling never needs to relayout.
        switch (scrollDir_) {
        case ScrollDirection::Vertical:   layoutLinear(true);   break;
        case ScrollDirection::Horizontal: layoutLinear(false);  break;
        case ScrollDirection::Both:       layoutFlow();         break;
        }

        const float availW = contentAvailableW();
        const float availH = contentAvailableH();
        switch (scrollDir_) {
        case ScrollDirection::Vertical:
            maxScrollY_ = std::max(static_cast<double>(contentH_) - availH, 0.0);
            maxScrollX_ = 0.0;
            break;
        case ScrollDirection::Horizontal:
            maxScrollX_ = std::max(static_cast<double>(contentW_) - availW, 0.0);
            maxScrollY_ = 0.0;
            break;
        case ScrollDirection::Both:
            maxScrollX_ = std::max(static_cast<double>(contentW_) - availW, 0.0);
            maxScrollY_ = std::max(static_cast<double>(contentH_) - availH, 0.0);
            break;
        }

        const bool reflowed = hadLayout &&
            (contentW_ != prevContentW || contentH_ != prevContentH);
        if (reflowed && anchorChild) {
            const auto& kids = children();
            if (std::find(kids.begin(), kids.end(), anchorChild) != kids.end()) {
                if (scrollDir_ != ScrollDirection::Horizontal) {
                    const double base = static_cast<double>(anchorChild->y() - contentTop());
                    scrollY_ = ClampScroll(base + anchorTY * anchorChild->height(), maxScrollY_);
                }
                if (scrollDir_ != ScrollDirection::Vertical) {
                    const double base = static_cast<double>(anchorChild->x() - contentLeft());
                    scrollX_ = ClampScroll(base + anchorTX * anchorChild->width(), maxScrollX_);
                }
            }
        }

        const double prevEffX = effScrollX_;
        const double prevEffY = effScrollY_;
        effScrollX_ = ClampScroll(scrollX_, maxScrollX_);
        effScrollY_ = ClampScroll(scrollY_, maxScrollY_);
        setScrollOffset(static_cast<float>(effScrollX_), static_cast<float>(effScrollY_));

        if (effScrollX_ != prevEffX || effScrollY_ != prevEffY) {
            WidgetHandle<ScrollView> self(*this);
            notifyScrolled(effScrollX_, effScrollY_);
            if (!self) return;
        }

        captureAnchor();
    }

    void ScrollView::captureAnchor() {
        anchorValid_ = false;
        anchorChild_ = nullptr;

        // Children are positioned in unscrolled content coordinates: shift the viewport
        // rect by the effective scroll offset so visibility/ratio describe the content.
        const float vTop   = static_cast<float>(contentTop() + effScrollY_);
        const float vLeft  = static_cast<float>(contentLeft() + effScrollX_);
        const float availW = contentAvailableW();
        const float availH = contentAvailableH();
        const float vBot   = vTop  + availH;
        const float vRight = vLeft + availW;

        const bool testY = availH > 0.5f;
        const bool testX = availW > 0.5f;

        Widget* best = nullptr;
        float bestY = 1e30f, bestX = 1e30f;

        // Restrict the scan to the children spanning the viewport along the layout's main
        // axis when linear spans are available (huge lists: O(visible) instead of O(N)).
        const std::vector<Widget*>& kids = children();
        std::size_t scanBegin = 0, scanEnd = kids.size();
        if (linearSpanAxis() == 1) {
            visibleLinearRange(vTop, vBot, scanBegin, scanEnd);
        } else if (linearSpanAxis() == 2) {
            visibleLinearRange(vLeft, vRight, scanBegin, scanEnd);
        }
        for (std::size_t i = scanBegin; i < scanEnd && i < kids.size(); ++i) {
            Widget* c = kids[i];
            if (!c || !c->isVisible()) continue;
            if (testY) {
                if (c->y() + c->height() <= vTop + 0.5f) continue;
                if (c->y() >= vBot - 0.5f) continue;
            }
            if (testX) {
                if (c->x() + c->width() <= vLeft + 0.5f) continue;
                if (c->x() >= vRight - 0.5f) continue;
            }
            const float rankY = testY ? c->y() : 0.0f;
            const float rankX = testX ? c->x() : 0.0f;
            const bool higher  = rankY < bestY - 0.5f;
            const bool sameRow = rankY <= bestY + 0.5f;
            if (higher || (sameRow && rankX < bestX)) {
                bestY = rankY; bestX = rankX; best = c;
            }
        }
        if (!best) return;

        anchorChild_ = best;
        anchorTY_ = (best->height() > 0.0f)
            ? std::min(std::max((vTop  - best->y()) / best->height(), 0.0f), 1.0f) : 0.0f;
        anchorTX_ = (best->width() > 0.0f)
            ? std::min(std::max((vLeft - best->x()) / best->width(),  0.0f), 1.0f) : 0.0f;
        anchorValid_ = true;
    }

    bool ScrollView::heightDependsOnWidth() const {
        return scrollDir_ == ScrollDirection::Vertical
            || scrollDir_ == ScrollDirection::Both;
    }

    float ScrollView::hintHeightFor(float availWidth) const {
        if (!heightDependsOnWidth())
            return LayoutBase::hintHeightFor(availWidth);

        const float innerW = std::max(
            availWidth - padding_.left - padding_.right - reservedRight(), 0.0f);

        const float inner = padding_.top + padding_.bottom;
        // L2：复用缓冲视图，免去本次收集的堆分配
        const std::span<Widget*> items = visibleChildrenBuf();
        if (items.empty()) return inner;

        float sum = 0.0f;
        for (Widget* c : items) {
            const Margin& m = c->margin();
            float h = 0.0f;

            if (c->prefHeight() > 0.0f) {
                h = c->prefHeight();
            }
            else if (c->heightDependsOnWidth()) {
                h = c->hintHeightFor(innerW - m.left - m.right);
            }
            else {
                h = c->cachedHintHeight();
            }
            // Keep in sync with LayoutBase::effectiveHeight: an empty content widget
            // (hint 0) falls back to its default height, otherwise it reserves 0 space
            // here while layout gives it defaultHeight, and parents collapse to 0.
            if (h <= 0.0f) h = c->defaultHeight();
            if (h < 0.0f) h = 0.0f;

            sum += h + m.top + m.bottom;
        }
        sum += style_.rowGap * static_cast<float>(items.size() - 1);

        return sum + inner;
    }

    ScrollView::BarGeometry ScrollView::verticalBarGeometry() const {
        BarGeometry b;
        if (!barsVisible_) return b;   // Master gate: hiding disables paint, hit testing and touch yield together
        if (scrollDir_ != ScrollDirection::Vertical && scrollDir_ != ScrollDirection::Both) return b;
        if (maxScrollY_ <= 0.0) return b;

        b.visible = true;
        b.trackX = x() + width() - barThickness_;
        b.trackY = y();
        b.trackW = barThickness_;
        b.trackH = height();

        const double viewH = contentAvailableH();
        const double totalH = viewH + maxScrollY_;
        b.thumbW = barThickness_;
        b.thumbH = static_cast<float>(std::min(
            static_cast<double>(b.trackH),
            std::max(static_cast<double>(b.trackH) * (viewH / totalH), static_cast<double>(barMinThumb_))));

        b.maxScroll = maxScrollY_;
        b.scroll = std::min(std::max(scrollY_, 0.0), maxScrollY_);
        const double t = b.scroll / maxScrollY_;

        b.thumbX = b.trackX;
        b.thumbY = static_cast<float>(b.trackY + (b.trackH - b.thumbH) * t);
        return b;
    }

    ScrollView::BarGeometry ScrollView::horizontalBarGeometry() const {
        BarGeometry b;
        if (!barsVisible_) return b;   // Master gate: hiding disables paint, hit testing and touch yield together
        if (scrollDir_ != ScrollDirection::Horizontal && scrollDir_ != ScrollDirection::Both) return b;
        if (maxScrollX_ <= 0.0) return b;

        b.visible = true;
        b.trackX = x();
        b.trackY = y() + height() - barThickness_;
        b.trackW = width();
        b.trackH = barThickness_;

        const double viewW = contentAvailableW();
        const double totalW = viewW + maxScrollX_;
        b.thumbH = barThickness_;
        b.thumbW = static_cast<float>(std::min(
            static_cast<double>(b.trackW),
            std::max(static_cast<double>(b.trackW) * (viewW / totalW), static_cast<double>(barMinThumb_))));

        b.maxScroll = maxScrollX_;
        b.scroll = std::min(std::max(scrollX_, 0.0), maxScrollX_);
        const double t = b.scroll / maxScrollX_;

        b.thumbX = static_cast<float>(b.trackX + (b.trackW - b.thumbW) * t);
        b.thumbY = b.trackY;
        return b;
    }

    int ScrollView::scrollBarAxisAt(float x, float y) const {
        const BarGeometry hb = horizontalBarGeometry();
        if (hb.visible && InRect(hb.trackX, hb.trackY, hb.trackW, hb.trackH, x, y))
            return 1;

        const BarGeometry vb = verticalBarGeometry();
        if (vb.visible && InRect(vb.trackX, vb.trackY, vb.trackW, vb.trackH, x, y))
            return 2;

        return 0;
    }

    void ScrollView::Paint(FrameCollector& fc) const {
        const Theme& th = fc.GetTheme();

        // Color override semantics: user-set colors win, theme colors otherwise
        const Color4f trackC = barTrackSet_ ? barTrackColor_ : th.scrollbarTrack;
        const Color4f thumbC = barThumbSet_ ? barThumbColor_ : th.scrollbarThumb;

        const BarGeometry vb = verticalBarGeometry();
        if (vb.visible) {
            fc.AddRect(vb.trackX, vb.trackY, vb.trackW, vb.trackH, trackC);
            fc.AddRect(vb.thumbX, vb.thumbY, vb.thumbW, vb.thumbH, thumbC, barRadius_);
        }

        const BarGeometry hb = horizontalBarGeometry();
        if (hb.visible) {
            fc.AddRect(hb.trackX, hb.trackY, hb.trackW, hb.trackH, trackC);
            fc.AddRect(hb.thumbX, hb.thumbY, hb.thumbW, hb.thumbH, thumbC, barRadius_);
        }
    }

    bool ScrollView::OnMousePress(MouseEvent& e) {
        if (e.button != MouseButton::Left) return false;
        if (!isEnabled()) return false;

        const int axis = scrollBarAxisAt(e.x, e.y);
        if (axis == 0) return false;

        const BarGeometry bar = (axis == 1) ? horizontalBarGeometry()
                                            : verticalBarGeometry();
        const bool onThumb = InRect(bar.thumbX, bar.thumbY, bar.thumbW, bar.thumbH, e.x, e.y);

        if (onThumb) {
            dragGrab_ = (axis == 1) ? (e.x - bar.thumbX) : (e.y - bar.thumbY);
        } else {
            const double cur        = bar.scroll;
            const float thumbStart = (axis == 1) ? bar.thumbX : bar.thumbY;
            const float thumbLen   = (axis == 1) ? bar.thumbW : bar.thumbH;
            const double click     = static_cast<double>((axis == 1) ? e.x : e.y);
            const float viewLen    = (axis == 1) ? contentAvailableW() : contentAvailableH();
            const double page      = static_cast<double>(std::max(viewLen * kPageOverlap, barMinThumb_));

            double target = (click < thumbStart) ? (cur - page) : (cur + page);
            target = std::min(std::max(target, 0.0), bar.maxScroll);
            WidgetHandle<ScrollView> self(*this);
            if (axis == 1) setScrollXValue(target);
            else           setScrollYValue(target);
            if (!self) return true;   // OnScroll callback destroyed this view

            const float travel = (axis == 1) ? (bar.trackW - thumbLen) : (bar.trackH - thumbLen);
            if (travel > 0.0f && bar.maxScroll > 0.0) {
                const float trackStart2 = (axis == 1) ? bar.trackX : bar.trackY;
                const double newThumbStart = trackStart2 + (target / bar.maxScroll) * travel;
                dragGrab_ = static_cast<float>(std::min(
                    std::max(click - newThumbStart, 0.0), static_cast<double>(thumbLen)));
            }
            else {
                dragGrab_ = thumbLen * 0.5f;
            }
        }

        dragAxis_ = axis;
        e.accept();
        return true;
    }

    bool ScrollView::OnMouseMove(MouseEvent& e) {
        if (!isEnabled()) { dragAxis_ = 0; return false; }
        if (dragAxis_ == 0) return false;

        const BarGeometry bar = (dragAxis_ == 1) ? horizontalBarGeometry()
                                                : verticalBarGeometry();
        if (!bar.visible || bar.maxScroll <= 0.0) {
            dragAxis_ = 0;
            return false;
        }

        const float trackStart = (dragAxis_ == 1) ? bar.trackX : bar.trackY;
        const float trackLen   = (dragAxis_ == 1) ? bar.trackW : bar.trackH;
        const float thumbLen   = (dragAxis_ == 1) ? bar.thumbW : bar.thumbH;
        const float cur        = (dragAxis_ == 1) ? e.x : e.y;

        const float travel = trackLen - thumbLen;
        if (travel <= 0.0f) return false;

        double t = (static_cast<double>(cur) - trackStart - dragGrab_) / travel;
        t = std::min(std::max(t, 0.0), 1.0);
        const double target = t * bar.maxScroll;

        if (dragAxis_ == 1) setScrollXValue(target);
        else                setScrollYValue(target);

        e.accept();
        return true;
    }

    bool ScrollView::OnMouseRelease(MouseEvent& e) {
        if (dragAxis_ == 0) return false;
        if (e.button != MouseButton::Left) {
            dragAxis_ = 0;
            dragGrab_ = 0.0f;
            return false;
        }

        dragAxis_ = 0;
        dragGrab_ = 0.0f;
        e.accept();
        return true;
    }

    bool ScrollView::OnTouchBegin(TouchEvent& e) {
        if (scrollBarAxisAt(e.x, e.y) != 0) {
            touchActive_ = false;
            touchDragging_ = false;
            touchAxis_ = 0;
            return false;
        }

        touchActive_ = true;
        touchDragging_ = false;
        touchAxis_ = 0;
        touchStartX_ = e.x;
        touchStartY_ = e.y;
        touchStartScrollX_ = scrollX_;
        touchStartScrollY_ = scrollY_;

        return false;
    }

    bool ScrollView::OnTouchUpdate(TouchEvent& e) {
        if (!touchActive_) return false;

        const float dx = e.x - touchStartX_;
        const float dy = e.y - touchStartY_;

        if (!touchDragging_) {
            if (std::fabs(dx) < kTouchSlop && std::fabs(dy) < kTouchSlop)
                return false;

            const bool canH = maxScrollX() > 0.0f;
            const bool canV = maxScrollY() > 0.0f;
            if (canH && (!canV || std::fabs(dx) > std::fabs(dy))) touchAxis_ = 1;
            else if (canV)                                        touchAxis_ = 2;
            else                                                  return false;

            touchDragging_ = true;

            if (Window* w = window()) WindowAccess::CancelPointerCapture(*w);
        }

        const float delta = (touchAxis_ == 1) ? dx : dy;
        const double start = (touchAxis_ == 1) ? touchStartScrollX_ : touchStartScrollY_;
        const double maxS  = (touchAxis_ == 1) ? maxScrollXExact() : maxScrollYExact();

        double target = start - static_cast<double>(delta);
        target = std::min(std::max(target, 0.0), maxS);

        if (touchAxis_ == 1) setScrollXValue(target);
        else                 setScrollYValue(target);

        e.accept();
        return true;
    }

    bool ScrollView::OnTouchEnd(TouchEvent& e) {
        const bool wasDragging = touchDragging_;
        touchActive_ = false;
        touchDragging_ = false;
        touchAxis_ = 0;

        if (!wasDragging) return false;

        e.accept();
        return true;
    }

    bool ScrollView::OnTouchCancel(TouchEvent& e) {
        const bool wasDragging = touchDragging_;
        touchActive_ = false;
        touchDragging_ = false;
        touchAxis_ = 0;
        if (wasDragging) e.accept();
        return wasDragging;
    }

}
