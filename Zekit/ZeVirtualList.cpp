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

        // Pool content coordinates are laid out relative to a chunk origin that changes rarely.
        // Keeping the local pixel range below ~64K px leaves float geometry well inside exact
        // pixel precision (ULP <= 0.008 px) even at 10^7 rows.
        constexpr double kMaxChunkPixels = 65536.0;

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
        // Reset selection: row indices refer to the new data set.
        selectedRow_ = kNoRow;
        selectionAnchor_ = kNoRow;
        selectedRows_.clear();
        ++selectionRevision_;
        pressedRow_ = kNoRow;
        lastClickRow_ = kNoRow;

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

        dirty_ = true;
        RequestWindowRedraw();
        noteHoverResync();
    }

    void VirtualList::RefreshAll() {
        if (rejectIfMovedFrom(__func__)) return;
        rebindAll_ = true;
        dirtyRanges_.clear();
        dirty_ = true;
        RequestWindowRedraw();
        noteHoverResync();
    }

    std::size_t VirtualList::rowCount() const {
        return source_ ? source_->RowCount() : 0;
    }

    void VirtualList::SetRowHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        const bool explicitNow = (h > 0.0f);
        const float clamped = explicitNow ? h : kFallbackRowHeight;
        if (rowHeightExplicit_ == explicitNow && rowHeight_ == clamped) return;
        rowHeightExplicit_ = explicitNow;
        rowHeight_ = clamped;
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
        rowGap_ = v;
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

    std::size_t VirtualList::RowAt(double contentY) const {
        const std::size_t n = rowCount();
        if (n == 0) return kNoRow;
        if (!(contentY > 0.0)) return 0;
        const double stride = rowStride();
        const double idx = std::floor(contentY / stride);
        if (!(idx > 0.0)) return 0;
        if (idx >= static_cast<double>(n - 1)) return n - 1;
        return static_cast<std::size_t>(idx);
    }

    double VirtualList::RowTop(std::size_t row) const {
        return static_cast<double>(row) * rowStride();
    }

    void VirtualList::RowRect(std::size_t row, float& x, float& y, float& w, float& h) const {
        const double stride = rowStride();
        x = 0.0f;
        y = static_cast<float>(static_cast<double>(row) * stride - effectiveScrollYExact());
        w = contentAvailableW();
        h = effectiveRowHeight();
    }

    std::size_t VirtualList::FirstVisibleRow() const {
        const std::size_t n = rowCount();
        if (n == 0) return 0;
        if (contentAvailableH() <= 0.0f) return 0;
        const double stride = rowStride();
        double f = std::floor(effectiveScrollYExact() / stride);
        if (!(f > 0.0)) f = 0.0;
        if (f >= static_cast<double>(n)) return n - 1;
        return static_cast<std::size_t>(f);
    }

    std::size_t VirtualList::VisibleRowCount() const {
        const std::size_t n = rowCount();
        if (n == 0) return 0;
        const double viewH = contentAvailableH();
        if (viewH <= 0.0) return 0;
        const double stride = rowStride();
        const double top = effectiveScrollYExact();
        const double bottom = top + viewH;

        double fd = std::floor(top / stride);
        if (!(fd > 0.0)) fd = 0.0;
        double ld = std::ceil(bottom / stride);
        if (!(ld > 0.0)) ld = 0.0;

        const std::size_t first = fd >= static_cast<double>(n) ? n : static_cast<std::size_t>(fd);
        std::size_t last = ld >= static_cast<double>(n) ? n : static_cast<std::size_t>(ld);
        if (first >= n) return 0;
        if (last <= first) last = first + 1;
        return last - first;
    }

    void VirtualList::ScrollToRow(std::size_t row, ScrollAlign align) {
        if (rejectIfMovedFrom(__func__)) return;
        const std::size_t n = rowCount();
        if (n == 0) return;
        if (row >= n) row = n - 1;

        const double stride = rowStride();
        const double h = effectiveRowHeight();
        const double viewH = static_cast<double>(contentAvailableH());
        const double top = static_cast<double>(row) * stride;
        const double totalH = static_cast<double>(n) * stride - static_cast<double>(rowGap_);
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
        if (source_ && !source_->RowHeightIsFixed() && !warnedVariableHeight_) {
            warnedVariableHeight_ = true;
            ZEKIT_LOGW("layout",
                "VirtualList variable row heights are not supported yet; "
                "using a fixed height (RowHeight(0)) — printed once");
        }

        const double rh = std::max(1.0, static_cast<double>(effectiveRowHeight()));
        const double stride = std::max(1.0, rh + static_cast<double>(rowGap_));
        rowHeightNow_ = static_cast<float>(rh);
        rowStride_ = stride;

        const std::size_t n = rowCount();
        const double availW = std::max(0.0, static_cast<double>(contentAvailableW()));
        const double viewH = std::max(0.0, static_cast<double>(contentAvailableH()));
        const double contentH = (n > 0)
            ? static_cast<double>(n) * stride - static_cast<double>(rowGap_) : 0.0;

        contentW_ = static_cast<float>(availW);
        contentH_ = static_cast<float>(std::max(contentH, 0.0));
        applyScrollBounds(0.0, std::max(contentH - viewH, 0.0));

        const double eff = effectiveScrollYExact();

        std::size_t firstVis = 0, lastVis = 0;
        if (n > 0 && viewH > 0.0) {
            double fd = std::floor(eff / stride);
            double ld = std::ceil((eff + viewH) / stride);
            if (!(fd > 0.0)) fd = 0.0;
            if (!(ld > 0.0)) ld = 0.0;
            firstVis = fd >= static_cast<double>(n) ? n : static_cast<std::size_t>(fd);
            lastVis = ld >= static_cast<double>(n) ? n : static_cast<std::size_t>(ld);
            if (firstVis >= n) firstVis = n - 1;
            if (lastVis <= firstVis) lastVis = std::min(n, firstVis + 1);
        }
        firstVisible_ = firstVis;
        visibleCount_ = (lastVis > firstVis) ? (lastVis - firstVis) : 0;

        // Chunk origin for precise local geometry.
        std::size_t chunkRows = static_cast<std::size_t>(kMaxChunkPixels / stride);
        if (chunkRows < 1) chunkRows = 1;
        if (chunkRows > 4096) chunkRows = 4096;
        baseRow_ = (firstVis > 0) ? (firstVis / chunkRows) * chunkRows : 0;

        const std::size_t visMax = (viewH > 0.0)
            ? static_cast<std::size_t>(std::ceil(viewH / stride)) + 1 : 0;
        const std::size_t os = static_cast<std::size_t>(std::max(overscan_, 0));
        std::size_t capacity = (viewH > 0.0) ? (visMax + 2 * os) : 0;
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
        for (Slot& s : slots_) {
            if (!s.widget || s.row == kNoRow) continue;
            const double deltaRows = static_cast<double>(
                static_cast<long long>(s.row) - static_cast<long long>(baseRow_));
            const float y = cTop + static_cast<float>(deltaRows * stride);
            LayoutAccess::SetActual(*s.widget, availWF, static_cast<float>(rh));
            LayoutAccess::SetActualPosition(*s.widget, cLeft, y);
        }

        translateY_ = static_cast<float>(eff - static_cast<double>(baseRow_) * stride);

        clearFocusOutsideVisible(firstVis, lastVis);
        pruneSelection();
    }

    bool VirtualList::rowAtLocalY(float localY, std::size_t& row) const {
        const std::size_t n = rowCount();
        if (n == 0) return false;
        // Events bubbling up from a pooled row arrive in the pool's local coordinate
        // space (contentTop + (row - baseRow) * stride); the visible band is that space
        // translated by translateY_.
        const double viewTop = static_cast<double>(contentTop()) + static_cast<double>(translateY_);
        const double viewBottom = viewTop + static_cast<double>(contentAvailableH());
        const double y = static_cast<double>(localY);
        if (y < viewTop || y >= viewBottom) return false;

        const double stride = rowStride();
        const double rel = y - static_cast<double>(contentTop());
        const double offset = std::floor(rel / stride);
        const double r = static_cast<double>(baseRow_) + offset;
        if (!(r >= 0.0) || r >= static_cast<double>(n)) return false;
        row = static_cast<std::size_t>(r);
        return true;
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
            const double stride = (rowStride_ > 0.0) ? rowStride_ : rowStride();
            const float rh = (rowHeightNow_ > 0.0f) ? rowHeightNow_ : effectiveRowHeight();
            if (clipW > 0.0f && clipH > 0.0f) {
                for (std::size_t r = firstVisible_; r < firstVisible_ + visibleCount_; ++r) {
                    if (!IsRowSelected(r)) continue;
                    const double deltaRows = static_cast<double>(
                        static_cast<long long>(r) - static_cast<long long>(baseRow_));
                    const float rowY = clipY + static_cast<float>(deltaRows * stride) - translateY_;
                    const float y0 = std::max(rowY, clipY);
                    const float y1 = std::min(rowY + rh, clipY + clipH);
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
        if (onSel_) onSel_(*this, selectedRow_);
        if (onSelSelf_) onSelSelf_(*this);
    }

    void VirtualList::notifyActivated(std::size_t row) {
        if (row == kNoRow) return;
        if (onAct_) onAct_(*this, row);
        if (onActSelf_) onActSelf_(*this);
    }

    void VirtualList::notifyClicked(std::size_t row) {
        if (row == kNoRow) return;
        if (onClicked_) onClicked_(*this, row);
    }

    // -------------------------------------------------------------------
    // Input
    // -------------------------------------------------------------------

    bool VirtualList::OnMousePress(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (ScrollView::OnMousePress(e)) return true;

        const float x0 = contentLeft();
        if (e.x < x0 || e.x >= x0 + contentAvailableW()) return false;

        std::size_t row = kNoRow;
        if (!rowAtLocalY(e.y, row)) return false;

        if (e.button == MouseButton::Left) {
            pressedRow_ = row;
            e.accept();
            return true;
        }
        if (e.button == MouseButton::Right) {
            if (onContext_) {
                RowContextMenuInfo info;
                info.row = row;
                info.x = e.x - contentLeft();
                info.y = (e.y - contentTop()) - translateY_;
                onContext_(*this, info);
            }
            e.accept();
            return true;
        }
        return false;
    }

    bool VirtualList::OnMouseRelease(MouseEvent& e) {
        if (!isEnabled()) {
            pressedRow_ = kNoRow;
            lastClickRow_ = kNoRow;
            return ScrollView::OnMouseRelease(e);
        }
        if (pressedRow_ == kNoRow)
            return ScrollView::OnMouseRelease(e);

        if (e.button != MouseButton::Left) {
            pressedRow_ = kNoRow;
            return false;
        }

        const std::size_t was = pressedRow_;
        pressedRow_ = kNoRow;

        const float x0 = contentLeft();
        std::size_t row = kNoRow;
        if (e.x < x0 || e.x >= x0 + contentAvailableW()
            || !rowAtLocalY(e.y, row) || row != was) {
            lastClickRow_ = kNoRow;
            e.accept();
            return true;
        }

        applyUserSelection(was, e.modifiers);
        notifyClicked(was);

        const long long now = NowMs();
        const bool dbl = lastClickRow_ == was
            && (now - lastClickMs_) <= 400
            && std::fabs(e.x - lastClickX_) <= 4.0f
            && std::fabs(e.y - lastClickY_) <= 4.0f;
        if (dbl) {
            lastClickRow_ = kNoRow;
            notifyActivated(was);
        } else {
            lastClickMs_ = now;
            lastClickRow_ = was;
            lastClickX_ = e.x;
            lastClickY_ = e.y;
        }

        e.accept();
        return true;
    }

    bool VirtualList::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        const std::size_t n = rowCount();
        if (n == 0) return false;

        const double stride = rowStride();
        const double viewH = static_cast<double>(contentAvailableH());
        const std::size_t page = static_cast<std::size_t>(
            std::max(1.0, std::floor(viewH / stride) - 1.0));

        auto moveTo = [&](long long target) {
            if (target < 0) target = 0;
            if (target >= static_cast<long long>(n)) target = static_cast<long long>(n - 1);
            const std::size_t r = static_cast<std::size_t>(target);
            applyUserSelection(r, KeyboardModifiers::NoModifier);
            EnsureRowVisible(r);
        };

        const long long cur = (selectedRow_ != kNoRow)
            ? static_cast<long long>(selectedRow_) : -1;

        switch (e.key) {
        case Key::UpArrow:
            moveTo(cur < 0 ? static_cast<long long>(n - 1) : cur - 1);
            e.accept();
            return true;
        case Key::DownArrow:
            moveTo(cur < 0 ? 0 : cur + 1);
            e.accept();
            return true;
        case Key::Home:
            moveTo(0);
            e.accept();
            return true;
        case Key::End:
            moveTo(static_cast<long long>(n - 1));
            e.accept();
            return true;
        case Key::PageUp:
            moveTo(cur < 0 ? 0 : cur - static_cast<long long>(page));
            e.accept();
            return true;
        case Key::PageDown:
            moveTo(cur < 0 ? 0 : cur + static_cast<long long>(page));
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
