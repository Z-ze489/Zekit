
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
                    w = win->MeasureText(Text(), textStyle_.font).width;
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
                std::string shown = Text();
                TextMetrics tm = fc.MeasureText(shown, font);
                if (tm.width <= 0.0f) return;

                bool clipPushed = false;
                if (tm.width > cw) {
                    if (overflow_ == TextOverflow::Ellipsis) {
                        shown = drawutil::Ellipsize(fc, shown, font, cw);
                    }
                    else {
                        // Hard clip to the row's text rect so padding stays ink-free.
                        fc.PushClip(x() + padLeft_ + lead, y(), cw, h);
                        clipPushed = true;
                    }
                    tm = fc.MeasureText(shown, font);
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
            static_cast<ListViewRow*>(rows_[i])->SetSelected(static_cast<int>(i) == selected_);
    }

    void ListView::SetSelectedIndex(int index) {
        if (rejectIfMovedFrom(__func__)) return;
        if (index < -1 || index >= static_cast<int>(items_.size())) index = -1;
        if (index == selected_) return;
        selected_ = index;
        syncRowSelection();
        if (index >= 0) ensureVisible(index);
        RequestWindowRedraw();
        RequestWindowRedraw();
    }

    const std::string& ListView::selectedText() const {
        static const std::string kEmpty;
        if (selected_ < 0 || selected_ >= static_cast<int>(items_.size())) return kEmpty;
        return items_[static_cast<std::size_t>(selected_)];
    }

    void ListView::selectByUser(int index) {
        if (index < 0 || index >= static_cast<int>(items_.size())) return;
        if (index == selected_) {
            ensureVisible(index);
            return;
        }
        selected_ = index;
        syncRowSelection();
        ensureVisible(index);
        RequestWindowRedraw();
        notifySelection(index);
    }

    void ListView::notifySelection(int index) {
        if (onSel_) onSel_(*this, index);
        if (onSelSelf_) onSelSelf_(*this);
    }

    void ListView::notifyActivated(int index) {
        if (onAct_) onAct_(*this, index);
        if (onActSelf_) onActSelf_(*this);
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

        selectByUser(was);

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

        const float viewTop = y() + padding().top;
        const float viewH = contentAvailableH();
        if (viewH <= 0.0f) return;

        const float top = r->y();
        const float bottom = top + rh;

        if (top < viewTop)
            SetScrollY(scrollY() - (viewTop - top));
        else if (bottom > viewTop + viewH)
            SetScrollY(scrollY() + (bottom - (viewTop + viewH)));
    }

    void ListView::Paint(FrameCollector& fc) const {
        drawutil::PaintBox(fc, x(), y(), width(), height(), radius_,
                           borderWidth_, borderColor_, background_);

        ScrollView::Paint(fc);

        if (isEnabled() && hasFocus()) {
            drawutil::PaintBox(fc, x(), y(), width(), height(), radius_,
                               2.0f, focusColor_, Color4f{ 0.0f, 0.0f, 0.0f, 0.0f });
        }
    }
}
