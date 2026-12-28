#include "pch.h"
#include "include/ZeHBoxLayout.h"
#include "include/ZeButton.h"

#include "ZeFrameCollector.h"

#include <algorithm>
#include <cmath>

namespace Kit {

    HBoxLayout::HBoxLayout() {
        style_.direction = FlexDirection::Row;
    }

    void HBoxLayout::SetButtonRowWrap(float maxItemWidth, float rowGap, float stackBelowWidth) {
        if (rejectIfMovedFrom(__func__)) return;
        const float cap = (maxItemWidth > 0.0f) ? maxItemWidth : 180.0f;
        const float gap = (rowGap >= 0.0f) ? rowGap : 8.0f;
        const float stack = (stackBelowWidth > 0.0f) ? stackBelowWidth : 0.0f;
        if (wrap_ && wrapMaxItemWidth_ == cap && wrapRowGap_ == gap &&
            wrapStackBelowWidth_ == stack) return;
        if (!wrap_) {
            // minHeight on a single-row button bar is the row box height; keep it for wrapped rows
            // and clear it on the layout itself so heightDependsOnWidth measurement is not skipped.
            wrapRowMinH_ = minHeight();
            if (wrapRowMinH_ > 0.0f) SetMinHeight(0.0f);
        }
        wrap_ = true;
        wrapMaxItemWidth_ = cap;
        wrapRowGap_ = gap;
        wrapStackBelowWidth_ = stack;
        Invalidate();
    }

    std::vector<HBoxLayout::WrapRow> HBoxLayout::computeWrapRows(float availWidth) const {
        std::vector<WrapRow> rows;
        const std::span<Widget*> items = visibleChildrenBuf();
        if (items.empty()) return rows;

        const float innerW = std::max(availWidth - padding_.left - padding_.right, 0.0f);
        const float colGap = style_.columnGap;
        const float maxW = std::max(72.0f, wrapMaxItemWidth_);

        auto itemWidth = [&](Widget* c) -> float {
            if (!c) return 0.0f;
            const Margin& m = c->margin();
            float iw = 0.0f;
            if (const auto* btn = dynamic_cast<const Button*>(c)) {
                const float cw = btn->naturalContentWidth();
                if (cw > 0.0f) {
                    // Natural button width = text/content width + 2*16px padding, clamped to [72, max].
                    iw = std::clamp(std::ceil(cw + 32.0f), 72.0f, maxW);
                } else {
                    iw = btn->naturalHintWidth();
                    if (iw <= 0.0f) iw = effectiveWidth(c);
                    iw = std::min(std::max(iw, 0.0f), maxW);
                }
            } else {
                iw = std::max(effectiveWidth(c), 0.0f);
            }
            if (innerW > 0.0f && iw > innerW) iw = innerW;
            return iw + m.left + m.right;
        };

        auto appendRow = [&](WrapRow& cur, Widget* c, float outerW) {
            if (!cur.items.empty())
                cur.width += colGap;
            cur.width += outerW;
            cur.maxContentH = std::max(cur.maxContentH,
                effectiveHeight(c) + c->margin().top + c->margin().bottom);
            cur.items.push_back(c);
            cur.widths.push_back(outerW);
        };

        auto packRange = [&](std::size_t begin, std::size_t end) {
            WrapRow cur;
            for (std::size_t i = begin; i < end; ++i) {
                Widget* c = items[i];
                if (!c) continue;
                const float outerW = itemWidth(c);
                const float gap = cur.items.empty() ? 0.0f : colGap;
                if (!cur.items.empty() && cur.width + gap + outerW > innerW) {
                    rows.push_back(std::move(cur));
                    cur = WrapRow{};
                }
                appendRow(cur, c, outerW);
            }
            if (!cur.items.empty()) rows.push_back(std::move(cur));
        };

        // Narrow cards (< stackBelowWidth) fold 2+ buttons into two balanced rows
        // only when the buttons cannot all fit on one row.
        float totalWidth = 0.0f;
        for (Widget* c : items) {
            if (!c) continue;
            if (totalWidth > 0.0f) totalWidth += colGap;
            totalWidth += itemWidth(c);
        }
        if (wrapStackBelowWidth_ > 0.0f && innerW < wrapStackBelowWidth_
            && items.size() >= 2 && totalWidth > innerW) {
            const std::size_t firstCount = items.size() - items.size() / 2;
            packRange(0, firstCount);
            packRange(firstCount, items.size());
        } else {
            packRange(0, items.size());
        }

        for (WrapRow& r : rows)
            r.boxH = std::max(r.maxContentH, wrapRowMinH_);
        return rows;
    }

    float HBoxLayout::hintHeightFor(float availWidth) const {
        const std::vector<WrapRow> rows = computeWrapRows(availWidth);
        if (rows.empty()) return padding_.top + padding_.bottom;

        float total = padding_.top + padding_.bottom;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            total += rows[i].boxH;
            if (i + 1 < rows.size()) {
                const float slackA = (rows[i].boxH - rows[i].maxContentH) * 0.5f;
                const float slackB = (rows[i + 1].boxH - rows[i + 1].maxContentH) * 0.5f;
                total += std::max(0.0f, wrapRowGap_ - slackA - slackB);
            }
        }
        return total;
    }

    void HBoxLayout::layoutButtonWrap() {
        const std::span<Widget*> items = visibleChildrenBuf();
        if (!childrenPrefsRestoredThisRound())
            for (Widget* c : items) LayoutAccess::RestorePref(*c);

        const float availW = contentAvailableW();
        const float cx = contentLeft();
        const float cy = contentTop();
        const float colGap = style_.columnGap;

        const std::vector<WrapRow> rows = computeWrapRows(width());
        if (rows.empty()) {
            contentW_ = 0.0f;
            contentH_ = 0.0f;
            return;
        }

        float cursorY = cy;
        float maxRowW = 0.0f;
        for (std::size_t ri = 0; ri < rows.size(); ++ri) {
            const WrapRow& row = rows[ri];
            maxRowW = std::max(maxRowW, row.width);

            float lead = 0.0f, extraGap = 0.0f;
            mainAxisDistribution(std::max(0.0f, availW - row.width),
                row.items.size(), lead, extraGap);
            const float step = colGap + extraGap;
            float cursorX = cx + lead;

            for (std::size_t k = 0; k < row.items.size(); ++k) {
                Widget* c = row.items[k];
                const Margin& m = c->margin();
                const float outerW = row.widths[k];
                const float inner = std::max(0.0f, outerW - m.left - m.right);
                const float childH = std::max(0.0f, effectiveHeight(c));

                const AlignItems align = effectiveAlign(c);
                float crossPos = 0.0f, crossSz = 0.0f;
                alignCrossAxis(align, row.boxH, childH + m.top + m.bottom, crossPos, crossSz);
                const float appliedH = (align == AlignItems::Stretch)
                    ? std::max(0.0f, row.boxH - m.top - m.bottom) : childH;

                LayoutAccess::SetActual(*c, inner, appliedH);
                const float px = cursorX + m.left;
                const float py = cursorY + crossPos + m.top;
                LayoutAccess::SetActualPosition(*c, px, py);
                cursorX += outerW + step;
            }

            cursorY += row.boxH;
            if (ri + 1 < rows.size()) {
                const float slackA = (row.boxH - row.maxContentH) * 0.5f;
                const float slackB = (rows[ri + 1].boxH - rows[ri + 1].maxContentH) * 0.5f;
                cursorY += std::max(0.0f, wrapRowGap_ - slackA - slackB);
            }
        }

        contentW_ = maxRowW;
        contentH_ = cursorY - cy;
    }

    void HBoxLayout::DoLayout() {
        if (wrap_) layoutButtonWrap();
        else       layoutLinear(false);
    }

    void HBoxLayout::Paint(FrameCollector& fc) const {
        (void)fc;
    }

}
