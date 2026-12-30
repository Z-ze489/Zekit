
#include "pch.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "include/ZeToolBar.h"
#include "include/ZeButton.h"
#include "include/Zekit.h"

#include "ZeDrawUtil.h"
#include "ZeFrameCollector.h"

namespace Kit {

    namespace {
        constexpr float kFallbackHeight = 40.0f;
        constexpr float kFallbackPadding = 6.0f;
        constexpr float kSeparatorMargin = 4.0f;
        constexpr float kSpacerBase = 8.0f;
        constexpr float kWrapRowGap = 8.0f;

        // Overflow trigger: secondary (ghost) button with a self-drawn 3-dot ellipsis icon.
        // The text stays "»" for identity in existing probes/finders; paintContent draws the dots
        // directly (the default glyph did not render visibly in the bundled font).
        class ToolBarMoreButton : public Button {
        public:
            ToolBarMoreButton() : Button("\xC2\xBB") {
                ApplyTheme(Themes::Light());
            }

            void ApplyTheme(const Theme& t) override {
                TextWidget::ApplyTheme(t);
                glyph_ = t.text;

                BoxStyle& b = box();
                b.shadow.enabled = false;
                b.outline.enabled = false;
                b.border.width[Border::Top] =
                    b.border.width[Border::Right] =
                    b.border.width[Border::Bottom] =
                    b.border.width[Border::Left] = 1.0f;

                const Color4f transparent{ 0.0f, 0.0f, 0.0f, 0.0f };
                const Color4f hoverBg = t.text.withAlpha(0.08f);
                const Color4f pressedBg = t.text.withAlpha(0.16f);
                const Color4f border = t.border;
                const Color4f fg = t.text;

                auto set = [&](WidgetState st, const Color4f& bg, const Color4f& bd,
                               const Color4f& text) {
                    ColorSet& c = b.colors.get(st);
                    c.background = bg;
                    c.border = bd;
                    c.text = text;
                    c.decoration = text;
                    ColorSet& tc = textStyle().colors.get(st);
                    tc.text = text;
                    tc.decoration = text;
                };
                set(WidgetState::Normal, transparent, border, fg);
                set(WidgetState::Hover, hoverBg, border, fg);
                set(WidgetState::Pressed, pressedBg, border, fg);
                set(WidgetState::Focused, transparent, border, fg);
                set(WidgetState::Disabled, transparent, border, t.muted);
                set(WidgetState::Loading, transparent, border, t.muted);
            }

        protected:
            void paintContent(FrameCollector& fc) const override {
                const float cx = x() + width() * 0.5f;
                const float cy = y() + height() * 0.5f;
                const float r = 1.6f;
                const float step = 5.0f;
                const Color4f c = isEnabled() ? glyph_ : glyph_.withAlpha(0.45f);
                drawutil::PaintCircle(fc, cx - step, cy, r, c);
                drawutil::PaintCircle(fc, cx,        cy, r, c);
                drawutil::PaintCircle(fc, cx + step, cy, r, c);
            }

        private:
            Color4f glyph_{ 0.1f, 0.1f, 0.1f, 1.0f };
        };
    }

    void ToolBar::Strip::SetThickness(float thickness) {
        thickness_ = (thickness > 0.0f) ? thickness : 1.0f;
        if (vertical_) SetDefaultSize(thickness_, kSpacerBase);
        else           SetDefaultSize(kSpacerBase, thickness_);
        notifyLayoutInputChanged();
    }

    void ToolBar::Strip::ApplyTheme(const Theme& t) {
        SetThickness((t.toolbar.dividerWidth > 0.0f) ? t.toolbar.dividerWidth : 1.0f);

        // 竖直分隔线拉伸填满工具栏交叉轴高度（长度由 ratio_ 在 Paint 时收窄）；
        // 水平分隔线同理填满主轴方向。
        if (vertical_) { SetDefaultSize(thickness_, 0.0f); SetAlignSelf(AlignItems::Stretch); }
        else           { SetDefaultSize(0.0f, thickness_); SetAlignSelf(AlignItems::Stretch); }
    }

    void ToolBar::Strip::Paint(FrameCollector& fc) const {
        const float w = width();
        const float h = height();
        if (w <= 0.0f || h <= 0.0f) return;

        const Theme& t = fc.GetTheme();
        const Color4f col = t.toolbar.dividerColor;
        if (col.a <= 0.0f) return;

        if (vertical_) {
            const float len = h * ratio_;
            const float x0 = x() + (w - thickness_) * 0.5f;
            const float y0 = y() + (h - len) * 0.5f;
            drawutil::PaintVLine(fc, x0, y0, len, thickness_, col);
        }
        else {
            const float len = w * ratio_;
            const float x0 = x() + (w - len) * 0.5f;
            const float y0 = y() + (h - thickness_) * 0.5f;
            drawutil::PaintHLine(fc, x0, y0, len, thickness_, col);
        }
    }

    ToolBar::ToolBar() {
        SetDirection(FlexDirection::Row);
        SetAlign(AlignItems::Center);

        ApplyTheme(Themes::Light());

        SetDefaultSize(0.0f, kFallbackHeight);
        SetGap(kWrapRowGap, 0.0f);   // Wrap rows keep an 8px vertical gap

        ToolBarMoreButton more;   // UTF-8 "»" text for identity, 3-dot glyph drawn in paintContent
        more.SetObjectName("__zekit_toolbar_more");
        more.SetDefaultSize(30.0f, 32.0f);
        more.SetSize(30.0f, 32.0f);
        more.SetOnClick(SelfAction([](Widget& self) {
            if (ToolBar* tb = dynamic_cast<ToolBar*>(self.parent()))
                tb->openOverflowMenu();
        }));
        more.SetVisible(false);
        Button& placedMore = AddWidgetUnchecked(std::move(more));
        moreButton_ = &placedMore;
    }

    int ToolBar::AddSeparator() {
        Strip strip(true);
        strip.SetMargin(kSeparatorMargin, 0.0f, kSeparatorMargin, 0.0f);
        strip.ApplyTheme(Themes::Light());
        Strip& placed = AddWidgetUnchecked(std::move(strip));
        separators_.push_back(&placed);

        Invalidate();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
        return static_cast<int>(separators_.size()) - 1;
    }

    Widget& ToolBar::AddSpacer(float grow) {
        Spacer sp;
        sp.SetFlexGrow((grow > 0.0f) ? grow : 1.0f);
        sp.SetDefaultSize(kSpacerBase, 0.0f);
        Widget& placed = AddWidgetUnchecked(std::move(sp));

        Invalidate();
        notifyLayoutInputChanged();
        return placed;
    }

    void ToolBar::SetSeparatorWidth(int index, float width) {
        if (rejectIfMovedFrom(__func__)) return;
        if (index < 0 || index >= static_cast<int>(separators_.size())) return;
        separators_[static_cast<std::size_t>(index)]->SetThickness(width);
        Invalidate();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void ToolBar::ApplyTheme(const Theme& t) {
        styleTheme_ = t.toolbar;

        const float p = (styleTheme_.padding > 0.0f) ? styleTheme_.padding : kFallbackPadding;
        SetPadding(p, p, p, p);

        for (Strip* s : separators_) {
            if (s) s->ApplyTheme(t);
        }
        if (moreButton_) moreButton_->ApplyTheme(t);

        Invalidate();
    }

    float ToolBar::hintWidth() const {
        if (prefWidth() > 0.0f) return prefWidth();
        return stripHintWidth(spacing());
    }

    float ToolBar::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();
        if (overflow_ == Overflow::Wrap && width() > 0.0f) {
            const float h = hintHeightFor(width());
            if (h > 0.0f) return h;
        }
        const float h = stripHintHeight();
        return (h > 0.0f) ? h : kFallbackHeight;
    }

    void ToolBar::Paint(FrameCollector& fc) const {
        const float w = width();
        const float h = height();
        if (w <= 0.0f || h <= 0.0f) return;

        const Color4f bg = styleTheme_.background;
        const Color4f bd = styleTheme_.borderColor;
        const float bw = styleTheme_.borderWidth;

        drawutil::PaintBox(fc, x(), y(), w, h, 0.0f, bw, bd, bg);

        if (styleTheme_.dividerColor.a > 0.0f) {
            const float dw = (styleTheme_.dividerWidth > 0.0f) ? styleTheme_.dividerWidth : 1.0f;
            drawutil::PaintHLine(fc, x(), y() + h - dw, w, dw, styleTheme_.dividerColor);
        }
    }

}

// ---------------------------------------------------------------------------
// Overflow policy (Clip / Wrap / More)
// ---------------------------------------------------------------------------

#include "include/ZeButton.h"
#include "include/ZeMenuModal.h"

namespace Kit {

    namespace {
        constexpr float kMoreButtonW = 30.0f;
        constexpr float kMoreButtonH = 32.0f;
        constexpr float kFitEpsilon = 0.5f;

        struct TbPlaced {
            Widget* w = nullptr;
            float   ww = 0.0f;
            float   hh = 0.0f;
            Margin  m{};
        };
    }

    void ToolBar::onSetSize(float width, float height) {
        if (rejectIfMovedFrom(__func__)) return;
        Widget::onSetSize(width, height);
        Invalidate();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void ToolBar::SetOverflow(Overflow mode) {
        if (rejectIfMovedFrom(__func__)) return;
        if (overflow_ == mode) return;

        restoreOverflowHidden();
        if (moreButton_ && moreButton_->isVisible()) moreButton_->SetVisible(false);

        overflow_ = mode;
        Invalidate();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    bool ToolBar::isSeparator(const Widget* c) const {
        if (!c) return false;
        for (const Strip* s : separators_)
            if (s == c) return true;
        return false;
    }

    bool ToolBar::isOverflowHidden(const Widget* c) const {
        if (!c) return false;
        for (const Widget* h : hiddenByOverflow_)
            if (h == c) return true;
        return false;
    }

    void ToolBar::setOverflowHidden(Widget* c, bool hidden) {
        if (!c) return;
        auto it = std::find(hiddenByOverflow_.begin(), hiddenByOverflow_.end(), c);
        if (hidden) {
            if (it != hiddenByOverflow_.end()) return;
            if (c->isVisible()) {
                hiddenByOverflow_.push_back(c);
                c->SetVisible(false);
            }
        } else {
            if (it != hiddenByOverflow_.end()) {
                hiddenByOverflow_.erase(it);
                if (!c->isVisible()) c->SetVisible(true);
            }
        }
    }

    void ToolBar::restoreOverflowHidden() {
        std::vector<Widget*> hidden = std::move(hiddenByOverflow_);
        hiddenByOverflow_.clear();
        for (Widget* c : hidden)
            if (c && !c->isVisible()) c->SetVisible(true);
    }

    bool ToolBar::heightDependsOnWidth() const {
        return overflow_ == Overflow::Wrap;
    }

    float ToolBar::hintHeightFor(float availWidth) const {
        if (overflow_ != Overflow::Wrap) return hintHeight();

        const LayoutPadding& pad = padding();
        const float innerW = std::max(0.0f, availWidth - pad.left - pad.right);
        const float colGap = spacing();
        const float rowGap = rowSpacing();

        auto naturalW = [this](const Widget* c) -> float {
            float w = effectiveWidth(c);
            if (w <= 0.0f) w = c->defaultWidth();
            return std::max(0.0f, w);
        };
        auto naturalH = [this](const Widget* c) -> float {
            float h = effectiveHeight(c);
            if (h <= 0.0f) h = c->defaultHeight();
            return std::max(0.0f, h);
        };

        float totalH = 0.0f;
        float curW = 0.0f;
        float curH = 0.0f;
        int   curCount = 0;
        int   rows = 0;

        auto finishRow = [&]() {
            if (curCount <= 0) return;
            if (rows > 0) totalH += rowGap;
            totalH += curH;
            ++rows;
            curW = 0.0f;
            curH = 0.0f;
            curCount = 0;
        };

        for (Widget* c : children()) {
            if (!c || c == moreButton_ || !c->isVisible()) continue;
            const Margin& m = c->margin();
            const float outer = naturalW(c) + m.left + m.right;
            const float h = naturalH(c) + m.top + m.bottom;
            const bool sep = isSeparator(c);

            if (sep) {
                if (curCount == 0) continue;
                const float gap = colGap;
                if (curW + gap + outer > innerW + kFitEpsilon) continue;
                curW += gap + outer;
                curH = std::max(curH, h);
                ++curCount;
                continue;
            }

            const float gap = (curCount > 0) ? colGap : 0.0f;
            if (curCount > 0 && curW + gap + outer > innerW + kFitEpsilon) {
                finishRow();
            }
            curW += (curCount > 0 ? colGap : 0.0f) + outer;
            curH = std::max(curH, h);
            ++curCount;
        }
        finishRow();

        return totalH + pad.top + pad.bottom;
    }

    void ToolBar::DoLayout() {
        if (overflow_ == Overflow::Clip) {
            restoreOverflowHidden();
            if (moreButton_ && moreButton_->isVisible()) moreButton_->SetVisible(false);
            Panel::DoLayout();
            return;
        }

        // EnsureLayout already restored all children's actual size to pref/hint before DoLayout.
        const float availW = contentAvailableW();
        const float availH = contentAvailableH();
        const float colGap = spacing();
        const float rowGap = rowSpacing();

        if (overflow_ == Overflow::Wrap) {
            if (moreButton_ && moreButton_->isVisible()) moreButton_->SetVisible(false);

            std::vector<TbPlaced> cur;
            std::vector<std::vector<TbPlaced>> rows;
            float curW = 0.0f, curH = 0.0f;

            auto trimTrailingSeparators = [&](std::vector<TbPlaced>& row) {
                while (!row.empty() && isSeparator(row.back().w)) {
                    setOverflowHidden(row.back().w, true);
                    row.pop_back();
                }
            };

            for (Widget* c : children()) {
                if (!c || c == moreButton_) continue;
                if (!c->isVisible() && !isOverflowHidden(c)) continue;

                const Margin& m = c->margin();
                const float ww = std::max(0.0f, c->width());
                const float hh = std::max(0.0f, c->height());
                const float outer = ww + m.left + m.right;
                const bool sep = isSeparator(c);

                if (sep) {
                    if (cur.empty()) { setOverflowHidden(c, true); continue; }
                    if (curW + colGap + outer > availW + kFitEpsilon) {
                        setOverflowHidden(c, true);
                        continue;
                    }
                    setOverflowHidden(c, false);
                    curW += colGap + outer;
                    curH = std::max(curH, hh + m.top + m.bottom);
                    cur.push_back({ c, ww, hh, m });
                    continue;
                }

                const float gap = cur.empty() ? 0.0f : colGap;
                if (!cur.empty() && curW + gap + outer > availW + kFitEpsilon) {
                    trimTrailingSeparators(cur);
                    rows.push_back(std::move(cur));
                    cur.clear();
                    curW = 0.0f;
                    curH = 0.0f;
                }

                setOverflowHidden(c, false);
                curW += (cur.empty() ? 0.0f : colGap) + outer;
                curH = std::max(curH, hh + m.top + m.bottom);
                cur.push_back({ c, ww, hh, m });
            }
            if (!cur.empty()) {
                trimTrailingSeparators(cur);
                rows.push_back(std::move(cur));
            }

            float y = contentTop();
            float maxRowW = 0.0f;
            for (const auto& row : rows) {
                float rowH = 0.0f;
                for (const TbPlaced& p : row)
                    rowH = std::max(rowH, p.hh + p.m.top + p.m.bottom);

                float rowW = 0.0f;
                float cx = contentLeft();
                for (std::size_t i = 0; i < row.size(); ++i) {
                    if (i > 0) cx += colGap;
                    const TbPlaced& p = row[i];
                    const AlignItems al = effectiveAlign(p.w);
                    const bool sep = isSeparator(p.w);

                    float childH = p.hh;
                    float iy = y + p.m.top;
                    if (sep || al == AlignItems::Stretch) {
                        childH = std::max(0.0f, rowH - p.m.top - p.m.bottom);
                        iy = y + p.m.top;
                    } else {
                        const float free = rowH - p.hh - p.m.top - p.m.bottom;
                        if (al == AlignItems::End)         iy = y + p.m.top + free;
                        else if (al == AlignItems::Center) iy = y + p.m.top + free * 0.5f;
                    }

                    const float px = cx + p.m.left;
                    LayoutAccess::SetActual(*p.w, p.ww, childH);
                    LayoutAccess::SetActualPosition(*p.w, px, iy);
                    cx = px + p.ww + p.m.right;
                    rowW = std::max(rowW, cx - contentLeft());
                }
                maxRowW = std::max(maxRowW, rowW);
                y += rowH + rowGap;
            }

            contentW_ = maxRowW;
            contentH_ = rows.empty() ? 0.0f : std::max(0.0f, y - contentTop() - rowGap);

            // Wrapping makes the toolbar height depend on its width: grow (or shrink back)
            // to fit the wrapped rows even if a fixed height was assigned before switching policy.
            if (!rows.empty()) {
                const float wantedH = contentH_ + padding().top + padding().bottom;
                if (std::fabs(height() - wantedH) > 0.5f)
                    SetHeight(wantedH);
            }
            return;
        }

        // ---- Overflow::More ----
        std::vector<Widget*> items;
        for (Widget* c : children()) {
            if (!c || c == moreButton_) continue;
            if (!c->isVisible() && !isOverflowHidden(c)) continue;
            items.push_back(c);
        }

        const float moreW = moreButton_ ? std::max(kMoreButtonW, moreButton_->width()) : kMoreButtonW;

        float totalW = 0.0f;
        int count = 0;
        for (Widget* c : items) {
            const Margin& m = c->margin();
            totalW += (count > 0 ? colGap : 0.0f)
                    + std::max(0.0f, c->width()) + m.left + m.right;
            ++count;
        }

        if (totalW <= availW + kFitEpsilon) {
            for (Widget* c : items) setOverflowHidden(c, false);
            if (moreButton_ && moreButton_->isVisible()) moreButton_->SetVisible(false);
            Panel::DoLayout();
            return;
        }

        std::vector<TbPlaced> chosen;
        float used = 0.0f;
        bool cut = false;
        for (Widget* c : items) {
            const Margin& m = c->margin();
            const float ww = std::max(0.0f, c->width());
            const float hh = std::max(0.0f, c->height());
            const float outer = ww + m.left + m.right;
            const bool sep = isSeparator(c);

            if (cut) {
                setOverflowHidden(c, true);
                continue;
            }
            const float gap = chosen.empty() ? 0.0f : colGap;
            if (sep) {
                if (chosen.empty()) { setOverflowHidden(c, true); continue; }
                const float need = used + gap + outer + colGap + moreW;
                if (need > availW + kFitEpsilon) { setOverflowHidden(c, true); continue; }
                setOverflowHidden(c, false);
                used += gap + outer;
                chosen.push_back({ c, ww, hh, m });
                continue;
            }
            const float need = used + gap + outer + colGap + moreW;
            if (need > availW + kFitEpsilon) {
                cut = true;
                setOverflowHidden(c, true);
                continue;
            }
            setOverflowHidden(c, false);
            used += gap + outer;
            chosen.push_back({ c, ww, hh, m });
        }
        while (!chosen.empty() && isSeparator(chosen.back().w)) {
            setOverflowHidden(chosen.back().w, true);
            chosen.pop_back();
        }

        float cx = contentLeft();
        float maxRowW = 0.0f;
        for (std::size_t i = 0; i < chosen.size(); ++i) {
            if (i > 0) cx += colGap;
            const TbPlaced& p = chosen[i];
            const AlignItems al = effectiveAlign(p.w);
            const bool sep = isSeparator(p.w);

            float childH = p.hh;
            float iy = contentTop() + p.m.top;
            if (sep || al == AlignItems::Stretch) {
                childH = std::max(0.0f, availH - p.m.top - p.m.bottom);
                iy = contentTop() + p.m.top;
            } else {
                const float free = availH - p.hh - p.m.top - p.m.bottom;
                if (al == AlignItems::End)         iy = contentTop() + p.m.top + free;
                else if (al == AlignItems::Center) iy = contentTop() + p.m.top + free * 0.5f;
            }

            const float px = cx + p.m.left;
            LayoutAccess::SetActual(*p.w, p.ww, childH);
            LayoutAccess::SetActualPosition(*p.w, px, iy);
            cx = px + p.ww + p.m.right;
            maxRowW = std::max(maxRowW, cx - contentLeft());
        }

        if (moreButton_) {
            if (!moreButton_->isVisible()) moreButton_->SetVisible(true);
            const float mw = std::max(0.0f, moreButton_->width());
            const float mh = std::max(0.0f, moreButton_->height());
            const float mx = contentLeft() + std::max(0.0f, availW - mw);
            const float free = availH - mh;
            const float my = contentTop() + free * 0.5f;
            LayoutAccess::SetActual(*moreButton_, mw, mh);
            LayoutAccess::SetActualPosition(*moreButton_, mx, my);
            maxRowW = std::max(maxRowW, (mx + mw) - contentLeft());
        }

        contentW_ = maxRowW;
        contentH_ = availH;
    }

    void ToolBar::openOverflowMenu() {
        Window* win = window();
        if (!win) return;

        static const char* kMenuName = "__zekit_toolbar_overflow_menu";
        MenuModal* menu = win->FindWidgetDeep<MenuModal>(kMenuName);
        if (!menu) {
            MenuModal& placed = win->AddWidget(MenuModal());
            placed.SetObjectName(kMenuName);
            menu = &placed;
        }

        std::vector<MenuItem> items;
        for (Widget* c : children()) {
            if (!c || c == moreButton_) continue;
            if (isSeparator(c)) continue;
            if (!isOverflowHidden(c)) continue;
            Button* b = dynamic_cast<Button*>(c);
            if (!b) continue;

            MenuItem it;
            it.text = b->Text();
            it.enabled = b->isEnabled();
            Button* bp = b;
            it.action = MenuAction([bp]() { if (bp) bp->Activate(); });
            items.push_back(std::move(it));
        }
        if (items.empty()) return;

        menu->SetItems(std::move(items));
        const float ax = moreButton_ ? moreButton_->x() : (x() + width());
        const float ay = moreButton_ ? (moreButton_->y() + moreButton_->height())
                                     : (y() + height());
        menu->OpenAt(ax, ay);
    }

}
