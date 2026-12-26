/**
 * @file ZeMenuModal.h
 * @brief Menu modal window: a command menu popped above all widgets that blocks input to the whole window while open
 *
 * @details
 * `MenuModal : BoxWidget` -- it has **no** "collapsed face": when closed it is nothing
 * (takes no layout space, paints nothing, never hit), and only after `OpenAt(x, y)` does it become a floating panel with a shadow.
 *
 * This class is assembled from two existing mechanisms, with **zero new library capability**:
 *
 *  1. **The three overlay halves** (the same set as the ComboBox popup panel, see "29 ComboBox" section 3):
 *     `paintsOnTop()` defers to the second paint pass + `HitTest` claims the overlay rect +
 *     `fc.ResetClip()` inside `paintContent()` escapes the ancestor clip region --
 *     so the menu always paints above all ordinary widgets and can extend beyond any container;
 *
 *  2. **Modal capture** (this widget turns the "modal mask" mentioned in "29 ComboBox" section 3.3 into a finished product):
 *     while open, `HitTest` returns true for the **entire client area** -- any mouse press reaches
 *     this widget first. If the point is outside the panel -> close immediately and consume the event in place (the widgets below never see it);
 *     if the point is inside the panel -> follow the menu item press/release rhythm. Same for the wheel: consumed while open,
 *     the background must not scroll. That is the whole meaning of "modal" -- not a separate window, but **geometric claiming**.
 *
 * @par Basic usage (three steps: configure data -> attach to top level -> pop up in one line)
 * @code
 * Kit::MenuModal menu;                          // pure overlay: no position to set, no layout to manage
 * menu.AddItem("New", "Ctrl+N");
 * menu.AddItem("Open", "Ctrl+O");
 * menu.AddSeparator();
 * menu.AddItem("Exit");
 * win.AddWidget(menu);                          // value takeover, then use the returned reference or find by name
 *
 * // Pop up in one line from any widget's callback -- the menu opens wherever the mouse is (context menu idiom):
 * anyWidget.SetOnMousePress([&](Kit::Widget& self, Kit::MouseEvent& e) {
 *     if (e.button == Kit::MouseButton::Right && menu.isOpen() == false)
 *         menu.OpenAtCursor();
 *     return false;                             // return false: do not swallow the event
 * });
 * @endcode
 *
 * @note The scrim is **off by default**: modal capture (blocking input) is always active; the dark film is only an optional
 *       visual layer -- call `SetScrimEnabled(true)` when you want the "whole window dimmed one notch" cue.
 *
 * Data and interaction follow the library-wide conventions:
 *  - **Menu items are commands, not state**: `OnItemSelected` fires on **every** user activation
 *    (clicking the same item twice fires twice) -- deliberately different from ComboBox's "fire only when the value changes";
 *  - Each item may carry its own `MenuItem::action` (dual signature: `void()` old style / `void(Widget&)`
 *    sender style, see @ref MenuAction -- **the latter is recommended**: self is injected by the library at dispatch time,
 *    and with the Widget window convenience interface it can close the window / change the title without captures, eliminating dangling captures).
 *    Activation order = close the menu first -> item action -> OnItemSelected
 *    (inside the callback `isOpen()` is already false, and modifying the menu / Clear inside the action is safe);
 *  - Callbacks fire only on the **user path** (mouse activation / keyboard Enter); programmatic data changes send no notification;
 *  - `OnClosed` is a lifecycle notification: fires on outside click / Esc / selecting an item / programmatic Close.
 *
 * @par Size and positioning
 * The panel **natural width** = the widest row (text + shortcut hint) + padding + border, with a minimum width;
 * `SetMenuWidth` pins it. Height = sum of rows (menu item row height / separator slot height) + padding + border.
 * The anchor given to `OpenAt` is **clamped into the window** (4px margin on all sides), so even an uncertain position never pops off-screen.
 *
 * @par Why hint returns 0
 * It is a **pure overlay**: it does not enter layout (collapsing to 0 height inside a VBox/HBox is **exactly the expected behavior**),
 * the correct usage is `win.AddWidget(menu)` to attach it at the top level. If the user explicitly called `SetSize`, the user value is respected.
 *
 * @par Interaction
 * | Operation | Behavior |
 * |---|---|
 * | `OpenAtCursor()` | Opens at the **current mouse position** (the usual entry for context menus / popup menus) |
 * | `OpenAt(x, y)` | Opens at the given window coordinates (the anchor is automatically clamped into the window) |
 * | Press outside the panel while open (any button) | Closes immediately, event consumed in place |
 * | Left press on a menu item -> release | Activates that item (close menu first -> item action -> OnItemSelected) |
 * | Press then drag to another row and release | Settles on the row at the **release point** (same rhythm as ComboBox) |
 * | `Esc` | Closes, no activation |
 * | `Up` / `Down` / `Home` / `End` | Moves the highlight (**skipping** separators and disabled items, wrapping at both ends). No **preset highlight** on open: the first `Down` highlights the first item, the first `Up` highlights the last item |
 * | `Enter` / `Space` | Activates the current highlighted item (no highlight before any arrow key press -> activates nothing) |
 * | Wheel while open | Always consumed (the background must not scroll) |
 * | Focus lost | Closes (e.g. Tab away) |
 * | Mouse leaves the panel | Clears the hovered row highlight |
 *
 * @see ZeComboBox.h the first implementation of the three overlay halves (popup panel mechanism reference)
 * @see "29 ComboBox" section 3 overlay mechanism, "30 Menu Modal Window" the full manual for this widget
 */

#pragma once
#include "ZeBoxWidget.h"
#include "ZeSelfAction.h"
#include "ZeTheme.h"   // the StyleSlot return type

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace Kit {

    class OverlayWindow;

    /// @brief Menu item action wrapper accepting both void() and void(Widget&).
    /// Dispatch prefers the sender version;
    /// only one of the two can be installed, classified by lambda parameter signature.
    /// At dispatch time self is the dropdown menu itself, so self.window()/self.CloseWindow() are reachable via the parent chain.
    class MenuAction {
    public:
        MenuAction() = default;

        /// @brief Constructs from any callable: stores it under the new protocol if it accepts a sender, otherwise as a parameterless action
        /// @note A template rather than two std::function overload constructors, since designated initializer copy-initialization allows only one user-defined conversion.
        template<class F,
                 std::enable_if_t<
                     !std::is_same_v<std::decay_t<F>, MenuAction> &&
                     (std::is_invocable_v<F&, Widget&> || std::is_invocable_v<F&>),
                 int> = 0>
        MenuAction(F&& f) {
            if constexpr (std::is_invocable_v<F&, Widget&>)
                withSelf_ = std::forward<F>(f);   // [](Widget& self){...}
            else
                plain_   = std::forward<F>(f);    // []{...}
        }

        /// @brief Whether an action is installed (empty actions are skipped on activation)
        explicit operator bool() const {
            return static_cast<bool>(plain_) || static_cast<bool>(withSelf_);
        }

        /// @brief Activates the action;
        /// sender is the dropdown menu itself. Dispatches to withSelf_ if installed, otherwise plain_.
        void invoke(Widget& sender) const {
            if (withSelf_)      withSelf_(sender);
            else if (plain_)    plain_();
        }

    private:
        std::function<void()> plain_;     /// < parameterless action (old style []{...})
        SelfAction            withSelf_;  /// < sender action (new style [](Widget& self){...})
    };

    /// @brief Menu item (pure data, moved with value semantics)
    /// A separator (separator == true) ignores text/shortcut/action and occupies one separator row.
    /// A disabled item (enabled == false) is drawn grayed out, cannot be clicked, and keyboard navigation skips it.
    struct MenuItem {
        std::string           text{};      /// < menu item text (ignored for separators)
        std::string           shortcut{};  /// < right-side shortcut hint (may be empty; ignored for separators)
        bool                  separator = false;  /// < true = this item is drawn as a separator
        bool                  enabled = true;     /// < disabled items are grayed out and cannot be activated
        /// @brief Fires on user activation (may be empty; the menu closes before it fires)
        /// @details Two styles (see MenuAction):
        ///  - `[](Kit::Widget& self){...}` -- **recommended**: self is injected by the library at dispatch time,
        ///    always the entity in the tree, no capture and no dangling; with the Widget window convenience interface it works directly:
        ///    @code .action = [](Kit::Widget& self){ self.CloseWindow(); } @endcode
        ///  - `[]{...}` -- old style still usable; WARNING: do not capture external windows / widgets by reference
        ///    (under value semantics the capture made at construction time is a stack box that will become invalid).
        MenuAction            action{};
        /// @brief Submenu items (non-empty = this row opens a nested submenu on hover / click / Right)
        std::vector<MenuItem> children{};
        /// @brief Draws a check mark in the leading slot (checkable menu item)
        bool                  checked = false;
        /// @brief Optional leading icon glyph text (UTF-8 symbol; drawn in the leading slot when checked == false)
        std::string           icon{};
    };

    /// @brief Menu modal window: floating command menu + whole-window input capture while open
    class MenuModal : public BoxWidget {
    public:
        // Theme section patched by Kit::style<MenuModal>;
        // declared by the widget so a type is never given a section it does not read.
        static MenuStyle& StyleSlot(Theme& t) { return t.menu; }
    
        /// @brief Constructs the menu modal window
        /// @note Uses the built-in light theme's menu section as default;
        /// the window theme is injected again after attaching to a window.
        MenuModal();

        /// @brief Destructor (defined in .cpp -- `unique_ptr<OverlayWindow>` needs the complete type)
        ~MenuModal() override;

        /// @brief Value semantics: moved with AddWidget (the explicit destructor suppresses the implicit move, restored here)
        /// @note Defined in .cpp; overlay_ moves with the default move.
        MenuModal(MenuModal&&) noexcept;

        // Menu item data (data, not style; not reset by theme changes)

        /// @brief Replaces all menu items (triggers no callbacks)
        /// @note If open, stays open with anchor unchanged and geometry recomputed;
        /// closes automatically if content becomes empty.
        void SetItems(std::vector<MenuItem> items);

        /// @brief Appends a menu item; triggers no callbacks.
        /// @param action fires on user activation (may be empty); accepts `void()` and `void(Widget&)` signatures.
        /// @return the index of the item.
        int AddItem(std::string text, std::string shortcut = std::string(),
                    MenuAction action = MenuAction());

        /// @brief Appends a separator (triggers no callbacks)
        /// @return the index of the item
        int AddSeparator();

        /// @brief Clears all menu items (also closes; triggers no callbacks)
        void Clear();

        /// @brief Number of menu items (including separators)
        std::size_t itemCount() const { return items_.size(); }

        /// @brief Returns the menu item at index; out of range returns a static empty item.
        /// The reference is stable, no throw, no crash.
        const MenuItem& itemAt(std::size_t index) const;

        /// @brief Enables / disables an item; takes effect immediately while open and triggers no callbacks.
        /// @note An out-of-range index is a silent no-op.
        void SetItemEnabled(std::size_t index, bool enabled);

        /// @brief Whether at least one activatable item exists (non-separator); the gate for `OpenAt`
        bool hasActivableItem() const;

        /// @brief Sets the checked state of an item (no callbacks; visible immediately while open)
        void SetItemChecked(std::size_t index, bool checked);

        // Geometry / state queries (shared by paint, hit test and probes)

        /// @brief Depth of open submenus (0 = root panel only, 1 = one submenu open, ...)
        int submenuDepth() const { return static_cast<int>(subPath_.size()); }

        /// @brief Active keyboard level (0 = root, 1.. = submenu depth)
        int activeLevel() const { return activeLevel_; }

        /// @brief Panel rect in client coordinates for level (0 root, 1.. submenu); false if invalid
        bool panelRect(int level, float& x, float& y, float& w, float& h) const;

        /// @brief Item row rect (unclipped, absolute client coordinates) for level and item index; false if invalid
        bool itemRect(int level, int index, float& x, float& y, float& w, float& h) const;

        /// @brief Current scroll offset (pixels) of a level (0 if not scrollable / invalid)
        float scrollOffset(int level = 0) const;

        /// @brief Item index highlighted by keyboard at level (-1 = none)
        int highlightedItem(int level = 0) const;

        /// @brief Item index hovered by mouse at level (-1 = none)
        int hoveredItem(int level = 0) const;

        // Open state (modal)

        /// @brief Whether currently open
        bool isOpen() const { return open_; }

        /// @brief Closed MenuModal is a pure overlay and must not be a Tab stop; while open it takes focus
        bool isFocusTarget() const override { return open_ && isEnabled(); }

        /// @brief Opens the menu at window coordinates (x, y);
        /// the anchor is clamped into the window with a 4px margin on all sides.
        /// @note No-op when there is no activatable item (all separators / empty list). Opening takes keyboard focus (Esc / arrow keys work immediately).
        /// No preset highlight; highlight comes only from hover / arrow keys, so a stray Enter cannot activate the first item.
        void OpenAt(float x, float y);

        /// @brief Opens the menu at the current mouse position, the usual entry for context menus.
        /// Reads Window::GetMousePosition then calls OpenAt (clamped, takes focus).
        /// Silently does nothing if no mouse message has been received yet.
        void OpenAtCursor();

        /// @brief Closes (clears highlight / hover / pressed state; idempotent no-op when already closed)
        /// Fires `OnClosed` (lifecycle notification, also fired on the program path; closing is not a "value change").
        void Close();

        // Callbacks (activation only on the user path; closing is a lifecycle notification)

        /// @brief "Menu item activated" callback type (with sender + index of the activated item)
        using ItemSelectedAction = SelfAction1<int>;

        /// @brief Sets the "menu item activated" callback (user path: mouse activation / keyboard Enter)
        /// @param handler callback; `index` is the index of the activated item; pass empty to clear
        /// Fires on every activation, including repeated clicks on the same item; programmatic data changes do not fire.
        void SetOnItemSelected(ItemSelectedAction handler);

        /// @brief Sets the "menu item activated" callback (sender-only style)
        /// @note Can be registered together with the payload version;
        /// at dispatch the payload version fires first, then the sender version.
        void SetOnItemSelected(SelfAction handler);

        /// @brief Sets the "menu closed" callback (fires on outside click / Esc / activating an item / programmatic Close)
        /// @note When the callback fires `isOpen()` is already false; the menu closes first, then the notification is sent.
        void SetOnClosed(SelfAction handler);

        // Appearance: scrim, width, row height, three styles.

        /// @brief Whether to paint the modal scrim (a semi-transparent dark layer covering the whole window; off by default)
        /// @note Enabling it only paints an extra dark film;
        /// modal capture (blocking input) is unrelated to the scrim and is always active while open.
        void SetScrimEnabled(bool on);
        /// @brief Whether the scrim is currently painted
        bool scrimEnabled() const { return scrimEnabled_; }

        /// @brief Pins the panel width (pixels); 0 = automatic (widest row + padding, with a minimum width)
        void SetMenuWidth(float w);
        /// @brief Current width override (0 = automatic)
        float menuWidth() const { return menuWidthOverride_; }

        /// @brief Single row height (pixels); 0 = use theme `menu.itemHeight`
        void SetItemHeight(float h);
        /// @brief Current effective row height (explicit value first, otherwise the theme value)
        float itemHeight() const { return resolvedItemHeight(); }

        /// @brief Panel box (background / border / corner radius / padding / shadow); directly modifiable
        BoxStyle& panelBox() { return panelBox_; }
        const BoxStyle& panelBox() const { return panelBox_; }

        /// @brief Menu item text style -- directly modifiable
        TextStyle& itemTextStyle() { return itemTextStyle_; }
        const TextStyle& itemTextStyle() const { return itemTextStyle_; }

        /// @brief Shortcut hint text style (right side, muted color); directly modifiable.
        TextStyle& shortcutTextStyle() { return shortcutTextStyle_; }
        const TextStyle& shortcutTextStyle() const { return shortcutTextStyle_; }

        /// @brief Full-row background color of the hovered / keyboard-highlighted row
        void SetItemHoverColor(const Color4f& c);
        const Color4f& itemHoverColor() const { return itemHoverColor_; }

        /// @brief Separator color
        void SetSeparatorColor(const Color4f& c);
        const Color4f& separatorColor() const { return separatorColor_; }

        /// @brief Modal scrim color (semi-transparent black by default)
        void SetScrimColor(const Color4f& c);
        const Color4f& scrimColor() const { return scrimColor_; }

        // Self-reported natural size: MenuModal is a pure overlay and does not enter layout.
        // Without an explicit SetSize, hint returns 0 so it occupies no space in a VBox/HBox.
        // Attach only at the top level via win.AddWidget().

        /// @brief Returns the explicit pref if set, otherwise 0 (a pure overlay takes no layout space, see above)
        float hintWidth() const override;
        /// @brief Same as hintWidth
        float hintHeight() const override;

        // Overlay / modal hit test (library-level convention, see the file header)

        /// @brief Returns true when open, so Window defers this widget to the "top overlay phase" for painting.
        /// @note Returns false when closed; normally it is an ordinary widget that paints nothing.
        bool paintsOnTop() const override;

        /// @brief Closed: never hit; open: the entire client area is its own hittable region (modal capture).
        /// @note While open, clicks outside the panel do not reach widgets below; press and wheel are consumed here.
        bool HitTest(float x, float y) const override;

        // Theme injection

        /// @brief Re-injects styles from the theme (panel + menu item + shortcut + single-value colors)
        void ApplyTheme(const Theme& t) override;

        // Interaction events

        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseRelease(MouseEvent& e) override;
        bool OnMouseMove(MouseEvent& e) override;
        bool OnMouseWheel(MouseEvent& e) override;
        void OnMouseLeave() override;
        bool OnKeyPress(KeyEvent& e) override;

        /// @brief Closes on focus loss (Tab away / clicking another focusable widget all end up here)
        void OnFocusOut() override;

    protected:
        /// @brief Default box style takes the theme's menu section (panel)
        const BoxStyle& themeBox(const Theme& t) const override;

        /// @brief Fully overrides the base class paint template.
        /// Closed: paints nothing, bypassing BoxWidget::Paint's geometry gate and shadow/border/background layers.
        /// Open: calls paintContent() directly; the panel paints its own shadow/border/background/rows on the overlay rect.
        void Paint(FrameCollector& fc) const override;
        bool fadesWhenDisabled() const override { return true; }

        /// @brief Paints scrim + panel + rows; only called while open.
        /// Native carrier mode: only the scrim is painted here (panel painted by the proxy inside OverlayWindow);
        /// fallback: both scrim and panel.
        void paintContent(FrameCollector& fc) const override;

        // Popup panel shared by the native carrier and self-painted overlay paths.

        /// @brief Whether the popup panel is currently hosted by the native carrier (a separate Popup window)
        bool nativePopup() const;

        /// @brief Paints the panel into the given collector
        /// @param localPopup true = origin at the panel's top-left corner (native carrier path);
        /// false = host window coordinates
        void paintPopupInto(FrameCollector& fc, bool localPopup) const;

        // ---- Panel interaction: coordinates are always host window coordinates;
        // the native path is converted and forwarded by the carrier proxy ----
        bool onPopupPress(MouseEvent& e);
        bool onPopupRelease(MouseEvent& e);
        bool onPopupMove(MouseEvent& e);
        bool onPopupWheel(MouseEvent& e);
        void onPopupLeave();

        /// @brief Shows the native carrier, moving the panel into it when Popup is available;
        /// silently skipped on fallback platforms.
        void showNativePopup();

        /// @brief Hides the native carrier (Hide, not destroy -- zero creation cost for frequent toggling)
        void hideNativePopup();

    private:
        /// @brief Per-level interaction state for a submenu (levels 1..)
        struct LevelState {
            int   hover = -1;
            int   highlight = -1;
            float scroll = 0.0f;
        };

        /// @brief Geometry of one menu panel (root or submenu)
        struct PanelGeom {
            const std::vector<MenuItem>* items = nullptr;
            float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
            float listTop = 0.0f;    /// < top edge of the scrollable list viewport
            float viewH = 0.0f;      /// < visible list height
            float contentH = 0.0f;   /// < total rows height
            float scroll = 0.0f;     /// < clamped scroll offset
            float rowH = 0.0f;       /// < item row height
            bool  scrollable = false;
            bool  valid = false;
        };

        /// @brief Panel geometry shared by painting and hit testing, so visuals and clicks stay consistent.
        struct MenuGeom {
            std::vector<PanelGeom> panels;  /// < [0] = root, [1..] = open submenus along subPath_
            bool  valid = false;            /// < false = no displayable content, the caller skips as 0
        };

        /// @brief Computes panel geometry (pure query, does not change state; anchored/clamped into the window)
        MenuGeom computeMenu() const;

        /// @brief Items of a level (0 = root, 1.. = submenu along subPath_)
        const std::vector<MenuItem>& levelItems(int level) const;

        /// @brief Row height occupied by one item (separator -> separator slot, otherwise resolvedItemHeight)
        float rowHeightOf(const MenuItem& item) const;
        /// @brief Row height occupied by item index in the root menu
        float rowHeight(std::size_t index) const;
        /// @brief Sum of row heights before index in items
        float rowOffsetOf(const std::vector<MenuItem>& items, int index) const;

        /// @brief Index of the panel (level) containing the point (-1 = none; deepest panel wins)
        int panelAtPoint(const MenuGeom& g, float px, float py) const;
        /// @brief Item index at point inside a given level (-1 = outside / separator / padding)
        int itemAtLevel(int level, float px, float py) const;
        /// @brief Which menu item a point falls on in the root panel (-1 = none)
        int itemAtPoint(float px, float py) const;

        /// @brief Index of the first activatable item in a list (-1 if none)
        int firstEnabledIn(const std::vector<MenuItem>& items) const;
        /// @brief Index of the first activatable item in root (-1 if none)
        int firstEnabled() const;
        /// @brief Finds the next activatable item in a list from from along dir (+/-1) (wraps, skips separators/disabled)
        int nextEnabledIn(const std::vector<MenuItem>& items, int from, int dir) const;
        /// @brief Finds the next activatable item in root from from along dir (+/-1)
        int nextEnabled(int from, int dir) const;

        /// @brief Current effective row height (explicit value first, otherwise the theme value, fallback 30)
        float resolvedItemHeight() const;

        /// @brief Current effective panel width for a list (override first, otherwise computed from content, fallback minimum width)
        float resolvedMenuWidthFor(const std::vector<MenuItem>& items) const;
        /// @brief Current effective panel width for the root menu
        float resolvedMenuWidth() const;

        /// @brief Per-level hover/highlight/scroll accessors (level 0 = root fields, >=1 = subStates_)
        int hoverOf(int level) const;
        void setHoverOf(int level, int value);
        int highlightOf(int level) const;
        void setHighlightOf(int level, int value);
        float scrollOf(int level) const;
        void setScrollOf(int level, float value);

        /// @brief Opens/keeps the submenu attached to item itemIndex of parent level; closes deeper levels when switching
        void openSubmenuFrom(int parentLevel, int itemIndex);
        /// @brief Closes submenus down to keep submenus (0 = close all submenus, root stays open)
        void closeSubmenusTo(int keep);
        /// @brief Schedules delayed closing of submenus deeper than keep levels
        void scheduleSubClose(int keep);
        void cancelSubClose();
        /// @brief Closes pending submenus once the delay elapsed; wakes a frame if still waiting
        void stepDelayedClose();
        /// @brief Keeps the item row visible in its level's scroll viewport
        void ensureVisible(int level, int index);
        /// @brief Syncs the native popup carrier to the union of all open panels (geometry + repaint)
        void syncNativePopup() const;

        /// @brief User activates an item at level/index; close menu first, then action, then OnItemSelected.
        void activateItemAt(int level, int index);
        /// @brief User activates a root item (legacy entry)
        void activateItem(int index);

        /// @brief Fires the registered activation callbacks (payload version first, then sender version)
        void notifyItemSelected(int index);

        /// @brief Requests a repaint;
        /// silently skipped when no window is available, since an unmounted widget needs no repaint.
        void requestRepaint();

        // ---- Focus restoration / popup Tab capture ----
        Widget* prevFocus_ = nullptr;       /// < focused widget before OpenAt (to restore on Esc / Tab close)
        bool    suppressFocusRestore_ = false;  /// < true when closing due to focus moving elsewhere (Tab traversal)
        std::unique_ptr<EventFilter> tabFilter_; /// < consumes Tab while open (closes + restores trigger focus)

        // ---- Data (moved with value semantics) ----
        std::vector<MenuItem> items_;   /// < menu items (including separators)

        // ---- Open state / interaction transients ----
        bool  open_ = false;            /// < whether open
        float anchorX_ = 0.0f;          /// < anchor recorded by OpenAt (window coordinates)
        float anchorY_ = 0.0f;
        int   highlight_ = -1;          /// < keyboard-highlighted item (root)
        int   hoverRow_ = -1;           /// < mouse-hovered item (root, -1 = none)
        float rootScroll_ = 0.0f;       /// < root panel scroll offset (pixels)
        int   pressedItem_ = -1;        /// < item the press landed on (activated on release)
        int   pressedLevel_ = 0;        /// < level of the pressed item
        std::vector<int> subPath_;      /// < open submenu chain: item indices in parent levels
        std::vector<LevelState> subStates_; /// < state for levels 1.. (size == subPath_.size())
        int   activeLevel_ = 0;         /// < keyboard-active level (0 root, 1.. submenu)
        long long subCloseAtMs_ = 0;    /// < delayed submenu close deadline (0 = none)
        int   subCloseKeep_ = -1;       /// < number of submenu levels to keep when the delayed close fires

        // ---- Appearance (user-overridable) ----
        bool  scrimEnabled_ = false;    /// < whether to paint the modal scrim (off by default -- capture is unrelated to it)
        float menuWidthOverride_ = 0.0f;  /// < panel width override (0 = automatic)
        float itemHeightOverride_ = 0.0f; /// < explicit row height (0 = follow theme)
        float themeItemHeight_ = 30.0f;   /// < row height from the theme (injected by ApplyTheme)

        Color4f itemHoverColor_{ 0.0f, 0.0f, 0.0f, 0.0f };   /// < highlighted row background color
        Color4f separatorColor_{ 0.0f, 0.0f, 0.0f, 0.0f };   /// < separator color
        Color4f scrimColor_{ 0.0f, 0.0f, 0.0f, 0.0f };       /// < scrim color

        BoxStyle  panelBox_;           /// < panel box (theme-injected, user can modify further)
        TextStyle itemTextStyle_;      /// < menu item text style (theme-injected)
        TextStyle shortcutTextStyle_;  /// < shortcut hint text style (theme-injected)

        // Callbacks (std::function is movable, moved along with the implicit move constructor by AddWidget)
        ItemSelectedAction onSelected_;       /// < activation callback (with index)
        SelfAction         onSelectedSelf_;   /// < activation callback (self only)
        SelfAction         onClosed_;         /// < close notification (lifecycle)
        std::unique_ptr<OverlayWindow> overlay_; /// < native carrier (non-null only on platforms with desktop Popup capability)
    };

} // namespace Kit
