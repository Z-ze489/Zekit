/// @file ZePagination.h
/// @brief Pagination: page number blocks + prev/next arrows + long-range folding (`‹ 1 … 4 5 6 … 20 ›`)
/// @details Inherits item model, hover/click/keyboard and shared paint/hit-test geometry from ItemStripBase;
/// adds page window folding (SetMaxButtons), prev/next arrows, 1-based external page numbers (0-based internally), and SetOnPageChanged.

#pragma once
#include "../ZeItemStripBase.h"

#include <cstddef>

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

        /// @brief Maximum number of "page number slots" to show (including `…` placeholders and the first/last pages)
        /// @param count Upper limit;
        /// values < 5 are treated as 5 (smaller cannot express "first/last + current + ellipsis" at once)
        void SetMaxButtons(int count);
        /// @brief Current upper limit
        int maxButtons() const { return maxButtons_; }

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

    protected:
        // Base class hooks

        /// @brief Item width: page number / ellipsis -> block; arrow -> slightly narrower block
        float measureStripItem(int index) const override;

        /// @brief Paints one item: page number text / ellipsis / arrow, background determined by current page and hover
        void paintStripItem(FrameCollector& fc, int index, const ItemRect& r) const override;

        /// @brief User page change -> converted to page change callback (page number converted to 1-based)
        void OnCurrentChangedByUser(int index) override;

    private:
        // Internal

        /// @brief Rebuilds the displayed items from page count / current page / upper limit (including folding and arrows)
        void rebuildItems();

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
        int  maxButtons_ = 7;      /// < Includes ellipsis placeholders and first/last pages
        bool showEdges_ = true;
        bool showArrows_ = true;
        bool rebuilding_ = false;  /// < Reentrancy gate (see rebuildItems)

        /// @brief Text color of the current page (= theme `onPrimary`)
        /// @details The current page is a solid primary color block, so the text must be inverted to be visible; using
        /// `itemStrip.itemActive` paints same color on same color and the page number vanishes.
        Color4f activeInk_{ 1.0f, 1.0f, 1.0f, 1.0f };

        // ---- Callbacks ----
        SelfAction1<int> onPageChanged_;
        SelfAction       onPageChangedSelf_;
    };

} // namespace Kit
