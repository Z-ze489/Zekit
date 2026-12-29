/// @file ZeSidebar.h
/// @brief Sidebar: a vertical navigation list attached to one edge of a window (or panel).
/// SetCurrentItem does not trigger the callback; only clicks and arrow keys do.

#pragma once
#include "../ZeItemStripBase.h"
#include "ZeTheme.h"   // SurfaceStyle (the StyleSlot return type)

#include <cstddef>
#include <string>
#include <vector>

namespace Kit {

    /// @brief Sidebar navigation
    /// Reads the `sidebar` section (SurfaceStyle) for background, separator line and group title text;
    /// item text uses the `itemStrip` section.
    class Sidebar : public ItemStripBase {
    public:
        // Theme section patched by Kit::style<Sidebar>;
        // declared by the widget so a type is never given a section it does not read.
        static SurfaceStyle& StyleSlot(Theme& t) { return t.sidebar; }
        Sidebar();

        // -------------------------------------------------------------------
        // Items (navigation items)
        // -------------------------------------------------------------------

        /// @brief Appends a navigation item
        /// @param label item text
        /// @param enabled whether it is clickable (clickable by default)
        /// @return index of the new item (0-based)
        int AddItem(std::string label, bool enabled = true);

        /// @brief Sets all navigation items at once
        void SetItems(const std::vector<std::string>& labels);

        /// @brief Returns the text of one item (returns a static empty string if out of range)
        const std::string& itemText(int index) const { return itemLabel(index); }

        // Current item

        /// @brief Sets the current item programmatically (does not trigger the callback; silently ignored if out of range)
        void SetCurrentItem(int index) { SetCurrentIndex(index);  RequestWindowRedraw();}
        /// @brief Index of the current item (-1 when there are no items)
        int currentItem() const { return currentIndex(); }

        // Header / footer

        /// @brief Sets the top title (empty string = takes no space)
        void SetHeader(std::string text);
        /// @brief Returns the current top title
        const std::string& header() const { return header_; }

        /// @brief Sets the bottom footer (empty string = takes no space)
        void SetFooter(std::string text);
        /// @brief Returns the current bottom footer
        const std::string& footer() const { return footer_; }

        /// @brief Height of the header / footer area (pixels; 0 = follow the theme's `ctrlHM`)
        void SetHeaderHeight(float h);
        void SetFooterHeight(float h);

        // Collapse

        /// @brief Collapses to a narrow edge (only the accent bar and a short label of the current item remain)
        /// @note With animation enabled (default), the width eases to the target over animationDuration() ms;
        /// content is not painted while the animation is running.
        void SetCollapsed(bool collapsed);
        /// @brief Whether it is collapsed
        bool isCollapsed() const { return collapsed_; }

        /// @brief Enables / disables the collapse / expand easing animation (default on, 160ms)
        void SetAnimation(bool on);
        /// @brief Whether the collapse / expand animation is enabled
        bool animationEnabled() const { return animated_; }
        /// @brief Sets the animation duration in milliseconds (clamped to >= 1)
        void SetAnimationDuration(int ms);
        /// @brief Current animation duration in milliseconds
        int animationDuration() const { return animMs_; }
        /// @brief Whether a collapse / expand animation is running right now
        bool isAnimating() const { return animating_; }

        /// @brief Keeps requesting frames while the collapse / expand animation is running
        bool wantsAnimationFrame() const override { return animating_; }

        /// @brief Width in the collapsed state (pixels, default 48)
        void SetCollapsedWidth(float w);
        /// @brief Returns the current collapsed width
        float collapsedWidth() const { return collapsedWidth_; }

        // Appearance

        /// @brief Width of the accent bar on the left of the current item (pixels; 0 = no accent bar)
        void SetIndicatorWidth(float w);
        /// @brief Returns the current accent bar width
        float indicatorWidth() const { return indicatorWidth_; }

        /// @brief Accent bar color (defaults to the theme's item accent color)
        void SetIndicatorColor(const Color4f& c);
        /// @brief Returns the current accent bar color
        const Color4f& indicatorColor() const { return indicatorColor_; }

        // Callbacks (triggered only on the user path)

        /// @brief Sets the "user clicked an item" callback (with sender + item index)
        void SetOnItemActivated(SelfAction1<int> cb) { onActivated_ = std::move(cb); }
        /// @brief Sets the "user clicked an item" callback (form that only cares about the sender)
        void SetOnItemActivated(SelfAction cb) { onActivatedSelf_ = std::move(cb); }

        // Measurement protocol
        float hintWidth() const override;
        float hintHeight() const override;

        // @brief Re-injects from the theme's `sidebar` section (skeleton) + `itemStrip` section (item text)
        void ApplyTheme(const Theme& t) override;

        // -------------------------------------------------------------------
        // Paint
        // -------------------------------------------------------------------
        // @brief Skeleton (background color + inner line) -> header -> items -> footer
        void Paint(FrameCollector& fc) const override;
        bool HitTest(float x, float y) const override;
        bool fadesWhenDisabled() const override { return true; }

    protected:
        // Base class hooks

        /// @brief Main-axis size of an item: vertical means this is the row height (theme itemHeight or fallback)
        float measureStripItem(int index) const override;

        /// @brief Paints one item: full-row background (current / hover) + left accent bar + left-aligned text
        void paintStripItem(FrameCollector& fc, int index, const ItemRect& r) const override;

        /// @brief User clicked an item -> forwards to the activation callback
        void OnCurrentChangedByUser(int index) override;

    private:
        /// @brief Item area (the available rect after subtracting header / footer) -- item geometry lands here
        /// Header and footer heights are written into layout padding via SetPadding, so the base class's stripArea is the item area.
        /// Call syncPadding after changing header or footer heights; this class does not override geometry.
        void syncPadding();

        /// @brief Starts an eased width animation toward target (clears pref width while keeping current width)
        void startWidthAnimation(float target);
        /// @brief Lands exactly on the target width and restores the pref/default size
        void applyFinalWidth(float target);
        /// @brief Samples the eased current width for the current millisecond (cached per ms)
        float animatedWidthNow() const;
        /// @brief Advances / finishes the animation during paint
        void stepAnimation() const;

        std::string header_;
        std::string footer_;
        float headerHeight_ = 0.0f;      /// < 0 = follow the theme
        float footerHeight_ = 0.0f;      /// < 0 = follow the theme

        bool  collapsed_ = false;
        float collapsedWidth_ = 48.0f;
        float expandedWidth_ = 0.0f;     /// < width before collapsing (used to restore on expand)

        bool  animated_ = true;
        int   animMs_ = 160;
        mutable bool  animating_ = false;
        mutable float animFromW_ = 0.0f;
        mutable float animToW_ = 0.0f;
        mutable long long animStartMs_ = 0;
        mutable long long animSampleMs_ = -1;
        mutable float animSampleW_ = 0.0f;

        float   indicatorWidth_ = 3.0f;
        Color4f indicatorColor_{ 0.0f, 0.0f, 0.0f, 0.0f };

        float bodyPad_ = 8.0f;           /// < theme padding (saved for reuse by syncPadding)

        // ---- Callbacks ----
        SelfAction1<int> onActivated_;
        SelfAction       onActivatedSelf_;
    };

} // namespace Kit
