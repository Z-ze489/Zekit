#pragma once

#include <cassert>      // Type check for Kit::As<T>() in debug builds
#include <cfloat>
#include <cstdint>
#include <functional>   // std::function (file-drop callbacks / widget On* callbacks)
#include <memory>
#include <string>
#include <typeindex>    // std::type_index - the selected global style tag (see SetStyle<Tag>)
#include <type_traits>
#include <typeinfo>     // typeid(...) - reports real host/child class names on misplacement
#include <utility>
#include <vector>

#include "color4f.h"        // Core::Color4f: plain value type for widget colors
#include "ZeInputEvents.h"  // MouseEvent / KeyEvent (parameter types of event virtuals)
#include "ZeFlexStyle.h"    // AlignItems and other enums (for the child alignSelf property)
#include "ZeCursorKind.h"   // Kit::Cursor (mouse cursor declaration, see SetCursor below)
#include "ZeAnimation.h"    // Easing / Animation / AnimationGroup (widget animation API)
#include "ZeDragDrop.h"     // Widget drag source / drop target protocol

namespace Kit {
    class Window;
    class FrameCollector;
    struct Theme;   // Theme (ZeTheme.h) - only appears in the ApplyTheme signature; forward declaration suffices
    struct PaintFragment;   // Frame paint fragment cache (ZePaintCache.h, internal)
    class Widget;

    // ---------------------------------------------------------------------
    // Widget liveness (internal, but referenced by inline guards/handles).
    // A value-semantics widget tree frees a destroyed widget's storage
    // immediately, so a raw Widget* / Widget& taken before destruction can
    // outlive the object. The registry lets non-virtual public APIs reject a
    // stale receiver with one diagnostic instead of dereferencing freed memory,
    // and gives WidgetHandle a generation token immune to address reuse.
    // ---------------------------------------------------------------------
    namespace Detail {
        bool WidgetPointerAlive(const Widget* w) noexcept;
        uint64_t WidgetToken(const Widget* w) noexcept;   // 0 when not alive
        uint64_t WidgetLifeEpoch() noexcept;              // advances on every widget create/destroy
    }

    /// @brief Whether the address currently belongs to a live widget (including moved-from shells).
    /// @note Safe to call with a stale pointer obtained before ClearChildren/DestroyWidget/parent destruction.
    /// A raw pointer carries no object identity: if the allocator reused the address for a new widget,
    /// this returns true for that new widget. Use WidgetHandle when identity across reuse matters.
    bool IsWidgetAlive(const Widget* w) noexcept;

    // Four-side outer margin (how far a child wants to be from its siblings)
    struct Margin {
        float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;

        // Sets one value per axis (equivalent to left=right=h, top=bottom=v)
        static Margin Sym(float horizontal, float vertical) {
            return { horizontal, vertical, horizontal, vertical };
        }
    };

    // Size policy: how a widget wants to be treated along an axis, so containers know whether to stretch it.
    // Defined at namespace level; Widget::SizePolicy is an in-class alias and both spellings work.
    enum class SizePolicy {
        Fixed,     // Pinned to the hint, never stretched (cards, icons)
        Preferred, // Wants the hint, but may be stretched when space allows (default)
        Expanding  // Takes as much remaining space as possible (container content area, scroll view axis)
    };

    // =========================================================================
    // 布局轮版本号（hint 测量记忆化的失效键，库内部使用，应用代码无需关心）
    // =========================================================================
    // 任何可能改变布局测量结果的输入（尺寸/最小最大约束/边距/flexGrow/对齐/可见性、
    // 子树增删、文本内容、字体/DPI/主题变化）都会推进该版本号；
    // 带缓存的测量入口（LayoutBase::hintWidth/hintHeight/hintHeightFor）按版本号判断缓存是否仍有效。
    // 保守兜底：RenderFrame 每帧布局轮开始再推进一次，因此即使个别变化点漏标，
    // 缓存也最多多活一帧而不是永久卡住旧尺寸。

    /// @brief 当前全局布局轮版本号（hint 测量缓存的生效键；库内部使用）
    /// @return 单调递增的版本号；任何布局输入变化或新一帧布局轮开始都会使其前进
    uint64_t LayoutEpochNow();

    /// @brief 推进全局布局轮版本号，使所有 hint 测量缓存失效（库内部使用）
    /// @note 内容型控件（文本等）修改影响测量的内容时也应调用；
    ///       漏调不会永久卡旧尺寸——每帧布局轮开始会自动推进一次兜底。
    void BumpLayoutEpoch();

    // =========================================================================
    // Hit-index epoch (internal): advanced whenever widget geometry, visibility,
    // tree structure or layout results change. Scroll offsets do NOT advance it
    // (the hit index partitions entries by scroll context instead).
    // =========================================================================
    uint64_t HitIndexEpochNow();
    void BumpHitIndexEpoch();

    // Global measurement epoch: advanced only when every widget's natural-size
    // measurement may change (theme, global style, DPI/font scale). Per-widget layout
    // input changes invalidate that widget's own hint cache instead.
    uint64_t MeasureEpochNow();
    void BumpMeasureEpoch();

    // Widget base class.

    struct TooltipContent;   // Tooltip content (ZeTooltip.h) - forward declaration only,
                             // avoids the ZeWidget -> ZeTooltip -> ZeTextWidget -> ZeWidget cycle

    /// @brief Which color slot Widget::AnimateColor drives
    enum class ColorTarget {
        Background,   /// < background color (BoxWidget Normal state)
        Text          /// < text color (TextWidget Normal state)
    };
    using ColorSlot = ColorTarget;
    using ColorRole = ColorTarget;

    class Widget : public DragSource, public DropTarget {
        // Cold per-widget state (tooltips, drag payloads/callbacks, drop indicator) lives
        // behind one lazily allocated pointer: those fields add up to roughly half a kilobyte
        // and most widgets never set any of them. Keeping them out of the base object shrinks
        // every widget and makes the move constructor / destructor (which run once per
        // AddWidget) touch far less memory.
        struct WidgetAux {
            std::string tooltipText;
            std::string tooltipTitle;
            std::string tooltipIcon;
            std::function<void(const std::vector<std::string>&)> onFileDrop;
            DragPayload dragPayload;
            std::function<DragPayload()> dragPayloadBuilder;
            std::function<DragPayload(DragContext&)> dragBeginCb;
            DragPreviewPainter dragPreviewPainter;
            const Widget* dragPreviewWidget = nullptr;
            std::vector<std::string> dropTypes;
            DropIndicator dropIndicator;
            DropIndicatorPainter dropIndicatorPainter;
            std::function<bool(DragContext&)> onWidgetDrop;
        };
        // Declared first so it is destroyed LAST (after owned_/children storage): the
        // parent stays registered while child destructors call back into it.
        struct LivenessToken {
            const Widget* owner = nullptr;
            ~LivenessToken();
        };
        LivenessToken liveness_;
        std::unique_ptr<WidgetAux> aux_;
        WidgetAux& ensureAux() {
            if (!aux_) aux_ = std::make_unique<WidgetAux>();
            return *aux_;
        }

    public:
        using ColorTarget = Kit::ColorTarget;
        using ColorSlot = Kit::ColorTarget;
        using ColorRole = Kit::ColorTarget;

        Widget();

        // Unregisters itself from its parent widget and owning window on destruction.
        // Defined in ZeWidget.cpp (which sees the full Window / Widget definitions).
        // This lets widgets outlive windows in any destruction order.
        virtual ~Widget();

        // Move constructor: moves a not-yet-attached widget with its subtree and filters;
        // fixes child parent_ pointers and filter bookkeeping.
        // Only use on widgets not yet attached to a window/parent (as AddWidget does internally).
        Widget(Widget&& other) noexcept;

        // Whether this object has been moved away from ("empty shell" state).
        // Move construction marks the source movedFrom_ = true;
        // every public mutable entry rejects calls on a shell and reports once per (type, method)
        // in all build configurations; reads return default values and report once.
        // Diagnostic safety net only; the intended path is the SelfAction protocol (see ZeSelfAction.h).
        bool isMovedFrom() const { return movedFrom_; }

        // Whether this address currently holds a live widget (false after ClearChildren/
        // DestroyWidget/SetWidget replacement, parent or window destruction, and false for
        // moved-from shells). Safe to call on a reference that may have been destroyed.
        // NOTE: a raw pointer carries no identity, so if the allocator reused the same
        // address for a newer widget, isAlive() returns true for that new widget. Use
        // Kit::WidgetHandle for a durable weak reference that detects address reuse.
        bool isAlive() const noexcept {
            return Detail::WidgetPointerAlive(this) && !movedFrom_;
        }

        // Whether this widget currently has a parent widget (direct tree link).
        bool hasParent() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return parent_ != nullptr;
        }

        // Whether this widget is in a widget tree: under a parent, or attached directly to a window.
        bool isAttached() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return parent_ != nullptr || owner_ != nullptr;
        }

        // Copy and assignment are deleted: widgets are movable but not copyable, and the address is fixed once attached.
        Widget(const Widget&) = delete;
        Widget& operator=(const Widget&) = delete;
        Widget& operator=(Widget&&) = delete;

        // Appends this widget's draw description to the per-frame collector fc, created and passed in by Window each frame.
        // Must be const and must not touch GL: widgets only describe; Window handles vertices, textures, VAOs.
        virtual void Paint(FrameCollector& fc) const = 0;

        // Returns true if children need a clip region; x/y/w/h = clip rect in absolute client coords (ignored when false).
        // Returning true makes Window Push/PopClip around children during recursive rendering;
        // containers override with their visible content area.
        // Overlay widgets call fc.ResetClip() before describing their popup panel to escape the clip.
        virtual bool clipChildrenRect(float& x, float& y, float& w, float& h) const {
            (void)x; (void)y; (void)w; (void)h;
            return false;
        }

        // Whether this widget arranges its children (layout containers true, leaf widgets false).
        // LayoutBase overrides to true; new layout containers must override it too.
        // Used by addWidgetValue to report misplaced children at runtime.
        virtual bool arrangesChildren() const { return false; }

        // True only when this widget arranges its children and the last layout pass verified that
        // none of the children has children of its own. Window uses it to skip recursive setup
        // walks into huge leaf lists; default false (never skip).
        virtual bool childrenLeafOnly() const { return false; }

        // Whether this widget needs the next frame; Window queries the whole tree each frame in OnDemand mode.
        // Only answer for yourself, the host recurses over children. Must be const (queried in the render phase).
        // Default false means permanently static at zero cost.
        virtual bool wantsAnimationFrame() const { return false; }

        // Whether this widget paints in the topmost overlay phase;
        // true defers it until after all ordinary widgets this frame.
        // Must be paired with overlay-first hit testing (Kit::HitTest), or the panel draws but clicks hit the widget underneath.
        // Must be const (queried in the render phase, same phase as Paint).
        virtual bool paintsOnTop() const { return false; }

        // Translation applied to this widget's children at paint and hit-test time:
        // the children keep their layout coordinates and the offset is applied on top
        // (ScrollView returns its effective scroll offset). Returning true means "this
        // widget is a scroll context" even when the offset is currently zero; the hit
        // index uses that to partition entries so scrolling does not invalidate it.
        // Default false = children use their layout coordinates directly.
        virtual bool childContentOffset(float& dx, float& dy) const {
            (void)dx; (void)dy;
            return false;
        }

        // Sum of childContentOffset over this widget's strict ancestors: the translation
        // between client (window) coordinates and this widget's layout coordinates.
        void contentShift(float& sx, float& sy) const {
            sx = 0.0f;
            sy = 0.0f;
            for (const Widget* p = parent_; p; p = p->parent_) {
                float dx = 0.0f, dy = 0.0f;
                if (p->childContentOffset(dx, dy)) {
                    sx += dx;
                    sy += dy;
                }
            }
        }

        // Whether this widget owns a native surface (real HWND outside the Kit pipeline). True means the widget manages that window's lifetime and geometry itself. Default false.
        // Native windows bypass PushClip/PaintCache/culling, so Paint() may be skipped;
        // the library calls syncNativeSurface at the front of paintTree for these nodes.
        // Plain bool read, no virtual call.
        bool hasNativeSurface() const { return nativeSurface_; }

        // Syncs this widget's geometry to its native surface;
        // called once per frame by paintTree, only for widgets with hasNativeSurface().
        // Must be idempotent: hide when invisible or zero-size, else position at the intersection of ancestor clip regions along parent(), hiding when empty.
        // Called every frame, so debounce: do not touch platform APIs when position/size are unchanged.
        virtual void syncNativeSurface() {}


        // Widget-level file drop target: only widgets that declare acceptance receive enter/over/leave phases.
        // Hit testing picks the innermost accepting widget; window-level SetOnFileDrop is the fallback for empty space.
        // Callbacks never fire when Capability::FileDrop is false, but registering is not an error.

        // Declares that this widget accepts external file drops; on = true becomes a drop target, false leaves (idempotent).
        // Opening also opens the owning window's drop channel, so business code needs only this call, not win.SetAcceptFileDrop(true).
        // Attach the widget to the tree first: geometry is used for drop hit testing, and if unattached only the state is recorded.
        void SetAcceptFileDrop(bool on = true);
        // Whether this widget accepts external file drops
        bool acceptsFileDrop() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return acceptFileDrop_;
        }

        // Called on first file drag enter; x,y are client coords, files are absolute UTF-8 paths (non-empty).
        // Return false to reject the batch (forbidden cursor, no Over/Drop dispatched); defaults to true.
        // Rejection retries the next acceptor up the parent chain, then the window-level callback.
        virtual bool OnFileDragEnter(float x, float y, const std::vector<std::string>& files) {
            (void)x; (void)y; (void)files;
            return true;
        }

        // Files moving over this widget (high frequency: once per pointer move). Do not do heavy work here;
        // to move a highlight box, update
        // coordinates and request a redraw. This phase carries no file list (the platform layer deliberately avoids re-copying) - use the list
        // from Enter.
        virtual bool OnFileDragOver(float x, float y) { (void)x; (void)y; return false; }

        // Files dragged out of this widget (or the drag was cancelled).
        // Must clear any visual state set in Enter, or the highlight stays on.
        virtual void OnFileDragLeave() {}

        // Files dropped onto this widget (user released).
        // x,y = client coordinates; files = absolute paths (UTF-8, at least one). Returns true if handled.
        // OnFileDragLeave always fires first, so clearing drag-over visuals here is unnecessary but harmless.
        virtual bool OnFileDrop(float x, float y, const std::vector<std::string>& files) {
            (void)x; (void)y;
            if (aux_ && aux_->onFileDrop) { aux_->onFileDrop(files); return true; }
            return false;
        }

        // Derivation-free drop callback (same mental model as Button::SetOnClick). cb receives the dropped file paths;
        // empty clears.
        // Only used when the subclass does NOT override OnFileDrop (the default implementation calls it).
        // For enter/leave visual feedback, override the virtuals (or use FileDropZone).
        void SetOnFileDrop(std::function<void(const std::vector<std::string>&)> cb) {
            if (rejectIfMovedFrom(__func__)) return;
            ensureAux().onFileDrop = std::move(cb);
        }

        // -------------------------------------------------------------------
        // Widget-to-widget drag and drop (see ZeDragDrop.h)
        // -------------------------------------------------------------------
        // A widget is inert until enabled: SetDragEnabled(true) makes it a drag source,
        // SetDropTypes(...) makes it a drop target. Window drives at most one active drag,
        // Esc cancels, and cross-window drags are not supported.

        /// @brief Enables / disables this widget as a drag source (default off)
        void SetDragEnabled(bool on) override;
        /// @brief Whether this widget is currently a drag source
        bool isDragEnabled() const override;

        /// @brief Fixed payload returned when a drag starts (clears builder / OnDragBegin)
        void SetDragPayload(DragPayload payload) override;
        /// @brief Payload builder called when a drag starts
        void SetDragPayload(std::function<DragPayload()> builder) override;
        /// @brief OnDragBegin callback (context-aware); return the payload for this drag
        void SetOnDragBegin(std::function<DragPayload(DragContext&)> cb) override;
        /// @brief OnDragBegin callback (no-argument form)
        void SetOnDragBegin(std::function<DragPayload()> cb) override;

        /// @brief Custom preview painter; empty restores the default widget snapshot
        void SetDragPreview(DragPreviewPainter painter) override;
        /// @brief Uses a snapshot of `widget` as the preview; pointer must stay valid during the drag
        void SetDragPreviewFromWidget(const Widget& widget) override;
        /// @brief Restores the default preview (snapshot of the source widget)
        void ClearDragPreview() override;
        /// @brief Whether a custom preview painter or preview widget is configured
        bool hasDragPreview() const override;

        /// @brief Pointer travel (pixels) before a press turns into a drag (default 4)
        void SetDragThreshold(float pixels) override;
        /// @brief Current drag gesture threshold in pixels
        float dragThreshold() const override;

        /// @brief Declares accepted payload types (empty = accept all) and enables drop targeting
        void SetDropTypes(std::vector<std::string> types) override;
        /// @brief Accepted payload types (empty = accept all; empty reference when not a target)
        const std::vector<std::string>& dropTypes() const override;
        /// @brief Whether this widget has been enabled as a drop target
        bool isDropTarget() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return dropTargetEnabled_;
        }

        /// @brief Enables / disables drop targeting (disabling clears the accepted type list)
        void SetDropEnabled(bool on);

        /// @brief Default effect offered while a drag hovers this target (default Move)
        void SetDropEffect(DropEffect effect) override;
        /// @brief Current default drop effect
        DropEffect dropEffect() const override;

        /// @brief Sets the drop indicator shown while this target is active
        void SetDropIndicator(const DropIndicator& indicator) override;
        /// @brief Convenience overload: switches only the indicator style
        void SetDropIndicator(DropIndicatorStyle style) override;
        /// @brief Current drop indicator
        const DropIndicator& dropIndicator() const override;
        /// @brief Replaces default indicator painting with a custom painter (empty restores default)
        void SetDropIndicatorPainter(DropIndicatorPainter painter) override;
        /// @brief Whether a payload type is accepted by this target
        bool acceptsDropType(const std::string& type) const override;

        /// @brief Builds the payload for a starting drag; derived widgets override to add defaults
        virtual DragPayload buildDragPayload(DragContext& ctx);

        /// @brief Default DragEnter: accepts when the payload type matches; derived widgets override
        bool OnDragEnter(DragContext& ctx) override;
        /// @brief Default DragOver: keeps accepting while the type matches; derived widgets override
        bool OnDragOver(DragContext& ctx) override;
        /// @brief Default DragLeave: no-op; derived widgets override to clear indicators
        void OnDragLeave(DragContext& ctx) override;
        /// @brief Default Drop: calls the derivation-free drop callback when set; derived widgets override
        bool OnDrop(DragContext& ctx) override;

        /// @brief Derivation-free widget drop callback (used by the default OnDrop).
        /// @note Receives the active DragContext; empty clears. Ignored if a subclass overrides OnDrop.
        void SetOnWidgetDrop(std::function<bool(DragContext&)> cb) {
            if (rejectIfMovedFrom(__func__)) return;
            ensureAux().onWidgetDrop = std::move(cb);
        }

        /// @brief Whether a measured drag gesture may start at client point (x, y) (default yes).
        /// @note ListView/TreeView use it to ignore presses on scrollbars or empty areas.
        virtual bool allowDragStartAt(float x, float y) const { (void)x; (void)y; return true; }

        /// @brief Widget whose pixels are snapshotted for the default drag preview (default this)
        virtual const Widget* dragPreviewWidgetFor(const DragContext& ctx) const { (void)ctx; return this; }

        /// @brief Called on the source when a drag finishes (dropped) or is cancelled
        virtual void OnDragEnd(bool dropped) { (void)dropped; }

        // Declares "what cursor to show while the mouse hovers this widget" (default Cursor::Arrow).
        // Declaration only: Window translates the hit widget's cursor to Plat::IWindow::SetMouseCursor after hit testing on mouse move.
        // Lives on Widget (not BoxWidget) so text widgets, splitters, Panel and LayoutBase can all declare cursors.

        // Declares the cursor shown while the mouse hovers this widget (default Cursor::Arrow).
        // Takes effect only after the next mouse-move hit test; disabled widgets fall back to the default arrow.
        void SetCursor(Cursor c) {
            if (rejectIfMovedFrom(__func__)) return;
            cursor_ = c;  RequestWindowRedraw();
        }
        // The cursor this widget declares
        Cursor cursor() const {
            if (rejectIfMovedFrom(__func__)) return Cursor::Arrow;
            return cursor_;
        }

        // Returns the cursor for absolute client point (x,y); default returns cursor(). Window calls this after hit testing.
        // During a drag, Window calls it on the pressed widget with the current pointer position, so the cursor does not revert.
        virtual Cursor cursorAt(float x, float y) const { (void)x; (void)y; return cursor_; }

        // Hover tooltip: widgets only store text;
        // Window walks the parent chain on pointer-position changes and hosts the bubble (delay/fade/edge-flip).
        // Any widget, including custom ones, can attach a tooltip;
        // coexists with manual Tooltip::Attach (each manages its own bubbles).

        // Sets the hover tooltip text ('\n' for line breaks; empty clears).
        // Pops only while the pointer rests on this widget; Window hosts the bubble, no AddWidget needed.
        // Rich content (icon/title) uses the overload below.
        void SetTooltip(std::string text);

        // Sets the hover tooltip (icon + title + body).
        // content is a reference to an incomplete type: callers must include <ZeTooltip.h>;
        // this header does not include it back (would form a cycle with ZeTextWidget).
        void SetTooltip(const TooltipContent& content);

        // Clears the tooltip
        void ClearTooltip();

        // Current tooltip body (empty = none attached)
        const std::string& tooltipText() const {
            static const std::string kEmpty;
            if (rejectIfMovedFrom(__func__)) return kEmpty;
            return aux_ ? aux_->tooltipText : kEmpty;
        }

        // Current tooltip title (empty = no title line)
        const std::string& tooltipTitle() const {
            static const std::string kEmpty;
            if (rejectIfMovedFrom(__func__)) return kEmpty;
            return aux_ ? aux_->tooltipTitle : kEmpty;
        }

        // Current tooltip icon path (empty = no icon)
        const std::string& tooltipIcon() const {
            static const std::string kEmpty;
            if (rejectIfMovedFrom(__func__)) return kEmpty;
            return aux_ ? aux_->tooltipIcon : kEmpty;
        }

        // Whether a tooltip is attached (body/title/icon any non-empty)
        bool hasTooltip() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return aux_ && (!aux_->tooltipText.empty() || !aux_->tooltipTitle.empty() || !aux_->tooltipIcon.empty());
        }

        // Deprecated: moves a widget's value into this widget, which owns its lifetime; the source is moved-from afterwards.
        // The returned reference stays valid across reallocation. Widget does not arrange children;
        // use Kit::Panel or layout containers.
        // Internally this class always uses addWidgetValue.

        // Moves widget w into this widget's storage and returns a stable reference to the tree copy;
        // the subtree migrates wholesale.
        // Only call on not-yet-attached widgets (fresh locals/temporaries); lifetime is parent-managed, no delete needed.
        // Do NOT call on a Widget-derived class (no layout, children stay 0x0);
        template<class T>
        [[deprecated(
            "Kit::Widget does not lay out children: DoLayout() belongs to Kit::LayoutBase. "
            "Children of a Widget-derived container get no geometry (stay 0x0, invisible UI, "
            "no compiler error). For compound widgets/containers derive from Kit::Panel "
            "(recommended) or a LayoutBase container (Kit::VBoxLayout / Kit::HBoxLayout / "
            "Kit::FlowLayout / Kit::GridLayout / Kit::ScrollView); use AddWidgetUnchecked "
            "only when the widget manages layout itself.")]]
        T& AddWidget(T&& w) {
            return addWidgetValue(std::forward<T>(w));
        }

        // Escape hatch: adds a widget that does not arrange children, without the deprecation diagnostic.
        // Still prints a one-shot runtime diagnostic when arrangesChildren() is false; switch to Kit::Panel if unintended.
        // See AddWidget.
        template<class T>
        T& AddWidgetUnchecked(T&& w) {
            return addWidgetValue(std::forward<T>(w));
        }

        // Detaches a child widget from this widget without destroying it.
        // @param child the widget itself. Called automatically on child destruction; usually no need to call manually.
        void RemoveWidget(Widget& child);

        // Destroys a direct child and its whole subtree, releasing storage immediately.
        // child must be the copy received via AddWidget; returns false if not a child (nothing happens).
        // Unlike RemoveWidget, this destructs the subtree and frees memory.
        bool DestroyWidget(Widget& child);

        // Destroys ALL direct children (with their subtrees) and releases storage; new widgets can be added afterwards.
        // Repeated clear+add does not accumulate memory, unlike RemoveWidget alone.
        // Clears the child list before releasing storage;
        // the reverse order makes each child destructor's RemoveWidget O(n), degrading to O(n^2).
        void ClearChildren();

        // Takes ownership of a direct child out of this widget's storage and transfers it to the caller.
        // child must be a direct child added via AddWidget/AddChild; returns nullptr otherwise.
        // Unlike RemoveWidget, storage is handed over too, so the subtree can move to another container/window.
        std::unique_ptr<Widget> releaseChild(Widget& child);

        // Takes over an already-constructed widget subtree (attach to this widget's children_ / owned_). Returns the stable in-tree reference.
        // Pairs with releaseChild: adoptChild(other.releaseChild(w)) = moving across containers.
        Widget& adoptChild(std::unique_ptr<Widget> p);

        // Addressable: find/traverse the whole subtree by objectName.
        // FindWidget searches direct children only; FindWidgetDeep recurses the subtree; FindAll collects all matches.
        // Recursive find is built in so every widget is reachable by name.

        // Finds the first widget matching objectName in this widget's subtree, depth-first pre-order, including this widget.
        // name = target objectName (empty never matches); returns first match's address or nullptr.
        // Type is validated with dynamic_cast: a name match with wrong type keeps searching. Duplicates return the first found.
        template<class T>
        T* FindWidgetDeep(const std::string& name) {
            if (rejectIfMovedFrom(__func__)) return nullptr;
            if (name.empty()) return nullptr;
            return findDeep<T>(name);
        }

        // Finds all widgets matching the objectName and type, recursively (pre-order).
        // name = target objectName (empty returns an empty list); duplicate names are allowed.
        // Type mismatches are skipped and the search continues.
        template<class T>
        std::vector<T*> FindAll(const std::string& name) {
            std::vector<T*> out;
            if (rejectIfMovedFrom(__func__)) return out;
            if (name.empty()) return out;
            findAllInto(name, out);
            return out;
        }

        // Pre-order traversal of this widget and its subtree, calling f(Widget&, int depth) once per widget;
        // depth is relative to this widget (0).
        // Do not add/remove widgets inside f (invalidates iterators); collect into a vector first if needed.
        // f's return value is ignored; to stop early use your own flag or FindWidgetDeep.
        template<class F>
        void VisitTree(F&& f) {
            if (rejectIfMovedFrom(__func__)) return;
            visitTreeImpl(f, 0);
        }

        // Finds a direct child of this widget by objectName; searches only children_, not the whole tree.
        // For deeper or whole-tree searches, call FindWidget on the child or use FindWidgetDeep / FindAll / VisitTree.

        // Finds a direct child by objectName;
        // empty name never matches. Returns the first match in add order, or nullptr if not found or the type is wrong.
        // Searches direct children only, no recursion into grandchildren.
        template<class T>
        T* FindWidget(const std::string& name) {
            if (rejectIfMovedFrom(__func__)) return nullptr;
            Widget* w = findChildByName(name);      // Non-template bridge: loop compiled once, not per T
            return dynamic_cast<T*>(w);             // Type mismatch -> nullptr
        }

        // Replaces or adds a direct child by objectName;
        // empty name degrades to AddWidget. Returns the stable in-tree reference.
        // Replacement requires matching name AND type;
        // a different type coexists. Old widget's subtree is destroyed and unregisters filters.
        template<class T>
        T& SetWidget(const std::string& name, T&& w) {
            static_assert(std::is_base_of_v<Widget, std::decay_t<T>>,
                "SetWidget requires a Kit::Widget-derived control");
            static_assert(!std::is_abstract_v<std::decay_t<T>>,
                "SetWidget cannot instantiate an abstract control (did you forget to implement Paint?)");
            using Plain = std::decay_t<T>;

            if (rejectIfMovedFrom(__func__)) return static_cast<Plain&>(w);
            if (!validateIncomingChild(*this, static_cast<const Widget&>(w)))
                return static_cast<Plain&>(w);

            // Contract: name is the key to find the old widget and is stamped onto the new widget.
            // Otherwise the next SetWidget's findChildByName never finds the previous one, degrading to "always add, always stack".
            // Call order: SetObjectName(name) must run before the old child is destroyed and the new one added.
            w.SetObjectName(name);

            // Same-name same-type old child -> destroy it, then add the new one (replace semantics, never stacking)
            if (Widget* victim = dynamic_cast<Plain*>(findChildByName(name))) {
                // Remember its original index. Replace swaps another widget into the SAME position, never appends:
                // in a VBox/HBox appending makes the replacement jump to the end (users see "content moved away",
                // not "content updated").
                std::size_t at = children_.size();
                for (std::size_t i = 0; i < children_.size(); ++i) {
                    if (children_[i] == victim) { at = i; break; }
                }

                // Detach the old child but keep its storage alive until the replacement has
                // been allocated: freeing first lets the allocator hand the same address to
                // the new widget, making a stale old reference silently mutate the new one.
                // Intermediate detach/add steps stay silent: one notification after the
                // replacement is fully in place (single callback per SetWidget call).
                std::unique_ptr<Widget> old = releaseChildImpl(*victim, false);
                Plain& ref = addWidgetValue(std::move(w), false);   // New widget takes over the identity (internal entry, no deprecation)

                // addWidgetValue always push_backs; move it back into place in BOTH
                // children_ (paint/hit/layout order) and owned_ (storage/destruction order).
                if (at + 1 < children_.size()) {
                    children_.pop_back();
                    children_.insert(children_.begin() + static_cast<std::ptrdiff_t>(at), &ref);
                }
                const std::size_t newSlot = owned_.size() - 1;
                if (at < newSlot && at < owned_.size()) {
                    std::unique_ptr<Widget> last = std::move(owned_[newSlot]);
                    owned_.erase(owned_.begin() + static_cast<std::ptrdiff_t>(newSlot));
                    owned_.insert(owned_.begin() + static_cast<std::ptrdiff_t>(at), std::move(last));
                    for (std::size_t i = at; i <= newSlot && i < owned_.size(); ++i)
                        owned_[i]->ownedSlot_ = i;
                }

                old.reset();                                // Old subtree destroyed now (off-tree, no owner/parent)

                // The container's child count is unchanged after a replace; mark it dirty
                // explicitly and notify after the old subtree is gone so the next layout
                // measures the replacement at its settled size.
                OnLayoutInputChanged();
                RequestWindowRedraw();
                return ref;
            }

            // No same-name (or same-name different-type) child -> pure add
            return addWidgetValue(std::move(w));
        }

        // This widget's parent (nullptr for top-level widgets)
        Widget* parent() const {
            if (rejectIfMovedFrom(__func__)) return nullptr;
            return parent_;
        }

        // All children of this widget, in add order; usable for recursive painting and hit testing.
        const std::vector<Widget*>& children() const {
            static const std::vector<Widget*> kEmpty;
            if (rejectIfMovedFrom(__func__)) return kEmpty;
            return children_;
        }

        // Whether this widget is top-level (attached directly to a window, no parent)
        bool isTopLevel() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return parent_ == nullptr;
        }

        // Identity (objectName) gives a widget a stable logical name for FindWidget / SetWidget lookup.
        // Names need not be unique; FindWidget returns the first match. Use the same name for Set/Find.
        // Set the name before mounting so callbacks can locate the widget.

        // Sets this widget's objectName (for FindWidget / SetWidget lookup).
        // Empty name = no identity (same as unset). The name travels with the value through AddWidget - findable after being handed over.
        void SetObjectName(std::string name) {
            if (rejectIfMovedFrom(__func__)) return;
            objectName_ = std::move(name);  RequestWindowRedraw();
        }

        // This widget's objectName (empty = unset)
        const std::string& ObjectName() const {
            static const std::string kEmpty;
            if (rejectIfMovedFrom(__func__)) return kEmpty;
            return objectName_;
        }

        // Whether this widget's objectName is exactly name (empty name never matches, avoiding false hits)
        bool hasObjectName(const std::string& name) const {
            if (rejectIfMovedFrom(__func__)) return false;
            return !name.empty() && objectName_ == name;
        }

        // Returns the owning window, or nullptr if not attached; non-top-level widgets walk up the parent() chain.
        // Always nullptr during construction (not yet in the tree), so never call it from a constructor.
        // An object never AddWidget-ed has no window; use the sender or pass it explicitly.
        Window* window() const;

        // Window convenience APIs (Close / Show / Hide / geometry / icon / title / decorations).
        // Actions forward to the owning window; when window() == nullptr they are silent no-ops and queries return 0/false.
        // Window-suffixed methods act on the window, not the widget (SetSize/SetPosition act on the widget).

        // ---- Window control ----
        // Closes this widget's window and exits the message loop, like clicking X (Window::Close).
        // Call only after the window is shown.
        void CloseWindow();
        // Shows the window (no effect if already shown; Window::Show)
        void ShowWindow();
        // Hides the window (message loop keeps running; Window::Hide)
        void HideWindow();
        // Minimizes to the taskbar (Window::Minimize)
        void MinimizeWindow();
        // Maximizes (Window::Maximize)
        void MaximizeWindow();
        // Restores from maximized/minimized to normal size (Window::Restore)
        void RestoreWindow();

        // ---- Clipboard ----
        // Reads the system clipboard plain text (UTF-8); empty when absent or unattached (Window::GetClipboardText).
        std::string GetClipboardText() const;
        // Writes plain text (UTF-8) into the system clipboard, replacing previous content; no-op when unattached (Window::SetClipboardText).
        void SetClipboardText(const std::string& utf8);

        // ---- Title / icon ----
        // Sets the window title bar text (UTF-8; Window::SetTitle)
        void SetWindowTitle(const std::string& title);
        // Window icon from an image file path (Window::SetWindowIcon)
        void SetWindowIcon(const std::string& path);
        // Window icon from a resource ID (Window::SetWindowIconFromResource)
        void SetWindowIconFromResource(int resId);

        // ---- Geometry ----
        // Sets the window CLIENT AREA size (Window::SetSize)
        void SetWindowSize(int w, int h);
        // Moves the window to screen coordinates (x, y) (Window::SetPosition)
        void SetWindowPosition(int x, int y);
        // Window minimum size constraint (Window::SetMinimumSize)
        void SetWindowMinimumSize(int w, int h);
        // Window maximum size constraint (Window::SetMaximumSize)
        void SetWindowMaximumSize(int w, int h);
        // Queries the client area size; writes 0, 0 when unattached.
        void GetWindowSize(int& w, int& h) const;
        // Client area width (0 when unattached)
        int  GetWindowWidth() const;
        // Client area height (0 when unattached)
        int  GetWindowHeight() const;
        // Shrinks the client area to exactly fit all top-level widgets (Window::adjustSize)
        void AdjustWindowSize();
        // Centers on the working area of the monitor it is on (Window::CenterOnScreen)
        void CenterWindowOnScreen();

        // ---- Decorations / state ----
        // Allows / forbids resizing by dragging borders (Window::SetResizable)
        void SetWindowResizable(bool on);
        // Borderless mode switch (Window::SetBorderless)
        void SetWindowBorderless(bool on);
        // Edge-drag resizing while borderless (Window::SetBorderlessResizable)
        void SetWindowBorderlessResizable(bool on);
        // Shows / hides the system title bar (Window::SetTitleBarVisible)
        void SetWindowTitleBarVisible(bool visible);
        // Always-on-top switch (Window::SetTopmost)
        void SetWindowTopmost(bool on);
        // Fullscreen switch (Window::SetFullscreen)
        void SetWindowFullscreen(bool on);
        // Whether currently fullscreen (false when unattached)
        bool IsWindowFullscreen() const;
        // Rounded window corners switch (Window::SetRoundedCorners; Win11+ system-level rounding)
        void SetWindowRoundedCorners(bool on);
        // Whether the window is currently rounded (false when unattached)
        bool IsWindowRoundedCorners() const;
        // Hands "drag the whole window" to the system (the right way for custom title bars / menu-bar dragging;
        // Window::StartWindowDrag)
        void StartWindowDrag();

        // ---- Repainting ----
        // Marks this widget dirty and schedules a frame; only this widget's Paint re-runs. Call on any visible state change.
        // Thread-safe (sets a flag + enqueues, no GPU touching). const: requesting a repaint does not change observable state.
        void RequestWindowRedraw() const;

        // Only marks this widget dirty, does NOT schedule a frame (the next
        // frame comes from another source). For changing many widgets in one
        // frame while scheduling only once; generally use the one above.
        void InvalidatePaint() const;

        // Event filters (widget-level, applies to this widget and its subtree only).
        // Same shape as Window::InstallEventFilter: events targeting this widget or any descendant pass through the filter before dispatch.
        // Timing: after the hit target is found, walk up the parent chain from the target;
        // each level runs its own filters first; any level intercepting drops the event.

        // Filter handle returned by InstallEventFilter and passed to RemoveEventFilter.
        // 0 is never a valid id and means "not installed".
        using FilterId = std::uint64_t;

        // Installs a non-owning event filter on this widget; returns its handle for RemoveEventFilter, 0 on failure.
        // Applies only to events hitting this widget or its descendants; idempotent per filter.
        // The filter must outlive its registration or unregister itself on destruction, and its address must never change.
        FilterId InstallEventFilter(EventFilter& filter);

        // Uninstalls an event filter from this widget. id = the handle returned by InstallEventFilter.
        // Passing an invalid handle (0 or already removed) has no side effects.
        // Filters uninstall themselves on destruction, so manual calls are rarely needed.
        void RemoveEventFilter(FilterId id);

        // Sets visibility; false means not rendered and excluded from hit testing (with its subtree).
        // Hiding does not cascade to children, but layout only arranges visible children, so this notifies the parent to relayout.
        // Setting the current value returns immediately without disturbing the parent.
        void SetVisible(bool visible) {
            if (rejectIfMovedFrom(__func__)) return;
            if (visible_ == visible) return;
            visible_ = visible;
            // Hidden = invisible AND must not keep keyboard focus;
            // otherwise Tab lands on an invisible box and input keeps flowing into it.
            // Window-side RemoveWidget only handles removal from the tree, not "still in the tree, just hidden".
            if (!visible_) clearFocus();
            notifyLayoutInputChanged();
            BumpHitIndexEpoch();
            RequestWindowRedraw();
        }

        // Whether visible
        bool isVisible() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return visible_;
        }

        // Sets whether enabled (disabled widgets: no interaction, no focus, disabled-state colors).
        // Virtual: derived classes holding extra interaction state (e.g. BoxWidget hover/pressed) override it.
        // Call the base version first, then clear their own transients.
        // Public mutators are non-virtual shells: the liveness guard runs before any
        // virtual dispatch (a virtual call on a freed object reads the vptr first).
        void SetEnabled(bool enabled);
        // Whether enabled
        bool isEnabled() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return !disabled_;
        }

        // Whether disabling this widget fades its painted content (and descendants) uniformly.
        // Opt-in so widgets that already carry their own disabled palette opt out (no double fade).
        // Containers that opt in propagate the fade to children without changing their enabled state.
        virtual bool fadesWhenDisabled() const { return false; }

        // Keyboard focus (desktop only): this side only declares eligibility and state; Window arbitrates focus.
        // SetFocusable(true) makes the widget a Tab-chain candidate; Window calls setFocused() and OnFocusIn/OnFocusOut.
        // Use WidgetState::Focused for focused colors; paint focus rings only when showsFocusRing(theme)
        // returns true, styled from Theme::focusRing (keyboard navigation only, never on mouse-only focus).

        // Sets whether this widget can take keyboard focus; focusable = true makes it a Tab-cycling candidate.
        // Default false - pure display widgets should not enter the Tab chain.
        // This is an eligibility declaration, not current ownership; query state with hasFocus().
        void SetFocusable(bool focusable) {
            if (rejectIfMovedFrom(__func__)) return;
            focusable_ = focusable;  RequestWindowRedraw();
        }

        // Whether this widget is focusable (default false)
        bool isFocusable() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return focusable_;
        }

        // Whether this widget can actually take focus right now (used by focus arbitration / Tab traversal).
        // Default = focusable AND not disabled. Click-to-focus and Tab traversal live on the Window side;
        // widgets must not grab focus via setFocused themselves.
        virtual bool isFocusTarget() const {
            if (movedFrom_) return false;
            return focusable_ && !disabled_;
        }

        // Whether this widget currently holds focus
        bool hasFocus() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return focused_;
        }

        // Whether the keyboard focus ring should be painted for this widget under `theme`.
        // Requires: enabled, currently focused, attached to a window whose last input was
        // keyboard navigation, and Theme::focusRing.enabled with a positive width.
        // Mouse-only focus returns false so clicking never leaves a permanent outline.
        bool showsFocusRing(const Theme& theme) const;

        // Called when focus is gained; override to highlight, select all text, open a candidate list, etc.
        virtual void OnFocusIn() {}

        // Called when focus is lost; override to commit edits, clear pressed state, close overlays, etc.
        virtual void OnFocusOut() {}

        // Theme injection: widgets get a built-in light theme at construction; Window injects the real theme.
        // On attach, inject only into widgets not SetStyle-d; on theme switch, inject into all.
        // Widgets without visual styles need not override; the default does nothing.

        // Re-injects styles from the current theme. theme = the active theme.
        // Default empty implementation; styled widgets override it.
        // When overriding, do NOT call markStyled() - injection is not user customization.
        virtual void ApplyTheme(const Theme& theme) { (void)theme; }

        // Whether this widget's style was set manually by the user. true =
        // a style setter was called (theme injection at attach time skips it).
        // See markStyled.
        bool hasCustomStyle() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return styled_;
        }

        /// @brief Whether ApplyTheme() is merge-safe on a custom-styled instance.
        /// @return true = ApplyTheme respects every field the user set explicitly
        ///         and lets the rest follow the injected theme; theme injection
        ///         at attach time will re-theme this widget even when styled_.
        ///         false (default) = ApplyTheme may overwrite user fields; theme
        ///         injection skips custom-styled widgets entirely (legacy behavior).
        /// @note Override to true ONLY when all user-facing setters of this class
        ///       (and its bases) are tracked for merging.
        virtual bool rethemeMergesUserStyle() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return false;
        }

        // Sets whether this instance follows the global per-type style;
        // false bypasses the global override for this widget only.
        // The flag lives on the widget value and moves with it, so it can be set before AddWidget.
        // Flipping it on a widget already in a window re-injects that subtree immediately.

        // Sets whether this instance follows the global per-type style.
        // use = false -> bypass the global override for this widget only.
        void SetUseGlobalStyle(bool use);
        // Whether this instance follows the global per-type style (default true).
        bool usesGlobalStyle() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return useGlobalStyle_;
        }

        // Selects a style variant for this instance; Tag must be a type used with style<T, Tag>, default is void.
        // Also re-enables the global path (SetUseGlobalStyle(true)).
        // Changing it on a widget already in a window re-injects its subtree.
        template <class Tag>
        void SetStyle() { SetStyleTag(std::type_index(typeid(Tag))); }

        // Runtime form of SetStyle (for tables of tags). Prefer the template.
        void SetStyleTag(std::type_index tag);

        // Drops the selected tag: the instance goes back to the unnamed default
        // (and keeps following the global table).
        void ClearStyle();

        // The tag this instance selected; typeid(void) = the unnamed default.
        std::type_index styleTag() const {
            if (rejectIfMovedFrom(__func__)) return std::type_index(typeid(void));
            return styleTag_;
        }
        // Whether this instance selected a tag other than the default.
        bool hasStyleTag() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return styleTag_ != std::type_index(typeid(void));
        }

        // Library-internal global geometry bookkeeping; called by ZeGlobalStyle.h, not application code.
        // Push snapshots the current size intent the first time a geometry override lands on this widget.
        // Pop restores it when the override goes away;
        // without the snapshot a cleared override leaves the widget frozen at the last forced size.
        void PushGlobalGeometry();
        void PopGlobalGeometry();
        bool hasGlobalGeometryOverride() const { return geoOverridden_; }

        // Hit testing: returns true if client-area point (x, y) is inside this widget's hittable region.
        // Default is a rectangle check; override for non-rectangular widgets. Ignores visible_ and hierarchy.
        // Coordinates are absolute client coordinates.
        virtual bool HitTest(float x, float y) const;

        // Input events: return true and set e.accepted to consume and stop bubbling; return false to bubble to the parent.
        // Unhandled events reaching the top-level widget are dropped.

        // Mouse pressed (received only when this widget was hit)
        virtual bool OnMousePress(MouseEvent& e) { (void)e; return false; }

        // Mouse released
        virtual bool OnMouseRelease(MouseEvent& e) { (void)e; return false; }

        // Capture-phase mouse handlers: ancestors on the hit path are called top-down before
        // normal press/release dispatch, even when a descendant consumes the event. Containers
        // that need to observe clicks on interactive children override these; return true (or
        // set e.accepted) to consume the event and skip the normal dispatch pass.
        // Unlike the normal handlers, capture handlers receive window (client) coordinates.
        virtual bool OnMousePressCapture(MouseEvent& e) { (void)e; return false; }
        virtual bool OnMouseReleaseCapture(MouseEvent& e) { (void)e; return false; }

        // Mouse moving over the widget (also received with no button down)
        virtual bool OnMouseMove(MouseEvent& e) { (void)e; return false; }

        // Mouse wheel
        virtual bool OnMouseWheel(MouseEvent& e) { (void)e; return false; }

        // Mouse entered this widget (only one hover widget at a time)
        virtual void OnMouseEnter() {}

        // Mouse left this widget
        virtual void OnMouseLeave() {}

        // Whether taking focus requires an on-screen (soft) keyboard. Mobile only; default false.
        // Editable widgets override to true; the keyboard shows/hides automatically on focus change, no manual calls.
        // Read once per focus change, not polled every frame.
        virtual bool WantsSoftKeyboard() const { return false; }

        // Enables/disables the platform IME while this widget holds focus (default true).
        // Only editable widgets (those whose WantsSoftKeyboard() is true, e.g. TextEditBase)
        // actually request IME; non-editable widgets never enable it. Custom controls can
        // opt out by calling SetImeEnabled(false).
        // Takes effect immediately when the widget already has focus.
        void SetImeEnabled(bool enabled);
        // Whether this widget's IME opt-in flag is enabled (default true). Note: this is the
        // user setting; the effective request is wantsIme().
        bool isImeEnabled() const;
        // Whether the window should keep the platform IME enabled while this widget is focused.
        // Default: IME enabled flag && widget enabled && WantsSoftKeyboard().
        virtual bool wantsIme() const;

        // Touch events (multi-touch) - mobile
        // Override only for multi-finger gestures;
        // single-finger taps are synthesized into mouse events, so overriding mouse callbacks suffices.
        // Bubbling matches mouse: return true (or set e.accepted) stops bubbling;

        // A finger pressed on this widget (once per finger for multi-touch).
        // Default false so touches keep bubbling: a mouse-only widget must not eat the event just because it did not override touch callbacks.
        // Otherwise parents (e.g. ScrollView) would never see it.
        virtual bool OnTouchBegin(TouchEvent& e) { (void)e; return false; }

        // A finger moving (including OTHER fingers moving - this widget still
        // receives it, because one report carries a snapshot of all fingers;
        // claim yours via e.pointerId)
        virtual bool OnTouchUpdate(TouchEvent& e) { (void)e; return false; }

        // A finger lifted
        virtual bool OnTouchEnd(TouchEvent& e) { (void)e; return false; }

        // The whole gesture was stolen by the system (incoming call, system back gesture, app backgrounded).
        // Must unconditionally abort any in-progress drag/pinch - there will be no End.
        virtual bool OnTouchCancel(TouchEvent& e) { (void)e; return false; }

        // Key pressed; Window broadcasts this to top-level widgets for focus mechanics.
        virtual bool OnKeyPress(KeyEvent& e) { (void)e; return false; }

        // Key released
        virtual bool OnKeyRelease(KeyEvent& e) { (void)e; return false; }

        // Character input for text entry; IME and case handling are already done.
        virtual bool OnCharInput(KeyEvent& e) { (void)e; return false; }

        // IME (IMM32) message hooks; only InputBox overrides, other widgets ignore by default.
        // Window's WndProc sends IME messages directly to the focused widget; all processing logic lives inside InputBox.
        //
        // The two hooks below carry Win32's own payload (HIMC flags and lParam),
        // so a widget that draws the preedit must call
        // ImmGetCompositionStringW itself -- unreachable on other platforms,
        // where there is no HIMC.
        //
        // OnImeCompositionText is the platform-neutral entry: the platform layer
        // decodes the preedit, so the widget never speaks a native IME API.
        // text: UTF-8 preedit; empty means the composition was cleared.
        virtual bool OnImeCompositionText(const std::string& text) {
            (void)text; return false;
        }

        // IME started composition (WM_IME_STARTCOMPOSITION). true = handled
        // (focused widget is an input box); false = not handled, back to
        // DefWindowProc
        virtual bool OnImeStartComposition() { return false; }

        // IME composition update (WM_IME_COMPOSITION). flags = GCS_* bit flags (GCS_COMPSTR / GCS_RESULTSTR ...);
        // lParam = native lParam (some bits need the raw value).
        // Windows-only; other platforms deliver the preedit through
        // OnImeCompositionText instead.
        virtual bool OnImeComposition(uint32_t flags, uintptr_t lParam) {
            (void)flags; (void)lParam; return false;
        }

        // IME ended composition (WM_IME_ENDCOMPOSITION)
        virtual bool OnImeEndComposition() { return false; }

        // IME character commit (WM_IME_CHAR; used by IMEs without a composition flow). ch = UTF-16 code unit
        virtual bool OnImeChar(wchar_t ch) { (void)ch; return false; }

        // IME committed text (UTF-8), committed as one logical segment (preedit cleared).
        // Platform-neutral commit entry used by X11/Wayland, where a commit can carry a
        // multi-character string that must be inserted as one undo step.
        // The default decodes the UTF-8 and forwards each code point to OnImeChar so
        // existing widgets that only implement OnImeChar keep working.
        virtual bool OnImeCommitText(const std::string& text);

        // Makes this widget auto-fill the window client area (top-level widgets only);
        // on = true enables (default), false disables.
        // When enabled, the window syncs this widget's geometry to (0,0) + client size before each frame's rendering, relayouting in the same frame.
        // Meaningful only for widgets attached directly to the window;
        void SetFillWindow(bool on = true);

        // Whether auto-filling the window client area (default false)
        bool fillWindow() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return fillWindow_;
        }

        // Sets the widget position (top-left corner). x = horizontal (pixels, relative to the window client area, Y down);
        // y = vertical (pixels).
        // Equivalent to SetX(x) + SetY(y).
        /// @note 位置由父布局容器决定：父容器 arrangesChildren() 为 true 时，下一轮布局会覆盖这里设置的位置
        /// （首次发生时会打印一次提示）；手动定位只对非布局容器（绝对定位）有效。
        void SetPosition(float x, float y);

        // Sets the widget size in pixels, clamped to the SetMinSize/SetMaxSize range. Passing 0 on an axis returns that axis to auto sizing.
        // The value is user intent and takes priority over natural size; choice widgets override this to disable auto-fit.
        // See AutoSize, SetDefaultSize.
        /// @note 父容器 AlignItems::Stretch 会覆盖交叉轴尺寸，需要 SetAlignSelf(AlignItems::Start/Center/End) 才生效。
        void SetSize(float width, float height);

        // Sets position and size in one call. x/y = coordinates (pixels);
        // width/height in pixels.
        void SetGeometry(float x, float y, float width, float height);

        // ---- Animation convenience API (additive) ----
        // Each property has its own animation slot: starting a new animation for the same
        // property interrupts the previous one (old animation is cancelled, its OnDone is
        // NOT called; OnCancel fires if installed, otherwise silently).
        // All methods return the underlying Animation so callers can attach OnCancel etc.
        // (The returned reference stays valid while the widget is alive.)

        /// @brief Animates this widget's opacity toward target (0..1) over durationMs milliseconds
        Animation& AnimateOpacity(float target, float durationMs = 300.0f,
            Easing easing = Easing::OutQuad, std::function<void()> onDone = nullptr);

        /// @brief Animates this widget's position toward (x, y)
        Animation& AnimatePosition(float x, float y, float durationMs = 300.0f,
            Easing easing = Easing::OutQuad, std::function<void()> onDone = nullptr);

        /// @brief Animates this widget's size toward (width, height)
        Animation& AnimateSize(float width, float height, float durationMs = 300.0f,
            Easing easing = Easing::OutQuad, std::function<void()> onDone = nullptr);

        /// @brief Animates this widget's uniform scale toward target (1 = original size)
        Animation& AnimateScale(float target, float durationMs = 300.0f,
            Easing easing = Easing::OutQuad, std::function<void()> onDone = nullptr);

        /// @brief Animates this widget's rotation toward targetDegrees (clockwise, degrees)
        Animation& AnimateRotation(float targetDegrees, float durationMs = 300.0f,
            Easing easing = Easing::OutQuad, std::function<void()> onDone = nullptr);

        /// @brief Animates a background or text color toward color (linear RGBA interpolation)
        Animation& AnimateColor(ColorTarget target, const Color4f& color,
            float durationMs = 300.0f, Easing easing = Easing::OutQuad,
            std::function<void()> onDone = nullptr);
        /// @brief Alternate argument order (color first, then slot)
        Animation& AnimateColor(const Color4f& color, ColorTarget target,
            float durationMs = 300.0f, Easing easing = Easing::OutQuad,
            std::function<void()> onDone = nullptr);
        /// @brief Animate background and text colors together
        Animation& AnimateColor(const Color4f& backgroundColor, const Color4f& textColor,
            float durationMs = 300.0f, Easing easing = Easing::OutQuad,
            std::function<void()> onDone = nullptr);
        /// @brief Animate one slot selected by boolean (true = text, false = background)
        Animation& AnimateColor(const Color4f& color, bool textSlot,
            float durationMs = 300.0f, Easing easing = Easing::OutQuad,
            std::function<void()> onDone = nullptr);
        /// @brief Single-color shorthand: animates the background color
        Animation& AnimateColor(const Color4f& color,
            float durationMs = 300.0f, Easing easing = Easing::OutQuad,
            std::function<void()> onDone = nullptr);
        Animation& AnimateBackgroundColor(const Color4f& color,
            float durationMs = 300.0f, Easing easing = Easing::OutQuad,
            std::function<void()> onDone = nullptr);
        Animation& AnimateTextColor(const Color4f& color,
            float durationMs = 300.0f, Easing easing = Easing::OutQuad,
            std::function<void()> onDone = nullptr);

        /// @brief Cancels every animation owned by this widget (OnCancel fires, OnDone does not)
        void cancelAnimations();
        void CancelAnimations() { cancelAnimations(); }
        /// @brief Whether any animation owned by this widget is running or paused
        bool isAnimating() const;

        /// @brief Current animated opacity (0..1)
        virtual float opacity() const;
        /// @brief Current animated scale (1 = original size)
        float scale() const;
        /// @brief Current animated rotation in degrees
        float rotation() const;
        /// @brief Widget-level opacity multiplier applied by the renderer (base opacity slot)
        float animationOpacity() const { return animOpacity_; }

        // Sets the X coordinate (pixels)
        void SetX(float x);

        // Sets the Y coordinate (pixels)
        void SetY(float y);

        // Sets the width (pixels)
        void SetWidth(float width);

        // Sets the height (pixels)
        void SetHeight(float height);

        // Gets the X coordinate (pixels; the widget's left edge)
        float x() const;

        // Gets the Y coordinate (pixels; the widget's top edge)
        float y() const;

        // Gets the width (pixels)
        float width() const;

        // Gets the height (pixels)
        float height() const;

        // User-intent width after min/max clamping; layout reads it as the baseline and never writes it.
        // Use this, not width(), for free space, grow distribution and alignment; width() holds last round's result.
        // Returns 0 for widgets never sized.
        float prefWidth() const;
        float prefHeight() const;

        // Auto-sizes actual size from natural size, touching only axes the user did not set; returns true if size changed.
        // Priority per axis: user-set pref > hint > defaultSize; writes width()/height() only, never pref.
        // Window::RenderFrame calls it before each frame for widgets without an arranger;
        // call explicitly to resize in the same frame after content changes.
        bool AutoSize();

        // Measurement protocol: hint = content-based natural size, pref = user-set size, actual = layout result.
        // Desired size precedence: pref > 0 uses pref, pref == 0 uses hint. hint is a pure query, callable at any layout stage.
        // Text widgets need window() to measure; without a window they fall back to defaultSize_, then 0.

        // Returns the suggested natural width; default returns prefWidth() (0 if unset).
        // Containers override to summarize children, leaf widgets to measure content.
        // Widgets that do not override behave as before, so the protocol can be adopted incrementally.
        virtual float hintWidth() const { return prefWidth(); }

        // The widget's self-reported "natural height" (default = prefHeight()).
        // See hintWidth.
        virtual float hintHeight() const { return prefHeight(); }

        // Per-layout-round memoized hint queries: layout calls hintWidth/hintHeight several
        // times per child in one round (restore, measure, place), and text measuring is
        // expensive. The cache is keyed on the global layout epoch (advanced at every frame
        // start and on layout-input changes) and cleared whenever this widget's own layout
        // inputs change. Callers outside layout may keep calling the virtual hints directly.
        float cachedHintWidth() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            const uint32_t ep = static_cast<uint32_t>(MeasureEpochNow());
            if (hintMeasureEpoch_ != ep) {
                hintMeasureEpoch_ = ep;
                hintMeasureWValid_ = hintMeasureHValid_ = false;
            }
            if (hintMeasureWValid_) return hintMeasureW_;
            hintMeasureW_ = hintWidth();
            hintMeasureWValid_ = true;
            return hintMeasureW_;
        }
        virtual void invalidateHintCache() const {
            hintMeasureWValid_ = hintMeasureHValid_ = false;
        }
        float cachedHintHeight() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            const uint32_t ep = static_cast<uint32_t>(MeasureEpochNow());
            if (hintMeasureEpoch_ != ep) {
                hintMeasureEpoch_ = ep;
                hintMeasureWValid_ = hintMeasureHValid_ = false;
            }
            if (hintMeasureHValid_) return hintMeasureH_;
            hintMeasureH_ = hintHeight();
            hintMeasureHValid_ = true;
            return hintMeasureH_;
        }

        // Whether the current geometry can be a layout result for the given natural size:
        // an axis with explicit pref does not depend on content, otherwise the last layout
        // must have restored this hint (or the actual size already equals it).
        // Used by TextWidget to decide whether unchanged text metrics make a relayout a no-op.
        bool geometryMatchesHint(float hintW, float hintH) const;

        // Returns the height needed under a given outer width (incl. padding/border); default forwards to hintHeight().
        // Vertical containers call this before layout for children with heightDependsOnWidth() == true.
        // availWidth is the outer width the parent plans to give this widget.
        virtual float hintHeightFor(float availWidth) const { (void)availWidth; return hintHeight(); }

        // Whether this widget's height depends on width (true = parent fixes width first, then asks hintHeightFor). Default false.
        // Wrapping widgets override to return true (may gate on a runtime switch). See hintHeightFor.
        virtual bool heightDependsOnWidth() const { return false; }

        // Sets a fallback size used only when no user size is set and the natural size cannot be computed (0 = none on that axis).
        // Unlike SetSize it does not write pref, so it never outranks the natural size;
        // priority: pref > measured > hint > defaultSize.
        // Call before attachment to give Button/Label a visible size; once the natural size is computable, it wins.
        void SetDefaultSize(float w, float h) {
            if (rejectIfMovedFrom(__func__)) return;
            defaultW_ = sanitizeDimension(*this, w, "SetDefaultSize", "width");
            defaultH_ = sanitizeDimension(*this, h, "SetDefaultSize", "height");
            RequestWindowRedraw();
        }

        // Current fallback size (0 = unset). See SetDefaultSize.
        float defaultWidth() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            return defaultW_;
        }
        float defaultHeight() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            return defaultH_;
        }

        // Size policy: which axis of the widget is elastic. Namespace-level enum brought into class scope;
        // both Widget::SizePolicy::Expanding and Kit::SizePolicy::Expanding work, so old code is unaffected.
        using SizePolicy = Kit::SizePolicy;

        // Horizontal size policy (default Preferred)
        SizePolicy horizontalPolicy() const {
            if (rejectIfMovedFrom(__func__)) return SizePolicy::Preferred;
            return hPolicy_;
        }
        // Vertical size policy (default Preferred)
        SizePolicy verticalPolicy() const {
            if (rejectIfMovedFrom(__func__)) return SizePolicy::Preferred;
            return vPolicy_;
        }

        // Sets the size policy for both axes. h = horizontal; v = vertical.
        // Only affects the PARENT container's allocation decision, not this widget's geometry, so no relayout notification is fired.
        void SetSizePolicy(SizePolicy h, SizePolicy v) {
            if (rejectIfMovedFrom(__func__)) return;
            hPolicy_ = h; vPolicy_ = v;  RequestWindowRedraw();
        }
        // Sets only the horizontal policy
        void SetHorizontalPolicy(SizePolicy p) {
            if (rejectIfMovedFrom(__func__)) return;
            hPolicy_ = p;  RequestWindowRedraw();
        }
        // Sets only the vertical policy
        void SetVerticalPolicy(SizePolicy p) {
            if (rejectIfMovedFrom(__func__)) return;
            vPolicy_ = p;  RequestWindowRedraw();
        }

        // Sets minimum size limits in pixels; 0 or negative means unlimited (normalized to 0).
        // Raises the maximum to match if the new minimum exceeds it, and grows the current size to the minimum if smaller.
        // Call before SetMaxSize to avoid the maximum being raised.
        void SetMinSize(float minWidth, float minHeight);

        // Sets maximum size limits in pixels; 0 or negative means unlimited (normalized to FLT_MAX internally).
        // If the new maximum is below the current minimum, the minimum is lowered to match.
        // If the current size exceeds the new maximum, the size is shrunk to the maximum.
        void SetMaxSize(float maxWidth, float maxHeight);

        // Sets the minimum width (0 or negative = unlimited)
        void SetMinWidth(float w);

        // Sets the minimum height (0 or negative = unlimited)
        void SetMinHeight(float h);

        // Sets the maximum width (0 or negative = unlimited, normalized to FLT_MAX)
        void SetMaxWidth(float w);

        // Sets the maximum height (0 or negative = unlimited, normalized to FLT_MAX)
        void SetMaxHeight(float h);

        // Current minimum width (0 if unlimited)
        float minWidth() const;

        // Current maximum width (FLT_MAX if unlimited)
        float maxWidth() const;

        // Current minimum height (0 if unlimited)
        float minHeight() const;

        // Current maximum height (FLT_MAX if unlimited)
        float maxHeight() const;

        // Child layout properties: how this widget wants to be placed by its parent.
        // Fields: margin (sibling spacing, pixels), flexGrow (main-axis leftover weight, 0 = none), alignSelf (cross-axis override, unset = inherit).
        // Container properties live in FlexStyle.

        // Sets four-side outer margins (spacing to siblings)
        void SetMargin(float left, float top, float right, float bottom);
        // Sets one margin per axis (left=right=h, top=bottom=v)
        void SetMargin(float horizontal, float vertical);
        // Gets the four-side outer margins
        const Margin& margin() const {
            static const Margin kEmpty{};
            if (rejectIfMovedFrom(__func__)) return kEmpty;
            return margin_;
        }

        // Sets the main-axis flex weight (share of leftover space; 0 = none)
        void SetFlexGrow(float grow);
        // Gets the main-axis flex weight
        float flexGrow() const {
            if (rejectIfMovedFrom(__func__)) return 0.0f;
            return flexGrow_;
        }

        // Sets the cross-axis alignment (overrides the parent's alignItems)
        /// @note 父容器 AlignItems::Stretch 会覆盖交叉轴尺寸，需要 SetAlignSelf(AlignItems::Start/Center/End) 才生效。
        void SetAlignSelf(AlignItems a);
        // Clears the explicit alignSelf so the widget inherits the parent's alignItems.
        // After clearing, hasAlignSelf() returns false and alignSelf() resets to Stretch.
        // The layout layer branches on hasAlignSelf(), so the parent's alignItems applies immediately.
        void ClearAlignSelf();
        // Returns whether an explicit alignSelf exists; false means inherit the parent's alignItems.
        bool hasAlignSelf() const {
            if (rejectIfMovedFrom(__func__)) return false;
            return hasAlignSelf_;
        }
        // Gets the cross-axis alignment; returns Stretch when not explicitly set, so check hasAlignSelf first.
        AlignItems alignSelf() const {
            if (rejectIfMovedFrom(__func__)) return AlignItems::Stretch;
            return alignSelf_;
        }

    protected:
        // Common implementation of the AddWidget trio: moves a widget value into this widget's storage.
        // Returns the stable in-tree reference. If arrangesChildren() is false after adding, a one-shot
        // de-duplicated runtime diagnostic prints once per host/child type pair.
        template<class T>
#if defined(__GNUC__) || defined(__clang__)
        __attribute__((noinline))
#endif
        T& addWidgetValue(T&& w, bool notify = true) {
            static_assert(std::is_base_of_v<Widget, std::decay_t<T>>,
                "AddWidget requires a Kit::Widget-derived control");
            static_assert(!std::is_abstract_v<std::decay_t<T>>,
                "AddWidget cannot instantiate an abstract control (did you forget to implement Paint?)");
            using Plain = std::decay_t<T>;                // Strip references: T is T& when an lvalue is passed

            if (rejectIfMovedFrom(__func__)) return static_cast<Plain&>(w);
            if (!validateIncomingChild(*this, static_cast<const Widget&>(w)))
                return static_cast<Plain&>(w);

            // 改树入口：若本控件已挂载窗口，校验当前线程是否为创建窗口的 UI 线程（非热路径，仅改树时调用）。
            checkTreeMutationThread();

            // Whether this widget arranges children (decides the two things below: diagnostics + auto-size)
            const bool arranges = arrangesChildren();

            // Diagnose BEFORE the move: after moving, the real T only survives as the name Plain, but the report wants the type the caller actually passed (only readable when paired with the host class name).
            if (!arranges)
                reportMisplacedChild(typeid(*this).name(), typeid(Plain).name());

            auto p = std::make_unique<Plain>(std::move(w));   // Library moves internally; no std::move at call sites
            Plain& ref = *p;
            ref.parent_ = this;
            children_.push_back(&ref);
            owned_.push_back(std::move(p));               // Take over the lifetime
            ref.ownedSlot_ = owned_.size() - 1;
            ref.cachedRoot_ = cachedRoot_;
            ref.cachedWindow_ = cachedWindow_;
            if (!ref.children_.empty()) ref.refreshTreeCaches();

            // 挂到已附着的窗口下时，与顶层 AddWidget 一致地注入当前主题（否则子控件会保留构造时的 Light 样式，
            // 在 Dark 主题下出现深色文字配深色背景；已有自定义样式的节点由 applyThemeToPristine 自动跳过）。
            applyThemeToNewChild(ref);

            // 子树结构变化会改变所有祖先容器的 hint 测量结果：
            // 推进布局轮使 hint 缓存失效（子项数键之外的兜底，覆盖祖代聚合值）
            BumpLayoutEpoch();
            BumpHitIndexEpoch();

            // 子项增删必须显式标脏本容器并向上传播布局失效：
            // 静止帧早退路径不遍历控件树，且子项数可能恰好回到上一轮同值，
            // 不能只依赖 EnsureLayout 的 lastChildCount 比较。
            if (notify) OnLayoutInputChanged();
            RequestWindowRedraw();

            // This widget does not arrange children, so this child has no arranger and nothing writes its geometry.
            // Auto-sizing on attach is the only remedy on this path; only when arranges == false, since a layout
            // container's children get geometry from DoLayout and writing here would fight the layout. Call after push: AutoSize needs window()/parent() context.
            if (!arranges) ref.AutoSize();
            return ref;
        }

        // Marks this widget's style as user-set;
        // call from style setters. Window then skips theme overwrite at ATTACH (AddWidget),
        // but an explicit theme change (Window::SetTheme / dark-mode switch) still overwrites. Granularity is the whole widget, not per-field.
        void markStyled() { styled_ = true; invalidateHintCache(); }

        // Virtual implementation hooks for the guarded public shells SetEnabled / SetSize.
        // Derived classes override these instead of the public names.
        virtual void onSetEnabled(bool enabled);
        virtual void onSetSize(float width, float height);

        // Notification hook fired just before a direct child is detached or cleared (not when
        // merely moved with the parent). Containers that cache child pointers (ScrollView's
        // scroll anchor) override this to drop the stale pointer before storage is released.
        virtual void OnChildRemoved(Widget& child) { (void)child; }

        // Notification hook when layout input changes. A "layout input" is any field that changes the PARENT's layout
        // result: size, min/max constraints, margin, flexGrow, alignSelf, visibility. After any of these changes, Widget notifies its DIRECT
        // parent;
        // parents that want to relayout override this; the default forwards the notification upward
        // so non-arranging hosts still propagate. Position (SetPosition) is NOT a trigger. Sizes written back DURING layout do not trigger relayout.
        virtual void OnLayoutInputChanged() { notifyLayoutInputChanged(); }

        // Whether this widget is inside its own DoLayout pass right now. During a layout
        // pass, child geometry writes are part of the pass's output and need no per-child
        // upward notification; the layout bumps the hit-index epoch once when it finishes.
        virtual bool performingLayout() const { return false; }

        // Declares that this widget holds a native surface; derived classes call it once in their constructor.
        // Once set, the host calls syncNativeSurface every frame regardless of painting (cache hits, culling, zero size).
        // The bit moves with value-semantics relocation, so it survives AddWidget.
        void markNativeSurface() { nativeSurface_ = true; }

        // ---- Animation hooks (overridden by visual widgets; default no-ops) ----
        /// @brief Applies an animated opacity value (clamped 0..1); base widgets use the render multiplier
        virtual void setAnimatedOpacity(float value);
        /// @brief Applies an animated color to the background/text slot
        virtual void setAnimatedColor(ColorTarget target, const Color4f& color);
        /// @brief Reads the current color of a slot (start value for AnimateColor)
        virtual Color4f animatedColor(ColorTarget target) const;

    private:
        float x_ = 0.0f, y_ = 0.0f, w_ = 0.0f, h_ = 0.0f;
        // User-intent size, written by SetSize/SetWidth/SetHeight; layout only reads it.
        // The move constructor MUST carry these.
        float prefW_ = 0.0f, prefH_ = 0.0f;

        // Last natural sizes consumed by restorePrefSize() (only for axes without pref);
        // lets content setters tell whether actual geometry already reflects those hints.
        float layoutHintW_ = 0.0f, layoutHintH_ = 0.0f;
        bool  layoutHintWValid_ = false, layoutHintHValid_ = false;

        // ---- Animation state (base opacity multiplier, transform, owned animations) ----
        float animOpacity_ = 1.0f;      // whole-widget opacity multiplier (base Widget only)
        float animScale_ = 1.0f;        // uniform scale (1 = identity)
        float animRotation_ = 0.0f;     // degrees, clockwise
        std::vector<std::pair<int, std::shared_ptr<Animation>>> animations_;  // key + owned animation
        // Launches a keyed animation: cancels any existing animation in the same property slot.
        Animation& launchAnimation(int key, float durationMs, Easing easing,
            std::function<void(float)> update, std::function<void()> onDone);
        float minW_ = 0.0f, minH_ = 0.0f;                 // 0 = unlimited
        float maxW_ = FLT_MAX, maxH_ = FLT_MAX;           // FLT_MAX = unlimited

        // Size intent snapshot taken before the first global geometry override is pushed (see PushGlobalGeometry).
        // Restored when the override disappears, so clearing the global style undoes the sizes instead of freezing the override's last values.
        float geoBaseW_ = 0.0f, geoBaseH_ = 0.0f;
        float geoBaseMinW_ = 0.0f, geoBaseMinH_ = 0.0f;
        float geoBaseMaxW_ = FLT_MAX, geoBaseMaxH_ = FLT_MAX;
        bool  geoOverridden_ = false;

        // Fallback size written by SetDefaultSize, used only when neither pref nor hint provides a value.
        // Never outranks the natural size; priority is pref > measured > hint > defaultSize.
        // The move constructor MUST carry these.
        float defaultW_ = 0.0f, defaultH_ = 0.0f;

        // Size policy: the parent decides whether to stretch by it;
        // moves with the value. Default Preferred: wants the hint but may be stretched when space allows.
        SizePolicy hPolicy_ = SizePolicy::Preferred;
        SizePolicy vPolicy_ = SizePolicy::Preferred;

        bool visible_ = true;                             // false = not rendered, not hit

        // Whether auto-filling the window client area (SetFillWindow; moves with the value)
        bool fillWindow_ = false;

        // Whether this widget holds a native surface (set by markNativeSurface(); moves with the value).
        // See hasNativeSurface() / syncNativeSurface().
        bool nativeSurface_ = false;

        // The mouse cursor this widget declares (SetCursor; moves with value)
        Cursor cursor_ = Cursor::Arrow;

        std::string objectName_;                          // objectName (SetObjectName; moves with value)

        // ---- Hover tooltip (SetTooltip; moves with value) ----
        // Three strings instead of one TooltipContent: this header must not include ZeTooltip.h back (it would form the cycle ZeWidget -> ZeTooltip -> ZeTextWidget -> ZeWidget).
        std::string tooltipText_;                         // Tooltip body
        std::string tooltipTitle_;                        // Tooltip title (optional)
        std::string tooltipIcon_;                         // Tooltip icon path (optional)

        bool focusable_ = false;                          // Focus eligibility (SetFocusable; moves with value)
        bool imeEnabled_ = true;                          // Widget::SetImeEnabled flag (default true; moves with value)
        bool focused_ = false;                            // Whether focus is held (only Window::setFocused writes it)
        bool disabled_ = false;                           // Disabled state (SetEnabled; user setting, moves with value)
        bool styled_ = false;                             // Whether the user Set a style (theme injection at attach defers to it; moves with value)
        bool useGlobalStyle_ = true;                      // Whether the global per-type style applies here (SetUseGlobalStyle; moves with value)
        std::type_index styleTag_ = std::type_index(typeid(void));  // Selected style tag; typeid(void) = unnamed default (SetStyle<Tag>; moves with value)

        // Child layout properties: how this widget wants to be placed, matching the FlexStyle.h boundary.
        Margin    margin_;                                // Four-side outer margins
        float     flexGrow_ = 0.0f;                       // Main-axis flex weight (0 = no share)
        AlignItems alignSelf_ = AlignItems::Stretch;      // Cross-axis alignment (hasAlignSelf_ decides whether it applies)
        bool      hasAlignSelf_ = false;                  // false = inherit the parent's alignItems

        // Clamps the current size back into [min, max]
        void clampSize();

        // Restores the actual size to the "user-intent size"; call for every child before each layout round.
        // Layout input must depend only on user intent plus this round's available space, never the previous round.
        // Without restoring, w_/h_ hold last round's result and grow/Stretch using it as a baseline becomes a one-way ratchet.
        void restorePrefSize();
        // 新子控件挂载时注入当前窗口主题（仅未自定义样式的节点）
        void applyThemeToNewChild(Widget& child);

        // Writes the "actual size" directly, never touching pref (layout write-back only).
        // Layout must NEVER write back via the public SetSize, or the result enters pref and the next round uses it as baseline.
        // Called only through LayoutAccess.
        void setActualSize(float w, float h);
        // 布局写回位置（仅由 LayoutAccess 调用，不触发静默覆盖提示）
        void setActualPosition(float x, float y);

    protected:

        // Notifies the parent chain that this widget's layout input changed (size, min/max, margin, flexGrow, alignSelf, visibility, position).
        // Propagates upward via LayoutBase::OnLayoutInputChanged since container size depends on content;
        // the propagating_ gate processes each input once per node.
        // protected: LayoutBase::OnLayoutInputChanged calls it to report up.
        void notifyLayoutInputChanged();

        // Reports "geometry changed; recompute hover/cursor state next frame". Call once when relayout settles;
        // Window recomputes hover uniformly.
        // Distinct from RequestWindowRedraw (repaint) - do not merge. protected: used by internal geometry paths;
        // widget authors do not need it.
        void noteHoverResync() const;

        // Re-pushes the focused-widget IME wish to the platform (called when a state
        // affecting wantsIme() changes without a focus edge, e.g. SetReadOnly).
        void refreshPlatformIme();

        // Focus request/release for MODAL widgets only; ordinary widgets cannot see these protected members.
        // Forwards to Window::setFocusedWidget (Widget is a friend of Window); call only when attached to a window.

        // Requests focus onto this widget (silently skipped while not attached to a window).
        // Should only be called by modal widgets on the "open" edge, not in constructors / ApplyTheme and the like;
        // that would bypass focus arbitration.
        void requestFocus();

        // Releases focus (only if currently held; a no-op when not held)
        void clearFocus();

    private:

        // Finds a direct child by objectName; returns nullptr if not found (empty names never match).
        // Non-template bridge used by FindWidget / SetWidget; implemented in ZeWidget.cpp.
        Widget* findChildByName(const std::string& name);

        // ---- Non-template bridges for recursive find / traverse ----
        // Templates wrap these bridges and cast the returned Widget* to T;
        // the bridge returns the named Widget* without dynamic_cast.
        // Dynamic type validation happens in the template layer, not the bridge.
        Widget* findDeepByName(const std::string& name);
        void    findAllByName(const std::string& name, std::vector<Widget*>& out);
        void    visitTreeRaw(void (*fn)(Widget&, int, void*), void* ctx, int depth);

    public:
        // Collects all name matches in this widget's subtree into out (pre-order). This widget itself IS included (not just descendants).
        // Public entry used by Window::FindWidgetDeep / FindAll while walking top-level widgets.
        void findDeepCollect(const std::string& name, std::vector<Widget*>& out) {
            // MUST include self: Window::FindWidgetDeep calls this once per top-level widget, so searching only children_ would make a top-level widget attached directly to the window unfindable.
            if (hasObjectName(name)) out.push_back(this);
            findAllByName(name, out);
        }

    private:

        // Recursively finds the first widget matching both name and type (template layer: casting + type validation).
        template<class T>
        T* findDeep(const std::string& name) {
            // Cast each candidate: a name match with the wrong type must keep searching, not stop at the first same-named widget.
            std::vector<Widget*> hits;
            findAllByName(name, hits);
            for (Widget* w : hits)
                if (T* t = dynamic_cast<T*>(w)) return t;
            return nullptr;
        }

        // Recursively finds all widgets matching both name and type
        template<class T>
        void findAllInto(const std::string& name, std::vector<T*>& out) {
            std::vector<Widget*> hits;
            findAllByName(name, hits);
            for (Widget* w : hits)
                if (T* t = dynamic_cast<T*>(w)) out.push_back(t);
        }

        // VisitTree's implementation: wraps any callable into a C-style callback (keeps the bridge non-template)
        template<class F>
        void visitTreeImpl(F& f, int depth) {
            struct Bridge {
                static void Thunk(Widget& w, int d, void* ctx) {
                    (*static_cast<F*>(ctx))(w, d);
                }
            };
            visitTreeRaw(&Bridge::Thunk, &f, depth);
        }

        // Validates adding `child` under `parent`; reports a DEF_PARENT violation once and returns false
        // when the child is null/moved-from, the parent itself, an ancestor (cycle), already a child
        // of this parent (duplicate), already parented elsewhere, or still attached to a window.
        static bool validateIncomingChild(const Widget& parent, const Widget& child);

        // Recomputes cachedWindow_ / cachedRoot_ for this widget and its entire subtree from
        // parent_ / owner_. Call after any change to this widget's parent_ or owner_ (attach,
        // detach, move). For a leaf child this only touches two fields.
        void refreshTreeCaches();
        static void reportTreeViolation(const char* violation, const Widget& target, const Widget& child);
        static void reportTreeViolationNull(const char* violation, const Widget& target);
        static void reportTreeViolationForWindow(const char* violation, const Widget& child);
        static float sanitizeDimension(const Widget& self, float v, const char* what, const char* axis);

        // Runtime diagnostic: reports once when a non-arranging widget is given a child; hostType/childType are typeid names.
        // Backstops AddWidget's [[deprecated]] check for AddWidgetUnchecked and prebuilt binaries;
        // output goes to OutputDebugStringA and stderr.
        // Same host+child pair reported only once (static de-dup table). Implemented in ZeWidget.cpp.
        static void reportMisplacedChild(const char* hostType, const char* childType);

        // Truly destroys a direct child (with its subtree) and frees it from the owned_ storage.
        // Implemented in ZeWidget.cpp; used by SetWidget's "replace" semantics, NOT RemoveWidget.
        void destroyChild(Widget& child);

        // Shared implementation of releaseChild; notify=false lets SetWidget replace detach
        // the old child without firing a transient layout-input notification.
        std::unique_ptr<Widget> releaseChildImpl(Widget& child, bool notify);

        // 控件树只能由创建窗口的 UI 线程访问：若本控件已挂载窗口且当前线程不是 UI 线程，
        // 打印一次性告警并在 Debug 下触发断言。只在改树入口调用（不进绘制/布局热路径）。
        void checkTreeMutationThread() const;

        Widget* parent_ = nullptr;                        // Parent widget (borrowed, weak reference, non-owning)
        std::vector<Widget*> children_;                   // Children (borrowed, weak references, non-owning)
        Window* owner_ = nullptr;                         // Owning window (borrowed, weak reference, non-owning)

        // Cached tree context, kept in sync by every attach/detach path via refreshTreeCaches():
        //   cachedWindow_ = nearest owning window (this->owner_ or inherited from parent_)
        //   cachedRoot_   = root of this widget's tree (topmost parentless ancestor; self for a root)
        // window() and the attach-time cycle check read these in O(1) instead of walking the
        // parent chain, which made building deeply nested trees O(depth) per add.
        Window* cachedWindow_ = nullptr;
        Widget* cachedRoot_ = this;

        // Frame paint fragment cache: stores only the primitives this widget painted last frame, not children.
        // Raw pointer is deleted in ~Widget() (defined in the .cpp where PaintFragment is complete); do not delete elsewhere.
        // paintDirty_ is conservative: set true whenever appearance may have changed, so Paint re-runs.
        PaintFragment* paintCache_ = nullptr;   // This widget's own fragment cache (owned)
        mutable bool paintDirty_ = true;  // true = Paint must re-run this frame (mutable: repaint request is logically const)
        mutable bool paintTimed_ = false;  // Last recording scheduled a timed wake (cursor blink) -> never cached

        // Per-layout-epoch hint measurement cache (see cachedHintWidth / cachedHintHeight).
        mutable uint32_t hintMeasureEpoch_ = 0;
        mutable float    hintMeasureW_ = 0.0f;
        mutable float    hintMeasureH_ = 0.0f;
        mutable bool     hintMeasureWValid_ = false;
        mutable bool     hintMeasureHValid_ = false;

        // Storage for AddWidget value takeover; this widget owns the children's storage.
        // Must be declared AFTER children_: reverse-order destruction frees storage first, so children's
        // destructors still find children_ valid when they callback RemoveWidget.
        std::vector<std::unique_ptr<Widget>> owned_;

        // Position of this widget inside its parent's owned_ vector, or kNoOwnedSlot when
        // not owned by a parent. Kept in sync by the attach/release paths so DestroyWidget
        // can release in O(1) (owned_ order is irrelevant) instead of scanning the vector.
        static constexpr std::size_t kNoOwnedSlot = static_cast<std::size_t>(-1);
        std::size_t ownedSlot_ = kNoOwnedSlot;

        // True while this widget is tearing down every child at once (~Widget / ClearChildren).
        // RemoveWidget is then a back-link break only: the owner releases the table and the
        // window links in one pass, so child destructors do not pay an O(n) children_ erase
        // each (bulk teardown would otherwise be O(n^2)).
        bool detachingAll_ = false;

        // Widget-level filters (non-owning)
        // One filter installation record
        struct FilterSlot {
            EventFilter* filter = nullptr;   // The filter itself (borrowed, weak reference)
            FilterId     id = 0;             // Handle assigned at install time
        };
        std::vector<FilterSlot> filters_;    // Filters installed on this widget (order = execution order)
        FilterId nextFilterId_ = 1;          // Next available handle (0 is the "invalid" sentinel, never allocated)

        // Allocates a new handle
        FilterId allocFilterId() { return nextFilterId_++; }

        // Changes the focus state and notifies OnFocusIn / OnFocusOut only on edges.
        // Called only by Window during focus arbitration (friend class Window).
        // Setting the same value again is side-effect free (no repeated notification).
        void setFocused(bool focused);

        // Detaches a filter by id; no visibility/logging. Used by the ~EventFilter callback.
        void detachEventFilter(FilterId id);

        // Runs this widget's filters over a mouse event; true = intercepted by some filter.
        // All filters run to completion (not short-circuited); any true intercepts the event.
        bool runMouseFilters(Window& win, MouseEvent& e);

        // Runs this widget's filters over a key event; true = intercepted by some filter
        bool runKeyFilters(Window& win, KeyEvent& e);

        friend class Window;
        friend class EventFilter;      // Lets ~EventFilter unregister itself
        friend struct HitTestAccess;   // Lets Kit::HitTest read the hierarchy (see ZeHitTest.h)
        friend struct LayoutAccess;    // Lets layout restore pref / write only actual (see below)
        friend struct PaintCacheAccess;// Lets the renderer read/write the fragment cache (see ZePaintCache.h)
        void setOwner(Window* w) { owner_ = w; }
        Window* owner() const { return owner_; }

    protected:
        // Prints a one-shot diagnostic when an already-moved widget is accessed; empty in release.
        // Call only from accessors on already-moved objects; de-duplicated to avoid spam on repeated reads.
        // Protected so derived widgets' accessors (e.g. TextWidget::Text()) can call it.

        // Prints a diagnostic when a moved-away shell is accessed (active in all builds).
        // @param what the accessed member name (e.g. "Text"), included in the diagnostic text.
        // De-duplicated by (dynamic type, what): the same pair reports once.
        void diagnoseMovedFrom(const char* what) const;
        void diagnoseDestroyed(const char* what) const;

        // Unified liveness/moved-from guard: returns true (and reports once) when this
        // receiver was destroyed or is a moved-from shell. The registry check runs before
        // touching any member, so a stale reference is rejected instead of faulting.
        bool rejectIfMovedFrom(const char* what) const {
            if (!Detail::WidgetPointerAlive(this)) {
                diagnoseDestroyed(what);
                return true;
            }
            if (!movedFrom_) return false;
            diagnoseMovedFrom(what);
            return true;
        }

    protected:
        bool movedFrom_ = false;   // Whether already moved away (sole write point is the move ctor; see isMovedFrom)

        // File drag-and-drop: widget-level drop target; see the SetAcceptFileDrop section above.
        bool acceptFileDrop_ = false;  // Whether this widget is a file-drop target

        // ---- Widget-to-widget drag and drop ----
        bool dragEnabled_ = false;                    /// < Drag source enabled
        float dragThreshold_ = 4.0f;                  /// < Pixels of travel before press becomes drag
        bool dropTargetEnabled_ = false;              /// < Drop target enabled by SetDropTypes
        DropEffect dropEffect_ = DropEffect::Move;    /// < Default offered effect
    };

    // ---------------------------------------------------------------------
    // WidgetHandle<T>: weak reference to a widget in the value-semantics tree.
    // Unlike a raw Widget* / Widget&, a handle survives ClearChildren, DestroyWidget,
    // SetWidget replacement, parent/window destruction, and allocator address reuse:
    // get() returns nullptr once the referenced widget is gone.
    // T defaults to Widget; handles to concrete types are implicitly constructible from T&.
    // ---------------------------------------------------------------------
    template <class T = Widget>
    class WidgetHandle {
        static_assert(std::is_base_of_v<Widget, T>,
            "Kit::WidgetHandle<T>: T must derive from Kit::Widget");

        Widget* ptr_ = nullptr;
        uint64_t token_ = 0;
        mutable uint64_t epoch_ = 0;

        void assign(T& w) noexcept {
            ptr_ = nullptr;
            token_ = 0;
            epoch_ = 0;
            const uint64_t e0 = Detail::WidgetLifeEpoch();
            // One registry lookup (thread-cached) returns the generation token; a
            // moved-from shell has already unregistered/re-registered separately.
            const uint64_t t = Detail::WidgetToken(&w);
            if (t == 0 || w.isMovedFrom()) return;
            ptr_ = &w;
            token_ = t;
            const uint64_t e1 = Detail::WidgetLifeEpoch();
            epoch_ = (e0 == e1) ? e1 : 0;
        }

    public:
        WidgetHandle() = default;
        WidgetHandle(T& w) noexcept { assign(w); }

        static WidgetHandle from(T& w) noexcept {
            WidgetHandle h;
            h.assign(w);
            return h;
        }

        // Returns the live widget, or nullptr if it was destroyed, moved from, or its address
        // was reused by a different widget.
        T* get() const noexcept {
            if (!ptr_) return nullptr;
            // Fast path: nothing was created or destroyed since the handle was last
            // validated, so the pointer/token pair is still current (no registry lock).
            if (epoch_ != 0 && epoch_ == Detail::WidgetLifeEpoch()) {
                if (ptr_->isMovedFrom()) return nullptr;
                return static_cast<T*>(ptr_);
            }
            if (Detail::WidgetToken(ptr_) != token_) return nullptr;
            if (ptr_->isMovedFrom()) return nullptr;
            epoch_ = Detail::WidgetLifeEpoch();
            return static_cast<T*>(ptr_);
        }
        T* operator->() const noexcept { return get(); }
        T& operator*() const noexcept { return *get(); }
        explicit operator bool() const noexcept { return get() != nullptr; }
        bool alive() const noexcept { return get() != nullptr; }
        bool isValid() const noexcept { return get() != nullptr; }
        void reset() noexcept { ptr_ = nullptr; token_ = 0; epoch_ = 0; }
        bool operator==(const WidgetHandle& o) const noexcept {
            return ptr_ == o.ptr_ && token_ == o.token_;
        }
        bool operator!=(const WidgetHandle& o) const noexcept { return !(*this == o); }
    };

    // As<T> downcasts the Widget& received in event callbacks to a concrete widget type.
    // Caller must know the sender's real type; a mismatch is a programming error (asserted in debug builds).
    // @param T target widget type

    // Downcasts a widget reference to its known type T; the official way to reach concrete interfaces in event callbacks.
    // T must derive from Widget and match the object's real type; a mismatch is a programming error.
    // Validated in debug, a pure static_cast in release (zero cost).
    template <class T>
    T& As(Widget& w) {
        static_assert(std::is_base_of_v<Widget, T>,
            "Kit::As<T>: T must derive from Kit::Widget");
#if defined(_DEBUG)
        // debug: a type mismatch surfaces immediately (assert, not UB); compiled out in release.
        T* p = dynamic_cast<T*>(&w);
        assert(p && "Kit::As<T>: target type does not match the actual widget type (wrong callback?)");
        return *p;
#else
        return static_cast<T&>(w);
#endif
    }

    // const overload (for read-only access to widget parameters)
    template <class T>
    const T& As(const Widget& w) {
        static_assert(std::is_base_of_v<Widget, T>,
            "Kit::As<T>: T must derive from Kit::Widget");
#if defined(_DEBUG)
        const T* p = dynamic_cast<const T*>(&w);
        assert(p && "Kit::As<T>: target type does not match the actual widget type (wrong callback?)");
        return *p;
#else
        return static_cast<const T&>(w);
#endif
    }

    // Dedicated channel for layout algorithms writing child geometry.
    // Layout must use this instead of SetSize: SetSize also updates the user-intent size (pref), so writing results through it feeds them back as input and ratchets.
    // Restore the reading with RestorePref, write the result with SetActual; neither touches pref.
    struct LayoutAccess {
        // Restores a child's actual size to its "user-intent size"; call at the start of each layout round.
        static void RestorePref(Widget& w) { w.restorePrefSize(); }

        // Writes a child's actual size (never touches pref)
        static void SetActual(Widget& w, float width, float height) {
            w.setActualSize(width, height);
        }

        // 布局算法写回子控件位置（不触发"SetPosition 在布局容器内无效"提示）
        static void SetActualPosition(Widget& w, float x, float y) {
            w.setActualPosition(x, y);
        }
    };
}
