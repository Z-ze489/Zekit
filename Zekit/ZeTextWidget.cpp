#include "pch.h"

#include <algorithm>
#include <vector>

#include "include/ZeTextWidget.h"
#include "ZeFrameCollector.h"
#include "ZeDrawUtil.h"

namespace Kit {

    namespace {
        // Only short, same-length replacements are compared eagerly: measuring long text
        // on every setter costs more than the layout skip saves when no frame runs between.
        constexpr std::size_t kQuickTextMetricMaxBytes = 128;

        struct TextHintSnapshot {
            bool active = false;
            float w = 0.0f;
            float h = 0.0f;
        };

        TextHintSnapshot CaptureTextHintSnapshot(const TextWidget& w, bool quickCheckAllowed) {
            TextHintSnapshot s;
            if (quickCheckAllowed && w.window() != nullptr) {
                s.active = true;
                s.w = w.cachedHintWidth();
                s.h = w.cachedHintHeight();
            }
            return s;
        }

        bool TextHintUnchanged(const TextWidget& w, const TextHintSnapshot& s) {
            if (!s.active) return false;
            w.invalidateHintCache();
            const float nw = w.cachedHintWidth();
            const float nh = w.cachedHintHeight();
            return nw == s.w && nh == s.h && w.geometryMatchesHint(s.w, s.h);
        }
    }

    TextWidget::TextWidget(std::string text)
        : text_(std::move(text)) {
    }

    void TextWidget::SetText(const std::string& text) {
        if (rejectIfMovedFrom(__func__)) return;
        if (text_ == text) return;

        const bool quickCheck = text_.size() == text.size()
            && text.size() <= kQuickTextMetricMaxBytes;
        const TextHintSnapshot snap = CaptureTextHintSnapshot(*this, quickCheck);
        text_ = text;

        if (TextHintUnchanged(*this, snap)) {
            RequestWindowRedraw();
            return;
        }

        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    const std::string& TextWidget::Text() const {
        static const std::string kEmpty;
        if (rejectIfMovedFrom(__func__)) return kEmpty;
        return text_;
    }

    void TextWidget::SetTextAlign(TextHAlign h, TextVAlign v) {
        if (rejectIfMovedFrom(__func__)) return;
        alignCustom_ = true;
        savedHAlign_ = h;
        savedVAlign_ = v;
        textStyle_.hAlign = h;
        textStyle_.vAlign = v;
        RequestWindowRedraw();
    }

    void TextWidget::SetHorizontalAlign(TextHAlign h) {
        if (rejectIfMovedFrom(__func__)) return;
        alignCustom_ = true;
        savedHAlign_ = h;
        textStyle_.hAlign = h;
        RequestWindowRedraw();
    }

    void TextWidget::SetVerticalAlign(TextVAlign v) {
        if (rejectIfMovedFrom(__func__)) return;
        alignCustom_ = true;
        savedVAlign_ = v;
        textStyle_.vAlign = v;
        RequestWindowRedraw();
    }

    void TextWidget::SetTextDecoration(TextDecoration d) {
        if (rejectIfMovedFrom(__func__)) return;
        decorCustom_ = true;
        savedDecor_ = d;
        textStyle_.decoration = d;
        RequestWindowRedraw();
    }

    void TextWidget::SetLineHeight(float lineHeight) {
        if (rejectIfMovedFrom(__func__)) return;
        const TextHintSnapshot snap = CaptureTextHintSnapshot(
            *this, text_.size() <= kQuickTextMetricMaxBytes);
        lineHCustom_ = true;
        savedLineHeight_ = (lineHeight > 0.0f) ? lineHeight : 0.0f;
        textStyle_.lineHeight = savedLineHeight_;
        if (TextHintUnchanged(*this, snap)) {
            RequestWindowRedraw();
            return;
        }
        // L1：行高是 hint 测量的输入 → 推进布局轮使缓存失效
        BumpLayoutEpoch();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void TextWidget::SetLetterSpacing(float letterSpacing) {
        if (rejectIfMovedFrom(__func__)) return;
        const TextHintSnapshot snap = CaptureTextHintSnapshot(
            *this, text_.size() <= kQuickTextMetricMaxBytes);
        letterCustom_ = true;
        savedLetterSpacing_ = letterSpacing;
        textStyle_.letterSpacing = letterSpacing;
        if (TextHintUnchanged(*this, snap)) {
            RequestWindowRedraw();
            return;
        }
        // L1：字距是 hint 测量的输入 → 推进布局轮使缓存失效
        BumpLayoutEpoch();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void TextWidget::SetFontDesc(const FontDesc& font) {
        if (rejectIfMovedFrom(__func__)) return;
        const TextHintSnapshot snap = CaptureTextHintSnapshot(
            *this, text_.size() <= kQuickTextMetricMaxBytes);
        fontCustom_ = true;
        savedFont_ = font;
        textStyle_.font = font;
        if (TextHintUnchanged(*this, snap)) {
            RequestWindowRedraw();
            return;
        }
        // L1：字体是文本测量的输入 → 推进布局轮使缓存失效
        BumpLayoutEpoch();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void TextWidget::SetFontFile(std::string file) {
        if (rejectIfMovedFrom(__func__)) return;
        const TextHintSnapshot snap = CaptureTextHintSnapshot(
            *this, text_.size() <= kQuickTextMetricMaxBytes);
        FontDesc& f = editableFont();
        f.file = file;
        textStyle_.font.file = std::move(file);
        if (TextHintUnchanged(*this, snap)) {
            RequestWindowRedraw();
            return;
        }
        BumpLayoutEpoch();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void TextWidget::SetFontSize(unsigned int pixelSize) {
        if (rejectIfMovedFrom(__func__)) return;
        const TextHintSnapshot snap = CaptureTextHintSnapshot(
            *this, text_.size() <= kQuickTextMetricMaxBytes);
        const unsigned int px = (pixelSize > 0u) ? pixelSize : 1u;
        editableFont().pixelSize = px;
        textStyle_.font.pixelSize = px;
        if (TextHintUnchanged(*this, snap)) {
            RequestWindowRedraw();
            return;
        }
        BumpLayoutEpoch();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void TextWidget::SetFontWeight(unsigned short weight) {
        if (rejectIfMovedFrom(__func__)) return;
        const TextHintSnapshot snap = CaptureTextHintSnapshot(
            *this, text_.size() <= kQuickTextMetricMaxBytes);
        editableFont().weight = weight;
        textStyle_.font.weight = weight;
        if (TextHintUnchanged(*this, snap)) {
            RequestWindowRedraw();
            return;
        }
        BumpLayoutEpoch();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void TextWidget::SetItalic(bool italic) {
        if (rejectIfMovedFrom(__func__)) return;
        const TextHintSnapshot snap = CaptureTextHintSnapshot(
            *this, text_.size() <= kQuickTextMetricMaxBytes);
        editableFont().italic = italic;
        textStyle_.font.italic = italic;
        if (TextHintUnchanged(*this, snap)) {
            RequestWindowRedraw();
            return;
        }
        BumpLayoutEpoch();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void TextWidget::SetBold(bool bold) {
        if (rejectIfMovedFrom(__func__)) return;
        const TextHintSnapshot snap = CaptureTextHintSnapshot(
            *this, text_.size() <= kQuickTextMetricMaxBytes);
        editableFont().SetBold(bold);
        textStyle_.font.SetBold(bold);
        if (TextHintUnchanged(*this, snap)) {
            RequestWindowRedraw();
            return;
        }
        BumpLayoutEpoch();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void TextWidget::snapColors() {
        savedColors_ = textStyle_.colors;
        colorsCustom_ = true;
    }

    void TextWidget::SetTextColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        snapColors();
        textStyle_.colors.get(WidgetState::Normal).text = c;
        markStyled();
        RequestWindowRedraw();
    }
    void TextWidget::SetHoverTextColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        snapColors();
        textStyle_.colors.get(WidgetState::Hover).text = c;
        markStyled();
        RequestWindowRedraw();
    }
    void TextWidget::SetPressedTextColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        snapColors();
        textStyle_.colors.get(WidgetState::Pressed).text = c;
        markStyled();
        RequestWindowRedraw();
    }
    void TextWidget::SetDisabledTextColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        snapColors();
        textStyle_.colors.get(WidgetState::Disabled).text = c;
        markStyled();
        RequestWindowRedraw();
    }

    void TextWidget::SetDecorationColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        snapColors();
        textStyle_.colors.get(WidgetState::Normal).decoration = c;
        markStyled();
        RequestWindowRedraw();
    }
    void TextWidget::SetHoverDecorationColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        snapColors();
        textStyle_.colors.get(WidgetState::Hover).decoration = c;
        markStyled();
        RequestWindowRedraw();
    }
    void TextWidget::SetPressedDecorationColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        snapColors();
        textStyle_.colors.get(WidgetState::Pressed).decoration = c;
        markStyled();
        RequestWindowRedraw();
    }
    void TextWidget::SetDisabledDecorationColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        snapColors();
        textStyle_.colors.get(WidgetState::Disabled).decoration = c;
        markStyled();
        RequestWindowRedraw();
    }

    void TextWidget::SetColors(const Color4f& background, const Color4f& border, const Color4f& text) {
        if (rejectIfMovedFrom(__func__)) return;
        const WidgetState states[] = {
            WidgetState::Normal, WidgetState::Hover,
            WidgetState::Pressed, WidgetState::Disabled,
        };
        for (WidgetState s : states) {
            box_.colors.get(s).background = background;
            box_.colors.get(s).border = border;
            textStyle_.colors.get(s).text = text;
        }
        snapColors();
        markStyled();
        RequestWindowRedraw();
    }

    void TextWidget::SetStateColors(WidgetState state, const Color4f& background,
        const Color4f& border, const Color4f& text) {
        if (rejectIfMovedFrom(__func__)) return;
        box_.colors.get(state).background = background;
        box_.colors.get(state).border = border;
        textStyle_.colors.get(state).text = text;
        snapColors();
        markStyled();
        RequestWindowRedraw();
    }

    void TextWidget::setAnimatedColor(ColorTarget target, const Color4f& color) {
        if (rejectIfMovedFrom(__func__)) return;
        if (target != ColorTarget::Text) {
            BoxWidget::setAnimatedColor(target, color);
            return;
        }
        snapColors();
        textStyle_.colors.get(WidgetState::Normal).text = color;
        markStyled();
        InvalidatePaint();
    }

    Color4f TextWidget::animatedColor(ColorTarget target) const {
        if (target == ColorTarget::Text) {
            return textStyle_.colors.get(WidgetState::Normal).text;
        }
        return BoxWidget::animatedColor(target);
    }

    const TextStyle& TextWidget::themeText(const Theme& t) const { return t.button.text; }

    void TextWidget::ApplyTheme(const Theme& t) {
        if (rejectIfMovedFrom(__func__)) return;
        BoxWidget::ApplyTheme(t);

        TextStyle next = themeText(t);

        // Restore fields the caller explicitly set; everything else follows the theme.
        if (fontCustom_)       next.font = savedFont_;
        if (alignCustom_) {
            next.hAlign = savedHAlign_;
            next.vAlign = savedVAlign_;
        }
        if (decorCustom_)      next.decoration = savedDecor_;
        if (lineHCustom_)     next.lineHeight = savedLineHeight_;
        if (letterCustom_)     next.letterSpacing = savedLetterSpacing_;
        if (colorsCustom_)    next.colors = savedColors_;

        textStyle_ = std::move(next);
        invalidateHintCache();
    }

    void TextWidget::contentRect(float& ox, float& oy, float& ow, float& oh) const {
        ox = x() + box_.padding.left;
        oy = y() + box_.padding.top;
        ow = width() - box_.padding.left - box_.padding.right;
        oh = height() - box_.padding.top - box_.padding.bottom;
    }

    float TextWidget::alignOffsetX(TextHAlign a, float rest) {
        return drawutil::AlignOffsetX(a, rest);
    }

    float TextWidget::alignOffsetY(TextVAlign a, float rest) {
        return drawutil::AlignOffsetY(a, rest);
    }

    ColorSet TextWidget::resolvedTextColors(WidgetState s) const {
        ColorSet cs = textStyle_.colors.get(s);
        const float op = box_.opacity;
        if (op < 1.0f) {
            cs.text.a       *= op;
            cs.decoration.a *= op;
        }
        return cs;
    }

    void TextWidget::paintTextAt(FrameCollector& fc, std::string_view line,
        float x, float textTop, const TextMetrics& tm, const ColorSet& cs) const {
        if (line.empty()) return;
        if (tm.width <= 0.0f) return;

        const FontDesc& font = textStyle_.font;

        const float baseline = textTop + tm.ascent;
        const float spacing = textStyle_.letterSpacing;
        fc.AddText(line, font, x, baseline, cs.text, spacing);

        const TextDecoration dec = textStyle_.decoration;
        if (dec != TextDecoration::None) {
            const float thick = std::max(1.0f, font.pixelSize * 0.08f);
            float ly = 0.f;
            switch (dec) {
            case TextDecoration::Underline:   ly = baseline + tm.descent * 0.25f; break;
            case TextDecoration::LineThrough: ly = baseline - tm.ascent * 0.45f; break;
            case TextDecoration::Overline:    ly = baseline - tm.ascent - thick;  break;
            default: break;
            }
            fc.AddRect(x, ly, tm.width, thick, cs.decoration);
        }
    }

    void TextWidget::paintTextAt(FrameCollector& fc, float x, float textTop,
        const TextMetrics& tm, const ColorSet& cs) const {
        paintTextAt(fc, text_, x, textTop, tm, cs);
    }

    std::vector<std::size_t> TextWidget::Utf8Boundaries(std::string_view s) {
        return drawutil::Utf8Boundaries(s);
    }

    std::string TextWidget::ellipsizeLine(FrameCollector& fc, std::string_view line,
        const FontDesc& font, float avail) const {
        // 统一复用 ZeDrawUtil 的唯一截断实现（保留头部 + 实际字体度量省略号 + UTF-8 整字形边界）。
        return drawutil::Ellipsize(fc, line, font, avail, textStyle_.letterSpacing);
    }

    void TextWidget::paintContent(FrameCollector& fc) const {
        if (text_.empty()) return;

        const TextMetrics tm = fc.MeasureText(text_, textStyle_.font, textStyle_.letterSpacing);
        if (tm.width <= 0.0f) return;

        float cx = 0.f, cy = 0.f, cw = 0.f, ch = 0.f;
        contentRect(cx, cy, cw, ch);
        if (cw <= 0.0f || ch <= 0.0f) return;

        const ColorSet cs = resolvedTextColors(currentState());
        const float tx = cx + alignOffsetX(textStyle_.hAlign, cw - tm.width);
        const float ty = cy + alignOffsetY(textStyle_.vAlign, ch - tm.height);
        paintTextAt(fc, tx, ty, tm, cs);
    }
}
