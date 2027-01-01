/// @file ZeItemStripBase.h
/// @brief Library-internal common base class for "a row of discrete items" widgets (NOT part of the delivery surface)
/// Item rectangles are computed once by ensureGeometry();
/// paintContent and HitTest must both read that geometry, never recompute it.

#pragma once

#include "include/ZePanel.h"
#include "include/ZeSelfAction.h"
#include "include/ZeTheme.h"
#include "include/ZeTextStyle.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// FrameCollector is the parameter type of Paint / MeasureText; only a forward declaration is needed here.
// Derived class implementations need the full definition, so each .cpp must include it itself.
namespace Kit { class FrameCollector; }

namespace Kit {

    /// @brief Common base class for "a row of discrete items" widgets
    /// Derived classes override measureStripItem, paintStripItem, separatorWidth/paintStripSeparator, and optionally paintStripBackground.
    /// paintStripItem is called after measureStripItem for each item.
    class ItemStripBase : public Panel {
    public:
        // Theme section patched by Kit::style<Breadcrumb/Steps/Pagination>;
        // declared here so the whole item-strip family inherits one slot.
        // Sidebar overrides it (its body is SurfaceStyle, not itemStrip).
        static ItemStripStyle& StyleSlot(Theme& t) { return t.itemStrip; }
        /// @brief Rectangle of one item (client-area absolute coordinates)
        struct ItemRect {
            float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        };

        /// @brief Layout direction
        /// Horizontal is the tab/path/page-number family (breadcrumb, pagination, steps);
        /// vertical is the menu/navigation family (sidebar).
        /// Both share the same item model and input handling and differ only in geometry and paint direction.
        enum class StripOrientation {
            Horizontal,   /// < left to right (default)
            Vertical      /// < top to bottom
        };

        ItemStripBase();

        // Item data (data, not style; changing the theme does not reset it)

        /// @brief Appends an item
        /// @param label item text (pagination numbers and step titles both go here)
        /// @return index of the new item
        int AddItem(std::string label);

        /// @brief Appends an item and specifies whether it is clickable (disabled items paint gray and do not respond)
        int AddItem(std::string label, bool enabled);

        /// @brief Appends a non-selectable group header row.
        /// @param label group title text
        /// @param divider whether the optional divider below the title is drawn (default true)
        /// @note Group headers are visual rows only. They do NOT occupy an item index, are skipped by
        ///       itemAtPoint(), cannot become the current item, and are skipped by keyboard navigation.
        ///       AddItem() / SetCurrentIndex() keep counting selectable items only, so adding a group header
        ///       never shifts an existing item index. The calls may be interleaved in visual order:
        ///       AddGroupHeader("General"); AddItem("Overview"); AddGroupHeader("System"); AddItem("Settings");
        void AddGroupHeader(std::string label, bool divider = true);

        /// @brief Appends a non-selectable standalone separator row.
        /// @note Like a group header it is a visual row only and does not occupy an item index.
        void AddSeparator();

        /// @brief Replaces all selectable items at once (the current index is clamped into the new range).
        /// @note Also clears every group header and separator row.
        void SetItems(const std::vector<std::string>& labels);

        /// @brief Clears all items, group headers and separators (the current index becomes -1)
        void ClearItems();

        /// @brief Number of items
        std::size_t itemCount() const { return items_.size(); }

        /// @brief Changes the text of one item (out of range is silently ignored)
        void SetItemLabel(int index, std::string label);
        /// @brief Returns the text of one item (out of range returns a static empty string)
        const std::string& itemLabel(int index) const;

        /// @brief Whether one item is clickable (out of range returns false)
        bool isItemEnabled(int index) const;
        /// @brief Sets whether one item is clickable (out of range is silently ignored)
        void SetItemEnabled(int index, bool enabled);

        // Current item

        /// @brief Sets the current item programmatically (does NOT fire callbacks; out of range is silently ignored).
        /// Pass -1 to clear the selection (no active item).
        void SetCurrentIndex(int index);
        /// @brief Current item index (-1 when there are no items)
        int currentIndex() const { return current_; }

        /// @brief Writes the current item index directly; no clamping, no notification, no repaint.
        /// @param index new index; -1 means "no current item".
        /// @note For derived classes that have already computed the index themselves.
        void SetCurrentIndexInternal(int index) { current_ = index;  RequestWindowRedraw();}

        // Callbacks (fired only on the user path)

        /// @brief Sets the current item change callback (with sender + new index)
        /// Fired only on the user path (click / arrow keys); programmatic SetCurrentIndex does not fire.
        void SetOnCurrentChanged(SelfAction1<int> cb) { onChanged_ = std::move(cb); }
        /// @brief Sets the current item change callback (form that only cares about the sender)
        void SetOnCurrentChanged(SelfAction cb) { onChangedSelf_ = std::move(cb); }

        // Measurement protocol
        float hintWidth() const override;
        float hintHeight() const override;

        // @brief Re-injects from the theme itemStrip section (item text / item background / separator)
        void ApplyTheme(const Theme& t) override;

        // -------------------------------------------------------------------
        // Paint / events
        // -------------------------------------------------------------------
        // @brief Separators -> items; separators are painted first so item backgrounds can cover their ends.
        void Paint(FrameCollector& fc) const override;

        /// @brief Nothing outside the item area is hittable, so the strip rectangle does not swallow clicks on blank space.
        bool HitTest(float x, float y) const override;

        /// @brief Left button press: consumes only when it lands on a clickable item
        bool OnMousePress(MouseEvent& e) override;
        /// @brief Left button release: commits only when it lands on the item that was pressed (dragging away = cancel)
        bool OnMouseRelease(MouseEvent& e) override;
        /// @brief Maintains the hovered item
        bool OnMouseMove(MouseEvent& e) override;
        /// @brief Clears hover on leave
        void OnMouseLeave() override;

        /// @brief Left / Right / Home / End move the current item; other keys return false
        bool OnKeyPress(KeyEvent& e) override;

    protected:
        // Geometry (readable by derived classes)

        /// @brief Rectangle of item i; returns false when out of range or not yet computed
        bool itemRect(int index, ItemRect& out) const;

        /// @brief Which item a point currently falls on (-1 = not on any item)
        virtual int itemAtPoint(float px, float py) const;

        /// @brief Usable content area of this strip (client-area absolute coordinates, padding already subtracted)
        void stripArea(float& x, float& y, float& w, float& h) const;

        /// @brief Total width of the strip content (items + separators + spacing);
        /// derived classes use it to compute natural width.
        float measuredStripWidth() const;

        /// @brief X offset of the strip content inside the content area (default 0 = start-aligned).
        /// @param availW content available width
        /// @param usedW width actually occupied by items + separators
        /// @note Used for horizontal alignment (e.g. Pagination Left/Center/Right).
        virtual float stripContentOffset(float availW, float usedW) const {
            (void)availW; (void)usedW;
            return 0.0f;
        }

        /// @brief Marks cached item geometry dirty (for subclasses whose geometry inputs change outside item data).
        void invalidateStripGeometry() const { invalidateGeometry(); }

        /// @brief Called at the start of ensureGeometry(), before the dirty check.
        /// Derived classes can rebuild their item list when an external layout input (e.g. width) changed.
        virtual void beforeStripGeometry() const {}

        // Derived classes answer "what an item looks like"

        /// @brief How wide item i is (must be implemented)
        /// @note Default: text width + itemPaddingX on both sides, not less than itemHeight;
        /// measure text with MeasureStripText().
        /// MeasureStripText() paints and measures from the same source.
        virtual float measureStripItem(int index) const;

        /// @brief 条目“自然宽度”：仅用于判断内容是否真的超出内容区，决定是否进入压缩/省略分配。
        /// @note 默认等同于 measureStripItem；像 Steps 这类自身按可用宽度等分填充的派生类必须重写，
        /// 返回基于内容的自然宽度，否则可用宽度本身会被误判为溢出导致多余压缩。
        virtual float measureStripItemNatural(int index) const;

        /// @brief Main-axis size of a group-header row (vertical: height; horizontal: width)
        /// @param label group title text
        /// @note Default: theme groupHeaderHeight on a vertical strip, measured text + groupHeaderPaddingX on a horizontal one.
        virtual float measureStripGroupHeader(const std::string& label) const;

        /// @brief Paints a group-header row (default: small muted title + optional bottom divider)
        virtual void paintStripGroupHeader(FrameCollector& fc, const std::string& label,
            bool divider, const ItemRect& r) const;

        /// @brief Main-axis size of a standalone separator row
        /// @note Default: theme separatorRowThickness + 2 * separatorRowMargin.
        virtual float measureStripSeparatorRow() const;

        /// @brief Paints a standalone separator row (default: a centered thin line)
        virtual void paintStripSeparatorRow(FrameCollector& fc, const ItemRect& r) const;

        /// @brief Paints item i (default: hover / current item background + centered item text)
        virtual void paintStripItem(FrameCollector& fc, int index, const ItemRect& r) const;

        /// @brief Separator width (default: half the text width, at least 4px; returning 0 = no separator)
        virtual float separatorWidth() const;

        /// @brief Paints the separator; r is the rectangle given to the separator. Default paints nothing.
        virtual void paintStripSeparator(FrameCollector& fc, const ItemRect& r) const;

        /// @brief Self-painted background of the whole strip (default paints nothing)
        virtual void paintStripBackground(FrameCollector& fc) const;

        /// @brief Hook for when the user changed the current item (click / arrow keys, value already written)
        /// @param index new current item index
        /// @note Programmatic SetCurrentIndex does NOT reach here; only user actions do.
        virtual void OnCurrentChangedByUser(int index) { (void)index; }

        /// @brief Current item exit on the user path (shared by click / keyboard): set value + notify
        /// @param index target item index (out of range / same / disabled are all silently ignored)
        /// Derived classes use it when adding new keys (e.g. Up / Down for vertical navigation);
        /// it is the single implementation of the convention that programmatic set does not fire callbacks, only user actions do.
        void selectByUser(int index);

        // Utilities available to derived classes.

        /// @brief Measures the width of a piece of text
        /// @note During paint, measures with fc (same source as paint, exactly consistent); outside paint (hintWidth /
        /// layout) falls back to Window::MeasureText; returns 0 when neither is available.
        float MeasureStripText(FrameCollector* fc, std::string_view text,
            const FontDesc& font) const;

        /// @brief Current hovered item index (-1 = none)
        /// Read-only accessor for derived classes that self-paint items; hover state is a private transient of this class.
        int hoverIndex() const { return hover_; }

        /// @brief Layout direction; call Invalidate() after changing it.
        void SetOrientation(StripOrientation o);
        /// @brief Current layout direction
        StripOrientation orientation() const { return orientation_; }
        /// @brief Whether the layout is vertical
        bool isVertical() const { return orientation_ == StripOrientation::Vertical; }

        /// @brief Whether the selected item is currently "pressed" (-1 = none)
        int pressedIndex() const { return pressed_; }

        /// @brief Currently effective item text style (current item -> itemActive, others -> item)
        const TextStyle& itemTextStyle(int index) const;

        // ---- Styles injected from the theme (read directly by derived classes) ----
        ItemStripStyle styleTheme_;   /// < theme itemStrip section

    private:
        // Internal

        /// @brief Recomputes item geometry only when dirty; shared by paint and hit test.
        /// Call before any geometry read; must run before paint or hit test uses the data.
        void ensureGeometry() const;

        /// @brief Marks dirty: item data or size changed
        void invalidateGeometry() const { geomDirty_ = true; }

        /// @brief Marks dirty when the content area changed (geometry depends on available width + content area top-left)
        /// @details Also watches position: in a ScrollView, scrolling only translates the child (new y()), width unchanged, so watching width alone would never invalidate the cache.
        /// The cost is two extra float comparisons per geometry access, which is negligible.
        void syncStripArea() const;

        /// @brief Fires the registered callbacks (payload version first, then sender version)
        void notifyCurrentChanged(int index);

        /// @brief Requests a repaint (silently skipped when there is no window)
        void requestRepaint();

        // ---- Item data ----
        struct Item {
            std::string label;
            bool        enabled = true;
        };

        // Visual rows: Item rows point at an entry in items_ by logical item index; group / separator rows do not.
        enum class RowKind {
            Item,
            GroupHeader,
            Separator
        };
        struct Row {
            RowKind kind = RowKind::Item;
            int itemIndex = -1;
            std::string label;
            bool divider = true;
        };
        std::vector<Item> items_;
        std::vector<Row> rows_;
        int current_ = -1;
        StripOrientation orientation_ = StripOrientation::Horizontal;

        // Interaction transients: do not change data, no markStyled needed.
        int hover_ = -1;
        int pressed_ = -1;

        // Geometry cache (mutable: const Paint must also recompute on demand).
        // Computed once and shared between paint and hit test.
        mutable std::vector<ItemRect> geom_;
        mutable std::vector<int>      geomItem_;  /// < row -> logical item index, or -1 for group/separator rows
        mutable std::vector<std::size_t> geomRow_; /// < row -> index into rows_
        mutable float geomUsed_ = 0.0f;      /// < width actually occupied by this strip (no trailing separator)
        mutable bool  geomDirty_ = true;
        mutable float cachedWidth_ = -1.0f;  /// < available width at the last geometry computation (recompute on mismatch)
        mutable float cachedHeight_ = -1.0f; /// < available height at the last geometry computation (item height / vertical centering depend on it)
        mutable float cachedLeft_  = -1.0f;  /// < content area top-left at the last geometry computation
        mutable float cachedTop_   = -1.0f;  /// < (scroll translation changes them while the width stays the same)

        // ---- Callbacks ----
        SelfAction1<int> onChanged_;
        SelfAction       onChangedSelf_;
    };

} // namespace Kit
