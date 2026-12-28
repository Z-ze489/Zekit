/// @file ZeTreeView.h
/// @brief Kit::TreeView -- expandable / collapsible hierarchical list (single selection + vertical scrolling)
/// Rows are flattened with indentation;
/// each node's row widget is permanent and collapsing only toggles SetVisible on the subtree.

#pragma once
#include "ZeScrollView.h"
#include "ZeSelfAction.h"
#include "ZeCheckbox.h"   // Kit::CheckState (Unchecked / Checked / Partial)
#include "ZeIcon.h"       // Kit::IconGlyph
#include "ZeTextStyle.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <cstddef>
#include <string>
#include <vector>

namespace Kit {

    class InputBox;   /// < Inline rename editor (created lazily during rename)

    /// @brief Expandable / collapsible hierarchical list
    class TreeView : public ScrollView {
    public:
        // Theme section patched by Kit::style<TreeView>;
        // declared by the widget since a type must never be given a section it does not read.
        static TreeStyle& StyleSlot(Theme& t) { return t.tree; }
        TreeView();

        // Nodes: node id is an internal index, valid forever once created.

        /// @brief Appends a root node and returns the node id
        int AddRoot(std::string text);
        /// @brief Appends a child node under `parentId` and returns the node id
        /// @note If `parentId` is out of range it is treated as a root node (silently, no throw).
        /// @note Not named `AddChild` because that name is taken by `LayoutBase::AddChild` and would shadow it.
        int AddNode(int parentId, std::string text);

        /// @brief Clears the whole tree (also clears selection; does not trigger callbacks)
        void Clear();

        /// @brief Total number of nodes
        std::size_t nodeCount() const { return nodes_.size(); }
        /// @brief Returns the text of a node (out of range returns a static empty string)
        const std::string& nodeText(int id) const;
        /// @brief Sets the text of a node (out of range is silently ignored)
        void SetNodeText(int id, std::string text);

        /// @brief Sets the leading 16px glyph of a node (IconGlyph::None clears it)
        void SetNodeIcon(int id, IconGlyph g);
        /// @brief Glyph of a node (out of range returns IconGlyph::None)
        IconGlyph nodeIcon(int id) const;
        /// @brief Per-node glyph color override (default: theme icon.color)
        void SetNodeIconColor(int id, Color4f c);
        /// @brief Clears a node's glyph color override (back to theme icon.color)
        void ClearNodeIconColor(int id);

        /// @brief Parent node id of a node (root node / out of range returns -1)
        int parentOf(int id) const;
        /// @brief Number of direct children of a node (out of range returns 0)
        int childCount(int id) const;
        /// @brief Depth of a node (root = 0; out of range returns -1)
        int depthOf(int id) const;

        // Expand / collapse
        // Programmatic expand / collapse does not trigger callbacks.

        /// @brief Programmatic expand / collapse (does not trigger callbacks)
        void SetExpanded(int id, bool on);
        /// @brief Whether expanded (out of range returns false)
        bool isExpanded(int id) const;

        /// @brief Expand all / collapse all (does not trigger callbacks)
        void ExpandAll();
        void CollapseAll();

        // -------------------------------------------------------------------
        // Selection
        // -------------------------------------------------------------------

        /// @brief Programmatically sets the selected node (does not trigger callbacks; `-1` = clear;
        /// out of range treated as -1)
        /// @note If the target node is currently invisible (an ancestor is collapsed), its ancestors are expanded automatically.
        void SetSelectedNode(int id);
        /// @brief Current selected node id (-1 = none)
        int selectedNode() const { return selected_; }
        /// @brief Text of the current selected node (empty string when nothing is selected)
        const std::string& selectedText() const;

        // Callbacks (triggered only on the user path)

        /// @brief Sets the node selection callback (with sender + node id)
        void SetOnNodeSelected(SelfAction1<int> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onSel_ = std::move(cb); }        /// @brief Sender-only form; dispatch calls the payload version first, then this one.
        void SetOnNodeSelected(SelfAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onSelSelf_ = std::move(cb); }
        /// @brief Sets the expand / collapse callback (with sender + node id);
        /// triggered only when the user clicks the indicator.
        void SetOnNodeToggled(SelfAction1<int> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onTog_ = std::move(cb); }        /// @brief Sender-only form
        void SetOnNodeToggled(SelfAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onTogSelf_ = std::move(cb); }
        /// @brief Sets the node activation callback (payload: node id); fired on double-click or Enter
        void SetOnNodeActivated(SelfAction1<int> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onAct_ = std::move(cb); }        /// @brief Sender-only activation callback; dispatched after the payload form
        void SetOnNodeActivated(SelfAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onActSelf_ = std::move(cb); }
        // -------------------------------------------------------------------
        // Checkboxes (tri-state, parent/child cascade)
        // -------------------------------------------------------------------

        /// @brief Enables / disables per-row checkboxes (default off).
        /// When off the row appearance and layout are byte-for-byte identical to the plain tree.
        void SetCheckable(bool on);
        bool isCheckable() const { return checkable_; }

        /// @brief Programmatically sets a node's checked state (does not trigger callbacks).
        /// @param cascade When true, the whole subtree under `id` is set to `checked`.
        /// @note Ancestors are always recomputed afterwards: all children checked => Checked,
        /// no children checked => Unchecked, otherwise Partial.
        void SetNodeChecked(int id, bool checked, bool cascade = true);
        /// @brief Whether the node is fully checked (Partial / Unchecked return false)
        bool isNodeChecked(int id) const;
        /// @brief Tri-state check state of a node (Unchecked / Checked / Partial)
        CheckState nodeCheckState(int id) const;

        /// @brief Checkbox toggle callback (payload: node id + new CheckState as int), user path only
        void SetOnNodeChecked(SelfAction2<int, int> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onChk_ = std::move(cb); }        /// @brief Sender-only checkbox callback; dispatched after the payload form
        void SetOnNodeChecked(SelfAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onChkSelf_ = std::move(cb); }
        // -------------------------------------------------------------------
        // Inline rename
        // -------------------------------------------------------------------

        /// @brief Enables / disables inline rename (double-click row or F2; default off).
        /// Ignored while the tree is read-only.
        void SetRenamable(bool on);
        bool isRenamable() const { return renamable_; }
        /// @brief Starts inline editing on `id` (requires renamable and not read-only)
        void BeginRename(int id);
        /// @brief Whether an inline rename editor is currently open
        bool isRenaming() const { return renaming_; }
        /// @brief Node being renamed (-1 when not renaming)
        int renamingNode() const { return renaming_ ? renameNode_ : -1; }

        /// @brief Rename committed callback (node id + final text; empty input falls back to the old name)
        void SetOnNodeRenamed(SelfAction2<int, std::string> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onRenamed_ = std::move(cb); }
        /// @brief Read-only mode: disables inline rename (SetRenamable is ignored / cleared)
        void SetReadOnly(bool ro);
        bool isReadOnly() const { return readOnly_; }

        // -------------------------------------------------------------------
        // Drag reorder (including reparenting)
        // -------------------------------------------------------------------

        /// @brief Enables built-in drag reorder (drag nodes, insertion line / highlight, drop moves the node); default off
        /// @note Enabling makes the tree a drag source with payload type "item" and a drop target for "item".
        ///       Dropping on the middle of a row makes the node a child of that row; dropping on the upper /
        ///       lower quarter inserts it before / after the row as a sibling.
        void SetReorderEnabled(bool on);
        /// @brief Whether drag reorder is enabled
        bool isReorderEnabled() const { return reorderEnabled_; }

        /// @brief Sets the reorder callback (payload form: moved node id, new parent id (-1 = root))
        /// @note Fired once per successful drop after the tree data has already been updated.
        void SetOnReorder(std::function<void(int, int)> cb) { if (rejectIfMovedFrom(__func__)) return; onReorder_ = std::move(cb); }
        /// @brief Sets the reorder callback (sender form: self, moved node id, new parent id)
        void SetOnReorder(SelfAction2<int, int> cb) { if (rejectIfMovedFrom(__func__)) return; selfOnReorder_ = std::move(cb); }

        /// @brief Position of a node among its siblings (roots included); -1 if out of range
        int siblingIndex(int id) const;
        /// @brief Ordered direct children of a node (parentId = -1 returns roots in display order)
        std::vector<int> childNodes(int parentId) const;

        // Built-in reorder drop handling
        bool OnDragEnter(DragContext& ctx) override;
        bool OnDragOver(DragContext& ctx) override;
        void OnDragLeave(DragContext& ctx) override;
        bool OnDrop(DragContext& ctx) override;
        bool allowDragStartAt(float x, float y) const override;
        const Widget* dragPreviewWidgetFor(const DragContext& ctx) const override;
        void OnDragEnd(bool dropped) override;
        DragPayload buildDragPayload(DragContext& ctx) override;

        // Appearance

        /// @brief Row height (pixels, must be > 0)
        void SetRowHeight(float h);
        float rowHeight() const { return rowHeight_; }

        /// @brief Indentation per level (pixels); a child is shifted right by this much relative to its parent
        void SetIndentWidth(float w);
        float indentWidth() const { return indentW_; }

        /// @brief Width of the leading expand indicator area (pixels)
        void SetIndicatorWidth(float w);
        float indicatorWidth() const { return indicatorW_; }

        void SetRowHoverColor(const Color4f& c);
        void SetRowSelectedColor(const Color4f& c);
        /// @brief Color of the `+` / `-` indicator
        void SetIndicatorColor(const Color4f& c);

        /// @brief Row text style; call `ApplyTheme` again after modifying it to sync existing rows.
        TextStyle& itemTextStyle() { return itemTextStyle_; }
        const TextStyle& itemTextStyle() const { return itemTextStyle_; }

        void SetBackground(const Color4f& c);
        /// @brief Outer frame (line width <= 0 = no border)
        void SetBorder(float width, const Color4f& c);
        void SetRadius(float r);

        // -------------------------------------------------------------------
        // Keyboard / mouse
        // -------------------------------------------------------------------
        // @brief `Up` / `Down` move selection, `Right` expands, `Left` collapses, `Home` / `End` jump to first / last,
        //        `Space` toggles the selected row's checkbox (when checkable), `F2` starts rename (when renamable)
        bool OnKeyPress(KeyEvent& e) override;

        /// @brief Left button press: scrollbar first;
        /// otherwise on the indicator area = expand / collapse, on a row = prepare selection
        bool OnMousePress(MouseEvent& e) override;

        /// @brief Left button release: selection is committed only if released on the row that was pressed
        bool OnMouseRelease(MouseEvent& e) override;

        // @brief Paints the outer frame (background + border), then lets the base class paint the scrollbars
        void Paint(FrameCollector& fc) const override;
        bool fadesWhenDisabled() const override { return true; }

        /// @brief Ensures pending node additions have row widgets before scrolling layout
        void DoLayout() override;

        /// @brief Re-injects row height / indentation / colors / text style from the theme `tree` section
        void ApplyTheme(const Theme& t) override;

    private:
        /// @brief A node
        struct Node {
            std::string text;
            int  parent = -1;        /// < Parent node id (-1 = root)
            int  depth = 0;          /// < Depth (root = 0)
            bool expanded = true;    /// < Whether its own subtree is expanded
            bool hasChildren = false;/// < Whether it has children (determines whether the indicator is painted)
            bool checked = false;    /// < Own checkbox flag (leaves); parents are derived from children
            IconGlyph icon = IconGlyph::None;  /// < Leading glyph
            bool iconColorSet = false;          /// < Per-node icon color override active
            Color4f iconColor{};                /// < Per-node icon color override
            std::vector<int> children;          /// < Direct child node ids in display order
        };

        /// @brief Builds all row widgets from nodes_ in tree order (clears and rebuilds)
        void rebuildRows();
        /// @brief Rebuilds pending row widgets after AddNode batches; no-op when rows are current
        void ensureRows() const;
        /// @brief Computes the tri-state check state of every node in one pass over the tree
        void computeCheckStates(std::vector<CheckState>& out) const;
        /// @brief Recomputes depth for every node from the parent/children links
        void refreshDepths();
        /// @brief Removes node id from its old parent's child list (or roots_)
        void detachFromParent(int id);
        /// @brief Whether `ancestor` is an ancestor of `id` (or equals it)
        bool isAncestorOrSelf(int ancestor, int id) const;
        /// @brief Shared Enter/Over handler: validates payload, computes drop target + indicator
        bool updateReorderDrop(DragContext& ctx);
        /// @brief Fires reorder callbacks (payload form first, sender form after)
        void notifyReorder(int nodeId, int newParent);
        /// @brief Clears built-in drop hover state and indicator
        void clearDropState();
        /// @brief Whether the node is visible right now (all ancestors expanded)
        bool nodeVisible(int id) const;
        /// @brief Recomputes visibility of every row widget + refreshes visible_ (call after expansion state changes)
        void refreshVisibility();
        /// @brief Pushes node info (indentation / indicator state / selection) to a row widget
        void syncRow(int id);
        /// @brief Same as syncRow but with a precomputed check state (bulk loops)
        void syncRow(int id, CheckState checkState);
        /// @brief Which row widget a point falls on (returns the node id, -1 = not on any row)
        int  nodeAtPoint(float px, float py) const;
        /// @brief Whether a point falls on the expand indicator area of a node
        bool hitIndicator(float px, float py, int id) const;
        /// @brief User clicks the indicator -> toggles expansion state + sends notification
        void toggleByUser(int id);
        /// @brief Scrolls a row fully into the viewport
        void ensureVisible(int id);
        /// @brief Selection exit for the user path: sets the value + notifies
        void selectByUser(int id);
        /// @brief Finds an adjacent node in the visible node sequence (dir = +/-1)
        int  nextVisible(int id, int dir) const;
        /// @brief Requests a repaint
        void requestRedraw();

        // ---- Checkbox helpers ----
        void setSubtreeChecked(int id, bool checked);
        /// @brief Whether a point falls on the 16x16 checkbox hot zone of a node
        bool hitCheckbox(float px, float py, int id) const;
        /// @brief User toggles a node's checkbox (cascade + callback)
        void toggleCheckByUser(int id);
        /// @brief Notifies checkbox callbacks (payload first, then sender-only)
        void notifyChecked(int id, int state);

        // ---- Icon helpers ----
        /// @brief Notifies activation callbacks (payload first, then sender-only)
        void notifyActivated(int id);

        // ---- Rename helpers ----
        void destroyEditor();
        void positionEditor();
        void commitRename(const std::string& text);
        void cancelRename();
        void onEditorBlur();

        // ---- Data ----
        std::vector<Node>    nodes_;
        std::vector<int>     roots_;     /// < Root node ids in display order
        std::vector<int>     visible_;   /// < Visible node ids (in display order)
        std::vector<Widget*> rows_;      /// < Row widgets (one-to-one with nodes_)
        bool                 rowsDirty_ = false;  /// < AddNode appended nodes whose row widgets are not built yet

        // ---- Drag reorder state ----
        bool reorderEnabled_ = false;
        int  dropTargetNode_ = -1;       /// < Row node under the pointer while dragging
        int  dropMode_ = 0;              /// < 1 = before, 2 = into (child), 3 = after
        int  dropNewParent_ = -1;        /// < Validated resulting parent id
        int  dropNewIndex_ = -1;         /// < Validated resulting sibling index
        bool dropValid_ = false;

        // ---- Selection state ----
        int selected_ = -1;
        int pressedRow_ = -1;

        // ---- Checkbox state ----
        bool checkable_ = false;

        // ---- Rename state ----
        bool renamable_ = false;
        bool readOnly_ = false;
        bool renaming_ = false;
        int  renameNode_ = -1;
        std::string renameOriginal_;
        InputBox* editor_ = nullptr;
        int  editorRow_ = -1;
        long long lastClickMs_ = 0;
        int  lastClickNode_ = -1;
        float lastClickX_ = 0.0f;
        float lastClickY_ = 0.0f;

        // ---- Appearance ----
        float   rowHeight_ = 28.0f;
        float   indentW_ = 18.0f;
        float   indicatorW_ = 20.0f;
        Color4f rowHoverColor_{ 0, 0, 0, 0 };
        Color4f rowSelectedColor_{ 0, 0, 0, 0 };
        Color4f indicatorColor_{ 0, 0, 0, 0 };
        TextStyle itemTextStyle_;
        Color4f background_{ 0, 0, 0, 0 };
        Color4f borderColor_{ 0, 0, 0, 0 };
        float   borderWidth_ = 0.0f;
        float   radius_ = 0.0f;
        Color4f focusColor_{ 0, 0, 0, 0 };   /// < focus ring color (theme primary)
        Color4f checkMarkColor_{ 1, 1, 1, 1 }; /// < check/bar glyph color on the accent fill
        Color4f iconColor_{ 0, 0, 0, 1 };      /// < default node glyph color (theme icon.color)
        float   iconStroke_ = 1.6f;            /// < node glyph stroke (theme icon.stroke)

        // ---- Callbacks ----
        SelfAction1<int> onSel_;
        SelfAction       onSelSelf_;
        SelfAction1<int> onTog_;
        SelfAction       onTogSelf_;
        SelfAction2<int, int>         onChk_;
        SelfAction                    onChkSelf_;
        SelfAction2<int, std::string> onRenamed_;
        SelfAction1<int> onAct_;
        SelfAction       onActSelf_;
        std::function<void(int, int)> onReorder_;
        SelfAction2<int, int>         selfOnReorder_;
    };

} // namespace Kit
