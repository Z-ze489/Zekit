/// @file ZeRadioButton.h
/// @brief Radio button: circular indicator plus one line of label, mutually exclusive within a group.
/// Group = group name + same widget tree; clicking one clears other same-named radios in that tree.
/// SetOnSelected fires only on user click/Space, not on programmatic SetSelected.

#pragma once
#include "ZeTextWidget.h"
#include "ZeSelfAction.h"
#include "ZeIndicator.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <functional>
#include <string>

namespace Kit {

    /// @brief Radio button: circular indicator + label text, mutually exclusive within a group
    /// Selecting itself clears others in the group; clicking itself cannot clear it.
    /// Indicator is a circle with a solid center dot when selected.
    class RadioButton : public TextWidget {
    public:
        // Theme section patched by Kit::style<RadioButton>;
        // declared by the widget itself, since a type must never be handed a section it does not read.
        static CheckboxStyle& StyleSlot(Theme& t) { return t.checkbox; }
        /// @brief Constructs a radio button
        /// @param text label text
        /// @param selected whether initially selected (default no)
        /// @note Uses the built-in light theme's checkbox section; themeBox/themeText are virtual and cannot be called here.
        explicit RadioButton(std::string text = std::string(), bool selected = false);

        // Selected state: clicking an already selected button does not clear it (radio semantics); no Toggle().
        // Clear only via SetSelected(false) or by selecting another in the group. State is persistent, not transient pressed.

        /// @brief Sets whether selected (programmatic path, does not trigger callback)
        /// @param on true = selected (clears others in the group); false = clear selection
        void SetSelected(bool on);

        /// @brief Whether currently selected
        bool selected() const { return selected_; }

        // Grouping

        /// @brief Sets the group name (default empty string -- the empty string is also a group)
        /// @param name radio buttons with the same group name in the same tree are mutually exclusive
        /// Changing the group name does not adjust the current selected state; it only affects subsequent mutual exclusion.
        void SetGroup(std::string name);

        /// @brief Current group name
        const std::string& group() const { return group_; }

        // Selected callback: fires only on user click or keyboard Space, not on programmatic SetSelected(true).
        // Radio buttons cleared by mutual exclusion also do not fire; traverse the group externally to detect "cleared".

        /// @brief Selected callback type (only carries the sender -- a radio button's selection is binary, on is always true)
        using SelectedAction = SelfAction;

        /// @brief Sets the "selected" callback (triggered when the user clicks this item)
        /// @param handler callback; `self` is the radio button itself; pass empty to clear
        void SetOnSelected(SelectedAction handler);

        /// @brief Sets the "selected" callback (payload version: whether selected, always true -- for uniform style)
        /// @param handler callback; pass empty to clear
        void SetOnSelected(std::function<void(Widget&, bool)> handler);

        // Appearance

        /// @brief Indicator diameter (pixels); 0 = automatic (matches one line of text height)
        void SetIndicatorSize(float size);
        /// @brief Current indicator diameter (0 = automatic)
        float indicatorSize() const { return indicatorSize_; }

        /// @brief Indicator shape (default `Circle`)
        /// A square shape is also legal;
        /// mutual exclusion is still determined by group name and widget tree, regardless of drawn shape.
        void SetIndicatorShape(IndicatorShape shape);
        /// @brief Current indicator shape
        IndicatorShape indicatorShape() const { return shape_; }

        /// @brief Mark drawn in the container when selected (dot / solid / thick ring / check / bar)
        /// @note Default `Dot`. The mark color is taken automatically from the container (on a solid container, the indicator background color).
        void SetMarkStyle(RadioMark mark);
        /// @brief Current selected mark
        RadioMark markStyle() const { return mark_; }

        /// @brief Spacing between indicator and label text (pixels, default 8)
        void SetSpacing(float gap);
        /// @brief Current spacing between indicator and text
        float spacing() const { return spacing_; }

        /// @brief Indicator (unselected) background color
        void SetIndicatorColor(const Color4f& c);
        /// @brief Indicator border color (ring when unselected)
        void SetIndicatorBorderColor(const Color4f& c);
        /// @brief Selected color (ring + center solid dot)
        void SetMarkColor(const Color4f& c);

        /// @brief Current indicator background color
        const Color4f& indicatorColor() const { return indicatorColor_; }
        /// @brief Current indicator border color
        const Color4f& indicatorBorderColor() const { return indicatorBorderColor_; }
        /// @brief Current selected color
        const Color4f& markColor() const { return markColor_; }

        // Self-reported natural size (measurement protocol); required for VBox / FlowLayout.

        /// @brief Natural width = indicator diameter + spacing + label text width + padding + border
        float hintWidth() const override;

        /// @brief Natural height = max(indicator diameter, one line of text height) + padding + border
        float hintHeight() const override;

        // Theme injection

        /// @brief Re-injects style from the theme (shares the checkbox section with Checkbox)
        void ApplyTheme(const Theme& t) override;

        // Interaction events

        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;
        bool OnKeyPress(KeyEvent& e) override;

        /// @brief Selects this item (clears others in the group + triggers callback) -- the only selection exit
        /// @note Both mouse click and keyboard Space call it. In disabled state it returns immediately.
        /// Calling it again when already selected: does not re-trigger the callback (idempotent).
        void Activate();

    protected:
        virtual void onActivate();
        /// @brief Default box style takes the theme's checkbox section (shared with Checkbox)
        const BoxStyle& themeBox(const Theme& t) const override;
        /// @brief Default text style takes the theme's checkbox section (shared with Checkbox)
        const TextStyle& themeText(const Theme& t) const override;

        /// @brief Paints: circular indicator (ring + optional solid dot) + label text
        void paintContent(FrameCollector& fc) const override;

    private:
        /// @brief Computes the indicator diameter (explicit value takes priority, otherwise matches one line of text height, fallback 18)
        float resolvedIndicatorSize() const;

        /// @brief Clears the selected state of other radio buttons in the group (traverses the whole tree from the root)
        /// @param self this widget (skipped, does not clear itself)
        void uncheckSiblings(const Widget& self);

        bool        selected_ = false;               /// < whether selected
        std::string group_;                          /// < group name (the empty string is also a group)

        float       indicatorSize_ = 0.0f;           /// < indicator diameter (0 = automatic)
        float       spacing_ = 8.0f;                 /// < spacing between indicator and text

        IndicatorShape shape_ = IndicatorShape::Circle;  /// < container shape (default circle)
        RadioMark      mark_ = RadioMark::Dot;           /// < selected mark (default center dot)

        Color4f     indicatorColor_{ 1.0f, 1.0f, 1.0f, 1.0f };       /// < indicator background color
        Color4f     indicatorBorderColor_{ 0.0f, 0.0f, 0.0f, 1.0f };  /// < unselected ring color
        Color4f     markColor_{ 0.0f, 0.0f, 0.0f, 1.0f };            /// < selected color (ring + dot)

        SelectedAction                    onSelected_;       /// < selected callback (only self)
        std::function<void(Widget&, bool)> onSelectedBool_;  /// < selected callback (with bool)
    };

} // namespace Kit
