
#include "pch.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "include/ZeTabView.h"
#include "ZeDrawUtil.h"
#include "include/Zekit.h"

#include "ZeFrameCollector.h"
#include "ZeRoundedRectShape.h"
#include "ZePolygonShape.h"

namespace Kit {

    namespace {
        constexpr float kScrollButtonW = 24.0f;
        constexpr float kCloseSize = 16.0f;
        constexpr float kCloseMargin = 4.0f;
        constexpr float kCloseReserve = kCloseMargin + kCloseSize;
    }

    TabView::TabView() {
        SetDirection(FlexDirection::Column);
        SetAlign(AlignItems::Stretch);
        SetPadding(0.0f, barHeight_, 0.0f, 0.0f);
        SetFocusable(true);
        ApplyTheme(Themes::Light());
    }

    int TabView::AddTab(std::string title) {
        return AddTab(std::move(title), true);
    }

    int TabView::AddTab(std::string title, bool closable) {
        titles_.push_back(std::move(title));
        tabClosable_.push_back(closable);

        Panel page;
        page.SetAlign(AlignItems::Stretch);
        Panel& placed = AddChild(std::move(page));
        pages_.push_back(&placed);

        if (current_ < 0) {
            current_ = 0;
            placed.SetVisible(true);
            scrollStart_ = 0;
        }
        else {
            placed.SetVisible(false);
        }

        clampScroll();
        Invalidate();
        requestRedraw();
        return static_cast<int>(titles_.size()) - 1;
    }

    Panel* TabView::tabContent(int index) {
        if (index < 0 || index >= static_cast<int>(pages_.size())) return nullptr;
        return pages_[static_cast<std::size_t>(index)];
    }

    void TabView::SetTabTitle(int index, std::string title) {
        if (rejectIfMovedFrom(__func__)) return;
        if (index < 0 || index >= static_cast<int>(titles_.size())) return;
        titles_[static_cast<std::size_t>(index)] = std::move(title);
        clampScroll();
        if (current_ >= 0) scrollToShow(current_);
        updateHoverTooltip();
        requestRedraw();
        RequestWindowRedraw();
    }

    const std::string& TabView::tabTitle(int index) const {
        static const std::string kEmpty;
        if (index < 0 || index >= static_cast<int>(titles_.size())) return kEmpty;
        return titles_[static_cast<std::size_t>(index)];
    }

    void TabView::SetCurrentIndex(int index) {
        if (rejectIfMovedFrom(__func__)) return;
        if (index < 0 || index >= static_cast<int>(titles_.size())) return;
        if (index == current_) return;

        current_ = index;
        for (std::size_t i = 0; i < pages_.size(); ++i)
            pages_[i]->SetVisible(static_cast<int>(i) == index);

        scrollToShow(index);
        requestRedraw();
        RequestWindowRedraw();
    }

    void TabView::SetClosable(bool closable) {
        if (rejectIfMovedFrom(__func__)) return;
        if (closable_ == closable) return;
        closable_ = closable;
        if (!closable_) clearCloseHoverState();
        clampScroll();
        if (current_ >= 0) scrollToShow(current_);
        updateHoverTooltip();
        Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TabView::SetTabClosable(int index, bool closable) {
        if (rejectIfMovedFrom(__func__)) return;
        if (index < 0 || index >= static_cast<int>(tabClosable_.size())) return;
        tabClosable_[static_cast<std::size_t>(index)] = closable;
        if (!closable && hoverCloseTab_ == index) hoverCloseTab_ = -1;
        if (!closable && pressedCloseTab_ == index) pressedCloseTab_ = -1;
        clampScroll();
        if (current_ >= 0) scrollToShow(current_);
        updateHoverTooltip();
        requestRedraw();
        RequestWindowRedraw();
    }

    bool TabView::isTabClosable(int index) const {
        if (index < 0 || index >= static_cast<int>(tabClosable_.size())) return false;
        return tabClosable_[static_cast<std::size_t>(index)] != false;
    }

    bool TabView::canCloseTab(int index) const {
        if (index < 0 || index >= static_cast<int>(titles_.size())) return false;
        if (!closable_ || !tabClosable_[static_cast<std::size_t>(index)]) return false;
        return titles_.size() > 1 || allowEmpty_;
    }

    bool TabView::isTabCloseVisible(int index) const {
        if (!canCloseTab(index)) return false;
        return index == current_ || index == hoverTab_;
    }

    void TabView::SetAllowEmpty(bool allowEmpty) {
        if (rejectIfMovedFrom(__func__)) return;
        if (allowEmpty_ == allowEmpty) return;
        allowEmpty_ = allowEmpty;
        if (!allowEmpty_) {
            clearCloseHoverState();
        }
        if (current_ >= 0) scrollToShow(current_);
        requestRedraw();
        RequestWindowRedraw();
    }

    bool TabView::RemoveTab(int index) {
        const int n = static_cast<int>(titles_.size());
        if (index < 0 || index >= n) return false;
        if (n <= 1 && !allowEmpty_) return false;   // lastPagePolicy = keep

        const int oldCurrent = current_;
        Panel* page = pages_[static_cast<std::size_t>(index)];
        if (page) DestroyWidget(*page);

        titles_.erase(titles_.begin() + index);
        pages_.erase(pages_.begin() + index);
        tabClosable_.erase(tabClosable_.begin() + index);

        const int newCount = static_cast<int>(titles_.size());
        int newCurrent = oldCurrent;
        if (newCount == 0) {
            newCurrent = -1;
        }
        else if (index == oldCurrent) {
            newCurrent = std::min(index, newCount - 1);   // right neighbor, else left
        }
        else if (index < oldCurrent) {
            newCurrent = oldCurrent - 1;
        }
        current_ = newCurrent;

        for (int i = 0; i < newCount; ++i)
            pages_[static_cast<std::size_t>(i)]->SetVisible(i == current_);

        pressedTab_ = -1;
        pressedCloseTab_ = -1;
        hoverTab_ = -1;
        hoverCloseTab_ = -1;
        hoverScrollLeft_ = false;
        hoverScrollRight_ = false;
        updateHoverTooltip();

        if (newCurrent >= 0) scrollToShow(newCurrent);
        else scrollStart_ = 0;
        clampScroll();

        Invalidate();
        requestRedraw();
        RequestWindowRedraw();

        const bool selectionAffected = (oldCurrent >= 0) &&
            (newCurrent != oldCurrent || index <= oldCurrent);
        WidgetHandle<TabView> self(*this);
        if (selectionAffected && newCurrent >= 0) {
            {
                auto cb = onSelection2_;
                if (cb) cb(*this, oldCurrent, newCurrent);
            }
            if (!self) return true;
            notifyChanged(newCurrent);
            if (!self) return true;
        }
        {
            auto cb = onClose_;
            if (cb) cb(*this, index);
        }
        if (!self) return true;
        {
            auto cb = onCloseSelf_;
            if (cb) cb(*self);
        }
        return true;
    }

    void TabView::selectByUser(int index) {
        if (index < 0 || index >= static_cast<int>(titles_.size())) return;
        if (index == current_) return;

        SetCurrentIndex(index);
        notifyChanged(index);
    }

    void TabView::notifyChanged(int index) {
        WidgetHandle<TabView> self(*this);
        {
            auto cb = onChanged_;
            if (cb) cb(*this, index);
        }
        if (!self) return;
        {
            auto cb = onChangedSelf_;
            if (cb) cb(*self);
        }
    }

    void TabView::SetTabBarHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        if (h <= 0.0f) return;
        barHeight_ = h;
        SetPadding(0.0f, barHeight_, 0.0f, 0.0f);
        Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TabView::SetTabMinWidth(float w) {
        if (rejectIfMovedFrom(__func__)) return;
        minTabWidth_ = (w > 0.0f) ? w : 0.0f;
        clampScroll();
        if (current_ >= 0) scrollToShow(current_);
        updateHoverTooltip();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TabView::SetTabPaddingX(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        tabPadX_ = (px > 0.0f) ? px : 0.0f;
        clampScroll();
        if (current_ >= 0) scrollToShow(current_);
        updateHoverTooltip();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TabView::SetIndicator(TabIndicator s) {
        if (rejectIfMovedFrom(__func__)) return;
        indicator_ = s;
        requestRedraw();
        RequestWindowRedraw();
    }

    void TabView::SetTabMaxWidth(float maxWidth) {
        if (rejectIfMovedFrom(__func__)) return;
        const float w = (maxWidth > 0.0f) ? maxWidth : 0.0f;
        if (maxTabWidth_ == w) return;
        maxTabWidth_ = w;
        clampScroll();
        if (current_ >= 0) scrollToShow(current_);
        updateHoverTooltip();
        Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TabView::ApplyTheme(const Theme& t) {
        barHeight_ = (t.tab.barHeight > 0.0f) ? t.tab.barHeight : 34.0f;
        minTabWidth_ = (t.tab.minTabWidth > 0.0f) ? t.tab.minTabWidth : 0.0f;
        tabPadX_ = (t.tab.tabPaddingX > 0.0f) ? t.tab.tabPaddingX : 0.0f;
        headTextStyle_ = t.tab.head;
        headActiveTextStyle_ = t.tab.headActive;
        barBackground_ = t.tab.barBackground;
        dividerColor_ = t.tab.dividerColor;
        hoverBackground_ = t.tab.hoverBackground;
        activeBackground_ = t.tab.activeBackground;
        indicatorColor_ = t.tab.indicatorColor;
        mutedColor_ = t.muted;
        textColor_ = t.text;
        indicatorHeight_ = (t.tab.indicatorHeight > 0.0f) ? t.tab.indicatorHeight : 2.0f;
        tabRadius_ = (radiusOverride_ >= 0.0f) ? radiusOverride_ : t.tab.radius;

        SetPadding(0.0f, barHeight_, 0.0f, 0.0f);
        clampScroll();
        Invalidate();
    }

    // ---- Overflow / scroll geometry ----

    float TabView::totalTabWidth() const {
        float sum = 0.0f;
        for (int i = 0; i < static_cast<int>(titles_.size()); ++i) sum += tabWidth(i);
        return sum;
    }

    bool TabView::isOverflow() const {
        if (width() <= 0.0f || titles_.empty()) return false;
        return totalTabWidth() > width() + 0.01f;
    }

    bool TabView::isScrollable() const {
        return isOverflow();
    }

    float TabView::tabStart(int index) const {
        float sum = 0.0f;
        for (int i = 0; i < index && i < static_cast<int>(titles_.size()); ++i) sum += tabWidth(i);
        return sum;
    }

    float TabView::closeReserve(int index) const {
        if (index < 0 || index >= static_cast<int>(tabClosable_.size())) return 0.0f;
        return (closable_ && tabClosable_[static_cast<std::size_t>(index)]) ? kCloseReserve : 0.0f;
    }

    int TabView::maxScrollStart() const {
        const int n = static_cast<int>(titles_.size());
        if (n <= 1 || !isOverflow()) return 0;
        const float viewport = width() - 2.0f * kScrollButtonW;
        if (viewport <= 0.0f) return n - 1;
        const float total = totalTabWidth();
        float start = 0.0f;
        for (int k = 0; k < n; ++k) {
            if (total - start <= viewport + 0.01f) return k;
            start += tabWidth(k);
        }
        return n - 1;
    }

    int TabView::effectiveScrollIndex() const {
        return std::clamp(scrollStart_, 0, maxScrollStart());
    }

    float TabView::scrollOffset() const {
        const int k = effectiveScrollIndex();
        return (k > 0) ? tabStart(k) : 0.0f;
    }

    void TabView::clampScroll() {
        scrollStart_ = effectiveScrollIndex();
    }

    void TabView::scrollByTab(int delta) {
        if (!isOverflow() || delta == 0) return;
        const int cur = effectiveScrollIndex();
        const int next = std::clamp(cur + delta, 0, maxScrollStart());
        if (next == cur) return;
        scrollStart_ = next;
        hoverTab_ = -1;
        hoverCloseTab_ = -1;
        hoverScrollLeft_ = false;
        hoverScrollRight_ = false;
        updateHoverTooltip();
        requestRedraw();
    }

    void TabView::scrollToShow(int index) {
        if (!isOverflow() || index < 0 || index >= static_cast<int>(titles_.size())) return;
        const float viewport = width() - 2.0f * kScrollButtonW;
        if (viewport <= 0.0f) return;

        const int cur = effectiveScrollIndex();
        const float viewStart = tabStart(cur);
        const float viewEnd = viewStart + viewport;
        const float tabL = tabStart(index);
        const float tabW = tabWidth(index);
        const float tabR = tabL + tabW;

        int target = cur;
        if (tabW > viewport + 0.01f) {
            if (tabL < viewStart || tabR > viewEnd) target = index;
        }
        else if (tabL < viewStart - 0.01f) {
            target = index;
        }
        else if (tabR > viewEnd + 0.01f) {
            const float need = tabR - viewport;
            int best = index;
            float s = 0.0f;
            for (int i = 0; i <= index; ++i) {
                if (s >= need - 0.01f) { best = i; break; }
                s += tabWidth(i);
            }
            target = best;
            if (tabStart(target) + viewport < tabR - 0.01f) target = index;
        }
        target = std::clamp(target, 0, maxScrollStart());
        if (target != effectiveScrollIndex()) {
            scrollStart_ = target;
            requestRedraw();
        }
    }

    float TabView::tabWidth(int index) const {
        if (index < 0 || index >= static_cast<int>(titles_.size())) return 0.0f;

        float textW = 0.0f;
        if (Window* w = window())
            textW = w->MeasureText(titles_[static_cast<std::size_t>(index)], headTextStyle_.font).width;

        float tw = textW + tabPadX_ * 2.0f + closeReserve(index);
        if (maxTabWidth_ > 0.0f && tw > maxTabWidth_) tw = maxTabWidth_;
        return std::max(minTabWidth_, tw);
    }

    bool TabView::tabRect(int index, float& rx, float& rw) const {
        if (index < 0 || index >= static_cast<int>(titles_.size())) return false;

        const float contentLeft = x() + (isOverflow() ? kScrollButtonW : 0.0f);
        rx = contentLeft + tabStart(index) - scrollOffset();
        rw = tabWidth(index);
        return true;
    }

    bool TabView::scrollButtonRect(int dir, float& bx, float& by, float& bw, float& bh) const {
        if (!isOverflow()) return false;
        bw = kScrollButtonW;
        bh = barHeight_;
        bx = (dir < 0) ? x() : x() + width() - bw;
        by = y();
        return true;
    }

    bool TabView::tabCloseRect(int index, float& bx, float& by, float& bw, float& bh) const {
        float rx = 0.0f, rw = 0.0f;
        if (!tabRect(index, rx, rw) || rw <= 0.0f) return false;
        bw = kCloseSize;
        bh = kCloseSize;
        bx = rx + rw - kCloseMargin - kCloseSize;
        by = y() + (barHeight_ - kCloseSize) * 0.5f;
        return true;
    }

    int TabView::tabAtPoint(float px, float py) const {
        if (py < y() || py >= y() + barHeight_) return -1;
        bool overflow = isOverflow();
        float contentLeft = x() + (overflow ? kScrollButtonW : 0.0f);
        float viewportRight = x() + width() - (overflow ? kScrollButtonW : 0.0f);
        if (px < contentLeft || px >= viewportRight) return -1;

        const float rel = px - contentLeft + scrollOffset();
        float cx = 0.0f;
        for (int i = 0; i < static_cast<int>(titles_.size()); ++i) {
            const float tw = tabWidth(i);
            if (rel >= cx && rel < cx + tw) return i;
            cx += tw;
        }
        return -1;
    }

    void TabView::clearCloseHoverState() {
        hoverCloseTab_ = -1;
        pressedCloseTab_ = -1;
        hoverScrollLeft_ = false;
        hoverScrollRight_ = false;
    }

    void TabView::updateHoverTooltip() {
        std::string wanted;
        if (hoverTab_ >= 0 && hoverTab_ < static_cast<int>(titles_.size())) {
            const int i = hoverTab_;
            const float rw = tabWidth(i);
            const float avail = rw - tabPadX_ * 2.0f - closeReserve(i);
            float textW = 0.0f;
            if (Window* w = window())
                textW = w->MeasureText(titles_[static_cast<std::size_t>(i)], headTextStyle_.font).width;
            if (avail > 0.0f && textW > avail + 0.01f)
                wanted = titles_[static_cast<std::size_t>(i)];
        }

        if (wanted == activeTooltip_) return;
        if (wanted.empty()) {
            ClearTooltip();
        }
        else {
            // Moving between two ellipsized tabs keeps the hovered widget (TabView) unchanged, so
            // drop any previous auto-tooltip target before installing the new text.
            if (!activeTooltip_.empty()) {
                ClearTooltip();
                if (Window* w = window()) WindowAccess::ResyncHover(*w);
            }
            SetTooltip(wanted);
        }
        activeTooltip_ = std::move(wanted);
        // Tooltip sync runs before OnMouseMove in the dispatch order; resync on the next frame
        // so a tooltip installed from hover state is picked up without waiting for extra motion.
        if (Window* w = window()) WindowAccess::RequestHoverResync(*w);
    }

    bool TabView::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        const int n = static_cast<int>(titles_.size());
        if (n <= 0) return false;

        int target = current_;
        switch (e.key) {
        case Key::LeftArrow:  target = (current_ < 0) ? 0 : current_ - 1; break;
        case Key::RightArrow: target = (current_ < 0) ? 0 : current_ + 1; break;
        case Key::Home:       target = 0; break;
        case Key::End:        target = n - 1; break;
        default:
            return false;
        }

        target = std::clamp(target, 0, n - 1);
        selectByUser(target);
        scrollToShow(target);
        e.accept();
        return true;
    }

    bool TabView::OnMousePress(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (e.button != MouseButton::Left) return false;

        if (isOverflow()) {
            float bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f;
            if (scrollButtonRect(-1, bx, by, bw, bh) &&
                drawutil::HitRect(e.x, e.y, bx, by, bw, bh)) {
                if (effectiveScrollIndex() > 0) scrollByTab(-1);
                e.accept();
                return true;
            }
            if (scrollButtonRect(1, bx, by, bw, bh) &&
                drawutil::HitRect(e.x, e.y, bx, by, bw, bh)) {
                if (effectiveScrollIndex() < maxScrollStart()) scrollByTab(1);
                e.accept();
                return true;
            }
        }

        const int i = tabAtPoint(e.x, e.y);
        if (i >= 0 && canCloseTab(i)) {
            float bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f;
            if (tabCloseRect(i, bx, by, bw, bh) &&
                drawutil::HitRect(e.x, e.y, bx, by, bw, bh)) {
                pressedCloseTab_ = i;
                pressedTab_ = -1;
                e.accept();
                return true;
            }
        }

        if (i < 0) return false;
        pressedTab_ = i;
        e.accept();
        return true;
    }

    bool TabView::OnMouseRelease(MouseEvent& e) {
        if (!isEnabled()) { pressedTab_ = -1; pressedCloseTab_ = -1; return false; }

        if (pressedCloseTab_ >= 0) {
            const int was = pressedCloseTab_;
            pressedCloseTab_ = -1;
            float bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f;
            if (was >= 0 && was < static_cast<int>(titles_.size()) && canCloseTab(was)
                && tabCloseRect(was, bx, by, bw, bh)
                && drawutil::HitRect(e.x, e.y, bx, by, bw, bh)) {
                RemoveTab(was);
            }
            e.accept();
            return true;
        }

        if (pressedTab_ < 0) return false;

        const int was = pressedTab_;
        pressedTab_ = -1;

        if (tabAtPoint(e.x, e.y) == was) selectByUser(was);
        e.accept();
        return true;
    }

    bool TabView::OnMouseMove(MouseEvent& e) {
        int newHover = tabAtPoint(e.x, e.y);
        bool newLeft = false, newRight = false;
        if (isOverflow()) {
            float bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f;
            if (scrollButtonRect(-1, bx, by, bw, bh) && drawutil::HitRect(e.x, e.y, bx, by, bw, bh))
                newLeft = true;
            if (scrollButtonRect(1, bx, by, bw, bh) && drawutil::HitRect(e.x, e.y, bx, by, bw, bh))
                newRight = true;
            if (newLeft || newRight) newHover = -1;
        }

        int newHoverClose = -1;
        if (newHover >= 0 && canCloseTab(newHover)) {
            float bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f;
            if (tabCloseRect(newHover, bx, by, bw, bh) &&
                drawutil::HitRect(e.x, e.y, bx, by, bw, bh))
                newHoverClose = newHover;
        }

        const bool changed = (newHover != hoverTab_) || (newLeft != hoverScrollLeft_) ||
            (newRight != hoverScrollRight_) || (newHoverClose != hoverCloseTab_);
        if (!changed) return false;

        hoverTab_ = newHover;
        hoverCloseTab_ = newHoverClose;
        hoverScrollLeft_ = newLeft;
        hoverScrollRight_ = newRight;
        updateHoverTooltip();
        requestRedraw();
        return true;
    }

    void TabView::OnMouseLeave() {
        const bool changed = hoverTab_ != -1 || hoverCloseTab_ != -1 ||
            hoverScrollLeft_ || hoverScrollRight_;
        hoverTab_ = -1;
        hoverCloseTab_ = -1;
        hoverScrollLeft_ = false;
        hoverScrollRight_ = false;
        updateHoverTooltip();
        if (changed) requestRedraw();
    }

    bool TabView::OnMouseWheel(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (!isOverflow()) return false;
        if (e.y < y() || e.y >= y() + barHeight_) return false;
        if (e.x < x() || e.x >= x() + width()) return false;
        if (e.wheelDelta == 0) return false;

        // Vertical wheel maps to horizontal: down (negative) moves to later tabs, up to earlier ones.
        const int step = (e.wheelDelta < 0) ? 1 : -1;
        scrollByTab(step);
        e.accept();
        return true;
    }

    void TabView::Paint(FrameCollector& fc) const {
        Panel::Paint(fc);

        const float w = width();
        const float barH = barHeight_;
        if (w <= 0.0f || barH <= 0.0f) return;
        const Theme& th = fc.GetTheme();

        const Color4f normalText = headTextStyle_.colors.get(WidgetState::Normal).text;
        const Color4f activeText = headActiveTextStyle_.colors.get(WidgetState::Normal).text;

        const bool overflow = isOverflow();
        const float contentLeft = x() + (overflow ? kScrollButtonW : 0.0f);
        const float viewportW = std::max(0.0f, w - (overflow ? 2.0f * kScrollButtonW : 0.0f));
        const float viewportRight = contentLeft + viewportW;

        fc.PushClip(x(), y(), w, barH);

        drawutil::PaintRoundedRect(fc, x(), y(), w, barH, 0.0f, barBackground_);
        if (dividerColor_.a > 0.0f)
            drawutil::PaintRoundedRect(fc, x(), y() + barH - 1.0f, w, 1.0f, 0.0f, dividerColor_);

        if (!titles_.empty()) {
            if (overflow) fc.PushClip(contentLeft, y(), viewportW, barH);

            for (int i = 0; i < static_cast<int>(titles_.size()); ++i) {
                float rx = 0.0f, rw = 0.0f;
                if (!tabRect(i, rx, rw) || rw <= 0.0f) continue;

                const float tabL = rx;
                const float tabR = rx + rw;
                const float visL = overflow ? std::max(tabL, contentLeft) : tabL;
                const float visR = overflow ? std::min(tabR, viewportRight) : tabR;
                if (visR <= visL) continue;
                const bool clipped = overflow && (visL > tabL + 0.01f || visR < tabR - 0.01f);

                const bool active = (i == current_);

                if (active) {
                    if (indicator_ == TabIndicator::Fill) {
                        drawutil::PaintRoundedRect(fc, rx, y() + 4.0f, rw, barH - 8.0f, tabRadius_, activeBackground_);
                    }
                    else {
                        drawutil::PaintRoundedRect(fc, rx, y() + barH - indicatorHeight_,
                            rw, indicatorHeight_, indicatorHeight_ * 0.5f, indicatorColor_);
                    }
                    // Keyboard focus cue: outline only the active tab header instead of the
                    // whole control, so focusing a TabView no longer frames the entire page.
                    if (showsFocusRing(th)) {
                        const float fw = th.focusRing.width;
                        const float inset = 2.0f + std::max(0.0f, th.focusRing.offset);
                        const float fwBox = rw - inset * 2.0f;
                        const float fhBox = barH - inset * 2.0f;
                        if (fwBox > fw * 2.0f && fhBox > fw * 2.0f) {
                            drawutil::PaintBox(fc, rx + inset, y() + inset, fwBox, fhBox,
                                std::max(0.0f, tabRadius_ - inset), fw,
                                FocusRingColor(th), Color4f{ 0.0f, 0.0f, 0.0f, 0.0f });
                        }
                    }
                }
                else if (i == hoverTab_) {
                    drawutil::PaintRoundedRect(fc, rx, y() + 4.0f, rw, barH - 8.0f, tabRadius_, hoverBackground_);
                }

                const float reserve = closeReserve(i);
                if (isTabCloseVisible(i)) {
                    float bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f;
                    if (tabCloseRect(i, bx, by, bw, bh)) {
                        const bool hot = (hoverCloseTab_ == i) || (pressedCloseTab_ == i);
                        if (hot && hoverBackground_.a > 0.0f)
                            drawutil::PaintRoundedRect(fc, bx, by, bw, bh, bw * 0.25f, hoverBackground_);
                        Color4f cc = (mutedColor_.a > 0.0f) ? mutedColor_ : normalText;
                        if (hot) cc = (textColor_.a > 0.0f) ? textColor_ : cc.darken(0.25f);
                        const float cx = bx + bw * 0.5f;
                        const float cy = by + bh * 0.5f;
                        const float arm = 4.0f;
                        const float half = 0.75f;
                        const auto stroke = [&](float dx, float dy) {
                            const float len = std::sqrt(dx * dx + dy * dy);
                            if (len <= 1e-5f) return;
                            const float nx = -dy / len * half;
                            const float ny = dx / len * half;
                            const std::vector<Vec2> q{
                                Vec2{ cx - dx + nx, cy - dy + ny },
                                Vec2{ cx + dx + nx, cy + dy + ny },
                                Vec2{ cx + dx - nx, cy + dy - ny },
                                Vec2{ cx - dx - nx, cy - dy - ny },
                            };
                            fc.AddShape(PolygonShape(q, true), cc, 0.f, 0.f, 0.f, 0.f, 0.f);
                        };
                        stroke(arm, arm);
                        stroke(arm, -arm);
                    }
                }

                const std::string& title = titles_[static_cast<std::size_t>(i)];
                if (title.empty()) continue;

                const TextStyle& style = active ? headActiveTextStyle_ : headTextStyle_;
                float textLeft = rx + tabPadX_;
                float textAvail = rw - tabPadX_ * 2.0f - reserve;
                if (clipped) {
                    const float clipL = std::max(rx + tabPadX_, visL + 2.0f);
                    const float clipR = std::min(rx + rw - tabPadX_ - reserve, visR - 2.0f);
                    textLeft = clipL;
                    textAvail = std::max(0.0f, clipR - clipL);
                }
                if (textAvail <= 0.0f) continue;

                const float fullW = fc.MeasureText(title, style.font).width;
                std::string shown;
                const std::string* drawStr = &title;
                if (fullW > textAvail + 0.01f) {
                    shown = drawutil::EllipsizeToWidth(fc, title, style.font, textAvail);
                    if (shown.empty()) continue;
                    drawStr = &shown;
                }

                const TextMetrics tm = fc.MeasureText(*drawStr, style.font);
                if (tm.width <= 0.0f) continue;

                float tx = 0.0f;
                if (!clipped && reserve <= 0.0f)
                    tx = rx + (rw - tm.width) * 0.5f;
                else
                    tx = textLeft + (textAvail - tm.width) * 0.5f;
                const float ty = y() + (barH - tm.height) * 0.5f;
                fc.AddText(*drawStr, style.font, tx, ty + tm.ascent, active ? activeText : normalText);
            }

            if (overflow) fc.PopClip();
        }

        if (overflow) {
            for (int dir = -1; dir <= 1; dir += 2) {
                float bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f;
                if (!scrollButtonRect(dir, bx, by, bw, bh)) continue;
                const bool enabled = (dir < 0)
                    ? (effectiveScrollIndex() > 0)
                    : (effectiveScrollIndex() < maxScrollStart());
                const bool hovered = (dir < 0) ? hoverScrollLeft_ : hoverScrollRight_;
                if (hovered && enabled && hoverBackground_.a > 0.0f)
                    drawutil::PaintRoundedRect(fc, bx + 2.0f, by + 4.0f, bw - 4.0f, bh - 8.0f,
                        4.0f, hoverBackground_);

                Color4f col = (mutedColor_.a > 0.0f) ? mutedColor_ : normalText;
                if (!enabled) col = col.withAlpha(col.a * 0.35f);
                else if (hovered) col = (textColor_.a > 0.0f) ? textColor_ : col.darken(0.25f);
                drawutil::PaintChevron(fc, bx + bw * 0.5f, by + bh * 0.5f, 4.0f, 1.5f,
                    dir < 0 ? drawutil::ChevronDir::Left : drawutil::ChevronDir::Right, col);
            }
        }

        fc.PopClip();

        // Empty state: centered muted hint inside the content area.
        if (titles_.empty() && height() > barH) {
            const std::string emptyMsg = "没有打开的标签";
            const TextMetrics tm = fc.MeasureText(emptyMsg, headTextStyle_.font);
            if (tm.width > 0.0f) {
                Color4f col = (mutedColor_.a > 0.0f) ? mutedColor_ : normalText;
                const float areaY = y() + barH;
                const float areaH = height() - barH;
                const float tx = x() + (w - tm.width) * 0.5f;
                const float ty = areaY + (areaH - tm.height) * 0.5f;
                fc.AddText(emptyMsg, headTextStyle_.font, tx, ty + tm.ascent, col);
            }
        }
    }

    void TabView::requestRedraw() {
        RequestWindowRedraw();
    }
}
