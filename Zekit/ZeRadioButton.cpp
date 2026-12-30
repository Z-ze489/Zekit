
#include "pch.h"

#include <algorithm>
#include <cmath>

#include "include/ZeRadioButton.h"
#include "ZeDrawUtil.h"
#include "include/Zekit.h"

#include "ZeFrameCollector.h"
#include "ZeIndicatorPaint.h"
#include "ZeIndicatorMetric.h"

namespace Kit {

    namespace {
    }

    RadioButton::RadioButton(std::string text, bool selected) {
        ApplyTheme(Themes::Light());
        text_ = std::move(text);
        selected_ = selected;
        SetFocusable(true);
        SetDefaultSize(160.0f, 24.0f);
    }

    void RadioButton::SetSelected(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (on) {
            uncheckSiblings(*this);
        }
        if (selected_ == on) return;
        selected_ = on;
        markStyled();
        RequestWindowRedraw();
    }

    void RadioButton::SetGroup(std::string name) {
        if (rejectIfMovedFrom(__func__)) return;
        group_ = std::move(name);
        RequestWindowRedraw();
    }

    void RadioButton::uncheckSiblings(const Widget& self) {
        Widget* root = const_cast<Widget*>(&self);
        while (root->parent() != nullptr) root = root->parent();
        if (!root) return;

        root->VisitTree([&](Widget& node, int) {
            if (&node == &self) return;
            auto* rb = dynamic_cast<RadioButton*>(&node);
            if (!rb) return;
            if (rb->group() != group_) return;
            if (!rb->selected_) return;
            rb->selected_ = false;
            rb->markStyled();
            rb->RequestWindowRedraw();
        });
    }

    void RadioButton::Activate() {
        if (rejectIfMovedFrom(__func__)) return;
        onActivate();
    }

    void RadioButton::onActivate() {
        if (!isEnabled()) return;
        if (selected_) return;

        uncheckSiblings(*this);
        selected_ = true;
        markStyled();
        RequestWindowRedraw();

        WidgetHandle<RadioButton> self(*this);
        {
            auto cb = onSelected_;
            if (cb) cb(*this);
        }
        if (!self) return;
        {
            auto cb = onSelectedBool_;
            if (cb) cb(*self, true);
        }
    }

    void RadioButton::SetOnSelected(SelectedAction handler) {
        if (rejectIfMovedFrom(__func__)) return;
        onSelected_ = std::move(handler);
    }

    void RadioButton::SetOnSelected(std::function<void(Widget&, bool)> handler) {
        if (rejectIfMovedFrom(__func__)) return;
        onSelectedBool_ = std::move(handler);
    }

    void RadioButton::SetIndicatorSize(float size) {
        if (rejectIfMovedFrom(__func__)) return;
        indicatorSize_ = (size < 0.0f) ? 0.0f : size;
        markStyled();
        RequestWindowRedraw();
    }

    void RadioButton::SetIndicatorShape(IndicatorShape shape) {
        if (rejectIfMovedFrom(__func__)) return;
        if (shape_ == shape) return;
        shape_ = shape;
        markStyled();
        RequestWindowRedraw();
    }

    void RadioButton::SetMarkStyle(RadioMark mark) {
        if (rejectIfMovedFrom(__func__)) return;
        if (mark_ == mark) return;
        mark_ = mark;
        markStyled();
        RequestWindowRedraw();
    }

    void RadioButton::SetSpacing(float gap) {
        if (rejectIfMovedFrom(__func__)) return;
        spacing_ = (gap < 0.0f) ? 0.0f : gap;
        markStyled();
        RequestWindowRedraw();
    }

    void RadioButton::SetIndicatorColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
            indicatorColor_ = c; markStyled();   RequestWindowRedraw();}    void RadioButton::SetIndicatorBorderColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
            indicatorBorderColor_ = c; markStyled();   RequestWindowRedraw();}    void RadioButton::SetMarkColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
            markColor_ = c; markStyled();   RequestWindowRedraw();}
    float RadioButton::resolvedIndicatorSize() const {
        if (indicatorSize_ > 0.0f) return indicatorSize_;
        if (const Window* w = window()) {
            const TextMetrics tm = const_cast<Window*>(w)->MeasureText(text_, textStyle_.font);
            return detail::ResolveIndicatorSize(indicatorSize_, tm.height);
        }
        return detail::ResolveIndicatorSize(indicatorSize_, 0.0f);
    }

    float RadioButton::hintWidth() const {
        if (prefWidth() > 0.0f) return prefWidth();
        TextMetrics tm{};
        if (const Window* w = window())
            tm = const_cast<Window*>(w)->MeasureText(text_, textStyle_.font, textStyle_.letterSpacing);
        return detail::IndicatorHints(box_, resolvedIndicatorSize(), spacing_, tm).width;
    }

    float RadioButton::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();
        TextMetrics tm{};
        if (const Window* w = window())
            tm = const_cast<Window*>(w)->MeasureText(text_, textStyle_.font, textStyle_.letterSpacing);
        return detail::IndicatorHints(box_, resolvedIndicatorSize(), spacing_, tm).height;
    }

    void RadioButton::ApplyTheme(const Theme& t) {
        TextWidget::ApplyTheme(t);
        indicatorColor_       = t.checkbox.indicatorColor;
        indicatorBorderColor_ = t.checkbox.indicatorBorderColor;
        markColor_            = t.checkbox.markColor;
    }

    const BoxStyle& RadioButton::themeBox(const Theme& t) const {
        return t.checkbox.box;
    }

    const TextStyle& RadioButton::themeText(const Theme& t) const {
        return t.checkbox.text;
    }

    bool RadioButton::OnMousePress(MouseEvent& e) {
        return detail::IndicatorPress(*this, e, isEnabled(), pressed_);
    }

    bool RadioButton::OnMouseRelease(MouseEvent& e) {
        bool hit = false;
        if (!detail::IndicatorRelease(*this, e, isEnabled(), pressed_, hit)) return false;
        if (hit) Activate();
        return true;
    }

    bool RadioButton::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        if (e.key != Key::Space && e.key != Key::Enter) return false;

        Activate();
        e.accept();
        return true;
    }

    void RadioButton::paintContent(FrameCollector& fc) const {
        float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
        contentRect(cx, cy, cw, ch);
        if (cw <= 0.0f || ch <= 0.0f) return;

        const float ind = resolvedIndicatorSize();
        const float textH = [&] {
            if (text_.empty()) return 0.0f;
            const TextMetrics tm = fc.MeasureText(text_, textStyle_.font);
            return tm.height;
            }();

        const float rowH = std::max(ind, textH);
        const float rowTop = cy + (ch - rowH) * 0.5f;

        const float ix = cx;
        const float iy = rowTop + (rowH - ind) * 0.5f;

        const float bw = std::max(1.0f, ind * 0.10f);
        const WidgetState st = currentState();
        const bool enabled = isEnabled();

        Color4f accent = markColor_;
        if (!enabled) {
            accent.a *= 0.38f;
        } else if (st == WidgetState::Pressed) {
            accent = accent.darken(0.16f);
        } else if (st == WidgetState::Hover) {
            accent = accent.darken(0.10f);
        }

        Color4f fill = selected_ ? accent : indicatorColor_;
        Color4f border = selected_ ? Color4f{ 0.0f, 0.0f, 0.0f, 0.0f } : indicatorBorderColor_;
        if (!enabled) {
            if (selected_) fill.a *= 0.38f;
            else border = border.withAlpha(border.a * 0.45f);
        } else if (!selected_) {
            if (st == WidgetState::Pressed || st == WidgetState::Hover) border = accent;
        }

        // Focus ring: halo painted behind the indicator (theme focusRing color @ 30%),
        // keyboard navigation only so a mouse click never leaves it behind.
        const Theme& th = fc.GetTheme();
        if (showsFocusRing(th)) {
            const float halo = th.focusRing.width + 1.0f + std::max(0.0f, th.focusRing.offset);
            Color4f ring = FocusRingColor(th);
            ring.a *= 0.30f;
            indicator::PaintContainer(fc, shape_, ix - halo, iy - halo, ind + halo * 2.0f,
                ring, Color4f{ 0.0f, 0.0f, 0.0f, 0.0f }, 0.0f);
        }

        indicator::PaintContainer(fc, shape_, ix, iy, ind, fill, border, bw);

        if (selected_) {
            Color4f glyph = indicatorColor_;
            if (!enabled) glyph.a *= 0.75f;
            indicator::PaintRadioMark(fc, mark_, shape_, ix, iy, ind, glyph, glyph);
        }

        if (text_.empty()) return;

        const float textX = ix + ind + spacing_;
        // 文本可用宽度 = 内容区右边界 - 文本起点（扣掉指示器与间距）；
        // 宽度不足时复用共享的"保留头部 + 尾部省略号"截断，并按内容区裁剪绘制。
        const float textAvail = std::max(0.0f, (cx + cw) - textX);
        std::string shown = text_;
        const float spacing = textStyle_.letterSpacing;
        TextMetrics tm = fc.MeasureText(shown, textStyle_.font, spacing);
        if (tm.width > textAvail) {
            shown = ellipsizeLine(fc, text_, textStyle_.font, textAvail);
            if (shown.empty()) return;
            tm = fc.MeasureText(shown, textStyle_.font, spacing);
        }
        if (tm.width <= 0.0f && tm.height <= 0.0f) return;

        const float textTop = rowTop + (rowH - tm.height) * 0.5f;

        const ColorSet cs = resolvedTextColors(st);
        fc.PushClip(cx, cy, cw, ch);
        fc.AddText(shown, textStyle_.font, textX, textTop + tm.ascent, cs.text, spacing);
        fc.PopClip();
    }
}
