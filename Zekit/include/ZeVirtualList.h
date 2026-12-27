/// @file ZeVirtualList.h
/// @brief Kit::VirtualList -- fixed-height row list that only instantiates the rows on screen.
///
/// @details
/// A list of 10^7 rows uses the same number of widgets, memory and per-frame work as a list of
/// 10^7 data records: the data lives behind `IVirtualDataSource`, and only a small pool of row
/// widgets (`ceil(viewportH / stride) + 2 * overscan`) is created. Scrolling across a row boundary
/// rebinds the few slots that changed; scrolling inside a row is a paint-time translation and binds
/// nothing (the ScrollView translation path).
///
/// @par Model
///  - Rows are NOT children of the list. Pool slots are children; each slot is bound to one row at
///    a time. `BindRow(row, host)` must be idempotent and must only change properties of existing
///    child widgets (never add/remove children; build the row structure in the row factory once).
///  - `RowAt` / `RowTop` are O(1) divisions; `RowCount()` is never iterated by the list.
///  - Row indices are the only public identity. Do not retain pointers to row widgets: the widget
///    you saw is reused for another row after scrolling.
///  - Content coordinates are kept exact with double precision and a chunked origin, so 10^7 rows
///    at 26 px do not lose pixel precision in float widget coordinates.
///
/// @par Usage
/// @code
/// struct LogSource : Kit::IVirtualDataSource {
///     std::vector<std::string> lines;
///     std::size_t RowCount() const override { return lines.size(); }
///     float RowHeight(std::size_t) const override { return 24.0f; }
///     void BindRow(std::size_t row, Kit::Widget& host) override {
///         static_cast<Kit::Label&>(host).SetText(lines[row]);
///     }
/// };
///
/// Kit::VirtualList list;
/// list.SetDataSource(std::make_shared<LogSource>(...));
/// list.SetRowHeight(24.0f);
/// list.SetRowFactory([](Kit::VirtualList& list, std::size_t) -> Kit::Widget& {
///     return list.AddChild(Kit::Label());
/// });
/// win.AddWidget(list);
/// @endcode
///
/// @note Fixed heights use O(1) division; variable heights (RowHeightIsFixed() == false) use a
///       block prefix sum (256 rows per block) for O(log blocks) geometry.

#pragma once
#include "ZeScrollView.h"
#include "ZeSelfAction.h"
#include "ZeTheme.h"   // ListStyle return type / Theme / Color4f

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace Kit {

class VirtualList;

/// @brief Data behind VirtualList: describes rows and binds one row onto a pooled host widget.
class IVirtualDataSource {
public:
    virtual ~IVirtualDataSource() = default;

    /// @brief Total number of rows (may be huge; never iterated by VirtualList).
    virtual std::size_t RowCount() const = 0;

    /// @brief Row height in pixels (fixed-height mode reads RowHeight(0) only).
    virtual float RowHeight(std::size_t row) const { (void)row; return 26.0f; }

    /// @brief Whether all rows share one height; false selects the variable-height path,
    ///        where RowHeight(row) is called per row and cached in a block prefix sum.
    virtual bool RowHeightIsFixed() const { return true; }

    /// @brief Binds row data onto a pooled host widget.
    /// @note Must be idempotent and must NOT add/remove child widgets (change properties only).
    virtual void BindRow(std::size_t row, Widget& host) = 0;

    /// @brief Called before a slot is rebound to another row / hidden; stop row-local animations here.
    virtual void UnbindRow(std::size_t row, Widget& host) { (void)row; (void)host; }

    /// @brief Data revision for a row; when non-zero and changed, the visible slot is rebound even
    ///        without `RefreshRows`. Return 0 (default) if not tracked and call RefreshRows instead.
    virtual std::uint64_t RowRevision(std::size_t row) const { (void)row; return 0; }
};

/// @brief Fixed-height virtualized list: O(1) widget count, O(1) geometry, O(crossed rows) rebind.
class VirtualList : public ScrollView {
public:
    /// Theme section used by `Kit::style<VirtualList>` (reuses the list section).
    static ListStyle& StyleSlot(Theme& t) { return t.list; }

    /// Sentinel returned by `RowAt` / `selectedRow` for "no row".
    static constexpr std::size_t kNoRow = static_cast<std::size_t>(-1);

    VirtualList();

    // -------------------------------------------------------------------
    // Data source and row template
    // -------------------------------------------------------------------

    /// @brief Sets or replaces the data source (O(1); does not iterate rows).
    void SetDataSource(std::shared_ptr<IVirtualDataSource> source);
    /// @brief Current data source (may be null)
    const std::shared_ptr<IVirtualDataSource>& dataSource() const { return source_; }

    /// @brief Row factory, called once per pool slot.
    /// @param list The live VirtualList (passed as a parameter so the lambda need not capture it
    ///             and stays valid if the widget is moved into a parent).
    /// @param slot Pool slot index.
    /// @return The row host widget; it must be a direct child added to `list` (e.g.
    ///         `return list.AddChild(MyRow());`). Build its child structure here; `BindRow` only
    ///         changes existing children.
    using RowFactory = std::function<Widget&(VirtualList& list, std::size_t slot)>;
    void SetRowFactory(RowFactory factory);

    /// @brief Invalidates rows [first, first + count): visible affected rows are rebound on the next
    ///        layout pass; off-screen rows pick up the new data when they are bound later.
    void RefreshRows(std::size_t first, std::size_t count);
    /// @brief Re-reads RowCount and rebinds every visible row (does not clear slot bindings).
    void RefreshAll();

    /// @brief Current row count (reads the data source; O(1))
    std::size_t rowCount() const;

    // -------------------------------------------------------------------
    // Geometry and scrolling (content coordinates: unscrolled, 0 = content top)
    // -------------------------------------------------------------------

    /// @brief Row containing `contentY` (clamped to [0, rowCount-1]); kNoRow when empty.
    std::size_t RowAt(double contentY) const;

    /// @brief Top of `row` in content coordinates (double; precise for huge row counts).
    double RowTop(std::size_t row) const;

    /// @brief Rect of `row` in viewport-local coordinates relative to the content area's top-left.
    /// @param x,y,w,h Output rect; y accounts for the current effective scroll offset.
    void RowRect(std::size_t row, float& x, float& y, float& w, float& h) const;

    /// @brief First row intersecting the viewport (0 when empty)
    std::size_t FirstVisibleRow() const;
    /// @brief Number of rows intersecting the viewport
    std::size_t VisibleRowCount() const;

    /// @brief Where `ScrollToRow` places the target row inside the viewport.
    enum class ScrollAlign { Start, Center, End, Nearest };

    /// @brief Scrolls so `row` sits at the requested alignment (clamped to scroll bounds).
    void ScrollToRow(std::size_t row, ScrollAlign align = ScrollAlign::Start);
    /// @brief Scrolls the minimum amount needed to make `row` fully visible.
    void EnsureRowVisible(std::size_t row);

    // -------------------------------------------------------------------
    // Row height / pool tuning
    // -------------------------------------------------------------------

    /// @brief Fixed row height in pixels; pass <= 0 to clear the explicit override and use the
    ///        data source's RowHeight(0) (or the 26 px fallback).
    void SetRowHeight(float h);
    /// @brief Effective fixed row height
    float rowHeight() const;

    /// @brief Gap between consecutive rows in pixels (default 0)
    void SetRowSpacing(float gap);
    float rowSpacing() const { return rowGap_; }

    /// @brief Extra rows kept bound above and below the viewport (default 2)
    void SetOverscan(int rows);
    int overscan() const { return overscan_; }

    /// @brief Rows moved per mouse-wheel notch (default 3); scrolling snaps to row boundaries.
    void SetWheelRows(int rows);
    int wheelRows() const { return wheelRows_; }

    // -------------------------------------------------------------------
    // Selection (stored by row index, survives scrolling)
    // -------------------------------------------------------------------

    /// @brief Enables Ctrl/Shift multi-selection; default off (single selection)
    void SetMultiSelect(bool on);
    bool isMultiSelect() const { return multiSelect_; }

    /// @brief Programmatic single-row selection (kNoRow clears; does not fire callbacks)
    void SetSelectedRow(std::size_t row);
    /// @brief Clears selection (does not fire callbacks)
    void ClearSelection();
    /// @brief Current selected row, or kNoRow
    std::size_t selectedRow() const { return selectedRow_; }
    /// @brief Whether `row` is in the selection set
    bool IsRowSelected(std::size_t row) const;
    /// @brief Programmatic selection set (sorted/unique; single-select keeps at most one; no callbacks)
    void SetSelectedRows(std::vector<std::size_t> rows);
    /// @brief Selected rows in ascending order
    const std::vector<std::size_t>& selectedRows() const { return selectedRows_; }
    /// @brief Monotonic revision bumped on every selection change
    std::uint64_t selectionRevision() const { return selectionRevision_; }

    // -------------------------------------------------------------------
    // Appearance
    // -------------------------------------------------------------------

    void SetBackground(const Color4f& c);
    /// @brief Full-row background behind selected rows (painted by VirtualList itself)
    void SetSelectionColor(const Color4f& c);
    const Color4f& selectionColor() const { return selectionColor_; }

    /// @brief Re-injects background / selection color from the theme `list` section
    void ApplyTheme(const Theme& t) override;

    // -------------------------------------------------------------------
    // Callbacks (sender is always the live VirtualList in the tree)
    // -------------------------------------------------------------------
    // Scroll notifications are inherited from ScrollView::SetOnScroll; VirtualList keeps its
    // pool sync on an internal protected hook, so the public callbacks remain free for the user.

    /// @brief Selection changed on the user path (mouse click / keyboard); payload = current row
    void SetOnSelectionChanged(SelfAction1<std::size_t> cb) {
        if (rejectIfMovedFrom(__func__)) return;
        onSel_ = std::move(cb);
    }
    void SetOnSelectionChanged(SelfAction cb) {
        if (rejectIfMovedFrom(__func__)) return;
        onSelSelf_ = std::move(cb);
    }

    /// @brief Detailed row-click payload.
    /// @note `x` / `y` are in viewport-local content coordinates (0,0 = content area top-left).
    ///       `onChild` is true when a row widget consumed the press (e.g. a row host that is a
    ///       Button/Checkbox, or a button inside the row); its own callback fires too.
    struct RowClickInfo {
        std::size_t row = kNoRow;
        float       x = 0.0f;
        float       y = 0.0f;
        bool        onChild = false;
    };

    /// @brief Row clicked (left button released on the same row); payload = row
    void SetOnRowClicked(SelfAction1<std::size_t> cb) {
        if (rejectIfMovedFrom(__func__)) return;
        onClicked_ = std::move(cb);
    }
    /// @brief Row clicked with position and whether a row child consumed the press
    void SetOnRowClicked(std::function<void(Widget&, const RowClickInfo&)> cb) {
        if (rejectIfMovedFrom(__func__)) return;
        onClickedInfo_ = std::move(cb);
    }

    /// @brief Row activated (double-click or Enter); payload = row
    void SetOnRowActivated(SelfAction1<std::size_t> cb) {
        if (rejectIfMovedFrom(__func__)) return;
        onAct_ = std::move(cb);
    }
    void SetOnRowActivated(SelfAction cb) {
        if (rejectIfMovedFrom(__func__)) return;
        onActSelf_ = std::move(cb);
    }

    /// @brief Right-click context info; x/y are relative to the list content area's top-left.
    struct RowContextMenuInfo {
        std::size_t row = kNoRow;
        float       x = 0.0f;
        float       y = 0.0f;
    };
    void SetOnRowContextMenu(std::function<void(Widget&, const RowContextMenuInfo&)> cb) {
        if (rejectIfMovedFrom(__func__)) return;
        onContext_ = std::move(cb);
    }

    // -------------------------------------------------------------------
    // Widget overrides
    // -------------------------------------------------------------------

    bool OnMousePress(MouseEvent& e) override;
    bool OnMouseRelease(MouseEvent& e) override;
    bool OnMousePressCapture(MouseEvent& e) override;
    bool OnMouseReleaseCapture(MouseEvent& e) override;
    bool OnMouseWheel(MouseEvent& e) override;
    bool OnKeyPress(KeyEvent& e) override;
    void DoLayout() override;
    void Paint(FrameCollector& fc) const override;

    /// @brief Children are translated by the remainder between the effective scroll offset and the
    ///        pool's chunk origin (small value, keeps widget coordinates precise for huge lists).
    bool childContentOffset(float& dx, float& dy) const override {
        if (rejectIfMovedFrom(__func__)) { dx = 0.0f; dy = 0.0f; return true; }
        dx = 0.0f;
        dy = translateY_;
        return true;
    }

    bool fadesWhenDisabled() const override { return true; }

private:
    struct Slot {
        Widget*      widget = nullptr;
        std::size_t  row = kNoRow;
        std::uint64_t revision = 0;
    };

    float  effectiveRowHeight() const;
    bool   isVariableHeights() const;
    double rowStride() const;
    double rowHeightAt(std::size_t row) const;
    double rowTopExact(std::size_t row) const;
    double contentHeightExact() const;
    std::size_t rowAtContentY(double contentY) const;
    void ensureHeightIndex() const;
    void rebuildHeightIndex() const;
    void updateHeightIndexRange(std::size_t first, std::size_t end) const;
    void ensureBlockCache(std::size_t block) const;
    void invalidateHeightIndex();

    void onScrollOffsetChanged(double x, double y) override;

    void ensurePool(std::size_t capacity);
    void syncBindings(std::size_t first, std::size_t last);
    void bindSlot(std::size_t slot, std::size_t row);
    void hideSlot(std::size_t slot);
    bool rowNeedsRebind(std::size_t row) const;
    bool rowInDirtyRange(std::size_t row) const;
    void invalidateRowSubtree(Widget& host);
    void clearFocusInSlot(Widget* host);
    void clearFocusOutsideVisible(std::size_t firstVisible, std::size_t lastVisible);

    void pruneSelection();
    void applyUserSelection(std::size_t row, KeyboardModifiers mods);
    void selectSingle(std::size_t row, bool notify);
    void notifySelection();
    void notifyActivated(std::size_t row);
    void notifyClicked(std::size_t row, const RowClickInfo& info);
    bool rowAtClientPoint(float clientX, float clientY, std::size_t& row,
                          float& viewportX, float& viewportY) const;
    void finishRowClick(std::size_t row, float x, float y, float vx, float vy,
                        bool onChild, KeyboardModifiers mods);
    void preserveVisibleAnchor();

    // ---- Data ----
    std::shared_ptr<IVirtualDataSource> source_;
    RowFactory factory_;
    std::vector<Slot> slots_;

    // ---- Geometry cache (written by DoLayout) ----
    float  rowHeight_ = 26.0f;
    bool   rowHeightExplicit_ = false;
    float  rowGap_ = 0.0f;
    int    overscan_ = 2;
    int    wheelRows_ = 3;
    double rowStride_ = 26.0;
    float  rowHeightNow_ = 26.0f;

    // Pool content is laid out relative to `baseRow_` (a multiple of chunkRows); childContentOffset
    // returns only the residual translateY_. Both stay small (chunk <= ~64K px) so float geometry
    // remains pixel-accurate even when the absolute scroll offset is at 10^7 rows.
    std::size_t baseRow_ = 0;
    float       translateY_ = 0.0f;
    std::size_t firstVisible_ = 0;
    std::size_t visibleCount_ = 0;

    // Anchor captured before a row-height / spacing change and applied once the new stride is known.
    std::size_t pendingAnchorRow_ = kNoRow;
    double      pendingAnchorFrac_ = 0.0;

    // ---- Refresh bookkeeping ----
    std::vector<std::pair<std::size_t, std::size_t>> dirtyRanges_;   /// < [first, end) intervals
    bool rebindAll_ = false;
    bool warnedBindStructure_ = false;
    bool warnedInvalidFactory_ = false;

    // ---- Variable-height index (block prefix sum, 256 rows per block) ----
    // blockSums_[b] = sum of (rowHeight + rowGap) in block b;
    // blockPrefix_[b] = sum of all blocks before b.
    static constexpr std::size_t kHeightBlock = 256;
    mutable std::vector<double> blockSums_;
    mutable std::vector<double> blockPrefix_;
    mutable std::vector<double> cachedBlockPrefix_;   /// < size kHeightBlock + 1, local prefix of cachedBlock_
    mutable std::size_t cachedBlock_ = kNoRow;
    mutable std::size_t heightIndexRows_ = 0;
    mutable bool heightIndexValid_ = false;

    // ---- Selection ----
    bool        multiSelect_ = false;
    std::size_t selectedRow_ = kNoRow;
    std::size_t selectionAnchor_ = kNoRow;
    std::vector<std::size_t> selectedRows_;
    std::uint64_t selectionRevision_ = 0;

    // ---- Mouse interaction ----
    std::size_t pressedRow_ = kNoRow;
    bool        pressBubbleSeen_ = false;   /// < virtual list itself received the press (no child consumed it)
    MouseButton capturedPressButton_ = MouseButton::None;
    std::size_t capturedPressRow_ = kNoRow;
    float       capturedPressVX_ = 0.0f;
    float       capturedPressVY_ = 0.0f;
    long long   lastClickMs_ = 0;
    std::size_t lastClickRow_ = kNoRow;
    float       lastClickX_ = 0.0f;
    float       lastClickY_ = 0.0f;

    // ---- Appearance ----
    Color4f background_{ 0.0f, 0.0f, 0.0f, 0.0f };
    Color4f selectionColor_{ 0.0f, 0.0f, 0.0f, 0.0f };

    // ---- Callbacks ----
    SelfAction1<std::size_t>  onSel_;
    SelfAction                onSelSelf_;
    SelfAction1<std::size_t>  onClicked_;
    std::function<void(Widget&, const RowClickInfo&)> onClickedInfo_;
    SelfAction1<std::size_t>  onAct_;
    SelfAction                onActSelf_;
    std::function<void(Widget&, const RowContextMenuInfo&)> onContext_;
};

} // namespace Kit
