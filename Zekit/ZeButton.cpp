#include "pch.h"

#include <algorithm>

#include "include/ZeButton.h"
#include "include/Zekit.h"
#include "ZeFrameCollector.h"
#include "ZeDrawUtil.h"

namespace Kit {

    Button::Button(std::string text)
        : TextWidget(std::move(text)) {
        ApplyTheme(Themes::Light());

        SetFocusable(true);
        SetDefaultSize(160.0f, 36.0f);
    }

    void Button::SetOnPress(Action handler) {
        if (rejectIfMovedFrom(__func__)) return;
        onPress_ = std::move(handler);
    }

    void Button::SetOnPress(SelfAction handler) {
        if (rejectIfMovedFrom(__func__)) return;
        selfOnPress_ = std::move(handler);
    }

    void Button::SetOnRelease(Action handler) {
        if (rejectIfMovedFrom(__func__)) return;
        onRelease_ = std::move(handler);
    }

    void Button::SetOnRelease(SelfAction handler) {
        if (rejectIfMovedFrom(__func__)) return;
        selfOnRelease_ = std::move(handler);
    }

    void Button::SetOnClick(Action handler) {
        if (rejectIfMovedFrom(__func__)) return;
        onClick_ = std::move(handler);
    }

    void Button::SetOnClick(SelfAction handler) {
        if (rejectIfMovedFrom(__func__)) return;
        selfOnClick_ = std::move(handler);
    }

    bool Button::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        if (e.key == Key::Space || e.key == Key::Enter) {
            Activate();
            e.accept();
            return true;
        }
        return false;
    }

    void Button::Paint(FrameCollector& fc) const {
        // 焦点环：仅键盘导航时显示（showsFocusRing 已含窗口模态与主题开关）。
        // 外侧按主题 focusRing 的 width/offset/color 绘制，不再叠加白色内描边。
        const Theme& th = fc.GetTheme();
        const bool focused = !isPressed() && showsFocusRing(th);
        const float r = BoxWidget::resolveRadius(box_, th);
        if (focused) {
            const float expand = th.focusRing.width + std::max(0.0f, th.focusRing.offset);
            fc.AddRectUnclipped(x() - expand, y() - expand,
                width() + expand * 2.0f, height() + expand * 2.0f,
                FocusRingColor(th), r + expand);
        }
        BoxWidget::Paint(fc);
    }

    WidgetState Button::currentState() const {
        if (!isEnabled()) return WidgetState::Disabled;
        if (pressed_)  return WidgetState::Pressed;
        // Hover outranks Focused for buttons: Focused colors match Normal primary fill, so a
        // focused (e.g. modal default) button would otherwise lose its hover darkening.
        if (hovered_)  return WidgetState::Hover;
        if (hasFocus()) return WidgetState::Focused;
        return WidgetState::Normal;
    }

    void Button::Activate() {
        if (rejectIfMovedFrom(__func__)) return;
        onActivate();
    }

    void Button::onActivate() {
        if (!isEnabled()) return;
        // Copy callbacks before invoking: either may destroy this Button.
        WidgetHandle<Button> self(*this);
        {
            Action cb = onClick_;
            if (cb) cb();
        }
        if (!self) return;
        {
            SelfAction cb = selfOnClick_;
            if (cb) cb(*self);
        }
    }

    void Button::SetImage(std::string path) {
        if (rejectIfMovedFrom(__func__)) return;
        markStyled();
        iconPath_ = std::move(path);
        RequestWindowRedraw();
    }

    void Button::SetIconPosition(IconPosition pos) {
        if (rejectIfMovedFrom(__func__)) return;
        markStyled();
        iconPos_ = pos;
        RequestWindowRedraw();
    }

    void Button::SetIconSize(float w, float h) {
        if (rejectIfMovedFrom(__func__)) return;
        markStyled();
        iconW_ = (w > 0.0f) ? w : 0.0f;
        iconH_ = (h > 0.0f) ? h : 0.0f;
        RequestWindowRedraw();
    }

    void Button::SetIconSpacing(float gap) {
        if (rejectIfMovedFrom(__func__)) return;
        markStyled();
        iconGap_ = (gap > 0.0f) ? gap : 0.0f;
        RequestWindowRedraw();
    }

    void Button::SetIconDrawMode(BgImageDrawMode mode) {
        if (rejectIfMovedFrom(__func__)) return;
        markStyled();
        iconMode_ = mode;
        RequestWindowRedraw();
    }

    void Button::SetIconTint(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        markStyled();
        iconTint_ = c;
        RequestWindowRedraw();
    }

    bool Button::contentBlockSize(float& w, float& h) const {
        // Memoized per layout round: hintWidth() and hintHeight() both query the block
        // size, and text measuring is the dominant cost of a huge button list.
        const uint32_t ep = static_cast<uint32_t>(MeasureEpochNow());
        if (contentCacheEpoch_ != ep) {
            contentCacheEpoch_ = ep;
            contentCacheValid_ = false;
        }
        if (contentCacheValid_) {
            w = contentCacheW_;
            h = contentCacheH_;
            return contentCacheHas_;
        }
        const bool has = contentBlockSizeUncached(w, h);
        contentCacheW_ = w;
        contentCacheH_ = h;
        contentCacheHas_ = has;
        contentCacheValid_ = true;
        return has;
    }

    bool Button::contentBlockSizeUncached(float& w, float& h) const {
        const FontDesc& font = textStyle_.font;
        const float spacing = textStyle_.letterSpacing;

        bool hasText = !text_.empty();
        TextMetrics tm{};
        if (hasText) {
            if (Window* win = window()) {
                tm = win->MeasureText(text_, font, spacing);
                if (tm.width <= 0.0f && tm.height <= 0.0f) hasText = false;
            }
            else {
                hasText = false;
            }
        }

        bool hasIcon = !iconPath_.empty() && iconPos_ != IconPosition::None
            && iconW_ > 0.0f && iconH_ > 0.0f;

        if (!hasIcon && !hasText) { w = 0.0f; h = 0.0f; return false; }

        const bool vertical = hasIcon && hasText
            && (iconPos_ == IconPosition::Top || iconPos_ == IconPosition::Bottom);
        const float gap = (hasIcon && hasText) ? iconGap_ : 0.0f;

        const float mainIcon = vertical ? iconH_ : iconW_;
        const float mainText = vertical ? tm.height : tm.width;
        const float crossIcon = vertical ? iconW_ : iconH_;
        const float crossText = vertical ? tm.width : tm.height;

        const float mainTotal = (hasIcon && hasText) ? (mainIcon + gap + mainText)
            : (hasIcon ? mainIcon : mainText);
        const float crossTotal = std::max(crossIcon, crossText);

        w = vertical ? crossTotal : mainTotal;
        h = vertical ? mainTotal : crossTotal;
        return true;
    }

    float Button::naturalHintWidth() const {
        float bw = 0.0f, bh = 0.0f;
        if (!contentBlockSize(bw, bh)) return 0.0f;

        return bw + box_.padding.left + box_.padding.right
                  + box_.border.width[1] + box_.border.width[3];
    }

    float Button::naturalContentWidth() const {
        float bw = 0.0f, bh = 0.0f;
        if (!contentBlockSize(bw, bh)) return 0.0f;
        return bw;
    }

    float Button::hintWidth() const {
        if (prefWidth() > 0.0f) return prefWidth();
        const float natural = naturalHintWidth();
        return (natural > 0.0f) ? natural : Widget::hintWidth();
    }

    float Button::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();

        float bw = 0.0f, bh = 0.0f;
        if (!contentBlockSize(bw, bh)) return Widget::hintHeight();

        return bh + box_.padding.top + box_.padding.bottom
                  + box_.border.width[0] + box_.border.width[2];
    }

    void Button::paintContent(FrameCollector& fc) const {
        const ColorSet cs = resolvedTextColors(currentState());
        const FontDesc& font = textStyle_.font;

        float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
        contentRect(cx, cy, cw, ch);
        if (cw <= 0.0f || ch <= 0.0f) return;

        bool hasIcon = !iconPath_.empty() && iconPos_ != IconPosition::None;
        float iw = 0.0f, ih = 0.0f;
        if (hasIcon) {
            if (fc.ImageSize(iconPath_, iw, ih)) {
                if (iconW_ > 0.0f && iconH_ > 0.0f) {
                    iw = iconW_;
                    ih = iconH_;
                }
            }
            else {
                hasIcon = false;
            }
        }

        const float spacing = textStyle_.letterSpacing;
        bool hasText = !text_.empty();
        TextMetrics tm{};
        if (hasText) {
            tm = fc.MeasureText(text_, font, spacing);
            if (tm.width <= 0.0f && tm.height <= 0.0f) hasText = false;
        }

        if (!hasIcon && !hasText) return;

        // 文本宽度不足时统一走"保留头部 + 尾部省略号"：
        // 图标与文本横向排布时先从可用宽度里扣掉图标宽度与间距；
        // 图标在上/下（纵向）时文本独占内容区宽度。截断后再参与整体对齐/居中，
        // 因此不会出现原来居中偏移为负把首字推到内容区之外的问题。
        std::string shown = text_;
        if (hasText) {
            const bool verticalText = hasIcon
                && (iconPos_ == IconPosition::Top || iconPos_ == IconPosition::Bottom);
            const float gapText = hasIcon ? iconGap_ : 0.0f;
            const float textAvail = verticalText
                ? cw
                : (hasIcon ? std::max(0.0f, cw - iw - gapText) : cw);
            if (tm.width > textAvail) {
                shown = ellipsizeLine(fc, text_, font, textAvail);
                if (shown.empty()) {
                    hasText = false;
                    tm = TextMetrics{};
                }
                else {
                    tm = fc.MeasureText(shown, font, spacing);
                }
            }
        }

        if (!hasIcon && !hasText) return;

        const bool  vertical = hasIcon && hasText
            && (iconPos_ == IconPosition::Top || iconPos_ == IconPosition::Bottom);
        const float gap = (hasIcon && hasText) ? iconGap_ : 0.0f;

        const float mainIcon = vertical ? ih : iw;
        const float mainText = vertical ? tm.height : tm.width;
        const float crossIcon = vertical ? iw : ih;
        const float crossText = vertical ? tm.width : tm.height;

        const float mainTotal = (hasIcon && hasText) ? (mainIcon + gap + mainText)
            : (hasIcon ? mainIcon : mainText);
        const float crossTotal = std::max(crossIcon, crossText);

        float blockX = 0.0f, blockY = 0.0f;
        if (vertical) {
            blockX = cx + alignOffsetX(textStyle_.hAlign, cw - crossTotal);
            blockY = cy + alignOffsetY(textStyle_.vAlign, ch - mainTotal);
        }
        else {
            blockX = cx + alignOffsetX(textStyle_.hAlign, cw - mainTotal);
            blockY = cy + alignOffsetY(textStyle_.vAlign, ch - crossTotal);
        }

        float iconX = 0.0f, iconY = 0.0f, textX = 0.0f, textTop = 0.0f;
        if (hasIcon && hasText) {
            switch (iconPos_) {
            case IconPosition::Left:
                iconX = blockX;
                iconY = blockY + (crossTotal - ih) * 0.5f;
                textX = blockX + iw + gap;
                textTop = blockY + (crossTotal - tm.height) * 0.5f;
                break;
            case IconPosition::Right:
                textX = blockX;
                textTop = blockY + (crossTotal - tm.height) * 0.5f;
                iconX = blockX + tm.width + gap;
                iconY = blockY + (crossTotal - ih) * 0.5f;
                break;
            case IconPosition::Top:
                iconX = blockX + (crossTotal - iw) * 0.5f;
                iconY = blockY;
                textX = blockX + (crossTotal - tm.width) * 0.5f;
                textTop = blockY + ih + gap;
                break;
            case IconPosition::Bottom:
                textX = blockX + (crossTotal - tm.width) * 0.5f;
                textTop = blockY;
                iconX = blockX + (crossTotal - iw) * 0.5f;
                iconY = blockY + tm.height + gap;
                break;
            case IconPosition::None:
                break;
            }
        }
        else if (hasIcon) {
            iconX = blockX;
            iconY = blockY;
        }
        else {
            textX = blockX;
            textTop = blockY;
        }

        if (hasIcon) {
            Color4f tint = iconTint_;
            tint.a *= box_.opacity;
            fc.AddImage(iconPath_, iconX, iconY, iw, ih, iconMode_,
                BgImageHAlign::Center, BgImageVAlign::Middle, tint);
        }

        if (hasText) {
            // 文本绘制裁剪到内容区，保证任何情况下都不越出控件 rect。
            fc.PushClip(cx, cy, cw, ch);
            paintTextAt(fc, shown, textX, textTop, tm, cs);
            fc.PopClip();
        }
    }

    bool Button::OnMousePress(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (e.button != MouseButton::Left) return false;
        pressed_ = true;
        WidgetHandle<Button> self(*this);
        {
            Action cb = onPress_;
            if (cb) cb();
        }
        if (!self) return true;
        {
            SelfAction cb = selfOnPress_;
            if (cb) cb(*self);
        }
        return true;
    }

    bool Button::OnMouseRelease(MouseEvent& e) {
        if (e.button != MouseButton::Left) return false;
        const bool wasPressed = pressed_;
        pressed_ = false;

        if (!wasPressed) return false;

        WidgetHandle<Button> self(*this);
        {
            Action cb = onRelease_;
            if (cb) cb();
        }
        if (!self) return true;
        {
            SelfAction cb = selfOnRelease_;
            if (cb) cb(*self);
        }
        if (!self) return true;
        self->Activate();
        return true;
    }

}
