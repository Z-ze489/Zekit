/**
 * @file ZeListView.h
 * @brief Kit::ListView -- scrollable single-select text list
 *
 * @details
 * A vertical list of rows: one line of text per row, highlight on mouse hover, select on click (single select),
 * when content exceeds height a scrollbar appears automatically, and wheel / thumb drag / touch all scroll.
 *
 * @par How it reuses existing code (not a single line of scroll logic is new)
 * Inherits `Kit::ScrollView` -- so all of this comes for free:
 *  - Scrolling: wheel, thumb drag, track click paging, touch drag;
 *  - Clipping: out-of-bounds rows are clipped and never painted outside the widget;
 *  - Scrollbar: track and thumb position / hit test / paint;
 *  - Layout: `layoutLinear` + `scrollOffset` -- rows only need to be added as child widgets,
 *    placement, scroll translation and upper-bound clamping are all provided.
 *
 * A row itself is an internal row widget (`TextWidget` derived, defined in `.cpp`, not exposed):
 * it only paints one row (full-row background for hover / selected + text) and handles no mouse events --
 * events bubble up to `ListView` itself, which maps coordinates back to a row index. Thus "which row was clicked"
 * has a single geometry source (the row's actual rect), with no second algorithm silently drifting.
 *
 * @par Usage
 * @code
 * Kit::ListView list;
 * list.SetItems({ "Beijing", "Shanghai", "Guangzhou", "Shenzhen" });
 * list.SetSelectedIndex(1);
 * list.SetOnSelectionChanged([](Kit::Widget& self, int i) {
 *     // self is the entity in the tree; the callback fires only on the user path (mouse / keyboard)
 * });
 * win.AddWidget(list);
 * @endcode
 *
 * @note Selection is persistent data (not a transient state like hover): changing the theme does not reset it.
 * @note "User selection" and programmatic `SetSelectedIndex` are two paths: only the former fires the callback
 *       -- same convention as `ComboBox` / `Checkbox`.
 * @note Keyboard: `Up` / `Down` move the selection and scroll it into view automatically, `Home` / `End` jump to first / last;
 *       the `ListView` constructor already calls `SetFocusable(true)`, so clicking the list once enables the arrow keys.
 *
 * @see ZeScrollView.h  the source of all scrolling / clipping / scrollbar behavior
 * @see ZeComboBox.h    another "rows + selection" implementation (popup version)
 */

#pragma once
#include "ZeScrollView.h"
#include "ZeSelfAction.h"
#include "ZeIcon.h"      // Kit::IconGlyph
#include "ZeTextStyle.h"
#include "ZeTextWidget.h"   // TextOverflow
#include "ZeTheme.h"   // the StyleSlot return type

#include <cstddef>
#include <string>
#include <vector>

namespace Kit {

    /// @brief Single-select text list (scrollable)
    class ListView : public ScrollView {
    public:
        // Theme section patched by Kit::style<ListView>;
        // declared by the widget so a type is never given a section it does not read.
        static ListStyle& StyleSlot(Theme& t) { return t.list; }
        ListView();

        // Data (data is not style -- changing the theme does not reset it)

        /// @brief Replaces all list items (does not fire callbacks)
        /// @note Rebuilds all row widgets;
        /// `selectedIndex` is kept within the valid range of the new list (out of range clears the selection).
        void SetItems(std::vector<std::string> items);

        /// @brief Appends one item and returns its index (does not fire callbacks)
        int AddItem(std::string text);

        /// @brief Clears everything (also clears the selection; does not fire callbacks)
        void Clear();

        /// @brief Number of items
        std::size_t itemCount() const { return items_.size(); }

        /// @brief Returns the text of item index; out of range returns a static empty string, reference is stable.
        const std::string& itemAt(std::size_t index) const;

        // Selection (persistent data)

        /// @brief Sets the selected item programmatically (does not fire callbacks; `-1` = clear selection;
        /// out of range silently clamps to -1)
        void SetSelectedIndex(int index);

        /// @brief Current selected index (-1 = no selection)
        int selectedIndex() const { return selected_; }

        /// @brief Text of the currently selected item (empty string when nothing is selected)
        const std::string& selectedText() const;

        // Row icons (persistent data)

        /// @brief Sets the leading 16px glyph of a row (`IconGlyph::None` clears it; out of range ignored)
        /// @note `SetItems` resets all row icons and icon color overrides.
        void SetItemIcon(std::size_t index, IconGlyph g);
        /// @brief Glyph of a row (out of range returns `IconGlyph::None`)
        IconGlyph itemIcon(std::size_t index) const;
        /// @brief Per-row glyph color override (default: theme `icon.color`)
        void SetItemIconColor(std::size_t index, Color4f c);
        /// @brief Clears a row's glyph color override (back to theme `icon.color`)
        void ClearItemIconColor(std::size_t index);

        // Callbacks (fired only on the user path)

        /// @brief Sets the selection-changed callback (sender + new index)
        /// Fires only on the user path (mouse click / keyboard arrows); programmatic `SetSelectedIndex` does not fire it.
        void SetOnSelectionChanged(SelfAction1<int> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onSel_ = std::move(cb); }        /// @brief Sets the selection-changed callback (sender-only form;
        /// dispatch calls the payload version first, then this one)
        void SetOnSelectionChanged(SelfAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onSelSelf_ = std::move(cb); }
        /// @brief Sets the item activation callback (payload: item index); fired on double-click or Enter
        void SetOnItemActivated(SelfAction1<int> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onAct_ = std::move(cb); }        /// @brief Sender-only activation callback; dispatched after the payload form
        void SetOnItemActivated(SelfAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onActSelf_ = std::move(cb); }
        // -------------------------------------------------------------------
        // Appearance
        // -------------------------------------------------------------------

        /// @brief Single row height (pixels); 0 = follow theme `list.itemHeight`
        void SetItemHeight(float h);
        /// @brief Currently effective row height
        float itemHeight() const { return itemHeight_; }

        /// @brief How row text handles overflow (default `TextOverflow::Clip`, the historical behavior)
        /// @note `TextOverflow::Ellipsis` truncates at UTF-8 boundaries and appends U+2026 within the row's text rect.
        void SetItemOverflow(TextOverflow mode);
        /// @brief Returns the current row text overflow mode
        TextOverflow itemOverflow() const { return itemOverflow_; }

        /// @brief Horizontal padding inside each row's text rect (left / right, default 0)
        /// @note Applied independently of the list's layout padding; useful when a row's background spans
        /// the full viewport but its text must keep clear of the border.
        void SetItemPaddingX(float left, float right);

        /// @brief Full-row background of the hovered row (default theme `list.itemHoverColor`)
        void SetItemHoverColor(const Color4f& c);
        /// @brief Full-row background of the selected row (default theme `list.itemSelectedColor`)
        void SetItemSelectedColor(const Color4f& c);

        /// @brief Row text style -- can be modified directly
        TextStyle& itemTextStyle() { return itemTextStyle_; }
        const TextStyle& itemTextStyle() const { return itemTextStyle_; }

        /// @brief List background color
        void SetBackground(const Color4f& c);
        /// @brief List border (line width <= 0 = no border)
        void SetBorder(float width, const Color4f& c);
        /// @brief List corner radius (pixels)
        void SetRadius(float r);

        // -------------------------------------------------------------------
        // Drag reorder and multi-selection
        // -------------------------------------------------------------------

        /// @brief Enables built-in drag reorder (drag rows, insertion line, drop moves data); default off
        /// @note Enabling also makes the list a drag source with type "item" and a drop target for "item".
        void SetReorderEnabled(bool on);
        /// @brief Whether drag reorder is enabled
        bool isReorderEnabled() const { return reorderEnabled_; }

        /// @brief Sets the reorder callback (payload form: from index, to index)
        /// @note Fired once per successful drop after the list data has already been reordered.
        void SetOnReorder(std::function<void(int, int)> cb) { if (rejectIfMovedFrom(__func__)) return; onReorder_ = std::move(cb); }
        /// @brief Sets the reorder callback (sender form: self, from index, to index)
        void SetOnReorder(SelfAction2<int, int> cb) { if (rejectIfMovedFrom(__func__)) return; selfOnReorder_ = std::move(cb); }

        /// @brief Enables multi-selection (Ctrl/Shift click and multi-item drag); default off
        void SetMultiSelect(bool on);
        /// @brief Whether multi-selection is enabled
        bool isMultiSelect() const { return multiSelect_; }
        /// @brief Programmatically sets the selected index set (sorted/unique; does not fire callbacks)
        void SetSelectedIndices(std::vector<int> indices);
        /// @brief Current selected indices in ascending order (empty when nothing is selected)
        std::vector<int> selectedIndices() const;

        // Built-in reorder drop handling
        bool OnDragEnter(DragContext& ctx) override;
        bool OnDragOver(DragContext& ctx) override;
        void OnDragLeave(DragContext& ctx) override;
        bool OnDrop(DragContext& ctx) override;
        bool allowDragStartAt(float x, float y) const override;
        const Widget* dragPreviewWidgetFor(const DragContext& ctx) const override;
        void OnDragEnd(bool dropped) override;
        DragPayload buildDragPayload(DragContext& ctx) override;

        // @brief `Up` / `Down` / `Home` / `End` move the selection and scroll it into view; other keys return false
        bool OnKeyPress(KeyEvent& e) override;

        /// @brief Left button press: scrollbar first (thumb drag / paging), then row hit test if not on the bar
        bool OnMousePress(MouseEvent& e) override;

        /// @brief Left button release: commits the selection only if released on the row pressed;
        /// dragging to another row cancels.
        bool OnMouseRelease(MouseEvent& e) override;

        // @brief Paints the list skeleton first (background + border), then lets the base class paint the scrollbar
        void Paint(FrameCollector& fc) const override;
        bool fadesWhenDisabled() const override { return true; }

        /// @brief Re-injects skeleton / row height / row backgrounds / text style from the theme `list` section
        void ApplyTheme(const Theme& t) override;

    private:
        /// @brief Rebuilds all row widgets from items_
        void rebuildRows();
        /// @brief Computes the insertion gap (0..itemCount) for client Y
        int  insertionGapAt(float py) const;
        /// @brief Computes the result order for moving `indices` to `gap`; returns false when unchanged
        bool computeReorder(const std::vector<int>& indices, int gap,
            std::vector<int>& newOrder, int& toIndex) const;
        /// @brief Applies newOrder to items_/icons/selection and rebuilds rows
        void applyOrder(const std::vector<int>& newOrder, const std::vector<int>& movedIndices);
        /// @brief Whether index is in the current selection
        bool isIndexSelected(int index) const;
        /// @brief Shared Enter/Over handler: validates payload, computes drop gap + indicator
        bool updateReorderDrop(DragContext& ctx);
        /// @brief Fires reorder callbacks (payload form first, sender form after)
        void notifyReorder(int from, int to);
        /// @brief Syncs the current selection state to the row widgets
        void syncRowSelection();
        /// @brief Returns the row index a point falls on (-1 = no row); resolved via the row's actual rect
        int  indexAtPoint(float px, float py) const;
        /// @brief Makes row index fully visible in the viewport (adjusts the scroll offset if needed)
        void ensureVisible(int index);
        /// @brief Selection exit for the user path (shared by mouse / keyboard): set value + notify
        void selectByUser(int index);
        /// @brief Fires the registered selection callbacks (payload version first, then sender version)
        void notifySelection(int index);
        /// @brief Fires the registered activation callbacks (payload version first, then sender version)
        void notifyActivated(int index);
        /// @brief Pushes the stored icon / effective icon color onto row widget `index`
        void applyRowIcon(std::size_t index);

        // ---- Data ----
        std::vector<std::string> items_;   /// < item text
        std::vector<Widget*>     rows_;    /// < row widgets (borrowed; heap object addresses are stable)
        std::vector<IconGlyph>   itemIcons_;        /// < per-item leading glyph (parallel to items_)
        std::vector<Color4f>     itemIconColors_;   /// < per-item glyph color overrides
        std::vector<bool>        itemIconColorSet_; /// < whether the override is active

        // ---- Selection state ----
        int selected_ = -1;
        int pressedRow_ = -1;   /// < which row the press landed on (selection is committed on release)
        long long lastClickMs_ = 0;   /// < last committed click timestamp (double-click detection)
        int  lastClickRow_ = -1;      /// < last committed click row (-1 = none)
        float lastClickX_ = 0.0f;
        float lastClickY_ = 0.0f;
        Color4f focusColor_{ 0.0f, 0.0f, 0.0f, 0.0f };   /// < focus ring color (theme primary)

        // ---- Appearance ----
        float   itemHeight_ = 28.0f;
        TextOverflow itemOverflow_ = TextOverflow::Clip;
        float   itemPadLeft_ = 0.0f;
        float   itemPadRight_ = 0.0f;
        Color4f itemHoverColor_{ 0, 0, 0, 0 };
        Color4f itemSelectedColor_{ 0, 0, 0, 0 };
        TextStyle itemTextStyle_;
        Color4f background_{ 0, 0, 0, 0 };
        Color4f borderColor_{ 0, 0, 0, 0 };
        float   borderWidth_ = 0.0f;
        float   radius_ = 0.0f;
        Color4f iconColor_{ 0.0f, 0.0f, 0.0f, 1.0f };   /// < default row glyph color (theme icon.color)
        float   iconStroke_ = 1.6f;                     /// < row glyph stroke (theme icon.stroke)

        // ---- Reorder / drag state ----
        bool reorderEnabled_ = false;
        bool multiSelect_ = false;
        std::vector<int> selectedList_;   /// < Sorted unique selected indices (mirrors selected_ in single-select mode)
        int  dropGap_ = -1;               /// < Cached insertion gap while hovering
        bool dropValid_ = false;

        // ---- Callbacks ----
        SelfAction1<int> onSel_;
        SelfAction       onSelSelf_;
        SelfAction1<int> onAct_;
        SelfAction       onActSelf_;
        std::function<void(int, int)> onReorder_;
        SelfAction2<int, int>         selfOnReorder_;
    };

} // namespace Kit
