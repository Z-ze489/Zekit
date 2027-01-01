#include "pch.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "include/ZeMenuModal.h"
#include "ZeDrawUtil.h"
#include "include/Zekit.h"
#include "include/ZeOverlayWindow.h"

#include "ZeFrameCollector.h"
#include "ZeRoundedRectShape.h"
#include "ZeValueAnim.h"

namespace Kit {

    namespace {
        class MenuTabFilter : public EventFilter {
        public:
            explicit MenuTabFilter(MenuModal* owner) : owner_(owner) {}
            bool onKey(Window&, KeyEvent& e) override {
                if (e.type == EventType::KeyPress && e.key == Key::Tab
                    && owner_ && owner_->isOpen()) {
                    e.accept();
                    owner_->Close();
                    return true;
                }
                return false;
            }
        private:
            MenuModal* owner_ = nullptr;
        };

        constexpr float kMinMenuWidth  = 160.0f;
        constexpr float kFallbackRowH  = 30.0f;
        constexpr float kSepSlotH      = 9.0f;
        constexpr float kSepLineH      = 1.0f;
        constexpr float kSepInset      = 6.0f;
        constexpr float kMenuMargin    = 4.0f;
        constexpr float kItemTextPad   = 10.0f;
        constexpr float kShortcutGap   = 24.0f;
        constexpr float kItemRadius    = 4.0f;
        constexpr float kShadowPad     = 8.0f;
        constexpr float kItemLeadSlot  = 20.0f;   // check / icon leading slot
        constexpr float kSubmenuArrowW = 14.0f;   // right-side submenu chevron width
        constexpr float kScrollBarW    = 3.0f;
        constexpr int   kSubCloseDelayMs = 180;   // hover-leave delayed submenu close

        float BorderOf(const BoxStyle& box) {
            return std::max({ box.border.width[0], box.border.width[1],
                              box.border.width[2], box.border.width[3] });
        }
    }

    MenuModal::MenuModal() {
        ApplyTheme(Themes::Light());

        SetFocusable(true);
        SetCursor(Cursor::Pointer);
    }

    MenuModal::~MenuModal() = default;
    MenuModal::MenuModal(MenuModal&&) noexcept = default;

    void MenuModal::SetItems(std::vector<MenuItem> items) {
        if (rejectIfMovedFrom(__func__)) return;
        items_ = std::move(items);

        highlight_ = -1;
        hoverRow_ = -1;
        pressedItem_ = -1;
        pressedLevel_ = 0;
        rootScroll_ = 0.0f;
        subPath_.clear();
        subStates_.clear();
        activeLevel_ = 0;
        cancelSubClose();
        if (items_.empty()) open_ = false;

        syncNativePopup();
        requestRepaint();
        RequestWindowRedraw();
    }

    int MenuModal::AddItem(std::string text, std::string shortcut,
        MenuAction action) {
        MenuItem it;
        it.text = std::move(text);
        it.shortcut = std::move(shortcut);
        it.action = std::move(action);
        items_.push_back(std::move(it));
        requestRepaint();
        return static_cast<int>(items_.size()) - 1;
    }

    int MenuModal::AddSeparator() {
        MenuItem it;
        it.separator = true;
        items_.push_back(std::move(it));
        requestRepaint();
        return static_cast<int>(items_.size()) - 1;
    }

    void MenuModal::Clear() {
        if (rejectIfMovedFrom(__func__)) return;
        items_.clear();
        highlight_ = -1;
        hoverRow_ = -1;
        pressedItem_ = -1;
        pressedLevel_ = 0;
        rootScroll_ = 0.0f;
        subPath_.clear();
        subStates_.clear();
        activeLevel_ = 0;
        cancelSubClose();
        open_ = false;
        requestRepaint();
    }

    const MenuItem& MenuModal::itemAt(std::size_t index) const {
        static const MenuItem kEmpty;
        return index < items_.size() ? items_[index] : kEmpty;
    }

    void MenuModal::SetItemEnabled(std::size_t index, bool enabled) {
        if (rejectIfMovedFrom(__func__)) return;
        if (index >= items_.size() || items_[index].separator) return;
        items_[index].enabled = enabled;

        if (!enabled) {
            if (highlight_ == static_cast<int>(index)) highlight_ = -1;
            if (hoverRow_ == static_cast<int>(index)) hoverRow_ = -1;
            if (!subPath_.empty() && subPath_[0] == static_cast<int>(index))
                closeSubmenusTo(0);
        }
        requestRepaint();
        RequestWindowRedraw();
    }

    void MenuModal::SetItemChecked(std::size_t index, bool checked) {
        if (rejectIfMovedFrom(__func__)) return;
        if (index >= items_.size() || items_[index].separator) return;
        items_[index].checked = checked;
        requestRepaint();
        RequestWindowRedraw();
    }

    bool MenuModal::hasActivableItem() const {
        for (const MenuItem& it : items_)
            if (!it.separator) return true;
        return false;
    }

    void MenuModal::OpenAt(float x, float y) {
        if (open_ && anchorX_ == x && anchorY_ == y) return;
        if (!hasActivableItem()) return;

        if (!open_) {
            Window* w = window();
            prevFocus_ = w ? w->focusedWidget() : nullptr;
            if (prevFocus_ == this) prevFocus_ = nullptr;
            suppressFocusRestore_ = false;
            if (w) {
                if (!tabFilter_) tabFilter_ = std::make_unique<MenuTabFilter>(this);
                w->InstallEventFilter(*tabFilter_);
            }
        }

        open_ = true;
        BumpHitIndexEpoch();
        anchorX_ = x;
        anchorY_ = y;
        highlight_ = -1;
        hoverRow_ = -1;
        pressedItem_ = -1;
        pressedLevel_ = 0;
        rootScroll_ = 0.0f;
        subPath_.clear();
        subStates_.clear();
        activeLevel_ = 0;
        cancelSubClose();

        requestFocus();

        showNativePopup();

        requestRepaint();
    }

    void MenuModal::OpenAtCursor() {
        Window* w = window();
        if (!w) return;

        int mx = -1, my = -1;
        w->GetMousePosition(mx, my);
        if (mx < 0 || my < 0) return;

        OpenAt(static_cast<float>(mx), static_cast<float>(my));
    }

    void MenuModal::Close() {
        if (!open_) return;

        open_ = false;
        BumpHitIndexEpoch();
        highlight_ = -1;
        hoverRow_ = -1;
        pressedItem_ = -1;
        pressedLevel_ = 0;
        rootScroll_ = 0.0f;
        subPath_.clear();
        subStates_.clear();
        activeLevel_ = 0;
        cancelSubClose();

        hideNativePopup();

        Window* w = window();
        Widget* restore = prevFocus_;
        prevFocus_ = nullptr;
        const bool suppress = suppressFocusRestore_;
        suppressFocusRestore_ = false;
        if (!suppress && w && restore) {
            bool alive = false;
            w->VisitTree([&](Widget& node, int) { if (&node == restore) alive = true; });
            if (alive) w->setFocusedWidget(restore);
            else        clearFocus();
        }
        else {
            clearFocus();
        }

        requestRepaint();

        if (onClosed_) onClosed_(*this);
    }

    void MenuModal::SetOnItemSelected(ItemSelectedAction handler) {
        if (rejectIfMovedFrom(__func__)) return;
        onSelected_ = std::move(handler);
    }

    void MenuModal::SetOnItemSelected(SelfAction handler) {
        if (rejectIfMovedFrom(__func__)) return;
        onSelectedSelf_ = std::move(handler);
    }

    void MenuModal::SetOnClosed(SelfAction handler) {
        if (rejectIfMovedFrom(__func__)) return;
        onClosed_ = std::move(handler);
    }

    void MenuModal::notifyItemSelected(int index) {
        WidgetHandle<MenuModal> self(*this);
        {
            auto cb = onSelected_;
            if (cb) cb(*this, index);
        }
        if (!self) return;
        {
            auto cb = onSelectedSelf_;
            if (cb) cb(*self);
        }
    }

    void MenuModal::activateItemAt(int level, int index) {
        const std::vector<MenuItem>& its = levelItems(level);
        if (index < 0 || static_cast<std::size_t>(index) >= its.size()) return;
        const MenuItem& it = its[static_cast<std::size_t>(index)];
        if (it.separator || !it.enabled) return;

        MenuAction action = it.action;

        WidgetHandle<MenuModal> self(*this);
        Close();
        if (!self) return;
        action.invoke(*this);
        if (!self) return;
        notifyItemSelected(index);
    }

    void MenuModal::activateItem(int index) {
        activateItemAt(0, index);
    }

    void MenuModal::SetScrimEnabled(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
            scrimEnabled_ = on; requestRepaint();   RequestWindowRedraw();}    void MenuModal::SetMenuWidth(float w)    {
        if (rejectIfMovedFrom(__func__)) return;
            menuWidthOverride_ = (w > 0.0f) ? w : 0.0f; requestRepaint();   RequestWindowRedraw();}
    void MenuModal::SetItemHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        itemHeightOverride_ = (h > 0.0f) ? h : 0.0f;
        requestRepaint();
        RequestWindowRedraw();
    }

    void MenuModal::SetItemHoverColor(const Color4f& c)  {
        if (rejectIfMovedFrom(__func__)) return;
            itemHoverColor_ = c; requestRepaint();   RequestWindowRedraw();}    void MenuModal::SetSeparatorColor(const Color4f& c)  {
        if (rejectIfMovedFrom(__func__)) return;
            separatorColor_ = c; requestRepaint();   RequestWindowRedraw();}    void MenuModal::SetScrimColor(const Color4f& c)      {
        if (rejectIfMovedFrom(__func__)) return;
            scrimColor_ = c; requestRepaint();   RequestWindowRedraw();}
    float MenuModal::resolvedItemHeight() const {
        if (itemHeightOverride_ > 0.0f) return itemHeightOverride_;
        return themeItemHeight_ > 0.0f ? themeItemHeight_ : kFallbackRowH;
    }

    float MenuModal::rowHeightOf(const MenuItem& item) const {
        return item.separator ? (kSepSlotH + kSepLineH) : resolvedItemHeight();
    }

    float MenuModal::rowHeight(std::size_t index) const {
        if (index >= items_.size()) return 0.0f;
        return rowHeightOf(items_[index]);
    }

    float MenuModal::rowOffsetOf(const std::vector<MenuItem>& items, int index) const {
        float h = 0.0f;
        const int n = std::min(index, static_cast<int>(items.size()));
        for (int i = 0; i < n; ++i) h += rowHeightOf(items[static_cast<std::size_t>(i)]);
        return h;
    }

    const std::vector<MenuItem>& MenuModal::levelItems(int level) const {
        static const std::vector<MenuItem> kEmpty;
        const std::vector<MenuItem>* cur = &items_;
        for (int l = 0; l < level; ++l) {
            if (l >= static_cast<int>(subPath_.size())) return kEmpty;
            const int idx = subPath_[static_cast<std::size_t>(l)];
            if (idx < 0 || idx >= static_cast<int>(cur->size())) return kEmpty;
            cur = &(*cur)[static_cast<std::size_t>(idx)].children;
        }
        return *cur;
    }

    float MenuModal::resolvedMenuWidthFor(const std::vector<MenuItem>& items) const {
        if (menuWidthOverride_ > 0.0f) return menuWidthOverride_;

        const float bt = BorderOf(panelBox_);
        float contentW = 0.0f;
        if (window()) {
            auto* mw = const_cast<Window*>(window());
            for (const MenuItem& it : items) {
                if (it.separator) continue;
                float w = kItemTextPad * 2.0f;
                if (it.checked || !it.icon.empty()) w += kItemLeadSlot;
                if (!it.text.empty())
                    w += mw->MeasureText(it.text, itemTextStyle_.font).width;
                if (!it.shortcut.empty())
                    w += kShortcutGap + mw->MeasureText(it.shortcut, shortcutTextStyle_.font).width;
                if (!it.children.empty()) w += kSubmenuArrowW;
                contentW = std::max(contentW, w);
            }
        }
        float w = contentW + panelBox_.padding.left + panelBox_.padding.right + bt * 2.0f;
        return std::max(w, kMinMenuWidth);
    }

    float MenuModal::resolvedMenuWidth() const {
        return resolvedMenuWidthFor(items_);
    }

    float MenuModal::hintWidth() const {
        if (prefWidth() > 0.0f) return prefWidth();
        return 0.0f;
    }

    float MenuModal::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();
        return 0.0f;
    }

    int MenuModal::hoverOf(int level) const {
        if (level == 0) return hoverRow_;
        if (level >= 1 && level - 1 < static_cast<int>(subStates_.size()))
            return subStates_[static_cast<std::size_t>(level - 1)].hover;
        return -1;
    }

    void MenuModal::setHoverOf(int level, int value) {
        if (level == 0) { hoverRow_ = value; return; }
        if (level >= 1 && level - 1 < static_cast<int>(subStates_.size()))
            subStates_[static_cast<std::size_t>(level - 1)].hover = value;
    }

    int MenuModal::highlightOf(int level) const {
        if (level == 0) return highlight_;
        if (level >= 1 && level - 1 < static_cast<int>(subStates_.size()))
            return subStates_[static_cast<std::size_t>(level - 1)].highlight;
        return -1;
    }

    void MenuModal::setHighlightOf(int level, int value) {
        if (level == 0) { highlight_ = value; return; }
        if (level >= 1 && level - 1 < static_cast<int>(subStates_.size()))
            subStates_[static_cast<std::size_t>(level - 1)].highlight = value;
    }

    float MenuModal::scrollOf(int level) const {
        if (level == 0) return rootScroll_;
        if (level >= 1 && level - 1 < static_cast<int>(subStates_.size()))
            return subStates_[static_cast<std::size_t>(level - 1)].scroll;
        return 0.0f;
    }

    void MenuModal::setScrollOf(int level, float value) {
        if (level == 0) { rootScroll_ = value; return; }
        if (level >= 1 && level - 1 < static_cast<int>(subStates_.size()))
            subStates_[static_cast<std::size_t>(level - 1)].scroll = value;
    }

    MenuModal::MenuGeom MenuModal::computeMenu() const {
        MenuGeom g;
        if (!open_ || items_.empty()) return g;

        const float bt = BorderOf(panelBox_);
        const float chromeH = bt * 2.0f + panelBox_.padding.top + panelBox_.padding.bottom;

        Window* w = window();
        float winW = 0.0f, winH = 0.0f;
        if (w) {
            winW = static_cast<float>(w->width());
            winH = static_cast<float>(w->height());
        }
        const float maxPanelH = (winH > 0.0f)
            ? std::max(1.0f, winH - kMenuMargin * 2.0f)
            : 1.0e9f;

        const int depth = static_cast<int>(subPath_.size());
        for (int level = 0; level <= depth; ++level) {
            const std::vector<MenuItem>& its = levelItems(level);
            if (its.empty()) break;

            PanelGeom pg;
            pg.items = &its;
            pg.rowH = resolvedItemHeight();
            pg.contentH = 0.0f;
            for (const MenuItem& it : its) pg.contentH += rowHeightOf(it);

            const float naturalH = chromeH + pg.contentH;
            pg.scrollable = (winH > 0.0f && naturalH > maxPanelH + 0.5f);
            pg.h = pg.scrollable ? maxPanelH : naturalH;

            float ww = resolvedMenuWidthFor(its);
            if (winW > 0.0f)
                ww = std::min(ww, std::max(40.0f, winW - kMenuMargin * 2.0f));
            pg.w = ww;
            pg.viewH = std::max(0.0f, pg.h - chromeH);
            const float maxScroll = std::max(0.0f, pg.contentH - pg.viewH);
            pg.scroll = std::max(0.0f, std::min(scrollOf(level), maxScroll));

            if (level == 0) {
                float x = anchorX_;
                float y = anchorY_;
                if (winW > 0.0f) {
                    x = std::max(kMenuMargin,
                        std::min(x, std::max(kMenuMargin, winW - kMenuMargin - pg.w)));
                }
                if (winH > 0.0f) {
                    const float bottom = winH - kMenuMargin;
                    if (!pg.scrollable) {
                        if (y + pg.h > bottom) {
                            if (anchorY_ - pg.h >= kMenuMargin) y = anchorY_ - pg.h; // flip above anchor
                            else y = bottom - pg.h;
                        }
                        y = std::max(kMenuMargin, y);
                    } else {
                        y = std::max(kMenuMargin,
                            std::min(anchorY_, std::max(kMenuMargin, bottom - pg.h)));
                    }
                }
                pg.x = x;
                pg.y = y;
            } else {
                const PanelGeom& par = g.panels.back();
                if (!par.valid || !par.items) break;
                const int parentIdx = subPath_[static_cast<std::size_t>(level - 1)];
                const std::vector<MenuItem>& parItems = *par.items;
                if (parentIdx < 0 || parentIdx >= static_cast<int>(parItems.size())) break;

                const float rowTopRel = rowOffsetOf(parItems, parentIdx);
                const float rowH = rowHeightOf(parItems[static_cast<std::size_t>(parentIdx)]);
                const float rowTop = par.listTop + rowTopRel - par.scroll;

                float x = par.x + par.w;   // to the right, no occlusion of parent
                if (winW > 0.0f && x + pg.w > winW - kMenuMargin) {
                    const float leftX = par.x - pg.w;   // flip to left side
                    if (leftX >= kMenuMargin) x = leftX;
                    else x = std::max(kMenuMargin, winW - kMenuMargin - pg.w);
                }
                if (winW > 0.0f) {
                    x = std::max(kMenuMargin,
                        std::min(x, std::max(kMenuMargin, winW - kMenuMargin - pg.w)));
                }

                float y = rowTop;
                if (winH > 0.0f) {
                    const float bottom = winH - kMenuMargin;
                    if (!pg.scrollable) {
                        if (y + pg.h > bottom) {
                            const float alt = rowTop + rowH - pg.h;
                            if (alt >= kMenuMargin) y = alt;
                            else y = bottom - pg.h;
                        }
                        y = std::max(kMenuMargin, y);
                    } else {
                        y = std::max(kMenuMargin,
                            std::min(y, std::max(kMenuMargin, bottom - pg.h)));
                    }
                }
                pg.x = x;
                pg.y = y;
            }

            pg.listTop = pg.y + bt + panelBox_.padding.top;
            pg.valid = true;
            g.panels.push_back(pg);
        }
        if (!g.panels.empty()) g.valid = true;
        return g;
    }

    int MenuModal::panelAtPoint(const MenuGeom& g, float px, float py) const {
        for (int l = static_cast<int>(g.panels.size()) - 1; l >= 0; --l) {
            const PanelGeom& pg = g.panels[static_cast<std::size_t>(l)];
            if (px >= pg.x && px < pg.x + pg.w && py >= pg.y && py < pg.y + pg.h)
                return l;
        }
        return -1;
    }

    int MenuModal::itemAtLevel(int level, float px, float py) const {
        if (!open_ || items_.empty()) return -1;
        const MenuGeom g = computeMenu();
        if (!g.valid || level < 0 || level >= static_cast<int>(g.panels.size())) return -1;
        const PanelGeom& pg = g.panels[static_cast<std::size_t>(level)];
        if (!pg.valid || !pg.items) return -1;

        if (px < pg.x || px >= pg.x + pg.w) return -1;
        if (py < pg.y || py >= pg.y + pg.h) return -1;

        const float bt = BorderOf(panelBox_);
        const float ix = pg.x + bt + panelBox_.padding.left;
        const float iw = pg.w - 2.0f * bt - panelBox_.padding.left - panelBox_.padding.right;
        if (px < ix || px >= ix + iw) return -1;
        if (py < pg.listTop || py >= pg.listTop + pg.viewH) return -1;

        const float ly = py - pg.listTop + pg.scroll;
        const std::vector<MenuItem>& its = *pg.items;
        float y = 0.0f;
        for (std::size_t i = 0; i < its.size(); ++i) {
            const float rh = rowHeightOf(its[i]);
            if (ly >= y && ly < y + rh) {
                if (its[i].separator) return -1;
                return static_cast<int>(i);
            }
            y += rh;
        }
        return -1;
    }

    int MenuModal::itemAtPoint(float px, float py) const {
        return itemAtLevel(0, px, py);
    }

    int MenuModal::firstEnabledIn(const std::vector<MenuItem>& items) const {
        for (std::size_t i = 0; i < items.size(); ++i)
            if (!items[i].separator && items[i].enabled) return static_cast<int>(i);
        return -1;
    }

    int MenuModal::firstEnabled() const {
        return firstEnabledIn(items_);
    }

    int MenuModal::nextEnabledIn(const std::vector<MenuItem>& items, int from, int dir) const {
        const int n = static_cast<int>(items.size());
        if (n <= 0) return -1;

        int i = from;
        for (int step = 0; step < n; ++step) {
            i += dir;
            if (i < 0) i = n - 1;
            if (i >= n) i = 0;
            const MenuItem& it = items[static_cast<std::size_t>(i)];
            if (!it.separator && it.enabled) return i;
        }
        return -1;
    }

    int MenuModal::nextEnabled(int from, int dir) const {
        return nextEnabledIn(items_, from, dir);
    }

    void MenuModal::openSubmenuFrom(int parentLevel, int itemIndex) {
        if (parentLevel < 0 || parentLevel > static_cast<int>(subPath_.size())) return;
        const std::vector<MenuItem>& its = levelItems(parentLevel);
        if (itemIndex < 0 || itemIndex >= static_cast<int>(its.size())) return;
        const MenuItem& it = its[static_cast<std::size_t>(itemIndex)];
        if (!it.enabled || it.children.empty()) return;

        if (parentLevel < static_cast<int>(subPath_.size())
            && subPath_[static_cast<std::size_t>(parentLevel)] == itemIndex) {
            cancelSubClose();
            activeLevel_ = parentLevel + 1;
            return;
        }

        if (static_cast<int>(subPath_.size()) > parentLevel) {
            subPath_.resize(static_cast<std::size_t>(parentLevel));
            subStates_.resize(static_cast<std::size_t>(parentLevel));
        }
        subPath_.push_back(itemIndex);
        subStates_.push_back(LevelState{});
        activeLevel_ = parentLevel + 1;
        cancelSubClose();
        syncNativePopup();
        requestRepaint();
    }

    void MenuModal::closeSubmenusTo(int keep) {
        keep = std::max(0, std::min(keep, static_cast<int>(subPath_.size())));
        if (static_cast<int>(subPath_.size()) <= keep) return;

        subPath_.resize(static_cast<std::size_t>(keep));
        subStates_.resize(static_cast<std::size_t>(keep));
        if (activeLevel_ > keep) activeLevel_ = keep;
        syncNativePopup();
        requestRepaint();
    }

    void MenuModal::scheduleSubClose(int keep) {
        keep = std::max(0, std::min(keep, static_cast<int>(subPath_.size())));
        if (static_cast<int>(subPath_.size()) <= keep) {
            cancelSubClose();
            return;
        }
        subCloseKeep_ = keep;
        subCloseAtMs_ = detail::NowMs() + kSubCloseDelayMs;
        if (Window* w = window()) w->RequestFrameWake(kSubCloseDelayMs);
    }

    void MenuModal::cancelSubClose() {
        subCloseAtMs_ = 0;
        subCloseKeep_ = -1;
    }

    void MenuModal::stepDelayedClose() {
        if (subCloseKeep_ < 0) return;
        const long long now = detail::NowMs();
        if (now < subCloseAtMs_) {
            if (Window* w = window()) {
                const long long remain = subCloseAtMs_ - now;
                w->RequestFrameWake(static_cast<int>(std::max<long long>(1, remain)));
            }
            return;
        }
        const int keep = subCloseKeep_;
        subCloseAtMs_ = 0;
        subCloseKeep_ = -1;
        closeSubmenusTo(keep);
    }

    void MenuModal::ensureVisible(int level, int index) {
        if (level < 0 || index < 0) return;
        const MenuGeom g = computeMenu();
        if (!g.valid || level >= static_cast<int>(g.panels.size())) return;
        const PanelGeom& pg = g.panels[static_cast<std::size_t>(level)];
        if (!pg.scrollable || !pg.items) return;
        const std::vector<MenuItem>& its = *pg.items;
        if (index >= static_cast<int>(its.size())) return;

        const float top = rowOffsetOf(its, index);
        const float bottom = top + rowHeightOf(its[static_cast<std::size_t>(index)]);
        const float maxScroll = std::max(0.0f, pg.contentH - pg.viewH);
        float s = scrollOf(level);
        if (top < s) s = top;
        else if (bottom > s + pg.viewH) s = bottom - pg.viewH;
        s = std::max(0.0f, std::min(s, maxScroll));
        if (s != scrollOf(level)) {
            setScrollOf(level, s);
            syncNativePopup();
            requestRepaint();
        }
    }

    bool MenuModal::panelRect(int level, float& x, float& y, float& w, float& h) const {
        const MenuGeom g = computeMenu();
        if (!g.valid || level < 0 || level >= static_cast<int>(g.panels.size())) return false;
        const PanelGeom& pg = g.panels[static_cast<std::size_t>(level)];
        x = pg.x; y = pg.y; w = pg.w; h = pg.h;
        return true;
    }

    bool MenuModal::itemRect(int level, int index, float& x, float& y, float& w, float& h) const {
        const MenuGeom g = computeMenu();
        if (!g.valid || level < 0 || level >= static_cast<int>(g.panels.size())) return false;
        const PanelGeom& pg = g.panels[static_cast<std::size_t>(level)];
        if (!pg.items || index < 0 || index >= static_cast<int>(pg.items->size())) return false;
        const std::vector<MenuItem>& its = *pg.items;
        const float bt = BorderOf(panelBox_);
        x = pg.x + bt + panelBox_.padding.left;
        y = pg.listTop + rowOffsetOf(its, index) - pg.scroll;
        w = pg.w - 2.0f * bt - panelBox_.padding.left - panelBox_.padding.right;
        h = rowHeightOf(its[static_cast<std::size_t>(index)]);
        return true;
    }

    float MenuModal::scrollOffset(int level) const {
        const MenuGeom g = computeMenu();
        if (!g.valid || level < 0 || level >= static_cast<int>(g.panels.size())) return 0.0f;
        return g.panels[static_cast<std::size_t>(level)].scroll;
    }

    int MenuModal::highlightedItem(int level) const {
        return highlightOf(level);
    }

    int MenuModal::hoveredItem(int level) const {
        return hoverOf(level);
    }

    void MenuModal::requestRepaint() {
        RequestWindowRedraw();
        if (overlay_ && overlay_->isVisible()) syncNativePopup();
    }

    bool MenuModal::nativePopup() const {
        return overlay_ && overlay_->isVisible();
    }

    void MenuModal::showNativePopup() {
        Window* w = window();
        if (!w || w->IsClosed()) return;
        if (!OverlayWindow::SupportsNative(*w)) return;

        if (!overlay_) {
            overlay_ = std::make_unique<OverlayWindow>(*w, OverlayLayer::Panel);
            overlay_->SetOnTakenOver([this] { Close(); });

            OverlayContent content;
            content.paint = [this](FrameCollector& fc) { paintPopupInto(fc, true); };
            content.onPress = [this](MouseEvent& e) { return onPopupPress(e); };
            content.onRelease = [this](MouseEvent& e) { return onPopupRelease(e); };
            content.onMove = [this](MouseEvent& e) { return onPopupMove(e); };
            content.onWheel = [this](MouseEvent& e) { return onPopupWheel(e); };
            content.onLeave = [this] { onPopupLeave(); };
            overlay_->SetContent(std::move(content));
            overlay_->SetBackground(Color4f{ 0.0f, 0.0f, 0.0f, 0.0f });
        }

        const MenuGeom g = computeMenu();
        if (!g.valid || g.panels.empty()) return;
        if (!overlay_->isReady()) return;

        float x0 = 1.0e9f, y0 = 1.0e9f, x1 = -1.0e9f, y1 = -1.0e9f;
        for (const PanelGeom& pg : g.panels) {
            x0 = std::min(x0, pg.x - kShadowPad);
            y0 = std::min(y0, pg.y - kShadowPad);
            x1 = std::max(x1, pg.x + pg.w + kShadowPad);
            y1 = std::max(y1, pg.y + pg.h + kShadowPad);
        }
        overlay_->Show(x0, y0, x1 - x0, y1 - y0);
    }

    void MenuModal::syncNativePopup() const {
        if (!open_ || !overlay_ || !overlay_->isVisible()) return;
        const MenuGeom g = computeMenu();
        if (!g.valid || g.panels.empty()) return;
        float x0 = 1.0e9f, y0 = 1.0e9f, x1 = -1.0e9f, y1 = -1.0e9f;
        for (const PanelGeom& pg : g.panels) {
            x0 = std::min(x0, pg.x - kShadowPad);
            y0 = std::min(y0, pg.y - kShadowPad);
            x1 = std::max(x1, pg.x + pg.w + kShadowPad);
            y1 = std::max(y1, pg.y + pg.h + kShadowPad);
        }
        overlay_->Show(x0, y0, x1 - x0, y1 - y0);
        overlay_->Repaint();
    }

    void MenuModal::hideNativePopup() {
        if (overlay_) overlay_->Hide();
    }

    bool MenuModal::paintsOnTop() const {
        if (!open_) return false;
        if (nativePopup()) return scrimEnabled_;
        return !items_.empty();
    }

    bool MenuModal::HitTest(float px, float py) const {
        if (!open_) return false;

        if (const Window* w = window()) {
            return px >= 0.0f && py >= 0.0f
                && px < static_cast<float>(const_cast<Window*>(w)->width())
                && py < static_cast<float>(const_cast<Window*>(w)->height());
        }

        const MenuGeom g = computeMenu();
        if (!g.valid) return false;
        return panelAtPoint(g, px, py) >= 0;
    }

    void MenuModal::ApplyTheme(const Theme& t) {
        BoxWidget::ApplyTheme(t);

        panelBox_ = t.menu.panel;

        itemTextStyle_ = t.menu.item;
        shortcutTextStyle_ = t.menu.shortcut;
        themeItemHeight_ = t.menu.itemHeight;

        itemHoverColor_ = t.menu.itemHoverColor;
        separatorColor_ = t.menu.separatorColor;
        scrimColor_ = t.menu.scrimColor;

        if (overlay_) overlay_->SetTheme(t);
    }

    const BoxStyle& MenuModal::themeBox(const Theme& t) const {
        return t.menu.panel;
    }

    bool MenuModal::OnMousePress(MouseEvent& e) {
        if (!open_) return false;

        if (onPopupPress(e)) { e.accept(); return true; }

        Close();
        e.accept();
        return true;
    }

    bool MenuModal::onPopupPress(MouseEvent& e) {
        const MenuGeom g = computeMenu();
        if (!g.valid) return false;
        const int level = panelAtPoint(g, e.x, e.y);
        if (level < 0) return false;

        if (e.button == MouseButton::Left) {
            pressedLevel_ = level;
            pressedItem_ = itemAtLevel(level, e.x, e.y);
            if (pressedItem_ >= 0) {
                const std::vector<MenuItem>& its = levelItems(level);
                const bool en = pressedItem_ < static_cast<int>(its.size())
                    && its[static_cast<std::size_t>(pressedItem_)].enabled;
                setHoverOf(level, en ? pressedItem_ : -1);
            } else {
                setHoverOf(level, -1);
            }
            requestRepaint();
        }
        return true;
    }

    bool MenuModal::OnMouseRelease(MouseEvent& e) {
        if (e.button != MouseButton::Left) return false;

        if (pressedItem_ >= 0) {
            if (onPopupRelease(e)) { e.accept(); return true; }
        }
        return false;
    }

    bool MenuModal::onPopupRelease(MouseEvent& e) {
        if (pressedItem_ < 0) return false;

        const int level = pressedLevel_;
        const int pressIdx = pressedItem_;
        pressedItem_ = -1;
        pressedLevel_ = 0;
        const int idx = itemAtLevel(level, e.x, e.y);
        if (idx >= 0 && idx == pressIdx) {
            const std::vector<MenuItem>& its = levelItems(level);
            if (idx < static_cast<int>(its.size())) {
                const MenuItem& it = its[static_cast<std::size_t>(idx)];
                if (!it.separator && it.enabled) {
                    if (!it.children.empty()) {
                        openSubmenuFrom(level, idx);
                        activeLevel_ = level + 1;
                    } else {
                        activateItemAt(level, idx);
                    }
                    return true;
                }
            }
        }
        requestRepaint();
        return true;
    }

    bool MenuModal::OnMouseMove(MouseEvent& e) {
        return onPopupMove(e);
    }

    bool MenuModal::onPopupMove(MouseEvent& e) {
        if (!open_) return false;
        stepDelayedClose();

        const MenuGeom g = computeMenu();
        if (!g.valid) return false;

        const int oldDepth = static_cast<int>(subPath_.size());
        int hitLevel = panelAtPoint(g, e.x, e.y);
        const int levels = static_cast<int>(g.panels.size());
        bool changed = false;

        for (int l = 0; l < levels; ++l) {
            int newHover = -1;
            if (l == hitLevel) {
                const int row = itemAtLevel(l, e.x, e.y);
                if (row >= 0) {
                    const std::vector<MenuItem>& its = levelItems(l);
                    if (row < static_cast<int>(its.size())
                        && its[static_cast<std::size_t>(row)].enabled)
                        newHover = row;
                }
            }
            if (hoverOf(l) != newHover) {
                setHoverOf(l, newHover);
                changed = true;
            }
        }

        if (hitLevel >= 0) {
            const int row = hoverOf(hitLevel);
            if (row >= 0) {
                const std::vector<MenuItem>& its = levelItems(hitLevel);
                if (row < static_cast<int>(its.size())) {
                    const MenuItem& it = its[static_cast<std::size_t>(row)];
                    if (!it.children.empty()) {
                        openSubmenuFrom(hitLevel, row);
                        cancelSubClose();
                    } else if (static_cast<int>(subPath_.size()) > hitLevel) {
                        scheduleSubClose(hitLevel);
                    } else {
                        cancelSubClose();
                    }
                }
            } else if (static_cast<int>(subPath_.size()) > hitLevel) {
                scheduleSubClose(hitLevel);
            }
        } else {
            if (static_cast<int>(subPath_.size()) > 0) scheduleSubClose(0);
        }

        if (static_cast<int>(subPath_.size()) != oldDepth) changed = true;
        if (changed) requestRepaint();
        return true;
    }

    bool MenuModal::OnMouseWheel(MouseEvent& e) {
        return onPopupWheel(e);
    }

    bool MenuModal::onPopupWheel(MouseEvent& e) {
        if (!open_) return false;
        e.accept();
        stepDelayedClose();

        const MenuGeom g = computeMenu();
        if (!g.valid) return true;
        int level = panelAtPoint(g, e.x, e.y);
        if (level < 0) level = 0;
        if (level >= static_cast<int>(g.panels.size())) return true;
        const PanelGeom& pg = g.panels[static_cast<std::size_t>(level)];
        if (!pg.scrollable) return true;

        const float maxS = std::max(0.0f, pg.contentH - pg.viewH);
        const float cur = scrollOf(level);
        const float step = resolvedItemHeight() * 3.0f;
        const float delta = -(static_cast<float>(e.wheelDelta) / 120.0f) * step;
        const float ns = std::max(0.0f, std::min(cur + delta, maxS));
        if (ns != cur) {
            setScrollOf(level, ns);
            syncNativePopup();
            requestRepaint();
        }
        return true;
    }

    void MenuModal::OnMouseLeave() {
        BoxWidget::OnMouseLeave();
        onPopupLeave();
    }

    void MenuModal::onPopupLeave() {
        if (!open_) return;
        bool changed = false;
        const int levels = static_cast<int>(subPath_.size()) + 1;
        for (int l = 0; l < levels; ++l) {
            if (hoverOf(l) != -1) {
                setHoverOf(l, -1);
                changed = true;
            }
        }
        if (!subPath_.empty()) scheduleSubClose(0);
        if (changed) requestRepaint();
    }

    bool MenuModal::OnKeyPress(KeyEvent& e) {
        if (!open_) return false;
        stepDelayedClose();

        const int depth = static_cast<int>(subPath_.size());
        if (activeLevel_ < 0) activeLevel_ = 0;
        if (activeLevel_ > depth) activeLevel_ = depth;
        const int n = static_cast<int>(levelItems(activeLevel_).size());

        switch (e.key) {
        case Key::Escape:
            if (!subPath_.empty()) {
                const int closedItem = subPath_.back();
                const int keep = static_cast<int>(subPath_.size()) - 1;
                closeSubmenusTo(keep);
                activeLevel_ = keep;
                setHighlightOf(keep, closedItem);
                ensureVisible(keep, closedItem);
            } else {
                Close();
            }
            e.accept();
            return true;

        case Key::Enter:
        case Key::Space: {
            const int level = activeLevel_;
            const int idx = highlightOf(level);
            if (idx >= 0) {
                const std::vector<MenuItem>& its = levelItems(level);
                if (idx < static_cast<int>(its.size())) {
                    const MenuItem& it = its[static_cast<std::size_t>(idx)];
                    if (!it.separator && it.enabled) {
                        if (!it.children.empty()) {
                            openSubmenuFrom(level, idx);
                            activeLevel_ = level + 1;
                            const int first = firstEnabledIn(levelItems(activeLevel_));
                            setHighlightOf(activeLevel_, first);
                            if (first >= 0) ensureVisible(activeLevel_, first);
                        } else {
                            activateItemAt(level, idx);
                        }
                    }
                }
            }
            e.accept();
            return true;
        }

        case Key::DownArrow:
        case Key::UpArrow: {
            const int level = activeLevel_;
            const std::vector<MenuItem>& its = levelItems(level);
            const int dir = (e.key == Key::DownArrow) ? 1 : -1;
            const int next = nextEnabledIn(its, highlightOf(level), dir);
            setHighlightOf(level, next);
            if (next >= 0) ensureVisible(level, next);
            if (static_cast<int>(subPath_.size()) > level) closeSubmenusTo(level);
            requestRepaint();
            e.accept();
            return true;
        }

        case Key::RightArrow: {
            const int level = activeLevel_;
            const int idx = highlightOf(level);
            const std::vector<MenuItem>& its = levelItems(level);
            if (idx >= 0 && idx < static_cast<int>(its.size())
                && its[static_cast<std::size_t>(idx)].enabled
                && !its[static_cast<std::size_t>(idx)].children.empty()) {
                openSubmenuFrom(level, idx);
                activeLevel_ = level + 1;
                const int first = firstEnabledIn(levelItems(activeLevel_));
                setHighlightOf(activeLevel_, first);
                if (first >= 0) ensureVisible(activeLevel_, first);
                requestRepaint();
            }
            e.accept();
            return true;
        }

        case Key::LeftArrow: {
            if (activeLevel_ > 0 && !subPath_.empty()) {
                const int closedItem = subPath_.back();
                const int keep = static_cast<int>(subPath_.size()) - 1;
                closeSubmenusTo(keep);
                activeLevel_ = keep;
                setHighlightOf(keep, closedItem);
                ensureVisible(keep, closedItem);
                requestRepaint();
            }
            e.accept();
            return true;
        }

        case Key::Home:
            if (n > 0) {
                setHighlightOf(activeLevel_, firstEnabledIn(levelItems(activeLevel_)));
                ensureVisible(activeLevel_, highlightOf(activeLevel_));
                requestRepaint();
            }
            e.accept();
            return true;

        case Key::End:
            if (n > 0) {
                setHighlightOf(activeLevel_, nextEnabledIn(levelItems(activeLevel_), n, -1));
                ensureVisible(activeLevel_, highlightOf(activeLevel_));
                requestRepaint();
            }
            e.accept();
            return true;

        default:
            return false;
        }
    }

    void MenuModal::OnFocusOut() {
        if (open_) {
            // 焦点因 Tab/点击移到别处而关闭：不要抢回触发控件
            suppressFocusRestore_ = true;
            Close();
        }
    }

    void MenuModal::Paint(FrameCollector& fc) const {
        if (!paintsOnTop()) return;
        paintContent(fc);
    }

    void MenuModal::paintContent(FrameCollector& fc) const {
        fc.ResetClip();

        if (scrimEnabled_ && scrimColor_.a > 0.0f) {
            if (const Window* w = window()) {
                const float winW = static_cast<float>(const_cast<Window*>(w)->width());
                const float winH = static_cast<float>(const_cast<Window*>(w)->height());
                if (winW > 0.0f && winH > 0.0f)
                    drawutil::PaintRoundedRect(fc, 0.0f, 0.0f, winW, winH, 0.0f, scrimColor_);
            }
        }

        if (!nativePopup()) paintPopupInto(fc, false);
    }

    void MenuModal::paintPopupInto(FrameCollector& fc, bool localPopup) const {
        const_cast<MenuModal*>(this)->stepDelayedClose();
        if (!open_) return;

        const MenuGeom g0 = computeMenu();
        if (!g0.valid || g0.panels.empty()) return;

        float baseX = 0.0f, baseY = 0.0f;
        if (localPopup) {
            float x0 = 1.0e9f, y0 = 1.0e9f;
            for (const PanelGeom& p : g0.panels) {
                x0 = std::min(x0, p.x - kShadowPad);
                y0 = std::min(y0, p.y - kShadowPad);
            }
            baseX = x0;
            baseY = y0;
        }

        fc.ResetClip();

        const float bt = BorderOf(panelBox_);
        const float radius = resolveRadius(panelBox_, fc.GetTheme());
        const ColorSet pcs = panelBox_.colors.get(WidgetState::Normal);
        const Color4f itemColor = itemTextStyle_.colors.get(WidgetState::Normal).text;
        const Color4f itemDisabled = itemTextStyle_.colors.get(WidgetState::Disabled).text;
        const Color4f shortcutColor = shortcutTextStyle_.colors.get(WidgetState::Normal).text;

        const int panelCount = static_cast<int>(g0.panels.size());
        for (int level = 0; level < panelCount; ++level) {
            const PanelGeom& pg = g0.panels[static_cast<std::size_t>(level)];
            if (!pg.valid || !pg.items) continue;
            const std::vector<MenuItem>& its = *pg.items;

            const float gx = pg.x - baseX;
            const float gy = pg.y - baseY;
            const float listTop = pg.listTop - baseY;

            if (level == 0) {
                fc.PushClip(gx - kShadowPad, gy - kShadowPad,
                            pg.w + 2.0f * kShadowPad, pg.h + 2.0f * kShadowPad);
                drawutil::PaintBoxShadow(fc, panelBox_, gx, gy, pg.w, pg.h, radius);
                fc.PopClip();
            }

            fc.PushClip(gx, gy, pg.w, pg.h);

            if (bt > 0.0f) {
                drawutil::PaintRoundedRect(fc, gx, gy, pg.w, pg.h, radius, pcs.border);
                drawutil::PaintRoundedRect(fc, gx + bt, gy + bt,
                    pg.w - 2.0f * bt, pg.h - 2.0f * bt,
                    std::max(0.0f, radius - bt), pcs.background);
            } else {
                drawutil::PaintRoundedRect(fc, gx, gy, pg.w, pg.h, radius, pcs.background);
            }

            const float ix = gx + bt + panelBox_.padding.left;
            const float iw = std::max(0.0f,
                pg.w - 2.0f * bt - panelBox_.padding.left - panelBox_.padding.right);
            const int pickHover = hoverOf(level);
            const int pickHi = highlightOf(level);
            const int pick = (pickHover >= 0) ? pickHover : pickHi;

            fc.PushClip(gx, listTop, pg.w, pg.viewH);

            const float yStart = listTop - pg.scroll;
            float y = yStart;
            for (std::size_t i = 0; i < its.size(); ++i) {
                const MenuItem& it = its[i];
                const float rh = rowHeightOf(it);
                if (y + rh < listTop || y > listTop + pg.viewH) {
                    y += rh;
                    continue;
                }

                const bool enabled = it.enabled && !it.separator;
                const Color4f fg = enabled ? itemColor : itemDisabled;

                if (!it.separator) {
                    if (iw > 0.0f && static_cast<int>(i) == pick && it.enabled) {
                        drawutil::PaintRoundedRect(fc, ix, y, iw, rh,
                            std::min(kItemRadius, rh * 0.25f), itemHoverColor_);
                    }

                    const bool hasLead = it.checked || !it.icon.empty();
                    const float leadW = hasLead ? kItemLeadSlot : 0.0f;
                    const float leadX = ix + kItemTextPad;

                    if (it.checked) {
                        const float cx = leadX + kItemLeadSlot * 0.5f;
                        const float cy = y + rh * 0.5f;
                        const float sz = std::max(4.0f, std::min(rh * 0.22f, 6.0f));
                        const float th = std::max(1.5f, sz * 0.34f);
                        drawutil::PaintThickSegment(fc, cx - sz * 0.62f, cy + sz * 0.02f,
                            cx - sz * 0.14f, cy + sz * 0.48f, th, fg);
                        drawutil::PaintThickSegment(fc, cx - sz * 0.14f, cy + sz * 0.48f,
                            cx + sz * 0.66f, cy - sz * 0.48f, th, fg);
                    } else if (!it.icon.empty()) {
                        const TextMetrics im = fc.MeasureText(it.icon, itemTextStyle_.font);
                        if (im.width > 0.0f) {
                            const float ixText = leadX + (kItemLeadSlot - im.width) * 0.5f;
                            const float ty = y + (rh - im.height) * 0.5f;
                            fc.AddText(it.icon, itemTextStyle_.font, ixText, ty + im.ascent, fg);
                        }
                    }

                    float shortcutW = 0.0f;
                    TextMetrics sm;
                    if (!it.shortcut.empty()) {
                        sm = fc.MeasureText(it.shortcut, shortcutTextStyle_.font);
                        shortcutW = sm.width;
                    }
                    float rightReserve = 0.0f;
                    if (shortcutW > 0.0f) rightReserve += kShortcutGap + shortcutW;
                    if (!it.children.empty()) rightReserve += kSubmenuArrowW;
                    const float avail = std::max(0.0f,
                        iw - kItemTextPad * 2.0f - leadW - rightReserve);

                    if (iw > 0.0f) {
                        if (!it.text.empty()) {
                            std::string line = it.text;
                            TextMetrics tm = fc.MeasureText(line, itemTextStyle_.font);
                            if (tm.width > avail) {
                                line = drawutil::EllipsizeToWidth(fc, it.text, itemTextStyle_.font, avail);
                                tm = fc.MeasureText(line, itemTextStyle_.font);
                            }
                            if (tm.width > 0.0f) {
                                const float ty = y + (rh - tm.height) * 0.5f;
                                fc.AddText(line, itemTextStyle_.font,
                                    leadX + leadW, ty + tm.ascent, fg);
                            }
                        }

                        float rightEdge = ix + iw - kItemTextPad;
                        if (!it.children.empty()) {
                            const float ax = rightEdge - kSubmenuArrowW * 0.42f;
                            const float ay = y + rh * 0.5f;
                            drawutil::PaintChevron(fc, ax, ay, 3.4f, 1.5f,
                                drawutil::ChevronDir::Right, fg);
                            rightEdge -= kSubmenuArrowW;
                        }
                        if (!it.shortcut.empty() && sm.width > 0.0f) {
                            const float sx = rightEdge - sm.width;
                            if (sx > ix + kItemTextPad) {
                                const float ty = y + (rh - sm.height) * 0.5f;
                                const Color4f sc = enabled ? shortcutColor : itemDisabled;
                                fc.AddText(it.shortcut, shortcutTextStyle_.font,
                                    sx, ty + sm.ascent, sc);
                            }
                        }
                    }
                } else {
                    const float lineY = y + kSepSlotH * 0.5f + kSepLineH * 0.5f;
                    drawutil::PaintRoundedRect(fc, ix + kSepInset, lineY - kSepLineH * 0.5f,
                        std::max(0.0f, iw - kSepInset * 2.0f), kSepLineH,
                        0.0f, separatorColor_);
                }

                y += rh;
            }

            fc.PopClip();

            if (pg.scrollable && pg.contentH > pg.viewH && pg.viewH > 0.0f) {
                const float maxScroll = std::max(1.0f, pg.contentH - pg.viewH);
                const float thumbH = std::max(16.0f,
                    pg.viewH * (pg.viewH / std::max(1.0f, pg.contentH)));
                const float thumbY = listTop
                    + (pg.viewH - thumbH) * (pg.scroll / maxScroll);
                const float barX = gx + pg.w - bt - kScrollBarW;
                drawutil::PaintRoundedRect(fc, barX, thumbY, kScrollBarW, thumbH,
                    kScrollBarW * 0.5f, separatorColor_);
            }

            fc.PopClip();
        }
    }
}
