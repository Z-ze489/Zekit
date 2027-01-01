
#include "pch.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "include/ZeListView.h"
#include "include/ZeIcon.h"
#include "ZeDrawUtil.h"
#include "include/ZeTextWidget.h"
#include "include/Zekit.h"

#include "ZeFrameCollector.h"
#include "ZeRoundedRectShape.h"

namespace Kit {

    namespace {
        constexpr float kRowPadX = 8.0f;
        constexpr float kIconSize = 16.0f;
        constexpr float kIconGap = 6.0f;

        long long NowMs() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        class ListViewRow : public TextWidget {
        public:
            explicit ListViewRow(std::string text) : TextWidget(std::move(text)) {
                SetPadding(kRowPadX, 0.0f);

                ApplyTheme(Themes::Light());
            }

            void SetSelected(bool on) {
                if (selected_ == on) return;
                selected_ = on;
                markStyled();
                RequestWindowRedraw();
            }

            void SetRowHeight(float h) {
                if (rowH_ == h) return;
                rowH_ = h;
                markStyled();
                RequestWindowRedraw();
            }

            void SetRowColors(const Color4f& hover, const Color4f& sel) {
                hoverColor_ = hover;
                selColor_ = sel;
                markStyled();
                RequestWindowRedraw();
            }

            void SetOverflow(TextOverflow mode) {
                if (overflow_ == mode) return;
                overflow_ = mode;
                RequestWindowRedraw();
            }

            void SetContentPaddingX(float left, float right) {
                padLeft_ = (left > 0.0f) ? left : 0.0f;
                padRight_ = (right > 0.0f) ? right : 0.0f;
                RequestWindowRedraw();
            }

            void SetRowIcon(IconGlyph g, const Color4f& color, float stroke) {
                if (icon_ == g && iconColor_ == color && iconStroke_ == stroke) return;
                icon_ = g;
                iconColor_ = color;
                iconStroke_ = stroke;
                markStyled();
                RequestWindowRedraw();
            }

            float hintWidth() const override {
                if (prefWidth() > 0.0f) return prefWidth();
                float w = 0.0f;
                if (Window* win = window())
                    w = win->MeasureText(Text(), textStyle_.font, textStyle_.letterSpacing).width;
                if (icon_ != IconGlyph::None) w += kIconSize + kIconGap;
                return w + kRowPadX * 2.0f;
            }

            float hintHeight() const override {
                if (prefHeight() > 0.0f) return prefHeight();
                return rowH_;
            }

        protected:
            const BoxStyle& themeBox(const Theme&) const override {
                static const BoxStyle kEmpty{};
                return kEmpty;
            }
            const TextStyle& themeText(const Theme& t) const override {
                return t.list.item;
            }

            void paintContent(FrameCollector& fc) const override {
                const float w = width();
                const float h = height();
                if (w <= 0.0f || h <= 0.0f) return;

                const Color4f bg = selected_ ? selColor_
                                 : (isHovered() ? hoverColor_ : Color4f{ 0, 0, 0, 0 });
                if (bg.a > 0.0f)
                    drawutil::PaintRoundedRect(fc, x(), y(), w, h, 0.0f, bg);

                const bool hasIcon = (icon_ != IconGlyph::None);
                if (hasIcon) {
                    DrawIconGlyph(fc, icon_, x() + padLeft_ + kIconSize * 0.5f, y() + h * 0.5f,
                        kIconSize * 0.86f, iconStroke_, iconColor_);
                }

                if (!hasIcon && overflow_ != TextOverflow::Ellipsis
                    && padLeft_ <= 0.0f && padRight_ <= 0.0f) {
                    TextWidget::paintContent(fc);
                    return;
                }
                if (Text().empty()) return;

                const float lead = hasIcon ? (kIconSize + kIconGap) : 0.0f;
                const float cw = w - padLeft_ - padRight_ - lead;
                if (cw <= 0.0f) return;

                const FontDesc& font = textStyle_.font;
                const float spacing = textStyle_.letterSpacing;
                std::string shown = Text();
                TextMetrics tm = fc.MeasureText(shown, font, spacing);
                if (tm.width <= 0.0f) return;

                bool clipPushed = false;
                if (tm.width > cw) {
                    if (overflow_ == TextOverflow::Ellipsis) {
                        shown = drawutil::Ellipsize(fc, shown, font, cw, spacing);
                    }
                    else {
                        // Hard clip to the row's text rect so padding stays ink-free.
                        fc.PushClip(x() + padLeft_ + lead, y(), cw, h);
                        clipPushed = true;
                    }
                    tm = fc.MeasureText(shown, font, spacing);
                }
                if (tm.width > 0.0f) {
                    const float tx = x() + padLeft_ + lead
                        + TextWidget::alignOffsetX(textStyle_.hAlign, cw - tm.width);
                    const float ty = y() + TextWidget::alignOffsetY(textStyle_.vAlign, h - tm.height);
                    const ColorSet cs = resolvedTextColors(currentState());
                    paintTextAt(fc, shown, tx, ty, tm, cs);
                }
                if (clipPushed) fc.PopClip();
            }

        private:
            bool    selected_ = false;
            float   rowH_ = 28.0f;
            TextOverflow overflow_ = TextOverflow::Clip;
            float   padLeft_ = 0.0f;
            float   padRight_ = 0.0f;
            Color4f hoverColor_{ 0, 0, 0, 0 };
            Color4f selColor_{ 0, 0, 0, 0 };
            IconGlyph icon_ = IconGlyph::None;
            Color4f iconColor_{ 0.0f, 0.0f, 0.0f, 1.0f };
            float iconStroke_ = 1.6f;
        };
    }

    ListView::ListView() {
        SetScrollDirection(ScrollDirection::Vertical);
        SetFocusable(true);
        SetAlign(AlignItems::Stretch);
        ApplyTheme(Themes::Light());
    }

    void ListView::SetItems(std::vector<std::string> items) {
        if (rejectIfMovedFrom(__func__)) return;
        items_ = std::move(items);
        itemIcons_.assign(items_.size(), IconGlyph::None);
        itemIconColors_.assign(items_.size(), Color4f{});
        itemIconColorSet_.assign(items_.size(), false);
        // Keep the selection consistent with the new item count.
        const int n = static_cast<int>(items_.size());
        std::vector<int> kept;
        for (int v : selectedList_)
            if (v >= 0 && v < n) kept.push_back(v);
        std::sort(kept.begin(), kept.end());
        kept.erase(std::unique(kept.begin(), kept.end()), kept.end());
        if (selected_ >= 0 && selected_ < n && !multiSelect_) kept = { selected_ };
        selectedList_ = std::move(kept);
        if (selected_ < 0 || selected_ >= n) selected_ = selectedList_.empty() ? -1 : selectedList_.front();
        if (selectedList_.empty() && selected_ >= 0) selectedList_ = { selected_ };
        rebuildRows();
        RequestWindowRedraw();
    }

    int ListView::AddItem(std::string text) {
        items_.push_back(std::move(text));
        itemIcons_.push_back(IconGlyph::None);
        itemIconColors_.push_back(Color4f{});
        itemIconColorSet_.push_back(false);
        rebuildRows();
        return static_cast<int>(items_.size()) - 1;
    }

    void ListView::Clear() {
        if (rejectIfMovedFrom(__func__)) return;
        items_.clear();
        itemIcons_.clear();
        itemIconColors_.clear();
        itemIconColorSet_.clear();
        selected_ = -1;
        selectedList_.clear();
        dropGap_ = -1;
        dropValid_ = false;
        rebuildRows();
    }

    const std::string& ListView::itemAt(std::size_t index) const {
        static const std::string kEmpty;
        return index < items_.size() ? items_[index] : kEmpty;
    }

    void ListView::SetItemIcon(std::size_t index, IconGlyph g) {
        if (rejectIfMovedFrom(__func__)) return;
        if (index >= items_.size()) return;
        if (itemIcons_.size() != items_.size()) {
            itemIcons_.resize(items_.size(), IconGlyph::None);
            itemIconColors_.resize(items_.size(), Color4f{});
            itemIconColorSet_.resize(items_.size(), false);
        }
        if (itemIcons_[index] == g) return;
        itemIcons_[index] = g;
        applyRowIcon(index);
        RequestWindowRedraw();
    }

    IconGlyph ListView::itemIcon(std::size_t index) const {
        return index < itemIcons_.size() ? itemIcons_[index] : IconGlyph::None;
    }

    void ListView::SetItemIconColor(std::size_t index, Color4f c) {
        if (rejectIfMovedFrom(__func__)) return;
        if (index >= items_.size()) return;
        if (itemIcons_.size() != items_.size()) {
            itemIcons_.resize(items_.size(), IconGlyph::None);
            itemIconColors_.resize(items_.size(), Color4f{});
            itemIconColorSet_.resize(items_.size(), false);
        }
        itemIconColors_[index] = c;
        itemIconColorSet_[index] = true;
        applyRowIcon(index);
        RequestWindowRedraw();
    }

    void ListView::ClearItemIconColor(std::size_t index) {
        if (rejectIfMovedFrom(__func__)) return;
        if (index >= items_.size()) return;
        if (itemIconColorSet_.size() != items_.size()) return;
        itemIconColorSet_[index] = false;
        applyRowIcon(index);
        RequestWindowRedraw();
    }

    void ListView::applyRowIcon(std::size_t index) {
        if (index >= rows_.size() || index >= itemIcons_.size()) return;
        const Color4f color = (index < itemIconColorSet_.size() && itemIconColorSet_[index])
            ? itemIconColors_[index] : iconColor_;
        static_cast<ListViewRow*>(rows_[index])->SetRowIcon(itemIcons_[index], color, iconStroke_);
    }

    void ListView::rebuildRows() {
        ClearChildren();
        rows_.clear();
        pressedRow_ = -1;
        lastClickRow_ = -1;

        if (itemIcons_.size() != items_.size()) itemIcons_.resize(items_.size(), IconGlyph::None);
        if (itemIconColors_.size() != items_.size()) itemIconColors_.resize(items_.size(), Color4f{});
        if (itemIconColorSet_.size() != items_.size()) itemIconColorSet_.resize(items_.size(), false);

        for (std::size_t i = 0; i < items_.size(); ++i) {
            ListViewRow row(items_[i]);
            row.SetRowHeight(itemHeight_);
            row.SetRowColors(itemHoverColor_, itemSelectedColor_);
            row.SetFontDesc(itemTextStyle_.font);
            row.SetTextColor(itemTextStyle_.colors.get(WidgetState::Normal).text);
            row.SetTextAlign(itemTextStyle_.hAlign, itemTextStyle_.vAlign);
            row.SetOverflow(itemOverflow_);
            row.SetContentPaddingX(itemPadLeft_, itemPadRight_);
            const Color4f ic = itemIconColorSet_[i] ? itemIconColors_[i] : iconColor_;
            row.SetRowIcon(itemIcons_[i], ic, iconStroke_);
            Widget& placed = AddChild(std::move(row));
            rows_.push_back(&placed);
        }

        if (selected_ >= static_cast<int>(items_.size())) selected_ = -1;
        syncRowSelection();
        Invalidate();

        RequestWindowRedraw();
    }

    void ListView::syncRowSelection() {
        for (std::size_t i = 0; i < rows_.size(); ++i)
            static_cast<ListViewRow*>(rows_[i])->SetSelected(isIndexSelected(static_cast<int>(i)));
    }

    bool ListView::isIndexSelected(int index) const {
        if (index < 0) return false;
        return std::find(selectedList_.begin(), selectedList_.end(), index) != selectedList_.end();
    }

    void ListView::SetSelectedIndex(int index) {
        if (rejectIfMovedFrom(__func__)) return;
        if (index < -1 || index >= static_cast<int>(items_.size())) index = -1;
        if (index == selected_ && selectedList_.size() == (index >= 0 ? 1u : 0u)) return;
        selected_ = index;
        selectedList_.clear();
        if (index >= 0) selectedList_.push_back(index);
        syncRowSelection();
        if (index >= 0) ensureVisible(index);
        RequestWindowRedraw();
    }

    void ListView::SetMultiSelect(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (multiSelect_ == on) return;
        multiSelect_ = on;
        if (!on) {
            selectedList_.clear();
            if (selected_ >= 0 && selected_ < static_cast<int>(items_.size()))
                selectedList_.push_back(selected_);
        } else if (selectedList_.empty() && selected_ >= 0) {
            selectedList_.push_back(selected_);
        }
        syncRowSelection();
        RequestWindowRedraw();
    }

    void ListView::SetSelectedIndices(std::vector<int> indices) {
        if (rejectIfMovedFrom(__func__)) return;
        const int n = static_cast<int>(items_.size());
        std::vector<int> cleaned;
        for (int v : indices)
            if (v >= 0 && v < n) cleaned.push_back(v);
        std::sort(cleaned.begin(), cleaned.end());
        cleaned.erase(std::unique(cleaned.begin(), cleaned.end()), cleaned.end());
        if (!multiSelect_ && cleaned.size() > 1) cleaned.resize(1);
        selectedList_ = std::move(cleaned);
        if (selectedList_.empty())
            selected_ = -1;
        else if (!isIndexSelected(selected_))
            selected_ = selectedList_.front();
        syncRowSelection();
        if (selected_ >= 0) ensureVisible(selected_);
        RequestWindowRedraw();
    }

    std::vector<int> ListView::selectedIndices() const {
        return selectedList_;
    }

    const std::string& ListView::selectedText() const {
        static const std::string kEmpty;
        if (selected_ < 0 || selected_ >= static_cast<int>(items_.size())) return kEmpty;
        return items_[static_cast<std::size_t>(selected_)];
    }

    void ListView::selectByUser(int index) {
        if (index < 0 || index >= static_cast<int>(items_.size())) return;
        if (index == selected_ && selectedList_.size() == 1) {
            ensureVisible(index);
            return;
        }
        selected_ = index;
        selectedList_.clear();
        selectedList_.push_back(index);
        syncRowSelection();
        ensureVisible(index);
        RequestWindowRedraw();
        notifySelection(index);
    }

    void ListView::notifySelection(int index) {
        WidgetHandle<ListView> self(*this);
        {
            auto cb = onSel_;
            if (cb) cb(*this, index);
        }
        if (!self) return;
        {
            auto cb = onSelSelf_;
            if (cb) cb(*self);
        }
    }

    void ListView::notifyActivated(int index) {
        WidgetHandle<ListView> self(*this);
        {
            auto cb = onAct_;
            if (cb) cb(*this, index);
        }
        if (!self) return;
        {
            auto cb = onActSelf_;
            if (cb) cb(*self);
        }
    }

    void ListView::SetItemHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        itemHeight_ = (h > 0.0f) ? h : 1.0f;
        for (Widget* r : rows_) static_cast<ListViewRow*>(r)->SetRowHeight(itemHeight_);
        Invalidate();
        RequestWindowRedraw();
    }

    void ListView::SetItemOverflow(TextOverflow mode) {
        if (rejectIfMovedFrom(__func__)) return;
        if (itemOverflow_ == mode) return;
        itemOverflow_ = mode;
        for (Widget* r : rows_) static_cast<ListViewRow*>(r)->SetOverflow(itemOverflow_);
        RequestWindowRedraw();
    }

    void ListView::SetItemPaddingX(float left, float right) {
        if (rejectIfMovedFrom(__func__)) return;
        const float l = (left > 0.0f) ? left : 0.0f;
        const float rr = (right > 0.0f) ? right : 0.0f;
        if (itemPadLeft_ == l && itemPadRight_ == rr) return;
        itemPadLeft_ = l;
        itemPadRight_ = rr;
        for (Widget* r : rows_)
            static_cast<ListViewRow*>(r)->SetContentPaddingX(itemPadLeft_, itemPadRight_);
        RequestWindowRedraw();
    }

    void ListView::SetItemHoverColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        itemHoverColor_ = c;
        for (Widget* r : rows_)
            static_cast<ListViewRow*>(r)->SetRowColors(itemHoverColor_, itemSelectedColor_);
        RequestWindowRedraw();
    }

    void ListView::SetItemSelectedColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        itemSelectedColor_ = c;
        for (Widget* r : rows_)
            static_cast<ListViewRow*>(r)->SetRowColors(itemHoverColor_, itemSelectedColor_);
        RequestWindowRedraw();
    }

    void ListView::SetBackground(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        background_ = c;
        markStyled();
        RequestWindowRedraw();
    }

    void ListView::SetBorder(float width, const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        borderWidth_ = (width > 0.0f) ? width : 0.0f;
        borderColor_ = c;
        SetPadding(borderWidth_, borderWidth_);
        markStyled();
        RequestWindowRedraw();
    }

    void ListView::SetRadius(float r) {
        if (rejectIfMovedFrom(__func__)) return;
        radius_ = (r > 0.0f) ? r : 0.0f;
        markStyled();
        RequestWindowRedraw();
    }

    void ListView::ApplyTheme(const Theme& t) {
        background_ = t.list.background;
        borderColor_ = t.list.borderColor;
        borderWidth_ = (t.list.borderWidth > 0.0f) ? t.list.borderWidth : 0.0f;
        radius_ = (t.list.radius > 0.0f) ? t.list.radius : 0.0f;
        itemHeight_ = (t.list.itemHeight > 0.0f) ? t.list.itemHeight : 28.0f;
        itemHoverColor_ = t.list.itemHoverColor;
        itemSelectedColor_ = t.list.itemSelectedColor;
        focusColor_ = t.primary;
        itemTextStyle_ = t.list.item;
        iconColor_ = t.icon.color;
        iconStroke_ = (t.icon.stroke > 0.0f) ? t.icon.stroke : 1.6f;

        SetPadding(borderWidth_, borderWidth_);

        for (std::size_t i = 0; i < rows_.size(); ++i) {
            auto* row = static_cast<ListViewRow*>(rows_[i]);
            row->SetRowHeight(itemHeight_);
            row->SetRowColors(itemHoverColor_, itemSelectedColor_);
            row->SetTextColor(itemTextStyle_.colors.get(WidgetState::Normal).text);
            row->SetFontDesc(itemTextStyle_.font);
            row->SetTextAlign(itemTextStyle_.hAlign, itemTextStyle_.vAlign);
            applyRowIcon(i);
        }
    }

    bool ListView::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        const int n = static_cast<int>(items_.size());
        if (n <= 0) return false;

        if (e.key == Key::Enter) {
            if (selected_ < 0 || selected_ >= n) return false;
            notifyActivated(selected_);
            e.accept();
            return true;
        }

        int target = selected_;
        switch (e.key) {
        case Key::DownArrow: target = (target < 0) ? 0 : target + 1; break;
        case Key::UpArrow:   target = (target < 0) ? n - 1 : target - 1; break;
        case Key::Home:      target = 0; break;
        case Key::End:       target = n - 1; break;
        default:
            return false;
        }

        selectByUser(std::clamp(target, 0, n - 1));
        e.accept();
        return true;
    }

    bool ListView::OnMousePress(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (ScrollView::OnMousePress(e)) return true;

        if (e.button != MouseButton::Left) return false;
        const int i = indexAtPoint(e.x, e.y);
        if (i < 0) return false;

        pressedRow_ = i;
        e.accept();
        return true;
    }

    bool ListView::OnMouseRelease(MouseEvent& e) {
        if (!isEnabled()) { pressedRow_ = -1; lastClickRow_ = -1; return ScrollView::OnMouseRelease(e); }
        if (pressedRow_ < 0) return ScrollView::OnMouseRelease(e);

        const int was = pressedRow_;
        pressedRow_ = -1;

        if (indexAtPoint(e.x, e.y) != was) {
            // Dragging off the pressed row cancels both the click and any pending double-click.
            lastClickRow_ = -1;
            e.accept();
            return true;
        }

        if (multiSelect_ && hasModifier(e.modifiers, KeyboardModifiers::Control)) {
            auto it = std::find(selectedList_.begin(), selectedList_.end(), was);
            if (it != selectedList_.end()) {
                selectedList_.erase(it);
                if (selected_ == was) selected_ = selectedList_.empty() ? -1 : selectedList_.front();
            } else {
                selectedList_.push_back(was);
                std::sort(selectedList_.begin(), selectedList_.end());
                selected_ = was;
            }
            syncRowSelection();
            ensureVisible(was);
            RequestWindowRedraw();
            notifySelection(selected_);
        } else if (multiSelect_ && hasModifier(e.modifiers, KeyboardModifiers::Shift)
                   && selected_ >= 0 && selected_ < static_cast<int>(items_.size())) {
            const int a = std::min(selected_, was), b = std::max(selected_, was);
            selectedList_.clear();
            for (int k = a; k <= b; ++k) selectedList_.push_back(k);
            selected_ = was;
            syncRowSelection();
            ensureVisible(was);
            RequestWindowRedraw();
            notifySelection(was);
        } else {
            selectByUser(was);
        }

        const long long now = NowMs();
        const bool dbl = lastClickRow_ == was
            && (now - lastClickMs_) <= 400
            && std::fabs(e.x - lastClickX_) <= 4.0f
            && std::fabs(e.y - lastClickY_) <= 4.0f;
        if (dbl) {
            lastClickRow_ = -1;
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

    int ListView::indexAtPoint(float px, float py) const {
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const Widget* r = rows_[i];
            const float w = r->width(), h = r->height();
            if (w <= 0.0f || h <= 0.0f) continue;
            if (px >= r->x() && px < r->x() + w && py >= r->y() && py < r->y() + h)
                return static_cast<int>(i);
        }
        return -1;
    }

    void ListView::ensureVisible(int index) {
        if (index < 0 || index >= static_cast<int>(rows_.size())) return;

        const Widget* r = rows_[index];
        const float rh = r->height();
        if (rh <= 0.0f) return;

        // Rows are laid out in unscrolled content coordinates: the visible band is the
        // viewport top shifted by the current scroll offset.
        const float viewTop = y() + padding().top + effectiveScrollY();
        const float viewH = contentAvailableH();
        if (viewH <= 0.0f) return;

        const float top = r->y();
        const float bottom = top + rh;

        if (top < viewTop)
            SetScrollY(scrollY() - (viewTop - top));
        else if (bottom > viewTop + viewH)
            SetScrollY(scrollY() + (bottom - (viewTop + viewH)));
    }

    // -------------------------------------------------------------------
    // Drag reorder / drop target
    // -------------------------------------------------------------------

    void ListView::SetReorderEnabled(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (reorderEnabled_ == on) return;
        reorderEnabled_ = on;
        dropGap_ = -1;
        dropValid_ = false;
        if (on) {
            SetDragEnabled(true);
            SetDropTypes({ "item" });
            SetDropIndicator(DropIndicator::NoneIndicator());
        } else {
            SetDragEnabled(false);
            SetDropEnabled(false);
        }
        RequestWindowRedraw();
    }

    void ListView::notifyReorder(int from, int to) {
        if (onReorder_) onReorder_(from, to);
        if (selfOnReorder_) selfOnReorder_(*this, from, to);
    }

    int ListView::insertionGapAt(float py) const {
        const int n = static_cast<int>(rows_.size());
        for (int i = 0; i < n; ++i) {
            const Widget* r = rows_[static_cast<std::size_t>(i)];
            if (!r || !r->isVisible()) continue;
            const float mid = r->y() + r->height() * 0.5f;
            if (py < mid) return i;
        }
        return n;
    }

    bool ListView::computeReorder(const std::vector<int>& indices, int gap,
        std::vector<int>& newOrder, int& toIndex) const {
        const int n = static_cast<int>(items_.size());
        if (n <= 0 || indices.empty()) return false;
        std::vector<int> sel = indices;
        std::sort(sel.begin(), sel.end());
        sel.erase(std::unique(sel.begin(), sel.end()), sel.end());
        for (int v : sel)
            if (v < 0 || v >= n) return false;
        if (gap < 0) gap = 0;
        if (gap > n) gap = n;

        auto isSel = [&](int v) {
            return std::binary_search(sel.begin(), sel.end(), v);
        };
        newOrder.clear();
        newOrder.reserve(static_cast<std::size_t>(n));
        int pos = 0;
        for (int i = 0; i < n; ++i) {
            if (isSel(i)) continue;
            if (i < gap) ++pos;
            newOrder.push_back(i);
        }
        newOrder.insert(newOrder.begin() + pos, sel.begin(), sel.end());
        bool changed = false;
        for (int i = 0; i < n; ++i)
            if (newOrder[static_cast<std::size_t>(i)] != i) { changed = true; break; }
        if (!changed) return false;
        toIndex = pos;
        return true;
    }

    void ListView::applyOrder(const std::vector<int>& newOrder,
        const std::vector<int>& movedIndices) {
        const std::size_t n = items_.size();
        if (newOrder.size() != n) return;
        std::vector<std::string> newItems;
        std::vector<IconGlyph> newIcons;
        std::vector<Color4f> newColors;
        std::vector<bool> newColorSet;
        newItems.reserve(n);
        newIcons.reserve(n);
        newColors.reserve(n);
        newColorSet.reserve(n);
        std::vector<int> newPos(n, -1);
        for (std::size_t k = 0; k < n; ++k) {
            const int oldIdx = newOrder[k];
            newPos[static_cast<std::size_t>(oldIdx)] = static_cast<int>(k);
            newItems.push_back(items_[static_cast<std::size_t>(oldIdx)]);
            newIcons.push_back(oldIdx < static_cast<int>(itemIcons_.size())
                ? itemIcons_[static_cast<std::size_t>(oldIdx)] : IconGlyph::None);
            newColors.push_back(oldIdx < static_cast<int>(itemIconColors_.size())
                ? itemIconColors_[static_cast<std::size_t>(oldIdx)] : Color4f{});
            newColorSet.push_back(oldIdx < static_cast<int>(itemIconColorSet_.size())
                ? itemIconColorSet_[static_cast<std::size_t>(oldIdx)] : false);
        }
        items_ = std::move(newItems);
        itemIcons_ = std::move(newIcons);
        itemIconColors_ = std::move(newColors);
        itemIconColorSet_ = std::move(newColorSet);

        std::vector<int> movedNew;
        for (int oldIdx : movedIndices) {
            if (oldIdx >= 0 && oldIdx < static_cast<int>(n))
                movedNew.push_back(newPos[static_cast<std::size_t>(oldIdx)]);
        }
        std::sort(movedNew.begin(), movedNew.end());
        movedNew.erase(std::unique(movedNew.begin(), movedNew.end()), movedNew.end());
        selectedList_ = movedNew;
        selected_ = selectedList_.empty() ? -1 : selectedList_.front();
        rebuildRows();
        if (selected_ >= 0) ensureVisible(selected_);
        RequestWindowRedraw();
    }

    DragPayload ListView::buildDragPayload(DragContext& ctx) {
        DragPayload p = Widget::buildDragPayload(ctx);
        if (!p.empty()) return p;
        if (!reorderEnabled_) return p;
        int primary = pressedRow_;
        if (primary < 0) primary = selected_;
        if (primary < 0 || primary >= static_cast<int>(items_.size())) return p;
        std::vector<int> idx;
        if (multiSelect_ && selectedList_.size() > 1 && isIndexSelected(primary)) {
            idx = selectedList_;
        } else {
            idx.push_back(primary);
        }
        p.type = "item";
        p.text = items_[static_cast<std::size_t>(primary)];
        p.itemIndices = std::move(idx);
        return p;
    }

    bool ListView::allowDragStartAt(float x, float y) const {
        if (!reorderEnabled_) return true;
        if (hitsScrollBar(x, y)) return false;
        return indexAtPoint(x, y) >= 0;
    }

    const Widget* ListView::dragPreviewWidgetFor(const DragContext& ctx) const {
        if (reorderEnabled_ && !ctx.payload.itemIndices.empty()) {
            const int idx = ctx.payload.itemIndices.front();
            if (idx >= 0 && idx < static_cast<int>(rows_.size()))
                return rows_[static_cast<std::size_t>(idx)];
        }
        return this;
    }

    void ListView::OnDragEnd(bool dropped) {
        (void)dropped;
        pressedRow_ = -1;
        dropGap_ = -1;
        dropValid_ = false;
        SetDropIndicator(DropIndicatorStyle::None);
    }

    bool ListView::updateReorderDrop(DragContext& ctx) {
        if (!reorderEnabled_ || ctx.source != this) {
            dropValid_ = false;
            dropGap_ = -1;
            SetDropIndicator(DropIndicatorStyle::None);
            ctx.reject();
            return false;
        }
        const auto& idx = ctx.payload.itemIndices;
        if (idx.empty()) {
            dropValid_ = false;
            SetDropIndicator(DropIndicatorStyle::None);
            ctx.reject();
            return false;
        }
        const int gap = insertionGapAt(ctx.y);
        std::vector<int> newOrder;
        int toIndex = -1;
        if (!computeReorder(idx, gap, newOrder, toIndex)) {
            dropValid_ = false;
            dropGap_ = -1;
            SetDropIndicator(DropIndicatorStyle::None);
            ctx.reject();
            return false;
        }
        dropGap_ = gap;
        dropValid_ = true;

        float lineY = y();
        if (rows_.empty()) {
            lineY = y() + padding().top;
        } else if (gap <= 0) {
            lineY = rows_.front()->y();
        } else if (gap >= static_cast<int>(rows_.size())) {
            const Widget* last = rows_.back();
            lineY = last->y() + last->height();
        } else {
            lineY = rows_[static_cast<std::size_t>(gap)]->y();
        }
        const float thickness = 2.0f;
        const Color4f color = focusColor_.a > 0.0f
            ? focusColor_ : Color4f(0.15f, 0.39f, 0.92f, 0.95f);
        SetDropIndicator(DropIndicator::LineRect(x() + 4.0f, lineY - thickness * 0.5f,
            std::max(0.0f, width() - 8.0f), 0.0f, color, thickness, false));

        ctx.effect = DropEffect::Move;
        ctx.accepted = true;
        return true;
    }

    bool ListView::OnDragEnter(DragContext& ctx) {
        if (rejectIfMovedFrom(__func__)) return false;
        if (!isEnabled()) { ctx.reject(); return false; }
        return updateReorderDrop(ctx);
    }

    bool ListView::OnDragOver(DragContext& ctx) {
        if (rejectIfMovedFrom(__func__)) return false;
        if (!isEnabled()) { ctx.reject(); return false; }
        return updateReorderDrop(ctx);
    }

    void ListView::OnDragLeave(DragContext& ctx) {
        (void)ctx;
        dropGap_ = -1;
        dropValid_ = false;
        SetDropIndicator(DropIndicatorStyle::None);
    }

    bool ListView::OnDrop(DragContext& ctx) {
        if (rejectIfMovedFrom(__func__)) return false;
        if (!reorderEnabled_ || ctx.source != this) {
            ctx.reject();
            return false;
        }
        const auto& idx = ctx.payload.itemIndices;
        if (!dropValid_ || dropGap_ < 0 || idx.empty()) {
            dropValid_ = false;
            dropGap_ = -1;
            SetDropIndicator(DropIndicatorStyle::None);
            ctx.reject();
            return false;
        }
        std::vector<int> newOrder;
        int toIndex = -1;
        if (!computeReorder(idx, dropGap_, newOrder, toIndex)) {
            dropValid_ = false;
            dropGap_ = -1;
            SetDropIndicator(DropIndicatorStyle::None);
            ctx.reject();
            return false;
        }
        std::vector<int> moved = idx;
        std::sort(moved.begin(), moved.end());
        moved.erase(std::unique(moved.begin(), moved.end()), moved.end());
        const int from = moved.front();
        const int to = toIndex;
        dropValid_ = false;
        dropGap_ = -1;
        SetDropIndicator(DropIndicatorStyle::None);
        applyOrder(newOrder, moved);
        notifyReorder(from, to);
        ctx.effect = DropEffect::Move;
        ctx.accepted = true;
        return true;
    }

    void ListView::Paint(FrameCollector& fc) const {
        drawutil::PaintBox(fc, x(), y(), width(), height(), radius_,
                           borderWidth_, borderColor_, background_);

        ScrollView::Paint(fc);

        if (showsFocusRing(fc.GetTheme())) {
            const Theme& th = fc.GetTheme();
            drawutil::PaintBox(fc, x(), y(), width(), height(), radius_,
                               th.focusRing.width, FocusRingColor(th),
                               Color4f{ 0.0f, 0.0f, 0.0f, 0.0f });
        }
    }
}
