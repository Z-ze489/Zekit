/// @file ZePagination.h
/// @brief Pagination: page number blocks + prev/next arrows + long-range folding (`‹ 1 … 4 5 6 … 20 ›`)
/// @details Inherits item model, hover/click/keyboard and shared paint/hit-test geometry from ItemStripBase;
/// adds page window folding (SetMaxButtons), prev/next arrows, 1-based external page numbers (0-based internally), and SetOnPageChanged.

#pragma once
#include "../ZeItemStripBase.h"

#include <cstddef>
#include <string>
#include <vector>

namespace Kit {

    /// @brief Pagination widget
    /// Theme section `itemStrip`: current page uses solid `itemActiveColor` block + `itemActive` text;
    /// normal pages use `item` text; hovered pages use `itemHoverColor`; arrows use `item` text color.
    class Pagination : public ItemStripBase {
    public:
        Pagination();

        // Pages (externally 1-based)

        /// @brief Total page count (0 = show no items)
        void SetPageCount(int totalPages);
        /// @brief Total page count
        int pageCount() const { return totalPages_; }

        /// @brief Jumps to a page without triggering the callback; out-of-range values are silently ignored.
        /// @param page Page number, 1-based
        void SetCurrentPage(int page);
        /// @brief Current page (1-based; 0 when there are no pages)
        /// @note This is the class's own state, not the base class's "current item index";
        /// when folded, the item list holds only a few page slots, so page 10 may land on index 3.
        int currentPage() const { return (totalPages_ > 0) ? page_ : 0; }

        // Folding / arrows

        /// @brief Maximum number of page-related slots to show (page numbers + `…` placeholders + first/last edges).
        /// @param count Upper limit; the `‹` / `›` prev/next arrows are NOT counted in this limit.
        /// values < 5 are treated as 5 (smaller cannot express "first/last + current + ellipsis" at once).
        /// The actual number of slots can be lower when the widget is too narrow (width-adaptive folding).
        void SetMaxButtons(int count);
        /// @brief Current upper limit (page-related slots, excluding the two arrows)
        int maxButtons() const { return maxButtons_; }

        // Horizontal alignment of the whole strip inside the control

        /// @brief Horizontal alignment of the content inside the control
        enum class Align {
            Left,    /// < content starts at the left edge
            Center,  /// < content centered (default)
            Right    /// < content ends at the right edge
        };
        /// @brief Sets the horizontal alignment (default Center); re-centers on the next paint/hit test.
        void SetAlign(Align a);
        /// @brief Current horizontal alignment
        Align align() const { return align_; }
        /// @brief Keeps the inherited LayoutBase::SetAlign(AlignItems) overload available (API compatibility).
        using LayoutBase::SetAlign;

        /// @brief Whether to show first/last page buttons (default true, i.e. always provide `1` and `N`)
        void SetShowEdges(bool on);
        /// @brief Whether to show first/last page buttons
        bool showEdges() const { return showEdges_; }

        /// @brief Whether to show `‹` / `›` prev/next arrows (default true)
        void SetShowArrows(bool on);
        /// @brief Whether to show prev/next arrows
        bool showArrows() const { return showArrows_; }

        // Callbacks (triggered only on the user path)

        /// @brief Sets the "user page change" callback (with sender + new page number, 1-based)
        void SetOnPageChanged(SelfAction1<int> cb) { onPageChanged_ = std::move(cb); }
        /// @brief Sets the "user page change" callback (form that only cares about the sender)
        void SetOnPageChanged(SelfAction cb) { onPageChangedSelf_ = std::move(cb); }

        // Theme

        /// @brief Injects from the theme (`itemStrip` section + "text color on solid block" `onPrimary`)
        /// @note public: must match the public `Widget::ApplyTheme` and `Sidebar` override, or manual theme switching callers fail to compile.
        void ApplyTheme(const Theme& t) override;

        // Events

        /// @brief Paints the strip and, when focused, a 2px primary focus ring around the whole control
        void Paint(FrameCollector& fc) const override;

        /// @brief Page semantics: Left/PageUp = previous page, Right/PageDown = next page, Home = 1, End = last
        bool OnKeyPress(KeyEvent& e) override;

    protected:
        // Base class hooks

        /// @brief Item width: page number / ellipsis -> block; arrow -> slightly narrower block
        float measureStripItem(int index) const override;

        /// @brief Paints one item: page number text / ellipsis / arrow, background determined by current page and hover
        void paintStripItem(FrameCollector& fc, int index, const ItemRect& r) const override;

        /// @brief Horizontal content offset driven by Align (Left/Center/Right)
        float stripContentOffset(float availW, float usedW) const override;

        /// @brief Re-folds items when the available width changed (only once per width change, not per paint)
        void beforeStripGeometry() const override;

        /// @brief User page change -> converted to page change callback (page number converted to 1-based)
        void OnCurrentChangedByUser(int index) override;

    private:
        // Internal

        /// @brief Rebuilds the displayed items from page count / current page / upper limit / width (folding + arrows)
        void rebuildItems();

        /// @brief Builds the page-slot labels (without arrows) for a given slot budget (edges + gaps + pages).
        std::vector<std::string> buildPageLabels(int slotBudget) const;

        /// @brief Width of one non-arrow label using the same formula as measureStripItem().
        float labelSlotWidth(const std::string& label) const;

        /// @brief Rebuilds only when the available content width changed since the last rebuild.
        void syncLayoutWidth() const;

        /// @brief Whether an item is an "ellipsis placeholder"
        static bool IsGap(const std::string& label);
        /// @brief Whether an item is the "previous page" arrow
        static bool IsPrev(const std::string& label);
        /// @brief Whether an item is the "next page" arrow
        static bool IsNext(const std::string& label);

        /// @brief Page number text (`"1"` / `"20"`)
        static std::string PageLabel(int page1Based);
        /// @brief Resolves the page number from the item text (arrows are computed as "current page +/- 1");
        /// returns 0 = not a page number item
        /// @param label Item text
        /// @param curPage Current page (1-based) -- arrow items are converted using it
        static int PageFromItem(const std::string& label, int curPage);

        /// @brief Marks the item in the item list that corresponds to the "current page" (used for highlight painting)
        void syncCurrentItem();

        /// @brief Item height (fallback when the theme does not provide it); also used as the block width
        float cellSize() const;

        int  totalPages_ = 0;
        int  page_ = 1;            /// < Current page (1-based) -- this class's own state, decoupled from the item index
        int  maxButtons_ = 9;      /// < Page-related slots including ellipses and first/last pages, EXCLUDING arrows
        bool showEdges_ = true;
        bool showArrows_ = true;
        bool rebuilding_ = false;  /// < Reentrancy gate (see rebuildItems)
        Align align_ = Align::Center;
        mutable float builtWidth_ = -1.0f;  /// < contentAvailableW() at the last rebuildItems() (width-adaptive cache)

        /// @brief Text color of the current page (= theme `onPrimary`)
        /// @details The current page is a solid primary color block, so the text must be inverted to be visible; using
        /// `itemStrip.itemActive` paints same color on same color and the page number vanishes.
        Color4f activeInk_{ 1.0f, 1.0f, 1.0f, 1.0f };

        // ---- Callbacks ----
        SelfAction1<int> onPageChanged_;
        SelfAction       onPageChangedSelf_;
    };

} // namespace Kit
