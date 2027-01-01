#pragma once
#include "ZeLayoutBase.h"
#include "color4f.h"
#include "ZeSelfAction.h"    // Event callback protocol: self is injected by the library during dispatch

// Scroll layout: content may exceed the viewport, wheel scrolling, automatic clipping on overflow, and scroll bars are painted

namespace Kit {

    // Scroll direction.
    enum class ScrollDirection {
        Vertical,    // Vertical: single column downwards, Y scrolls when content is taller
        Horizontal,  // Horizontal: single row to the right, X scrolls when content is wider
        Both         // Both axes: wrapping flow, X and Y scroll together
    };

    class ScrollView : public LayoutBase {
    public:
        ScrollView();

        /// @brief Sets the scroll direction
        void SetScrollDirection(ScrollDirection dir);
        ScrollDirection scrollDirection() const {
            if (rejectIfMovedFrom(__func__)) return ScrollDirection::Vertical;
            return scrollDir_;
        }

        /// @brief Sets the horizontal scroll offset
        /// @param x Target offset;
        /// negative values are clamped to zero, and the upper bound is clamped by the next layout without rewriting the set value
        /// @note SetScroll before layout is safe: the upper bound is only applied in the next layout, so the position is restored after temporary content growth.
        void SetScrollX(float x);
        /// @brief Sets the vertical scroll offset; negative values are clamped to zero.
        /// The upper bound is clamped by the next layout and does not rewrite the set value.
        void SetScrollY(float y);
        /// @brief Sets the horizontal scroll offset with double precision (for extents beyond float's exact integer range)
        void SetScrollXExact(double x);
        /// @brief Sets the vertical scroll offset with double precision (for extents beyond float's exact integer range)
        void SetScrollYExact(double y);

        /// @brief Current horizontal scroll offset (intent value, not necessarily the one used on screen)
        /// @note Right after Set and before relayout, this may read a value not yet clamped by the upper bound;
        /// the getter does not clamp.
        /// To see the actual placement value, use `effectiveScrollX()`.
        float scrollX() const;
        /// @brief Current vertical scroll offset; may be unclamped before layout.
        float scrollY() const;
        /// @brief Double-precision variants of `scrollX()` / `scrollY()`;
        /// virtualized views with huge content extents use these to avoid float rounding.
        double scrollXExact() const {
            if (rejectIfMovedFrom(__func__)) return 0.0;
            return scrollX_;
        }
        double scrollYExact() const {
            if (rejectIfMovedFrom(__func__)) return 0.0;
            return scrollY_;
        }

        /// @brief Horizontal offset used by the last layout for actual placement = clamp(`scrollX()`, `maxScrollX()`)
        /// @details Painting (scroll bar thumb), scroll notifications, and hit testing should all use this value.
        /// Valid only after layout; before layout it may differ from the clamped intent.
        float effectiveScrollX() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            return static_cast<float>(effScrollX_);
        }
        /// @brief Vertical offset used by the last layout for actual placement (same as `effectiveScrollX()`)
        float effectiveScrollY() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            return static_cast<float>(effScrollY_);
        }
        double effectiveScrollXExact() const {
            if (rejectIfMovedFrom(__func__)) return 0.0;
            return effScrollX_;
        }
        double effectiveScrollYExact() const {
            if (rejectIfMovedFrom(__func__)) return 0.0;
            return effScrollY_;
        }

        /// @brief Current scroll upper bound (the amount by which content exceeds the viewport; written by the last layout)
        float maxScrollX() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            return static_cast<float>(maxScrollX_);
        }
        float maxScrollY() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            return static_cast<float>(maxScrollY_);
        }
        double maxScrollXExact() const {
            if (rejectIfMovedFrom(__func__)) return 0.0;
            return maxScrollX_;
        }
        double maxScrollYExact() const {
            if (rejectIfMovedFrom(__func__)) return 0.0;
            return maxScrollY_;
        }

        // Scroll notifications (outward events).
        // Fired only when the offset actually changes (wheel, scroll bar, track click, programmatic SetScrollX/Y);
        // no change means no fire.
        // Sender is injected by the library during dispatch and points to the entity in the tree.

        /// @brief Scroll callback type: parameters = the (x, y) offset after scrolling
        using ScrollAction = std::function<void(float, float)>;

        /// @brief Sets the scroll callback (without sender)
        /// @param cb Callback; pass empty to clear
        void SetOnScroll(ScrollAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
            onScroll_ = std::move(cb);
        }
        /// @brief Sets the scroll callback (with sender); register this to use the sender during scrolling
        /// @param cb Callback; `self` is the widget itself (use `Kit::As<ScrollView>` to get the concrete interface)
        /// @note Can be registered together with the no-sender version;
        /// during dispatch the no-sender version runs first, then the sender version.
        void SetOnScroll(SelfAction2<float, float> cb) {
            if (rejectIfMovedFrom(__func__)) return;
            selfOnScroll_ = std::move(cb);
        }

        // -------------------------------------------------------------------
        //  Scroll bar visibility & style
        // -------------------------------------------------------------------

        /// @brief Whether to draw the scroll bars and reserve their width (default true)
        /// @details One switch at the single choke point (`BarGeometry::visible`): when off, the bars are
        /// not painted, and every "yield to the scrollbar" path (thumb drag, track click, touch gesture
        /// starting on the bar) is disabled automatically -- wheel and touch-drag-the-content still
        /// scroll. The reserved bar width is released too, so content spans the full viewport.
        /// Typical use: scrollbars look out of place on a custom-styled page; keep scrolling, drop the chrome.
        /// @note Reading position stays programmable: `scrollY()` / `SetScrollY` keep working.
        void SetScrollBarVisible(bool on);
        /// @brief Whether scroll bars are currently drawn
        bool scrollBarVisible() const {
            if (rejectIfMovedFrom(__func__)) return true;
            return barsVisible_;
        }

        // ---- Bar style: each knob is independent; color overrides fall back to the theme when unset ----

        /// @brief Bar thickness in px (also the reserved width on that edge), clamped to >= 4
        /// @note Changing it relayouts: the reserved width is part of the layout input.
        void SetBarThickness(float px);
        /// @brief Minimum thumb length in px, clamped to >= 12 (a sliver thumb is undraggable)
        void SetBarMinThumb(float px);
        /// @brief Thumb corner radius in px (0 = square, the default; the SDF rect rounds it)
        void SetBarRadius(float px);
        /// @brief Overrides the track color (no longer follows the theme)
        void SetBarTrackColor(const Color4f& c);
        /// @brief Overrides the thumb color (no longer follows the theme)
        void SetBarThumbColor(const Color4f& c);
        /// @brief Drops both color overrides -- back to theme colors (`scrollbarTrack`/`scrollbarThumb`)
        void ResetBarColors();

        // Events: wheel scrolling + scroll bar dragging.
        // Wheel: Vertical scrolls Y, Horizontal scrolls X, Both scrolls Y by default (hold Shift to scroll X;
        // if Y has no scrollable space, scrolls X).
        // Mouse: drag the thumb to scroll;

        /// @brief Wheel scrolling; returns true only if the offset actually changed.
        bool OnMouseWheel(MouseEvent& e) override;

        /// @brief Left button press: on the thumb -> start dragging; on the track -> page one screen and take over dragging
        /// The scroll bar is painted by this widget itself, so its clicks must be handled here;
        /// returning true means the press belongs to the scroll bar and bubbling stops.
        bool OnMousePress(MouseEvent& e) override;

        /// @brief During drag: linearly maps back to the scroll offset by "the point where the thumb was grabbed"
        /// @note During dragging, `Window` sends all Move events back to the pressed widget, so moving the mouse off
        /// the scroll bar or even out of the window does not break it.
        bool OnMouseMove(MouseEvent& e) override;

        /// @brief Left button release: ends dragging; clears dragAxis_, otherwise the next move continues dragging.
        bool OnMouseRelease(MouseEvent& e) override;

        // Touch drag scrolling for mobile: raw touch events are handled here because a finger cannot hit the scroll bar.
        // Works alongside the mouse path;
        // a gesture starting on the scroll bar is yielded to the mouse path to avoid double-writing the offset.
        // Returns false when not dragging so the event keeps bubbling to the parent (foothold for nested scrolling).
        bool OnTouchBegin(TouchEvent& e) override;
        bool OnTouchUpdate(TouchEvent& e) override;
        bool OnTouchEnd(TouchEvent& e) override;
        bool OnTouchCancel(TouchEvent& e) override;

        // Clip region: clips to the visible area, not the content area; out-of-bounds children are clipped.
        bool clipChildrenRect(float& x, float& y, float& w, float& h) const override;

        // Scroll offset is applied to children as a paint/hit translation; child layout
        // coordinates stay stable, so scrolling never relayouts the content tree.
        bool childContentOffset(float& dx, float& dy) const override {
            if (rejectIfMovedFrom(__func__)) { dx = 0.0f; dy = 0.0f; return true; }
            dx = static_cast<float>(effScrollX_);
            dy = static_cast<float>(effScrollY_);
            return true;
        }

        void DoLayout() override;

        /// @brief Describes the scroll bar (track + thumb); position is computed from `scroll*_ / maxScroll*_`
        /// The scroll bar hugs the widget edge and spans the full height/width, not constrained by padding.
        /// In Both mode the two bars overlap at the bottom-right 8x8 corner; the later-painted horizontal bar wins.
        void Paint(FrameCollector& fc) const override;

        // Measurement protocol passthrough: pass "height depends on width" further up.
        // heightDependsOnWidth() must return true so the outer VBox asks;
        // hintHeightFor(width) forwards width to content and returns the wrapped height.
        // @brief When scrolling vertically, this view's height depends on the width given to it (the inner flow layout wraps)
        bool heightDependsOnWidth() const override;

        /// @brief The height this view (vertical scrolling) needs at the given available width
        /// @param availWidth The width the outer layer intends to give this view
        /// @return Content height after wrapping at that width plus top and bottom padding;
        /// falls back to the base class when not scrolling vertically
        float hintHeightFor(float availWidth) const override;

    protected:
        /// @brief Drops the scroll anchor when its child is detached/destroyed before storage is freed
        void OnChildRemoved(Widget& child) override;

        /// @brief Reserves space for the right vertical scroll bar (see LayoutBase::reservedRight)
        float reservedRight() const override;
        /// @brief Reserves space for the bottom horizontal scroll bar
        float reservedBottom() const override;

        /// @brief Whether client point (x, y) falls on either scroll bar (used to ignore drag starts)
        bool hitsScrollBar(float x, float y) const { return scrollBarAxisAt(x, y) != 0; }

        /// @brief Applies content-derived scroll bounds after a custom layout pass (virtualized subclasses use this
        /// instead of ScrollView's linear layout). Updates maxScroll*, recomputes effective offsets, and fires the
        /// scroll notification when the effective offset changes.
        void applyScrollBounds(double maxX, double maxY);

        /// @brief Internal hook fired before user scroll callbacks whenever the effective offset changes.
        /// Subclasses with custom content layout use it to stay in sync without replacing the public callbacks.
        virtual void onScrollOffsetChanged(double x, double y) { (void)x; (void)y; }

    private:
        /// @brief Synchronizes the size policy with the current scroll direction (scroll axis = Expanding, see .cpp notes)
        /// @note Called once in the constructor and once in `SetScrollDirection`; both must share the same source.
        void syncSizePolicy();

        /// @brief Fires the scroll notification after the offset actually changes (no-arg version first, self version after)
        /// @note Single funnel: both SetScrollX/Y and DoLayout's clamping must notify, avoiding writing it twice.
        /// @param x,y The actually visible offset (SetScroll* passes the intent value, DoLayout passes the effective value)
        void notifyScrolled(double x, double y);

        /// @brief Shared implementation of SetScrollX / SetScrollXExact (negative/non-finite clamps to 0)
        void setScrollXValue(double x);
        /// @brief Shared implementation of SetScrollY / SetScrollYExact
        void setScrollYValue(double y);

        // Scroll bar geometry: single source of truth for paint and mouse hit testing (drag/page).
        // Track/thumb rects, upper bound and current offset are packed into one value read by both sides.
        // visible=false when the axis is excluded, has no scrollable space, or size is 0.
        struct BarGeometry {
            bool  visible   = false;
            float trackX = 0.0f, trackY = 0.0f, trackW = 0.0f, trackH = 0.0f;  /// < Track (hugs the widget edge, spans the full length)
            float thumbX = 0.0f, thumbY = 0.0f, thumbW = 0.0f, thumbH = 0.0f;  /// < Thumb
            double maxScroll = 0.0;   /// < Scroll upper bound for that axis (a bar exists only if > 0)
            double scroll    = 0.0;   /// < Current offset for that axis (already clamped within the upper bound)
        };

        /// @brief Geometry of the right vertical scroll bar (`visible=false` when the direction excludes Y / no overflow)
        BarGeometry verticalBarGeometry() const;
        /// @brief Geometry of the bottom horizontal scroll bar (`visible=false` when the direction excludes X / no overflow)
        BarGeometry horizontalBarGeometry() const;

        /// @brief Which available scroll bar (x,y) falls on: 0 = neither, 1 = horizontal, 2 = vertical;
        /// same encoding as dragAxis_.
        /// @note Hit priority matches Paint's draw order: in Both mode the horizontal bar is checked first.
        /// @note Painting, mouse press and touch takeover must all use this one criterion, or visible and hit bars misalign.
        int scrollBarAxisAt(float x, float y) const;

        // Records the viewport top edge as a percentage into a child item;
        // call at the end of each layout, since child heights are only final then.
        // @brief Records "at what percentage of which child item the viewport top edge falls" (called at the end of each layout)
        void captureAnchor();

        /// @brief Anchor child item (weak reference: checked against `children()` before use)
        /// Used only for pointer comparison, never dereferenced, so a deleted child item does not cause a dangling access.
        Widget* anchorChild_ = nullptr;
        float   anchorTY_ = 0.0f;      /// < Vertical ratio of the viewport top within the anchor child item (0 = top edge, 1 = bottom edge)
        float   anchorTX_ = 0.0f;      /// < Horizontal ratio of the viewport left within the anchor child item
        bool    anchorValid_ = false;

        ScrollDirection scrollDir_ = ScrollDirection::Vertical;

        // ---- Scroll bar visibility & style (SetScrollBarVisible / SetBar* family) ----
        bool barsVisible_ = true;         /// < Paint + reserve width for the bars?
        float barThickness_ = 8.0f;       /// < Bar thickness; was the kBarThickness constant
        float barMinThumb_  = 24.0f;      /// < Minimum thumb length; was the kMinThumb constant
        float barRadius_    = 0.0f;       /// < Thumb corner radius (0 = square)
        bool  barTrackSet_  = false;      /// < Track color overridden?
        Color4f barTrackColor_;           /// < Override color (used when barTrackSet_)
        bool  barThumbSet_  = false;      /// < Thumb color overridden?
        Color4f barThumbColor_;           /// < Override color (used when barThumbSet_)

        // scroll*_ = intent (set by user/program, kept non-negative);
        // effScroll*_ = clamp(intent, upper bound) used for placement this layout.
        // Keep them separate: merging lets a transient bound of 0 (viewport taller than content, collapse frame, loose measure) overwrite intent,
        // permanently losing the user's reading position. Clamping only affects display, never the stored intent.
        // Kept in double: virtualized views have content extents beyond float's exact integer
        // range (10^7 rows x 26 px), and wheel / bar dragging must stay pixel-exact out there.
        double scrollX_ = 0.0;
        double scrollY_ = 0.0;
        double effScrollX_ = 0.0;
        double effScrollY_ = 0.0;
        double maxScrollX_ = 0.0;
        double maxScrollY_ = 0.0;

        // ---- Touch drag scrolling state ----
        // @brief Drag threshold (logical pixels): the finger must move beyond it to count as "dragging" rather than "clicking".
        // Too small, a click tremor is judged a drag and buttons cannot be pressed;
        // too large, the drag start is eaten and feels sticky.
        static constexpr float kTouchSlop = 8.0f;

        /// @brief Gesture start point and content offset at that time;
        /// the whole drag is computed relative to the start point, no incremental accumulation.
        /// @note Relative start point avoids error accumulation and lets content growing/shrinking during the drag converge naturally (clamping applies only to the target value).
        bool  touchActive_ = false;    /// < Finger is down (not yet judged as a drag)
        bool  touchDragging_ = false;  /// < Threshold exceeded, dragging the content
        int   touchAxis_ = 0;          /// < 1 = horizontal, 2 = vertical, 0 = undetermined
        float touchStartX_ = 0.0f;
        float touchStartY_ = 0.0f;
        double touchStartScrollX_ = 0.0;
        double touchStartScrollY_ = 0.0;

        /// @brief Which scroll bar is being dragged: 0 = none, 1 = horizontal bar, 2 = vertical bar
        int   dragAxis_ = 0;
        /// @brief Thumb-relative grab offset in pixels, captured at press time and held constant during the drag.
        /// Prevents the thumb from jumping under the mouse when pressed.
        float dragGrab_ = 0.0f;

        // Scroll callbacks (std::function is movable and is moved along with this class's implicit move constructor by AddChild).
        // The two signatures are stored separately: the no-sender version and the sender version do not affect each other and may be registered together (both are called during dispatch).
        ScrollAction              onScroll_;      /// < Scroll callback (without sender)
        SelfAction2<float, float> selfOnScroll_;  /// < Scroll callback (with sender)
    };
}
