/// @file ZeTableView.h
/// @brief Kit::TableView - read-only data table with a fixed header, whole-row selection and vertical scrolling.
/// Header is painted in the Panel's top padding so it never scrolls or gets covered;
/// body_ (ScrollView) holds the rows.

#pragma once
#include "ZePanel.h"
#include "ZeScrollView.h"
#include "ZeSelfAction.h"
#include "ZeTextStyle.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Kit {

    /// @brief One column of the table
    struct TableColumn {
        std::string title;        /// < Column header text
        float       width = 0.0f; /// < Column width (pixels); 0 = auto (computed from the widest content in that column)
    };

    /// @brief Read-only data table with a header.
    class TableView : public Panel {
    public:
        // Theme section patched by Kit::style<TableView>; declared here so a type is never given a section it does not read.
        static TableStyle& StyleSlot(Theme& t) { return t.table; }
        TableView();

        // Data (data is not style - changing theme does not reset it)

        /// @brief Replaces the column definitions entirely (does not trigger callbacks)
        /// @note When the column count changes, row data is not padded/truncated automatically;
        /// SetRows uses the current column count, padding short rows with empty strings.
        void SetColumns(std::vector<TableColumn> cols);

        /// @brief Replaces all rows entirely (does not trigger callbacks); clears selection if selectedRow is out of range
        void SetRows(std::vector<std::vector<std::string>> rows);

        /// @brief Clears everything (also clears selection)
        void Clear();

        /// @brief Row count / column count
        std::size_t rowCount() const { return cells_.size(); }
        std::size_t columnCount() const { return cols_.size(); }

        /// @brief Returns the data of row index (returns a static empty row if out of range)
        const std::vector<std::string>& rowAt(std::size_t index) const;

        /// @brief Sets the attached data of all rows (one-to-one with the rows of SetRows)
        /// @param data One payload per row; shorter than the row count means no payload for the rest
        /// @note SetRows / Clear clear the payloads, so attach payloads after setting the rows.
        void SetRowUserData(std::vector<std::string> data);

        /// @brief Returns the attached data of a displayed row (out of range / never set -> empty string)
        /// @note row indexes the current display order, so payloads follow their rows after sorting.
        const std::string& rowUserData(int row) const;

        // Sorting

        /// @brief Enables / disables header-click sorting (default true)
        void SetSortingEnabled(bool enabled) {
            if (rejectIfMovedFrom(__func__)) return;
                sortingEnabled_ = enabled; requestRedraw(); }        bool isSortingEnabled() const { return sortingEnabled_; }

        /// @brief Whether clicking column header col cycles its sort state (default true)
        void SetColumnSortable(int col, bool sortable);
        bool isColumnSortable(int col) const;

        /// @brief Sets a custom less comparator for column col (called as less(a, b) for ascending;
        /// descending uses less(b, a)). Setting it overrides the default parser for that column.
        void SetColumnComparator(int col, std::function<bool(const std::string&, const std::string&)> less);
        /// @brief Removes the custom comparator of column col (restores the default comparator)
        void ClearColumnComparator(int col);

        /// @brief Sort-changed callback: (column index, ascending); clearing the sort fires (-1, false) once.
        void SetOnSortChanged(SelfAction2<int, bool> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onSort_ = std::move(cb); }
        // Selection

        /// @brief Programmatically sets the selected row (does not trigger callbacks; -1 = clear; out of range treated as -1)
        void SetSelectedRow(int index);
        /// @brief Current selected row (-1 = none)
        int selectedRow() const { return selected_; }
        /// @brief Data of the current selected row (empty row when nothing is selected)
        const std::vector<std::string>& selectedRowData() const;

        // Callbacks (triggered only on the user path)

        /// @brief Sets the row-selected callback (with sender + new row index)
        /// @note Triggered only on the user path (mouse click / arrow keys); not fired if the value is unchanged.
        void SetOnRowSelected(SelfAction1<int> cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onRow_ = std::move(cb); }        /// @brief Sets the row-selected callback (sender-only form); the payload version is called first, then this one.
        void SetOnRowSelected(SelfAction cb) {
            if (rejectIfMovedFrom(__func__)) return;
                onRowSelf_ = std::move(cb); }
        // Appearance

        /// @brief Row height (pixels, must be > 0)
        /// @note With cell wrapping on (SetCellWrap(true), default), this is the minimum row height;
        /// taller wrapped content wins. With wrapping off, it is the fixed row height.
        void SetRowHeight(float h);
        float rowHeight() const { return rowHeight_; }

        /// @brief Whether cells wrap automatically (default true)
        /// When enabled, column widths shrink proportionally to fit, cells wrap at column width, and row height = max(SetRowHeight, wrapped height).
        /// Row heights are only accurate on the first painted frame (MeasureText returns 0 during configuration), causing one relayout and a possible one-time jump.
        void SetCellWrap(bool on);
        bool cellWrap() const { return wrap_; }

        /// @brief Header height (pixels); also resets the container's top padding
        void SetHeaderHeight(float h);
        float headerHeight() const { return headerHeight_; }

        /// @brief Left/right padding of text inside a cell (included in auto column width)
        void SetCellPaddingX(float px);

        void SetRowHoverColor(const Color4f& c);
        void SetRowSelectedColor(const Color4f& c);
        /// @brief Odd-row zebra stripe background (alpha 0 = no stripes; default from theme table.rowStripeColor)
        void SetRowStripeColor(const Color4f& c);
        /// @brief Color of the vertical cell lines (alpha = 0 means not painted)
        void SetGridColor(const Color4f& c);
        void SetHeaderBackground(const Color4f& c);
        void SetBackground(const Color4f& c);
        /// @brief Current effective width of column index (resolved layout width; out of range returns 0)
        float columnWidth(std::size_t index) const;
        /// @brief Table outer border (line width <= 0 = none)
        void SetBorder(float width, const Color4f& c);

        /// @brief Column header text style - can be modified directly
        TextStyle& headerTextStyle() { return headerTextStyle_; }
        const TextStyle& headerTextStyle() const { return headerTextStyle_; }
        /// @brief Cell text style, modifiable directly; call SetRows or ApplyTheme again to sync existing rows.
        TextStyle& cellTextStyle() { return cellTextStyle_; }
        const TextStyle& cellTextStyle() const { return cellTextStyle_; }

        // Keyboard / mouse
        // @brief Up / Down / Home / End move the selection (auto-scrolls into view)
        bool OnKeyPress(KeyEvent& e) override;

        /// @brief Left button press: header boundary starts a column resize, sortable header cells toggle sorting
        /// (Asc -> Desc -> None), rows start selection; blank area / disabled header is not consumed
        bool OnMousePress(MouseEvent& e) override;

        /// @brief Left button release: commits selection only when landing on the pressed row (or completes a header sort click)
        bool OnMouseRelease(MouseEvent& e) override;

        /// @brief Dragging a header column boundary resizes the two adjacent columns
        bool OnMouseMove(MouseEvent& e) override;

        /// @brief Gains focus: paints the highlight of the current selection
        void OnFocusIn() override;
        /// @brief Loses focus: removes the selection highlight.
        /// Call after syncRowSelection so the cleared highlight matches the synced selection.
        void OnFocusOut() override;

        // @brief Paints the base class background first, then the header (background + column titles + vertical lines)
        void Paint(FrameCollector& fc) const override;
        bool fadesWhenDisabled() const override { return true; }

        /// @brief Re-injects column widths / row height / colors / text styles from the theme's table section
        void ApplyTheme(const Theme& t) override;

        /// @brief Called by row widgets (library internal): sets row index as selected and notifies
        /// @param index row index to select; must be valid for the current row count
        void activateRow(int index);

    private:
        /// @brief Rebuilds all row widgets
        void rebuildRows();
        /// @brief Recomputes the display permutation order_ from the current sort state
        void applySortOrder();
        /// @brief Re-sorts while keeping the selected row on the same data (optional scroll reset)
        void reapplySortPreservingSelection(bool resetScroll);
        /// @brief Canonical (SetRows) index for a displayed row index
        std::size_t canonicalIndex(std::size_t displayIndex) const;
        /// @brief Computes the left edge of each column (colX_): user-specified widths used directly, 0 computed from widest content
        void resolveColumnWidths();
        /// @brief Syncs the current selection state to each row widget
        void syncRowSelection();
        /// @brief Pushes the column layout down to each row widget (used when column widths/positions change, without rebuilding rows)
        void pushColumnLayout();
        /// @brief Which row a point falls on (-1 = not on any row); looked up via the actual row rectangles
        int  rowAtPoint(float px, float py) const;
        /// @brief Scrolls row index fully into the viewport
        void ensureVisible(int index);
        /// @brief Selection exit on the user path: sets the value + notifies
        void selectByUser(int index);
        /// @brief Fires the registered selection callback (payload version first, then sender version)
        void notifyRowSelected(int index);
        /// @brief Requests a repaint (silently skipped when there is no window)
        void requestRedraw();

        // ---- Data ----
        std::vector<TableColumn>             cols_;
        std::vector<std::vector<std::string>> cells_;
        /// Row attached data (hidden payload, see SetRowUserData) - parallel to cells_, maintained independently
        std::vector<std::string>             rowUserData_;
        std::vector<float>                   colX_;   /// < Left edge of each column (relative to the left of the content area)
        std::vector<Widget*>                 rows_;   /// < Row widgets (borrowed; heap object addresses are stable)

        /// @brief Column widths not yet computed accurately (must wait for the font renderer to be ready)
        /// Deferred to first Paint: before exec() Window::MeasureText returns 0, which would degrade all auto widths to the minimum.
        /// mutable because Paint is const, yet it needs to clear this flag.
        mutable bool colWidthsDirty_ = true;

        /// @brief Widget width at the last column width computation
        /// @note In wrap mode column widths are distributed proportionally by widget width, so any width change requires recomputation.
        /// Checking only colWidthsDirty_ would leave the table stuck at the old width.
        mutable float colResolveWidth_ = -1.0f;

        /// @brief Data area (scroll container hosting the row widgets)
        /// @note Borrowed pointer; address is stable after AddChild (heap object).
        ScrollView* body_ = nullptr;

        // ---- Selection state ----
        int selected_ = -1;
        int pressedRow_ = -1;

        // ---- Header column resize (drag) ----
        int                  resizeBoundary_ = -1;  /// < Right column index of the dragged boundary (-1 = none)
        float                resizeStartX_ = 0.0f;  /// < Client x where the drag started
        std::vector<float>   resizeStartWidths_;    /// < Column widths captured at drag start

        // ---- Appearance ----
        bool    wrap_ = true;         /// < Whether cells wrap automatically (see SetCellWrap)
        float   rowHeight_ = 28.0f;
        float   headerHeight_ = 32.0f;
        float   cellPadX_ = 8.0f;
        Color4f rowHoverColor_{ 0, 0, 0, 0 };
        Color4f rowSelectedColor_{ 0, 0, 0, 0 };
        Color4f rowStripeColor_{ 0, 0, 0, 0 };
        Color4f gridColor_{ 0, 0, 0, 0 };
        Color4f headerBackground_{ 0, 0, 0, 0 };
        Color4f background_{ 0, 0, 0, 0 };
        Color4f borderColor_{ 0, 0, 0, 0 };
        float   borderWidth_ = 0.0f;
        Color4f focusColor_{ 0, 0, 0, 0 };   /// < focus ring color (theme primary)

        TextStyle headerTextStyle_;
        TextStyle cellTextStyle_;

        // ---- Sorting state ----
        bool        sortingEnabled_ = true;
        int         sortCol_ = -1;        /// < Active sort column (-1 = unsorted/original order)
        bool        sortAsc_ = false;     /// < Direction of the active sort
        std::vector<std::size_t> order_;  /// < Display index -> canonical (SetRows) row index
        std::map<int, bool>      columnSortable_;
        std::map<int, std::function<bool(const std::string&, const std::string&)>> comparators_;
        bool        headerSortPressed_ = false;

        // ---- Callbacks ----
        SelfAction1<int> onRow_;
        SelfAction       onRowSelf_;
        SelfAction2<int, bool> onSort_;
    };

} // namespace Kit
