/// @file ZeMenuBar.h
/// @brief Kit::MenuBar: VS-style top bar with leading, drop-down menu, free widget, and right areas;
/// optional window drag.
/// Call SetWindowDragEnabled(true) only in borderless mode;

#pragma once
#include "ZeLayoutBase.h"     // LayoutBase: horizontal container + DoLayout hook
#include "ZeMenuModal.h"
#include "ZeTheme.h"   // the StyleSlot return type     // MenuModal / MenuItem: the drop-down menu body and data

#include <string>
#include <vector>

namespace Kit {

    /// @brief Menu bar theme section: `MenuBarStyle` (defined in `ZeTheme.h`, same convention as `ToastStyle`)
    /// Bar body is a surface background strip with a 1px bottom divider line;
    /// menu titles are internal regions, not child widgets,
    /// so title hover background, padding and corner radius are a separate set.

    /// @brief VS-style custom menu bar: drop-down menu area + free widget area + optional window drag
    class MenuBar : public LayoutBase {
    public:
        // Theme section patched by Kit::style<MenuBar>;
        // declared by the widget so a type is never given a section it does not read.
        static MenuBarStyle& StyleSlot(Theme& t) { return t.menubar; }
        /// @brief Constructs the menu bar (horizontal single line; padding and spacing preset to the VS look)
        /// @note A built-in light-theme menubar section is applied as default;
        /// ApplyTheme is injected again after attaching to a window.
        /// The drop-down is an internal child widget, entering and leaving the widget tree together with this widget.
        MenuBar();

        // Drop-down menu
        // @brief Adds a menu title and returns the menu index used by subsequent interfaces.
        // @note The title text is displayed as-is; write "File(F)" with the mnemonic parentheses directly.
        int AddMenu(std::string title);

        /// @brief Changes the title of a menu;
        /// if the menu is open, the title refreshes immediately and the drop-down is unaffected.
        void SetMenuTitle(int index, std::string title);

        /// @brief Replaces the drop-down content of a menu entirely (same semantics as `MenuModal::SetItems`)
        /// @note An out-of-range index is a silent no-op. Replacing content while open keeps the drop-down open and recomputes geometry from the new content.
        void SetMenuItems(int index, std::vector<MenuItem> items);

        /// @brief Enables / disables a menu (disabled: grayed out, cannot open; an already open one is unaffected)
        void SetMenuEnabled(int index, bool enabled);
        /// @brief Whether a menu is currently enabled (returns false if out of range)
        bool menuEnabled(int index) const;

        /// @brief Removes the index-th menu (removing while open also closes the drop-down)
        void RemoveMenu(int index);
        /// @brief Clears all menus (also closes the drop-down; does not touch the child widgets of the free widget area)
        void ClearMenus();

        /// @brief Number of menus
        int menuCount() const { return static_cast<int>(menus_.size()); }
        /// @brief Title of the index-th menu (returns an empty string if out of range)
        const std::string& menuTitle(int index) const;

        /// @brief Which menu's drop-down is currently open (-1 = none)
        int openedMenu() const { return openIndex_; }

        /// @brief Closes the currently open drop-down (idempotent no-op when none is open)
        void CloseMenu();

        // @brief Adds a child widget to the leading area (far left, before menu titles);
        // equivalent to AddChild plus a leading mark.
        // @return Reference to the widget in the tree.
        template<class T>
        T& AddLeading(T&& w) {
            T& r = AddChild(std::move(w));
            leadingZone_.push_back(&r);
            return r;
        }

        /// @brief Puts a child widget into / out of the leading area (call `AddChild` first, then this interface)
        /// @note Choose one of this and `AddLeading`;
        /// only recognizes widgets in the tree (the reference returned by AddChild).
        void SetLeading(Widget& w, bool on = true);
        /// @brief Whether a child widget belongs to the leading area
        bool isLeading(const Widget& w) const;

        /// @brief Adds a child widget and puts it in the right area (always packed to the right; = AddChild + right mark)
        /// @return Reference to the one in the tree (the stack copy has been moved out;
        /// use this return value to modify it later)
        template<class T>
        T& AddRight(T&& w) {
            T& r = AddChild(std::move(w));
            rightZone_.push_back(&r);
            return r;
        }

        /// @brief Puts a child widget into the right area (call `AddChild` first, then this interface)
        /// @note Choose one of this and `AddRight`;
        /// this interface suits "changing the segment of a widget already in the tree".
        /// WARNING: only recognizes widgets in the tree (the reference returned by AddChild);
        void SetRightAligned(Widget& w, bool on = true);
        /// @brief Whether a child widget belongs to the right area
        bool isRightAligned(const Widget& w) const;

        // @brief Turns "hold the blank area to drag the window" on / off (default off)
        // @note When enabled, a press on the menu bar's blank area (not on a title, not consumed by a child widget) drags the whole window;
        // presses on a title or consumed by a child widget are unaffected by this switch.
        void SetWindowDragEnabled(bool on) { dragEnabled_ = on;  RequestWindowRedraw();}
        /// @brief Whether window drag is currently enabled
        bool isWindowDragEnabled() const { return dragEnabled_; }

        // @brief Overrides the bar height (pixels; when not overridden uses the theme `menubar.barHeight`, default 38)
        // Values <= 12 are clamped to 12; triggers a window redraw.
        void SetBarHeight(float h) { barHeightOverride_ = (h > 12.0f) ? h : 12.0f;  RequestWindowRedraw();}
        /// @brief The currently effective bar height
        float barHeight() const;

        // @brief The bar's self-reported height = effective bar height (including top and bottom padding;
        // vertical padding preset to 0)
        // Width is not self-reported;
        // the parent container must stretch the bar to span the whole row (VBox horizontal stretch / SetFlexGrow(1)).
        float hintHeight() const override;

        // @brief Re-injects from the theme (bar body + title text + hover background + bar height)
        // @note The internal drop-down is a child widget;
        // the theme is recursively injected into it by the tree (this class does not forward it).
        void ApplyTheme(const Theme& t) override;

    protected:
        /// @brief Layout: leading area -> menu titles -> middle free widgets -> right area (packed to the right)
        /// @note Title rects are written to the cache here; paint and hit test only read the cache, so geometry must match.
        void DoLayout() override;

        /// @brief Paint: bar background + bottom divider line + each menu title (hover / open highlight)
        void Paint(FrameCollector& fc) const override;

        // ---- Interaction ----
        bool OnMousePress(MouseEvent& e) override;
        bool OnMouseMove(MouseEvent& e) override;
        void OnMouseLeave() override;

    private:
        /// @brief One menu (title + drop-down content + layout cache)
        struct MenuEntry {
            std::string           title;
            std::vector<MenuItem> items;
            bool  enabled = true;
            // Title rect in window absolute coordinates; written by DoLayout, read-only for paint and hit test.
            float x = 0.0f;
            float w = 0.0f;
        };

        /// @brief Internal drop-down: MenuModal plus one report to the host bar when closed outside the panel.
        /// OnMousePress runs the base class first (outside press closes and consumes), then reports the landing point to the bar.
        /// The bar checks whether that point is another title and opens it if so.
        class BarMenu : public MenuModal {
        public:
            BarMenu() = default;
        protected:
            bool OnMousePress(MouseEvent& e) override;
        };

        // Internal
        // @brief Title text width (measures real glyphs if a window exists, otherwise estimates from font size as fallback)
        float titleTextWidth(const MenuEntry& m) const;
        /// @brief Which menu title the landing point is on (-1 = not on any title; reads the layout cache)
        int   titleAtPoint(float px, float py) const;
        /// @brief Opens the drop-down of the index-th menu directly below the title; closes it first if already open.
        void  OpenDropdown(int index);
        /// @brief The drop-down was closed by an "outside press": checks the landing point and switches to another title (if any)
        /// @note Reported by `BarMenu::OnMousePress`;
        /// `wasOpen` distinguishes "clicking the open title = close" from "clicking another title = switch".
        void  menuClosedByOutsidePress(float mx, float my);
        /// @brief The currently effective bar height (override first -> theme -> default 38)
        float resolvedBarHeight() const;
        /// @brief Requests a repaint (silently skips when no window is available)
        void  requestRepaint();

        // ---- Data (moves with the value;
        // pointer members point to heap objects in the tree, moving does not invalidate them) ----
        std::vector<MenuEntry> menus_;
        MenuModal* menu_ = nullptr;          /// < Internal drop-down (tree object created by AddChild)
        std::vector<Widget*> leadingZone_;   /// < Leading area members (far left, before the menu titles)
        std::vector<Widget*> rightZone_;     /// < Right area members (stable pointers after AddChild)

        // ---- State ----
        int  openIndex_ = -1;                /// < Open menu (-1 = none)
        int  hoverIndex_ = -1;               /// < Hovered title (-1 = none)
        bool dragEnabled_ = false;           /// < Window drag (default off)

        // ---- Appearance (theme injection + override) ----
        BoxStyle  barBox_;                   /// < Bar body (theme injection)
        TextStyle titleStyle_;               /// < Title text (theme injection)
        Color4f   titleHover_{ 0.0f, 0.0f, 0.0f, 0.0f };
        float     titlePadX_ = 10.0f;
        float     titleRadius_ = 5.0f;
        float     themeBarHeight_ = 38.0f;   /// < Bar height from the theme
        float     barHeightOverride_ = 0.0f; /// < User override (0 = no override)
    };

} // namespace Kit
