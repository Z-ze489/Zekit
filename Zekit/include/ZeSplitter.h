/// @file ZeSplitter.h
/// @brief Kit::Splitter -- panes in a row or column, with draggable bars between them
/// @details Inherits Kit::Panel;
/// fixes the size relationship between the panes and turns every gap between them into a draggable splitter bar.

#pragma once
#include "ZePanel.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <algorithm>
#include <utility>
#include <vector>

namespace Kit {

    /// @brief Split panel: panes in a row or column, with draggable bars between them
    class Splitter : public Panel {
    public:
        // Theme section patched by `Kit::style<Splitter>`; declared here so a type is never given a section it does not read.
        static SplitterStyle& StyleSlot(Theme& t) { return t.splitter; }
        /// @brief Constructs the split panel
        /// @param horizontal true = left-right split (bar vertical, first panel left);
        /// false = top-bottom split (bar horizontal, first panel top)
        explicit Splitter(bool horizontal = true);

        // Children
        /// @brief Sets the first panel (left / top).
        /// @param w an lvalue is moved internally, same semantics as Panel::AddChild.
        /// @return reference to the copy in the tree (reference is stable).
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

        // Per-panel size (panels other than the last).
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

        // Size

        /// @brief Sets the first panel's main-axis size (pixels; clamped by the minimum size and the container size)
        /// @note The pixel value is converted to a ratio and stored;
        /// on window resize / maximize restore the first panel is reallocated by that ratio.
        void SetFirstSize(float px);
        /// @brief The first panel's current main-axis size (pixels)
        /// @note Returns the last value written, already clamped by the minimum size and the first panel's own min/max;
        /// layout may squeeze it further.
        /// This is the intended value, so the ratio can be restored exactly when the window returns to its original size.
        float firstSize() const { return paneSize(0); }

        /// @brief The first panel's share of the available main-axis length (0~1)
        /// Dragging and SetFirstSize change the ratio;
        /// on resize/maximize/restore pixels are recomputed from it, so firstSize() stays consistent.
        /// @note 0 = not yet determined (the next layout starts at 40%).
        float firstRatio() const { return paneRatio(0); }

        /// @brief Sets the ratio directly (0~1, clamped by the minimum size)
        void SetFirstRatio(float r);

        /// @brief Sets the initial ratio used by double-click reset (and applies it as the current ratio)
        /// @param r first panel's share of the available main axis (0~1)
        /// @note Double-clicking a splitter bar restores the most recent initial ratio, or the ratio
        /// recorded by the first layout when this was never called.
        void SetInitialRatio(float r);
        /// @brief Ratio that a double-click reset returns to (0 = not set yet)
        float initialRatio() const {
            return !initialRatios_.empty() ? initialRatios_[0] : initialRatioValue_;
        }

        /// @brief Minimum main-axis size of the first panel (lower bound while dragging / setting; default 32)
        void SetMinFirst(float px);
        /// @brief Minimum main-axis size of the second panel (default 32)
        void SetMinSecond(float px);
        float minFirst() const { return minPane(0); }
        float minSecond() const { return minPane(1); }

        // Splitter bar appearance.

        /// @brief Thickness reserved for the splitter bar (also the gap between adjacent panes; default 6)
        void SetHandleWidth(float px);
        float handleWidth() const { return handleW_; }

        /// @brief Normal color of the splitter bar
        void SetHandleColor(const Color4f& c);
        /// @brief Hover / dragging color of the splitter bar
        void SetHandleActiveColor(const Color4f& c);
        /// @brief Corner radius of the splitter bar in pixels; applies only to the grip, not the thin line;
        /// 0 = square corners.
        void SetHandleRadius(float r);

        /// @brief Thickness of the grip while hovering / dragging (pixels, default 3;
        /// pass 0 = change color only, no thickening)
        /// The normal state is always a 1px thin line.
        void SetHandleThickness(float px);
        float handleThickness() const { return handleThickness_; }

        /// @brief Inset at both ends of the grip in pixels (default 8), making it look like a grip rather than a whole bar.
        void SetHandleInset(float px);
        float handleInset() const { return handleInset_; }

        /// @brief Whether a drag is in progress right now
        bool isDragging() const { return dragging_; }

        // Orientation

        /// @brief Switches the split orientation (true = left-right, false = top-bottom)
        /// @note After switching, the first panel size keeps the value from the previous orientation;
        /// call `Invalidate()` to relayout.
        void SetHorizontal(bool on);
        /// @brief Whether the split is currently left-right
        bool isHorizontal() const { return horizontal_; }

        // Interaction

        /// @brief Opt-in keyboard focus for the splitter bar (default off)
        /// @note Enabling makes the splitter a Tab stop; once focused, arrow keys adjust the active bar
        /// (8px per press, 32px with Shift) and Home / End push it to the minimum / maximum.
        void SetHandleFocusable(bool on) {
            if (rejectIfMovedFrom(__func__)) return;
                handleFocusable_ = on; Widget::SetFocusable(on); }        /// @brief Whether keyboard focus for the splitter bar is enabled
        bool handleFocusable() const { return handleFocusable_; }
        /// @brief Hides Widget::SetFocusable: enabling focus also opts into handle keyboard input
        void SetFocusable(bool focusable) {
            if (rejectIfMovedFrom(__func__)) return;
                SetHandleFocusable(focusable); }
        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseMove(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;
        bool OnKeyPress(KeyEvent& e) override;
        void OnFocusIn() override;
        void OnFocusOut() override;
        void OnMouseLeave() override;

        /// @brief Shows the double arrow only over the splitter bar gap (with 2px tolerance)
        /// @note Uses `Widget::cursorAt` (with coordinates); the static `SetCursor` cannot express "only when moved here".
        /// Left-right split gives `SizeWE`, top-bottom gives `SizeNS`; during a drag it is always the double arrow.
        Cursor cursorAt(float x, float y) const override;

        // @brief First falls back on the first panel size (starts at 40% of the container main axis if never set), then runs Panel's linear arrangement
        void DoLayout() override;

        /// @brief Paints the background (base class) + the splitter bar
        void Paint(FrameCollector& fc) const override;
        bool fadesWhenDisabled() const override { return true; }

        /// @brief Takes the two splitter colors + corner radius from the theme;
        /// the base class is not called since Panel does not receive the theme.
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

        /// @brief Restores the pane ratios to the most recent initial ratio / first-layout ratio
        void resetToInitialRatio();
        /// @brief Snapshots the current ratios as the first-layout reset target (once)
        void captureInitialRatios();

        bool  horizontal_ = true;    /// < left-right split?
        float handleW_ = 6.0f;       /// < splitter bar thickness = gap between adjacent panes
        float handleRadius_ = 2.0f;  /// < splitter bar corner radius

        std::vector<Widget*> panes_;      /// < panels in order (borrowed; heap addresses are stable)
        std::vector<float>   paneSizes_;  /// < main-axis size of each panel from the last layout
        std::vector<float>   paneRatios_; /// < share of the available main axis (last panel absorbs the remainder)
        std::vector<float>   paneMins_;   /// < minimum main-axis size of each panel
        bool explicitRatios_ = false;     /// < the app has set a size/ratio, so the default split no longer applies
        bool laidOut_ = false;            /// < whether a layout has completed at least once
        bool laidOutHorizontal_ = true;   /// < orientation of the most recent completed layout

        bool  dragging_ = false;
        int   dragHandle_ = -1;           /// < gap being dragged (-1 = none)
        float dragStartPos_ = 0.0f;       /// < main-axis coordinate at press
        std::vector<float> dragStartSizes_; /// < panel sizes at press (restored on every move, so the drag never accumulates)
        int   hoverHandle_ = -1;          /// < gap under the pointer (-1 = none)

        float   handleThickness_ = 3.0f;           /// < grip thickness while hovering / dragging
        float   handleInset_ = 8.0f;               /// < inset at both ends of the grip
        Color4f handleColor_{ 0, 0, 0, 0 };        /// < theme injection: normal
        Color4f handleActiveColor_{ 0, 0, 0, 0 };  /// < theme injection: hover / dragging

        bool  handleFocusable_ = false;            /// < opt-in keyboard focus for the bar
        int   focusHandle_ = 0;                    /// < bar adjusted by the keyboard when focused
        long long lastPressMs_ = 0;                /// < last left press timestamp (double-click detection)
        int   lastPressHandle_ = -1;
        float lastPressX_ = 0.0f;
        float lastPressY_ = 0.0f;

        std::vector<float> initialRatios_;         /// < ratios a double-click reset returns to
        bool  initialCaptured_ = false;            /// < first-layout snapshot taken
        bool  initialRatioSet_ = false;            /// < SetInitialRatio was called explicitly
        bool  initialRatioPending_ = false;        /// < SetInitialRatio called before panes existed
        float initialRatioValue_ = 0.0f;           /// < pending / recorded initial first-pane ratio
    };

} // namespace Kit
