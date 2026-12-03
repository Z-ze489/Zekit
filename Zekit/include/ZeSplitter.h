/**
 * @file ZeSplitter.h
 * @brief Kit::Splitter -- two panels plus a draggable splitter bar in between
 *
 * @details
 * Inherits `Kit::Panel`: arrangement, padding, gap and background all come for free. This class only does two
 * more things -- fixes the size relationship between the two panels, and turns the gap between them into a draggable splitter bar.
 *
 * @par How it reuses what exists (no new mechanism added)
 *  - Arrangement: the two children go to `LayoutBase::layoutLinear`, and the container's `gap` reserves
 *    the splitter bar's position -- so the splitter bar "naturally has a place in the layout" and no coordinates need to be computed;
 *  - Dragging: after `Window::dispatchMousePress` hits, subsequent Move / Release are
 *    always routed back to the pressed widget (pointer capture), so this class only has to handle "whether the press point is on
 *    the splitter bar" and does not need `SetCapture`;
 *  - Sizing: the first panel has a fixed main-axis size (`pref`, changed by dragging), the second has `flexGrow = 1`
 *    and takes the rest -- so "drag the left bigger, the right shrinks naturally" is computed by the layout itself, with no manual sync.
 *
 * @par Usage
 * @code
 * Kit::Splitter sp;                       // default left-right split
 * auto& left  = sp.SetFirst(Kit::Panel());
 * auto& right = sp.SetSecond(Kit::Panel());
 * sp.SetFirstSize(220.0f);                // left column 220px (defaults to 40% of the container main axis)
 * sp.SetMinFirst(120.0f);                 // left column minimum 120px (clamped while dragging)
 * win.AddWidget(sp);
 * @endcode
 *
 * @par How the splitter bar is painted (redone 2026-11-10)
 * The `gap` slot has no child widget covering it, so a mouse press hits the Splitter itself (not a child
 * panel) -- this class catches the drag on that basis.
 *
 * Painting has two states, and is not "fill the whole bar with color":
 * - Normal: a 1px thin line centered (`splitter.handleColor`). It reads as a divider line,
 *   the same weight as a card border, so it does not stand out in any UI;
 * - Hover / drag: becomes a capsule grip `handleThickness` (default 3px) thick,
 *   using `splitter.handleActiveColor` (primary color), inset `handleInset` (default 8px) at both ends --
 *   "a short grabable segment" looks more draggable than "a pillar from end to end".
 *
 * Previously the whole gap was filled with the normal color, which in a 6~8px gap is a highly saturated vertical bar,
 * and every divider in the UI was a colored bar -- it looked like a missing layer, and readers first took it for "misaligned blocks".
 *
 * @note The feel is unchanged: the hit area is still the `handleWidth` gap (default 6px), only painted thinner.
 *
 * @note Any number of panels (2 and up): `AddPane` appends, and every gap between two neighbours becomes
 *       its own draggable bar. `SetFirst` / `SetSecond` are just `AddPane` pinned to slot 0 / 1, so the
 *       two-panel usage below still reads the same.
 * @note `Panel` does not receive theme injection (`Panel::ApplyTheme` is empty), so this class only takes
 *       the two colors from the `splitter` section and does not touch the base class.
 *
 * @see ZePanel.h   base class (source of arrangement / background / padding)
 * @see ZeSlider.h  another implementation of the "user drags" interaction line (continuous update + pointer capture)
 */

#pragma once
#include "ZePanel.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <algorithm>
#include <utility>
#include <vector>

namespace Kit {

    /**
     * @brief Split panel: two panels plus a draggable splitter bar
     */
    class Splitter : public Panel {
    public:
        // Which Theme section `Kit::style<Splitter>` patches. Declared by the widget
        // itself: a type must never be handed a section it does not read.
        static SplitterStyle& StyleSlot(Theme& t) { return t.splitter; }
        /**
         * @brief Constructs the split panel
         * @param horizontal true = left-right split (splitter bar vertical, first panel on the left);
         *                   false = top-bottom split (splitter bar horizontal, first panel on top)
         */
        explicit Splitter(bool horizontal = true);

        // -------------------------------------------------------------------
        //  Children
        // -------------------------------------------------------------------
        /**
         * @brief Sets the first panel (left / top)
         * @param w widget value (an lvalue is moved internally -- same semantics as Panel::AddChild)
         * @return reference to the copy in the tree (reference is stable)
         * @note The first panel is the one with a fixed main-axis size; dragging changes its size.
         */
        template<class T>
        T& SetFirst(T&& w) { return setPaneAt(0, std::forward<T>(w)); }

        template<class T>
        T& SetSecond(T&& w) { return setPaneAt(1, std::forward<T>(w)); }

        /// @brief Appends a panel after the last one (2, 3, ... panels in one splitter, one bar per gap)
        template<class T>
        T& AddPane(T&& w) { return setPaneAt(panes_.size(), std::forward<T>(w)); }

        /// @brief First panel (returns nullptr if not set)
        Widget* first() const { return paneAt(0); }
        /// @brief Second panel (returns nullptr if not set)
        Widget* second() const { return paneAt(1); }

        /// @brief Number of panels added so far (empty slots left by an unset SetFirst/SetSecond count)
        int paneCount() const { return static_cast<int>(panes_.size()); }
        /// @brief Panel at index i (returns nullptr when out of range or the slot was never filled)
        Widget* pane(int i) const { return paneAt(i); }

        // -------------------------------------------------------------------
        //  Per-panel size (panels other than the last)
        // -------------------------------------------------------------------
        // The last panel always takes the remainder, so it has no size of its own.
        // Panels keep a ratio rather than pixels, for the reason spelled out on firstRatio().

        /// @brief Sets panel i's main-axis size in pixels (converted to a ratio; clamped by its minimum)
        void SetPaneSize(int i, float px);
        /// @brief Panel i's current main-axis size in pixels (0 = not measured yet / out of range)
        float paneSize(int i) const;
        /// @brief Sets panel i's share of the available main axis (0~1)
        void SetPaneRatio(int i, float r);
        /// @brief Panel i's share of the available main axis (0 = not yet determined)
        float paneRatio(int i) const;

        /// @brief Minimum main-axis size of panel i (default 32)
        void SetMinPane(int i, float px);
        /// @brief Minimum main-axis size of panel i
        float minPane(int i) const;

        /// @brief Index of the bar currently under the pointer or being dragged (-1 = none)
        int activeHandle() const { return dragging_ ? dragHandle_ : hoverHandle_; }

        // -------------------------------------------------------------------
        //  Size
        // -------------------------------------------------------------------

        /// @brief Sets the first panel's main-axis size (pixels; clamped by the minimum size and the container size)
        /// @note This pixel value is converted to a ratio on the spot and stored: afterwards, on window resize / maximize restore,
        ///       the first panel is reallocated by the same ratio (see the note on `firstRatio()`).
        void SetFirstSize(float px);
        /// @brief The first panel's current main-axis size (pixels)
        /// @note Stores the target value we last wrote to it (already clamped by the minimum size / container,
        ///       and already including the first panel's own min/max clamping). In extreme cases layout may squeeze it further
        ///       (the container really does not fit), and this value is still the "intended value" -- precisely because of that,
        ///       the ratio can be restored exactly when the window is pulled back to its original size.
        float firstSize() const { return paneSize(0); }

        /// @brief The first panel's share of the available main-axis length (0~1)
        ///
        /// @details The split panel stores a ratio, not pixels -- this is a pitfall we hit:
        ///  when storing pixels, after the window switches from normal size to maximized (or back), the first panel keeps that pixel value,
        ///  so the "ratio" drifts with the window size: a 6:4 dragged under maximized becomes 9:1 when restored to a small window.
        ///  The user put it precisely: "the split size should be allocated according to the current window size".
        ///
        ///  So: dragging / `SetFirstSize` change the ratio; when the container main-axis length changes (resize / maximize /
        ///  restore), pixels are recomputed from this ratio. `firstSize()` and it are always consistent with each other.
        /// @note 0 = not yet determined (the next layout starts at 40%).
        float firstRatio() const { return paneRatio(0); }

        /// @brief Sets the ratio directly (0~1, clamped by the minimum size)
        void SetFirstRatio(float r);

        /// @brief Minimum main-axis size of the first panel (lower bound while dragging / setting; default 32)
        void SetMinFirst(float px);
        /// @brief Minimum main-axis size of the second panel (default 32)
        void SetMinSecond(float px);
        float minFirst() const { return minPane(0); }
        float minSecond() const { return minPane(1); }

        // -------------------------------------------------------------------
        //  Splitter bar appearance
        // -------------------------------------------------------------------

        /// @brief Thickness reserved for the splitter bar (also the gap between the two panels; default 6)
        void SetHandleWidth(float px);
        float handleWidth() const { return handleW_; }

        /// @brief Normal color of the splitter bar
        void SetHandleColor(const Color4f& c);
        /// @brief Hover / dragging color of the splitter bar
        void SetHandleActiveColor(const Color4f& c);
        /// @brief Corner radius of the splitter bar (pixels; applies only to the grip, not the normal thin line; 0 = square corners)
        void SetHandleRadius(float r);

        /// @brief Thickness of the grip while hovering / dragging (pixels, default 3; pass 0 = change color only, no thickening)
        /// @note The normal state is always a 1px thin line -- the splitter bar should not be a colored pillar.
        void SetHandleThickness(float px);
        float handleThickness() const { return handleThickness_; }

        /// @brief Inset at both ends of the grip (pixels, default 8) -- makes it look like a "grip" rather than "a whole bar"
        void SetHandleInset(float px);
        float handleInset() const { return handleInset_; }

        /// @brief Whether a drag is in progress right now
        bool isDragging() const { return dragging_; }

        // -------------------------------------------------------------------
        //  Orientation
        // -------------------------------------------------------------------

        /// @brief Switches the split orientation (true = left-right, false = top-bottom)
        /// @note After switching, the first panel size keeps the value from the previous orientation; `Invalidate()` triggers relayout.
        void SetHorizontal(bool on);
        /// @brief Whether the split is currently left-right
        bool isHorizontal() const { return horizontal_; }

        // -------------------------------------------------------------------
        //  Interaction
        // -------------------------------------------------------------------
        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseMove(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;
        void OnMouseLeave() override;

        /// @brief Shows the double arrow only over the splitter bar gap (with 2px tolerance)
        /// @note Uses `Widget::cursorAt` (with coordinates) -- the static `SetCursor` cannot express
        ///       "only when moved here". Left-right split gives `SizeWE`, top-bottom gives `SizeNS`;
        ///       during a drag it is always the double arrow (the pointer may already have left that 10px).
        Cursor cursorAt(float x, float y) const override;

        // -------------------------------------------------------------------
        //  Layout / paint / theme
        // -------------------------------------------------------------------
        // @brief First falls back on the first panel size (starts at 40% of the container main axis if never set), then runs Panel's linear arrangement
        void DoLayout() override;

        /// @brief Paints the background (base class) + the splitter bar
        void Paint(FrameCollector& fc) const override;

        /// @brief Takes the two splitter colors + corner radius from the theme (Panel does not receive the theme, so the base class is not called)
        void ApplyTheme(const Theme& t) override;

    protected:
        /// @brief Whether the second panel participates in the split (present and visible)
        bool secondVisible() const { return paneAt(1) != nullptr && paneAt(1)->isVisible(); }

        /// @brief Indices of the panels that take part in the split this frame (non-null and visible)
        std::vector<int> visiblePanes() const;

        /// @brief Splitter bar rectangle of gap `index` (gap i sits between visible panel i and i+1)
        /// @return false = index out of range / thickness is 0 / degenerate geometry
        bool handleRect(int index, float& x, float& y, float& w, float& h) const;

        /// @brief Which gap (px, py) falls on, -1 = none
        int handleAt(float px, float py) const;

        /// @brief Whether (px, py) falls on any splitter bar
        bool hitHandle(float px, float py) const { return handleAt(px, py) >= 0; }

        /// @brief Number of draggable gaps this frame
        int handleCount() const;

        /// @brief Writes a panel's main-axis size and flex grow
        void setPaneMain(Widget* w, float px, float grow);

        /// @brief Reads a panel's current main-axis size
        float mainSizeOf(const Widget* w) const;

        /// @brief Largest of SetMinPane and the panel's own SetMinWidth / SetMinHeight
        float minMainOf(int i) const;

        /// @brief Sets the first panel's main-axis size to px (legacy entry point of SetFirstSize)
        /// @param recordRatio whether to record this clamp result as the "user intent ratio"
        void applyFirstSize(float px, bool recordRatio = true);

    private:
        template<class T>
        T& setPaneAt(size_t idx, T&& w) {
            T& ref = Panel::AddChild(std::forward<T>(w));
            if (panes_.size() <= idx) {
                panes_.resize(idx + 1, nullptr);
                paneSizes_.resize(idx + 1, 0.0f);
                paneRatios_.resize(idx + 1, 0.0f);
                paneMins_.resize(idx + 1, 32.0f);
            }
            panes_[idx] = &ref;
            ref.SetFlexGrow(0.0f);
            if (!explicitRatios_) resetDefaultRatios();
            Invalidate();
            return ref;
        }

        Widget* paneAt(int i) const {
            return (i >= 0 && i < static_cast<int>(panes_.size())) ? panes_[i] : nullptr;
        }

        /// @brief Equal shares (except the classic 40/60 two-panel default) while the app has not set a size yet
        void resetDefaultRatios();

        /// @brief Makes the last panel absorb the remainder, so the shares always add up to 1
        void rebalanceRatios(int fixedIndex);

        /// @brief Available main-axis length shared by the panels (container minus the bars)
        float availableMainAxis() const;

        /// @brief Moves the bar at gap `index` by delta pixels (clamped by both neighbours' minimum sizes)
        void dragHandleBy(int index, float delta);

        bool  horizontal_ = true;    /// < left-right split?
        float handleW_ = 6.0f;       /// < splitter bar thickness = gap between the two panels
        float handleRadius_ = 2.0f;  /// < splitter bar corner radius

        std::vector<Widget*> panes_;      /// < panels in order (borrowed; heap addresses are stable)
        std::vector<float>   paneSizes_;  /// < main-axis size of each panel from the last layout
        std::vector<float>   paneRatios_; /// < share of the available main axis (last panel absorbs the remainder)
        std::vector<float>   paneMins_;   /// < minimum main-axis size of each panel
        bool explicitRatios_ = false;     /// < the app has set a size/ratio, so the default split no longer applies

        bool  dragging_ = false;
        int   dragHandle_ = -1;           /// < gap being dragged (-1 = none)
        float dragStartPos_ = 0.0f;       /// < main-axis coordinate at press
        std::vector<float> dragStartSizes_; /// < panel sizes at press (restored on every move, so the drag never accumulates)
        int   hoverHandle_ = -1;          /// < gap under the pointer (-1 = none)

        float   handleThickness_ = 3.0f;           /// < grip thickness while hovering / dragging
        float   handleInset_ = 8.0f;               /// < inset at both ends of the grip
        Color4f handleColor_{ 0, 0, 0, 0 };        /// < theme injection: normal
        Color4f handleActiveColor_{ 0, 0, 0, 0 };  /// < theme injection: hover / dragging
    };

} // namespace Kit
