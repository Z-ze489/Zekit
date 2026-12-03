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

    // ===================================================================
    //  How a widget declares its style slot
    // ===================================================================
    //  A widget opts into global styling by declaring, in its own class body:
    //
    //      static ButtonStyle& StyleSlot(Theme& t) { return t.button; }
    //
    //  The declaration lives ON the widget, next to its ApplyTheme, for one
    //  reason: only the widget knows which Theme member it actually reads.
    //  A central table would have to guess, and the guesses that look right are
    //  exactly the ones that are wrong -- Drawer derives from Panel (which has
    //  no style at all) yet reads SubWindowStyle for its shadow; Pagination
    //  derives from ItemStripBase yet colors its own pager from "onPrimary".
    //
    //  Consequences, all deliberate:
    //   - The declaration is inherited: `class MyButton : Button` and
    //     `EditableComboBox : ComboBox` need no extra line.
    //   - A widget that overrides the inherited slot (CodeEditor ->
    //     Theme::code, NumberBox -> Theme::numberBox) says so itself.
    //   - A type that reads no theme section (Panel, ScrollView, LayoutBase)
    //     simply has no StyleSlot, and `Kit::style<T>` is a compile error --
    //     not a silently ignored call.
    //   - Adding a new widget does not require touching this header at all.

    namespace Detail {
        template <class T, class = void>
        struct StyleSlotOf {
            static constexpr bool value = false;
            using Type = void;          // keeps `style<T>` diagnosable for T without a slot
        };

        template <class T>
        struct StyleSlotOf<T, std::void_t<decltype(T::StyleSlot(std::declval<Theme&>()))>> {
            static constexpr bool value = true;
            using Type = std::remove_reference_t<decltype(T::StyleSlot(std::declval<Theme&>()))>;
        };
    }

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
        // type at once; T::StyleSlot is what recovers the concrete type at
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
     * @tparam T   widget class declaring `static XxxStyle& StyleSlot(Theme&)`.
     * @tparam Tag any complete type identifying the variant; `void` (default)
     *             is the unnamed style every instance uses when it picks none.
     *
     * @details
     * `Style` is whatever T's own StyleSlot returns (Button -> ButtonStyle,
     * Card -> CardStyle, ...), so a patch lambda gets the exact section type
     * and a typo such as `s.textt.size` fails to compile instead of silently
     * doing nothing.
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
        static_assert(Detail::StyleSlotOf<T>::value,
            "Kit::style<T>: this type declares no style slot, so it has no global "
            "style. Layout carriers (Panel, ScrollView, LayoutBase) are styled "
            "through the widgets they hold. A widget that does read a theme "
            "section declares `static XxxStyle& StyleSlot(Theme& t)`.)");

        using Style = typename Detail::StyleSlotOf<T>::Type;

        /// Replaces the section with `s` for every instance of T using this tag.
        static void Set(const Style& s) {
            Detail::GlobalStyleTable::Instance().AddTheme(
                TypeKey(), TagKey(),
                [s](Theme& t) { T::StyleSlot(t) = s; },
                /*replace=*/true);
            Detail::NotifyGlobalStyleChanged();
        }

        /// Tweaks the active theme's section: only what `patch` touches changes.
        static void Set(std::function<void(Style&)> patch) { Patch(std::move(patch)); }

        /// Appends a tweak on top of the existing overrides of this pair.
        static void Patch(std::function<void(Style&)> patch) {
            if (!patch) return;
            Detail::GlobalStyleTable::Instance().AddTheme(
                TypeKey(), TagKey(),
                [patch](Theme& t) { patch(T::StyleSlot(t)); },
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
    struct GlobalStyleHandle : GlobalStyle<T, Tag> {
        // Inherits Style, Set, Patch, SetGeometry, Reset and Has. Deriving (not
        // re-declaring) is what makes `style<Panel>` report the friendly
        // static_assert above instead of "forming reference to void".
        using Base = GlobalStyle<T, Tag>;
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
