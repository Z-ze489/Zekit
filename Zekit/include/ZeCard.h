/// @file ZeCard.h
/// @brief Card: a floating content container (optional title + content area + shadow)
/// Children added via SetContent/AddContent go into the content area, not the card, so the title is never squeezed out.

#pragma once
#include "ZePanel.h"
#include "ZeSelfAction.h"
#include "ZeBoxStyle.h"
#include "ZeTheme.h"   // CardStyle / CanvasStyle (the StyleSlot return type)
#include "ZeTextStyle.h"

#include <string>

namespace Kit {

    class Label;   /// < The title uses `Kit::Label` (a forward declaration suffices; the full type is only needed in the implementation)

    /// @brief Card: a floating container with title + content area
    /// Title height is written as the card's top padding;
    /// the title is painted in Paint and content children are arranged by Panel within that padding.
    /// Do not compose the card from two child containers, as their padding would conflict with the card's own padding.
    class Card : public Panel {
    public:
        // Theme section patched by Kit::style<Card>;
        // declared by the widget so a type is never given a section it does not read.
        static CardStyle& StyleSlot(Theme& t) { return t.card; }
        /// @brief Constructs a card
        /// @param title Title text; empty string = no title (does not occupy title area height)
        explicit Card(std::string title = std::string());

        // Title

        /// @brief Sets / clears the title (empty string = no title)
        /// @note Synchronously adjusts top padding and layout, then requests relayout.
        void SetTitle(std::string title);

        /// @brief Current title
        const std::string& Title() const { return title_; }

        /// @brief Whether there is a title (without a title the content goes to the padding)
        bool hasTitle() const { return !title_.empty(); }

        /// @brief Title area height (pixels; 0 = no footprint)
        float titleHeight() const { return titleHeight_; }

        /// @brief Overrides the title area height (pixels)
        /// @param h Height; <= 0 means "no footprint" (equivalent to temporarily hiding the title area)
        /// @note The theme `card.titleHeight` is the default; once overridden here it is no longer washed away by `ApplyTheme`
        void SetTitleHeight(float h);

        /// @brief Text style of the title (can change text color / font size / font weight)
        TextStyle& titleStyle() { return titleStyle_; }
        const TextStyle& titleStyle() const { return titleStyle_; }

        // Content area (component-style add interface)

        /// @brief Adds a child to the content area (takes ownership by value)
        /// @param child Widget value
        /// @return Reference to the copy in the tree (stable address)
        template<class T>
        T& AddContent(T&& child) { return this->AddChild(std::forward<T>(child)); }

        /// @brief Usable rectangle of the content area (client-area absolute coordinates) for external custom layout
        /// @note Already the result of "card rectangle minus border padding, then minus title area".
        void contentArea(float& x, float& y, float& w, float& h) const;

        // Appearance (value interfaces -- does not expose paint types)

        /// @brief Whether the card paints a shadow (default follows the theme)
        void SetShadowEnabled(bool on);
        bool shadowEnabled() const { return shadowEnabled_; }

        /// @brief Selects or clears the selected state (the selected state uses `card.selectedBackground`,
        ///        `card.selectedBorderColor` and `card.selectedBorderWidth` from the theme).
        /// @note Selection is widget state, not a style override: `ApplyTheme` preserves it while
        ///       re-injecting the selected colors. It does not affect title / content / shadow behavior.
        void SetSelected(bool selected);

        /// @brief Whether the card is currently selected
        bool isSelected() const { return selected_; }

        // Background image: records the path only, does not load; setting a path clears the handle, empty string clears.
        // Image is inset on all four sides by ~0.293r so corners stay inside the rounded card; disable radius to fill edge.
        // Painted inside the border, above the background color, below the title.

        /// @brief Sets the background image (pass an empty string = clear)
        /// @param path Image file path (PNG / JPG / BMP / TGA / DDS..., supported by the built-in decoder)
        /// @note Only records the path;
        /// decoding/texture upload happens in the render layer, so this can be called before AddWidget.
        void SetBackgroundImage(std::string path);

        /// @brief Clears the background image (clears both path and pre-parsed handle)
        void ClearBackgroundImage();

        /// @brief Current background image path (empty = no background image)
        const std::string& backgroundImagePath() const { return cardBox_.imagePath; }

        /// @brief Background image draw mode (Stretch / Fit / Fill / Tiled / Origin, default Stretch)
        void SetBackgroundDrawMode(BgImageDrawMode mode);

        /// @brief Background image alignment (only effective in Origin mode)
        void SetBackgroundAlign(BgImageHAlign hAlign, BgImageVAlign vAlign);

        /// @brief Background image tint, multiplied component-wise with the texture;
        /// white = output as-is, can darken / colorize overall
        void SetBackgroundTint(const Color4f& c);

        // Card size = content area size + padding + title area.
        float hintWidth() const override;
        float hintHeight() const override;

        // @brief Re-injects from the theme `card` section (box + title text + title area height + shadow)
        void ApplyTheme(const Theme& t) override;

        // @brief Shadow -> box (border + background color) -> title -> children handed to the window
        // Paint order is fixed; children are collected last and passed to the window.
        void Paint(FrameCollector& fc) const override;

    protected:
        /// @brief The card manages its own layout, making room for the title area;
        /// the override only makes the top padding follow
        /// the title area height, while the arrangement algorithm still reuses `Panel`'s.
        void DoLayout() override;

    private:
        /// @brief Recomputes the padding in all four directions from the theme padding + title area height
        /// @note Card padding = theme padding (four sides), with the title area height added on top.
        void syncPadding();

        std::string title_;
        TextStyle   titleStyle_;
        BoxStyle    cardBox_;                 /// < Card box style (injected from theme card.box)
        float       titleHeight_ = 0.0f;      /// < Title area height (0 = no title area)
        float       titleHeightOverride_ = -1.0f; /// < When >= 0, overrides the theme value
        float       padLeft_ = 12.0f;
        float       padTop_ = 12.0f;
        float       padRight_ = 12.0f;
        float       padBottom_ = 12.0f;
        bool        shadowEnabled_ = true;
        Color4f     shadowColor_{ 0.0f, 0.0f, 0.0f, 0.10f };
        float       shadowOffsetY_ = 2.0f;
        float       shadowSpread_ = 1.0f;
        bool        selected_ = false;
        Color4f     selectedBackground_{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f     selectedBorderColor_{ 0.0f, 0.0f, 0.0f, 0.0f };
        float       selectedBorderWidth_ = 0.0f;
    };

} // namespace Kit
