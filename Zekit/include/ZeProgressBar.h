/// @file ZeProgressBar.h
/// @brief Progress bar: expresses "how much is done" as a filled track
/// Read-only by default;
/// only after SetDraggable(true) does it consume mouse events and call SetOnValueChanged (user interaction only, not programmatic SetValue).

#pragma once
#include "ZeBoxWidget.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <functional>
#include <string>

namespace Kit {

    /// @brief Progress bar orientation (fill growth direction)
    enum class ProgressOrientation {
        Horizontal,   /// < grows from left to right (default)
        Vertical      /// < grows from bottom to top
    };

    /// @brief Progress bar: track + proportionally filled foreground
    /// Inherits BoxWidget, not TextWidget: the bar body is the rectangle and text is an optional overlay (hidden by default).
    class ProgressBar : public BoxWidget {
    public:
        // Theme section patched by Kit::style<ProgressBar>;
        // declared by the widget so a type is never given a section it does not read.
        static ProgressStyle& StyleSlot(Theme& t) { return t.progress; }
        /// @brief Value change callback (with sender + new value)
        /// @note Same shape as `Slider::ValueChangedAction`: fires only on user interaction.
        using ValueChangedAction = std::function<void(Widget&, float)>;

        /// @brief Constructs the progress bar
        /// @note Default range 0 ~ 100, value 0, horizontal, no text; uses the built-in light theme's progress section.
        /// Theme is set here, not in the base constructor, because themeBox is virtual.
        ProgressBar();

        // Value / range

        /// @brief Sets the current value (clamped to `[min, max]`, invalid values treated as min)
        void SetValue(float value);
        /// @brief Current value
        float value() const { return value_; }

        /// @brief Sets the lower bound (swapped if > upper bound)
        void SetMin(float min);
        /// @brief Sets the upper bound (swapped if < lower bound)
        void SetMax(float max);
        /// @brief Sets the range at once (sorted automatically, guarantees min <= max)
        void SetRange(float min, float max);

        /// @brief Lower bound
        float min() const { return min_; }
        /// @brief Upper bound
        float max() const { return max_; }

        /// @brief Normalized progress `0 ~ 1` (returns 0 when the span is 0)
        /// @note Returns the currently displayed fill ratio; during animation this is the interpolated value, not the target.
        /// Use `value()` or `targetProgress()` for the target.
        float progress() const;

        /// @brief Sets progress directly as `[0,1]` (equivalent to `SetValue(min + k*(max-min))`)
        /// @param k normalized progress; values outside `[0,1]` are clamped
        void SetProgress(float k);

        // Indeterminate state (a moving highlight segment, no value mapping).

        /// @brief Turns indeterminate mode on / off (off by default)
        /// @param on true = a highlight segment sweeps along the track; false = back to determinate progress
        /// @note While indeterminate, SetValue keeps updating the numeric value but does not change the look,
        /// and the overlay text label is not drawn.
        void SetIndeterminate(bool on);
        /// @brief Whether it is currently in indeterminate mode (default false)
        bool isIndeterminate() const { return indeterminate_; }

        /// @brief Hides the widget; also pauses / resets the indeterminate clock
        void SetVisible(bool visible) {
            if (rejectIfMovedFrom(__func__)) return;
            if (!visible) indetLastMs_ = -1;
            Widget::SetVisible(visible);
        }

        // Drag bar (optional interaction; off by default, then identical to a read-only progress bar).
        // Fill is always bar length x progress with no thumb travel reserved, so at 0%/100% half the thumb is clipped at the edge.
        // Call SetDraggable before handling mouse input; when on, the bar consumes the mouse.

        /// @brief Turns dragging on / off (off by default)
        /// @param on true = draggable: consumes the mouse, enters the Tab chain, arrow keys fine-tune;
        /// false = read-only display
        /// @note Turning on calls SetFocusable(true) and sets a two-way arrow cursor; both are restored when turned off.
        void SetDraggable(bool on);

        /// @brief Whether it is currently a draggable progress bar (default false)
        bool draggable() const { return draggable_; }

        /// @brief Whether it is currently being dragged (pressed and not released)
        bool dragging() const { return dragging_; }

        /// @brief Sets the step (default `0` = continuous, no snapping)
        /// @param step drag / keyboard results snap to the nearest integer multiple of the step relative to `min`;
        /// `0` or negative = snapping off
        /// @note Programmatic `SetValue` also snaps; otherwise after "set 7, step 5" one drag jumps by 5.
        void SetStep(float step);
        /// @brief Current step (0 = continuous)
        float step() const { return step_; }

        /// @brief Registers the value change callback (fires only on user interaction: drag / arrow keys)
        /// @note Only one callback is kept (assignment replaces);
        /// pass `nullptr` to clear. Programmatic `SetValue` does not fire.
        void SetOnValueChanged(ValueChangedAction handler);
        /// @brief Current callback (may be null)
        const ValueChangedAction& onValueChanged() const { return onValueChanged_; }

        /// @brief Whether to paint the round thumb (default true; painted only when `draggable()` is true)
        /// Turning it off leaves the whole bar draggable with no visible handle.
        void SetShowThumb(bool show);
        /// @brief Whether the thumb is currently painted
        bool showThumb() const { return showThumb_; }

        /// @brief Thumb color (overrides the theme; defaults to thumbColor of the theme progress section)
        void SetThumbColor(const Color4f& c);
        /// @brief Current thumb color
        const Color4f& thumbColor() const { return thumbColor_; }

        /// @brief Thumb diameter (pixels; default 0 = derived automatically by the widget from the bar thickness)
        /// @param d `<= 0` restores automatic (automatic value = bar thickness - 4, minimum 8)
        void SetThumbSize(float d);
        /// @brief Current thumb diameter (0 = automatic)
        float thumbSize() const { return thumbSize_; }

        // Smooth animation ("silky loading process"), off by default so SetValue applies immediately;
        // call SetAnimated(true) to enable.
        // When on, SetValue sets a target and the displayed value eases toward it each frame, stopping once reached with no further wakeups.
        // Driven in paintContent by computing the next frame by time and calling RequestFrameWake.

        /// @brief Turns smooth animation on/off (off by default)
        /// @note Turning it off while animating jumps to the target value immediately.
        void SetAnimated(bool on);

        /// @brief Whether animation is currently on
        bool animated() const { return animated_; }

        /// @brief Sets the animation duration (milliseconds, default 220)
        /// @param ms total time to go from the current displayed value to the target value; too small is treated as 1ms
        void SetAnimationDuration(int ms);

        /// @brief Current animation duration (milliseconds)
        int animationDuration() const { return animMs_; }

        /// @brief Jumps to the target value immediately, skipping animation; does not change the "animation on" setting.
        void FinishAnimation();

        /// @brief Target value (the value finally reached when the animation ends; equals value() when animation is off)
        float targetValue() const { return target_; }

        /// @brief Target normalized progress `0 ~ 1`
        float targetProgress() const;

        /// @brief Whether the animation is still running
        bool animating() const { return animating_; }

        /// @brief Whether this widget needs the next frame right now (true while animating)
        /// @note Overrides `Widget::wantsAnimationFrame()`;
        /// under `DriveMode::OnDemand` it tells the host to keep scheduling frames until the slide finishes.
        /// In indeterminate mode it is true only while the widget is visible and the window is active.
        /// @return false once the slide finishes, so the host falls back to zero CPU.
        bool wantsAnimationFrame() const override;

        // Orientation

        /// @brief Sets the orientation (Horizontal left to right / Vertical bottom to top)
        void SetOrientation(ProgressOrientation o);
        /// @brief Current orientation
        ProgressOrientation orientation() const { return orientation_; }
        /// @brief Whether vertical
        bool isVertical() const { return orientation_ == ProgressOrientation::Vertical; }

        // Text (optional text overlaid on the bar)

        /// @brief Whether to show text on the bar (default false)
        /// Text is painted centered in the whole widget rectangle, not following the fill.
        /// SetShowText triggers RequestWindowRedraw().
        void SetShowText(bool show) {
            if (rejectIfMovedFrom(__func__)) return;
                showText_ = show;  RequestWindowRedraw();}        /// @brief Whether text is currently shown
        bool showText() const { return showText_; }

        /// @brief Custom text template (default `"{}%"`, shows the rounded percentage)
        /// @param fmt `{}` is replaced by the percentage integer;
        /// without `{}`, a `%` makes it a C-style format string (float argument), else shown as-is.
        /// @note With C-style syntax the specifier must be floating-point (`%f`/`%.1f`/`%g`);
        void SetTextFormat(std::string fmt);
        /// @brief Current text template
        const std::string& textFormat() const { return textFormat_; }

        /// @brief Text color (normal state; overrides the theme)
        void SetTextColor(const Color4f& c);
        /// @brief Current text color (normal state)
        const Color4f& textColor() const { return textColor_; }

        /// @brief Font of the overlaid text; only size and weight are used, no text layout is performed.
        void SetFontDesc(const FontDesc& font);
        /// @brief Current overlaid text font
        const FontDesc& fontDesc() const { return font_; }

        // Self-reported natural size (measurement protocol) required for VBox / FlowLayout;
        // must be implemented or the parent height collapses to 0.
        // hint gives the default bar size (160x20, same as SetDefaultSize); an explicit SetSize value always wins.
        // -------------------------------------------------------------------

        /// @brief Natural width = user value if set, otherwise 160 (default bar length) + padding + border
        float hintWidth() const override;

        /// @brief Natural height = user value if set, otherwise 20 (default bar height) + padding + border
        /// @note When vertical, length is on the height axis: natural height is 160 and natural width is 20.
        float hintHeight() const override;

        // Colors (track / fill; override the progress section of the theme)

        /// @brief Track background color (the whole bar base)
        void SetTrackColor(const Color4f& c);
        /// @brief Current track background color
        const Color4f& trackColor() const { return trackColor_; }

        /// @brief Foreground color of the filled part
        void SetFillColor(const Color4f& c);
        /// @brief Current fill color
        const Color4f& fillColor() const { return fillColor_; }

        // Theme injection

        /// @brief Re-injects style from the theme, overwriting colors changed manually via SetXxxColor.
        /// @note Overrides BoxWidget::ApplyTheme: injects the box as usual, then takes the track/fill/text colors and font size.
        void ApplyTheme(const Theme& t) override;

    protected:
        /// @brief Default box style takes the progress section of the theme (the track background color part)
        const BoxStyle& themeBox(const Theme& t) const override;

        /// @brief Paints: track (full bar) -> fill (proportional) -> thumb (when draggable) -> text (optional)
        /// @note Content is clipped to the padding box by `BoxWidget::Paint`, so no clipping is needed here.
        void paintContent(FrameCollector& fc) const override;

        // ---- Mouse / keyboard interaction (meaningful only after `SetDraggable(true)`) ----
        // Drag continuity relies on the Window's pointer capture: on press it remembers this widget, and subsequent
        // Move / Release are always routed back here (even if the pointer leaves the widget or the window).
        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseMove(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;
        /// @brief Arrow keys +/- step, Home/End jump to the ends.
        /// @note Requires focus first; focusable automatically when draggable.
        bool OnKeyPress(KeyEvent& e) override;

    private:
        /// @brief Converts the current value to a percentage `0 ~ 100` (for text formatting)
        float percent() const;

        /// @brief Advances the animation during rendering (eases the displayed value toward the target by time)
        /// @note Called every frame by paintContent; if still animating after returning, RequestFrameWake continues frames.
        void stepAnimation() const;

        /// @brief Advances the indeterminate sweep clock (only while visible and the window is active).
        void advanceIndeterminate() const;

        /// @brief Eased `[0,1]` sweep position for the current indeterminate elapsed time.
        float indeterminateEase() const;

        /// @brief Snaps to the nearest step (returns as-is when step_ <= 0; ticks counted relative to `min`)
        float snapToStep(float v) const;

        /// @brief Converts client-area coordinates to normalized progress 0~1; the only source of the drag mapping
        /// @param local offset on that axis relative to the window client area origin (same system as MouseEvent::x)
        /// @note No travel is reserved for the thumb: local maps to the full content area, so thumb center = fill edge.
        float posToProgress(float local) const;

        /// @brief Value-setting entry for user interaction: snap -> clamp -> update target/display -> callback
        /// @return whether the value actually changed (only then callback / repaint)
        bool setValueByUser(float v);

        /// @brief Notifies externally that "the value changed" (fires onValueChanged_)
        void notifyChanged();

        /// @brief Sets the cursor to the "draggable" look for the current orientation (back to arrow when dragging is off)
        void applyDragCursor();

        float min_ = 0.0f;                            /// < lower bound
        float max_ = 100.0f;                          /// < upper bound
        bool  indeterminate_ = false;                 /// < indeterminate sweep mode (off by default)
        mutable float     indetElapsedMs_ = 0.0f;     /// < accumulated active-only elapsed time (period 1.2s)
        mutable long long indetLastMs_ = -1;          /// < last active paint timestamp (-1 = not started / paused)
        /// Displayed value (during animation = interpolated). Marked mutable: the animation advances by time during
        /// rendering (inside the const paintContent) -- this is the library's existing form of "self-painted animation"
        /// (same as the ZeInputBox cursor blink: compute the next phase while painting and continue frames), not an
        /// external state change.
        mutable float value_ = 0.0f;
        float target_ = 0.0f;                         /// < target value (what SetValue sets)
        float step_ = 0.0f;                           /// < step (0 = continuous, no snapping)

        ProgressOrientation orientation_ = ProgressOrientation::Horizontal;

        // ---- Drag state ----
        bool draggable_ = false;                      /// < whether draggable (off by default: read-only display)
        bool dragging_ = false;                       /// < whether currently dragging
        bool showThumb_ = true;                       /// < whether to paint the thumb (effective only when draggable)
        float thumbSize_ = 0.0f;                      /// < thumb diameter (0 = automatic)

        bool        showText_ = false;                /// < whether to show text
        std::string textFormat_ = "{}%";              /// < text template

        // Animation state; mutable because it is advanced inside the const paintContent.
        bool  animated_ = false;                      /// < whether animation is on (off by default, keeps determinism)
        int   animMs_   = 220;                        /// < total animation duration (milliseconds)
        mutable bool animating_ = false;              /// < whether currently animating (rewritten during rendering)
        /// @brief Start value of the current animation + start time (steady_clock milliseconds)
        mutable float           animFrom_ = 0.0f;
        mutable long long       animStartMs_ = 0;

        Color4f trackColor_{ 0.0f, 0.0f, 0.0f, 0.0f };   /// < track background color
        Color4f fillColor_{ 0.0f, 0.0f, 0.0f, 0.0f };    /// < fill foreground color
        Color4f textColor_{ 0.0f, 0.0f, 0.0f, 1.0f };    /// < text color
        Color4f thumbColor_{ 1.0f, 1.0f, 1.0f, 1.0f };   /// < thumb background color
        FontDesc font_;                                   /// < overlaid text font (size / weight)

        /// Six-state thumb outline colors (brighter on hover/press);
        /// captured by ApplyTheme from `Theme::progress.thumb.colors`.
        MultiStateColors thumbBorderColors_;
        /// Thumb outline width (max width of the four theme thumb sides). 0 = no outline (solid circle).
        float thumbBorderWidth_ = 0.0f;

        ValueChangedAction onValueChanged_;           /// < value change callback (fires only on user interaction)
    };

} // namespace Kit
