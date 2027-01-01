#include "pch.h"
#include "include/ZeLayoutBase.h"
#include "include/Zekit.h"
#include "include/ZeLog.h"
#include "ZeLayoutInternal.h"
#include "ZePaintCache.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <typeinfo>
#if defined(__GNUG__)
#  include <cxxabi.h>
#endif

namespace Kit {

    LayoutBase::~LayoutBase() {
        // L3：把本容器从窗口的"帧前统一触发"队列中摘除，避免悬挂指针。
        // 此刻（LayoutBase 析构段）window()/parent_ 仍有效；派生段已析构但不需要它们。
        if (Window* win = window())
            WindowAccess::RemoveLayoutChanged(*win, *this);
    }

    void LayoutBase::SetDirection(FlexDirection d) {
        if (rejectIfMovedFrom(__func__)) return;
        if (style_.direction == d) return;
        style_.direction = d;
        Invalidate();
        RequestWindowRedraw();
    }

    void LayoutBase::SetJustify(JustifyContent j) {
        if (rejectIfMovedFrom(__func__)) return;
        if (style_.justifyContent == j) return;
        style_.justifyContent = j;
        Invalidate();
        RequestWindowRedraw();
    }

    void LayoutBase::SetAlign(AlignItems a) {
        if (rejectIfMovedFrom(__func__)) return;
        if (style_.alignItems == a) return;
        style_.alignItems = a;
        Invalidate();
        RequestWindowRedraw();
    }

    void LayoutBase::SetSpacing(float spacing) {
        if (rejectIfMovedFrom(__func__)) return;
        const float v = (spacing > 0.0f) ? spacing : 0.0f;
        if (style_.columnGap == v && style_.rowGap == v) return;
        style_.rowGap = v;
        style_.columnGap = v;
        Invalidate();
        RequestWindowRedraw();
    }

    void LayoutBase::SetGap(float rowGap, float columnGap) {
        if (rejectIfMovedFrom(__func__)) return;
        const float r = (rowGap > 0.0f) ? rowGap : 0.0f;
        const float c = (columnGap > 0.0f) ? columnGap : 0.0f;
        if (style_.rowGap == r && style_.columnGap == c) return;
        style_.rowGap = r;
        style_.columnGap = c;
        Invalidate();
        RequestWindowRedraw();
    }

    void LayoutBase::SetPadding(float left, float top, float right, float bottom) {
        if (rejectIfMovedFrom(__func__)) return;
        const float l = (left > 0.0f) ? left : 0.0f;
        const float t = (top > 0.0f) ? top : 0.0f;
        const float r = (right > 0.0f) ? right : 0.0f;
        const float b = (bottom > 0.0f) ? bottom : 0.0f;
        if (padding_.left == l && padding_.top == t &&
            padding_.right == r && padding_.bottom == b) return;
        padding_ = { l, t, r, b };
        Invalidate();
        RequestWindowRedraw();
    }

    void LayoutBase::SetPadding(float horizontal, float vertical) {
        if (rejectIfMovedFrom(__func__)) return;
        SetPadding(horizontal, vertical, horizontal, vertical);
        RequestWindowRedraw();
    }

    void LayoutBase::Invalidate() {
        if (rejectIfMovedFrom(__func__)) return;
        dirty_ = true;
        dirtyPropagated_ = false;

        // L1：布局输入变化（padding/spacing/direction/...）会改变本容器及其祖先的
        // hint 聚合值——推进布局轮使所有 hint 测量缓存失效。
        BumpLayoutEpoch();

        // Cached child-extent / leaf snapshot no longer describes the pending layout.
        childLeavesKnown_ = false;
        linearSpanAxis_ = 0;
        hintCacheEpoch_ = 0;
        hintCacheHEpoch_ = 0;
        hintCacheHDWEpoch_ = 0;
        hintCacheForEpoch_ = 0;
        invalidateHintCache();
        BumpHitIndexEpoch();

        if (!laying_) {
            noteHoverResync();
        }

        if (!laying_) {
            RequestWindowRedraw();
        }
    }

    void LayoutBase::OnLayoutInputChanged() {
        if (rejectIfMovedFrom(__func__)) return;
        if (laying_) return;
        if (propagating_) return;

        // Direct entry from a tree edit / geometry change starts outside any
        // propagation context; establish one so ResolvePropagationWindow() sees the
        // real window instead of treating a mounted node as an offline subtree.
        detail::PropagationScope scope(this);

        const bool alreadyNotified = dirtyPropagated_;

        dirty_ = true;
        childLeavesKnown_ = false;
        linearSpanAxis_ = 0;
        // This container's own measurement inputs changed: drop its hint caches. The
        // cached per-child hints of untouched descendants stay valid.
        hintCacheEpoch_ = 0;
        hintCacheHEpoch_ = 0;
        hintCacheHDWEpoch_ = 0;
        hintCacheForEpoch_ = 0;
        invalidateHintCache();
        PaintCacheAccess::MarkDirty(*this);

        // Already dirty and (scheduled or synchronously dispatched) in this stretch:
        // repeated notifications triggered by one compound edit are no-ops.
        if (alreadyNotified) return;

        dirtyPropagated_ = true;

        if (Window* win = detail::ResolvePropagationWindow()) {
            // 传播上下文已定位窗口（O(1)，见 Widget::notifyLayoutInputChanged）：
            // 轮推进 / 帧请求 / hover 重同步整条传播只做一次（窗口侧幂等合并）。
            if (!detail::PropagationWindowTouched()) {
                detail::MarkPropagationWindowTouched();
                BumpLayoutEpoch();
                WindowAccess::RequestFrameOnly(*win, this);
                WindowAccess::RequestHoverResync(*win);
            }
            WindowAccess::ScheduleLayoutChanged(*win, *this);
            {
                const PropagatingGuard guard(propagating_);
                notifyLayoutInputChanged();
            }
            return;
        }

        // 整条链未挂载窗口：保持旧语义——回调同步触发（构建期子树无帧可依）。
        BumpLayoutEpoch();
        WidgetHandle<LayoutBase> self(*this);
        {
            auto cb = onLayoutChanged_;
            if (cb) cb();
        }
        if (!self) return;
        {
            auto cb = selfOnLayoutChanged_;
            if (cb) cb(*self);
        }
        if (!self) return;
        {
            const PropagatingGuard guard(propagating_);
            notifyLayoutInputChanged();
        }
        if (!self) return;
        // No layout pass will reset the flag on an offline subtree; clear it here so
        // the next edit dispatches its callback again.
        self->dirtyPropagated_ = false;
    }

    void LayoutBase::EnsureLayout() {
        if (rejectIfMovedFrom(__func__)) return;
        const bool geoChanged = (cacheX_ != x() || cacheY_ != y() ||
                                 cacheW_ != width() || cacheH_ != height());
        const bool childChanged = (lastChildCount_ != children().size());
        if (!dirty_ && !geoChanged && !childChanged) return;

        cacheX_ = x(); cacheY_ = y(); cacheW_ = width(); cacheH_ = height();
        lastChildCount_ = children().size();
        dirty_ = false;
        dirtyPropagated_ = false;

        noteHoverResync();

        // Snapshot direct-child geometry so the pass can tell whether it actually changed
        // anything (e.g. a text edit that leaves every rect identical needs no re-index).
        const std::vector<Widget*>& kidsBefore = children();
        prevChildGeom_.resize(kidsBefore.size());
        for (std::size_t i = 0; i < kidsBefore.size(); ++i) {
            const Widget* c = kidsBefore[i];
            prevChildGeom_[i] = ChildGeom{ c->x(), c->y(), c->width(), c->height() };
        }

        for (Widget* c : children()) LayoutAccess::RestorePref(*c);
        prefsRestored_ = true;
        prefsRestoredCount_ = children().size();
        prefsRestoredEpoch_ = LayoutEpochNow();

        linearSpanAxis_ = 0;
        childLeavesKnown_ = false;

        LayoutScope scope(laying_);
        DoLayout();
        prefsRestored_ = false;

        const std::vector<Widget*>& kidsAfter = children();
        bool geomChanged = (kidsAfter.size() != prevChildGeom_.size());
        if (!geomChanged) {
            for (std::size_t i = 0; i < kidsAfter.size(); ++i) {
                const Widget* c = kidsAfter[i];
                const ChildGeom& g = prevChildGeom_[i];
                if (c->x() != g.x || c->y() != g.y || c->width() != g.w || c->height() != g.h) {
                    geomChanged = true;
                    break;
                }
            }
        }
        if (geomChanged)
            BumpHitIndexEpoch();
    }

    float LayoutBase::contentAvailableW() const {
        return std::max(0.0f, width() - padding_.left - padding_.right - reservedRight());
    }

    float LayoutBase::contentAvailableH() const {
        return std::max(0.0f, height() - padding_.top - padding_.bottom - reservedBottom());
    }

    std::span<Widget*> LayoutBase::visibleChildrenBuf() const {
        visibleBuf_.clear();
        const std::vector<Widget*>& kids = children();
        visibleBuf_.reserve(kids.size());
        for (Widget* c : kids) {
            if (c && c->isVisible() && includesChildInLayout(c)) visibleBuf_.push_back(c);
        }
        return std::span<Widget*>(visibleBuf_.data(), visibleBuf_.size());
    }

    bool LayoutBase::childrenPrefsRestoredThisRound() const {
        return prefsRestored_ && prefsRestoredCount_ == children().size()
            && prefsRestoredEpoch_ == LayoutEpochNow();
    }

    std::vector<Widget*> LayoutBase::visibleChildren() const {
        // 兼容入口：公开派生类仍可用；库内布局算法一律走 visibleChildrenBuf()。
        const std::span<Widget*> view = visibleChildrenBuf();
        return std::vector<Widget*>(view.begin(), view.end());
    }

    float LayoutBase::stripHintWidth(float gap) const {
        const std::span<Widget*> kids = visibleChildrenBuf();
        float total = 0.0f;
        for (std::size_t i = 0; i < kids.size(); ++i) {
            if (i > 0) total += gap;
            const Margin& m = kids[i]->margin();
            total += effectiveWidth(kids[i]) + m.left + m.right;
        }
        const LayoutPadding& pad = padding();
        return total + pad.left + pad.right;
    }

    float LayoutBase::stripHintHeight() const {
        const std::span<Widget*> kids = visibleChildrenBuf();
        float tallest = 0.0f;
        for (Widget* c : kids) {
            const Margin& m = c->margin();
            tallest = std::max(tallest, effectiveHeight(c) + m.top + m.bottom);
        }
        const LayoutPadding& pad = padding();
        return tallest + pad.top + pad.bottom;
    }

    void LayoutBase::computeHintPair(float& outW, float& outH) const {
        // Iterate children() directly (no visibleChildrenBuf copy) and measure both axes
        // in one pass: hintWidth() and hintHeight() are requested back-to-back, and on a
        // huge list the win is one memory pass over the children instead of two.
        const std::vector<Widget*>& kids = children();
        std::size_t count = 0;
        float sumW = 0.0f, sumH = 0.0f;
        float maxW = 0.0f, maxH = 0.0f;
        for (Widget* c : kids) {
            if (!c || !c->isVisible() || !includesChildInLayout(c)) continue;
            const Margin& m = c->margin();
            const float cw = effectiveWidth(c) + m.left + m.right;
            const float ch = effectiveHeight(c) + m.top + m.bottom;
            sumW += cw;
            sumH += ch;
            if (cw > maxW) maxW = cw;
            if (ch > maxH) maxH = ch;
            ++count;
        }
        const float innerW = padding_.left + padding_.right;
        const float innerH = padding_.top + padding_.bottom;
        if (style_.direction == FlexDirection::Row) {
            outW = ((count > 0) ? sumW + style_.columnGap * static_cast<float>(count - 1) : 0.0f) + innerW;
            outH = maxH + innerH;
        } else {
            outW = maxW + innerW;
            outH = ((count > 0) ? sumH + style_.rowGap * static_cast<float>(count - 1) : 0.0f) + innerH;
        }
        const uint64_t ep = LayoutEpochNow();
        hintCacheEpoch_ = ep;
        hintCacheHEpoch_ = ep;
        hintCacheChildCount_ = kids.size();
        hintCacheW_ = outW;
        hintCacheH_ = outH;
    }

    float LayoutBase::hintWidth() const {
        if (rejectIfMovedFrom(__func__)) return 0.0f;
        // L1：记忆化短路——本布局轮（版本号 + 子项数）内已测过且输入未变则直接复用。
        // 深层嵌套下把"每层每次查询都向下递归"降为"每层每轮只测一次"，O(n²)→O(n)。
        const uint64_t ep = LayoutEpochNow();
        if (hintCacheEpoch_ == ep && hintCacheChildCount_ == children().size()
            && hintCacheW_ >= 0.0f) {
            return hintCacheW_;
        }
        float w = 0.0f, h = 0.0f;
        computeHintPair(w, h);
        return w;
    }

    float LayoutBase::hintHeight() const {
        if (rejectIfMovedFrom(__func__)) return 0.0f;
        // L1：记忆化短路（同 hintWidth）
        const uint64_t ep = LayoutEpochNow();
        if (hintCacheHEpoch_ == ep && hintCacheChildCount_ == children().size()
            && hintCacheH_ >= 0.0f) {
            return hintCacheH_;
        }
        float w = 0.0f, h = 0.0f;
        computeHintPair(w, h);
        return h;
    }

    bool LayoutBase::heightDependsOnWidth() const {
        if (rejectIfMovedFrom(__func__)) return false;
        // L1：记忆化短路（键与 hint 缓存相同：布局轮版本号 + 子项数）。
        // 该查询在 layoutLinear/measureWidthDependentHeights 里对每个子项调用一次，
        // 每次递归整棵子树——不缓存时深层嵌套为 O(n²)。
        const uint64_t ep = LayoutEpochNow();
        if (hintCacheHDWEpoch_ == ep && hintCacheChildCount_ == children().size()
            && hintCacheHDWValid_) {
            return hintCacheHDW_;
        }

        bool result = false;
        for (const Widget* c : children()) {
            if (!c || !c->isVisible() || !includesChildInLayout(c)) continue;
            if (c->heightDependsOnWidth()) { result = true; break; }
        }

        hintCacheHDWEpoch_ = ep;
        hintCacheChildCount_ = children().size();
        hintCacheHDW_ = result;
        hintCacheHDWValid_ = true;
        return result;
    }

    float LayoutBase::hintHeightFor(float availWidth) const {
        if (rejectIfMovedFrom(__func__)) { (void)availWidth; return 0.0f; }
        // L1：记忆化短路——键 = 布局轮版本号 + 子项数 + availWidth（结果随可用宽度变化）。
        const uint64_t ep = LayoutEpochNow();
        if (hintCacheForEpoch_ == ep && hintCacheChildCount_ == children().size()
            && hintCacheForAvailW_ == availWidth && hintCacheForH_ >= 0.0f) {
            return hintCacheForH_;
        }

        float result = 0.0f;

        if (style_.direction != FlexDirection::Column) {
            const std::span<Widget*> items = visibleChildrenBuf();
            if (items.empty() || availWidth <= 0.0f) {
                result = hintHeight();
            } else {
                const float inner = std::max(
                    availWidth - padding_.left - padding_.right - reservedRight(), 0.0f);

                float fixed = (items.size() > 1)
                    ? style_.columnGap * static_cast<float>(items.size() - 1) : 0.0f;
                int nWrap = 0;
                for (Widget* c : items) {
                    const Margin& m = c->margin();
                    if (c->heightDependsOnWidth() && c->prefWidth() <= 0.0f) {
                        ++nWrap;
                    } else {
                        fixed += effectiveWidth(c) + m.left + m.right;
                    }
                }
                if (nWrap == 0) {
                    result = hintHeight();
                } else {
                    measuredH_.clear();
                    const float each = std::max(inner - fixed, 0.0f) / static_cast<float>(nWrap);
                    for (Widget* c : items) {
                        if (!c->heightDependsOnWidth() || c->prefWidth() > 0.0f) continue;
                        const Margin& m = c->margin();
                        const float w = std::max(each - m.left - m.right, 0.0f);
                        measuredH_[c] = c->hintHeightFor(w);
                    }
                    result = hintHeight();
                }
            }
        } else {
            const float innerW = std::max(
                availWidth - padding_.left - padding_.right - reservedRight(), 0.0f);

            for (Widget* c : children()) {
                if (!c || !c->isVisible() || !includesChildInLayout(c)) continue;
                if (c->prefHeight() > 0.0f) continue;
                if (!c->heightDependsOnWidth()) continue;
                const Margin& m = c->margin();
                measuredH_[c] = c->hintHeightFor(std::max(innerW - m.left - m.right, 0.0f));
            }
            result = hintHeight();
        }

        hintCacheForEpoch_ = ep;
        hintCacheChildCount_ = children().size();
        hintCacheForAvailW_ = availWidth;
        hintCacheForH_ = result;
        return result;
    }

    void LayoutBase::measureWidthDependentHeights() {
        measuredH_.clear();

        const float availW = contentAvailableW();

        // L2：复用缓冲视图，免去本次收集的堆分配
        for (Widget* c : visibleChildrenBuf()) {
            if (!c) continue;

            if (c->prefHeight() > 0.0f) continue;

            if (!c->heightDependsOnWidth()) continue;

            const float marginX = c->margin().left + c->margin().right;
            measuredH_[c] = c->hintHeightFor(availW - marginX);
        }
    }

    void LayoutBase::mainAxisDistribution(float freeLen, size_t n, float& lead, float& gap) const {
        lead = 0.0f;
        gap = 0.0f;
        if (freeLen < 0.0f) freeLen = 0.0f;

        switch (style_.justifyContent) {
        case JustifyContent::Start:
            lead = 0.0f;
            break;
        case JustifyContent::End:
            lead = freeLen;
            break;
        case JustifyContent::Center:
            lead = freeLen * 0.5f;
            break;
        case JustifyContent::SpaceBetween:
            if (n > 1) gap = freeLen / static_cast<float>(n - 1);
            else       lead = freeLen * 0.5f;
            break;
        case JustifyContent::SpaceAround:
            if (n > 0) {
                gap = freeLen / static_cast<float>(n);
                lead = gap * 0.5f;
            }
            break;
        case JustifyContent::SpaceEvenly:
            if (n > 0) {
                const float unit = freeLen / static_cast<float>(n + 1);
                lead = unit;
                gap = unit;
            }
            break;
        }
    }

    void LayoutBase::alignCrossAxis(AlignItems align, float crossLen, float childCrossSize,
                                    float& pos, float& size) const {
        if (crossLen < 0.0f) crossLen = 0.0f;
        switch (align) {
        case AlignItems::Start:
        case AlignItems::Baseline:
            pos = 0.0f;
            size = childCrossSize;
            break;
        case AlignItems::End:
            pos = crossLen - childCrossSize;
            size = childCrossSize;
            break;
        case AlignItems::Center:
            pos = (crossLen - childCrossSize) * 0.5f;
            size = childCrossSize;
            break;
        case AlignItems::Stretch:
            pos = 0.0f;
            size = crossLen;
            break;
        }
    }

    bool LayoutBase::clipChildrenRect(float& x, float& y, float& w, float& h) const {
        if (rejectIfMovedFrom(__func__)) { x = y = w = h = 0.0f; return false; }
        x = contentLeft();
        y = contentTop();
        w = contentAvailableW();
        h = contentAvailableH();
        return true;
    }

    void LayoutBase::setScrollOffset(float sx, float sy) {
        scrollOffsetX_ = sx;
        scrollOffsetY_ = sy;
    }

    void LayoutBase::layoutLinear(bool vertical) {
        // L2：复用缓冲视图（整个函数期间内可见子项不再变化——写回路径被 laying_ 门过滤）
        const std::span<Widget*> items = visibleChildrenBuf();

        if (!childrenPrefsRestoredThisRound())
            for (Widget* c : items) LayoutAccess::RestorePref(*c);

        // Capture each child's effective size once (and, for vertical layouts, fold the
        // width-dependent height measurement into the same pass).
        effW_.resize(items.size());
        effH_.resize(items.size());
        if (vertical) {
            measuredH_.clear();
            const float fillW = contentAvailableW();
            for (size_t i = 0; i < items.size(); ++i) {
                Widget* c = items[i];
                if (c->prefHeight() <= 0.0f && c->heightDependsOnWidth()) {
                    const float marginX = c->margin().left + c->margin().right;
                    measuredH_[c] = c->hintHeightFor(fillW - marginX);
                }
                effW_[i] = effectiveWidth(c);
                effH_[i] = effectiveHeight(c);
            }
        } else {
            for (size_t i = 0; i < items.size(); ++i) {
                effW_[i] = effectiveWidth(items[i]);
                effH_[i] = effectiveHeight(items[i]);
            }
        }

        const float availW = contentAvailableW();
        const float availH = contentAvailableH();
        const float cx = contentLeft();
        const float cy = contentTop();

        const float crossLen = vertical ? availW : availH;
        const float mainGap  = vertical ? style_.rowGap : style_.columnGap;

        auto mainSize  = [&](size_t i) -> float {
            const Margin& m = items[i]->margin();
            return vertical ? (effH_[i] + m.top + m.bottom)
                            : (effW_[i] + m.left + m.right);
        };
        auto crossStartMargin = [&](Widget* c) -> float {
            return vertical ? c->margin().left : c->margin().top;
        };
        auto crossEndMargin = [&](Widget* c) -> float {
            return vertical ? c->margin().right : c->margin().bottom;
        };

        auto mainPolicy = [&](const Widget* c) -> SizePolicy {
            return vertical ? c->verticalPolicy() : c->horizontalPolicy();
        };
        auto isViewport = [&](const Widget* c) -> bool {
            if (c->flexGrow() > 0.0f) return false;
            if (mainPolicy(c) != SizePolicy::Expanding) return false;
            return (vertical ? c->prefHeight() : c->prefWidth()) <= 0.0f;
        };
        std::vector<size_t> expanders;
        float totalMain = 0.0f;
        float growTotal = 0.0f;
        for (size_t i = 0; i < items.size(); ++i) {
            Widget* c = items[i];
            growTotal += c->flexGrow();
            if (isViewport(c)) expanders.push_back(i);
            else               totalMain += mainSize(i);
        }
        if (!items.empty()) totalMain += mainGap * static_cast<float>(items.size() - 1);

        float freeLen = (vertical ? availH : availW) - totalMain;

        std::vector<float> growExtra(items.size(), 0.0f);
        float lead = 0.0f, extraGap = 0.0f;
        if (growTotal > 0.0f && freeLen > 0.0f) {
            std::vector<bool>  active(items.size(), false);
            std::vector<float> cap(items.size(), 0.0f);
            float activeGrow = 0.0f;
            for (size_t i = 0; i < items.size(); ++i) {
                if (items[i]->flexGrow() <= 0.0f) continue;
                const float cur = vertical ? items[i]->height() : items[i]->width();
                const float mx  = vertical ? items[i]->maxHeight() : items[i]->maxWidth();
                cap[i] = std::max(mx - cur, 0.0f);
                if (cap[i] > 0.0f) { active[i] = true; activeGrow += items[i]->flexGrow(); }
            }

            float remaining = freeLen;
            for (size_t round = 0; round <= items.size(); ++round) {
                if (remaining <= 0.0f || activeGrow <= 0.0f) break;

                const float denom = activeGrow;

                float requested = 0.0f;
                for (size_t i = 0; i < items.size(); ++i) {
                    if (!active[i]) continue;
                    const float share = remaining * (items[i]->flexGrow() / denom);
                    const float give  = std::min(share, cap[i]);
                    growExtra[i] += give;
                    cap[i]       -= give;
                    requested    += give;
                }

                for (size_t i = 0; i < items.size(); ++i) {
                    if (active[i] && cap[i] <= 0.0f) {
                        active[i] = false;
                        activeGrow -= items[i]->flexGrow();
                    }
                }

                if (requested <= 0.0f) break;
                remaining -= requested;
            }

            freeLen = remaining;
        }
        else if (freeLen < 0.0f && (growTotal > 0.0f || !vertical)) {
            // Vertical layouts only shrink flexGrow children here; skip the scan when
            // none exist.
            std::vector<size_t> victims;
            for (size_t i = 0; i < items.size(); ++i) {
                const bool elastic = items[i]->flexGrow() > 0.0f;
                const bool wraps = !vertical && items[i]->heightDependsOnWidth();

                if (!elastic && !wraps) continue;
                if ((vertical ? items[i]->prefHeight() : items[i]->prefWidth()) > 0.0f)
                    continue;
                victims.push_back(i);
            }
            if (!victims.empty()) {
                const size_t n = victims.size();
                std::vector<float> want(n, 0.0f), floorV(n, 0.0f);
                for (size_t k = 0; k < n; ++k) {
                    const size_t idx = victims[k];
                    want[k] = vertical ? effH_[idx] : effW_[idx];
                    const float mn = vertical ? items[idx]->minHeight() : items[idx]->minWidth();
                    floorV[k] = (mn > 0.0f) ? mn : 0.0f;
                }

                std::vector<bool> frozen(n, false);
                float deficit = freeLen;
                for (size_t round = 0; round <= n; ++round) {
                    float weight = 0.0f;
                    size_t live = 0;
                    for (size_t k = 0; k < n; ++k)
                        if (!frozen[k]) { weight += want[k]; ++live; }
                    if (live == 0) break;

                    const bool  byWeight = (weight > 0.0f);
                    const float denom = byWeight ? weight : static_cast<float>(live);
                    float absorbed = 0.0f;
                    bool  hitFloor = false;

                    for (size_t k = 0; k < n; ++k) {
                        if (frozen[k]) continue;
                        float& acc = growExtra[victims[k]];
                        const float give = deficit * ((byWeight ? want[k] : 1.0f) / denom);
                        if (want[k] + acc + give <= floorV[k]) {
                            const float total = floorV[k] - want[k];
                            absorbed += total - acc;
                            acc = total;
                            frozen[k] = true;
                            hitFloor = true;
                        } else {
                            acc += give;
                            absorbed += give;
                        }
                    }
                    deficit -= absorbed;
                    if (!hitFloor || deficit >= 0.0f) break;
                }
                freeLen = 0.0f;
            }
        }
        else {
            freeLen = std::max(freeLen, 0.0f);
        }

        if (!expanders.empty()) {
            const float share = freeLen / static_cast<float>(expanders.size());
            float left = freeLen;
            for (size_t k = 0; k < expanders.size(); ++k) {
                const size_t idx = expanders[k];
                const float give = (k + 1 == expanders.size()) ? left : share;

                float target = std::max(give, 0.0f);
                const float mn = vertical ? items[idx]->minHeight() : items[idx]->minWidth();
                const float mx = vertical ? items[idx]->maxHeight() : items[idx]->maxWidth();
                if (mn > 0.0f) target = std::max(target, mn);
                if (mx > 0.0f) target = std::min(target, mx);

                const float natural = vertical ? effH_[idx] : effW_[idx];
                growExtra[idx] = target - natural;
                left -= give;
            }
            if (left > 0.0f)
                mainAxisDistribution(left, items.size(), lead, extraGap);
        }
        else {
            mainAxisDistribution(freeLen, items.size(), lead, extraGap);
        }
        const float step = mainGap + extraGap;

        if (!vertical) {
            measuredH_.clear();
            bool anyMeasured = false;
            for (size_t i = 0; i < items.size(); ++i) {
                Widget* c = items[i];
                if (!c->heightDependsOnWidth() || c->prefWidth() > 0.0f) continue;
                const float w = effW_[i] + growExtra[i];
                if (w <= 0.0f) continue;
                measuredH_[c] = c->hintHeightFor(w);
                anyMeasured = true;
            }
            if (anyMeasured) {
                for (size_t i = 0; i < items.size(); ++i)
                    effH_[i] = effectiveHeight(items[i]);
            }
        }

        // Children are placed in layout (unscrolled) coordinates. ScrollView applies its
        // offset as a paint/hit translation, so scrolling never rewrites child geometry.
        const float startCursor = (vertical ? cy : cx) + lead;
        float cursor = startCursor;
        float maxCross = 0.0f;

        // Main-axis spans aligned with children(), for paint/hit range culling.
        const std::vector<Widget*>& allKids = children();
        linearSpans_.assign(allKids.size(), LinearSpan{});
        std::size_t kidSlot = 0;
        bool allKidsAreLeaves = true;
        for (size_t i = 0; i < items.size(); ++i) {
            Widget* c = items[i];
            const Margin& m = c->margin();

            // Record zero-length spans for invisible children that precede this one so
            // linearSpans_ stays aligned with children() and monotonic along the axis.
            while (kidSlot < allKids.size() && allKids[kidSlot] != c) {
                linearSpans_[kidSlot] = LinearSpan{ cursor, cursor };
                ++kidSlot;
            }
            const float spanStart = cursor;

            const float wantMain = vertical ? effH_[i] : effW_[i];
            const float wantCross = vertical ? effW_[i] : effH_[i];
            const float mainSpan = wantMain + (vertical ? (m.top + m.bottom)
                                                        : (m.left + m.right));
            const float mainGrow = growExtra[i];

            // Final size on both axes, written back once instead of the previous two
            // separate SetActual calls (main axis first, cross axis after Stretch).
            const float curW = c->width(), curH = c->height();
            float newW = curW, newH = curH;
            bool writeMain = false;
            if (mainGrow != 0.0f) {
                const float target = std::max(wantMain + mainGrow, 0.0f);
                if (vertical) newH = target; else newW = target;
                writeMain = true;
            }
            else if (wantMain > 0.0f) {
                if (vertical) newH = wantMain; else newW = wantMain;
                writeMain = true;
            }

            const float cStartM = crossStartMargin(c);
            const float cEndM   = crossEndMargin(c);
            const AlignItems align = effectiveAlign(c);
            float crossPos = 0.0f, crossSz = 0.0f;
            alignCrossAxis(align, crossLen, wantCross, crossPos, crossSz);

            if (align == AlignItems::Stretch) {
                const float wanted = std::max(crossLen - cStartM - cEndM, 0.0f);
                if (wanted != wantCross) {
                    // 交叉轴 Stretch 会覆盖用户显式设置的交叉轴尺寸（pref）：
                    // 只提示一次，避免每轮布局刷屏；不改变布局结果（仍按 wanted 拉伸）。
                    const float prefCross = vertical ? c->prefWidth() : c->prefHeight();
                    if (prefCross > 0.0f) {
                        static std::atomic<bool> warned{ false };
                        if (!warned.exchange(true, std::memory_order_relaxed)) {
                            // GCC/Clang 下 typeid().name() 是 mangled 名（如 N3Kit5LabelE），
                            // 提示里还原为可读类型名；demangle 失败时回退原始名。
                            char* demangled = nullptr;
#if defined(__GNUG__)
                            int st = 0;
                            demangled = abi::__cxa_demangle(
                                typeid(*c).name(), nullptr, nullptr, &st);
                            if (st != 0) {
                                std::free(demangled);
                                demangled = nullptr;
                            }
#endif
                            const char* typeName = demangled ? demangled : typeid(*c).name();
                            ZEKIT_LOGW("layout",
                                "%s explicit size overridden by parent cross-axis stretch: "
                                "want %g got %g (use SetAlignSelf(AlignItems::Start/Center/End) "
                                "to keep it) — printed once",
                                typeName, static_cast<double>(prefCross),
                                static_cast<double>(wanted));
                            if (demangled) std::free(demangled);
                        }
                    }
                    if (vertical) newW = wanted; else newH = wanted;
                }
            }

            if (newW != curW || newH != curH)
                LayoutAccess::SetActual(*c, newW, newH);

            // Read back the clamped result: applied main delta drives the cursor, and a
            // Stretch child's clamped cross size feeds the content extent.
            const float actualMain = vertical ? c->height() : c->width();
            const float applied = writeMain ? (actualMain - wantMain) : 0.0f;

            const float mainPos = cursor + (vertical ? m.top : m.left);
            const float px = vertical ? (cx + crossPos + cStartM) : mainPos;
            const float py = vertical ? mainPos : (cy + crossPos + cStartM);
            if (px != c->x() || py != c->y())
                LayoutAccess::SetActualPosition(*c, px, py);

            const float actualCross = (align == AlignItems::Stretch)
                ? (vertical ? c->width() : c->height())
                : crossSz;

            maxCross = std::max(maxCross, crossPos + cStartM + actualCross + cEndM);
            cursor += mainSpan + applied + step;

            if (kidSlot < linearSpans_.size()) {
                linearSpans_[kidSlot] = LinearSpan{ spanStart, cursor };
                if (!c->children().empty()) allKidsAreLeaves = false;
            }
            ++kidSlot;
        }
        while (kidSlot < linearSpans_.size()) {
            linearSpans_[kidSlot] = LinearSpan{ cursor, cursor };
            ++kidSlot;
        }

        linearSpanAxis_ = vertical ? 1 : 2;
        childrenAreLeaves_ = allKidsAreLeaves;
        childLeavesKnown_ = true;

        const float usedMain = items.empty() ? 0.0f : (cursor - step - startCursor);
        contentW_ = vertical ? maxCross : usedMain;
        contentH_ = vertical ? usedMain : maxCross;
    }

    void LayoutBase::visibleLinearRange(float lo, float hi, std::size_t& begin, std::size_t& end) const {
        const std::size_t n = linearSpans_.size();
        if (linearSpanAxis_ == 0 || n == 0 || n != children().size()) {
            begin = 0;
            end = children().size();
            return;
        }
        // First child whose span ends after lo.
        std::size_t b = 0, e = n;
        while (b < e) {
            const std::size_t mid = b + (e - b) / 2;
            if (linearSpans_[mid].end <= lo) b = mid + 1;
            else e = mid;
        }
        begin = b;
        // First child whose span starts at or after hi.
        b = begin; e = n;
        while (b < e) {
            const std::size_t mid = b + (e - b) / 2;
            if (linearSpans_[mid].start < hi) b = mid + 1;
            else e = mid;
        }
        end = b;
    }

    void LayoutBase::layoutFlow() {
        // L2：复用缓冲视图
        const std::span<Widget*> items = visibleChildrenBuf();

        if (!childrenPrefsRestoredThisRound())
            for (Widget* it : items) LayoutAccess::RestorePref(*it);

        measureWidthDependentHeights();

        const float availW = contentAvailableW();
        const float cx = contentLeft();
        const float cy = contentTop();
        const float colGap = style_.columnGap;
        const float rowGap = style_.rowGap;

        struct Row {
            std::vector<Widget*> items;
            float width = 0.0f;
            float height = 0.0f;
        };

        std::vector<Row> rows;
        Row cur;
        for (Widget* it : items) {
            const Margin& m = it->margin();
            const float iw = std::max(effectiveWidth(it) + m.left + m.right, 0.0f);
            const float gap = cur.items.empty() ? 0.0f : colGap;
            if (!cur.items.empty() && cur.width + gap + iw > availW) {
                rows.push_back(cur);
                cur = Row{};
            }
            cur.width += (cur.items.empty() ? 0.0f : colGap) + iw;
            cur.height = std::max(cur.height, effectiveHeight(it) + m.top + m.bottom);
            cur.items.push_back(it);
        }
        if (!cur.items.empty()) rows.push_back(cur);

        linearSpanAxis_ = 0;
        bool allKidsAreLeaves = true;
        for (Widget* it : items)
            if (!it->children().empty()) { allKidsAreLeaves = false; break; }
        childrenAreLeaves_ = allKidsAreLeaves;
        childLeavesKnown_ = true;

        float cursorY = cy;
        float maxRowW = 0.0f;
        float rowsH = 0.0f;
        for (const Row& row : rows) {
            maxRowW = std::max(maxRowW, row.width);
            float cursorX = cx;
            for (Widget* it : row.items) {
                const Margin& m = it->margin();
                const float iw = effectiveWidth(it);
                const float ih = effectiveHeight(it);
                const float iy = cursorY + m.top
                    + (row.height - ih - m.top - m.bottom) * 0.5f;
                if (iw != it->width())  LayoutAccess::SetActual(*it, iw, it->height());
                if (ih != it->height()) LayoutAccess::SetActual(*it, it->width(), ih);
                LayoutAccess::SetActualPosition(*it, cursorX + m.left, iy);
                cursorX += iw + m.left + m.right + colGap;
            }
            cursorY += row.height + rowGap;
        }

        if (!rows.empty()) rowsH = cursorY - cy - rowGap;

        contentW_ = std::max(maxRowW, availW);
        contentH_ = std::max(rowsH, 0.0f);
    }

}
