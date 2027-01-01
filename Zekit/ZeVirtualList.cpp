#include "pch.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <utility>

#include "include/ZeVirtualList.h"
#include "include/Zekit.h"

#include "ZeFrameCollector.h"
#include "ZePaintCache.h"

namespace Kit {

    namespace {
        constexpr float kFallbackRowHeight = 26.0f;

        long long NowMs() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }
    }

    VirtualList::VirtualList() {
        SetScrollDirection(ScrollDirection::Vertical);
        SetFocusable(true);
        ApplyTheme(Themes::Light());
    }

    float VirtualList::effectiveRowHeight() const {
        if (rowHeightExplicit_ && rowHeight_ > 0.0f) return rowHeight_;
        if (source_) {
            const float h = source_->RowHeight(0);
            if (std::isfinite(h) && h > 0.0f) return h;
        }
        return (rowHeight_ > 0.0f) ? rowHeight_ : kFallbackRowHeight;
    }

    double VirtualList::rowStride() const {
        return std::max(1.0, static_cast<double>(effectiveRowHeight())
            + static_cast<double>(rowGap_));
    }

    bool VirtualList::isVariableHeights() const {
        return source_ && !rowHeightExplicit_ && !source_->RowHeightIsFixed();
    }

    double VirtualList::rowHeightAt(std::size_t row) const {
        if (!isVariableHeights())
            return static_cast<double>(effectiveRowHeight());
        const float h = source_ ? source_->RowHeight(row) : kFallbackRowHeight;
        return (std::isfinite(h) && h > 0.0f) ? static_cast<double>(h) : 1.0;
    }

    void VirtualList::invalidateHeightIndex() {
        heightIndexValid_ = false;
        cachedBlock_ = kNoRow;
    }

    void VirtualList::rebuildHeightIndex() const {
        cachedBlock_ = kNoRow;
        const std::size_t n = rowCount();
        const std::size_t blocks = (n + kHeightBlock - 1) / kHeightBlock;
        blockSums_.assign(blocks, 0.0);
        blockPrefix_.assign(blocks + 1, 0.0);
        if (!source_) {
            heightIndexRows_ = 0;
            heightIndexValid_ = true;
            return;
        }
        for (std::size_t b = 0; b < blocks; ++b) {
            const std::size_t begin = b * kHeightBlock;
            const std::size_t end = std::min(n, begin + kHeightBlock);
            double sum = 0.0;
            for (std::size_t r = begin; r < end; ++r)
                sum += rowHeightAt(r) + static_cast<double>(rowGap_);
            blockSums_[b] = sum;
            blockPrefix_[b + 1] = blockPrefix_[b] + sum;
        }
        heightIndexRows_ = n;
        heightIndexValid_ = true;
    }

    void VirtualList::updateHeightIndexRange(std::size_t first, std::size_t end) const {
        if (!heightIndexValid_ || source_ == nullptr) return;
        const std::size_t n = rowCount();
        if (n != heightIndexRows_) {
            heightIndexValid_ = false;
            cachedBlock_ = kNoRow;
            return;
        }
        if (n == 0 || first >= end || first >= n) return;
        if (end > n) end = n;
        const std::size_t b0 = first / kHeightBlock;
        const std::size_t b1 = (end - 1) / kHeightBlock;
        for (std::size_t b = b0; b <= b1 && b < blockSums_.size(); ++b) {
            const std::size_t begin = b * kHeightBlock;
            const std::size_t bend = std::min(n, begin + kHeightBlock);
            double sum = 0.0;
            for (std::size_t r = begin; r < bend; ++r)
                sum += rowHeightAt(r) + static_cast<double>(rowGap_);
            blockSums_[b] = sum;
        }
        for (std::size_t b = b0; b < blockSums_.size(); ++b)
            blockPrefix_[b + 1] = blockPrefix_[b] + blockSums_[b];
        cachedBlock_ = kNoRow;
    }

    void VirtualList::ensureHeightIndex() const {
        if (!isVariableHeights()) return;
        if (heightIndexValid_ && heightIndexRows_ == rowCount()) return;
        rebuildHeightIndex();
    }

    void VirtualList::ensureBlockCache(std::size_t block) const {
        if (cachedBlock_ == block && cachedBlockPrefix_.size() == kHeightBlock + 1) return;
        const std::size_t n = rowCount();
        const std::size_t begin = block * kHeightBlock;
        const std::size_t end = std::min(n, begin + kHeightBlock);
        cachedBlockPrefix_.assign(kHeightBlock + 1, 0.0);
        double sum = 0.0;
        for (std::size_t r = begin; r < end; ++r) {
            sum += rowHeightAt(r) + static_cast<double>(rowGap_);
            cachedBlockPrefix_[r - begin + 1] = sum;
        }
        // Rows past the block end keep the total so binary search never sees a drop.
        for (std::size_t k = (end - begin) + 1; k <= kHeightBlock; ++k)
            cachedBlockPrefix_[k] = sum;
        cachedBlock_ = block;
    }

    double VirtualList::rowTopExact(std::size_t row) const {
        const std::size_t n = rowCount();
        if (!isVariableHeights()) {
            if (n == 0) return 0.0;
            return static_cast<double>(row) * rowStride();
        }
        ensureHeightIndex();
        if (n == 0) return 0.0;
        if (row >= n) {
            const double totalStride = blockPrefix_.empty() ? 0.0 : blockPrefix_.back();
            return std::max(0.0, totalStride - static_cast<double>(rowGap_));
        }
        const std::size_t block = row / kHeightBlock;
        ensureBlockCache(block);
        return blockPrefix_[block] + cachedBlockPrefix_[row - block * kHeightBlock];
    }

    double VirtualList::contentHeightExact() const {
        const std::size_t n = rowCount();
        if (n == 0) return 0.0;
        if (!isVariableHeights())
            return std::max(0.0, static_cast<double>(n) * rowStride()
                - static_cast<double>(rowGap_));
        ensureHeightIndex();
        const double totalStride = blockPrefix_.empty() ? 0.0 : blockPrefix_.back();
        return std::max(0.0, totalStride - static_cast<double>(rowGap_));
    }

    std::size_t VirtualList::rowAtContentY(double contentY) const {
        const std::size_t n = rowCount();
        if (n == 0) return kNoRow;
        if (!(contentY > 0.0)) return 0;
        if (!isVariableHeights()) {
            const double stride = rowStride();
            const double idx = std::floor(contentY / stride);
            if (idx >= static_cast<double>(n - 1)) return n - 1;
            return static_cast<std::size_t>(idx);
        }
        ensureHeightIndex();
        const std::size_t blocks = blockSums_.size();
        if (blocks == 0) return 0;
        if (contentY >= contentHeightExact()) return n - 1;

        std::size_t lo = 0, hi = blocks;
        while (lo < hi) {
            const std::size_t mid = lo + (hi - lo) / 2;
            if (blockPrefix_[mid + 1] <= contentY) lo = mid + 1;
            else hi = mid;
        }
        std::size_t block = (lo < blocks) ? lo : blocks - 1;
        ensureBlockCache(block);
        const std::size_t begin = block * kHeightBlock;
        const std::size_t end = std::min(n, begin + kHeightBlock);
        const double localY = contentY - blockPrefix_[block];
        std::size_t a = 0, b = end - begin;
        while (a < b) {
            const std::size_t mid = a + (b - a) / 2;
            if (cachedBlockPrefix_[mid + 1] <= localY) a = mid + 1;
            else b = mid;
        }
        if (a >= end - begin) return end - 1;
        return std::min(begin + a, n - 1);
    }

    void VirtualList::SetDataSource(std::shared_ptr<IVirtualDataSource> source) {
        if (rejectIfMovedFrom(__func__)) return;
        if (source_ == source) return;
        std::shared_ptr<IVirtualDataSource> old = std::move(source_);
        source_ = std::move(source);
        dirtyRanges_.clear();
        rebindAll_ = false;

        // New source: drop every binding (row numbers belong to the old source).
        for (Slot& s : slots_) {
            if (!s.widget) continue;
            if (s.row != kNoRow && old) old->UnbindRow(s.row, *s.widget);
            clearFocusInSlot(s.widget);
            s.widget->SetVisible(false);
            s.row = kNoRow;
            s.revision = 0;
        }
        pendingAnchorRow_ = kNoRow;
        pendingAnchorFrac_ = 0.0;
        invalidateHeightIndex();
        // Reset selection: row indices refer to the new data set.
        selectedRow_ = kNoRow;
        selectionAnchor_ = kNoRow;
        selectedRows_.clear();
        ++selectionRevision_;
        pressedRow_ = kNoRow;
        lastClickRow_ = kNoRow;
        capturedPressButton_ = MouseButton::None;
        capturedPressRow_ = kNoRow;
        pressBubbleSeen_ = false;

        Invalidate();
        RequestWindowRedraw();
        noteHoverResync();
    }

    void VirtualList::SetRowFactory(RowFactory factory) {
        if (rejectIfMovedFrom(__func__)) return;
        // Drop existing slots (call UnbindRow while the source is still known).
        for (Slot& s : slots_) {
            if (!s.widget) continue;
            if (s.row != kNoRow && source_) source_->UnbindRow(s.row, *s.widget);
            clearFocusInSlot(s.widget);
        }
        slots_.clear();
        ClearChildren();
        factory_ = std::move(factory);
        dirtyRanges_.clear();
        rebindAll_ = false;
        if (factory_) {
            // Keep at least one slot so Window still calls EnsureLayout() on an otherwise
            // (temporarily) empty list; DoLayout grows the pool to the real capacity.
            ensurePool(1);
        }
        Invalidate();
        RequestWindowRedraw();
        noteHoverResync();
    }

    void VirtualList::RefreshRows(std::size_t first, std::size_t count) {
        if (rejectIfMovedFrom(__func__)) return;
        const std::size_t n = rowCount();
        if (n == 0 || count == 0 || first >= n) return;
        if (count > n - first) count = n - first;
        const std::size_t end = first + count;

        // Merge the new interval into the sorted, disjoint dirty range list.
        std::pair<std::size_t, std::size_t> merged{ first, end };
        std::vector<std::pair<std::size_t, std::size_t>> next;
        next.reserve(dirtyRanges_.size() + 1);
        for (const auto& r : dirtyRanges_) {
            if (r.second < merged.first || merged.second < r.first) {
                next.push_back(r);
            } else {
                merged.first = std::min(merged.first, r.first);
                merged.second = std::max(merged.second, r.second);
            }
        }
        next.push_back(merged);
        std::sort(next.begin(), next.end());
        dirtyRanges_ = std::move(next);

        if (isVariableHeights())
            updateHeightIndexRange(first, end);

        dirty_ = true;
        RequestWindowRedraw();
        noteHoverResync();
    }

    void VirtualList::RefreshAll() {
        if (rejectIfMovedFrom(__func__)) return;
        rebindAll_ = true;
        dirtyRanges_.clear();
        invalidateHeightIndex();
        dirty_ = true;
        RequestWindowRedraw();
        noteHoverResync();
    }

    std::size_t VirtualList::rowCount() const {
        return source_ ? source_->RowCount() : 0;
    }

    void VirtualList::preserveVisibleAnchor() {
        const std::size_t n = rowCount();
        if (n == 0) {
            pendingAnchorRow_ = kNoRow;
            pendingAnchorFrac_ = 0.0;
            return;
        }
        const double eff = effectiveScrollYExact();
        std::size_t row = RowAt(eff);
        if (row == kNoRow) row = 0;
        const double top = rowTopExact(row);
        const double h = rowHeightAt(row);
        const double frac = (h > 0.0) ? (eff - top) / h : 0.0;
        pendingAnchorRow_ = row;
        pendingAnchorFrac_ = std::min(std::max(frac, 0.0), 1.0);
    }

    void VirtualList::SetRowHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        const bool explicitNow = (h > 0.0f);
        const float clamped = explicitNow ? h : kFallbackRowHeight;
        if (rowHeightExplicit_ == explicitNow && rowHeight_ == clamped) return;
        preserveVisibleAnchor();
        rowHeightExplicit_ = explicitNow;
        rowHeight_ = clamped;
        invalidateHeightIndex();
        Invalidate();
    }

    float VirtualList::rowHeight() const {
        if (rejectIfMovedFrom(__func__)) return kFallbackRowHeight;
        return effectiveRowHeight();
    }

    void VirtualList::SetRowSpacing(float gap) {
        if (rejectIfMovedFrom(__func__)) return;
        const float v = (std::isfinite(gap) && gap > 0.0f) ? gap : 0.0f;
        if (rowGap_ == v) return;
        preserveVisibleAnchor();
        rowGap_ = v;
        invalidateHeightIndex();
        Invalidate();
    }

    void VirtualList::SetOverscan(int rows) {
        if (rejectIfMovedFrom(__func__)) return;
        const int v = std::min(std::max(rows, 0), 1000);
        if (overscan_ == v) return;
        overscan_ = v;
        dirty_ = true;
        RequestWindowRedraw();
    }

    void VirtualList::SetWheelRows(int rows) {
        if (rejectIfMovedFrom(__func__)) return;
        wheelRows_ = std::min(std::max(rows, 1), 1000);
    }

    std::size_t VirtualList::RowAt(double contentY) const {
        return rowAtContentY(contentY);
    }

    double VirtualList::RowTop(std::size_t row) const {
        return rowTopExact(row);
    }

    void VirtualList::RowRect(std::size_t row, float& x, float& y, float& w, float& h) const {
        x = 0.0f;
        y = static_cast<float>(rowTopExact(row) - effectiveScrollYExact());
        w = contentAvailableW();
        h = static_cast<float>(rowHeightAt(row));
    }

    std::size_t VirtualList::FirstVisibleRow() const {
        const std::size_t n = rowCount();
        if (n == 0) return 0;
        if (contentAvailableH() <= 0.0f) return 0;
        const std::size_t row = rowAtContentY(effectiveScrollYExact());
        return (row == kNoRow) ? 0 : row;
    }

    std::size_t VirtualList::VisibleRowCount() const {
        const std::size_t n = rowCount();
        if (n == 0) return 0;
        const double viewH = static_cast<double>(contentAvailableH());
        if (viewH <= 0.0) return 0;
        const double top = effectiveScrollYExact();
        const double bottom = top + viewH;
        if (bottom <= 0.0) return 0;
        std::size_t first = rowAtContentY(top);
        if (first == kNoRow) return 0;
        const double totalH = contentHeightExact();
        std::size_t last = n - 1;
        if (bottom < totalH)
            last = rowAtContentY(std::nextafter(bottom, 0.0));
        if (last == kNoRow || last < first) last = first;
        if (last >= n) last = n - 1;
        return last - first + 1;
    }

    void VirtualList::ScrollToRow(std::size_t row, ScrollAlign align) {
        if (rejectIfMovedFrom(__func__)) return;
        const std::size_t n = rowCount();
        if (n == 0) return;
        if (row >= n) row = n - 1;

        const double h = rowHeightAt(row);
        const double viewH = static_cast<double>(contentAvailableH());
        const double top = rowTopExact(row);
        const double totalH = contentHeightExact();
        const double maxScroll = std::max(totalH - viewH, 0.0);

        double target = effectiveScrollYExact();
        switch (align) {
        case ScrollAlign::Start:
            target = top;
            break;
        case ScrollAlign::Center:
            target = top - (viewH - h) * 0.5;
            break;
        case ScrollAlign::End:
            target = top + h - viewH;
            break;
        case ScrollAlign::Nearest: {
            const double eff = effectiveScrollYExact();
            if (top < eff) target = top;
            else if (top + h > eff + viewH) target = top + h - viewH;
            else return;
            break;
        }
        }
        target = std::min(std::max(target, 0.0), maxScroll);
        if (target != effectiveScrollYExact() || target != scrollYExact())
            SetScrollYExact(target);
    }

    void VirtualList::EnsureRowVisible(std::size_t row) {
        ScrollToRow(row, ScrollAlign::Nearest);
    }

    // -------------------------------------------------------------------
    // Pool / binding
    // -------------------------------------------------------------------

    void VirtualList::ensurePool(std::size_t capacity) {
        if (!factory_) capacity = 0;

        while (slots_.size() > capacity) {
            Slot s = slots_.back();
            slots_.pop_back();
            if (s.widget) {
                if (s.row != kNoRow && source_) source_->UnbindRow(s.row, *s.widget);
                clearFocusInSlot(s.widget);
                DestroyWidget(*s.widget);
            }
        }

        while (slots_.size() < capacity) {
            const std::size_t slotIndex = slots_.size();
            Widget& host = factory_(*this, slotIndex);
            if (!host.hasParent() || host.parent() != this) {
                if (!warnedInvalidFactory_) {
                    warnedInvalidFactory_ = true;
                    ZEKIT_LOGW("layout",
                        "VirtualList row factory must add the returned widget to the list "
                        "(e.g. return list.AddChild(RowWidget())); slot creation skipped — printed once");
                }
                break;
            }
            Slot s;
            s.widget = &host;
            s.row = kNoRow;
            s.revision = 0;
            slots_.push_back(s);
            host.SetVisible(false);
        }
    }

    bool VirtualList::rowInDirtyRange(std::size_t row) const {
        for (const auto& r : dirtyRanges_) {
            if (row >= r.first && row < r.second) return true;
        }
        return false;
    }

    bool VirtualList::rowNeedsRebind(std::size_t row) const {
        return rebindAll_ || rowInDirtyRange(row);
    }

    void VirtualList::invalidateRowSubtree(Widget& host) {
        std::vector<Widget*> stack;
        stack.push_back(&host);
        while (!stack.empty()) {
            Widget* w = stack.back();
            stack.pop_back();
            if (!w) continue;
            PaintCacheAccess::MarkDirty(*w);
            w->invalidateHintCache();
            for (Widget* c : w->children()) {
                if (c) stack.push_back(c);
            }
        }
    }

    void VirtualList::clearFocusInSlot(Widget* host) {
        if (!host) return;
        Window* win = window();
        if (!win) return;
        Widget* focused = win->focusedWidget();
        if (!focused) return;
        for (Widget* p = focused; p; p = p->parent()) {
            if (p == host) {
                // Commit-on-scroll-out policy: losing focus fires OnFocusOut, where editors commit.
                win->setFocusedWidget(nullptr);
                return;
            }
        }
    }

    void VirtualList::clearFocusOutsideVisible(std::size_t firstVisible, std::size_t lastVisible) {
        Window* win = window();
        if (!win) return;
        Widget* focused = win->focusedWidget();
        if (!focused) return;
        for (const Slot& s : slots_) {
            if (!s.widget || s.row == kNoRow) continue;
            if (s.row >= firstVisible && s.row < lastVisible) continue;
            for (Widget* p = focused; p; p = p->parent()) {
                if (p == s.widget) {
                    win->setFocusedWidget(nullptr);
                    return;
                }
            }
        }
    }

    void VirtualList::bindSlot(std::size_t slotIndex, std::size_t row) {
        if (!source_ || slotIndex >= slots_.size()) return;
        Slot& s = slots_[slotIndex];
        Widget* host = s.widget;
        if (!host) return;

        const bool rowChanged = (s.row != row);
        if (s.row != kNoRow) source_->UnbindRow(s.row, *host);
        if (rowChanged) clearFocusInSlot(host);

        const std::size_t kidsBefore = host->children().size();
        source_->BindRow(row, *host);
        if (host->children().size() != kidsBefore && !warnedBindStructure_) {
            warnedBindStructure_ = true;
            ZEKIT_LOGW("layout",
                "VirtualList BindRow must not change the row's child structure "
                "(build it once in the row factory); change properties only — printed once");
        }

        s.row = row;
        s.revision = source_->RowRevision(row);
        host->SetVisible(true);
        invalidateRowSubtree(*host);
    }

    void VirtualList::hideSlot(std::size_t slotIndex) {
        if (slotIndex >= slots_.size()) return;
        Slot& s = slots_[slotIndex];
        if (!s.widget) return;
        if (s.row != kNoRow) {
            if (source_) source_->UnbindRow(s.row, *s.widget);
            clearFocusInSlot(s.widget);
        }
        s.row = kNoRow;
        s.revision = 0;
        s.widget->SetVisible(false);
    }

    void VirtualList::syncBindings(std::size_t first, std::size_t last) {
        const std::size_t cap = slots_.size();
        if (cap == 0) {
            dirtyRanges_.clear();
            rebindAll_ = false;
            return;
        }
        const std::size_t n = rowCount();
        if (first > n) first = n;
        if (last > n) last = n;
        if (last < first) last = first;

        std::vector<bool> keep(cap, false);
        for (std::size_t i = 0; i < cap; ++i) {
            Slot& s = slots_[i];
            if (s.row == kNoRow || s.row < first || s.row >= last) continue;
            if (rowNeedsRebind(s.row)) continue;
            if (source_ && source_->RowRevision(s.row) != s.revision) continue;
            keep[i] = true;
        }

        std::vector<std::size_t> missing;
        missing.reserve(last - first);
        for (std::size_t r = first; r < last; ++r) {
            bool found = false;
            for (std::size_t i = 0; i < cap; ++i) {
                if (keep[i] && slots_[i].row == r) { found = true; break; }
            }
            if (!found) missing.push_back(r);
        }

        std::vector<std::size_t> freeSlots;
        freeSlots.reserve(cap);
        for (std::size_t i = cap; i > 0; --i) {
            if (!keep[i - 1]) freeSlots.push_back(i - 1);
        }

        std::size_t freeIdx = 0;
        for (std::size_t r : missing) {
            if (freeIdx >= freeSlots.size()) break;
            bindSlot(freeSlots[freeIdx++], r);
        }
        for (; freeIdx < freeSlots.size(); ++freeIdx)
            hideSlot(freeSlots[freeIdx]);

        dirtyRanges_.clear();
        rebindAll_ = false;
    }

    // -------------------------------------------------------------------
    // Layout
    // -------------------------------------------------------------------

    void VirtualList::DoLayout() {
        if (rejectIfMovedFrom(__func__)) return;

        const bool variable = isVariableHeights();
        const double rh = std::max(1.0, static_cast<double>(effectiveRowHeight()));
        const double stride = std::max(1.0, rh + static_cast<double>(rowGap_));
        rowHeightNow_ = static_cast<float>(rh);
        rowStride_ = stride;

        const std::size_t n = rowCount();
        const double availW = std::max(0.0, static_cast<double>(contentAvailableW()));
        const double viewH = std::max(0.0, static_cast<double>(contentAvailableH()));
        const double contentH = variable
            ? contentHeightExact()
            : ((n > 0) ? static_cast<double>(n) * stride - static_cast<double>(rowGap_) : 0.0);

        contentW_ = static_cast<float>(availW);
        contentH_ = static_cast<float>(std::max(contentH, 0.0));
        applyScrollBounds(0.0, std::max(contentH - viewH, 0.0));

        if (pendingAnchorRow_ != kNoRow) {
            const double target = rowTopExact(pendingAnchorRow_)
                + pendingAnchorFrac_ * rowHeightAt(pendingAnchorRow_);
            pendingAnchorRow_ = kNoRow;
            pendingAnchorFrac_ = 0.0;
            SetScrollYExact(target);
        }

        const double eff = effectiveScrollYExact();

        std::size_t firstVis = 0, lastVis = 0;
        if (n > 0 && viewH > 0.0) {
            firstVis = rowAtContentY(eff);
            if (firstVis == kNoRow) firstVis = 0;
            if (firstVis >= n) firstVis = n - 1;
            const double bottom = eff + viewH;
            if (bottom >= contentH) {
                lastVis = n;
            } else {
                const std::size_t lastRow =
                    rowAtContentY(std::nextafter(bottom, 0.0));
                lastVis = (lastRow == kNoRow) ? firstVis + 1 : lastRow + 1;
                if (lastVis > n) lastVis = n;
            }
            if (lastVis <= firstVis) lastVis = std::min(n, firstVis + 1);
        }
        firstVisible_ = firstVis;
        visibleCount_ = (lastVis > firstVis) ? (lastVis - firstVis) : 0;

        baseRow_ = firstVis;

        const std::size_t visibleRows = lastVis - firstVis;
        const std::size_t os = static_cast<std::size_t>(std::max(overscan_, 0));
        std::size_t capacity = (viewH > 0.0) ? (visibleRows + 2 * os) : 0;
        if (factory_ && capacity < 1) capacity = 1;
        ensurePool(capacity);

        std::size_t first = 0, last = 0;
        if (n > 0 && viewH > 0.0) {
            first = (firstVis > os) ? (firstVis - os) : 0;
            last = lastVis + os;
            if (last > n) last = n;
            if (last < first) last = first;
        }
        syncBindings(first, last);

        const float cLeft = contentLeft();
        const float cTop = contentTop();
        const float availWF = static_cast<float>(availW);
        const double baseTop = rowTopExact(baseRow_);
        for (Slot& s : slots_) {
            if (!s.widget || s.row == kNoRow) continue;
            double localOffset = 0.0;
            double slotH = rh;
            if (variable) {
                localOffset = rowTopExact(s.row) - baseTop;
                slotH = rowHeightAt(s.row);
            } else {
                const double deltaRows = static_cast<double>(
                    static_cast<long long>(s.row) - static_cast<long long>(baseRow_));
                localOffset = deltaRows * stride;
            }
            const float y = cTop + static_cast<float>(localOffset);
            LayoutAccess::SetActual(*s.widget, availWF, static_cast<float>(slotH));
            LayoutAccess::SetActualPosition(*s.widget, cLeft, y);
        }

        translateY_ = static_cast<float>(eff - baseTop);

        clearFocusOutsideVisible(firstVis, lastVis);
        pruneSelection();
    }

    // -------------------------------------------------------------------
    // Paint
    // -------------------------------------------------------------------

    void VirtualList::Paint(FrameCollector& fc) const {
        if (rejectIfMovedFrom(__func__)) return;
        if (background_.a > 0.0f)
            fc.AddRect(x(), y(), width(), height(), background_);

        if (selectionColor_.a > 0.0f && !selectedRows_.empty() && visibleCount_ > 0) {
            const float clipX = contentLeft();
            const float clipY = contentTop();
            const float clipW = contentAvailableW();
            const float clipH = contentAvailableH();
            const bool variable = isVariableHeights();
            const double stride = (rowStride_ > 0.0) ? rowStride_ : rowStride();
            const float rh = (rowHeightNow_ > 0.0f) ? rowHeightNow_ : effectiveRowHeight();
            const double baseTop = rowTopExact(baseRow_);
            if (clipW > 0.0f && clipH > 0.0f) {
                for (std::size_t r = firstVisible_; r < firstVisible_ + visibleCount_; ++r) {
                    if (!IsRowSelected(r)) continue;
                    double localOffset = 0.0;
                    double rowH = rh;
                    if (variable) {
                        localOffset = rowTopExact(r) - baseTop;
                        rowH = rowHeightAt(r);
                    } else {
                        const double deltaRows = static_cast<double>(
                            static_cast<long long>(r) - static_cast<long long>(baseRow_));
                        localOffset = deltaRows * stride;
                    }
                    const float rowY = clipY + static_cast<float>(localOffset) - translateY_;
                    const float y0 = std::max(rowY, clipY);
                    const float y1 = std::min(rowY + static_cast<float>(rowH), clipY + clipH);
                    if (y1 > y0)
                        fc.AddRect(clipX, y0, clipW, y1 - y0, selectionColor_);
                }
            }
        }

        ScrollView::Paint(fc);
    }

    // -------------------------------------------------------------------
    // Selection
    // -------------------------------------------------------------------

    void VirtualList::SetMultiSelect(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (multiSelect_ == on) return;
        multiSelect_ = on;
        if (!on) {
            if (selectedRow_ != kNoRow) {
                selectedRows_.clear();
                selectedRows_.push_back(selectedRow_);
            } else {
                selectedRows_.clear();
            }
            selectionRevision_++;
            InvalidatePaint();
            RequestWindowRedraw();
        }
    }

    bool VirtualList::IsRowSelected(std::size_t row) const {
        return std::binary_search(selectedRows_.begin(), selectedRows_.end(), row);
    }

    void VirtualList::SetSelectedRow(std::size_t row) {
        if (rejectIfMovedFrom(__func__)) return;
        if (row != kNoRow && row >= rowCount()) row = kNoRow;
        if (selectedRow_ == row && selectedRows_.size() == (row == kNoRow ? 0u : 1u)
            && (row == kNoRow || selectedRows_[0] == row)) return;
        selectedRow_ = row;
        selectedRows_.clear();
        if (row != kNoRow) selectedRows_.push_back(row);
        selectionAnchor_ = row;
        ++selectionRevision_;
        InvalidatePaint();
        RequestWindowRedraw();
    }

    void VirtualList::ClearSelection() {
        if (rejectIfMovedFrom(__func__)) return;
        if (selectedRow_ == kNoRow && selectedRows_.empty()) return;
        selectedRow_ = kNoRow;
        selectionAnchor_ = kNoRow;
        selectedRows_.clear();
        ++selectionRevision_;
        InvalidatePaint();
        RequestWindowRedraw();
    }

    void VirtualList::SetSelectedRows(std::vector<std::size_t> rows) {
        if (rejectIfMovedFrom(__func__)) return;
        const std::size_t n = rowCount();
        std::vector<std::size_t> cleaned;
        cleaned.reserve(rows.size());
        for (std::size_t r : rows)
            if (r < n) cleaned.push_back(r);
        std::sort(cleaned.begin(), cleaned.end());
        cleaned.erase(std::unique(cleaned.begin(), cleaned.end()), cleaned.end());
        if (!multiSelect_ && cleaned.size() > 1) cleaned.resize(1);

        std::size_t nextSelected = selectedRow_;
        if (nextSelected == kNoRow || !std::binary_search(cleaned.begin(), cleaned.end(), nextSelected))
            nextSelected = cleaned.empty() ? kNoRow : cleaned.front();
        if (cleaned == selectedRows_ && nextSelected == selectedRow_) return;

        selectedRows_ = std::move(cleaned);
        selectedRow_ = nextSelected;
        selectionAnchor_ = nextSelected;
        ++selectionRevision_;
        InvalidatePaint();
        RequestWindowRedraw();
    }

    void VirtualList::pruneSelection() {
        const std::size_t n = rowCount();
        bool changed = false;
        if (selectedRow_ != kNoRow && selectedRow_ >= n) {
            selectedRow_ = kNoRow;
            changed = true;
        }
        if (selectionAnchor_ != kNoRow && selectionAnchor_ >= n) {
            selectionAnchor_ = kNoRow;
            changed = true;
        }
        auto it = std::remove_if(selectedRows_.begin(), selectedRows_.end(),
            [n](std::size_t r) { return r >= n; });
        if (it != selectedRows_.end()) {
            selectedRows_.erase(it, selectedRows_.end());
            changed = true;
        }
        if (selectedRow_ == kNoRow && !selectedRows_.empty()) {
            selectedRow_ = selectedRows_.front();
            changed = true;
        }
        if (changed) {
            ++selectionRevision_;
            InvalidatePaint();
            RequestWindowRedraw();
        }
    }

    void VirtualList::selectSingle(std::size_t row, bool notify) {
        if (row != kNoRow && row >= rowCount()) row = kNoRow;
        if (selectedRow_ == row && selectedRows_.size() == (row == kNoRow ? 0u : 1u)
            && (row == kNoRow || selectedRows_[0] == row)) {
            return;
        }
        selectedRow_ = row;
        selectedRows_.clear();
        if (row != kNoRow) selectedRows_.push_back(row);
        selectionAnchor_ = row;
        ++selectionRevision_;
        InvalidatePaint();
        RequestWindowRedraw();
        if (notify) notifySelection();
    }

    void VirtualList::applyUserSelection(std::size_t row, KeyboardModifiers mods) {
        const std::size_t n = rowCount();
        if (row >= n) return;

        if (!multiSelect_) {
            selectSingle(row, true);
            selectionAnchor_ = row;
            return;
        }

        if (hasModifier(mods, KeyboardModifiers::Control)) {
            auto it = std::lower_bound(selectedRows_.begin(), selectedRows_.end(), row);
            if (it != selectedRows_.end() && *it == row) {
                selectedRows_.erase(it);
                if (selectedRow_ == row)
                    selectedRow_ = selectedRows_.empty() ? kNoRow : selectedRows_.front();
            } else {
                selectedRows_.insert(it, row);
                selectedRow_ = row;
            }
            selectionAnchor_ = row;
            ++selectionRevision_;
            InvalidatePaint();
            RequestWindowRedraw();
            notifySelection();
            return;
        }

        if (hasModifier(mods, KeyboardModifiers::Shift) && selectionAnchor_ != kNoRow) {
            const std::size_t a = std::min(selectionAnchor_, row);
            const std::size_t b = std::max(selectionAnchor_, row);
            selectedRows_.clear();
            selectedRows_.reserve(b - a + 1);
            for (std::size_t r = a; r <= b; ++r) selectedRows_.push_back(r);
            selectedRow_ = row;
            ++selectionRevision_;
            InvalidatePaint();
            RequestWindowRedraw();
            notifySelection();
            return;
        }

        selectSingle(row, true);
        selectionAnchor_ = row;
    }

    void VirtualList::notifySelection() {
        WidgetHandle<VirtualList> self(*this);
        {
            auto cb = onSel_;
            if (cb) cb(*this, selectedRow_);
        }
        if (!self) return;
        {
            auto cb = onSelSelf_;
            if (cb) cb(*self);
        }
    }

    void VirtualList::notifyActivated(std::size_t row) {
        if (row == kNoRow) return;
        WidgetHandle<VirtualList> self(*this);
        {
            auto cb = onAct_;
            if (cb) cb(*this, row);
        }
        if (!self) return;
        {
            auto cb = onActSelf_;
            if (cb) cb(*self);
        }
    }

    void VirtualList::notifyClicked(std::size_t row, const RowClickInfo& info) {
        if (row == kNoRow) return;
        WidgetHandle<VirtualList> self(*this);
        {
            auto cb = onClicked_;
            if (cb) cb(*this, row);
        }
        if (!self) return;
        {
            auto cb = onClickedInfo_;
            if (cb) cb(*self, info);
        }
    }

    // -------------------------------------------------------------------
    // Input
    // -------------------------------------------------------------------

    bool VirtualList::rowAtClientPoint(float clientX, float clientY, std::size_t& row,
                                       float& viewportX, float& viewportY) const {
        const std::size_t n = rowCount();
        if (n == 0) return false;
        float sx = 0.0f, sy = 0.0f;
        contentShift(sx, sy);
        const float localX = clientX + sx;
        const float localY = clientY + sy;
        const float x0 = contentLeft();
        const float y0 = contentTop();
        const float cw = contentAvailableW();
        const float ch = contentAvailableH();
        if (cw <= 0.0f || ch <= 0.0f) return false;
        if (localX < x0 || localX >= x0 + cw) return false;
        if (localY < y0 || localY >= y0 + ch) return false;

        viewportX = localX - x0;
        viewportY = localY - y0;
        const double contentY = effectiveScrollYExact() + static_cast<double>(viewportY);
        const double totalH = contentHeightExact();
        if (!(contentY >= 0.0) || contentY >= totalH) return false;

        const std::size_t r = rowAtContentY(contentY);
        if (r == kNoRow || r >= n) return false;
        row = r;
        return true;
    }

    void VirtualList::finishRowClick(std::size_t row, float x, float y, float vx, float vy,
                                     bool onChild, KeyboardModifiers mods) {
        applyUserSelection(row, mods);
        RowClickInfo info;
        info.row = row;
        info.x = vx;
        info.y = vy;
        info.onChild = onChild;
        notifyClicked(row, info);

        const long long now = NowMs();
        const bool dbl = lastClickRow_ == row
            && (now - lastClickMs_) <= 400
            && std::fabs(x - lastClickX_) <= 4.0f
            && std::fabs(y - lastClickY_) <= 4.0f;
        if (dbl) {
            lastClickRow_ = kNoRow;
            notifyActivated(row);
        } else {
            lastClickMs_ = now;
            lastClickRow_ = row;
            lastClickX_ = x;
            lastClickY_ = y;
        }
    }

    bool VirtualList::OnMousePressCapture(MouseEvent& e) {
        capturedPressButton_ = MouseButton::None;
        capturedPressRow_ = kNoRow;
        if (!isEnabled()) return false;
        if (e.button != MouseButton::Left && e.button != MouseButton::Right) return false;

        std::size_t row = kNoRow;
        float vx = 0.0f, vy = 0.0f;
        if (!rowAtClientPoint(e.x, e.y, row, vx, vy)) return false;

        // Record before the hit child gets a chance to consume the press; release uses geometry
        // again so row clicks/selection still work when a row contains a Button/Checkbox.
        capturedPressButton_ = e.button;
        capturedPressRow_ = row;
        capturedPressVX_ = vx;
        capturedPressVY_ = vy;
        pressBubbleSeen_ = false;
        if (e.button == MouseButton::Left) pressedRow_ = row;
        return false;
    }

    bool VirtualList::OnMouseReleaseCapture(MouseEvent& e) {
        if (!isEnabled()) {
            pressedRow_ = kNoRow;
            lastClickRow_ = kNoRow;
            capturedPressButton_ = MouseButton::None;
            capturedPressRow_ = kNoRow;
            return false;
        }
        if (e.button != MouseButton::Left || pressedRow_ == kNoRow) return false;

        const std::size_t was = pressedRow_;
        pressedRow_ = kNoRow;

        std::size_t row = kNoRow;
        float vx = 0.0f, vy = 0.0f;
        if (!rowAtClientPoint(e.x, e.y, row, vx, vy) || row != was) {
            lastClickRow_ = kNoRow;
            capturedPressButton_ = MouseButton::None;
            capturedPressRow_ = kNoRow;
            return false;
        }

        finishRowClick(was, e.x, e.y, vx, vy, !pressBubbleSeen_, e.modifiers);
        capturedPressButton_ = MouseButton::None;
        capturedPressRow_ = kNoRow;
        return false;
    }

    bool VirtualList::OnMousePress(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (ScrollView::OnMousePress(e)) return true;

        if (e.button == MouseButton::Left) {
            // Reaching the bubble phase means no row child consumed the press.
            pressBubbleSeen_ = true;
            if (capturedPressButton_ == MouseButton::Left && pressedRow_ != kNoRow) {
                e.accept();
                return true;
            }
            return false;
        }
        if (e.button == MouseButton::Right) {
            if (capturedPressButton_ == MouseButton::Right && capturedPressRow_ != kNoRow) {
                if (onContext_) {
                    RowContextMenuInfo info;
                    info.row = capturedPressRow_;
                    info.x = capturedPressVX_;
                    info.y = capturedPressVY_;
                    onContext_(*this, info);
                }
                e.accept();
                return true;
            }
            return false;
        }
        return false;
    }

    bool VirtualList::OnMouseRelease(MouseEvent& e) {
        if (!isEnabled()) {
            pressedRow_ = kNoRow;
            lastClickRow_ = kNoRow;
            return ScrollView::OnMouseRelease(e);
        }
        // Normally the capture pass already finished the click (so row clicks also work when
        // a child consumed the release); this is the fallback when capture did not run.
        if (pressedRow_ == kNoRow)
            return ScrollView::OnMouseRelease(e);

        if (e.button != MouseButton::Left) {
            pressedRow_ = kNoRow;
            return false;
        }

        const std::size_t was = pressedRow_;
        pressedRow_ = kNoRow;
        finishRowClick(was, e.x, e.y, capturedPressVX_, capturedPressVY_,
                       !pressBubbleSeen_, e.modifiers);
        e.accept();
        return true;
    }

    bool VirtualList::OnMouseWheel(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (e.wheelDelta == 0) return false;

        const double notches = static_cast<double>(e.wheelDelta) / 120.0;
        const std::size_t n = rowCount();
        if (n == 0) return false;

        // One notch moves whole rows and lands on a row boundary, so the viewport never stops
        // with rows cut in half (unlike ScrollView's fixed 40 px step).
        double target = 0.0;
        if (isVariableHeights()) {
            const std::size_t curRow = rowAtContentY(effectiveScrollYExact());
            long long tr = static_cast<long long>(curRow == kNoRow ? 0 : curRow)
                - static_cast<long long>(std::llround(notches * static_cast<double>(wheelRows_)));
            if (tr < 0) tr = 0;
            if (tr >= static_cast<long long>(n)) tr = static_cast<long long>(n - 1);
            target = rowTopExact(static_cast<std::size_t>(tr));
        } else {
            const double stride = rowStride();
            if (!(stride > 0.0)) return false;
            const double curRow = effectiveScrollYExact() / stride;
            const double targetRow = std::round(curRow - notches * static_cast<double>(wheelRows_));
            target = targetRow * stride;
        }
        const double maxY = maxScrollYExact();
        target = std::min(std::max(target, 0.0), maxY);
        if (target == effectiveScrollYExact()) return false;

        SetScrollYExact(target);
        e.accept();
        return true;
    }

    bool VirtualList::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        const std::size_t n = rowCount();
        if (n == 0) return false;

        const double stride = rowStride();
        const double viewH = static_cast<double>(contentAvailableH());
        const std::size_t page = isVariableHeights()
            ? std::max<std::size_t>(1, (VisibleRowCount() > 1) ? VisibleRowCount() - 1 : 1)
            : static_cast<std::size_t>(std::max(1.0, std::floor(viewH / stride) - 1.0));

        auto moveTo = [&](long long target, KeyboardModifiers mods) {
            if (target < 0) target = 0;
            if (target >= static_cast<long long>(n)) target = static_cast<long long>(n - 1);
            const std::size_t r = static_cast<std::size_t>(target);
            applyUserSelection(r, mods);
            EnsureRowVisible(r);
        };

        const long long cur = (selectedRow_ != kNoRow)
            ? static_cast<long long>(selectedRow_) : -1;

        switch (e.key) {
        case Key::UpArrow:
            moveTo(cur < 0 ? static_cast<long long>(n - 1) : cur - 1, e.modifiers);
            e.accept();
            return true;
        case Key::DownArrow:
            moveTo(cur < 0 ? 0 : cur + 1, e.modifiers);
            e.accept();
            return true;
        case Key::Home:
            moveTo(0, e.modifiers);
            e.accept();
            return true;
        case Key::End:
            moveTo(static_cast<long long>(n - 1), e.modifiers);
            e.accept();
            return true;
        case Key::PageUp:
            moveTo(cur < 0 ? 0 : cur - static_cast<long long>(page), e.modifiers);
            e.accept();
            return true;
        case Key::PageDown:
            moveTo(cur < 0 ? 0 : cur + static_cast<long long>(page), e.modifiers);
            e.accept();
            return true;
        case Key::Enter:
            if (selectedRow_ != kNoRow) {
                notifyActivated(selectedRow_);
                e.accept();
                return true;
            }
            return false;
        default:
            return false;
        }
    }

    // -------------------------------------------------------------------
    // Scroll hook
    // -------------------------------------------------------------------

    void VirtualList::onScrollOffsetChanged(double x, double y) {
        (void)x; (void)y;
        if (!performingLayout()) {
            // Cheap dirty mark: EnsureLayout runs on the next frame, which updates the chunk
            // origin / bindings before paint. Avoids bumping the global layout epoch per pixel.
            dirty_ = true;
            RequestWindowRedraw();
        }
    }

    // -------------------------------------------------------------------
    // Appearance
    // -------------------------------------------------------------------

    void VirtualList::SetBackground(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        background_ = c;
        markStyled();
        RequestWindowRedraw();
    }

    void VirtualList::SetSelectionColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        selectionColor_ = c;
        markStyled();
        RequestWindowRedraw();
    }

    void VirtualList::ApplyTheme(const Theme& t) {
        background_ = t.list.background;
        selectionColor_ = t.list.itemSelectedColor;
        if (!rowHeightExplicit_)
            rowHeight_ = (t.list.itemHeight > 0.0f) ? t.list.itemHeight : kFallbackRowHeight;
        RequestWindowRedraw();
    }

} // namespace Kit
