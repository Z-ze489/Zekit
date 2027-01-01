/// @file ZeTextWidget.h
/// @brief Text base class: holds a TextStyle and paints one line of text in the content rect.
/// ApplyTheme overrides BoxWidget's version and also injects TextStyle; themeText() selects the section.

#pragma once
#include "ZeBoxWidget.h"
#include "ZeTextStyle.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Kit {

    /// @brief What to do when text does not fit the content rect; shared by Label, Input placeholder and TextArea lines.
    /// Does not involve automatic wrapping; wrapping is a separate layout policy awaiting the measurement protocol.
    /// All modes never draw outside the widget: BoxWidget::Paint clips to the padding box regardless of this enum.
    enum class TextOverflow {
        Visible,   /// < No ellipsis, no hard clip: text may exceed the content rect (keeps drawing up to the padding box, still within the widget border)
        Clip,      /// < Clips the part outside the content rect (hard clip, may cut a glyph in half)
        Ellipsis   /// < Truncates and appends "..." at the end (default)
    };

    /// @brief Text base class: box + single-line text layout capability
    /// Inheritance chain: Widget -> BoxWidget -> TextWidget -> concrete widget.
    /// Input inherits this class but lays out its content rect itself, overriding paintContent or Paint.
    class TextWidget : public BoxWidget {
    public:
        explicit TextWidget(std::string text = std::string());

        // Text content (data, not style).

        void SetText(const std::string& text);
        const std::string& Text() const;

        // Style access

        TextStyle& textStyle() {
            static TextStyle rejected;
            if (rejectIfMovedFrom(__func__)) return rejected;
            // Direct mutation may change the measured size; propagate like a setter.
            notifyLayoutInputChanged();
            return textStyle_;
        }
        const TextStyle& textStyle() const {
            static const TextStyle rejected{};
            if (rejectIfMovedFrom(__func__)) return rejected;
            return textStyle_;
        }

        // Text layout: alignment, decoration, line height, letter spacing.

        /// @brief Sets horizontal + vertical alignment at once (most common)
        void SetTextAlign(TextHAlign h, TextVAlign v = TextVAlign::Middle);
        /// @brief Sets horizontal alignment only (left / center / right)
        void SetHorizontalAlign(TextHAlign h);
        /// @brief Sets vertical alignment only (top / middle / bottom)
        void SetVerticalAlign(TextVAlign v);
        /// @brief Sets decoration line (underline / strikethrough / overline / none)
        void SetTextDecoration(TextDecoration d);
        /// @brief Sets line height (0 = follow font size automatically)
        void SetLineHeight(float lineHeight);
        /// @brief Sets letter spacing (0 = default; negative values tighten)
        void SetLetterSpacing(float letterSpacing);

        // Font (one interface per FontDesc field)
        // FontDesc is the font cache key: changing any field fetches/creates another font resource.

        /// @brief Replaces the whole font description (sets all four fields at once)
        void SetFontDesc(const FontDesc& font);
        /// @brief Sets the font file path (empty = use built-in default font)
        void SetFontFile(std::string file);
        /// @brief Sets the font size (pixels)
        void SetFontSize(unsigned int pixelSize);
        /// @brief Sets the font weight (100~900, see FontWeight constants)
        void SetFontWeight(unsigned short weight);
        /// @brief Sets italic
        void SetItalic(bool italic);
        /// @brief Sets bold (equivalent to SetFontWeight(bold ? 700 : 400))
        void SetBold(bool bold);

        // Colors: four states x two slots (text / decoration line).
        // The box's two slots (background / border) are in BoxWidget.

        void SetTextColor(const Color4f& c);            /// < Text color (normal)
        void SetHoverTextColor(const Color4f& c);       /// < Text color (hover)
        void SetPressedTextColor(const Color4f& c);     /// < Text color (pressed)
        void SetDisabledTextColor(const Color4f& c);    /// < Text color (disabled)

        void SetDecorationColor(const Color4f& c);          /// < Decoration line color (normal)
        void SetHoverDecorationColor(const Color4f& c);     /// < Decoration line color (hover)
        void SetPressedDecorationColor(const Color4f& c);   /// < Decoration line color (pressed)
        void SetDisabledDecorationColor(const Color4f& c);  /// < Decoration line color (disabled)

        // One-call color setup: sets box and text colors together.
        // Background/border (BoxStyle::colors) and text (TextStyle::colors) are independent;
        // setting only the body leaves text at its theme color.
        // These helpers set both at once.

        /// @brief Sets background / border / text for Normal, Hover, Pressed and Disabled together
        /// @note Focused and Loading are left untouched, so the focus ring and loading tint still come from the theme.
        void SetColors(const Color4f& background, const Color4f& border, const Color4f& text);

        /// @brief Sets background / border / text for a single state
        void SetStateColors(WidgetState state, const Color4f& background,
            const Color4f& border, const Color4f& text);

        // Theme injection

        /// @brief Re-injects box + text style from Theme; explicitly set font/color fields are restored.
        void ApplyTheme(const Theme& t) override;

    private:
        /// @brief Snapshot the current per-state colors before an override, so theme injection can restore them.
        void snapColors();

        /// @brief Sets one text-color slot explicitly (live style + saved copy) and records it
        ///        as user-customized, so theme injection restores only this slot;
        ///        every other state keeps following the injected theme.
        /// @param s          the widget state whose slot is set
        /// @param decoration false = text color slot, true = decoration line color slot
        /// @param c          the user color to pin
        void setCustomTextSlot(WidgetState s, bool decoration, const Color4f& c);

        /// @brief 若本次内容变化没有改变度量尺寸，只请求重绘并返回 true——调用方据此跳过布局通知。
        /// @param lengthUnchanged 调用方是否已确认“内容长度没变”（长文本换长文本时度量代价高于布局收益）
        bool skipLayoutIfMetricsUnchanged(bool lengthUnchanged);

    protected:
        void setAnimatedColor(ColorTarget target, const Color4f& color) override;
        Color4f animatedColor(ColorTarget target) const override;

        /// @brief Default content paint: draws one line of text in the content rect (aligned by hAlign/vAlign, including decoration line)
        /// @note Label uses this directly and needs no paint code;
        /// to lay out combinations like icon + text, override it (see Button::paintContent).
        void paintContent(FrameCollector& fc) const override;

        /// @brief Which section of the theme this widget's default text style comes from
        /// @note Default is t.button.text; Label overrides to t.label.text.
        virtual const TextStyle& themeText(const Theme& t) const;

        // Layout primitives (used by derived classes to compose content)

        /// @brief Content rect = widget rect minus padding
        /// @param x, y, w, h Output content rect (w/h may be <= 0, caller must check)
        void contentRect(float& x, float& y, float& w, float& h) const;

        /// @brief Returns the text color for a state (text / decoration line slots), with SetOpacity already folded in
        /// Painting text must use this function, not resolvedColors();
        /// the latter returns the box's copy, so text colors would be ignored.
        /// @return ColorSet from textStyle_.colors
        ColorSet resolvedTextColors(WidgetState s) const;

        /// @brief Horizontal alignment conversion: within remaining space rest, Left = 0 / Center = rest/2 / Right = rest
        static float alignOffsetX(TextHAlign a, float rest);
        /// @brief Vertical alignment conversion: within remaining space rest, Top = 0 / Middle = rest/2 / Bottom = rest
        static float alignOffsetY(TextVAlign a, float rest);

        /// @brief Draws one line of text + decoration line at (x, textTop); baseline = textTop + tm.ascent.
        /// @param tm Text size from the caller; do not recompute here.
        /// @param cs Color set with opacity already folded (uses .text / .decoration slots).
        /// Single line only, no wrapping; multi-line callers call this per line.
        void paintTextAt(FrameCollector& fc, float x, float textTop,
            const TextMetrics& tm, const ColorSet& cs) const;

        /// @brief Draws one line of the specified text (not member text_) -- used after multi-line layout / ellipsis truncation
        /// @param line Content to draw (caller guarantees a complete UTF-8 string)
        /// @param tm   Size of line (not the size of member text_)
        void paintTextAt(FrameCollector& fc, std::string_view line,
            float x, float textTop, const TextMetrics& tm, const ColorSet& cs) const;

        /// @brief Collects UTF-8 character boundary indices: 0, start of each character..., size()
        /// @note Per-character operations (ellipsis truncation / InputBox cursor movement and deletion) rely on it;
        /// splitting by byte would cut Chinese into half a character.
        static std::vector<std::size_t> Utf8Boundaries(std::string_view s);

        /// @brief Truncates a line to the available width and appends "..." (U+2026) at the end
        /// @param avail Available width (content rect width)
        /// @return Truncated string (including ellipsis); returns empty string if even the ellipsis does not fit
        /// Truncates only at character boundaries; trailing spaces are eaten (to avoid "abc ...").
        std::string ellipsizeLine(FrameCollector& fc, std::string_view line,
            const FontDesc& font, float avail) const;

        std::string text_;        /// < Text content
        TextStyle   textStyle_;   /// < Text style

        // Returns the override font, seeded from the current style on first edit so
        // changing one FontDesc field (bold/italic/size/...) never reverts the others
        // to a default-constructed FontDesc when ApplyTheme later restores the snapshot.
        FontDesc& editableFont() {
            if (!fontCustom_) {
                savedFont_ = textStyle_.font;
                fontCustom_ = true;
            }
            return savedFont_;
        }

        // ---- Manual override snapshots ----
        // Theme injection (ApplyTheme) copies the theme section wholesale;
        // fields explicitly set by the caller are snapshotted here and restored
        // afterward, so a custom font/color survives a theme switch / attach
        // injection instead of being reset to the theme value.
        bool             fontCustom_ = false;
        FontDesc         savedFont_;
        bool             alignCustom_ = false;
        TextHAlign       savedHAlign_ = TextHAlign::Center;
        TextVAlign       savedVAlign_ = TextVAlign::Middle;
        bool             decorCustom_ = false;
        TextDecoration   savedDecor_ = TextDecoration::None;
        bool             lineHCustom_ = false;
        float            savedLineHeight_ = 0.0f;
        bool             letterCustom_ = false;
        float            savedLetterSpacing_ = 0.0f;
        bool             colorsCustom_ = false;
        MultiStateColors savedColors_;
        /// @brief Bit per (state, slot) pair the user set explicitly:
        ///        bit = stateIndex * 2 + (0 = text, 1 = decoration).
        ///        ApplyTheme restores only these slots from savedColors_; the rest follow the theme.
        unsigned         colorsCustomMask_ = 0;
    };

} // namespace Kit
