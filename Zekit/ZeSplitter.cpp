
#include "pch.h"

#include <algorithm>
#include <cmath>

#include "include/ZeSplitter.h"
#include "ZeDrawUtil.h"
#include "include/Zekit.h"
#include "ZeValueAnim.h"

#include "ZeFrameCollector.h"
#include "ZeRoundedRectShape.h"

namespace Kit {

    namespace {
        constexpr float kHitSlop = 2.0f;
        constexpr float kDefaultMin = 32.0f;
        constexpr float kTwoPaneFirst = 0.4f;
    }

    Splitter::Splitter(bool horizontal) : horizontal_(horizontal) {
        SetDirection(horizontal ? FlexDirection::Row : FlexDirection::Column);

        SetGap(handleW_, handleW_);
        SetPadding(0.0f, 0.0f);

        ApplyTheme(Themes::Light());
    }

    void Splitter::SetHorizontal(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (horizontal_ == on) return;
        horizontal_ = on;
        SetDirection(on ? FlexDirection::Row : FlexDirection::Column);
        Invalidate();
        RequestWindowRedraw();
    }

    void Splitter::SetHandleWidth(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        handleW_ = (px > 0.0f) ? px : 0.0f;
        SetGap(handleW_, handleW_);
        Invalidate();
        RequestWindowRedraw();
    }

    void Splitter::SetHandleColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        handleColor_ = c;
        markStyled();
        RequestWindowRedraw();
    }

    void Splitter::SetHandleActiveColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        handleActiveColor_ = c;
        markStyled();
        RequestWindowRedraw();
    }

    void Splitter::SetHandleRadius(float r) {
        if (rejectIfMovedFrom(__func__)) return;
        handleRadius_ = (r > 0.0f) ? r : 0.0f;
        markStyled();
        RequestWindowRedraw();
    }

    void Splitter::ApplyTheme(const Theme& t) {
        handleColor_ = t.splitter.handleColor;
        handleActiveColor_ = t.splitter.handleActiveColor;
        handleRadius_ = (t.splitter.radius > 0.0f) ? t.splitter.radius : 0.0f;
        SetPanelStyleForTheme(t.surface, 1.0f, t.border);
    }

    void Splitter::resetDefaultRatios() {
        int n = 0;
        for (Widget* w : panes_) if (w) ++n;
        if (n <= 0) return;

        if (n == 2) {
            paneRatios_[0] = kTwoPaneFirst;
            paneRatios_[1] = 1.0f - kTwoPaneFirst;
            return;
        }

        const float each = 1.0f / static_cast<float>(n);
        for (size_t i = 0; i < panes_.size(); ++i)
            paneRatios_[i] = panes_[i] ? each : 0.0f;
    }

    std::vector<int> Splitter::visiblePanes() const {
        std::vector<int> vis;
        for (int i = 0; i < static_cast<int>(panes_.size()); ++i)
            if (panes_[i] && panes_[i]->isVisible()) vis.push_back(i);
        return vis;
    }

    int Splitter::handleCount() const {
        const int n = static_cast<int>(visiblePanes().size());
        return (n > 1) ? n - 1 : 0;
    }

    float Splitter::availableMainAxis() const {
        const float axis = horizontal_ ? width() : height();
        return std::max(0.0f, axis - handleW_ * static_cast<float>(handleCount()));
    }

    void Splitter::setPaneMain(Widget* w, float px, float grow) {
        if (!w) return;
        if (horizontal_) w->SetWidth(px);
        else             w->SetHeight(px);
        w->SetFlexGrow(grow);
    }

    float Splitter::minMainOf(int i) const {
        const Widget* w = (i >= 0 && i < static_cast<int>(panes_.size())) ? panes_[i] : nullptr;
        float m = minPane(i);
        if (w) m = std::max(m, horizontal_ ? w->minWidth() : w->minHeight());
        return m;
    }

    float Splitter::mainSizeOf(const Widget* w) const {
        if (!w) return 0.0f;
        return horizontal_ ? w->width() : w->height();
    }

    void Splitter::SetMinPane(int i, float px) {
        if (rejectIfMovedFrom(__func__)) return;
        if (i < 0) return;
        if (static_cast<size_t>(i) >= paneMins_.size())
            paneMins_.resize(i + 1, kDefaultMin);
        paneMins_[i] = (px > 0.0f) ? px : 0.0f;
        Invalidate();
        RequestWindowRedraw();
    }

    float Splitter::minPane(int i) const {
        if (i < 0 || static_cast<size_t>(i) >= paneMins_.size()) return kDefaultMin;
        return paneMins_[i];
    }

    void Splitter::SetMinFirst(float px)  {
        if (rejectIfMovedFrom(__func__)) return;
            SetMinPane(0, px); }    void Splitter::SetMinSecond(float px) {
        if (rejectIfMovedFrom(__func__)) return;
            SetMinPane(1, px); }
    float Splitter::paneSize(int i) const {
        if (i < 0 || static_cast<size_t>(i) >= paneSizes_.size()) return 0.0f;
        return paneSizes_[i];
    }

    float Splitter::paneRatio(int i) const {
        if (i < 0 || static_cast<size_t>(i) >= paneRatios_.size()) return 0.0f;
        return paneRatios_[i];
    }

    void Splitter::rebalanceRatios(int fixedIndex) {
        const std::vector<int> vis = visiblePanes();
        if (vis.size() < 2) return;

        const int last = vis.back();
        if (last == fixedIndex) return;

        float sum = 0.0f;
        for (int i : vis) if (i != last) sum += paneRatios_[i];
        paneRatios_[last] = std::max(0.0f, 1.0f - sum);
    }

    void Splitter::SetPaneRatio(int i, float r) {
        if (rejectIfMovedFrom(__func__)) return;
        if (i < 0 || i >= static_cast<int>(panes_.size()) || !panes_[i]) return;

        paneRatios_[i] = std::clamp(r, 0.0f, 1.0f);
        explicitRatios_ = true;
        rebalanceRatios(i);
        Invalidate();
        RequestWindowRedraw();
    }

    void Splitter::SetPaneSize(int i, float px) {
        if (rejectIfMovedFrom(__func__)) return;
        if (i < 0 || i >= static_cast<int>(panes_.size()) || !panes_[i]) return;

        const float avail = availableMainAxis();
        if (avail <= 0.0f) {
            paneSizes_[i] = 0.0f;
            setPaneMain(panes_[i], std::max(0.0f, px), 0.0f);
            RequestWindowRedraw();
            return;
        }

        const std::vector<int> vis = visiblePanes();
        const bool trailing = !vis.empty() && vis.back() == i && vis.size() >= 2;
        if (trailing) {
            const int prev = vis[vis.size() - 2];
            float others = 0.0f;
            for (int j : vis) if (j != i && j != prev) others += paneSizes_[j];
            SetPaneSize(prev, avail - others - std::max(0.0f, px));
            return;
        }

        SetPaneRatio(i, std::max(0.0f, px) / avail);
    }

    void Splitter::SetFirstSize(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        applyFirstSize(px);
        RequestWindowRedraw();
    }

    void Splitter::SetFirstRatio(float r) {
        if (rejectIfMovedFrom(__func__)) return;
            SetPaneRatio(0, r); }
    void Splitter::SetInitialRatio(float r) {
        if (rejectIfMovedFrom(__func__)) return;
        const float clamped = std::clamp(r, 0.0f, 1.0f);
        initialRatioValue_ = clamped;
        initialRatioSet_ = true;

        if (!panes_.empty() && panes_[0]) {
            initialRatioPending_ = false;
            SetPaneRatio(0, clamped);
            // Snapshot the resulting ratios (rebalanced across all visible panes) as the reset target.
            initialRatios_ = paneRatios_;
            initialCaptured_ = true;
        } else {
            initialRatioPending_ = true;
        }
    }

    void Splitter::captureInitialRatios() {
        if (initialCaptured_) return;
        initialRatios_ = paneRatios_;
        if (!initialRatios_.empty()) initialRatioValue_ = initialRatios_[0];
        initialCaptured_ = true;
    }

    void Splitter::resetToInitialRatio() {
        if (!initialRatios_.empty()) {
            for (std::size_t i = 0; i < panes_.size() && i < initialRatios_.size(); ++i) {
                if (panes_[i]) paneRatios_[i] = initialRatios_[i];
            }
        } else {
            resetDefaultRatios();
        }
        initialRatioValue_ = initialRatios_.empty() ? paneRatio(0)
            : initialRatios_[0];
        explicitRatios_ = true;
        Invalidate();
        RequestWindowRedraw();
    }

    void Splitter::applyFirstSize(float px, bool recordRatio) {
        if (panes_.empty() || !panes_[0]) return;

        if (recordRatio) {
            SetPaneSize(0, px);
            return;
        }

        const std::vector<int> vis = visiblePanes();
        const bool trailing = !vis.empty() && vis.back() == 0;
        setPaneMain(panes_[0], trailing ? 0.0f : std::max(0.0f, px), trailing ? 1.0f : 0.0f);
    }

    void Splitter::DoLayout() {
        const std::vector<int> vis = visiblePanes();
        const float axis = horizontal_ ? width() : height();

        if (axis <= 0.0f || vis.empty()) {
            Panel::DoLayout();
            return;
        }

        if (vis.size() == 1) {
            setPaneMain(panes_[vis[0]], 0.0f, 1.0f);
            Panel::DoLayout();
            paneSizes_[vis[0]] = mainSizeOf(panes_[vis[0]]);
            laidOutHorizontal_ = horizontal_;
            laidOut_ = true;
            return;
        }

        const float avail = availableMainAxis();

        if (initialRatioPending_ && !panes_.empty() && panes_[0]) {
            initialRatioPending_ = false;
            paneRatios_[0] = std::clamp(initialRatioValue_, 0.0f, 1.0f);
            rebalanceRatios(0);
            explicitRatios_ = true;
        }

        const bool orientationChanged = laidOut_ && (laidOutHorizontal_ != horizontal_);
        if (!orientationChanged) {
            for (size_t k = 0; k + 1 < vis.size(); ++k) {
                const int i = vis[k];
                const float pref = horizontal_ ? panes_[i]->prefWidth() : panes_[i]->prefHeight();
                if (paneSizes_[i] > 0.0f && pref > 0.0f && std::fabs(pref - paneSizes_[i]) > 0.5f) {
                    paneSizes_[i] = pref;
                    if (avail > 0.0f) paneRatios_[i] = std::clamp(pref / avail, 0.0f, 1.0f);
                    explicitRatios_ = true;
                }
            }
        }

        float sum = 0.0f;
        for (int i : vis) sum += paneRatios_[i];
        if (sum <= 0.0f) {
            resetDefaultRatios();
            sum = 0.0f;
            for (int i : vis) sum += paneRatios_[i];
            if (sum <= 0.0f) {
                const float each = 1.0f / static_cast<float>(vis.size());
                for (int i : vis) paneRatios_[i] = each;
                sum = 1.0f;
            }
        }

        const int last = vis.back();
        float used = 0.0f;
        for (size_t k = 0; k + 1 < vis.size(); ++k) {
            const int i = vis[k];

            float restMin = 0.0f;
            for (size_t j = k + 1; j < vis.size(); ++j) restMin += minMainOf(vis[j]);

            float px = avail * paneRatios_[i] / sum;
            const float lo = minMainOf(i);
            const float hi = std::max(lo, avail - used - restMin);
            px = std::clamp(px, lo, hi);

            setPaneMain(panes_[i], px, 0.0f);
            used += px;
        }
        setPaneMain(panes_[last], 0.0f, 1.0f);

        Panel::DoLayout();

        for (int i : vis) paneSizes_[i] = mainSizeOf(panes_[i]);
        laidOutHorizontal_ = horizontal_;
        laidOut_ = true;

        // Record the ratio of the first real layout as the double-click reset target.
        if (!initialCaptured_) {
            initialRatios_.assign(panes_.size(), 0.0f);
            for (int i : vis) initialRatios_[i] = paneRatios_[i];
            if (!initialRatios_.empty()) initialRatioValue_ = initialRatios_[0];
            initialCaptured_ = true;
        }
    }

    bool Splitter::handleRect(int index, float& rx, float& ry, float& rw, float& rh) const {
        if (handleW_ <= 0.0f) return false;

        const std::vector<int> vis = visiblePanes();
        if (index < 0 || index + 1 >= static_cast<int>(vis.size())) return false;

        Widget* before = panes_[vis[index]];
        if (!before) return false;

        if (horizontal_) {
            rx = before->x() + before->width();
            ry = y();
            rw = handleW_;
            rh = height();
        }
        else {
            rx = x();
            ry = before->y() + before->height();
            rw = width();
            rh = handleW_;
        }
        return rw > 0.0f && rh > 0.0f;
    }

    int Splitter::handleAt(float px, float py) const {
        const int n = handleCount();
        for (int i = 0; i < n; ++i) {
            float rx, ry, rw, rh;
            if (!handleRect(i, rx, ry, rw, rh)) continue;
            if (px >= rx - kHitSlop && px < rx + rw + kHitSlop
                && py >= ry - kHitSlop && py < ry + rh + kHitSlop)
                return i;
        }
        return -1;
    }

    void Splitter::Paint(FrameCollector& fc) const {
        Panel::Paint(fc);

        const int n = handleCount();
        for (int i = 0; i < n; ++i) {
            float rx, ry, rw, rh;
            if (!handleRect(i, rx, ry, rw, rh)) continue;

            const bool focusedBar = showsFocusRing(fc.GetTheme())
                && (i == focusHandle_ || handleCount() == 1);
            const bool active = (dragging_ && dragHandle_ == i)
                || (!dragging_ && hoverHandle_ == i)
                || focusedBar;

            if (active && handleActiveColor_.a > 0.0f && handleThickness_ > 0.0f) {
                const float t = std::min(handleThickness_, std::min(rw, rh));
                const float along = horizontal_ ? rh : rw;
                const float inset = std::min(handleInset_, (along - t) * 0.5f);
                const float span = std::max(t, along - inset * 2.0f);
                const float r = std::min(handleRadius_ > 0.0f ? handleRadius_ : t * 0.5f, t * 0.5f);
                if (horizontal_) {
                    const float x = rx + (rw - t) * 0.5f;
                    drawutil::PaintRoundedRect(fc, x, ry + (rh - span) * 0.5f, t, span, r, handleActiveColor_);
                }
                else {
                    const float y = ry + (rh - t) * 0.5f;
                    drawutil::PaintRoundedRect(fc, rx + (rw - span) * 0.5f, y, span, t, r, handleActiveColor_);
                }
                continue;
            }

            if (handleColor_.a <= 0.0f) continue;
            if (horizontal_) {
                const float x = rx + (rw - 1.0f) * 0.5f;
                drawutil::PaintRoundedRect(fc, x, ry, 1.0f, rh, 0.0f, handleColor_);
            }
            else {
                const float y = ry + (rh - 1.0f) * 0.5f;
                drawutil::PaintRoundedRect(fc, rx, y, rw, 1.0f, 0.0f, handleColor_);
            }
        }
    }

    void Splitter::SetHandleThickness(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        handleThickness_ = std::max(0.0f, px);
        RequestWindowRedraw();
    }

    void Splitter::SetHandleInset(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        handleInset_ = std::max(0.0f, px);
        RequestWindowRedraw();
    }

    void Splitter::dragHandleBy(int index, float delta) {
        const std::vector<int> vis = visiblePanes();
        if (index < 0 || index + 1 >= static_cast<int>(vis.size())) return;

        const int a = vis[index];
        const int b = vis[index + 1];
        if (static_cast<size_t>(a) >= dragStartSizes_.size()) return;

        const float sa = dragStartSizes_[a];
        const float sb = (static_cast<size_t>(b) < dragStartSizes_.size())
                       ? dragStartSizes_[b] : paneSizes_[b];
        const float total = sa + sb;
        const float lo = minMainOf(a);
        const float hi = total - minMainOf(b);

        const float na = (hi >= lo) ? std::clamp(sa + delta, lo, hi) : sa;
        const float nb = total - na;

        const float avail = availableMainAxis();
        if (avail > 0.0f) {
            paneRatios_[a] = na / avail;
            paneRatios_[b] = nb / avail;
        }

        setPaneMain(panes_[a], na, 0.0f);
        if (b == vis.back()) setPaneMain(panes_[b], 0.0f, 1.0f);
        else                 setPaneMain(panes_[b], nb, 0.0f);

        paneSizes_[a] = na;
        explicitRatios_ = true;
    }

    bool Splitter::OnMousePress(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (e.button != MouseButton::Left) return false;

        const int h = handleAt(e.x, e.y);
        if (h < 0) return false;

        focusHandle_ = h;

        // Double-click on a bar restores the initial ratio (no drag starts).
        const long long now = detail::NowMs();
        const bool isDouble = lastPressHandle_ == h
            && lastPressMs_ > 0 && (now - lastPressMs_) <= 400
            && std::fabs(e.x - lastPressX_) <= 4.0f
            && std::fabs(e.y - lastPressY_) <= 4.0f;
        if (isDouble) {
            lastPressMs_ = 0;
            lastPressHandle_ = -1;
            dragging_ = false;
            dragHandle_ = -1;
            resetToInitialRatio();
            e.accept();
            return true;
        }
        lastPressMs_ = now;
        lastPressHandle_ = h;
        lastPressX_ = e.x;
        lastPressY_ = e.y;

        dragging_ = true;
        dragHandle_ = h;
        dragStartPos_ = horizontal_ ? e.x : e.y;
        dragStartSizes_.assign(panes_.size(), 0.0f);
        for (size_t i = 0; i < panes_.size(); ++i)
            dragStartSizes_[i] = mainSizeOf(panes_[i]);

        RequestWindowRedraw();
        e.accept();
        return true;
    }

    bool Splitter::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        const int n = handleCount();
        if (n <= 0) return false;

        const int handle = std::clamp(focusHandle_, 0, n - 1);
        const float step = hasModifier(e.modifiers, KeyboardModifiers::Shift) ? 32.0f : 8.0f;
        float delta = 0.0f;
        bool extreme = false;
        bool moveToMin = false;

        if (horizontal_) {
            // Left-right split: the bar is vertical, so Left / Right adjust it.
            if (e.key == Key::LeftArrow)       delta = -step;
            else if (e.key == Key::RightArrow) delta = step;
            else if (e.key == Key::Home)       { extreme = true; moveToMin = true; }
            else if (e.key == Key::End)        { extreme = true; moveToMin = false; }
            else return false;
        } else {
            // Top-bottom split: the bar is horizontal, so Up / Down adjust it.
            if (e.key == Key::UpArrow)         delta = -step;
            else if (e.key == Key::DownArrow)  delta = step;
            else if (e.key == Key::Home)       { extreme = true; moveToMin = true; }
            else if (e.key == Key::End)        { extreme = true; moveToMin = false; }
            else return false;
        }

        dragStartSizes_.assign(panes_.size(), 0.0f);
        for (size_t i = 0; i < panes_.size(); ++i)
            dragStartSizes_[i] = mainSizeOf(panes_[i]);

        if (extreme) dragHandleBy(handle, moveToMin ? -1.0e6f : 1.0e6f);
        else         dragHandleBy(handle, delta);

        Invalidate();
        RequestWindowRedraw();
        e.accept();
        return true;
    }

    void Splitter::OnFocusIn() {
        RequestWindowRedraw();
    }

    void Splitter::OnFocusOut() {
        RequestWindowRedraw();
    }

    bool Splitter::OnMouseMove(MouseEvent& e) {
        if (dragging_) {
            const float cur = horizontal_ ? e.x : e.y;
            dragHandleBy(dragHandle_, cur - dragStartPos_);
            e.accept();
            return true;
        }

        const int over = handleAt(e.x, e.y);
        if (over != hoverHandle_) {
            hoverHandle_ = over;
            RequestWindowRedraw();
            return true;
        }
        return false;
    }

    bool Splitter::OnMouseRelease(MouseEvent& e) {
        if (!dragging_) return false;

        dragging_ = false;
        dragHandle_ = -1;
        hoverHandle_ = handleAt(e.x, e.y);
        RequestWindowRedraw();
        e.accept();
        return true;
    }

    void Splitter::OnMouseLeave() {
        if (hoverHandle_ >= 0) {
            hoverHandle_ = -1;
            RequestWindowRedraw();
        }
    }

    Cursor Splitter::cursorAt(float x, float y) const {
        if (dragging_ || hitHandle(x, y))
            return horizontal_ ? Cursor::SizeWE : Cursor::SizeNS;

        return Cursor::Arrow;
    }
}
