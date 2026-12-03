/**
 * @file ZeGlobalStyle.h
 * @brief Global per-widget-TYPE styles, keyed by C++ TYPES (a "style tag"),
 *        plus geometry overrides and the per-instance switches.
 *
 * @details
 * The theme system answers "what does the whole UI look like". This header
 * answers two more questions:
 *
 *   "I want every Button in the application to look like X" -- without copying
 *   the same ten setters into every call site; and
 *
 *   "give me two or three button styles and let each instance pick one".
 *
 * A style is identified by a C++ TYPE, never by a string. That is the Qt model
 * (QStyle is a class, not a name), and it keeps everything compile-checked:
 * a typo is an unknown type, not a silently ignored string. There is no
 * stylesheet text and no runtime property bag anywhere in this design.
 *
 *      // 1. A tag type per style variant. Plain empty structs; the tag carries
 *      //    identity only, the values live in the ButtonStyle section.
 *      struct PrimaryButton {};
 *      struct GhostButton {};
 *
 *      // 2. The unnamed default for every Button (tag = void):
 *      Kit::style<Kit::Button>.Set([](Kit::ButtonStyle& s) {
 *          s.box.radiusMode = Kit::RadiusMode::Capsule;
 *          s.text.font.pixelSize = 15;               // font size lives here
 *      });
 *
 *      // 3. Two variants, each a (widget type, tag type) pair:
 *      Kit::style<Kit::Button, PrimaryButton>.Set([](Kit::ButtonStyle& s) {
 *          s.box.colors.get(Kit::WidgetState::Normal).background =
 *              Kit::Color4f::FromHex(0x2563EB);
 *          s.text.font.pixelSize = 18;
 *      });
 *      Kit::style<Kit::Button, GhostButton>.Set(...);
 *
 *      // 4. Each instance picks one at compile time:
 *      Kit::Button ok("OK");
 *      ok.SetStyle<PrimaryButton>();
 *      Kit::Button cancel("Cancel");                 // no tag -> the default
 *
 *      // 5. Geometry (size only -- position belongs to layout):
 *      Kit::style<Kit::Button>.SetGeometry({ 120.0f, 36.0f });
 *      Kit::style<Kit::Button, PrimaryButton>.SetGeometry({ 132.0f, 38.0f });
 *
 * Mapping to Qt, for orientation (Zekit has no stylesheet text and no runtime
 * property bag -- both are replaced by types and setters):
 *
 *      QSS / Qt                                Zekit
 *      QPushButton { ... }                     style<Kit::Button>.Set(...)
 *      QPushButton[class="primary"] { ... }    style<Kit::Button, Primary>::Set(...)
 *      btn->setProperty("class","primary")     btn.SetStyle<Primary>()
 *      btn->setStyleSheet("...")               btn.SetBoxStyle(...)  (existing per-instance)
 *
 * Specificity follows the same order: type default, then the tag, then whatever
 * the instance set itself. A tagged style is the unnamed default PLUS its own
 * patches, so "set the house style once, then describe only the differences"
 * works the way CSS classes do. The tables are independent: resetting a tag
 * leaves the unnamed default alone.
 *
 * Per-instance escape hatch: `Widget::SetUseGlobalStyle(false)` detaches ONE
 * widget from every global entry (theme and geometry). `Widget::ClearStyle()`
 * drops its tag. All flags move with the widget value, so they can be set
 * before `AddWidget`.
 *
 * Why the theme part is applied to a COPY of the theme instead of being stored
 * on each widget: every widget's ApplyTheme already knows how to pull its own
 * section out of a Theme (that is the entire point of ZeTheme.h). Folding the
 * overrides into a theme copy BEFORE injection means all 60+ widgets participate
 * with zero changes to their ApplyTheme implementations -- and the overrides
 * automatically survive theme switches, dark-mode flips and child windows,
 * because all of those paths rebuild the theme and re-inject it.
 *
 * Geometry is the one part that cannot ride on a Theme copy (a Theme describes
 * looks, not widget size), so it is applied separately after injection, and
 * matched with dynamic_cast so a user-derived `class MyButton : Button` still
 * picks up the Button geometry.
 *
 * Lifetime / threading: the table is a process-wide singleton (that is what
 * "global" means here; the Theme itself is still per window, see ZeTheme.h).
 * Calls are expected on the UI thread. Mutating the table walks every live
 * window and re-injects styles -- call it during setup, not per frame.
 *
 * @see ZeTheme.h   the theme data table these overrides are folded into
 * @see ZeWidget.h  SetUseGlobalStyle / SetStyle / ClearStyle
 */

#pragma once
#include <algorithm>
#include <cfloat>
#include <functional>
#include <mutex>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ZeTheme.h"
#include "ZeWidget.h"

namespace Kit {

    // ===================================================================
    //  Style tags
    // ===================================================================
    //  A tag is any complete type; it is never instantiated. `void` is the
    //  unnamed default for every widget type, which is why `style<Button>`
    //  (one template argument) keeps meaning "the Button style".

    namespace Detail {
        inline const std::type_index kDefaultStyleTag = std::type_index(typeid(void));
    }

    // ===================================================================
    //  Geometry override (size only, no position)
    // ===================================================================
    //  A negative value means "leave this dimension alone". Position is
    //  deliberately absent: where a widget sits is the parent layout's answer,
    //  and a global rule for it would fight every container in the library.
    //
    //  Aggregated literally (`{ 120.0f, 36.0f }` = width 120, height 36) so
    //  the common case needs no designated initializers.

    struct WidgetGeometry {
        float width     = -1.0f;   /// < preferred width  (-1 = keep current)
        float height    = -1.0f;   /// < preferred height (-1 = keep current)
        float minWidth  = -1.0f;   /// < min width   (-1 = keep current; applied with minHeight as a pair)
        float minHeight = -1.0f;   /// < min height  (-1 = keep current)
        float maxWidth  = -1.0f;   /// < max width   (-1 = keep current)
        float maxHeight = -1.0f;   /// < max height  (-1 = keep current)
    };

    // ===================================================================
    //  Widget type -> its theme section
    // ===================================================================
    //  One line per style-bearing widget. The primary template stays undefined
    //  on purpose: asking for the global style of a widget that has no theme
    //  section (Panel, ScrollView -- pure layout carriers) is a compile error,
    //  not a silent no-op.
    //
    //  The mapping mirrors what each widget's ApplyTheme actually reads, so an
    //  override can never drift from the injection path. Widgets that share a
    //  section on purpose (Checkbox / RadioButton -> checkbox, Breadcrumb /
    //  Pagination / Steps -> itemStrip) share it here too: overriding one
    //  overrides the whole family, exactly like editing the Theme section by hand.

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
    // section has no global style, and asking for one should be a compile error
    // rather than a silent no-op.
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

        // Applies one geometry spec to one widget. Lives here (not in a .cpp)
        // because it is pure Widget-interface work: min/max first, then the
        // size -- SetWidth clamps against the constraints, so the order matters.
        inline void ApplyGeometryTo(Widget& w, const WidgetGeometry& g) {
            // Snapshot the pre-override size intent once; Pop restores it when
            // the override goes away (idempotent, see Widget::PushGlobalGeometry).
            w.PushGlobalGeometry();

            if (g.minWidth >= 0.0f || g.minHeight >= 0.0f) {
                w.SetMinSize(g.minWidth  >= 0.0f ? g.minWidth  : w.minWidth(),
                             g.minHeight >= 0.0f ? g.minHeight : w.minHeight());
            }
            if (g.maxWidth >= 0.0f || g.maxHeight >= 0.0f) {
                w.SetMaxSize(g.maxWidth  >= 0.0f ? g.maxWidth  : w.maxWidth(),
                             g.maxHeight >= 0.0f ? g.maxHeight : w.maxHeight());
            }
            if (g.width  >= 0.0f) w.SetWidth(g.width);
            if (g.height >= 0.0f) w.SetHeight(g.height);
        }

        // One entry per (widget type, style tag) pair, applied in registration
        // order. Stored type-erased because the table must hold every style
        // type at once; ThemeSection<T> is what recovers the concrete type at
        // the call site. `void` as the tag means the unnamed default.
        //
        // Theme patches and geometry live in separate tables on purpose: theme
        // patches are merged into a Theme copy and picked up by every widget's
        // virtual ApplyTheme (so derived widgets inherit them for free), while
        // geometry has to be pushed into instances and therefore needs a
        // dynamic_cast matcher to cover user-derived classes.
        class GlobalStyleTable {
        public:
            using TypeKey = std::type_index;
            using TagKey  = std::type_index;

            static GlobalStyleTable& Instance() {
                static GlobalStyleTable table;
                return table;
            }

            // ---- theme patches -------------------------------------------------

            void AddTheme(TypeKey type, TagKey tag,
                          std::function<void(Theme&)> patch, bool replace) {
                std::lock_guard<std::mutex> lock(mutex_);
                auto& list = theme_[type][tag];
                if (replace) list.clear();
                list.push_back(std::move(patch));
            }

            void EraseTheme(TypeKey type, TagKey tag) {
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = theme_.find(type);
                if (it == theme_.end()) return;
                it->second.erase(tag);
                if (it->second.empty()) theme_.erase(it);
            }

            void EraseThemeType(TypeKey type) {
                std::lock_guard<std::mutex> lock(mutex_);
                theme_.erase(type);
            }

            bool HasTheme(TypeKey type, TagKey tag) const {
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = theme_.find(type);
                if (it == theme_.end()) return false;
                auto jt = it->second.find(tag);
                return jt != it->second.end() && !jt->second.empty();
            }

            // Folds the unnamed default and then `tag` into `t`. Tagged entries
            // go last so a variant wins over the base for the fields it touches.
            // Snapshots under the lock, runs callbacks outside it: a callback
            // that ends up touching the table (a nested Set) must not deadlock.
            void ApplyTheme(Theme& t, TagKey tag) const {
                std::vector<std::function<void(Theme&)>> base, named;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    for (const auto& kv : theme_) {
                        auto it = kv.second.find(kDefaultStyleTag);
                        if (it != kv.second.end())
                            base.insert(base.end(), it->second.begin(), it->second.end());
                        if (tag != kDefaultStyleTag) {
                            auto jt = kv.second.find(tag);
                            if (jt != kv.second.end())
                                named.insert(named.end(), jt->second.begin(), jt->second.end());
                        }
                    }
                }
                for (const auto& fn : base)  if (fn) fn(t);
                for (const auto& fn : named) if (fn) fn(t);
            }

            // ---- geometry ------------------------------------------------------

            struct GeometryEntry {
                TypeKey                              type;
                TagKey                               tag;
                std::function<bool(const Widget&)>   matches;
                std::function<void(Widget&)>         apply;
            };

            void AddGeometry(TypeKey type, TagKey tag,
                             std::function<bool(const Widget&)> matches,
                             std::function<void(Widget&)> apply, bool replace) {
                std::lock_guard<std::mutex> lock(mutex_);
                if (replace) {
                    geometry_.erase(
                        std::remove_if(geometry_.begin(), geometry_.end(),
                                       [&](const GeometryEntry& e) {
                                           return e.type == type && e.tag == tag;
                                       }),
                        geometry_.end());
                }
                geometry_.push_back({ type, tag, std::move(matches), std::move(apply) });
            }

            void EraseGeometry(TypeKey type, TagKey tag) {
                std::lock_guard<std::mutex> lock(mutex_);
                geometry_.erase(
                    std::remove_if(geometry_.begin(), geometry_.end(),
                                   [&](const GeometryEntry& e) {
                                       return e.type == type && e.tag == tag;
                                   }),
                    geometry_.end());
            }

            void EraseGeometryType(TypeKey type) {
                std::lock_guard<std::mutex> lock(mutex_);
                geometry_.erase(
                    std::remove_if(geometry_.begin(), geometry_.end(),
                                   [&](const GeometryEntry& e) { return e.type == type; }),
                    geometry_.end());
            }

            bool HasGeometry(TypeKey type, TagKey tag) const {
                std::lock_guard<std::mutex> lock(mutex_);
                for (const auto& e : geometry_)
                    if (e.type == type && e.tag == tag) return true;
                return false;
            }

            // Applies every matching geometry entry: unnamed defaults first,
            // then the tag this instance selected. Within each group the
            // registration order is kept, so a later entry wins -- and because
            // matching uses dynamic_cast, adding geometry for `Button` after
            // `ComboBox` is what makes `class MyButton : Button` get both.
            // Returns true when at least one entry matched (and was applied).
            bool ApplyGeometry(Widget& w) const {
                std::vector<std::function<void(Widget&)>> base, named;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    const TagKey tag = w.styleTag();
                    for (const auto& e : geometry_) {
                        if (!e.matches || !e.matches(w)) continue;
                        if (e.tag == kDefaultStyleTag) base.push_back(e.apply);
                        else if (e.tag == tag) named.push_back(e.apply);
                    }
                }
                if (base.empty() && named.empty()) return false;

                w.PushGlobalGeometry();
                for (const auto& fn : base)  if (fn) fn(w);
                for (const auto& fn : named) if (fn) fn(w);
                return true;
            }

            // ---- shared --------------------------------------------------------

            // Every non-default tag that appears in either table. Window uses it
            // to prebuild one Theme copy per style variant.
            std::vector<TagKey> Tags() const {
                std::vector<TagKey> out;
                auto addUnique = [&](TagKey t) {
                    if (t == kDefaultStyleTag) return;
                    for (TagKey e : out) if (e == t) return;
                    out.push_back(t);
                };
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    for (const auto& kv : theme_)
                        for (const auto& jt : kv.second)
                            addUnique(jt.first);
                    for (const auto& e : geometry_)
                        addUnique(e.tag);
                }
                return out;
            }

            void Clear() {
                std::lock_guard<std::mutex> lock(mutex_);
                theme_.clear();
                geometry_.clear();
            }

        private:
            mutable std::mutex mutex_;
            std::unordered_map<TypeKey,
                               std::unordered_map<TagKey,
                                                  std::vector<std::function<void(Theme&)>>>> theme_;
            std::vector<GeometryEntry> geometry_;
        };

        // Fills `theme` with the unnamed default plus the overrides of `tag`.
        // Called by Kit::Window right after it copies the active theme, before
        // injecting widgets.
        inline void ApplyGlobalStyles(Theme& theme, std::type_index tag = kDefaultStyleTag) {
            GlobalStyleTable::Instance().ApplyTheme(theme, tag);
        }

        // Pushes geometry into one instance (honouring its opt-out flag).
        // When no entry applies any more -- opt-out, tag cleared, table wiped --
        // the widget is restored to the size it had before the override, so
        // "remove the global style" really undoes the geometry.
        inline void ApplyGlobalGeometry(Widget& w) {
            if (!w.usesGlobalStyle()) {
                w.PopGlobalGeometry();
                return;
            }
            if (!GlobalStyleTable::Instance().ApplyGeometry(w))
                w.PopGlobalGeometry();
        }

        // Implemented in Zekit.cpp: re-injects styles in every live window so a
        // table mutation takes effect immediately instead of "next theme switch".
        void NotifyGlobalStyleChanged();

    } // namespace Detail

    // ===================================================================
    //  GlobalStyle<T, Tag> -- static form
    // ===================================================================

    /**
     * @brief Global style override for (widget type T, style tag Tag).
     *
     * @tparam T   widget class with a theme section (see ThemeSection above).
     * @tparam Tag any complete type identifying the variant; `void` (default)
     *             is the unnamed style every instance uses when it picks none.
     *
     * @details
     * `Style` is deduced from T (Button -> ButtonStyle, Card -> CardStyle, ...),
     * so a patch lambda gets the exact section type and a typo such as
     * `s.textt.size` fails to compile instead of silently doing nothing.
     *
     * Semantics:
     *  - Set(const Style&)   -- replace. The section becomes exactly this value,
     *                           independent of the active theme (a "brand lock").
     *  - Set(patch)          -- tweak. Starts from the active theme's section and
     *                           runs the lambda, so the result still follows
     *                           light / dark (change only the radius, keep colors).
     *  - Patch(patch)        -- same as Set(patch), but does not clear earlier
     *                           entries; patches stack in registration order.
     *  - SetGeometry(geo)    -- preferred/min/max size for every instance with
     *                           this tag (position is never touched).
     *  - Reset()             -- drop the overrides of THIS (type, tag) pair.
     *  - Has()               -- whether this pair has any override.
     *
     * All of them re-inject the live windows, so the change is visible
     * immediately. Each call is O(number of overridden types); call during
     * setup, not per frame.
     */
    template <class T, class Tag = void>
    struct GlobalStyle {
        using Style = typename ThemeSection<T>::Style;

        /// Replaces the section with `s` for every instance of T using this tag.
        static void Set(const Style& s) {
            auto member = ThemeSection<T>::Member;
            Detail::GlobalStyleTable::Instance().AddTheme(
                TypeKey(), TagKey(),
                [member, s](Theme& t) { t.*member = s; },
                /*replace=*/true);
            Detail::NotifyGlobalStyleChanged();
        }

        /// Tweaks the active theme's section: only what `patch` touches changes.
        static void Set(std::function<void(Style&)> patch) { Patch(std::move(patch)); }

        /// Appends a tweak on top of the existing overrides of this pair.
        static void Patch(std::function<void(Style&)> patch) {
            if (!patch) return;
            auto member = ThemeSection<T>::Member;
            Detail::GlobalStyleTable::Instance().AddTheme(
                TypeKey(), TagKey(),
                [member, patch](Theme& t) { patch(t.*member); },
                /*replace=*/false);
            Detail::NotifyGlobalStyleChanged();
        }

        /// Sets the geometry (size only) for every instance using this tag.
        static void SetGeometry(const WidgetGeometry& g) {
            // dynamic_cast, not typeid: a user-derived `class MyButton : Button`
            // must still pick up Button's geometry, matching how ApplyTheme's
            // virtual dispatch already reaches derived widgets.
            auto matches = [](const Widget& w) {
                return dynamic_cast<const T*>(&w) != nullptr;
            };
            auto apply = [g](Widget& w) { Detail::ApplyGeometryTo(w, g); };
            Detail::GlobalStyleTable::Instance().AddGeometry(
                TypeKey(), TagKey(), std::move(matches), std::move(apply), /*replace=*/true);
            Detail::NotifyGlobalStyleChanged();
        }

        /// Drops the overrides of this (type, tag) pair.
        static void Reset() {
            Detail::GlobalStyleTable::Instance().EraseTheme(TypeKey(), TagKey());
            Detail::GlobalStyleTable::Instance().EraseGeometry(TypeKey(), TagKey());
            Detail::NotifyGlobalStyleChanged();
        }

        /// Whether this (type, tag) pair currently has any override.
        static bool Has() {
            return Detail::GlobalStyleTable::Instance().HasTheme(TypeKey(), TagKey())
                || Detail::GlobalStyleTable::Instance().HasGeometry(TypeKey(), TagKey());
        }

    private:
        static std::type_index TypeKey() { return std::type_index(typeid(T)); }
        static std::type_index TagKey()  { return std::type_index(typeid(Tag)); }
    };

    // ===================================================================
    //  style<T, Tag> -- the call form
    // ===================================================================
    //  A variable template, so the caller writes
    //      Kit::style<Kit::Button>.Set(...)
    //      Kit::style<Kit::Button, PrimaryButton>.Set(...)
    //  which reads like "the Button style" (and "the primary Button style"),
    //  while the compiler still resolves the section type from the widget type.

    template <class T, class Tag = void>
    struct GlobalStyleHandle {
        using Style = typename ThemeSection<T>::Style;

        void Set(const Style& s) const { GlobalStyle<T, Tag>::Set(s); }
        void Set(std::function<void(Style&)> patch) const { GlobalStyle<T, Tag>::Patch(std::move(patch)); }
        void Patch(std::function<void(Style&)> patch) const { GlobalStyle<T, Tag>::Patch(std::move(patch)); }
        void SetGeometry(const WidgetGeometry& g) const { GlobalStyle<T, Tag>::SetGeometry(g); }
        void Reset() const { GlobalStyle<T, Tag>::Reset(); }
        bool Has() const { return GlobalStyle<T, Tag>::Has(); }
    };

    template <class T, class Tag = void>
    inline constexpr GlobalStyleHandle<T, Tag> style{};

    // Drops every global override of every type and tag. Handy in tests and in
    // "restore the stock look" settings; not something a running UI needs.
    inline void ClearGlobalStyles() {
        Detail::GlobalStyleTable::Instance().Clear();
        Detail::NotifyGlobalStyleChanged();
    }

} // namespace Kit
