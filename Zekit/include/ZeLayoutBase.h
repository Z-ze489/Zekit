// ZeLayoutBase.h
// Shared base for layout containers: axis alignment, spacing, padding, clip rect.
// Subclasses only configure FlexStyle and override DoLayout() / Paint().

#pragma once

#include "ZeWidget.h"
#include "ZeFlexStyle.h"
#include "ZeSelfAction.h"   // Event protocol: self is injected by the library

#include <algorithm>   // std::max (non-negative clamp in effectiveWidth/Height)
#include <span>        // std::span - visibleChildrenBuf() 的免分配视图
#include <unordered_map>   // measuredH_ (height cache for width-dependent children)

namespace Kit {

    // Padding on all four sides (content inset relative to the widget rect)
    struct LayoutPadding {
        float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;
    };

    // Common base class for layout containers.
    // Owns FlexStyle and implements axis alignment, spacing, padding and dirty-flag relayout.
    // Per-child properties (margin / flexGrow / alignSelf) live on Widget.

    class LayoutBase : public Widget {
    public:
        // 帧前统一触发布局回调（L3）时需要读取本类的回调存储。
        friend class Window;
        LayoutBase() = default;
        // L3：析构时把本容器从窗口的"帧前统一触发"队列中摘除（避免悬挂指针）。
        // 定义在 ZeLayoutBase.cpp；此刻 window()/parent_ 仍有效。
        ~LayoutBase() override;

        LayoutBase(const LayoutBase&) = delete;
        LayoutBase& operator=(const LayoutBase&) = delete;

        // Move is required by value takeover (AddChild / AddWidget move the widget in).
        // All members are trivially movable, so the default move carries the whole tree.
        LayoutBase(LayoutBase&&) noexcept = default;
        LayoutBase& operator=(LayoutBase&&) = delete;   // Address is immutable once attached

        // Layout style (typed access to FlexStyle)
        // Main axis direction (VBox = Column, HBox = Row)
        void SetDirection(FlexDirection d);
        FlexDirection direction() const {
            if (rejectIfMovedFrom(__func__)) return FlexDirection::Row;
            return style_.direction;
        }

        // Main axis alignment (how leftover space is distributed).
        // With flexGrow children the extra space goes to them first;
        // justify only handles what they cannot take because their min/max clamps them.
        void SetJustify(JustifyContent j);
        JustifyContent justify() const {
            if (rejectIfMovedFrom(__func__)) return JustifyContent::Start;
            return style_.justifyContent;
        }

        /// @brief Cross-axis alignment
        /// @note AlignItems::Stretch 会覆盖子控件的交叉轴尺寸；子控件显式设过尺寸时需对其 SetAlignSelf(AlignItems::Start/Center/End) 才生效。
        void SetAlign(AlignItems a);
        AlignItems align() const {
            if (rejectIfMovedFrom(__func__)) return AlignItems::Stretch;
            return style_.alignItems;
        }

        /// @brief Spacing between children (pixels)
        void SetSpacing(float spacing);
        float spacing() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            return style_.columnGap;
        }
        /// @brief Row spacing between wrapped rows (pixels)
        float rowSpacing() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            return style_.rowGap;
        }

        /// @brief Row and column spacing (corresponds to CSS gap; a single value means both are equal)
        void SetGap(float rowGap, float columnGap);

        /// @brief Sets the padding on all four sides (pixels)
        void SetPadding(float left, float top, float right, float bottom);
        void SetPadding(float horizontal, float vertical);

        const LayoutPadding& padding() const {
            static const LayoutPadding kEmpty{};
            if (rejectIfMovedFrom(__func__)) return kEmpty;
            return padding_;
        }

        // Child management: AddChild / AddWidget take ownership of the widget's value and reuse Widget's storage mechanism.
        /// @brief Moves a widget into this layout, which takes over its lifetime and arranges it.
        /// @param child Widget value (an lvalue is moved internally).
        /// @return Stable reference to the widget's new location in the tree.
        /// @note Goes through addWidgetValue, so it does not trigger Widget::AddWidget's deprecation diagnostic.
        template<class T>
        T& AddChild(T&& child) {
            return this->addWidgetValue(std::forward<T>(child));
        }

        /// @brief Same as AddChild; hides the deprecated Widget::AddWidget overload set in derived layout classes.
        /// @param child Widget value (an lvalue is moved internally)
        /// @return Reference to the new location in the tree; the reference is stable
        template<class T>
        T& AddWidget(T&& child) {
            return this->addWidgetValue(std::forward<T>(child));
        }

        // @brief Marks the layout as needing re-arrangement (performed on the next EnsureLayout)
        void Invalidate();

        // Container layout-input change notification (outward event); same signal as Widget::notifyLayoutInputChanged.
        // Sender is injected by the library during dispatch and points to the entity in the tree (see ZeSelfAction.h).
        // WARNING: Do not change child layout properties inside the callback;
        // it re-triggers this notification and causes layout self-excitation.

        /// @brief Layout-input change callback type (without sender)
        using LayoutChangedAction = std::function<void()>;

        /// @brief Sets the layout-input change callback (without sender)
        void SetOnLayoutChanged(LayoutChangedAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
            onLayoutChanged_ = std::move(cb);
        }
        /// @brief Sets the layout-input change callback (with-sender version)
        /// @param cb Callback; `self` is this container itself (use `Kit::As<...>` to get the concrete interface)
        /// @note Can be registered together with the no-sender version;
        /// during dispatch the no-sender version runs first, then the sender version.
        void SetOnLayoutChanged(SelfAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
            selfOnLayoutChanged_ = std::move(cb);
        }

        /// @brief If dirty, immediately re-arranges child geometry (idempotent; normally called by Window each frame)
        void EnsureLayout();

        /// @brief Concrete arrangement algorithm for this direction (implemented by subclasses;
        /// writes child geometry + content size)
        /// @warning The implementation must call `LayoutAccess::RestorePref` on all children at the start, or the previous round's result pollutes this round's baseline.
        /// @warning `layoutLinear` / `layoutFlow` already do this; do not forget it when writing your own `DoLayout`.
        virtual void DoLayout() = 0;

        /// @brief Establishes a clip region for children: returns the content visible area (client-area absolute coordinates)
        /// @note Overrides Widget::clipChildrenRect -- Window automatically Push/Pop when recursively rendering children.
        bool clipChildrenRect(float& x, float& y, float& w, float& h) const override;

        /// @brief A layout container arranges its children, so the base class's "wrong place" runtime diagnostic no longer triggers.
        /// @note See `Widget::arrangesChildren` and `Widget::reportMisplacedChild`.
        bool arrangesChildren() const override { return true; }

        /// @brief True only when children are laid out by this container and the last layout pass
        ///        verified that none of the children has children of its own.
        bool childrenLeafOnly() const override { return childLeavesKnown_ && childrenAreLeaves_; }

        /// @brief True while this container is executing its DoLayout pass.
        bool performingLayout() const override { return laying_; }

        /// @brief Child extents along the main axis from the last linear layout, aligned with
        ///        children() in layout (unscrolled) coordinates. Used by paint to skip the
        ///        offscreen part of huge linear lists.
        struct LinearSpan { float start = 0.0f; float end = 0.0f; };
        /// @return 0 = not available, 1 = vertical (Y), 2 = horizontal (X)
        int linearSpanAxis() const { return linearSpanAxis_; }
        const std::vector<LinearSpan>& linearSpans() const { return linearSpans_; }

        /// @brief Restricts [begin, end) over children() to children intersecting the main-axis
        ///        interval [lo, hi] using the cached linear spans; falls back to the full range
        ///        when the spans do not match the current child list.
        void visibleLinearRange(float lo, float hi, std::size_t& begin, std::size_t& end) const;

        /// @brief Arrangement result: content-area width (the maximum width occupied by children)
        float contentWidth() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            return contentW_;
        }
        /// @brief Arrangement result: content-area height (the maximum height occupied by children)
        float contentHeight() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            return contentH_;
        }

        // Measurement protocol: container self-reported size (aggregated children + own padding).
        /// @brief Container self-reported width (default = max of children's effective widths + left/right padding)
        /// Return value already includes padding; the parent must not add it again. With 0 children, returns the padding sum.
        /// Overrides Widget::hintWidth(), defaulting to prefWidth().
        float hintWidth() const override;

        /// @brief Container self-reported height (default = sum of children's effective heights + spacing + top/bottom padding)
        /// @note This is the algorithm when the main axis is vertical. `FlowLayout` overrides it with the "after wrapping by width" result.
        float hintHeight() const override;

        /// @brief Height this container needs at the given available width.
        /// @param availWidth Content width the parent plans to give, excluding this container's padding.
        /// @return Natural height at this width, including top/bottom padding.
        /// Default forwards to hintHeight(); FlowLayout overrides it to do a real wrap trial.
        /// @note Declared by `Widget` (defaults to forwarding `hintHeight()`);
        /// this override is the wrapping-container implementation.
        float hintHeightFor(float availWidth) const override;

        /// @brief Whether this container's height depends on width.
        /// @return true = parent must fix width first, then call `hintHeightFor(width)` for the height.
        /// True if any visible child's height depends on width; missing this yields a silent wrong height.
        bool heightDependsOnWidth() const override;

    protected:
        // Self-reported size of strip-style containers (shared by toolbar / status bar).
        /// @brief Self-reported width of a horizontal strip: sum(effective width + both margins) + spacing + left/right padding.
        /// @param gap Spacing between children (normally pass `spacing()`; 0 = not included).
        /// @return Natural total width (with no children, just the left/right padding).
        /// Only meaningful in horizontal semantics; for vertical containers use the hintHeight() family.
        float stripHintWidth(float gap) const;

        /// @brief Self-reported height of a strip: tallest visible child (incl. top/bottom margins) + top/bottom padding.
        /// @return Natural total height;
        /// with no children it is just the padding, so callers needing a fallback must check for 0.
        /// Cross axis takes the maximum, not the sum, so height does not grow with the number of children.
        float stripHintHeight() const;

        // Re-arrangement triggers
        /// @brief Marks this layout for re-arrangement when a child's layout properties change.
        /// Callers need not call Invalidate() after SetSize/SetMargin/SetFlexGrow/SetVisible.
        /// Geometry written back during arrangement is filtered by the laying_ gate and does not re-trigger.
        void OnLayoutInputChanged() override;
        // Arrangement helpers (reused by subclass DoLayout)
        // @brief Top-left corner of the content box (client-area absolute coordinates, padding already included)
        float contentLeft() const { return x() + padding_.left; }
        float contentTop() const { return y() + padding_.top; }

        /// @brief Available width and height of the content box (= own width/height - left/right/top/bottom padding - reserved space, always >= 0)
        float contentAvailableW() const;
        float contentAvailableH() const;

        /// @brief Width reserved at the right edge of the content area (scrollbar space; always 0 for ordinary layouts)
        /// Deducted by contentAvailableW(), so arrangement and the child clip region avoid this strip;
        /// without it, opaque children would cover the scrollbar.
        virtual float reservedRight() const { return 0.0f; }
        /// @brief Height reserved at the bottom edge of the content area (horizontal scrollbar space;
        /// always 0 for ordinary layouts)
        virtual float reservedBottom() const { return 0.0f; }

        /// @brief List of visible child widgets (arrangement skips hidden items)
        std::vector<Widget*> visibleChildren() const;

        /// @brief Whether a direct child participates in layout, measurement and linear arrangement.
        /// @param child Direct child to test; never null.
        /// @return true = arrange the child normally; false = the child is positioned by the owner.
        /// @note Default returns true. Sidebar overrides it to position its rich header/footer panels itself,
        ///       so their geometry is independent of the item area while they still paint and receive input.
        virtual bool includesChildInLayout(const Widget* child) const {
            (void)child;
            return true;
        }

        /// @brief Measures the container along both axes in one pass (fills both hint caches).
        void computeHintPair(float& outW, float& outH) const;

        /// @brief Whether EnsureLayout already restored every direct child's pref size this round.
        bool childrenPrefsRestoredThisRound() const;

        /// @brief visibleChildren() 的免分配版本：把可见子项写入内部复用缓冲并返回视图。
        /// @return 指向内部缓冲的 span；下一次调用（含任何内部测量）会覆盖内容，请勿跨调用持有。
        /// @note 库内所有布局算法已改走此入口（每轮布局省去多次堆分配）；
        ///       保留 visibleChildren() 仅为公开派生类的兼容入口。
        std::span<Widget*> visibleChildrenBuf() const;

        // Measurement protocol helpers: uniformly decide "how big this child wants to be"
        /// @brief The child's effective width: pref if the user set it, otherwise hint.
        /// @param c Child widget (non-null)
        /// @return prefWidth() if > 0, else hintWidth(), clamped to non-negative
        /// @note Virtual; ScrollView overrides it to inject height re-measured once width is known.
        virtual float effectiveWidth(const Widget* c) const {
            const float p = c->prefWidth();
            if (p > 0.0f) return p;
            const float hint = std::max(c->cachedHintWidth(), 0.0f);
            if (hint > 0.0f) return hint;
            // Empty content widgets (no text/icon) fall back to their default size,
            // matching Widget::restorePrefSize; otherwise they would reserve 0 space.
            return std::max(c->defaultWidth(), 0.0f);
        }

        /// @brief The child's effective height: use pref if the user set it, otherwise ask hint.
        /// Query order is pref > measured value > hint;
        /// the measured value comes from hintHeightFor(available width) via measureWidthDependentHeights.
        /// ScrollView overrides this with its own cache.
        virtual float effectiveHeight(const Widget* c) const {
            const float p = c->prefHeight();
            if (p > 0.0f) return p;

            auto it = measuredH_.find(c);
            if (it != measuredH_.end()) return std::max(it->second, 0.0f);

            const float hint = std::max(c->cachedHintHeight(), 0.0f);
            if (hint > 0.0f) return hint;

            // See effectiveWidth: empty content widgets use their default height.
            return std::max(c->defaultHeight(), 0.0f);
        }

        /// @brief Gets the child's desired main-axis length by main-axis direction, including both margins.
        /// @param vertical true = main axis is Y
        /// @note Reused by `layoutLinear` / `layoutFlow` to avoid writing the ternary expression twice.
        float effectiveMain(const Widget* c, bool vertical) const {
            const Margin& m = c->margin();
            return vertical ? (effectiveHeight(c) + m.top + m.bottom)
                            : (effectiveWidth(c) + m.left + m.right);
        }

        /// @brief Measures children whose height depends on width, using the container's available width.
        /// @note Called by layoutLinear(true) after restoring sizes and before computing total main-axis occupancy.
        /// Results are stored in measuredH_ and injected via effectiveHeight() at query time, since RestorePref would wipe written sizes.
        void measureWidthDependentHeights();

        /// @brief Child -> height measured this round under the available width (only for vertical, "height depends on width", unset-height items)
        /// @see measureWidthDependentHeights
        mutable std::unordered_map<const Widget*, float> measuredH_;

        /// @brief Main-axis distribution: converts freeLen remaining space by justify into "first-item offset + extra inter-item spacing"
        /// @param[in] freeLen Main-axis remaining space (>=0); @param[in] n Number of children
        /// @param[out] lead Offset of the first item's start;
        /// @param[out] gap Extra spacing between adjacent items (applied on top of spacing)
        void mainAxisDistribution(float freeLen, size_t n, float& lead, float& gap) const;

        /// @brief Cross-axis alignment: computes the child's position/size on the cross axis given crossLen available length
        /// @param[in] align The effective alignment;
        /// caller must resolve it first via effectiveAlign (child's alignSelf if set, else container's alignItems)
        /// @param[out] size When Stretch, this return value is unused: returns crossLen without margins;
        void alignCrossAxis(AlignItems align, float crossLen, float childCrossSize,
                            float& pos, float& size) const;

        /// @brief The child's "effective alignment" on the cross axis: explicit alignSelf overrides the container's alignItems
        AlignItems effectiveAlign(const Widget* child) const {
            return child->hasAlignSelf() ? child->alignSelf() : style_.alignItems;
        }

        // Arrangement algorithms shared by VBox/HBox/Flow and ScrollView to avoid multiple copies.
        // Placement uniformly adds scrollOffsetX_/scrollOffsetY_ (always 0 except ScrollView, which sets it via SetScrollOffset).
        // Linear stacking and wrapping flow each have one implementation; scrolling just shifts the start point.

        /// @brief Linear stacking (single main axis): shared by VBox(vertical=true) / HBox(vertical=false) /
        /// ScrollView-Vertical / ScrollView-Horizontal
        void layoutLinear(bool vertical);
        /// @brief Horizontal wrapping flow (shared by Flow / ScrollView-Both)
        void layoutFlow();

        /// @brief Sets the scroll offset (only used by ScrollView; always 0 for ordinary layouts)
        void setScrollOffset(float sx, float sy);

        FlexStyle     style_;                 /// < Layout style (direction/alignment/spacing)
        LayoutPadding padding_;               /// < Padding

        // Arrangement result (written by DoLayout)
        float contentW_ = 0.0f;
        float contentH_ = 0.0f;

        // Scroll offset added to child start positions when placing; always 0 for ordinary layouts, used by ScrollView.
        float scrollOffsetX_ = 0.0f;
        float scrollOffsetY_ = 0.0f;

        // Pre-layout geometry snapshot of direct children, used by EnsureLayout to decide
        // whether the pass actually moved/resized anything (no hit-index rebuild when not).
        struct ChildGeom { float x, y, w, h; };
        std::vector<ChildGeom> prevChildGeom_;

        // Per-item effective sizes captured once per linear layout (avoids re-measuring
        // children in the place loop).
        std::vector<float> effW_;
        std::vector<float> effH_;

        // Cached linear-layout child extents (see linearSpans / visibleLinearRange).
        std::vector<LinearSpan> linearSpans_;
        int   linearSpanAxis_ = 0;      // 0 = none, 1 = vertical, 2 = horizontal

        // "Every direct child has no children" snapshot from the last layout round.
        // Lets Window skip recursive setup walks into huge leaf lists; reset whenever
        // layout input changes so a newly attached grandchild can never be skipped.
        bool  childLeavesKnown_ = false;
        bool  childrenAreLeaves_ = true;

        // Dirty flag
        bool  dirty_ = true;
        /// @brief "Ancestors were already notified about this dirty stretch"
        /// Upward propagation marks every ancestor on the first change and then stops at
        /// the first node that already has this flag set, so bulk/deep edits cost O(1)
        /// per change instead of walking to the root each time. Reset whenever the node
        /// is laid out (EnsureLayout) or re-dirtied by a non-propagating path (Invalidate).
        bool  dirtyPropagated_ = false;
        /// @brief "Currently executing DoLayout" gate (see OnLayoutInputChanged)
        /// @note Only a not-yet-mounted new widget can be moved (the AddChild case), and then it must be false, so this is safe.
        bool  laying_ = false;

        /// @brief "Currently propagating layout-input change upward" gate (see OnLayoutInputChanged)
        /// When a child changes, this container continues notifying its own parent up to the root, so every ancestor re-measures.
        /// This gate ensures the same input is processed only once per node along the chain.
        bool  propagating_ = false;

        /// @brief RAII guard for the gate: sets on construction, restores the value before entry on destruction.
        /// @note Restoring the prior value (not hard-setting false) keeps nested calls safe;
        /// a hand-written set/reset leaks the flag on early return.
        /// @note A leaked flag swallows all child property changes (symptom: "changed it, no effect").
        struct LayoutScope {
            bool&      flag;
            const bool prev;
            explicit LayoutScope(bool& f) : flag(f), prev(f) { flag = true; }
            ~LayoutScope() { flag = prev; }
            LayoutScope(const LayoutScope&) = delete;
            LayoutScope& operator=(const LayoutScope&) = delete;
        };

        /// @brief The same guard for upward propagation (see `propagating_`)
        using PropagatingGuard = LayoutScope;

        float cacheX_ = 0.0f, cacheY_ = 0.0f, cacheW_ = 0.0f, cacheH_ = 0.0f;
        size_t lastChildCount_ = 0;
        bool   prefsRestored_ = false;
        size_t prefsRestoredCount_ = 0;
        uint64_t prefsRestoredEpoch_ = 0;

        // Layout-input change callbacks; std::function is movable and moved with the implicit move constructor.
        // The no-sender and sender versions are stored separately and can be registered together;
        // both are called during dispatch.
        LayoutChangedAction onLayoutChanged_;      /// < Without sender
        SelfAction          selfOnLayoutChanged_;  /// < With sender

        // —— L1：hint 测量记忆化（布局轮内有效）——
        // 缓存键 = 全局布局轮版本号（ZeWidget.h 的 LayoutEpochNow）+ 子项数。
        // 失效覆盖：所有布局输入变化（Set*/子树增删）推进版本号；文本/字体/主题/DPI 变化
        // 同样推进；RenderFrame 每帧布局轮开始再推进一次兜底——漏标失效点最多让缓存
        // 多活一帧而非永久卡旧尺寸。默认移动构造随整个对象整体搬移这些标量，无需枚举。
        mutable float    hintCacheW_ = -1.0f;              /// < hintWidth() 结果缓存（<0 = 无效）
        mutable float    hintCacheH_ = -1.0f;              /// < hintHeight() 结果缓存
        mutable float    hintCacheForAvailW_ = -1.0f;      /// < hintHeightFor() 的 availWidth 键
        mutable float    hintCacheForH_ = -1.0f;           /// < hintHeightFor() 结果缓存
        mutable bool     hintCacheHDW_ = false;            /// < heightDependsOnWidth() 结果缓存
        mutable bool     hintCacheHDWValid_ = false;       /// < 该缓存是否有效
        mutable uint64_t hintCacheEpoch_ = 0;              /// < hintWidth() 缓存写入时的布局轮版本号
        mutable uint64_t hintCacheHEpoch_ = 0;             /// < hintHeight() 缓存写入时的布局轮版本号
        mutable uint64_t hintCacheHDWEpoch_ = 0;           /// < heightDependsOnWidth() 缓存写入时的布局轮版本号
        mutable uint64_t hintCacheForEpoch_ = 0;           /// < hintHeightFor() 缓存写入时的布局轮版本号
        mutable size_t   hintCacheChildCount_ = 0;         /// < 缓存写入时的子项数（增删检测）

        // —— L2：visibleChildrenBuf() 的复用缓冲（免分配收集）——
        /// @note UI 线程独占契约内使用；每次调用覆盖上一份内容，不要跨调用持有。
        mutable std::vector<Widget*> visibleBuf_;
    };

} // namespace Kit
