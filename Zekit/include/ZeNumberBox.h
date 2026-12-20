/// @brief Number input box: an input box plus a pair of step buttons on the right, with range clamping and precision
/// Out-of-range values are allowed while typing; clamping happens only in SetValue, stepping, Enter and focus loss.
/// SetValue does not fire SetOnValueChanged;
/// only keys, step buttons and focus-loss commit do, and only if the value changed.

#pragma once
#include "ZeInputBox.h"
#include "ZeSelfAction.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <string>

namespace Kit {

    /// @brief Number input box
    /// Theme uses the `numberBox` section; its `box` / `text` derive from the `input` section.
    class NumberBox : public InputBox {
    public:
        // Theme section patched by Kit::style<NumberBox>;
        // declared by the widget itself, since a type must never be handed a section it does not read.
        static NumberBoxStyle& StyleSlot(Theme& t) { return t.numberBox; }
        /// @brief Constructs a number input box
        /// @param value Initial value, clamped to the default range [-1e9, 1e9]
        explicit NumberBox(float value = 0.0f);

        // Value

        /// @brief Sets the numeric value (programmatic path: does not trigger the callback)
        /// @note Clamps to the range, formats by precision, and syncs the text and caret in the box.
        void SetValue(float value);

        /// @brief Current numeric value, parsed from the text in the box; returns the last valid value if parsing fails.
        float Value() const { return value_; }

        /// @brief Sets the text in the box directly (shadows `TextEditBase::SetText`, which is not virtual)
        /// @note On successful parse the value is updated and clamped; on failure the old value is kept.
        /// To display arbitrary text use `InputBox::SetText`, but then `Value()` no longer follows the text.
        void SetText(const std::string& text);

        // Range / step / precision

        /// @brief Sets the value range; swaps automatically when `min > max`
        /// @note Immediately clamps the current value into the range (and syncs the text).
        void SetRange(float minValue, float maxValue);

        /// @brief Minimum value (default `-1e9f`)
        float Min() const { return min_; }
        /// @brief Maximum value (default `1e9f`)
        float Max() const { return max_; }

        /// @brief Sets minimum / maximum / step at once
        void SetRange(float minValue, float maxValue, float step);

        /// @brief Step amount added or subtracted by the `▲▼` buttons and `↑` / `↓` keys, default 1
        /// @note A value <= 0 is ignored.
        void SetStep(float step);
        /// @brief Current step amount
        float Step() const { return step_; }

        /// @brief Number of decimal places (0 = integer; default 2)
        /// @param digits Decimal places; values above 6 are treated as 6
        void SetDecimals(int digits);
        /// @brief Current number of decimal places
        int Decimals() const { return decimals_; }

        /// @brief Unit suffix (affects display only, e.g. `" kg"` / `"%"`; does not participate in parsing)
        void SetSuffix(std::string suffix);
        /// @brief Current suffix
        const std::string& Suffix() const { return suffix_; }

        // Stepping: one implementation shared by buttons, up-down keys and programmatic calls.
        // Call Step() only after the value and step_ are set; it may change the value.

        /// @brief Steps by `step_` for `steps` times (`steps` may be negative)
        /// @return true = the value changed
        /// @note Does not trigger the callback;
        /// user paths (buttons / keys) call `commitUserEdit()` themselves after calling it.
        bool StepBy(int steps);

        // Callback (triggered only on user paths)

        /// @brief Sets the value-changed callback (with sender + new value)
        /// @note Triggered only on user paths (typing / step buttons / up-down keys / focus-loss commit);
        /// programmatic `SetValue` does not emit it.
        void SetOnValueChanged(SelfAction1<float> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onValueChanged_ = std::move(cb); }        /// @brief Sets the value-changed callback (form that only cares about the sender)
        void SetOnValueChanged(SelfAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
                selfOnValueChanged_ = std::move(cb); }
        // Measurement protocol: one step-button width more than the base class.
        float hintWidth() const override;

        // -------------------------------------------------------------------
        // Theme
        // -------------------------------------------------------------------
        // @brief Re-injects from the theme `numberBox` section (box / text / step button appearance)
        void ApplyTheme(const Theme& t) override;

        // -------------------------------------------------------------------
        // Paint / events
        // -------------------------------------------------------------------
        // @brief Base class content (number text) -> then paints the step buttons on the right
        void paintContent(FrameCollector& fc) const override;

        /// @brief Starts a step if the point lands on a step button; holding it repeats.
        bool OnMousePress(MouseEvent& e) override;
        /// @brief Maintains the button hover highlight
        bool OnMouseMove(MouseEvent& e) override;
        /// @brief Clears hover on leave
        void OnMouseLeave() override;

        /// @brief The step button area is a "clickable button" (arrows); the rest is the edit area (I-beam)
        /// @details Base `TextEditBase` sets `Cursor::Text` for the whole widget;
        /// this answers by coordinates via `cursorAt(x, y)`.
        /// Disabled state needs no handling: `Window` falls back to the arrow for disabled widgets.
        Cursor cursorAt(float x, float y) const override;

        /// @brief `↑` / `↓` step; `Enter` commits (clamp + callback); other keys go back to the base class
        bool OnKeyPress(KeyEvent& e) override;
        /// @brief Accepts only digits / decimal point / sign; other characters are swallowed and never enter the box
        bool OnCharInput(KeyEvent& e) override;

        /// @brief On focus loss, parses, clamps and formats the current text ("auto-correct after input")
        void OnFocusOut() override;

    private:
        // -------------------------------------------------------------------
        // Internal
        // -------------------------------------------------------------------

        /// @brief Formats `value_` into the text in the box (does not trigger the `SetText` parse path)
        void refreshTextFromValue();

        /// @brief Writes the text only and moves the caret to the end; emits no callback and does not touch parsing.
        /// @details Use this quiet path in the constructor: TextEditBase::SetText calls changed(), which calls back out before the object is fully constructed.
        /// @note Semantically a programmatic set (no notification), so it need not emit onTextChanged_ either.
        void setTextQuietly(const std::string& text);

        /// @brief Parses the value from the current text; on success writes `value_` (clamped), on failure returns false
        bool parseTextIntoValue();

        /// @brief Unified exit for user paths: parse -> clamp -> callback + repaint if changed
        /// @param reformat true = also reformat the text;
        /// do not reformat while typing, or the caret is pushed to the end and a just-typed decimal point is eaten
        void commitUserEdit(bool reformat);

        /// @brief Fires the registered callbacks (payload version first, then sender version)
        void notifyValueChanged();

        /// @brief Requests a repaint (silently skipped when there is no window)
        void requestRepaint();

        /// @brief Formats `v` into text using the current precision and suffix
        /// @note Shared by the constructor, `SetValue` and `SetDecimals`; keep the `snprintf` format string in this one place.
        std::string FormatValue(float v) const;

        /// @brief Geometry of the step button area on the right (top-left corner + width of one side), shared by paint and hit test
        /// @return false = the widget is too narrow to fit the buttons (then neither painted nor hit-tested)
        bool stepButtonsRect(float& bx, float& by, float& bw, float& bh) const;

        /// @brief Width of one button (theme-adjustable)
        float buttonWidth() const { return buttonWidth_; }

        // ---- Value domain ----
        float value_ = 0.0f;
        float min_ = -1.0e9f;
        float max_ = 1.0e9f;
        float step_ = 1.0f;
        int   decimals_ = 2;
        std::string suffix_;

        // ---- Appearance ----
        float    buttonWidth_ = 22.0f;
        BoxStyle stepBox_;                  /// < step button box (background / border)
        Color4f  stepColor_{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f  stepHoverColor_{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f  stepPressedColor_{ 0.0f, 0.0f, 0.0f, 0.0f };

        // Interaction transients: do not change data, no markStyled needed.
        int hoverButton_ = 0;      /// < -1 = step down, 0 = none, +1 = step up
        int pressedButton_ = 0;

        // ---- Callbacks ----
        SelfAction1<float> onValueChanged_;
        SelfAction         selfOnValueChanged_;
    };

} // namespace Kit
