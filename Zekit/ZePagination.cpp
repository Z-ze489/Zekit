
#include "pch.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "include/ZePagination.h"
#include "include/Zekit.h"

#include "ZeDrawUtil.h"
#include "ZeFrameCollector.h"

namespace Kit {

    namespace {
        const char* const kPrevLabel = "\x01<";
        const char* const kNextLabel = "\x01>";
        const char* const kGapLabel = "\xE2\x80\xA6";

        constexpr int kMinButtons = 5;
        constexpr float kDefaultCell = 28.0f;
        constexpr float kArrowWidthFactor = 0.85f;
        constexpr float kChevronSize = 3.6f;
        constexpr float kChevronThickness = 1.5f;
    }

    Pagination::Pagination() {
        LayoutBase::SetAlign(AlignItems::Center);
        SetFocusable(true);
        SetDefaultSize(280.0f, 32.0f);
    }

    void Pagination::SetPageCount(int totalPages) {
        if (rejectIfMovedFrom(__func__)) return;
        totalPages_ = (totalPages > 0) ? totalPages : 0;
        if (totalPages_ > 0) page_ = std::clamp(page_, 1, totalPages_);
        else                 page_ = 1;
        rebuildItems();
        RequestWindowRedraw();
    }

    void Pagination::SetCurrentPage(int page) {
        if (rejectIfMovedFrom(__func__)) return;
        if (totalPages_ <= 0) return;
        const int target = std::clamp(page, 1, totalPages_);

        if (target == page_) {
            syncCurrentItem();
            return;
        }
        page_ = target;
        rebuildItems();
        RequestWindowRedraw();
    }

    void Pagination::SetMaxButtons(int count) {
        if (rejectIfMovedFrom(__func__)) return;
        maxButtons_ = (count > kMinButtons) ? count : kMinButtons;
        rebuildItems();
        RequestWindowRedraw();
    }

    void Pagination::SetAlign(Align a) {
        if (rejectIfMovedFrom(__func__)) return;
        if (align_ == a) return;
        align_ = a;
        invalidateStripGeometry();
        RequestWindowRedraw();
    }

    void Pagination::SetShowEdges(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (showEdges_ == on) return;
        showEdges_ = on;
        rebuildItems();
        RequestWindowRedraw();
    }

    void Pagination::SetShowArrows(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (showArrows_ == on) return;
        showArrows_ = on;
        rebuildItems();
        RequestWindowRedraw();
    }

    bool Pagination::IsGap(const std::string& label) { return label == kGapLabel; }
    bool Pagination::IsPrev(const std::string& label) { return label == kPrevLabel; }
    bool Pagination::IsNext(const std::string& label) { return label == kNextLabel; }

    std::string Pagination::PageLabel(int page1Based) {
        return std::to_string(page1Based);
    }

    int Pagination::PageFromItem(const std::string& label, int curPage) {
        if (IsGap(label)) return 0;
        if (IsPrev(label)) return (curPage > 1) ? (curPage - 1) : 0;
        if (IsNext(label)) return curPage + 1;
        return std::atoi(label.c_str());
    }

    void Pagination::syncCurrentItem() {
        const std::string want = PageLabel(page_);
        int idx = -1;
        for (int i = 0; i < static_cast<int>(itemCount()); ++i) {
            if (itemLabel(i) == want) { idx = i; break; }
        }
        SetCurrentIndexInternal(idx);

        for (int i = 0; i < static_cast<int>(itemCount()); ++i) {
            const std::string& lb = itemLabel(i);
            if (IsPrev(lb))      SetItemEnabled(i, page_ > 1);
            else if (IsNext(lb)) SetItemEnabled(i, page_ < totalPages_);
            else if (IsGap(lb))  SetItemEnabled(i, false);
        }
    }

    float Pagination::cellSize() const {
        return (styleTheme_.itemHeight > 0.0f) ? styleTheme_.itemHeight : kDefaultCell;
    }

    float Pagination::labelSlotWidth(const std::string& label) const {
        const float cell = cellSize();
        if (IsPrev(label) || IsNext(label)) return cell * kArrowWidthFactor;
        if (IsGap(label)) return cell;

        const float padX = (styleTheme_.itemPaddingX > 0.0f) ? styleTheme_.itemPaddingX : 8.0f;
        const float textW = MeasureStripText(nullptr, label, styleTheme_.item.font);
        if (textW <= 0.0f) return cell;
        return std::max(cell, textW + padX);
    }

    std::vector<std::string> Pagination::buildPageLabels(int slotBudget) const {
        std::vector<std::string> out;
        const int n = totalPages_;
        if (n <= 0) return out;

        const int s = std::max(kMinButtons, slotBudget);
        if (n <= s) {
            out.reserve(static_cast<std::size_t>(n));
            for (int p = 1; p <= n; ++p) out.push_back(PageLabel(p));
            return out;
        }

        if (!showEdges_) {
            // No edges requested: show a contiguous window around the current page (no ellipsis).
            const int w = std::min(n, s);
            const int start = std::clamp(page_ - w / 2, 1, n - w + 1);
            out.reserve(static_cast<std::size_t>(w));
            for (int p = start; p < start + w; ++p) out.push_back(PageLabel(p));
            return out;
        }

        // Edges + two possible ellipses + consecutive window around the current page.
        int w = s - 4;                  // 1 + N + two gaps
        if (w < 1) w = 1;
        const int innerCount = n - 2;
        if (innerCount <= 0) {
            out.push_back(PageLabel(1));
            if (n > 1) out.push_back(PageLabel(n));
            return out;
        }
        if (w > innerCount) w = innerCount;

        int lo = std::clamp(page_ - w / 2, 2, n - w);
        int hi = lo + w - 1;

        auto containsPage = [&](int l, int h) {
            return page_ == 1 || page_ == n || (page_ >= l && page_ <= h);
        };

        // Avoid an ellipsis that hides only a single page (e.g. `1 … 3`): slide the window
        // away from the edge while keeping the current page visible.
        if (lo == 3 && lo + 1 <= n - w && containsPage(lo + 1, lo + w)) {
            ++lo;
            hi = lo + w - 1;
        }
        if (hi == n - 2 && lo - 1 >= 2 && containsPage(lo - 1, hi - 1)) {
            --lo;
            --hi;
        }

        // Slot count for {1} + [lo..hi] + {n} with one ellipsis per non-adjacent gap.
        auto slotCount = [&](int l, int h) {
            int slots = 0;
            int prev = 0;
            auto addRun = [&](int a, int b) {
                if (a > b) return;
                if (prev != 0 && a - prev > 1) ++slots;
                slots += b - a + 1;
                prev = b;
            };
            addRun(1, 1);
            addRun(l, h);
            addRun(n, n);
            return slots;
        };

        // When the window touches an edge the adjacent gap disappears, freeing slots:
        // spend them extending the window toward the interior.
        while (slotCount(lo, hi) < s) {
            const bool canL = (lo - 1 >= 2);
            const bool canR = (hi + 1 <= n - 1);
            if (!canL && !canR) break;
            if (canL && canR) {
                const float mid = (static_cast<float>(lo) + static_cast<float>(hi)) * 0.5f;
                if (static_cast<float>(page_) < mid) --lo;
                else ++hi;
            }
            else if (canL) --lo;
            else ++hi;
        }

        std::vector<int> pages;
        pages.push_back(1);
        for (int p = lo; p <= hi; ++p) {
            if (p > 1 && p < n) pages.push_back(p);
        }
        pages.push_back(n);
        std::sort(pages.begin(), pages.end());
        pages.erase(std::unique(pages.begin(), pages.end()), pages.end());

        int prev = 0;
        for (int p : pages) {
            if (prev != 0 && p - prev > 1) out.push_back(kGapLabel);
            out.push_back(PageLabel(p));
            prev = p;
        }
        return out;
    }

    void Pagination::syncLayoutWidth() const {
        const float w = contentAvailableW();
        if (std::fabs(w - builtWidth_) > 0.01f) {
            const_cast<Pagination*>(this)->rebuildItems();
        }
    }

    void Pagination::beforeStripGeometry() const {
        syncLayoutWidth();
    }

    void Pagination::rebuildItems() {
        if (rebuilding_) return;
        rebuilding_ = true;

        std::vector<std::string> shown;

        if (totalPages_ <= 0) {
            ItemStripBase::SetItems(shown);
            SetCurrentIndexInternal(-1);
            builtWidth_ = contentAvailableW();
            rebuilding_ = false;
            return;
        }

        const float avail = contentAvailableW();
        const float arrowW = showArrows_ ? (2.0f * cellSize() * kArrowWidthFactor) : 0.0f;

        int upper = std::min(maxButtons_, totalPages_ + 2);
        if (upper < kMinButtons) upper = kMinButtons;

        int chosen = -1;
        for (int s = upper; s >= kMinButtons; --s) {
            const std::vector<std::string> labels = buildPageLabels(s);
            float used = arrowW;
            for (const std::string& lb : labels) used += labelSlotWidth(lb);
            if (used <= avail + 0.01f) { chosen = s; break; }
        }
        if (chosen < 0) chosen = kMinButtons;   // ultra-narrow: minimal usable set (base class compresses if needed)

        const std::vector<std::string> pageLabels = buildPageLabels(chosen);
        if (showArrows_) shown.push_back(kPrevLabel);
        shown.insert(shown.end(), pageLabels.begin(), pageLabels.end());
        if (showArrows_) shown.push_back(kNextLabel);

        ItemStripBase::SetItems(shown);
        syncCurrentItem();
        builtWidth_ = avail;

        rebuilding_ = false;
    }

    float Pagination::measureStripItem(int index) const {
        const float cell = cellSize();
        if (index < 0 || index >= static_cast<int>(itemCount())) return cell;
        return labelSlotWidth(itemLabel(index));
    }

    void Pagination::ApplyTheme(const Theme& t) {
        ItemStripBase::ApplyTheme(t);

        activeInk_ = t.onPrimary;
        if (activeInk_.a <= 0.0f)
            activeInk_ = styleTheme_.itemActive.colors.get(WidgetState::Normal).text;

        SetPanelStyleForTheme(t.surface, 1.0f, t.border);

        // Font / item height / padding may have changed -> recompute folding.
        builtWidth_ = -1.0f;
        rebuildItems();
    }

    float Pagination::stripContentOffset(float availW, float usedW) const {
        const float spare = availW - usedW;
        if (spare <= 0.0f) return 0.0f;
        switch (align_) {
        case Align::Left:   return 0.0f;
        case Align::Right:  return spare;
        case Align::Center: return spare * 0.5f;
        }
        return spare * 0.5f;
    }

    void Pagination::Paint(FrameCollector& fc) const {
        ItemStripBase::Paint(fc);

        // Focus ring: theme-driven outline around the whole control, keyboard navigation only.
        const Theme& th = fc.GetTheme();
        if (showsFocusRing(th)) {
            const float fw = th.focusRing.width;
            drawutil::PaintBox(fc, x(), y(), width(), height(), styleTheme_.radius, fw,
                FocusRingColor(th), Color4f{ 0.0f, 0.0f, 0.0f, 0.0f });
        }
    }

    bool Pagination::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        if (totalPages_ <= 0) return false;

        int target = page_;
        switch (e.key) {
        case Key::LeftArrow:
        case Key::PageUp:
            target = page_ - 1;
            break;
        case Key::RightArrow:
        case Key::PageDown:
            target = page_ + 1;
            break;
        case Key::Home:
            target = 1;
            break;
        case Key::End:
            target = totalPages_;
            break;
        default:
            return false;
        }

        target = std::clamp(target, 1, totalPages_);
        if (target != page_) {
            page_ = target;
            rebuildItems();
            WidgetHandle<Pagination> self(*this);
            {
                auto cb = onPageChanged_;
                if (cb) cb(*this, page_);
            }
            if (!self) { e.accept(); return true; }
            {
                auto cb = onPageChangedSelf_;
                if (cb) cb(*self);
            }
            if (self) self->RequestWindowRedraw();
        }
        e.accept();
        return true;
    }

    void Pagination::paintStripItem(FrameCollector& fc, int index, const ItemRect& r) const {
        if (index < 0 || index >= static_cast<int>(itemCount())) return;
        if (r.w <= 0.0f || r.h <= 0.0f) return;

        const std::string& lb = itemLabel(index);
        const bool widgetEnabled = isEnabled();
        const bool enabled = isItemEnabled(index) && widgetEnabled;
        const bool active = (index == currentIndex());
        const bool hovered = enabled && (index == hoverIndex());
        const bool pressed = enabled && (index == pressedIndex());

        if (IsGap(lb)) {
            Color4f col = styleTheme_.separatorColor;
            if (col.a <= 0.0f) {
                col = styleTheme_.item.colors.get(WidgetState::Normal).text;
                col.a *= 0.45f;
            }
            const float cx = r.x + r.w * 0.5f;
            const float cy = r.y + r.h * 0.5f;
            const float dot = 1.4f;
            drawutil::PaintCircle(fc, cx - dot * 3.0f, cy, dot, col);
            drawutil::PaintCircle(fc, cx, cy, dot, col);
            drawutil::PaintCircle(fc, cx + dot * 3.0f, cy, dot, col);
            return;
        }

        Color4f bg{ 0.0f, 0.0f, 0.0f, 0.0f };
        if (widgetEnabled) {
            if (active) {
                bg = styleTheme_.itemActiveColor;
                if (pressed)      bg = bg.darken(0.24f);
                else if (hovered) bg = bg.darken(0.16f);
            } else if (pressed && styleTheme_.itemActiveColor.a > 0.0f) {
                bg = styleTheme_.itemActiveColor;
                bg.a = std::min(bg.a, 0.28f);
            } else if (hovered) {
                bg = styleTheme_.itemHoverColor;
            }
        }
        if (bg.a > 0.0f)
            drawutil::PaintRoundedRect(fc, r.x, r.y, r.w, r.h, styleTheme_.radius, bg);

        Color4f fg;
        if (!enabled) {
            fg = (styleTheme_.disabledColor.a > 0.0f)
                ? styleTheme_.disabledColor
                : styleTheme_.item.colors.get(WidgetState::Disabled).text;
        }
        else if (active) {
            fg = activeInk_;
        }
        else {
            fg = styleTheme_.item.colors.get(WidgetState::Normal).text;
        }

        if (IsPrev(lb) || IsNext(lb)) {
            const float cx = r.x + r.w * 0.5f;
            const float cy = r.y + r.h * 0.5f;
            const drawutil::ChevronDir dir =
                IsPrev(lb) ? drawutil::ChevronDir::Left : drawutil::ChevronDir::Right;
            drawutil::PaintChevron(fc, cx, cy, kChevronSize, kChevronThickness, dir, fg);
            return;
        }

        if (fg.a <= 0.0f) fg = styleTheme_.item.colors.get(WidgetState::Normal).text;

        const FontDesc& font = styleTheme_.item.font;
        const TextMetrics tm = fc.MeasureText(lb, font);
        if (tm.width <= 0.0f) return;

        const float tx = r.x + (r.w - tm.width) * 0.5f;
        const float ty = r.y + (r.h - tm.height) * 0.5f;
        fc.AddText(lb, font, tx, ty + tm.ascent, fg);
    }

    void Pagination::OnCurrentChangedByUser(int index) {
        if (totalPages_ <= 0) return;
        if (index < 0 || index >= static_cast<int>(itemCount())) return;

        const std::string& lb = itemLabel(index);
        if (IsGap(lb)) return;

        const int target = PageFromItem(lb, page_);
        if (target <= 0) return;
        const int clamped = std::clamp(target, 1, totalPages_);
        if (clamped == page_) return;

        page_ = clamped;
        rebuildItems();

        WidgetHandle<Pagination> self(*this);
        {
            auto cb = onPageChanged_;
            if (cb) cb(*this, page_);
        }
        if (!self) return;
        {
            auto cb = onPageChangedSelf_;
            if (cb) cb(*self);
        }
    }

}
