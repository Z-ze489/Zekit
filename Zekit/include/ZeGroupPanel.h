/// @file ZeGroupPanel.h
/// @brief Group panel: encloses a block of content and gives it a name (fieldset look).
/// Arrangement, padding and child clipping come from Panel;
/// this class only draws a border ring with a title notch on the top edge.

#pragma once
#include "ZePanel.h"
#include "ZeTextStyle.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <string>
#include <utility>

namespace Kit {

    /// @brief Group panel: border + title sitting on the border line + content area
    class GroupPanel : public Panel {
    public:
        // Theme section patched by Kit::style<GroupPanel>;
        // declared by the widget so a type is never given a section it does not read.
        static GroupPanelStyle& StyleSlot(Theme& t) { return t.groupPanel; }
        /// @brief Constructs
        /// @param title title text; empty string = no title (occupies no title area, draws only a ring of border)
        explicit GroupPanel(std::string title = std::string());

        // Title

        /// @brief Sets / clears the title (empty string = no title)
        void SetTitle(std::string title);
        const std::string& Title() const { return title_; }
        bool hasTitle() const { return !title_.empty(); }

        /// @brief Title row height (pixels; <= 0 = occupies no space)
        void SetTitleHeight(float h);
        float titleHeight() const { return titleHeight_; }

        /// @brief Title text style
        TextStyle& titleStyle() { return titleStyle_; }
        const TextStyle& titleStyle() const { return titleStyle_; }

        // Appearance (value interface -- forwards to Panel's skeleton)

        /// @brief Border line width (pixels; 0 = no border)
        void SetFrameWidth(float px);
        float frameWidth() const { return frameWidth_; }

        /// @brief Border color
        void SetFrameColor(const Color4f& c);
        const Color4f& frameColor() const { return frameColor_; }

        /// @brief Width of the notch left on the border on both sides of the title text
        void SetTitleGap(float px);
        float titleGap() const { return titleGap_; }

        // Content area.

        /// @brief Adds a child to the content area (takes ownership by value); equivalent to `AddChild`.
        template<class T>
        T& AddContent(T&& child) { return this->AddChild(std::forward<T>(child)); }

        // Measurement protocol: hintWidth()/hintHeight() are queried before layout; call them only after content is added.
        float hintWidth() const override;
        float hintHeight() const override;

        // Theme
        void ApplyTheme(const Theme& t) override;

        // -------------------------------------------------------------------
        // Paint
        // -------------------------------------------------------------------
        // @brief Border (with the notch at the title) -> title text; children are painted recursively by the window
        void Paint(FrameCollector& fc) const override;

    protected:
        /// @brief The content area origin must subtract the title area; sync the padding once before each layout round.
        void DoLayout() override;

    private:
        /// @brief Recomputes Panel's four-side padding from the current padding / title area height
        void syncPadding();

        std::string title_;
        TextStyle   titleStyle_;
        Color4f     background_{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f     frameColor_{ 0.0f, 0.0f, 0.0f, 1.0f };
        float       frameWidth_ = 1.0f;
        float       radius_ = 8.0f;
        float       padLeft_ = 12.0f;
        float       padTop_ = 12.0f;
        float       padRight_ = 12.0f;
        float       padBottom_ = 12.0f;
        float       titleHeight_ = 22.0f;
        float       titleGap_ = 6.0f;
    };

} // namespace Kit
