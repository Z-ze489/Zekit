
#include "pch.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

#include "include/ZeTableView.h"
#include "ZeDrawUtil.h"
#include "include/ZeBoxWidget.h"
#include "include/Zekit.h"

#include "ZeFrameCollector.h"
#include "ZeRoundedRectShape.h"

namespace Kit {

    namespace {
        constexpr float kMinAutoColW = 64.0f;

        constexpr float kCellPadY = 4.0f;

        // Header sort indicator geometry (task contract: 8x5 solid triangle, 6px right of title text).
        constexpr float kSortArrowW = 8.0f;
        constexpr float kSortArrowH = 5.0f;
        constexpr float kSortArrowGap = 6.0f;

        // Full-string numeric parse: strtod plus full consumption (leading/trailing whitespace allowed).
        bool TryParseNumber(const std::string& s, double& out) {
            const char* begin = s.c_str();
            char* end = nullptr;
            errno = 0;
            const double v = std::strtod(begin, &end);
            if (end == begin) return false;
            while (*end != '\0' && std::isspace(static_cast<unsigned char>(*end))) ++end;
            if (*end != '\0') return false;
            out = v;
            return true;
        }

        int CompareCaseInsensitive(const std::string& a, const std::string& b) {
            const std::size_t n = std::min(a.size(), b.size());
            for (std::size_t i = 0; i < n; ++i) {
                const int la = std::tolower(static_cast<unsigned char>(a[i]));
                const int lb = std::tolower(static_cast<unsigned char>(b[i]));
                if (la != lb) return (la < lb) ? -1 : 1;
            }
            if (a.size() != b.size()) return (a.size() < b.size()) ? -1 : 1;
            if (a == b) return 0;
            // Case-insensitive equal but bytes differ: fall back to case-sensitive order to stay deterministic.
            return (a < b) ? -1 : 1;
        }

        // Default comparator: numeric when both sides fully parse, otherwise case-insensitive lexicographic.
        bool DefaultSortLess(const std::string& a, const std::string& b) {
            double va = 0.0, vb = 0.0;
            if (TryParseNumber(a, va) && TryParseNumber(b, vb))
                return va < vb;
            return CompareCaseInsensitive(a, b) < 0;
        }

        std::size_t Utf8CodeLen(unsigned char c) {
            if (c < 0x80u) return 1;
            if ((c & 0xE0u) == 0xC0u) return 2;
            if ((c & 0xF0u) == 0xE0u) return 3;
            if ((c & 0xF8u) == 0xF0u) return 4;
            return 1;
        }

        std::vector<std::string> WrapByWidth(FrameCollector& fc, const std::string& text,
            const FontDesc& font, float avail) {
            std::vector<std::string> lines;
            if (text.empty()) { lines.push_back(std::string()); return lines; }
            if (avail <= 0.0f) { lines.push_back(text); return lines; }

            std::string cur;
            std::size_t lastSpace = std::string::npos;

            for (std::size_t i = 0; i < text.size(); ) {
                const unsigned char b = static_cast<unsigned char>(text[i]);
                std::size_t len = Utf8CodeLen(b);
                if (i + len > text.size()) len = 1;

                if (b == '\n') {
                    lines.push_back(cur);
                    cur.clear();
                    lastSpace = std::string::npos;
                    ++i;
                    continue;
                }

                const std::string piece = text.substr(i, len);
                if (!cur.empty() && fc.MeasureText(cur + piece, font).width > avail) {
                    if (lastSpace != std::string::npos) {
                        lines.push_back(cur.substr(0, lastSpace));
                        cur.erase(0, lastSpace + 1);
                    } else {
                        lines.push_back(cur);
                        cur.clear();
                    }
                    lastSpace = cur.find_last_of(' ');
                }
                if (b == ' ') lastSpace = cur.size();
                cur += piece;
                i += len;
            }
            lines.push_back(cur);
            return lines;
        }

        class TableRow : public BoxWidget {
        public:
            explicit TableRow(std::vector<std::string> cells) : cells_(std::move(cells)) {}

            void SetColumnLayout(const std::vector<float>& colX) {
                colX_ = colX;
                wrapDirty_ = true;
                markStyled();
                RequestWindowRedraw();
            }
            void SetSelected(bool on) {
                if (selected_ == on) return;
                selected_ = on;
                markStyled();
                RequestWindowRedraw();
            }
            void SetRowHeight(float h) {
                if (rowH_ == h) return;
                rowH_ = h;
                markStyled();
                RequestWindowRedraw();
            }
            void SetCellWrap(bool on) {
                if (wrap_ == on) return;
                wrap_ = on;
                wrapDirty_ = true;
                markStyled();
                RequestWindowRedraw();
            }
            void SetRowColors(const Color4f& hover, const Color4f& sel) {
                hoverColor_ = hover;
                selColor_ = sel;
                markStyled();
                RequestWindowRedraw();
            }
            void SetRowStripe(bool on, const Color4f& c) {
                if (stripe_ == on && stripeColor_.r == c.r && stripeColor_.g == c.g
                    && stripeColor_.b == c.b && stripeColor_.a == c.a) return;
                stripe_ = on;
                stripeColor_ = c;
                markStyled();
                RequestWindowRedraw();
            }
            void SetGridColor(const Color4f& c) {
                gridColor_ = c;
                markStyled();
                RequestWindowRedraw();
            }
            void SetCellStyle(const FontDesc& font, const Color4f& color, float padX) {
                font_ = font;
                textColor_ = color;
                padX_ = padX;
                wrapDirty_ = true;
                markStyled();
                RequestWindowRedraw();
            }

            float hintWidth() const override {
                if (prefWidth() > 0.0f) return prefWidth();
                return colX_.empty() ? 0.0f : colX_.back();
            }
            float hintHeight() const override {
                if (prefHeight() > 0.0f) return prefHeight();
                return (wrap_ && wrappedH_ > 0.0f) ? wrappedH_ : rowH_;
            }

        protected:
            const BoxStyle& themeBox(const Theme&) const override {
                static const BoxStyle kEmpty{};
                return kEmpty;
            }

            void paintContent(FrameCollector& fc) const override {
                const float w = width();
                const float h = height();
                if (w <= 0.0f || h <= 0.0f) return;

                if (ReflowCells(fc)) {
                    const_cast<TableRow*>(this)->notifyLayoutInputChanged();
                    RequestWindowRedraw();
                }

                const Color4f bg = selected_ ? selColor_
                                 : (isHovered() ? hoverColor_
                                 : (stripe_ ? stripeColor_ : Color4f{ 0, 0, 0, 0 }));
                if (bg.a > 0.0f)
                    drawutil::PaintRoundedRect(fc, x(), y(), w, h, 0.0f, bg);

                const float lineH = fc.MeasureText("Ag", font_).height;

                for (std::size_t i = 0; i < cells_.size() && i + 1 < colX_.size(); ++i) {
                    const float cx = x() + colX_[i];

                    if (i < wrapped_.size() && !wrapped_[i].empty() && lineH > 0.0f) {
                        const std::vector<std::string>& lines = wrapped_[i];
                        float ty = y() + (h - static_cast<float>(lines.size()) * lineH) * 0.5f;
                        for (const std::string& ln : lines) {
                            if (!ln.empty()) {
                                const TextMetrics tm = fc.MeasureText(ln, font_);
                                fc.AddText(ln, font_, cx + padX_, ty + tm.ascent, textColor_);
                            }
                            ty += lineH;
                        }
                    }

                    if (i > 0 && gridColor_.a > 0.0f)
                        fc.AddRect(cx, y(), 1.0f, h, gridColor_);
                }

                if (gridColor_.a > 0.0f && !colX_.empty())
                    fc.AddRect(x() + colX_.back(), y(), 1.0f, h, gridColor_);
            }

            bool ReflowCells(FrameCollector& fc) const {
                if (!wrapDirty_) return false;
                wrapDirty_ = false;

                const float oldH = wrappedH_;
                wrapped_.assign(cells_.size(), std::vector<std::string>());

                const float lineH = fc.MeasureText("Ag", font_).height;
                std::size_t maxLines = 1;

                for (std::size_t i = 0; i < cells_.size() && i + 1 < colX_.size(); ++i) {
                    const std::string& s = cells_[i];
                    const float cw = colX_[i + 1] - colX_[i];
                    const float avail = std::max(0.0f, cw - padX_ * 2.0f);

                    std::vector<std::string> ls;
                    if (s.empty()) {
                        ls.push_back(std::string());
                    }
                    else if (wrap_) {
                        ls = WrapByWidth(fc, s, font_, avail);
                    }
                    else {
                        ls.push_back(fc.MeasureText(s, font_).width > avail
                            ? drawutil::EllipsizeToWidth(fc, s, font_, avail) : s);
                    }
                    maxLines = std::max(maxLines, ls.size());
                    wrapped_[i] = std::move(ls);
                }

                wrappedH_ = std::max(rowH_, static_cast<float>(maxLines) * lineH + kCellPadY * 2.0f);
                return wrappedH_ != oldH;
            }

        private:
            std::vector<std::string> cells_;
            std::vector<float>       colX_;
            bool    selected_ = false;
            float   rowH_ = 28.0f;
            float   padX_ = 8.0f;
            Color4f hoverColor_{ 0, 0, 0, 0 };
            Color4f selColor_{ 0, 0, 0, 0 };
            Color4f stripeColor_{ 0, 0, 0, 0 };
            bool    stripe_ = false;
            Color4f gridColor_{ 0, 0, 0, 0 };
            Color4f textColor_{ 0, 0, 0, 1 };
            FontDesc font_;

            bool    wrap_ = true;
            mutable bool  wrapDirty_ = true;
            mutable float wrappedH_ = 0.0f;
            mutable std::vector<std::vector<std::string>> wrapped_;
        };
    }

    TableView::TableView() {
        SetDirection(FlexDirection::Column);
        SetAlign(AlignItems::Stretch);
        SetPadding(0.0f, headerHeight_, 0.0f, 0.0f);
        SetFocusable(true);

        ScrollView body;
        body.SetScrollDirection(ScrollDirection::Vertical);
        body.SetAlign(AlignItems::Stretch);
        body.SetFlexGrow(1.0f);
        body_ = &AddChild(std::move(body));

        ApplyTheme(Themes::Light());
    }

    void TableView::SetColumns(std::vector<TableColumn> cols) {
        if (rejectIfMovedFrom(__func__)) return;
        cols_ = std::move(cols);
        colWidthsDirty_ = true;
        rebuildRows();
        RequestWindowRedraw();
    }

    void TableView::SetRows(std::vector<std::vector<std::string>> rows) {
        if (rejectIfMovedFrom(__func__)) return;
        cells_ = std::move(rows);
        rowUserData_.clear();
        colWidthsDirty_ = true;
        applySortOrder();
        rebuildRows();
        RequestWindowRedraw();
    }

    void TableView::Clear() {
        if (rejectIfMovedFrom(__func__)) return;
        cells_.clear();
        rowUserData_.clear();
        selected_ = -1;
        sortCol_ = -1;
        sortAsc_ = false;
        headerSortPressed_ = false;
        order_.clear();
        rebuildRows();
    }

    void TableView::SetColumnSortable(int col, bool sortable) {
        if (rejectIfMovedFrom(__func__)) return;
        if (col < 0) return;
        columnSortable_[col] = sortable;
        requestRedraw();
    }

    bool TableView::isColumnSortable(int col) const {
        if (col < 0 || static_cast<std::size_t>(col) >= cols_.size()) return false;
        auto it = columnSortable_.find(col);
        return (it == columnSortable_.end()) ? true : it->second;
    }

    void TableView::SetColumnComparator(int col,
        std::function<bool(const std::string&, const std::string&)> less) {
        if (rejectIfMovedFrom(__func__)) return;
        if (col < 0) return;
        if (less) comparators_[col] = std::move(less);
        else comparators_.erase(col);
        if (sortCol_ == col) reapplySortPreservingSelection(false);
    }

    void TableView::ClearColumnComparator(int col) {
        if (rejectIfMovedFrom(__func__)) return;
        const bool erased = comparators_.erase(col) > 0;
        if (erased && sortCol_ == col) reapplySortPreservingSelection(false);
    }

    void TableView::applySortOrder() {
        const std::size_t n = cells_.size();
        order_.resize(n);
        std::iota(order_.begin(), order_.end(), std::size_t{ 0 });
        if (sortCol_ < 0 || static_cast<std::size_t>(sortCol_) >= cols_.size()) return;

        const std::size_t col = static_cast<std::size_t>(sortCol_);
        const bool asc = sortAsc_;
        auto cmpIt = comparators_.find(sortCol_);
        const bool hasCustom = (cmpIt != comparators_.end()) && static_cast<bool>(cmpIt->second);
        const std::function<bool(const std::string&, const std::string&)> custom =
            hasCustom ? cmpIt->second : std::function<bool(const std::string&, const std::string&)>();

        std::stable_sort(order_.begin(), order_.end(), [&](std::size_t a, std::size_t b) {
            const std::vector<std::string>& ra = cells_[a];
            const std::vector<std::string>& rb = cells_[b];
            static const std::string kEmpty;
            const std::string& sa = (col < ra.size()) ? ra[col] : kEmpty;
            const std::string& sb = (col < rb.size()) ? rb[col] : kEmpty;
            if (hasCustom) return asc ? custom(sa, sb) : custom(sb, sa);
            return asc ? DefaultSortLess(sa, sb) : DefaultSortLess(sb, sa);
        });
    }

    std::size_t TableView::canonicalIndex(std::size_t displayIndex) const {
        return (displayIndex < order_.size()) ? order_[displayIndex] : displayIndex;
    }

    void TableView::reapplySortPreservingSelection(bool resetScroll) {
        int selCanon = -1;
        if (selected_ >= 0 && selected_ < static_cast<int>(order_.size()))
            selCanon = static_cast<int>(order_[static_cast<std::size_t>(selected_)]);

        applySortOrder();

        if (selCanon >= 0) {
            selected_ = -1;
            for (std::size_t i = 0; i < order_.size(); ++i) {
                if (static_cast<int>(order_[i]) == selCanon) {
                    selected_ = static_cast<int>(i);
                    break;
                }
            }
        }
        rebuildRows();
        if (resetScroll && body_) {
            body_->SetScrollY(0.0f);
            body_->Invalidate();
        }
        requestRedraw();
    }

    void TableView::SetRowUserData(std::vector<std::string> data) {
        if (rejectIfMovedFrom(__func__)) return;
        rowUserData_ = std::move(data);
        RequestWindowRedraw();
    }

    const std::string& TableView::rowUserData(int row) const {
        static const std::string kEmpty;
        if (row < 0 || static_cast<std::size_t>(row) >= cells_.size()) return kEmpty;
        const std::size_t canonical = canonicalIndex(static_cast<std::size_t>(row));
        return (canonical < rowUserData_.size()) ? rowUserData_[canonical] : kEmpty;
    }

    const std::vector<std::string>& TableView::rowAt(std::size_t index) const {
        static const std::vector<std::string> kEmpty;
        if (index >= cells_.size()) return kEmpty;
        return cells_[canonicalIndex(index)];
    }

    void TableView::rebuildRows() {
        if (!body_) return;

        body_->ClearChildren();
        rows_.clear();
        pressedRow_ = -1;

        const Color4f cellColor = cellTextStyle_.colors.get(WidgetState::Normal).text;

        int rowIndex = 0;
        for (std::size_t display = 0; display < cells_.size(); ++display) {
            const std::vector<std::string>& data = cells_[canonicalIndex(display)];
            TableRow row(data);
            row.SetRowHeight(rowHeight_);
            row.SetCellWrap(wrap_);
            row.SetColumnLayout(colX_);
            row.SetRowColors(rowHoverColor_, rowSelectedColor_);
            row.SetRowStripe((rowIndex & 1) != 0, rowStripeColor_);
            row.SetGridColor(gridColor_);
            row.SetCellStyle(cellTextStyle_.font, cellColor, cellPadX_);
            Widget& placed = body_->AddChild(std::move(row));
            rows_.push_back(&placed);
            ++rowIndex;
        }

        if (selected_ >= static_cast<int>(cells_.size())) selected_ = -1;
        syncRowSelection();

        body_->Invalidate();
        Invalidate();
        requestRedraw();
    }

    void TableView::resolveColumnWidths() {
        const std::size_t n = cols_.size();
        colX_.assign(n + 1, 0.0f);
        if (n == 0) return;

        Window* win = window();

        std::vector<float> w(n, 0.0f);
        float total = 0.0f;
        for (std::size_t i = 0; i < n; ++i) {
            float cur = cols_[i].width;
            if (cur <= 0.0f) {
                float maxW = 0.0f;
                if (win) {
                    maxW = win->MeasureText(cols_[i].title, headerTextStyle_.font).width;
                    for (const std::vector<std::string>& row : cells_) {
                        if (i < row.size())
                            maxW = std::max(maxW, win->MeasureText(row[i], cellTextStyle_.font).width);
                    }
                }
                cur = maxW + cellPadX_ * 2.0f;
                if (cur < kMinAutoColW) cur = kMinAutoColW;
            }
            w[i] = cur;
            total += cur;
        }

        if (wrap_) {
            const float avail = width();
            if (avail > 0.0f && total > avail) {
                for (std::size_t i = 0; i < n; ++i)
                    w[i] = std::max(kMinAutoColW, w[i] * avail / total);

                float sum = 0.0f;
                for (float v : w) sum += v;
                float over = sum - avail;
                for (int guard = 0; guard < 16 && over > 1.0f; ++guard) {
                    std::size_t widest = 0;
                    for (std::size_t i = 1; i < n; ++i) if (w[i] > w[widest]) widest = i;
                    if (w[widest] <= kMinAutoColW) break;
                    const float cut = std::min(over, w[widest] - kMinAutoColW);
                    w[widest] -= cut;
                    over -= cut;
                }
            }
        }

        float cx = 0.0f;
        for (std::size_t i = 0; i < n; ++i) {
            colX_[i] = cx;
            cx += w[i];
        }
        colX_[n] = cx;
    }

    void TableView::pushColumnLayout() {
        for (Widget* r : rows_) static_cast<TableRow*>(r)->SetColumnLayout(colX_);
        if (body_) body_->Invalidate();
    }

    void TableView::syncRowSelection() {
        const bool show = hasFocus();
        for (std::size_t i = 0; i < rows_.size(); ++i)
            static_cast<TableRow*>(rows_[i])->SetSelected(show && static_cast<int>(i) == selected_);
    }

    void TableView::OnFocusIn()  { syncRowSelection(); }
    void TableView::OnFocusOut() { syncRowSelection(); }

    void TableView::SetSelectedRow(int index) {
        if (rejectIfMovedFrom(__func__)) return;
        if (index < -1 || index >= static_cast<int>(cells_.size())) index = -1;
        if (index == selected_) return;
        selected_ = index;
        syncRowSelection();
        if (index >= 0) ensureVisible(index);
        requestRedraw();
        RequestWindowRedraw();
    }

    const std::vector<std::string>& TableView::selectedRowData() const {
        static const std::vector<std::string> kEmpty;
        if (selected_ < 0 || selected_ >= static_cast<int>(cells_.size())) return kEmpty;
        return cells_[canonicalIndex(static_cast<std::size_t>(selected_))];
    }

    void TableView::activateRow(int index) { selectByUser(index); }

    void TableView::selectByUser(int index) {
        if (index < 0 || index >= static_cast<int>(cells_.size())) return;
        if (index == selected_) {
            ensureVisible(index);
            return;
        }
        selected_ = index;
        syncRowSelection();
        ensureVisible(index);
        requestRedraw();
        notifyRowSelected(index);
    }

    void TableView::notifyRowSelected(int index) {
        WidgetHandle<TableView> self(*this);
        {
            auto cb = onRow_;
            if (cb) cb(*this, index);
        }
        if (!self) return;
        {
            auto cb = onRowSelf_;
            if (cb) cb(*self);
        }
    }

    void TableView::SetRowHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        if (h <= 0.0f) return;
        rowHeight_ = h;
        for (Widget* r : rows_) static_cast<TableRow*>(r)->SetRowHeight(h);
        if (body_) body_->Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TableView::SetCellWrap(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (wrap_ == on) return;
        wrap_ = on;
        for (Widget* r : rows_) static_cast<TableRow*>(r)->SetCellWrap(on);
        colWidthsDirty_ = true;
        if (body_) body_->Invalidate();
        Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TableView::SetHeaderHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        if (h <= 0.0f) return;
        headerHeight_ = h;
        SetPadding(0.0f, headerHeight_, 0.0f, 0.0f);
        Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TableView::SetCellPaddingX(float px) {
        if (rejectIfMovedFrom(__func__)) return;
        cellPadX_ = (px > 0.0f) ? px : 0.0f;
        colWidthsDirty_ = true;
        rebuildRows();
        RequestWindowRedraw();
    }

    void TableView::SetRowHoverColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        rowHoverColor_ = c;
        for (Widget* r : rows_)
            static_cast<TableRow*>(r)->SetRowColors(rowHoverColor_, rowSelectedColor_);
        requestRedraw();
        RequestWindowRedraw();
    }

    void TableView::SetRowSelectedColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        rowSelectedColor_ = c;
        for (Widget* r : rows_)
            static_cast<TableRow*>(r)->SetRowColors(rowHoverColor_, rowSelectedColor_);
        requestRedraw();
        RequestWindowRedraw();
    }

    void TableView::SetRowStripeColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        rowStripeColor_ = c;
        for (std::size_t i = 0; i < rows_.size(); ++i)
            static_cast<TableRow*>(rows_[i])->SetRowStripe((i & 1) != 0, rowStripeColor_);
        markStyled();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TableView::SetGridColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        gridColor_ = c;
        for (Widget* r : rows_) static_cast<TableRow*>(r)->SetGridColor(gridColor_);
        requestRedraw();
        RequestWindowRedraw();
    }

    float TableView::columnWidth(std::size_t index) const {
        if (index >= cols_.size()) return 0.0f;
        if (colX_.size() == cols_.size() + 1 && colX_[index + 1] > colX_[index])
            return colX_[index + 1] - colX_[index];
        return cols_[index].width;
    }

    void TableView::SetHeaderBackground(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        headerBackground_ = c;
        requestRedraw();
        RequestWindowRedraw();
    }

    void TableView::SetBackground(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        background_ = c;
        Panel::SetBackground(c);
        requestRedraw();
        RequestWindowRedraw();
    }

    void TableView::SetBorder(float width, const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        borderWidth_ = (width > 0.0f) ? width : 0.0f;
        borderColor_ = c;
        Panel::SetBorder(borderWidth_, borderColor_);
        requestRedraw();
        RequestWindowRedraw();
    }

    void TableView::ApplyTheme(const Theme& t) {
        rowHeight_ = (t.table.rowHeight > 0.0f) ? t.table.rowHeight : 28.0f;
        headerHeight_ = (t.table.headerHeight > 0.0f) ? t.table.headerHeight : 32.0f;
        cellPadX_ = (t.table.cellPaddingX > 0.0f) ? t.table.cellPaddingX : 8.0f;
        rowHoverColor_ = t.table.rowHoverColor;
        rowSelectedColor_ = t.table.rowSelectedColor;
        rowStripeColor_ = t.table.rowStripeColor;
        gridColor_ = t.table.gridColor;
        headerBackground_ = t.table.headerBackground;
        background_ = t.table.background;
        borderColor_ = t.table.borderColor;
        borderWidth_ = (t.table.borderWidth > 0.0f) ? t.table.borderWidth : 0.0f;
        focusColor_ = t.primary;
        headerTextStyle_ = t.table.header;
        cellTextStyle_ = t.table.cell;

        SetPadding(0.0f, headerHeight_, 0.0f, 0.0f);
        // Theme injection must not markStyled(): the constructor calls ApplyTheme(Light()) and any
        // markStyled() there makes attach-time injection skip this widget, so dark never applies.
        SetPanelStyleForTheme(background_, borderWidth_, borderColor_);

        colWidthsDirty_ = true;

        const Color4f cellColor = cellTextStyle_.colors.get(WidgetState::Normal).text;
        int rowIndex = 0;
        for (Widget* r : rows_) {
            auto* row = static_cast<TableRow*>(r);
            row->SetRowHeight(rowHeight_);
            row->SetCellWrap(wrap_);
            row->SetColumnLayout(colX_);
            row->SetRowColors(rowHoverColor_, rowSelectedColor_);
            row->SetRowStripe((rowIndex & 1) != 0, rowStripeColor_);
            row->SetGridColor(gridColor_);
            row->SetCellStyle(cellTextStyle_.font, cellColor, cellPadX_);
            ++rowIndex;
        }

        if (body_) body_->Invalidate();
        Invalidate();
    }

    bool TableView::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        const int n = static_cast<int>(cells_.size());
        if (n <= 0) return false;

        int target = selected_;
        switch (e.key) {
        case Key::DownArrow: target = (target < 0) ? 0 : target + 1; break;
        case Key::UpArrow:   target = (target < 0) ? n - 1 : target - 1; break;
        case Key::Home:      target = 0; break;
        case Key::End:       target = n - 1; break;
        default:
            return false;
        }

        selectByUser(std::clamp(target, 0, n - 1));
        e.accept();
        return true;
    }

    bool TableView::OnMousePress(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (e.button != MouseButton::Left) return false;

        // Header column boundary drag (internal boundaries between adjacent columns).
        if (!cols_.empty() && e.y >= y() && e.y < y() + headerHeight_) {
            if (colWidthsDirty_ || colX_.size() != cols_.size() + 1) {
                resolveColumnWidths();
                pushColumnLayout();
                colWidthsDirty_ = false;
            }
            const float kHitSlop = 4.0f;
            for (std::size_t b = 1; b < cols_.size() && b + 1 <= colX_.size(); ++b) {
                const float bx = x() + colX_[b];
                if (std::fabs(e.x - bx) <= kHitSlop) {
                    resizeBoundary_ = static_cast<int>(b);
                    resizeStartX_ = e.x;
                    resizeStartWidths_.assign(cols_.size(), 0.0f);
                    for (std::size_t j = 0; j < cols_.size(); ++j) {
                        const float w = colX_[j + 1] - colX_[j];
                        resizeStartWidths_[j] = w;
                        cols_[j].width = w;   // freeze current computed widths during drag
                    }
                    e.accept();
                    return true;
                }
            }

            // Header cell click: cycle Asc -> Desc -> None (when sorting is enabled and the column allows it).
            if (!sortingEnabled_) return false;
            const float relX = e.x - x();
            int col = -1;
            for (std::size_t i = 0; i + 1 < colX_.size(); ++i) {
                if (relX >= colX_[i] && relX < colX_[i + 1]) {
                    col = static_cast<int>(i);
                    break;
                }
            }
            if (col < 0 || !isColumnSortable(col)) return false;

            if (sortCol_ != col) {
                sortCol_ = col;
                sortAsc_ = true;
            } else if (sortAsc_) {
                sortAsc_ = false;
            } else {
                sortCol_ = -1;
                sortAsc_ = false;
            }
            reapplySortPreservingSelection(true);
            headerSortPressed_ = true;
            if (onSort_) {
                if (sortCol_ < 0) onSort_(*this, -1, false);
                else onSort_(*this, sortCol_, sortAsc_);
            }
            e.accept();
            return true;
        }

        const int i = rowAtPoint(e.x, e.y);
        if (i < 0) return false;
        pressedRow_ = i;
        e.accept();
        return true;
    }

    bool TableView::OnMouseMove(MouseEvent& e) {
        if (!isEnabled()) return false;
        if (resizeBoundary_ <= 0 || resizeStartWidths_.empty()) return false;

        const std::size_t right = static_cast<std::size_t>(resizeBoundary_);
        const std::size_t left = right - 1;
        if (right >= cols_.size() || left >= resizeStartWidths_.size()) return false;

        constexpr float kMinColW = 32.0f;
        const float dx = e.x - resizeStartX_;
        const float total = resizeStartWidths_[left] + resizeStartWidths_[right];
        const float lo = std::min(kMinColW, std::max(0.0f, total - kMinColW));
        const float hi = std::max(lo, total - std::min(kMinColW, total));
        const float newLeft = std::clamp(resizeStartWidths_[left] + dx, lo, hi);

        cols_[left].width = newLeft;
        cols_[right].width = total - newLeft;
        colWidthsDirty_ = true;
        resolveColumnWidths();
        pushColumnLayout();
        colWidthsDirty_ = false;
        requestRedraw();
        e.accept();
        return true;
    }

    bool TableView::OnMouseRelease(MouseEvent& e) {
        if (!isEnabled()) { pressedRow_ = -1; resizeBoundary_ = -1; return false; }
        if (resizeBoundary_ > 0) {
            resizeBoundary_ = -1;
            e.accept();
            return true;
        }
        if (headerSortPressed_) {
            headerSortPressed_ = false;
            e.accept();
            return true;
        }
        if (pressedRow_ < 0) return false;

        const int was = pressedRow_;
        pressedRow_ = -1;

        if (rowAtPoint(e.x, e.y) == was) selectByUser(was);
        e.accept();
        return true;
    }

    int TableView::rowAtPoint(float px, float py) const {
        float viewTop = 0.0f, viewH = 0.0f;
        if (body_) {
            viewTop = body_->y();
            viewH = body_->height();
            if (viewH <= 0.0f) return -1;
            if (py < viewTop || py >= viewTop + viewH) return -1;
        }

        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const Widget* r = rows_[i];
            const float w = r->width(), h = r->height();
            if (w <= 0.0f || h <= 0.0f) continue;
            if (px >= r->x() && px < r->x() + w && py >= r->y() && py < r->y() + h)
                return static_cast<int>(i);
        }
        return -1;
    }

    void TableView::ensureVisible(int index) {
        if (!body_ || index < 0 || index >= static_cast<int>(rows_.size())) return;

        const Widget* r = rows_[index];
        const float rh = r->height();
        if (rh <= 0.0f) return;

        // Rows are laid out in unscrolled content coordinates: the visible band is the
        // viewport top shifted by the current scroll offset.
        const float viewTop = body_->y() + body_->effectiveScrollY();
        const float viewH = body_->height();
        if (viewH <= 0.0f) return;

        const float top = r->y();
        const float bottom = top + rh;

        if (top < viewTop)
            body_->SetScrollY(body_->scrollY() - (viewTop - top));
        else if (bottom > viewTop + viewH)
            body_->SetScrollY(body_->scrollY() + (bottom - (viewTop + viewH)));
    }

    void TableView::Paint(FrameCollector& fc) const {
        if (colWidthsDirty_ || colResolveWidth_ != width()) {
            auto* self = const_cast<TableView*>(this);
            self->resolveColumnWidths();
            self->pushColumnLayout();
            self->colWidthsDirty_ = false;
            self->colResolveWidth_ = width();
        }

        Panel::Paint(fc);

        if (showsFocusRing(fc.GetTheme())) {
            const Theme& th = fc.GetTheme();
            drawutil::PaintBox(fc, x(), y(), width(), height(), 0.0f,
                               th.focusRing.width, FocusRingColor(th),
                               Color4f{ 0.0f, 0.0f, 0.0f, 0.0f });
        }

        const float w = width();
        const float hh = headerHeight_;
        if (w <= 0.0f || hh <= 0.0f) return;

        fc.PushClip(x(), y(), w, hh);

        drawutil::PaintRoundedRect(fc, x(), y(), w, hh, 0.0f, headerBackground_);

        const Color4f titleColor = headerTextStyle_.colors.get(WidgetState::Normal).text;
        for (std::size_t i = 0; i < cols_.size() && i + 1 < colX_.size(); ++i) {
            const float cx = x() + colX_[i];
            const float cw = colX_[i + 1] - colX_[i];

            const std::string& title = cols_[i].title;
            float titleWidth = 0.0f;
            if (!title.empty()) {
                TextMetrics tm = fc.MeasureText(title, headerTextStyle_.font);
                const float avail = std::max(0.0f, cw - cellPadX_ * 2.0f);
                std::string shown = title;
                if (tm.width > avail) {
                    shown = drawutil::EllipsizeToWidth(fc, title, headerTextStyle_.font, avail);
                    tm = fc.MeasureText(shown, headerTextStyle_.font);
                }
                titleWidth = tm.width;
                if (tm.width > 0.0f) {
                    const float ty = y() + (hh - tm.height) * 0.5f;
                    fc.AddText(shown, headerTextStyle_.font, cx + cellPadX_, ty + tm.ascent, titleColor);
                }
            }

            if (sortCol_ == static_cast<int>(i)) {
                // Solid 8x5 indicator 6px right of the title text, vertically centered in the header.
                const float ax = cx + cellPadX_ + titleWidth + kSortArrowGap;
                const float cy = y() + hh * 0.5f;
                const float top = cy - kSortArrowH * 0.5f;
                const float bot = cy + kSortArrowH * 0.5f;
                const float mid = ax + kSortArrowW * 0.5f;
                PlotVertex v[3];
                auto setV = [&](int k, float px, float py) {
                    v[k].x = px; v[k].y = py;
                    v[k].r = titleColor.r; v[k].g = titleColor.g;
                    v[k].b = titleColor.b; v[k].a = titleColor.a;
                };
                if (sortAsc_) {
                    setV(0, mid, top);
                    setV(1, ax, bot);
                    setV(2, ax + kSortArrowW, bot);
                } else {
                    setV(0, ax, top);
                    setV(1, ax + kSortArrowW, top);
                    setV(2, mid, bot);
                }
                fc.AddTriangles(v, 3);
            }

            if (i > 0 && gridColor_.a > 0.0f)
                fc.AddRect(cx, y(), 1.0f, hh, gridColor_);
        }

        fc.PopClip();

        if (gridColor_.a > 0.0f)
            fc.AddRect(x(), y() + hh - 1.0f, w, 1.0f, gridColor_);
    }

    void TableView::requestRedraw() {
        RequestWindowRedraw();
    }
}
