/**
 * @file ZeGlobalStyle.h
 * @brief Global per-widget-TYPE style overrides + the per-instance opt-out switch.
 *
 * @details
 * The theme system answers "what does the whole UI look like". This header answers a
 * different question: "I want every Button in the application to look like X, without
 * copying the same ten setters into every call site".
 *
 * Two pieces, and they work at different granularities:
 *
 *  1. GLOBAL, PER TYPE -- `style<Kit::Button>.Set(...)` writes one style into a
 *     process-wide table keyed by "the widget type". Every window created afterwards
 *     (and every window still alive, since the table notifies them) injects that style
 *     into all of its Buttons. The style type is deduced from the widget type, so the
 *     caller never names it:
 *
 *         Kit::style<Kit::Button>.Set([](Kit::ButtonStyle& s) {
 *             s.box.radiusMode = Kit::RadiusMode::Capsule;
 *             s.box.colors.get(Kit::WidgetState::Normal).background =
 *                 Kit::Color4f::FromHex(0x2563EB);
 *         });
 *
 *     `Set(style)` replaces the whole section; `Set(patch)` / `Patch(patch)` keep the
 *     current theme's values and change only what the lambda touches -- that is the
 *     form to use when the override should still follow light / dark themes.
 *
 *  2. PER INSTANCE -- `Widget::SetUseGlobalStyle(false)` detaches ONE widget from the
 *     global table. That widget keeps following the window's plain theme, while every
 *     sibling of the same type keeps the global override. The flag moves with the
 *     widget value, so it can be set before `AddWidget`.
 *
 * Why the override is applied to a COPY of the theme instead of being stored on each
 * widget: every widget's ApplyTheme already knows how to pull its own section out of a
 * Theme (that is the entire point of ZeTheme.h). Folding the global overrides into a
 * theme copy BEFORE injection means all 60+ widgets participate with zero changes to
 * their ApplyTheme implementations -- and the overrides automatically survive theme
 * switches, dark-mode flips, and child windows, because all of those paths rebuild the
 * theme and re-inject it.
 *
 * Lifetime / threading: the table is a process-wide singleton (that is what "global"
 * means here; the Theme itself is still per window, see ZeTheme.h). Calls are expected
 * on the UI thread. Mutating the table walks every live window and re-injects styles,
 * which is the same work a theme switch does -- call it during setup, not per frame.
 *
 * @see ZeTheme.h the theme data table these overrides are folded into
 * @see ZeWidget.h SetUseGlobalStyle (the per-instance switch)
 */

#pragma once
#include <functional>
#include <mutex>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ZeTheme.h"

namespace Kit {

    // ===================================================================
    //  Widget type -> its theme section
    // ===================================================================
    //  One line per style-bearing widget. The primary template stays
    //  undefined on purpose: asking for the global style of a widget that
    //  has no theme section (Panel, ScrollView -- pure layout carriers) is a
    //  compile error, not a silent no-op.
    //
    //  The mapping mirrors what each widget's ApplyTheme actually reads, so
    //  an override can never drift from the injection path. Widgets that
    //  share a section on purpose (Checkbox / RadioButton -> checkbox,
    //  Breadcrumb / Pagination / Steps -> itemStrip) share it here too:
    //  overriding one overrides the whole family, exactly like editing the
    //  Theme section by hand.

    class Avatar;
    class Badge;
    class Breadcrumb;
    class Button;
    class CanvasView;
    class Card;
    class Checkbox;
    class CodeEditor;
    class Collapse;
    class ColorPicker;
    class ComboBox;
    class DateTimePicker;
    class Divider;
    class DockPanel;
    class Drawer;
    class EditableComboBox;
    class FileDropZone;
    class GroupPanel;
    class Icon;
    class Image;
    class ImagePreview;
    class InputBox;
    class Label;
    class ListView;
    class Loading;
    class MenuBar;
    class MenuModal;
    class ModalDialog;
    class NumberBox;
    class Pagination;
    class PlotView;
    class ProgressBar;
    class RadioButton;
    class Rating;
    class Sidebar;
    class Slider;
    class Splitter;
    class StatusBar;
    class Steps;
    class Switch;
    class TableView;
    class TabView;
    class TextArea;
    class TimePicker;
    class Toast;
    class ToolBar;
    class Tooltip;
    class TreeView;
    class Watermark;

    // Primary template deliberately left UNDEFINED: a widget without a theme
    // section (Panel / ScrollView -- pure layout carriers) has no global style,
    // and asking for one should be a compile error rather than a silent no-op.
    template <class T> struct ThemeSection;

    template <> struct ThemeSection<Button>           { using Style = ButtonStyle;        static constexpr Style Theme::* Member = &Theme::button; };
    template <> struct ThemeSection<Label>            { using Style = LabelStyle;         static constexpr Style Theme::* Member = &Theme::label; };
    template <> struct ThemeSection<InputBox>         { using Style = InputStyle;         static constexpr Style Theme::* Member = &Theme::input; };
    template <> struct ThemeSection<TextArea>         { using Style = InputStyle;         static constexpr Style Theme::* Member = &Theme::input; };
    template <> struct ThemeSection<CodeEditor>       { using Style = CodeStyle;          static constexpr Style Theme::* Member = &Theme::code; };
    template <> struct ThemeSection<Card>             { using Style = CardStyle;          static constexpr Style Theme::* Member = &Theme::card; };
    template <> struct ThemeSection<Checkbox>         { using Style = CheckboxStyle;      static constexpr Style Theme::* Member = &Theme::checkbox; };
    template <> struct ThemeSection<RadioButton>      { using Style = CheckboxStyle;      static constexpr Style Theme::* Member = &Theme::checkbox; };
    template <> struct ThemeSection<ProgressBar>      { using Style = ProgressStyle;      static constexpr Style Theme::* Member = &Theme::progress; };
    template <> struct ThemeSection<Slider>           { using Style = SliderStyle;        static constexpr Style Theme::* Member = &Theme::slider; };
    template <> struct ThemeSection<ComboBox>         { using Style = ComboStyle;         static constexpr Style Theme::* Member = &Theme::combo; };
    template <> struct ThemeSection<EditableComboBox> { using Style = ComboStyle;         static constexpr Style Theme::* Member = &Theme::combo; };
    template <> struct ThemeSection<MenuModal>        { using Style = MenuStyle;          static constexpr Style Theme::* Member = &Theme::menu; };
    template <> struct ThemeSection<Tooltip>          { using Style = TooltipStyle;       static constexpr Style Theme::* Member = &Theme::tooltip; };
    template <> struct ThemeSection<Toast>            { using Style = ToastStyle;         static constexpr Style Theme::* Member = &Theme::toast; };
    template <> struct ThemeSection<MenuBar>          { using Style = MenuBarStyle;       static constexpr Style Theme::* Member = &Theme::menubar; };
    template <> struct ThemeSection<Splitter>         { using Style = SplitterStyle;      static constexpr Style Theme::* Member = &Theme::splitter; };
    template <> struct ThemeSection<ListView>         { using Style = ListStyle;          static constexpr Style Theme::* Member = &Theme::list; };
    template <> struct ThemeSection<TabView>          { using Style = TabStyle;           static constexpr Style Theme::* Member = &Theme::tab; };
    template <> struct ThemeSection<TableView>        { using Style = TableStyle;         static constexpr Style Theme::* Member = &Theme::table; };
    template <> struct ThemeSection<TreeView>         { using Style = TreeStyle;          static constexpr Style Theme::* Member = &Theme::tree; };
    template <> struct ThemeSection<DockPanel>        { using Style = DockPanelStyle;     static constexpr Style Theme::* Member = &Theme::dockPanel; };
    template <> struct ThemeSection<Sidebar>          { using Style = SurfaceStyle;       static constexpr Style Theme::* Member = &Theme::sidebar; };
    template <> struct ThemeSection<Drawer>           { using Style = SurfaceStyle;       static constexpr Style Theme::* Member = &Theme::drawer; };
    template <> struct ThemeSection<ToolBar>          { using Style = SurfaceStyle;       static constexpr Style Theme::* Member = &Theme::toolbar; };
    template <> struct ThemeSection<StatusBar>        { using Style = SurfaceStyle;       static constexpr Style Theme::* Member = &Theme::statusBar; };
    template <> struct ThemeSection<NumberBox>        { using Style = NumberBoxStyle;     static constexpr Style Theme::* Member = &Theme::numberBox; };
    template <> struct ThemeSection<DateTimePicker>   { using Style = DatePickerStyle;    static constexpr Style Theme::* Member = &Theme::datePicker; };
    template <> struct ThemeSection<ColorPicker>      { using Style = ColorPickerStyle;   static constexpr Style Theme::* Member = &Theme::colorPicker; };
    template <> struct ThemeSection<Collapse>         { using Style = CollapseStyle;      static constexpr Style Theme::* Member = &Theme::collapse; };
    template <> struct ThemeSection<Breadcrumb>       { using Style = ItemStripStyle;     static constexpr Style Theme::* Member = &Theme::itemStrip; };
    template <> struct ThemeSection<Pagination>       { using Style = ItemStripStyle;     static constexpr Style Theme::* Member = &Theme::itemStrip; };
    template <> struct ThemeSection<Steps>            { using Style = ItemStripStyle;     static constexpr Style Theme::* Member = &Theme::itemStrip; };
    template <> struct ThemeSection<Divider>          { using Style = DividerStyle;       static constexpr Style Theme::* Member = &Theme::divider; };
    template <> struct ThemeSection<Badge>            { using Style = BadgeStyle;         static constexpr Style Theme::* Member = &Theme::badge; };
    template <> struct ThemeSection<Avatar>           { using Style = AvatarStyle;        static constexpr Style Theme::* Member = &Theme::avatar; };
    template <> struct ThemeSection<Icon>             { using Style = IconStyle;          static constexpr Style Theme::* Member = &Theme::icon; };
    template <> struct ThemeSection<Image>            { using Style = ImageStyle;         static constexpr Style Theme::* Member = &Theme::image; };
    template <> struct ThemeSection<ImagePreview>     { using Style = ImagePreviewStyle;  static constexpr Style Theme::* Member = &Theme::imagePreview; };
    template <> struct ThemeSection<CanvasView>       { using Style = CanvasStyle;        static constexpr Style Theme::* Member = &Theme::canvas; };
    template <> struct ThemeSection<GroupPanel>       { using Style = GroupPanelStyle;    static constexpr Style Theme::* Member = &Theme::groupPanel; };
    template <> struct ThemeSection<TimePicker>       { using Style = TimePickerStyle;    static constexpr Style Theme::* Member = &Theme::timePicker; };
    template <> struct ThemeSection<Rating>           { using Style = RatingStyle;        static constexpr Style Theme::* Member = &Theme::rating; };
    template <> struct ThemeSection<Switch>           { using Style = SwitchStyle;        static constexpr Style Theme::* Member = &Theme::toggleSwitch; };
    template <> struct ThemeSection<Watermark>        { using Style = WatermarkStyle;     static constexpr Style Theme::* Member = &Theme::watermark; };
    template <> struct ThemeSection<Loading>          { using Style = LoadingStyle;       static constexpr Style Theme::* Member = &Theme::loading; };
    template <> struct ThemeSection<FileDropZone>     { using Style = FileDropZoneStyle;  static constexpr Style Theme::* Member = &Theme::fileDropZone; };
    template <> struct ThemeSection<ModalDialog>      { using Style = ModalDialogStyle;   static constexpr Style Theme::* Member = &Theme::modalDialog; };
    template <> struct ThemeSection<PlotView>         { using Style = BoxStyle;           static constexpr Style Theme::* Member = &Theme::plot; };

    // ===================================================================
    //  Process-wide override table
    // ===================================================================

    namespace Detail {

        // One entry per overridden widget type, applied in registration order.
        // Stored type-erased (Theme& -> void) because the table must hold every
        // style type at once; ThemeSection<T> is what recovers the concrete
        // type at the call site.
        class GlobalStyleTable {
        public:
            static GlobalStyleTable& Instance() {
                static GlobalStyleTable table;
                return table;
            }

            void Add(std::type_index key, std::function<void(Theme&)> apply, bool replace) {
                std::lock_guard<std::mutex> lock(mutex_);
                auto& list = entries_[key];
                if (replace) list.clear();
                list.push_back(std::move(apply));
            }

            void Erase(std::type_index key) {
                std::lock_guard<std::mutex> lock(mutex_);
                entries_.erase(key);
            }

            void Clear() {
                std::lock_guard<std::mutex> lock(mutex_);
                entries_.clear();
            }

            bool Has(std::type_index key) const {
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = entries_.find(key);
                return it != entries_.end() && !it->second.empty();
            }

            // Folds every registered override into `t`. Takes a snapshot under
            // the lock, then runs the callbacks outside it: a callback that
            // ends up touching the table (a nested Set) must not deadlock.
            void ApplyTo(Theme& t) const {
                std::vector<std::function<void(Theme&)>> snapshot;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    for (const auto& kv : entries_)
                        snapshot.insert(snapshot.end(), kv.second.begin(), kv.second.end());
                }
                for (const auto& fn : snapshot)
                    if (fn) fn(t);
            }

        private:
            mutable std::mutex mutex_;
            std::unordered_map<std::type_index, std::vector<std::function<void(Theme&)>>> entries_;
        };

        // Fills `theme` with the global overrides. Called by Kit::Window right
        // after it copies the active theme, before injecting widgets.
        inline void ApplyGlobalStyles(Theme& theme) {
            GlobalStyleTable::Instance().ApplyTo(theme);
        }

        // Implemented in Zekit.cpp: re-injects styles in every live window so a
        // table mutation takes effect immediately instead of "next theme switch".
        void NotifyGlobalStyleChanged();

    } // namespace Detail

    // ===================================================================
    //  GlobalStyle<T> -- static form
    // ===================================================================

    /**
     * @brief Global style override for one widget type.
     *
     * @tparam T widget class with a theme section (see ThemeSection above).
     *
     * @details
     * `Style` is deduced from T (Button -> ButtonStyle, Card -> CardStyle, ...), so a
     * patch lambda gets the exact section type and a typo such as
     * `s.textt.size` fails to compile instead of silently doing nothing.
     *
     * Semantics:
     *  - Set(const Style&)  -- replace. The section becomes exactly this value,
     *                          independent of the active theme (a "brand lock").
     *  - Set(patch)         -- tweak. Starts from the active theme's section and runs
     *                          the lambda, so the result still follows light / dark
     *                          (change only the radius, keep themed colors).
     *  - Patch(patch)       -- same as Set(patch), but does not clear earlier entries;
     *                          patches stack in registration order.
     *  - Reset()            -- drop every override for this type.
     *  - Has()              -- whether this type currently has any override.
     *
     * All of them re-inject the live windows, so the change is visible immediately.
     * Each call is O(number of overridden types); call during setup, not per frame.
     */
    template <class T>
    struct GlobalStyle {
        using Style = typename ThemeSection<T>::Style;

        /// Replaces the section with `s` for every instance of T (in every window).
        static void Set(const Style& s) {
            auto member = ThemeSection<T>::Member;
            Detail::GlobalStyleTable::Instance().Add(
                Key(),
                [member, s](Theme& t) { t.*member = s; },
                /*replace=*/true);
            Detail::NotifyGlobalStyleChanged();
        }

        /// Tweaks the active theme's section: only what `patch` touches changes.
        static void Set(std::function<void(Style&)> patch) { Patch(std::move(patch)); }

        /// Appends a tweak on top of the existing overrides for this type.
        static void Patch(std::function<void(Style&)> patch) {
            if (!patch) return;
            auto member = ThemeSection<T>::Member;
            Detail::GlobalStyleTable::Instance().Add(
                Key(),
                [member, patch](Theme& t) { patch(t.*member); },
                /*replace=*/false);
            Detail::NotifyGlobalStyleChanged();
        }

        /// Drops the override for this type (the theme section applies again).
        static void Reset() {
            Detail::GlobalStyleTable::Instance().Erase(Key());
            Detail::NotifyGlobalStyleChanged();
        }

        /// Whether this type currently has a global override.
        static bool Has() { return Detail::GlobalStyleTable::Instance().Has(Key()); }

    private:
        static std::type_index Key() { return std::type_index(typeid(T)); }
    };

    // ===================================================================
    //  style<T> -- the call form
    // ===================================================================
    //  A variable template, so the caller writes
    //      Kit::style<Kit::Button>.Set(...)
    //  which reads like "the Button style", and the compiler still resolves
    //  the section type from the widget type. Thin forwarding to GlobalStyle<T>;
    //  the two spellings are interchangeable.

    template <class T>
    struct GlobalStyleHandle {
        using Style = typename ThemeSection<T>::Style;

        void Set(const Style& s) const { GlobalStyle<T>::Set(s); }
        void Set(std::function<void(Style&)> patch) const { GlobalStyle<T>::Patch(std::move(patch)); }
        void Patch(std::function<void(Style&)> patch) const { GlobalStyle<T>::Patch(std::move(patch)); }
        void Reset() const { GlobalStyle<T>::Reset(); }
        bool Has() const { return GlobalStyle<T>::Has(); }
    };

    template <class T>
    inline constexpr GlobalStyleHandle<T> style{};

} // namespace Kit
