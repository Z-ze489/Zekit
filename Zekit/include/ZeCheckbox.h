/// @file ZeCheckbox.h
/// @brief Checkbox: square indicator plus one-line label; click or Space toggles a persistent checked state.
/// SetOnToggled fires only on user input (click/Space), not on programmatic SetChecked, to prevent loops.
/// Overrides hintWidth/hintHeight; without them a layout parent collapses to zero height and the widget is invisible.

#pragma once
#include "ZeTextWidget.h"
#include "ZeSelfAction.h"
#include "ZeIndicator.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <functional>
#include <string>

namespace Kit {

    /// @brief Display state of the checkbox (tri-state)
    /// Defaults to Unchecked/Checked;
    /// Indeterminate joins the cycle only after SetTriState(true) and draws a bar instead of a tick.
    enum class CheckState {
        Unchecked,      /// < Unchecked (empty box)
        Checked,        /// < Checked (tick drawn inside the box)
        Indeterminate,  /// < Indeterminate (horizontal bar drawn inside the box; reachable only in tri-state mode)
        Partial = Indeterminate /// < TreeView tri-state alias for Indeterminate (some children checked, some not)
    };

    /// @brief Checkbox: square indicator + label text
    /// The label is the widget's own text (Text()/SetText()), so font size, color and alignment use the text-layer interfaces.
    /// paintContent() lays out indicator + spacing + text, draws the box, then overlays a tick when checked.
    class Checkbox : public TextWidget {
    public:
        // Theme section patched by Kit::style<Checkbox>;
        // declared by the widget so a type is never given a section it does not read.
        static CheckboxStyle& StyleSlot(Theme& t) { return t.checkbox; }
        /// @brief Constructs a checkbox
        /// @param checked Whether initially checked (default no)
        /// Uses the built-in light theme's checkbox section as default;
        /// themeBox/themeText are virtual, so this cannot run in the base constructor.
        explicit Checkbox(std::string text = std::string(), bool checked = false);

        // Checked state: unlike Button's transient pressed state, checked is persistent (click toggles, stays).
        // Stored in a separate checked_ field rather than reusing BoxWidget's pressed_ semantics.

        /// @brief Sets the checked state (program path, does not trigger callbacks)
        /// @param checked true = checked; false = unchecked
        /// @note In tri-state mode, calling this exits the indeterminate state.
        void SetChecked(bool checked);

        /// @brief Whether currently "checked" (returns false in indeterminate state -- use state() to distinguish)
        bool checked() const { return state_ == CheckState::Checked; }

        /// @brief Tri-state display state (unchecked / checked / indeterminate)
        CheckState state() const { return state_; }

        /// @brief Sets the tri-state directly (program path, does not trigger callbacks)
        /// @param s Target state; when tri-state is off, `Indeterminate` is downgraded to `Unchecked`
        void SetState(CheckState s);

        /// @brief Toggles the checked state (program path, does not trigger callbacks)
        /// Two states: unchecked <-> checked; tri-state: unchecked -> checked -> indeterminate -> unchecked.
        void Toggle();

        // Tri-state

        /// @brief Enables/disables tri-state mode (default off)
        /// @param on When enabled, `Indeterminate` participates in the cycle and painting
        /// @note When disabled, the indeterminate state is immediately downgraded to unchecked.
        void SetTriState(bool on);

        /// @brief Whether currently in tri-state mode
        bool triState() const { return triState_; }

        // Toggle callback (outward notification, user path only).
        // Same SelfAction protocol as Button's SetOnClick; payload is the checked state after toggling (false when off).
        // Fires only on user input (mouse click, keyboard Space); programmatic SetChecked does not trigger it.

        /// @brief Toggle callback type (with sender + new checked state)
        using ToggledAction = std::function<void(Widget&, bool)>;

        /// @brief Sets the "toggle" callback (triggered after user click / keyboard Space)
        /// @param handler Callback; `on` is the checked state after toggling; pass empty to clear
        /// Indeterminate state appears in the callback as `on == false`; use `SetOnStateChanged` to distinguish it.
        void SetOnToggled(ToggledAction handler);

        /// @brief Sets the "toggle" callback (form that only cares about the sender, not the checked state)
        /// @param handler Callback; `self` is the checkbox itself; pass empty to clear
        /// @note Can be registered together with the payload version;
        /// on dispatch the payload version fires first, then the sender version.
        void SetOnToggled(SelfAction handler);

        /// @brief Sets the "state changed" callback (with sender + full tri-state)
        /// @param handler Callback; `s` is the full state after toggling (can distinguish indeterminate); pass empty to clear
        void SetOnStateChanged(std::function<void(Widget&, CheckState)> handler);

        // Indicator appearance

        /// @brief Indicator side length (pixels); 0 = automatic (matches one line of text height)
        void SetIndicatorSize(float size);
        /// @brief Current indicator side length (0 = automatic)
        float indicatorSize() const { return indicatorSize_; }

        /// @brief Shape of the indicator (square / large rounded / circle / diamond)
        /// @note Default `Square`; the shape only changes the container, the mark inside is set by `SetMarkStyle`.
        void SetIndicatorShape(IndicatorShape shape);
        /// @brief Current indicator shape
        IndicatorShape indicatorShape() const { return shape_; }

        /// @brief **Mark** drawn inside the container when checked (tick / cross / plus / dot / bar / solid / star)
        /// @note Default `Tick`. The indeterminate state always draws a bar and ignores this setting.
        /// Mark color is derived from the container; use `SetMarkColor` to set the accent color itself.
        void SetMarkStyle(CheckMark mark);
        /// @brief Current check mark
        CheckMark markStyle() const { return mark_; }

        /// @brief Spacing between indicator and label text (pixels, default 8)
        void SetSpacing(float gap);
        /// @brief Current spacing between indicator and text
        float spacing() const { return spacing_; }

        /// @brief Background color of the indicator (unchecked / checked / indeterminate)
        void SetIndicatorColor(const Color4f& c);
        /// @brief Indicator border color
        void SetIndicatorBorderColor(const Color4f& c);
        /// @brief Color of the tick / bar
        void SetMarkColor(const Color4f& c);

        /// @brief Current indicator background color
        const Color4f& indicatorColor() const { return indicatorColor_; }
        /// @brief Current indicator border color
        const Color4f& indicatorBorderColor() const { return indicatorBorderColor_; }
        /// @brief Current tick / bar color
        const Color4f& markColor() const { return markColor_; }

        // Self-reported natural size (measurement protocol) -- required for VBox / FlowLayout
        // If the user explicitly set it, use the user value; only compute here when not set.
        // Natural size = indicator side + spacing + label text width x one line of text height (+ padding + border).

        /// @brief Natural width = indicator side + spacing + label text width + padding + border
        float hintWidth() const override;

        /// @brief Natural height = max(indicator side, one line of text height) + padding + border
        float hintHeight() const override;

        // Theme injection

        /// @brief Re-injects style from the theme, overwriting colors manually changed by the user.
        /// @note Overrides TextWidget::ApplyTheme: text and box are injected as usual, plus indicator/tick colors from the `checkbox` section.
        void ApplyTheme(const Theme& t) override;

        // Interaction events: click = press, stay inside, release;
        // moving out cancels (BoxWidget::OnMouseLeave clears pressed_).
        // Keyboard: Space/Enter toggle when focused, sharing the same "clicked once" exit.
        // -------------------------------------------------------------------

        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;
        bool OnKeyPress(KeyEvent& e) override;

        /// @brief Toggles state and triggers callbacks; mouse click and keyboard Space both call it.
        /// @note Returns immediately without toggling or triggering callbacks when disabled.
        void Activate();

    protected:
        virtual void onActivate();
        /// @brief Default box style taken from the theme's checkbox section
        const BoxStyle& themeBox(const Theme& t) const override;
        /// @brief Default text style taken from the theme's checkbox section
        const TextStyle& themeText(const Theme& t) const override;

        /// @brief Paints: indicator box (background + border + rounded corners) + tick/bar + label text
        /// @note Content is clipped to the padding box by `BoxWidget::Paint`, so no clipping is needed here.
        void paintContent(FrameCollector& fc) const override;

        /// @brief The checked state also participates in "which state's color to take" -- when unchecked the indicator uses the normal color
        /// @note This widget does not change interaction state semantics (disabled > pressed > focus > hover > normal);
        /// the checked state only affects what is drawn inside the indicator, so currentState() is not overridden.

    private:
        /// @brief Computes the indicator side length (explicit value first, otherwise matches one line of text height, fallback 18)
        float resolvedIndicatorSize() const;

        /// @brief Advances the state cycle by one step and triggers callbacks (common exit of the user path)
        /// @return Whether a change actually occurred (false if disabled / unchanged, no notification sent)
        bool advanceState();

        /// @brief Triggers all registered callbacks
        void notify();

        CheckState  state_ = CheckState::Unchecked;  /// < Tri-state display state
        bool        triState_ = false;               /// < Whether in tri-state mode

        float       indicatorSize_ = 0.0f;           /// < Indicator side length (0 = automatic)
        float       spacing_ = 8.0f;                 /// < Spacing between indicator and text

        IndicatorShape shape_ = IndicatorShape::Square;  /// < Container shape (default square)
        CheckMark      mark_ = CheckMark::Tick;          /// < Check mark (default tick)

        Color4f     indicatorColor_{ 1.0f, 1.0f, 1.0f, 1.0f };   /// < Indicator background color
        Color4f     indicatorBorderColor_{ 0.0f, 0.0f, 0.0f, 1.0f }; /// < Indicator border color
        Color4f     markColor_{ 1.0f, 1.0f, 1.0f, 1.0f };        /// < Tick / bar color

        // Callbacks (std::function is movable and is moved along by AddWidget with this class's implicit move constructor).
        ToggledAction                    onToggled_;       /// < Toggle callback (with bool)
        SelfAction                       selfOnToggled_;   /// < Toggle callback (with self only)
        std::function<void(Widget&, CheckState)> onStateChanged_;  /// < State changed callback (with tri-state)
    };

} // namespace Kit
