
#include "pch.h"

#include <algorithm>
#include <cmath>

#include "include/ZeCheckbox.h"
#include "ZeDrawUtil.h"
#include "include/Zekit.h"

#include "ZeFrameCollector.h"
#include "ZeIndicatorPaint.h"
#include "ZeIndicatorMetric.h"

namespace Kit {

    namespace {
    }

    Checkbox::Checkbox(std::string text, bool checked) {
        ApplyTheme(Themes::Light());

        text_ = std::move(text);
        state_ = checked ? CheckState::Checked : CheckState::Unchecked;

        SetFocusable(true);

        SetDefaultSize(160.0f, 24.0f);
    }

    void Checkbox::SetState(CheckState s) {
        if (rejectIfMovedFrom(__func__)) return;
        if (s == CheckState::Indeterminate && !triState_) s = CheckState::Unchecked;
        if (state_ == s) return;
        state_ = s;
        markStyled();
        RequestWindowRedraw();
    }

    void Checkbox::SetChecked(bool checked) {
        if (rejectIfMovedFrom(__func__)) return;
        SetState(checked ? CheckState::Checked : CheckState::Unchecked);
        RequestWindowRedraw();
    }

    void Checkbox::SetTriState(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        triState_ = on;
        if (!on && state_ == CheckState::Indeterminate) state_ = CheckState::Unchecked;
        markStyled();
        RequestWindowRedraw();
    }

    void Checkbox::Toggle() {
        if (rejectIfMovedFrom(__func__)) return;
        switch (state_) {
        case CheckState::Unchecked:     SetState(CheckState::Checked); break;
        case CheckState::Checked:       SetState(triState_ ? CheckState::Indeterminate
                                                           : CheckState::Unchecked); break;
        case CheckState::Indeterminate: SetState(CheckState::Unchecked); break;
        }
    }

    bool Checkbox::advanceState() {
        if (!isEnabled()) return false;

        const CheckState before = state_;
        switch (state_) {
        case CheckState::Unchecked:     SetState(CheckState::Checked); break;
        case CheckState::Checked:       SetState(triState_ ? CheckState::Indeterminate
                                                           : CheckState::Unchecked); break;
        case CheckState::Indeterminate: SetState(CheckState::Unchecked); break;
        }
        if (state_ == before) return false;

        notify();
        return true;
    }

    void Checkbox::Activate() {
        if (rejectIfMovedFrom(__func__)) return;
        onActivate();
    }

    void Checkbox::onActivate() {
        advanceState();
    }

    void Checkbox::SetOnToggled(ToggledAction handler) {
        if (rejectIfMovedFrom(__func__)) return;
        onToggled_ = std::move(handler);
    }

    void Checkbox::SetOnToggled(SelfAction handler) {
        if (rejectIfMovedFrom(__func__)) return;
        selfOnToggled_ = std::move(handler);
    }

    void Checkbox::SetOnStateChanged(std::function<void(Widget&, CheckState)> handler) {
        if (rejectIfMovedFrom(__func__)) return;
        onStateChanged_ = std::move(handler);
    }

    void Checkbox::notify() {
        const bool on = (state_ == CheckState::Checked);
        WidgetHandle<Checkbox> self(*this);
        {
            auto cb = onToggled_;
            if (cb) cb(*this, on);
        }
        if (!self) return;
        {
            auto cb = selfOnToggled_;
            if (cb) cb(*self);
        }
        if (!self) return;
        {
            auto cb = onStateChanged_;
            if (cb) cb(*self, self->state_);
        }
    }

    void Checkbox::SetIndicatorSize(float size) {
        if (rejectIfMovedFrom(__func__)) return;
        indicatorSize_ = (size < 0.0f) ? 0.0f : size;
        markStyled();
        RequestWindowRedraw();
    }

    void Checkbox::SetIndicatorShape(IndicatorShape shape) {
        if (rejectIfMovedFrom(__func__)) return;
        if (shape_ == shape) return;
        shape_ = shape;
        markStyled();
        RequestWindowRedraw();
    }

    void Checkbox::SetMarkStyle(CheckMark mark) {
        if (rejectIfMovedFrom(__func__)) return;
        if (mark_ == mark) return;
        mark_ = mark;
        markStyled();
        RequestWindowRedraw();
    }

    void Checkbox::SetSpacing(float gap) {
        if (rejectIfMovedFrom(__func__)) return;
        spacing_ = (gap < 0.0f) ? 0.0f : gap;
        markStyled();
        RequestWindowRedraw();
    }

    void Checkbox::SetIndicatorColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
            indicatorColor_ = c; markStyled();   RequestWindowRedraw();}    void Checkbox::SetIndicatorBorderColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
            indicatorBorderColor_ = c; markStyled();   RequestWindowRedraw();}    void Checkbox::SetMarkColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
            markColor_ = c; markStyled();   RequestWindowRedraw();}
    float Checkbox::resolvedIndicatorSize() const {
        if (indicatorSize_ > 0.0f) return indicatorSize_;
        if (const Window* w = window()) {
            const TextMetrics tm = const_cast<Window*>(w)->MeasureText(text_, textStyle_.font);
            return detail::ResolveIndicatorSize(indicatorSize_, tm.height);
        }
        return detail::ResolveIndicatorSize(indicatorSize_, 0.0f);
    }

    float Checkbox::hintWidth() const {
        if (prefWidth() > 0.0f) return prefWidth();
        TextMetrics tm{};
        if (const Window* w = window())
            tm = const_cast<Window*>(w)->MeasureText(text_, textStyle_.font, textStyle_.letterSpacing);
        return detail::IndicatorHints(box_, resolvedIndicatorSize(), spacing_, tm).width;
    }

    float Checkbox::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();
        TextMetrics tm{};
        if (const Window* w = window())
            tm = const_cast<Window*>(w)->MeasureText(text_, textStyle_.font, textStyle_.letterSpacing);
        return detail::IndicatorHints(box_, resolvedIndicatorSize(), spacing_, tm).height;
    }

    void Checkbox::ApplyTheme(const Theme& t) {
        TextWidget::ApplyTheme(t);

        indicatorColor_       = t.checkbox.indicatorColor;
        indicatorBorderColor_ = t.checkbox.indicatorBorderColor;
        markColor_            = t.checkbox.markColor;
    }

    const BoxStyle& Checkbox::themeBox(const Theme& t) const {
        return t.checkbox.box;
    }

    const TextStyle& Checkbox::themeText(const Theme& t) const {
        return t.checkbox.text;
    }

    bool Checkbox::OnMousePress(MouseEvent& e) {
        return detail::IndicatorPress(*this, e, isEnabled(), pressed_);
    }

    bool Checkbox::OnMouseRelease(MouseEvent& e) {
        bool hit = false;
        if (!detail::IndicatorRelease(*this, e, isEnabled(), pressed_, hit)) return false;
        if (hit) Activate();
        return true;
    }

    bool Checkbox::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        if (e.key != Key::Space && e.key != Key::Enter) return false;

        Activate();
        e.accept();
        return true;
    }

    void Checkbox::paintContent(FrameCollector& fc) const {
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

        const bool filled = (state_ != CheckState::Unchecked);
        const float bw = std::max(1.0f, ind * 0.10f);
        const WidgetState st = currentState();
        const bool enabled = isEnabled();

        // State-aware accent: hover/pressed darken the accent one/two steps (matching primaryHover /
        // primaryPress tokens); disabled fades it instead of leaving a fully saturated active box.
        Color4f accent = markColor_;
        if (!enabled) {
            accent.a *= 0.38f;
        } else if (st == WidgetState::Pressed) {
            accent = accent.darken(0.16f);
        } else if (st == WidgetState::Hover) {
            accent = accent.darken(0.10f);
        }

        Color4f fill = filled ? accent : indicatorColor_;
        Color4f border = filled ? Color4f{ 0.0f, 0.0f, 0.0f, 0.0f } : indicatorBorderColor_;
        if (!enabled) {
            if (filled) fill.a *= 0.38f;
            else border = border.withAlpha(border.a * 0.45f);
        } else if (!filled) {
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

        Color4f glyph = filled ? indicatorColor_ : accent;
        if (!enabled && filled) glyph.a *= 0.75f;
        if (state_ == CheckState::Checked) {
            indicator::PaintCheckMark(fc, mark_, ix, iy, ind, glyph);
        }
        else if (state_ == CheckState::Indeterminate) {
            indicator::PaintBar(fc, ix, iy, ind, glyph);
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
