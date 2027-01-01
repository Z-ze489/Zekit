
#include "pch.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "include/ZeTreeView.h"
#include "ZeDrawUtil.h"
#include "include/ZeBoxWidget.h"
#include "include/ZeIndicator.h"
#include "include/ZeInputBox.h"
#include "include/Zekit.h"

#include "ZeFrameCollector.h"
#include "ZeIndicatorPaint.h"
#include "ZeRoundedRectShape.h"

namespace Kit {

    namespace {
        constexpr float kRowPadX = 4.0f;
        constexpr float kTextPadR = 6.0f;
        constexpr float kCheckSize = 16.0f;
        constexpr float kCheckGap = 6.0f;
        constexpr float kIconSize = 16.0f;
        constexpr float kIconGap = 6.0f;

        long long NowMs() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        class TreeRow : public BoxWidget {
        public:
            explicit TreeRow(std::string text) : text_(std::move(text)) {}

            void SetNodeInfo(int nodeId, int depth, bool hasChildren) {
                nodeId_ = nodeId;
                depth_ = depth;
                hasChildren_ = hasChildren;
                markStyled();
                RequestWindowRedraw();
            }
            void SetNodeState(bool expanded, bool selected) {
                if (expanded_ == expanded && selected_ == selected) return;
                expanded_ = expanded;
                selected_ = selected;
                markStyled();
                RequestWindowRedraw();
            }
            void SetLayout(float indentW, float indicatorW) {
                indentW_ = indentW;
                indicatorW_ = indicatorW;
                markStyled();
                RequestWindowRedraw();
            }
            void SetRowHeight(float h) {
                if (rowH_ == h) return;
                rowH_ = h;
                markStyled();
                RequestWindowRedraw();
            }
            void SetRowColors(const Color4f& hover, const Color4f& sel) {
                hoverColor_ = hover;
                selColor_ = sel;
                markStyled();
                RequestWindowRedraw();
            }
            void SetIndicatorColor(const Color4f& c) {
                indicatorColor_ = c;
                markStyled();
                RequestWindowRedraw();
            }
            void SetRowText(std::string text) {
                text_ = std::move(text);
                markStyled();
                RequestWindowRedraw();
            }
            void SetRowTextStyle(const FontDesc& font, const Color4f& color) {
                font_ = font;
                textColor_ = color;
                markStyled();
                RequestWindowRedraw();
            }
            void SetCheckable(bool on) {
                if (checkable_ == on) return;
                checkable_ = on;
                markStyled();
                RequestWindowRedraw();
            }
            void SetCheckState(int state) {
                if (checkState_ == state) return;
                checkState_ = state;
                markStyled();
                RequestWindowRedraw();
            }
            void SetCheckColors(const Color4f& accent, const Color4f& mark) {
                if (checkAccent_ == accent && checkMark_ == mark) return;
                checkAccent_ = accent;
                checkMark_ = mark;
                markStyled();
                RequestWindowRedraw();
            }
            void SetBackdropColor(const Color4f& c) {
                if (backdrop_ == c) return;
                backdrop_ = c;
                markStyled();
                RequestWindowRedraw();
            }
            void SetNodeIcon(IconGlyph g, const Color4f& color, float stroke) {
                if (icon_ == g && iconColor_ == color && iconStroke_ == stroke) return;
                icon_ = g;
                iconColor_ = color;
                iconStroke_ = stroke;
                markStyled();
                RequestWindowRedraw();
            }

            float hintWidth() const override {
                if (prefWidth() > 0.0f) return prefWidth();
                float w = 0.0f;
                if (Window* win = window())
                    w = win->MeasureText(text_, font_).width;
                const bool hasIcon = (icon_ != IconGlyph::None);
                const float lead = (checkable_ ? kCheckSize : 0.0f)
                    + (hasIcon ? (kIconSize + kIconGap) : 0.0f)
                    + (checkable_ && !hasIcon ? kCheckGap : 0.0f);
                return kRowPadX + static_cast<float>(depth_) * indentW_ + indicatorW_ + lead + w + kTextPadR;
            }
            float hintHeight() const override {
                if (prefHeight() > 0.0f) return prefHeight();
                return rowH_;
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

                const Color4f bg = selected_ ? selColor_
                                 : (isHovered() ? hoverColor_ : Color4f{ 0, 0, 0, 0 });
                if (bg.a > 0.0f)
                    drawutil::PaintRoundedRect(fc, x(), y(), w, h, 0.0f, bg);

                const float baseX = x() + kRowPadX + static_cast<float>(depth_) * indentW_;

                if (hasChildren_ && indicatorColor_.a > 0.0f) {
                    const float cx = baseX + indicatorW_ * 0.5f;
                    const float cy = y() + h * 0.5f;
                    const float s = 4.0f;
                    const float t = 1.0f;

                    fc.AddRect(cx - s, cy - t * 0.5f, s * 2.0f, t, indicatorColor_);
                    if (!expanded_)
                        fc.AddRect(cx - t * 0.5f, cy - s, t, s * 2.0f, indicatorColor_);
                }

                if (checkable_) {
                    const float cx = baseX + indicatorW_;
                    const float cy = y() + (h - kCheckSize) * 0.5f;
                    const CheckState st = static_cast<CheckState>(checkState_);
                    const bool filled = (st != CheckState::Unchecked);
                    Color4f rowBg = backdrop_;
                    const Color4f& tint = (selected_ && selColor_.a > 0.0f) ? selColor_
                        : ((isHovered() && hoverColor_.a > 0.0f) ? hoverColor_ : Color4f{ 0, 0, 0, 0 });
                    if (tint.a > 0.0f) {
                        rowBg.r = tint.r * tint.a + rowBg.r * (1.0f - tint.a);
                        rowBg.g = tint.g * tint.a + rowBg.g * (1.0f - tint.a);
                        rowBg.b = tint.b * tint.a + rowBg.b * (1.0f - tint.a);
                        rowBg.a = 1.0f;
                    }
                    const Color4f fill = filled ? checkAccent_ : rowBg;
                    const Color4f border = filled ? Color4f{ 0.0f, 0.0f, 0.0f, 0.0f } : indicatorColor_;
                    indicator::PaintContainer(fc, IndicatorShape::Square, cx, cy, kCheckSize,
                        fill, border, 1.5f);
                    if (st == CheckState::Checked)
                        indicator::PaintCheckMark(fc, CheckMark::Tick, cx, cy, kCheckSize, checkMark_);
                    else if (st == CheckState::Partial)
                        indicator::PaintBar(fc, cx, cy, kCheckSize, checkMark_);
                }

                const float afterCheckX = baseX + indicatorW_ + (checkable_ ? kCheckSize : 0.0f);
                const bool hasIcon = (icon_ != IconGlyph::None);
                if (hasIcon) {
                    DrawIconGlyph(fc, icon_, afterCheckX + kIconSize * 0.5f, y() + h * 0.5f,
                        kIconSize * 0.86f, iconStroke_, iconColor_);
                }

                if (!text_.empty()) {
                    const float tx = afterCheckX
                        + (hasIcon ? (kIconSize + kIconGap)
                                   : (checkable_ ? kCheckGap : 0.0f));
                    const float avail = std::max(0.0f, (x() + w) - tx - kTextPadR);
                    TextMetrics tm = fc.MeasureText(text_, font_);
                    std::string shown = text_;
                    if (tm.width > avail) {
                        shown = drawutil::EllipsizeToWidth(fc, text_, font_, avail);
                        tm = fc.MeasureText(shown, font_);
                    }
                    if (tm.width > 0.0f) {
                        const float ty = y() + (h - tm.height) * 0.5f;
                        fc.AddText(shown, font_, tx, ty + tm.ascent, textColor_);
                    }
                }
            }

        private:
            std::string text_;
            int   nodeId_ = -1;
            int   depth_ = 0;
            bool  hasChildren_ = false;
            bool  expanded_ = true;
            bool  selected_ = false;
            float rowH_ = 28.0f;
            float indentW_ = 18.0f;
            float indicatorW_ = 20.0f;
            Color4f hoverColor_{ 0, 0, 0, 0 };
            Color4f selColor_{ 0, 0, 0, 0 };
            Color4f indicatorColor_{ 0, 0, 0, 0 };
            Color4f textColor_{ 0, 0, 0, 1 };
            FontDesc font_;
            bool  checkable_ = false;
            int   checkState_ = 0;
            Color4f checkAccent_{ 0.15f, 0.39f, 0.92f, 1.0f };
            Color4f checkMark_{ 1.0f, 1.0f, 1.0f, 1.0f };
            Color4f backdrop_{ 1.0f, 1.0f, 1.0f, 1.0f };
            IconGlyph icon_ = IconGlyph::None;
            Color4f iconColor_{ 0.0f, 0.0f, 0.0f, 1.0f };
            float iconStroke_ = 1.6f;
        };

        class RenameEditor : public InputBox {
        public:
            using InputBox::InputBox;

            std::function<void()> onEscape;
            std::function<void()> onBlur;

            bool OnKeyPress(KeyEvent& e) override {
                if (e.key == Key::Escape) {
                    e.accept();
                    if (onEscape) onEscape();
                    return true;
                }
                // Block tree navigation / checkbox toggling while editing.
                if (e.key == Key::UpArrow || e.key == Key::DownArrow || e.key == Key::Space) {
                    e.accept();
                    return true;
                }
                return InputBox::OnKeyPress(e);
            }

            void OnFocusOut() override {
                InputBox::OnFocusOut();
                if (onBlur) onBlur();
            }
        };

        TreeRow* AsRow(Widget* w) { return static_cast<TreeRow*>(w); }
    }

    TreeView::TreeView() {
        SetScrollDirection(ScrollDirection::Vertical);
        SetAlign(AlignItems::Stretch);
        SetFocusable(true);
        ApplyTheme(Themes::Light());
    }

    int TreeView::AddRoot(std::string text) { return AddNode(-1, std::move(text)); }

    int TreeView::AddNode(int parentId, std::string text) {
        if (parentId < 0 || parentId >= static_cast<int>(nodes_.size())) parentId = -1;

        Node n;
        n.text = std::move(text);
        n.parent = parentId;
        n.depth = (parentId >= 0) ? nodes_[static_cast<std::size_t>(parentId)].depth + 1 : 0;
        n.expanded = true;
        nodes_.push_back(std::move(n));

        const int id = static_cast<int>(nodes_.size()) - 1;
        if (parentId >= 0) {
            nodes_[static_cast<std::size_t>(parentId)].hasChildren = true;
            nodes_[static_cast<std::size_t>(parentId)].children.push_back(id);
        } else {
            roots_.push_back(id);
        }

        // Row widgets are built lazily: rebuilding the whole tree on every AddNode is
        // O(n^2) for large trees. DoLayout / row accessors call ensureRows().
        rowsDirty_ = true;
        Invalidate();
        requestRedraw();
        return id;
    }

    void TreeView::Clear() {
        if (rejectIfMovedFrom(__func__)) return;
        renaming_ = false;
        renameNode_ = -1;
        editor_ = nullptr;
        editorRow_ = -1;
        lastClickNode_ = -1;
        nodes_.clear();
        roots_.clear();
        selected_ = -1;
        pressedRow_ = -1;
        clearDropState();
        rebuildRows();
        Invalidate();
        requestRedraw();
    }

    const std::string& TreeView::nodeText(int id) const {
        static const std::string kEmpty;
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return kEmpty;
        return nodes_[static_cast<std::size_t>(id)].text;
    }

    void TreeView::SetNodeText(int id, std::string text) {
        if (rejectIfMovedFrom(__func__)) return;
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return;
        ensureRows();
        nodes_[static_cast<std::size_t>(id)].text = std::move(text);

        AsRow(rows_[static_cast<std::size_t>(id)])->SetRowText(nodes_[static_cast<std::size_t>(id)].text);
        Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::SetNodeIcon(int id, IconGlyph g) {
        if (rejectIfMovedFrom(__func__)) return;
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return;
        ensureRows();
        Node& n = nodes_[static_cast<std::size_t>(id)];
        n.icon = g;
        AsRow(rows_[static_cast<std::size_t>(id)])->SetNodeIcon(
            g, n.iconColorSet ? n.iconColor : iconColor_, iconStroke_);
        Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    IconGlyph TreeView::nodeIcon(int id) const {
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return IconGlyph::None;
        return nodes_[static_cast<std::size_t>(id)].icon;
    }

    void TreeView::SetNodeIconColor(int id, Color4f c) {
        if (rejectIfMovedFrom(__func__)) return;
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return;
        ensureRows();
        Node& n = nodes_[static_cast<std::size_t>(id)];
        n.iconColorSet = true;
        n.iconColor = c;
        AsRow(rows_[static_cast<std::size_t>(id)])->SetNodeIcon(n.icon, c, iconStroke_);
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::ClearNodeIconColor(int id) {
        if (rejectIfMovedFrom(__func__)) return;
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return;
        ensureRows();
        Node& n = nodes_[static_cast<std::size_t>(id)];
        n.iconColorSet = false;
        AsRow(rows_[static_cast<std::size_t>(id)])->SetNodeIcon(
            n.icon, iconColor_, iconStroke_);
        requestRedraw();
        RequestWindowRedraw();
    }

    int TreeView::parentOf(int id) const {
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return -1;
        return nodes_[static_cast<std::size_t>(id)].parent;
    }

    int TreeView::childCount(int id) const {
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return 0;
        return static_cast<int>(nodes_[static_cast<std::size_t>(id)].children.size());
    }

    int TreeView::siblingIndex(int id) const {
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return -1;
        const int p = nodes_[static_cast<std::size_t>(id)].parent;
        const std::vector<int>& list = (p >= 0 && p < static_cast<int>(nodes_.size()))
            ? nodes_[static_cast<std::size_t>(p)].children : roots_;
        for (std::size_t i = 0; i < list.size(); ++i)
            if (list[i] == id) return static_cast<int>(i);
        return -1;
    }

    std::vector<int> TreeView::childNodes(int parentId) const {
        if (parentId < 0) return roots_;
        if (parentId >= static_cast<int>(nodes_.size())) return {};
        return nodes_[static_cast<std::size_t>(parentId)].children;
    }

    int TreeView::depthOf(int id) const {
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return -1;
        return nodes_[static_cast<std::size_t>(id)].depth;
    }

    void TreeView::SetExpanded(int id, bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return;
        if (nodes_[static_cast<std::size_t>(id)].expanded == on) return;
        nodes_[static_cast<std::size_t>(id)].expanded = on;
        refreshVisibility();
        requestRedraw();
        RequestWindowRedraw();
    }

    bool TreeView::isExpanded(int id) const {
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return false;
        return nodes_[static_cast<std::size_t>(id)].expanded;
    }

    void TreeView::ExpandAll() {
        for (Node& n : nodes_) n.expanded = true;
        refreshVisibility();
        requestRedraw();
    }

    void TreeView::CollapseAll() {
        for (Node& n : nodes_) n.expanded = false;
        refreshVisibility();
        requestRedraw();
    }

    bool TreeView::nodeVisible(int id) const {
        for (int p = nodes_[static_cast<std::size_t>(id)].parent; p >= 0;
             p = nodes_[static_cast<std::size_t>(p)].parent) {
            if (!nodes_[static_cast<std::size_t>(p)].expanded) return false;
        }
        return true;
    }

    void TreeView::refreshVisibility() {
        ensureRows();
        visible_.clear();
        std::vector<CheckState> states;
        computeCheckStates(states);
        for (std::size_t i = 0; i < nodes_.size() && i < rows_.size(); ++i) {
            if (!rows_[i]) continue;
            TreeRow* row = AsRow(rows_[i]);
            row->SetNodeState(nodes_[i].expanded, static_cast<int>(i) == selected_);
            row->SetCheckable(checkable_);
            row->SetCheckState(static_cast<int>(states[i]));
        }
        // Top-down walk: a node is visible when its parent is visible and expanded.
        struct Item { int id; bool visible; };
        std::vector<Item> stack;
        for (auto it = roots_.rbegin(); it != roots_.rend(); ++it)
            stack.push_back(Item{ *it, true });
        while (!stack.empty()) {
            const Item item = stack.back();
            stack.pop_back();
            const int id = item.id;
            if (id < 0 || id >= static_cast<int>(nodes_.size())) continue;
            if (static_cast<std::size_t>(id) < rows_.size() && rows_[static_cast<std::size_t>(id)])
                rows_[static_cast<std::size_t>(id)]->SetVisible(item.visible);
            if (item.visible) visible_.push_back(id);
            const bool childVis = item.visible && nodes_[static_cast<std::size_t>(id)].expanded;
            const auto& kids = nodes_[static_cast<std::size_t>(id)].children;
            for (auto it = kids.rbegin(); it != kids.rend(); ++it)
                stack.push_back(Item{ *it, childVis });
        }
        Invalidate();
    }

    void TreeView::syncRow(int id) {
        if (id < 0 || id >= static_cast<int>(rows_.size())) return;
        syncRow(id, nodeCheckState(id));
    }

    void TreeView::syncRow(int id, CheckState checkState) {
        if (id < 0 || id >= static_cast<int>(rows_.size())) return;
        if (!rows_[static_cast<std::size_t>(id)]) return;
        const Node& n = nodes_[static_cast<std::size_t>(id)];
        TreeRow* row = AsRow(rows_[static_cast<std::size_t>(id)]);
        row->SetNodeInfo(id, n.depth, n.hasChildren);
        row->SetNodeState(n.expanded, id == selected_);
        row->SetCheckable(checkable_);
        row->SetCheckState(static_cast<int>(checkState));
    }

    void TreeView::SetSelectedNode(int id) {
        if (rejectIfMovedFrom(__func__)) return;
        if (id < -1 || id >= static_cast<int>(nodes_.size())) id = -1;
        if (id == selected_) return;

        if (id >= 0) {
            for (int p = nodes_[static_cast<std::size_t>(id)].parent; p >= 0;
                 p = nodes_[static_cast<std::size_t>(p)].parent)
                nodes_[static_cast<std::size_t>(p)].expanded = true;
            refreshVisibility();
        }

        ensureRows();
        selected_ = id;
        {
            std::vector<CheckState> states;
            computeCheckStates(states);
            for (std::size_t i = 0; i < rows_.size(); ++i)
                syncRow(static_cast<int>(i), states[i]);
        }
        if (id >= 0) ensureVisible(id);
        requestRedraw();
        RequestWindowRedraw();
    }

    const std::string& TreeView::selectedText() const {
        static const std::string kEmpty;
        if (selected_ < 0 || selected_ >= static_cast<int>(nodes_.size())) return kEmpty;
        return nodes_[static_cast<std::size_t>(selected_)].text;
    }

    void TreeView::selectByUser(int id) {
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return;
        if (id == selected_) {
            ensureVisible(id);
            return;
        }
        ensureRows();
        selected_ = id;
        {
            std::vector<CheckState> states;
            computeCheckStates(states);
            for (std::size_t i = 0; i < rows_.size(); ++i)
                syncRow(static_cast<int>(i), states[i]);
        }
        ensureVisible(id);
        requestRedraw();

        WidgetHandle<TreeView> self(*this);
        {
            auto cb = onSel_;
            if (cb) cb(*this, id);
        }
        if (!self) return;
        {
            auto cb = onSelSelf_;
            if (cb) cb(*self);
        }
    }

    void TreeView::toggleByUser(int id) {
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return;
        Node& n = nodes_[static_cast<std::size_t>(id)];
        if (!n.hasChildren) return;

        n.expanded = !n.expanded;
        refreshVisibility();
        requestRedraw();

        WidgetHandle<TreeView> self(*this);
        {
            auto cb = onTog_;
            if (cb) cb(*this, id);
        }
        if (!self) return;
        {
            auto cb = onTogSelf_;
            if (cb) cb(*self);
        }
    }

    int TreeView::nodeAtPoint(float px, float py) const {
        ensureRows();
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const Widget* r = rows_[i];
            if (!r->isVisible()) continue;
            const float w = r->width(), h = r->height();
            if (w <= 0.0f || h <= 0.0f) continue;
            if (px >= r->x() && px < r->x() + w && py >= r->y() && py < r->y() + h)
                return static_cast<int>(i);
        }
        return -1;
    }

    bool TreeView::hitIndicator(float px, float py, int id) const {
        ensureRows();
        if (id < 0 || id >= static_cast<int>(rows_.size())) return false;
        const Widget* r = rows_[static_cast<std::size_t>(id)];
        if (!r->isVisible()) return false;

        const float baseX = r->x() + kRowPadX
            + static_cast<float>(nodes_[static_cast<std::size_t>(id)].depth) * indentW_;
        return px >= baseX && px < baseX + indicatorW_
            && py >= r->y() && py < r->y() + r->height();
    }

    void TreeView::ensureVisible(int id) {
        ensureRows();
        if (id < 0 || id >= static_cast<int>(rows_.size())) return;
        const Widget* r = rows_[static_cast<std::size_t>(id)];
        const float rh = r->height();
        if (rh <= 0.0f) return;

        // Rows are laid out in unscrolled content coordinates: the visible band is the
        // viewport top shifted by the current scroll offset.
        const float viewTop = y() + padding().top + effectiveScrollY();
        const float viewH = contentAvailableH();
        if (viewH <= 0.0f) return;

        const float top = r->y();
        const float bottom = top + rh;

        if (top < viewTop)
            SetScrollY(scrollY() - (viewTop - top));
        else if (bottom > viewTop + viewH)
            SetScrollY(scrollY() + (bottom - (viewTop + viewH)));
    }

    int TreeView::nextVisible(int id, int dir) const {
        ensureRows();
        const int n = static_cast<int>(visible_.size());
        if (n <= 0) return -1;

        int pos = -1;
        for (int i = 0; i < n; ++i)
            if (visible_[static_cast<std::size_t>(i)] == id) { pos = i; break; }

        if (pos < 0) return visible_[0];
        pos += dir;
        if (pos < 0) pos = 0;
        if (pos >= n) pos = n - 1;
        return visible_[static_cast<std::size_t>(pos)];
    }

    // -------------------------------------------------------------------
    // Checkboxes
    // -------------------------------------------------------------------

    void TreeView::SetCheckable(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (checkable_ == on) return;
        checkable_ = on;
        ensureRows();
        std::vector<CheckState> states;
        computeCheckStates(states);
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            TreeRow* row = AsRow(rows_[i]);
            row->SetCheckable(on);
            row->SetCheckState(static_cast<int>(states[i]));
        }
        Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::setSubtreeChecked(int id, bool checked) {
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return;
        std::vector<int> stack;
        stack.push_back(id);
        while (!stack.empty()) {
            const int cur = stack.back();
            stack.pop_back();
            if (cur < 0 || cur >= static_cast<int>(nodes_.size())) continue;
            Node& node = nodes_[static_cast<std::size_t>(cur)];
            node.checked = checked;
            for (int c : node.children) stack.push_back(c);
        }
    }

    void TreeView::SetNodeChecked(int id, bool checked, bool cascade) {
        if (rejectIfMovedFrom(__func__)) return;
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return;
        if (cascade)
            setSubtreeChecked(id, checked);
        else
            nodes_[static_cast<std::size_t>(id)].checked = checked;

        std::vector<CheckState> states;
        computeCheckStates(states);
        for (int p = parentOf(id); p >= 0; p = parentOf(p)) {
            const std::size_t pi = static_cast<std::size_t>(p);
            if (pi < states.size())
                nodes_[pi].checked = (states[pi] == CheckState::Checked);
        }

        ensureRows();
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            TreeRow* row = AsRow(rows_[i]);
            row->SetCheckable(checkable_);
            row->SetCheckState(static_cast<int>(states[i]));
        }
        requestRedraw();
        RequestWindowRedraw();
    }

    CheckState TreeView::nodeCheckState(int id) const {
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return CheckState::Unchecked;
        const Node& node = nodes_[static_cast<std::size_t>(id)];
        if (node.children.empty())
            return node.checked ? CheckState::Checked : CheckState::Unchecked;
        bool allChecked = true, allUnchecked = true;
        for (int c : node.children) {
            const CheckState cs = nodeCheckState(c);
            if (cs != CheckState::Checked) allChecked = false;
            if (cs != CheckState::Unchecked) allUnchecked = false;
        }
        if (allChecked) return CheckState::Checked;
        if (allUnchecked) return CheckState::Unchecked;
        return CheckState::Partial;
    }

    void TreeView::computeCheckStates(std::vector<CheckState>& out) const {
        const std::size_t n = nodes_.size();
        out.assign(n, CheckState::Unchecked);
        if (n == 0) return;
        // Iterative preorder over the displayed tree; reverse preorder puts children before parents
        // (node ids are not guaranteed to follow parent order after drag reordering).
        std::vector<int> order;
        order.reserve(n);
        std::vector<int> stack;
        for (auto it = roots_.rbegin(); it != roots_.rend(); ++it)
            if (*it >= 0 && static_cast<std::size_t>(*it) < n) stack.push_back(*it);
        while (!stack.empty()) {
            const int id = stack.back();
            stack.pop_back();
            order.push_back(id);
            const auto& kids = nodes_[static_cast<std::size_t>(id)].children;
            for (auto it = kids.rbegin(); it != kids.rend(); ++it)
                if (*it >= 0 && static_cast<std::size_t>(*it) < n) stack.push_back(*it);
        }
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            const std::size_t i = static_cast<std::size_t>(*it);
            const Node& node = nodes_[i];
            if (node.children.empty()) {
                out[i] = node.checked ? CheckState::Checked : CheckState::Unchecked;
                continue;
            }
            bool allChecked = true, allUnchecked = true;
            for (int c : node.children) {
                const std::size_t ci = static_cast<std::size_t>(c);
                if (ci >= n) continue;
                const CheckState cs = out[ci];
                if (cs != CheckState::Checked) allChecked = false;
                if (cs != CheckState::Unchecked) allUnchecked = false;
            }
            out[i] = allChecked ? CheckState::Checked
                : allUnchecked ? CheckState::Unchecked
                : CheckState::Partial;
        }
    }

    bool TreeView::isNodeChecked(int id) const {
        return nodeCheckState(id) == CheckState::Checked;
    }

    bool TreeView::hitCheckbox(float px, float py, int id) const {
        if (!checkable_) return false;
        ensureRows();
        if (id < 0 || id >= static_cast<int>(rows_.size())) return false;
        const Widget* r = rows_[static_cast<std::size_t>(id)];
        if (!r->isVisible()) return false;
        const float cx = r->x() + kRowPadX
            + static_cast<float>(nodes_[static_cast<std::size_t>(id)].depth) * indentW_ + indicatorW_;
        const float cy = r->y() + (r->height() - kCheckSize) * 0.5f;
        return px >= cx && px < cx + kCheckSize && py >= cy && py < cy + kCheckSize;
    }

    void TreeView::notifyChecked(int id, int state) {
        WidgetHandle<TreeView> self(*this);
        {
            auto cb = onChk_;
            if (cb) cb(*this, id, state);
        }
        if (!self) return;
        {
            auto cb = onChkSelf_;
            if (cb) cb(*self);
        }
    }

    void TreeView::notifyActivated(int id) {
        WidgetHandle<TreeView> self(*this);
        {
            auto cb = onAct_;
            if (cb) cb(*this, id);
        }
        if (!self) return;
        {
            auto cb = onActSelf_;
            if (cb) cb(*self);
        }
    }

    void TreeView::toggleCheckByUser(int id) {
        if (!checkable_) return;
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return;
        const bool next = nodeCheckState(id) != CheckState::Checked;
        SetNodeChecked(id, next, true);
        notifyChecked(id, static_cast<int>(nodeCheckState(id)));
    }

    // -------------------------------------------------------------------
    // Inline rename
    // -------------------------------------------------------------------

    void TreeView::SetRenamable(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (on && readOnly_) return;
        if (!on && renaming_) cancelRename();
        renamable_ = on;
    }

    void TreeView::SetReadOnly(bool ro) {
        if (rejectIfMovedFrom(__func__)) return;
        if (readOnly_ == ro) return;
        readOnly_ = ro;
        if (ro) {
            if (renaming_) cancelRename();
            renamable_ = false;
        }
    }

    void TreeView::destroyEditor() {
        if (editor_) {
            if (Widget* parent = editor_->parent())
                parent->DestroyWidget(*editor_);
            editor_ = nullptr;
            editorRow_ = -1;
        }
    }

    void TreeView::positionEditor() {
        if (!editor_) return;
        ensureRows();
        const int id = renameNode_;
        if (id < 0 || id >= static_cast<int>(rows_.size())) return;
        Widget* row = rows_[static_cast<std::size_t>(id)];
        if (!row) return;
        const Node& node = nodes_[static_cast<std::size_t>(id)];
        const float depth = static_cast<float>(node.depth);
        const bool hasIcon = (node.icon != IconGlyph::None);
        const float textX = row->x() + kRowPadX + depth * indentW_ + indicatorW_
            + (checkable_ ? kCheckSize : 0.0f)
            + (hasIcon ? (kIconSize + kIconGap)
                       : (checkable_ ? kCheckGap : 0.0f));
        const float ex = textX - 9.0f;
        const float ey = row->y() + 1.0f;
        const float ew = std::max(80.0f, (row->x() + row->width()) - ex - 4.0f);
        const float eh = std::max(20.0f, row->height() - 2.0f);
        editor_->SetPosition(ex, ey);
        editor_->SetSize(ew, eh);
    }

    void TreeView::BeginRename(int id) {
        if (!renamable_ || readOnly_) return;
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return;

        if (renaming_) cancelRename();
        destroyEditor();

        if (!nodeVisible(id)) {
            for (int p = nodes_[static_cast<std::size_t>(id)].parent; p >= 0;
                 p = nodes_[static_cast<std::size_t>(p)].parent)
                nodes_[static_cast<std::size_t>(p)].expanded = true;
            refreshVisibility();
        }
        Invalidate();
        EnsureLayout();
        ensureVisible(id);
        Invalidate();
        EnsureLayout();

        TreeRow* row = AsRow(rows_[static_cast<std::size_t>(id)]);
        RenameEditor ed("");
        ed.SetText(nodes_[static_cast<std::size_t>(id)].text);
        ed.SelectAll();
        auto& placed = row->AddWidgetUnchecked(std::move(ed));
        RenameEditor* edPtr = static_cast<RenameEditor*>(&placed);
        edPtr->SetOnReturn(std::function<void(const std::string&)>(
            [this](const std::string& s) { commitRename(s); }));
        edPtr->onEscape = [this] { cancelRename(); };
        edPtr->onBlur = [this] { onEditorBlur(); };
        edPtr->SetContentPadding(8.0f, 2.0f, 8.0f, 2.0f);
        edPtr->SetFontDesc(itemTextStyle_.font);

        editor_ = edPtr;
        editorRow_ = id;
        renaming_ = true;
        renameNode_ = id;
        renameOriginal_ = nodes_[static_cast<std::size_t>(id)].text;

        positionEditor();
        if (Window* w = window()) w->setFocusedWidget(editor_);
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::commitRename(const std::string& text) {
        if (!renaming_) return;
        const int id = renameNode_;
        const std::string old = renameOriginal_;
        renaming_ = false;
        renameNode_ = -1;
        lastClickNode_ = -1;

        const bool hadFocus = editor_ && editor_->hasFocus();
        if (editor_) editor_->SetVisible(false);

        const std::string finalText = text.empty() ? old : text;
        if (id >= 0 && id < static_cast<int>(nodes_.size())) {
            SetNodeText(id, finalText);
            if (onRenamed_) onRenamed_(*this, id, finalText);
        }
        if (hadFocus) {
            if (Window* w = window()) w->setFocusedWidget(this);
        }
    }

    void TreeView::cancelRename() {
        if (!renaming_) return;
        renaming_ = false;
        renameNode_ = -1;
        lastClickNode_ = -1;
        const bool hadFocus = editor_ && editor_->hasFocus();
        if (editor_) editor_->SetVisible(false);
        if (hadFocus) {
            if (Window* w = window()) w->setFocusedWidget(this);
        }
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::onEditorBlur() {
        if (!renaming_) return;
        const std::string text = editor_ ? editor_->Text() : renameOriginal_;
        commitRename(text);
    }

    bool TreeView::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        if (renaming_) return false;
        ensureRows();
        if (visible_.empty()) return false;

        if (e.key == Key::Enter) {
            if (selected_ < 0 || selected_ >= static_cast<int>(nodes_.size())
                || !nodeVisible(selected_)) return false;
            notifyActivated(selected_);
            e.accept();
            return true;
        }
        if (e.key == Key::F2) {
            if (!renamable_ || readOnly_) return false;
            if (selected_ < 0 || selected_ >= static_cast<int>(nodes_.size())
                || !nodeVisible(selected_)) return false;
            BeginRename(selected_);
            e.accept();
            return true;
        }
        if (e.key == Key::Space) {
            if (!checkable_) return false;
            if (selected_ < 0 || selected_ >= static_cast<int>(nodes_.size())
                || !nodeVisible(selected_)) return false;
            toggleCheckByUser(selected_);
            e.accept();
            return true;
        }

        const int cur = (selected_ >= 0) ? selected_ : visible_.front();
        switch (e.key) {
        case Key::DownArrow: selectByUser(nextVisible(cur, 1)); break;
        case Key::UpArrow:   selectByUser(nextVisible(cur, -1)); break;
        case Key::Home:      selectByUser(visible_.front()); break;
        case Key::End:       selectByUser(visible_.back()); break;

        case Key::RightArrow:
            if (nodes_[static_cast<std::size_t>(cur)].hasChildren
                && !nodes_[static_cast<std::size_t>(cur)].expanded)
                toggleByUser(cur);
            else
                selectByUser(nextVisible(cur, 1));
            break;

        case Key::LeftArrow:
            if (nodes_[static_cast<std::size_t>(cur)].hasChildren
                && nodes_[static_cast<std::size_t>(cur)].expanded)
                toggleByUser(cur);
            else if (const int p = nodes_[static_cast<std::size_t>(cur)].parent; p >= 0)
                selectByUser(p);
            break;

        default:
            return false;
        }

        e.accept();
        return true;
    }

    bool TreeView::OnMousePress(MouseEvent& e) {
        if (!isEnabled()) return false;
        ensureRows();
        if (ScrollView::OnMousePress(e)) return true;

        if (e.button != MouseButton::Left) return false;

        const int id = nodeAtPoint(e.x, e.y);
        if (id < 0) return false;

        if (nodes_[static_cast<std::size_t>(id)].hasChildren
            && hitIndicator(e.x, e.y, id)) {
            toggleByUser(id);
            e.accept();
            return true;
        }

        if (checkable_ && hitCheckbox(e.x, e.y, id)) {
            toggleCheckByUser(id);
            e.accept();
            return true;
        }

        const long long now = NowMs();
        const bool canRename = renamable_ && !readOnly_;
        const bool dbl = lastClickNode_ == id
            && (now - lastClickMs_) <= 400
            && std::fabs(e.x - lastClickX_) <= 4.0f
            && std::fabs(e.y - lastClickY_) <= 4.0f;
        lastClickMs_ = now;
        lastClickNode_ = id;
        lastClickX_ = e.x;
        lastClickY_ = e.y;

        if (dbl) {
            lastClickNode_ = -1;
            if (canRename) {
                if (id != selected_) selectByUser(id);
                BeginRename(id);
                e.accept();
                return true;
            }
            if (!readOnly_) {
                if (id != selected_) selectByUser(id);
                else ensureVisible(id);
                notifyActivated(id);
                e.accept();
                return true;
            }
            // Read-only: fall through to normal press/release selection, no activation.
        }

        pressedRow_ = id;
        e.accept();
        return true;
    }

    bool TreeView::OnMouseRelease(MouseEvent& e) {
        if (!isEnabled()) { pressedRow_ = -1; return ScrollView::OnMouseRelease(e); }
        if (pressedRow_ < 0) return ScrollView::OnMouseRelease(e);

        const int was = pressedRow_;
        pressedRow_ = -1;

        if (nodeAtPoint(e.x, e.y) == was) selectByUser(was);
        e.accept();
        return true;
    }

    void TreeView::Paint(FrameCollector& fc) const {
        drawutil::PaintBox(fc, x(), y(), width(), height(), radius_,
                           borderWidth_, borderColor_, background_);

        ScrollView::Paint(fc);

        if (showsFocusRing(fc.GetTheme())) {
            const Theme& th = fc.GetTheme();
            drawutil::PaintBox(fc, x(), y(), width(), height(), radius_,
                               th.focusRing.width, FocusRingColor(th),
                               Color4f{ 0.0f, 0.0f, 0.0f, 0.0f });
        }
    }

    void TreeView::SetRowHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        if (h <= 0.0f) return;
        rowHeight_ = h;
        if (!rowsDirty_) for (Widget* r : rows_) AsRow(r)->SetRowHeight(rowHeight_);
        Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::SetIndentWidth(float w) {
        if (rejectIfMovedFrom(__func__)) return;
        indentW_ = (w > 0.0f) ? w : 0.0f;
        if (!rowsDirty_) for (Widget* r : rows_) AsRow(r)->SetLayout(indentW_, indicatorW_);
        Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::SetIndicatorWidth(float w) {
        if (rejectIfMovedFrom(__func__)) return;
        indicatorW_ = (w > 0.0f) ? w : 0.0f;
        if (!rowsDirty_) for (Widget* r : rows_) AsRow(r)->SetLayout(indentW_, indicatorW_);
        Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::SetRowHoverColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        rowHoverColor_ = c;
        if (!rowsDirty_) for (Widget* r : rows_) AsRow(r)->SetRowColors(rowHoverColor_, rowSelectedColor_);
        markStyled();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::SetRowSelectedColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        rowSelectedColor_ = c;
        if (!rowsDirty_) for (Widget* r : rows_) AsRow(r)->SetRowColors(rowHoverColor_, rowSelectedColor_);
        markStyled();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::SetIndicatorColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        indicatorColor_ = c;
        if (!rowsDirty_) for (Widget* r : rows_) AsRow(r)->SetIndicatorColor(indicatorColor_);
        markStyled();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::SetBackground(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        background_ = c;
        if (!rowsDirty_) for (Widget* r : rows_) AsRow(r)->SetBackdropColor(background_);
        markStyled();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::SetBorder(float width, const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        borderWidth_ = (width > 0.0f) ? width : 0.0f;
        borderColor_ = c;
        SetPadding(borderWidth_, borderWidth_);
        markStyled();
        Invalidate();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::SetRadius(float r) {
        if (rejectIfMovedFrom(__func__)) return;
        radius_ = (r > 0.0f) ? r : 0.0f;
        markStyled();
        requestRedraw();
        RequestWindowRedraw();
    }

    void TreeView::ApplyTheme(const Theme& t) {
        rowHeight_ = (t.tree.rowHeight > 0.0f) ? t.tree.rowHeight : 28.0f;
        indentW_ = (t.tree.indentWidth > 0.0f) ? t.tree.indentWidth : 18.0f;
        indicatorW_ = (t.tree.indicatorWidth > 0.0f) ? t.tree.indicatorWidth : 20.0f;
        rowHoverColor_ = t.tree.rowHoverColor;
        rowSelectedColor_ = t.tree.rowSelectedColor;
        indicatorColor_ = t.tree.indicatorColor;
        itemTextStyle_ = t.tree.item;
        background_ = t.tree.background;
        borderColor_ = t.tree.borderColor;
        borderWidth_ = (t.tree.borderWidth > 0.0f) ? t.tree.borderWidth : 0.0f;
        radius_ = (t.tree.radius > 0.0f) ? t.tree.radius : 0.0f;
        focusColor_ = t.primary;
        checkMarkColor_ = t.onPrimary;
        iconColor_ = t.icon.color;
        iconStroke_ = (t.icon.stroke > 0.0f) ? t.icon.stroke : 1.6f;

        SetPadding(borderWidth_, borderWidth_);

        ensureRows();
        std::vector<CheckState> states;
        computeCheckStates(states);
        const Color4f textColor = itemTextStyle_.colors.get(WidgetState::Normal).text;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            auto* row = AsRow(rows_[i]);
            row->SetLayout(indentW_, indicatorW_);
            row->SetRowHeight(rowHeight_);
            row->SetRowColors(rowHoverColor_, rowSelectedColor_);
            row->SetIndicatorColor(indicatorColor_);
            row->SetRowTextStyle(itemTextStyle_.font, textColor);
            row->SetCheckColors(focusColor_, checkMarkColor_);
            row->SetBackdropColor(background_);
            const Node& node = nodes_[i];
            row->SetNodeIcon(node.icon,
                node.iconColorSet ? node.iconColor : iconColor_, iconStroke_);
            row->SetCheckState(static_cast<int>(states[i]));
        }
        Invalidate();
    }

    void TreeView::ensureRows() const {
        if (!rowsDirty_ && rows_.size() == nodes_.size()) return;
        const_cast<TreeView*>(this)->rebuildRows();
    }

    void TreeView::DoLayout() {
        ensureRows();
        ScrollView::DoLayout();
    }

    void TreeView::rebuildRows() {
        // Drop any inline rename editor; it is recreated on demand.
        renaming_ = false;
        renameNode_ = -1;
        editor_ = nullptr;
        editorRow_ = -1;

        ClearChildren();
        rows_.assign(nodes_.size(), nullptr);
        visible_.clear();
        pressedRow_ = -1;
        rowsDirty_ = false;

        std::vector<CheckState> states;
        computeCheckStates(states);
        const Color4f normalText = itemTextStyle_.colors.get(WidgetState::Normal).text;
        // Iterative preorder so deep trees do not overflow the call stack.
        std::vector<int> order;
        order.reserve(nodes_.size());
        std::vector<int> stack;
        for (auto it = roots_.rbegin(); it != roots_.rend(); ++it)
            stack.push_back(*it);
        while (!stack.empty()) {
            const int id = stack.back();
            stack.pop_back();
            if (id < 0 || id >= static_cast<int>(nodes_.size())) continue;
            order.push_back(id);
            const auto& kids = nodes_[static_cast<std::size_t>(id)].children;
            for (auto it = kids.rbegin(); it != kids.rend(); ++it) stack.push_back(*it);
        }
        for (int id : order) {
            const Node& node = nodes_[static_cast<std::size_t>(id)];
            TreeRow row(node.text);
            row.SetNodeInfo(id, node.depth, node.hasChildren);
            row.SetLayout(indentW_, indicatorW_);
            row.SetRowHeight(rowHeight_);
            row.SetRowColors(rowHoverColor_, rowSelectedColor_);
            row.SetIndicatorColor(indicatorColor_);
            row.SetRowTextStyle(itemTextStyle_.font, normalText);
            row.SetCheckable(checkable_);
            row.SetCheckColors(focusColor_, checkMarkColor_);
            row.SetBackdropColor(background_);
            row.SetNodeIcon(node.icon,
                node.iconColorSet ? node.iconColor : iconColor_, iconStroke_);
            row.SetNodeState(node.expanded, id == selected_);
            row.SetCheckState(static_cast<int>(states[static_cast<std::size_t>(id)]));
            Widget& placed = AddChild(std::move(row));
            rows_[static_cast<std::size_t>(id)] = &placed;
        }
        refreshVisibility();
        Invalidate();
        RequestWindowRedraw();
    }

    void TreeView::refreshDepths() {
        auto walk = [&](auto&& self, int id, int depth) -> void {
            if (id < 0 || id >= static_cast<int>(nodes_.size())) return;
            Node& n = nodes_[static_cast<std::size_t>(id)];
            n.depth = depth;
            n.hasChildren = !n.children.empty();
            for (int c : n.children) self(self, c, depth + 1);
        };
        for (int r : roots_) walk(walk, r, 0);
        for (Node& n : nodes_) n.hasChildren = !n.children.empty();
    }

    void TreeView::detachFromParent(int id) {
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return;
        const int p = nodes_[static_cast<std::size_t>(id)].parent;
        std::vector<int>& list = (p >= 0 && p < static_cast<int>(nodes_.size()))
            ? nodes_[static_cast<std::size_t>(p)].children : roots_;
        list.erase(std::remove(list.begin(), list.end(), id), list.end());
    }

    bool TreeView::isAncestorOrSelf(int ancestor, int id) const {
        if (ancestor < 0 || id < 0 || id >= static_cast<int>(nodes_.size())) return false;
        for (int p = id; p >= 0 && p < static_cast<int>(nodes_.size());
             p = nodes_[static_cast<std::size_t>(p)].parent) {
            if (p == ancestor) return true;
        }
        return false;
    }

    void TreeView::clearDropState() {
        dropValid_ = false;
        dropTargetNode_ = -1;
        dropMode_ = 0;
        dropNewParent_ = -1;
        dropNewIndex_ = -1;
        SetDropIndicator(DropIndicatorStyle::None);
    }

    // -------------------------------------------------------------------
    // Drag reorder / drop target
    // -------------------------------------------------------------------

    void TreeView::SetReorderEnabled(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (reorderEnabled_ == on) return;
        reorderEnabled_ = on;
        clearDropState();
        if (on) {
            SetDragEnabled(true);
            SetDropTypes({ "item" });
            SetDropIndicator(DropIndicator::NoneIndicator());
        } else {
            SetDragEnabled(false);
            SetDropEnabled(false);
        }
        requestRedraw();
    }

    void TreeView::notifyReorder(int nodeId, int newParent) {
        if (onReorder_) onReorder_(nodeId, newParent);
        if (selfOnReorder_) selfOnReorder_(*this, nodeId, newParent);
    }

    DragPayload TreeView::buildDragPayload(DragContext& ctx) {
        DragPayload p = Widget::buildDragPayload(ctx);
        if (!p.empty()) return p;
        if (!reorderEnabled_) return p;
        int id = (pressedRow_ >= 0) ? pressedRow_ : selected_;
        if (id < 0 || id >= static_cast<int>(nodes_.size())) return p;
        p.type = "item";
        p.text = nodes_[static_cast<std::size_t>(id)].text;
        p.itemIndices = { id };
        return p;
    }

    bool TreeView::allowDragStartAt(float x, float y) const {
        if (!reorderEnabled_) return true;
        if (hitsScrollBar(x, y)) return false;
        return nodeAtPoint(x, y) >= 0;
    }

    const Widget* TreeView::dragPreviewWidgetFor(const DragContext& ctx) const {
        if (reorderEnabled_ && !ctx.payload.itemIndices.empty()) {
            ensureRows();
            const int id = ctx.payload.itemIndices.front();
            if (id >= 0 && id < static_cast<int>(rows_.size()) && rows_[static_cast<std::size_t>(id)])
                return rows_[static_cast<std::size_t>(id)];
        }
        return this;
    }

    void TreeView::OnDragEnd(bool dropped) {
        (void)dropped;
        pressedRow_ = -1;
        clearDropState();
    }

    bool TreeView::updateReorderDrop(DragContext& ctx) {
        ensureRows();
        if (!reorderEnabled_ || ctx.source != this) {
            clearDropState();
            ctx.reject();
            return false;
        }
        if (ctx.payload.itemIndices.size() != 1) {
            clearDropState();
            ctx.reject();
            return false;
        }
        const int from = ctx.payload.itemIndices.front();
        if (from < 0 || from >= static_cast<int>(nodes_.size())) {
            clearDropState();
            ctx.reject();
            return false;
        }
        const int t = nodeAtPoint(ctx.x, ctx.y);
        if (t < 0 || t >= static_cast<int>(nodes_.size()) || t >= static_cast<int>(rows_.size())
            || !rows_[static_cast<std::size_t>(t)]) {
            clearDropState();
            ctx.reject();
            return false;
        }
        // Cannot drop a node onto itself or anywhere inside its own subtree (would create a cycle).
        if (isAncestorOrSelf(from, t)) {
            clearDropState();
            ctx.reject();
            return false;
        }
        const Widget* row = rows_[static_cast<std::size_t>(t)];
        if (!row || !row->isVisible() || row->height() <= 0.0f) {
            clearDropState();
            ctx.reject();
            return false;
        }
        const float ly = ctx.y - row->y();
        const float rh = row->height();
        int mode = 2; // 2 = into (child), 1 = before, 3 = after
        if (ly < rh * 0.25f) mode = 1;
        else if (ly > rh * 0.75f) mode = 3;

        int newParent = -1;
        int pos = 0;
        if (mode == 2) {
            newParent = t;
            pos = static_cast<int>(nodes_[static_cast<std::size_t>(t)].children.size());
        } else {
            newParent = nodes_[static_cast<std::size_t>(t)].parent;
            const std::vector<int>& list = (newParent >= 0)
                ? nodes_[static_cast<std::size_t>(newParent)].children : roots_;
            int idx = -1;
            for (std::size_t i = 0; i < list.size(); ++i)
                if (list[i] == t) { idx = static_cast<int>(i); break; }
            if (idx < 0) {
                clearDropState();
                ctx.reject();
                return false;
            }
            pos = (mode == 1) ? idx : idx + 1;
        }

        const int oldParent = nodes_[static_cast<std::size_t>(from)].parent;
        const int oldIndex = siblingIndex(from);
        if (newParent == oldParent && oldIndex >= 0 && oldIndex < pos)
            --pos;
        if (newParent == oldParent && pos == oldIndex) {
            // Dropping at the current position is a no-op: reject without changing data.
            clearDropState();
            ctx.reject();
            return false;
        }
        if (newParent == from || (newParent >= 0 && isAncestorOrSelf(from, newParent))) {
            clearDropState();
            ctx.reject();
            return false;
        }

        dropValid_ = true;
        dropTargetNode_ = t;
        dropMode_ = mode;
        dropNewParent_ = newParent;
        dropNewIndex_ = pos;

        const float thickness = 2.0f;
        const Color4f color = focusColor_.a > 0.0f
            ? focusColor_ : Color4f(0.15f, 0.39f, 0.92f, 0.95f);
        if (mode == 2) {
            SetDropIndicator(DropIndicator::HighlightRect(
                row->x() + 1.0f, row->y() + 1.0f,
                std::max(0.0f, row->width() - 2.0f),
                std::max(0.0f, row->height() - 2.0f), color, 2.0f));
        } else {
            const float indent = static_cast<float>(nodes_[static_cast<std::size_t>(t)].depth) * indentW_;
            const float lx = row->x() + kRowPadX + indent;
            const float lw = std::max(0.0f, (x() + width() - 4.0f) - lx);
            const float lyLine = (mode == 1) ? (row->y() - thickness * 0.5f)
                                             : (row->y() + row->height() - thickness * 0.5f);
            SetDropIndicator(DropIndicator::LineRect(lx, lyLine, lw, 0.0f, color, thickness, false));
        }
        ctx.effect = DropEffect::Move;
        ctx.accepted = true;
        return true;
    }

    bool TreeView::OnDragEnter(DragContext& ctx) {
        if (rejectIfMovedFrom(__func__)) return false;
        if (!isEnabled()) { ctx.reject(); return false; }
        return updateReorderDrop(ctx);
    }

    bool TreeView::OnDragOver(DragContext& ctx) {
        if (rejectIfMovedFrom(__func__)) return false;
        if (!isEnabled()) { ctx.reject(); return false; }
        return updateReorderDrop(ctx);
    }

    void TreeView::OnDragLeave(DragContext& ctx) {
        (void)ctx;
        clearDropState();
        requestRedraw();
    }

    bool TreeView::OnDrop(DragContext& ctx) {
        if (rejectIfMovedFrom(__func__)) return false;
        if (!reorderEnabled_ || ctx.source != this) {
            clearDropState();
            ctx.reject();
            return false;
        }
        if (!dropValid_ || ctx.payload.itemIndices.size() != 1) {
            clearDropState();
            ctx.reject();
            return false;
        }
        const int from = ctx.payload.itemIndices.front();
        if (from < 0 || from >= static_cast<int>(nodes_.size())) {
            clearDropState();
            ctx.reject();
            return false;
        }
        const int newParent = dropNewParent_;
        int pos = dropNewIndex_;
        const bool droppedInto = (dropMode_ == 2);
        detachFromParent(from);
        std::vector<int>& dest = (newParent >= 0)
            ? nodes_[static_cast<std::size_t>(newParent)].children : roots_;
        if (pos < 0) pos = 0;
        if (pos > static_cast<int>(dest.size())) pos = static_cast<int>(dest.size());
        dest.insert(dest.begin() + pos, from);
        nodes_[static_cast<std::size_t>(from)].parent = newParent;
        if (droppedInto && newParent >= 0)
            nodes_[static_cast<std::size_t>(newParent)].expanded = true;
        refreshDepths();
        clearDropState();
        selected_ = from;
        rebuildRows();
        ensureVisible(from);
        notifyReorder(from, newParent);
        requestRedraw();
        ctx.effect = DropEffect::Move;
        ctx.accepted = true;
        return true;
    }

    void TreeView::requestRedraw() {
        RequestWindowRedraw();
    }
}
