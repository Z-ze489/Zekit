/// @file ZeBoxWidget.h
/// @brief Box base class: holds BoxStyle and box setters, and paints shadow -> outline -> border+background -> paintContent.
/// Paint is not final;
/// derived classes may override it. OnMouseLeave cancels press. Keep implicit move: do not declare a destructor or copy.

#pragma once
#include "ZeWidget.h"
#include "ZeBoxStyle.h"
#include "ZeTheme.h"

namespace Kit {

    /// @brief Box base class: common ancestor of visible rectangle widgets.
    /// Widgets needing only a box (Panel/Card/Splitter) inherit directly;
    /// text widgets (Button/Label/Input) inherit TextWidget.
    /// Input lays out its content area itself by overriding paintContent or Paint.
    class BoxWidget : public Widget {
    public:
        BoxWidget() = default;

        // Interaction state: SetEnabled/isEnabled/disabled_ live in the base Widget.
        // SetEnabled is overridden here to also clear hover/press state.

        /// @brief Overrides the base class: also clears hover/press state when disabled (avoids stale fake highlight)
        void onSetEnabled(bool enabled) override;

        /// @brief Whether currently hovered (maintained by OnMouseEnter / OnMouseLeave)
        bool isHovered() const { return hovered_; }
        /// @brief Whether currently pressed (maintained by derived widgets, see class comment)
        bool isPressed() const { return pressed_; }

        // Style access: returns the underlying BoxStyle for direct modification.
        // Mutating it bypasses widget invalidation; call the widget's update method afterward.

        BoxStyle& box() {
            static BoxStyle rejected;
            if (rejectIfMovedFrom(__func__)) return rejected;
            // Direct mutation may change padding/border and therefore the measured size.
            notifyLayoutInputChanged();
            return box_;
        }
        const BoxStyle& box() const {
            static const BoxStyle rejected{};
            if (rejectIfMovedFrom(__func__)) return rejected;
            return box_;
        }

        // Colors (four states x two slots: background / border)
        // Only writes the specified state; for Focused/Loading use box().colors.get(WidgetState::Focused).
        // Text color and decoration line color are in TextWidget (holder of TextStyle).

        void SetBodyColor(const Color4f& c);            /// < background (normal); text is separate -- see TextWidget::SetColors
        void SetHoverBodyColor(const Color4f& c);       /// < background color (hover)
        void SetPressedBodyColor(const Color4f& c);     /// < background color (pressed)
        void SetDisabledBodyColor(const Color4f& c);    /// < background color (disabled)

        void SetBorderColor(const Color4f& c);          /// < border color (normal)
        void SetHoverBorderColor(const Color4f& c);     /// < border color (hover)
        void SetPressedBorderColor(const Color4f& c);   /// < border color (pressed)
        void SetDisabledBorderColor(const Color4f& c);  /// < border color (disabled)

        // Background image: stores only the path;
        // decoding, texture upload and caching are handled by the render layer (ZeImageStore).
        // SetBackgroundImage may be called before AddWidget, when no window or graphics context exists yet.
        // The image is drawn over the background color inside the border;

        /// @brief Sets the background image (empty string = clear)
        /// @param path image file path (PNG / JPG / BMP / TGA / DDS..., supported by the built-in decoder)
        /// @note Only records the path;
        /// actual loading happens at paint time in the render layer. Missing paths are skipped silently, error reported once on first load.
        void SetBackgroundImage(std::string path);

        /// @brief Clears the background image
        void ClearBackgroundImage();

        /// @brief Current background image path (empty = no background image)
        const std::string& backgroundImagePath() const { return box_.imagePath; }

        /// @brief Background image draw mode (Stretch / Fit / Fill / Tiled / Origin, default Stretch)
        void SetBackgroundDrawMode(BgImageDrawMode mode);

        /// @brief Background image alignment (only effective in Origin mode)
        void SetBackgroundAlign(BgImageHAlign hAlign, BgImageVAlign vAlign);

        /// @brief Background image tint, multiplied component-wise with the texture;
        /// white outputs as-is, can darken or colorize overall.
        void SetBackgroundTint(const Color4f& c);

        // Border / radius / padding

        /// @brief Sets border width (same on all four sides)
        void SetBorderWidth(float w);
        /// @brief Sets border width (top / right / bottom / left, same order as CSS border-width)
        void SetBorderWidth(float top, float right, float bottom, float left);
        /// @brief Sets border line style (solid / dashed / dotted / none)
        void SetBorderStyle(BorderStyle style);

        /// @brief Sets radius mode (preset level)
        void SetRadiusMode(RadiusMode mode);
        /// @brief Gives pixel radius directly (internally switches to RadiusMode::Custom)
        void SetRadius(float radius);
        /// @brief Custom corner radius (equivalent to SetRadius)
        void SetCustomRadius(float radius);

        /// @brief Sets padding on four sides (top / right / bottom / left, same order as CSS padding)
        /// @note Same order as the four-argument SetBorderWidth; not the field declaration order of the Padding struct.
        void SetPadding(float top, float right, float bottom, float left);
        /// @brief Sets padding (one value for horizontal / vertical each)
        void SetPadding(float horizontal, float vertical);
        /// @brief Sets the same padding on all four sides
        void SetPadding(float all);

        // Visual effects (shadow / outline / opacity / cursor).
        // Shadow and outline are off by default in BoxStyle, so these interfaces do not affect existing appearance;
        // they take effect only when explicitly enabled.

        /// @brief Sets all shadow parameters at once
        void SetShadow(bool enabled, const Color4f& color,
            float offsetX, float offsetY, float blur, float spread);
        void SetShadowEnabled(bool enabled);
        void SetShadowColor(const Color4f& c);
        void SetShadowOffset(float offsetX, float offsetY);
        void SetShadowBlur(float blur);
        void SetShadowSpread(float spread);

        /// @brief Sets all outline parameters at once
        void SetOutline(bool enabled, float width, const Color4f& color, float offset);
        void SetOutlineEnabled(bool enabled);
        void SetOutlineWidth(float width);
        void SetOutlineColor(const Color4f& c);
        void SetOutlineOffset(float offset);
        void SetOutlineStyle(BorderStyle style);

        /// @brief Sets overall opacity (0 = fully transparent, 1 = opaque)
        void SetOpacity(float opacity);

        /// @brief Current overall opacity (0..1); Widget::AnimateOpacity drives this value
        float opacity() const override;

        /// @brief Sets the cursor shape on mouse hover; inherited from `Widget::SetCursor`.
        /// @note Not redeclared here: the cursor is widget-level semantics, so `Widget` is the single source of truth.
        /// Old code `box.SetCursor(c)` still works (inherited) and now actually changes the cursor.

        // Theme injection (called by Window; users may also call it to override)

        /// @brief Re-injects box style from Theme, overwriting fields the user changed manually.
        /// @note Overrides Widget::ApplyTheme; defaults to the theme's button section, Label / Card override it.
        /// @note The background image group (imagePath / image / drawMode / hAlign / vAlign / tint) is preserved as-is on theme change.
        void ApplyTheme(const Theme& t) override;

        // Paint

        /// @brief Template method: shadow -> outline -> border+background -> content (clipped to padding box) -> paintContent
        /// @note Not final: widgets needing a different paint order can override it directly.
        /// @note Content clipping is a library-wide step, done in this function (see clipsContent).
        void Paint(FrameCollector& fc) const override;

        // Interaction events: pure state bookkeeping only; interaction semantics belong to derived widgets.

        /// @brief Mouse enter: sets hover state (not set when disabled)
        void OnMouseEnter() override;
        /// @brief Mouse leave: clears hover state and cancels press state; leaving cancels, returning does not restore.
        void OnMouseLeave() override;

    protected:
        void setAnimatedOpacity(float value) override;
        void setAnimatedColor(ColorTarget target, const Color4f& color) override;
        Color4f animatedColor(ColorTarget target) const override;

        // Questions the derived class must answer.

        /// @brief Content paint hook (empty by default; pure box widgets Panel / Card need no code)
        /// @note Output is clipped to the padding box by Paint;
        /// do not PushClip to enforce "no overflow". PushClip only tightens the outer clip.
        /// For drawing outside the box (overlay / focus ring), use paintOutline or ResetClip before push.
        virtual void paintContent(FrameCollector& fc) const;

        /// @brief Whether content is clipped to the padding box (widget rect minus border); default true.
        /// No widget currently overrides it;
        /// to draw outside the box use paintOutline (before clipping) or ResetClip, not this.
        /// @return true to clip content to the padding box.
        virtual bool clipsContent() const;

        /// @brief The interaction state to take color from (default priority: disabled > pressed > focus > hover > normal)
        /// Derived classes that introduce new states (e.g. checked) override it.
        virtual WidgetState currentState() const;

        /// @brief Which theme section this widget's default style comes from (box)
        /// @note Default `t.button.box`; Label overrides to `t.label.box`, Card overrides to `t.card.box`.
        virtual const BoxStyle& themeBox(const Theme& t) const;

        // Paint helpers (derived classes may reuse directly)

        /// @brief Gets the color for a state and folds in opacity (shared by paint stages)
        ColorSet resolvedColors(WidgetState s) const;

        /// @brief Converts the radiusMode enum to actual pixel radius (needs theme tokens, hence not member state)
        static float resolveRadius(const BoxStyle& box, const Theme& theme);

        /// @brief Shadow (bottom-most, painted first; rounded rect expanded by offset/spread)
        void paintShadow(FrameCollector& fc) const;

        /// @brief Outer outline; must be painted before the box so the box covers its inner half, reading as an "outer stroke"
        void paintOutline(FrameCollector& fc) const;

        /// @brief Border + background: border-color rounded rect underneath, background color inset by four-side widths, then background image on top.
        void paintBox(FrameCollector& fc) const;

        // State: disabled_ lives in the base Widget; derived classes maintain hover / press.

        bool hovered_ = false;    /// < hover state
        bool pressed_ = false;    /// < press state

        BoxStyle box_;            /// < box style (composes this widget's visuals)

        // ---- User-customization tracking (theme merge support) ----
        // Bits let BoxWidget::ApplyTheme restore user-set fields instead of
        // letting theme injection clobber them. Colors are tracked per
        // (state, slot): bit index = state*2 + slot, slot 0 = background,
        // slot 1 = border. Geometry fields are tracked as whole flags.
        unsigned boxColorMask_ = 0;
        bool radiusCustom_  = false;
        bool borderCustom_  = false;
        bool paddingCustom_ = false;
        bool opacityCustom_ = false;
    };

} // namespace Kit
