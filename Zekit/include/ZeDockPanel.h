// ZeDockPanel.h: a draggable dock panel grid container.
// Lays out titled panes on a grid with draggable splitters;
// dragging a title bar onto another pane's left/right/top/bottom/center splits the grid or swaps panes in place.
// AddPane moves the content widget into the tree and returns a stable reference to the placed copy.

#pragma once
#include "ZePanel.h"
#include "ZeSelfAction.h"
#include "ZeTheme.h"     // DockPanelStyle / TextStyle (the container needs its theme section)

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Kit {

    // Dock side (shared by drag drop targets and code-driven docking)
    enum class DockSide {
        Center,   // Center: the root cell when the tree is empty, otherwise swap with the target
        Left,     // Left half of the target
        Right,    // Right half of the target
        Top,      // Top half of the target
        Bottom,   // Bottom half of the target
    };

    // Dock panel: titled panes on a grid, with drag docking and draggable splitters
    class DockPanel : public Panel {
    public:
        // Theme section patched by Kit::style<DockPanel>;
        // declared by the widget so a type is never given a section it does not read.
        static DockPanelStyle& StyleSlot(Theme& t) { return t.dockPanel; }
        DockPanel();
        ~DockPanel() override;

        // Move constructor must be declared explicitly: the destructor suppresses the implicit move, so AddWidget's make_unique<DockPanel>(std::move(w)) would fall back to the deleted base copy constructor.
        // Moving is safe because DockPane::ownerPane() computes the owner along the parent chain instead of caching a container reference.
        DockPanel(DockPanel&&) = default;
        DockPanel& operator=(DockPanel&&) = delete;
        DockPanel(const DockPanel&) = delete;
        DockPanel& operator=(const DockPanel&) = delete;

        // Adds a titled pane docked at `side`; an lvalue content is moved into the tree.
        // Returns the placed copy in the tree (address-stable across layout changes).
        // Empty tree: any side becomes the root; non-empty Left/Right/Top/Bottom wraps the whole tree;
        // Center splits beside the root.
        template<class T>
        T& AddPane(std::string title, T&& content, DockSide side = DockSide::Center) {
            // Adds the pane frame to this container's child list first, then moves content into it.
            // The returned reference is the tree's copy, not the temporary;
            // the frame holds no container reference, so moving the container is safe.
            DockPane& pane = AddChild(DockPane(std::move(title)));
            // 2. Content goes into the pane (value semantics, parent chain set up)
            T& placed = pane.AddChild(std::forward<T>(content));
            pane.setContent(placed);
            // 3. Register in the pane table: paneCount / paneAt / paneOf and all "find pane by content" APIs walk this table.
            // The dock tree only holds Leaf pointers;
            // this table is the single ledger of which panes still live in this container.
            panes_.push_back(&pane);
            // 4. Attach to the dock tree (touches only the tree structure, not the widget tree)
            attachPane(&pane, side);
            return placed;
        }

        // Removes a pane (its content widget is destroyed too). Returns true if found.
        // Do not remove panes during a drag: pointer capture is attached to the pane's title bar and the release would reach an already destroyed widget.
        // Remove after release.
        bool RemovePane(Widget& content);

        // Removes all panes (content widgets destroyed too)
        void ClearPanes();

        // Pane count (including panes hidden via HidePane)
        std::size_t paneCount() const { return panes_.size(); }

        // Content widget of pane `index` (order = add order; nullptr if out of range)
        Widget* paneAt(std::size_t index) const;

        // Title of pane `index` (empty string if out of range)
        const std::string& paneTitleAt(std::size_t index) const;

        // Title of the pane holding `content`
        void SetPaneTitle(Widget& content, std::string title);
        const std::string& paneTitle(Widget& content) const;

        // Index of the pane holding `content` (-1 if not found)
        int indexOf(const Widget& content) const;
        // Whether `content` belongs to this container
        bool contains(const Widget& content) const { return indexOf(content) >= 0; }

        // Re-docks a pane already in the container, equivalent to dragging it to a side of the whole tree.
        // Returns false if the content does not belong to this container or the tree only holds it.
        bool Dock(Widget& content, DockSide side);

        // Docks content beside target; Center swaps the two panes, other sides split the target's cell.
        // Returns false if content is not in this container, content == target, or target is invisible.
        bool Dock(Widget& content, Widget& target, DockSide side);

        // Visibility: hiding keeps the content in the tree; show it again anytime.
        // Collapses a pane (neighbors take over its cell; the splitter disappears).
        void HidePane(Widget& content);
        // Shows it again
        void ShowPane(Widget& content);
        // Whether the pane is currently visible
        bool isPaneVisible(const Widget& content) const;

        // Title bar height in pixels; also sets the top edge of the pane content area.
        void SetTitleBarHeight(float h);
        float titleBarHeight() const { return titleBarHeight_; }

        // Splitter thickness in pixels (also the gap width between cells)
        void SetSplitterWidth(float w);
        float splitterWidth() const { return splitterW_; }

        // Appearance (rounded cards + quiet splitters)
        // Corner radius of a pane in pixels (0 = square); the title bar rounds only its top two corners.
        // Radius is visual only: hit testing stays rectangular, so keep gaps >= 6px to hide the difference.
        void SetPaneRadius(float r);
        float paneRadius() const { return paneRadius_; }

        // Pane border (default 0 = none). Panes already have gaps and background contrast;
        // an extra outline caused the reported "black line" look.
        // Only worth enabling when a pane sits on a non-container background (e.g. a lone pane in a floating window).
        void SetPaneBorder(float width, const Color4f& color);
        float paneBorderWidth() const { return paneBorderW_; }
        const Color4f& paneBorderColor() const { return paneBorderC_; }

        // Whether splitters are drawn at rest (default false: hover/drag only). Enabling restores the old "line in every gap" look;
        // not recommended.
        void SetHandleAlwaysVisible(bool on);
        bool isHandleAlwaysVisible() const { return handleAlwaysVisible_; }

        // Grip thickness in pixels (0 = auto: 45% of the gap width, clamped to 2-4px)
        void SetHandleThickness(float px);
        float handleThickness() const { return handleThickness_; }

        // Minimum cell size (lower bound when dragging splitters)
        void SetPaneMinSize(float minW, float minH);
        float minPaneWidth() const { return minPaneW_; }
        float minPaneHeight() const { return minPaneH_; }

        // Main-axis pixels a code-docked pane takes (default 200)
        void SetDefaultDockSize(float px);
        float defaultDockSize() const { return defaultDockSize_; }

        // Whether pane title bars can be dragged (the close button keeps working)
        void SetDragEnabled(bool on) { dragEnabled_ = on;  RequestWindowRedraw();}
        bool isDragEnabled() const { return dragEnabled_; }

        // Whether tearing off into a floating window is allowed (default yes).
        // The torn-off window shares the main window's renderer context; dropping it back inside the host re-docks it.
        // Without Capability::ChildWindow support, dragging out cancels instead.
        void SetFloatEnabled(bool on) { floatEnabled_ = on;  RequestWindowRedraw();}
        bool isFloatEnabled() const { return floatEnabled_; }
        // Whether a pane is currently floating (host-side query)
        bool hasFloatingPane() const { return floatDock_ != nullptr; }

        // Interaction state (read by both painting and diagnostics).
        // Whether a pane is being dragged right now.
        bool isDragging() const { return dragging_; }
        // Current drop side while dragging (Center when not dragging / no target)
        DockSide dragTargetSide() const { return dropSide_; }
        // Content widget of the pane under the drop target (nullptr if none)
        Widget* dragTargetPane() const { return dropTargetContent_; }
        // Drop target rect (client coordinates; returns false when no target)
        bool dropRect(float& x, float& y, float& w, float& h) const;

        // Callbacks
        // Called when a pane's close button is clicked (payload = content widget); the callback decides whether to collapse.
        // Without a callback it falls back to HidePane, otherwise the close button does nothing.
        void SetOnPaneCloseRequest(SelfAction1<Widget*> cb) { onPaneCloseRequest_ = std::move(cb); }

        // Called after the dock structure changes: drag settled, code Dock succeeded, or pane removed.
        void SetOnDockChanged(SelfAction cb) { onDockChanged_ = std::move(cb); }

        // Measurement / layout / painting / theme
        // Natural size = the grid size computed recursively from the dock tree (not a linear sum of children)
        float hintWidth() const override;
        float hintHeight() const override;

        // Lays out every cell recursively and computes splitter rects; shared by painting and hit testing.
        void DoLayout() override;

        // Container skeleton + all splitters + the drop target highlight
        void Paint(FrameCollector& fc) const override;

        // Injects from the theme's dockPanel section (forwarded to every pane)
        void ApplyTheme(const Theme& t) override;

        // ---- Interaction ----
        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseMove(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;
        void OnMouseLeave() override;

        // Double arrow over a splitter (or while dragging one) -- matches Splitter
        Cursor cursorAt(float x, float y) const override;

    private:
        // Internal part: one pane (title bar + content area).
        // Must be defined in the header: AddPane is a template whose body calls AddChild on DockPane, which needs the complete type.
        // Private nested class keeps it out of the public surface without hurting AddPane.
        class DockPane : public Panel {
        public:
            explicit DockPane(std::string title);

            // DockPanel is the only class allowed to dismantle a pane (tear-off needs title_ / content_).
            // Nested classes can access the outer class's private members, but not vice versa (C2248), hence this declaration.
            friend class DockPanel;

            // Returns the owning DockPanel by walking the parent chain; no cached pointer, so it stays valid after moves.
            // Returns nullptr transiently while a pane is being removed.
            // Call only from the UI thread; one dynamic cast per mouse event.
            DockPanel* ownerPane() const;

            void SetTitle(std::string title) { title_ = std::move(title);  RequestWindowRedraw();}
            const std::string& title() const { return title_; }

            // Content widget (filled back in by the container after AddPane)
            Widget* content() const { return content_; }
            // Claims the content widget for this cell (it becomes the cell's only child) and sets its main-axis flex to 1.
            // Without flex 1 a Preferred child gets only its hint height, leaving blank pane background instead of filling the cell.
            // Cross-axis width is covered by Panel's alignItems = Stretch.
            void setContent(Widget& c) {
                content_ = &c;
                c.SetFlexGrow(1.0f);
            }

            // Injects from the theme section (background / border / title bar / text / close colors)
            void setStyle(const DockPanelStyle& s, float titleBarHeight);
            // Whether the title bar is currently pressed (drag highlight)
            void setTitleActive(bool on);

            void Paint(FrameCollector& fc) const override;
            void ApplyTheme(const Theme& t) override;

            bool OnMousePress(MouseEvent& e) override;
            bool OnMouseMove(MouseEvent& e) override;
            bool OnMouseRelease(MouseEvent& e) override;
            void OnMouseLeave() override;

        private:
            // A rect (the few shapes shared by painting and hit testing)
            struct Rect { float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f; };
            // Title bar rect (the top edge of this pane; height = theme titleBarHeight)
            Rect titleBarRect() const;
            // Close button square (right side of the title bar; empty rect when too small to fit)
            Rect closeRect() const;
            // Whether (px, py) is on the title bar's draggable area (outside the close button)
            bool hitTitleBar(float px, float py) const;
            // Whether (px, py) is on the close button
            bool hitClose(float px, float py) const;

            std::string title_;
            Widget*    content_ = nullptr;   // Borrowed (content owned by this pane)

            bool hoverClose_ = false;        // Close button hover state
            bool pressedClose_ = false;      // Close button pressed (counts only if released on it)
            bool titleActive_ = false;       // Title bar held / being dragged

            // ---- Theme injection ----
            Color4f   background_{ 0, 0, 0, 0 };
            Color4f   borderColor_{ 0, 0, 0, 0 };
            float     borderWidth_ = 0.0f;
            float     radius_ = 0.0f;              // Card corner radius (title bar takes the top two)
            Color4f   titleBarColor_{ 0, 0, 0, 0 };
            float     titleDividerAlpha_ = 0.5f;   // Alpha multiplier of the title bar divider line
            Color4f   accentColor_{ 0, 0, 0, 0 };   // Accent while the title bar is held (= theme handleActiveColor)
            TextStyle titleStyle_;
            Color4f   closeColor_{ 0, 0, 0, 0 };
            Color4f   closeHoverColor_{ 0, 0, 0, 0 };
            float     titleBarHeight_ = 26.0f;
            // Bottom padding of the content area (= card radius, exposing the bottom corner arcs)
            float     padBottom_ = 0.0f;
            float     closeSize_ = 14.0f;
        };

        // Internal part: drop target highlight (overlay, not hit-testable)
        class DropIndicator : public Widget {
        public:
            DropIndicator() = default;

            // Wants a second paint pass only while dragging with a drop target
            bool paintsOnTop() const override;
            // Always false: the hint is for looking, it must not block the mouse
            bool HitTest(float x, float y) const override { (void)x; (void)y; return false; }
            void Paint(FrameCollector& fc) const override;
            void ApplyTheme(const Theme& t) override;

        private:
            Color4f dropColor_{ 0, 0, 0, 0 };
            float   dropBorderWidth_ = 2.0f;
        };

        // Dock tree: each node is either a cell (leaf = one pane) or a split.
        struct Node {
            bool  leaf = true;

            // ---- Leaf ----
            DockPane* pane = nullptr;      // Pane in this cell (borrowed; widget owned by the container)

            // ---- Split ----
            bool  horizontal = true;       // true = left/right split (first on the left); false = top/bottom (first on top)
            float ratio = 0.5f;            // First's share of the available main axis (0-1)
            int   first = -1;              // Child node index (-1 = none)
            int   second = -1;

            // Pixels requested by code docking for this side, converted to a ratio at first layout.
            // Not converted in attachPane because the container is usually still 0x0 then (AddPane is typically called before Show()), which would yield NaN / 0 ratios.
            float pendingPx = 0.0f;
            bool  pendingIsFirst = false;  // Does pendingPx refer to the first (Left/Top) side
            bool  pending = false;

            // Splitter rect computed this frame (written by DoLayout, read by Paint / hit testing)
            float hx = 0.0f, hy = 0.0f, hw = 0.0f, hh = 0.0f;
            // This cell's rect computed this frame (leaf; read by drop-target tests)
            float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
            // Rect assigned to this node itself (split nodes). Splitter drag ratio math must use it as the denominator, not the whole DockPanel's width(): with nested splits this node's main-axis length is only a segment assigned by the outer level, and using the whole panel makes the splitter lag behind the pointer.
            float aw = 0.0f, ah = 0.0f;
        };

        // ---- Tree operations (all in the .cpp) ----
        int  newLeaf(DockPane* pane);
        int  newSplit(bool horizontal, int first, int second, float ratio);
        void attachPane(DockPane* pane, DockSide side);
        void compact();                       // Rebuilds the node table by DFS from the root, dropping unreachable/empty nodes
        int  findLeaf(const DockPane* pane) const;
        bool subtreeVisible(int idx) const;
        void layoutNode(int idx, float x, float y, float w, float h);
        float hintNode(int idx, bool alongWidth) const;
        void notifyDockChanged();

        DockPane* paneOf(const Widget* content) const;

        // ---- Splitter dragging ----
        // Which splitter is hit
        int hitSplitter(float px, float py, float* rx = nullptr, float* ry = nullptr,
                        float* rw = nullptr, float* rh = nullptr) const;
        // Updates this splitter's ratio while dragging, relative to the drag start to avoid error accumulation.
        void applySplitterDrag(float px, float py);

        // Re-attaches a subtree: docks `dragged` to a side of `target` (shared by dragging and Dock).
        // Both must already be in the tree and distinct.
        bool restructure(DockPane* dragged, DockPane* target, DockSide side);

        // ---- Pane dragging (forwarded by DockPane) ----
        // Title bar pressed: start a candidate drag (not moving yet)
        void beginPaneDrag(DockPane& pane, float px, float py);
        // Pointer moved: update the drop target
        void updatePaneDrag(float px, float py);
        // Released: settle (no target = cancel)
        void finishPaneDrag();
        // Current drop target (client coordinates): computes side + preview rect
        bool computeDropTarget(float px, float py, int& nodeIdx, DockSide& side) const;
        void dropRectOf(int nodeIdx, DockSide side, float& x, float& y, float& w, float& h) const;
        // Close button clicked (forwarded by DockPane)
        void requestPaneClose(DockPane& pane);

        // ---- Floating (tear-off) ----
        // Returns true if the pointer is outside the host window, allowing the given margin.
        bool outsideHostWindow(float px, float py, float margin) const;
        // Tear-off: moves the content into a new borderless floating window; the pane frame stays until release.
        void tryTearOut(float px, float py);
        // Removes a pane frame from the tree and the ledger; does NOT destroy the widget, the tear-off path needs it.
        void detachPaneFrame(DockPane* pane);
        // Host-side adoption: re-docks content moved back from the float window using the drop semantics.
        bool adoptTornPane(const std::string& title, std::unique_ptr<Widget> content,
                           float px, float py);
        // Drop preview for external drags (float title dragged back into the host).
        // Call previewExternalDrop during the drag, then clearExternalPreview when it ends.
        void previewExternalDrop(float px, float py);
        void clearExternalPreview();
        // Follows the pointer after tear-off (host client coordinates)
        void floatFollowTo(float px, float py);
        // Float side: title drag moves the window and sends a preview to the host.
        void floatTitleDragMove(float px, float py);
        // Float side: title drag finish (pointer inside the host = re-dock, else stay floating)
        void finishFloatDrag();
        // Float edge hit test (resize hot zone; bit0=L 1=R 2=B)
        bool resizeZoneAt(float px, float py, unsigned& mask) const;
        void applyResizeDrag(float px, float py);

    private:
        std::vector<DockPane*> panes_;   // Pane frames (add order; borrowed, widgets owned by the container)
        std::vector<Node>      nodes_;   // Dock tree (root_ is the root index, -1 = empty)
        int  root_ = -1;

        // ---- Layout parameters ----
        float titleBarHeight_ = 26.0f;
        float splitterW_ = 6.0f;
        float minPaneW_ = 56.0f;
        float minPaneH_ = 40.0f;
        float defaultDockSize_ = 200.0f;
        bool  dragEnabled_ = true;

        // ---- Appearance (cards + quiet splitters) ----
        float paneRadius_ = 8.0f;          // Pane corner radius (theme injects again)
        float paneBorderW_ = 0.0f;         // Pane border width (off by default)
        Color4f paneBorderC_{ 0, 0, 0, 0 };// Pane border color
        float handleThickness_ = 0.0f;     // Grip thickness (0 = auto)
        bool  handleAlwaysVisible_ = false;// Whether splitters are drawn at rest

        // Flags marking values explicitly set by the user;
        // theme injection preserves user intent, same rule as markStyled library-wide.
        bool  titleBarSet_ = false;
        bool  splitterWSet_ = false;
        bool  minPaneSet_ = false;
        bool  dockSizeSet_ = false;
        bool  paneRadiusSet_ = false;
        bool  paneBorderSet_ = false;
        bool  handleThicknessSet_ = false;
        bool  handleVisibleSet_ = false;

        // ---- Splitter drag state ----
        bool  splitDragging_ = false;
        int   splitNode_ = -1;
        float splitStartPos_ = 0.0f;
        float splitStartRatio_ = 0.5f;
        int   hoverSplitNode_ = -1;     // Splitter under the pointer (-1 = none; draws the highlight)

        // ---- Pane drag state ----
        bool       dragging_ = false;
        DockPane*  dragPane_ = nullptr;
        float      dragStartX_ = 0.0f, dragStartY_ = 0.0f;
        DockSide   dropSide_ = DockSide::Center;
        int        dropNode_ = -1;
        Widget*    dropTargetContent_ = nullptr;   // Content of the target pane (nullptr if none)

        // ---- Floating (tear-off) state ----
        bool  floatEnabled_ = true;    // Allow tearing out of the host window
        bool  floatRoot_ = false;      // This container is the float window's root (title = move/re-dock, edges = resize)
        Window* floatWin_ = nullptr;   // floatRoot_: the float window (borrowed; lifetime managed by the host's table)
        DockPanel* hostDock_ = nullptr;   // floatRoot_: the host dock this float was torn from (borrowed)
        DockPanel* floatDock_ = nullptr;  // Host side: the root dock inside the float window (borrowed)
        DockPane*  tornPane_ = nullptr;   // Host side: the emptied old pane frame (destroyed on release)

        // Tear-off follow: pointer capture is on the host window, so coordinates are always host client coordinates.
        bool  tornFollow_ = false;
        float followDx_ = 0.0f, followDy_ = 0.0f;   // Grab offset relative to the float window's origin
        float lastHostX_ = 0.0f, lastHostY_ = 0.0f; // Last pointer position (host client coordinates)

        // Float title drag / external preview / resize (each side uses what it needs).
        // Convert pointer positions to SCREEN coordinates before window geometry math;
        // using client coordinates creates a positive feedback loop (violent vibration).
        bool  floatDrag_ = false;
        float dragGrabX_ = 0.0f, dragGrabY_ = 0.0f;  // Press point offset from the float window's client origin
        float floatLastScreenX_ = 0.0f, floatLastScreenY_ = 0.0f; // Last pointer position (screen coordinates)
        bool  extPreviewOn_ = false;                    // Drop preview for external drags (drawn by the host)
        int   extNode_ = -1;
        DockSide extSide_ = DockSide::Center;
        bool  resizing_ = false;
        unsigned resizeMask_ = 0;                       // bit0=L 1=R 2=B
        float rsGrabScreenX_ = 0.0f, rsGrabScreenY_ = 0.0f;  // Resize grab point (screen coordinates)
        float rsWinX_ = 0.0f, rsWinY_ = 0.0f, rsWinW_ = 0.0f, rsWinH_ = 0.0f;

        // ---- Theme injection (the container's own part) ----
        DockPanelStyle style_;          // Last injected section (reused when heights change, avoiding a re-inject from the built-in theme)
        Color4f containerBg_{ 0, 0, 0, 0 };
        Color4f containerBorder_{ 0, 0, 0, 0 };
        float   containerBorderW_ = 0.0f;
        float   containerRadius_ = 0.0f;
        Color4f handleColor_{ 0, 0, 0, 0 };
        Color4f handleActiveColor_{ 0, 0, 0, 0 };
        float   handleRadius_ = 2.0f;

        // ---- Callbacks ----
        SelfAction1<Widget*> onPaneCloseRequest_;
        SelfAction           onDockChanged_;
    };

} // namespace Kit
