#include "pch.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <set>
#include <string>
#include <typeinfo>
#include <unordered_map>
#if defined(__GNUG__)
#  include <cxxabi.h>
#endif

#if defined(_WIN32)
#  include <windows.h>
#endif

#include "include/ZeWidget.h"
#include "include/ZeTooltip.h"
#include "include/Zekit.h"
#include "include/ZeLog.h"
#include "include/ZeLayoutBase.h"
#include "ZeLayoutInternal.h"
#include "ZePaintCache.h"

namespace Kit {

    namespace {
        // ---- Widget liveness registry (see ZeWidget.h Detail::WidgetPointerAlive) ----
        // Sharded map: pointer -> monotonically increasing generation token. Reads use a
        // per-thread cache invalidated by a global epoch bump on destruction, so hot
        // accessor guards stay cheap while stale pointers still fail safely.
        struct WidgetRegistry {
            static constexpr std::size_t kShardCount = 64;
            struct Shard {
                std::mutex mutex;
                std::unordered_map<const Widget*, uint64_t> map;
            };
            std::array<Shard, kShardCount> shards;
            std::atomic<uint64_t> nextToken{ 1 };
            std::atomic<uint64_t> lifeEpoch{ 1 };

            Shard& shardFor(const Widget* p) {
                const uintptr_t h = (reinterpret_cast<uintptr_t>(p) >> 4) ^
                                    (reinterpret_cast<uintptr_t>(p) >> 12);
                return shards[h & (kShardCount - 1)];
            }
        };

        WidgetRegistry& GetWidgetRegistry() {
            static WidgetRegistry* r = new WidgetRegistry();   // leaked: safe during static teardown
            return *r;
        }

        struct AliveCache {
            static constexpr std::size_t kSlots = 256;
            uint64_t epoch = 0;
            const Widget* ptrs[kSlots] = {};
            uint64_t tokens[kSlots] = {};
        };
        thread_local AliveCache g_aliveCache;

        void RegisterWidgetAlive(const Widget* p) {
            if (!p) return;
            auto& reg = GetWidgetRegistry();
            auto& sh = reg.shardFor(p);
            const uint64_t token = reg.nextToken.fetch_add(1, std::memory_order_relaxed);
            {
                std::lock_guard<std::mutex> lock(sh.mutex);
                sh.map[p] = token ? token : 1;
            }
        }

        void UnregisterWidgetAlive(const Widget* p) {
            if (!p) return;
            auto& reg = GetWidgetRegistry();
            auto& sh = reg.shardFor(p);
            {
                std::lock_guard<std::mutex> lock(sh.mutex);
                sh.map.erase(p);
            }
            reg.lifeEpoch.fetch_add(1, std::memory_order_release);
        }
    }

    namespace Detail {
        namespace {
            bool LookupWidgetToken(const Widget* p, uint64_t& tokenOut) noexcept {
                tokenOut = 0;
                if (!p) return false;
                auto& reg = GetWidgetRegistry();
                const uint64_t ep = reg.lifeEpoch.load(std::memory_order_acquire);
                AliveCache& cache = g_aliveCache;
                const std::size_t slot =
                    ((reinterpret_cast<uintptr_t>(p) >> 4) ^
                     (reinterpret_cast<uintptr_t>(p) >> 12)) & (AliveCache::kSlots - 1);
                if (cache.epoch == ep && cache.ptrs[slot] == p) {
                    tokenOut = cache.tokens[slot];
                    return tokenOut != 0;
                }
                uint64_t token = 0;
                {
                    auto& sh = reg.shardFor(p);
                    std::lock_guard<std::mutex> lock(sh.mutex);
                    auto it = sh.map.find(p);
                    if (it != sh.map.end()) token = it->second;
                }
                if (token == 0) return false;
                if (cache.epoch != ep) {
                    cache.epoch = ep;
                    for (std::size_t i = 0; i < AliveCache::kSlots; ++i) cache.ptrs[i] = nullptr;
                }
                cache.ptrs[slot] = p;
                cache.tokens[slot] = token;
                tokenOut = token;
                return true;
            }
        }

        bool WidgetPointerAlive(const Widget* p) noexcept {
            uint64_t token = 0;
            return LookupWidgetToken(p, token);
        }

        uint64_t WidgetToken(const Widget* p) noexcept {
            uint64_t token = 0;
            return LookupWidgetToken(p, token) ? token : 0;
        }

        uint64_t WidgetLifeEpoch() noexcept {
            return GetWidgetRegistry().lifeEpoch.load(std::memory_order_acquire);
        }
    }

    Widget::LivenessToken::~LivenessToken() {
        UnregisterWidgetAlive(owner);
    }

    Widget::Widget() {
        liveness_.owner = this;
        RegisterWidgetAlive(this);
    }

    bool IsWidgetAlive(const Widget* w) noexcept {
        return Detail::WidgetPointerAlive(w);
    }

    namespace {
        // 全局布局轮版本号：hint 测量缓存的失效键（声明见 ZeWidget.h 的 LayoutEpochNow/BumpLayoutEpoch）。
        // 保守失效策略：任何布局输入变化都推进；RenderFrame 每帧布局轮开始再推进一次兜底，
        // 因此漏标失效点只会让缓存多活一帧，不会永久卡旧尺寸。
        std::atomic<std::uint64_t> g_layoutEpoch{ 1 };
        // 绘制脏标记版本号：任何控件缓存被标脏（MarkDirty/RequestWindowRedraw/InvalidatePaint）都推进。
        // 早退判定 O(1) 比较它，弥补“不遍历控件树就看不出控件 paintDirty_”的缺口。
        std::atomic<std::uint64_t> g_paintDirtyEpoch{ 1 };
        // 全量重绘代次：独立于脏标记代次，只增不减。RequestRedraw/invalidateAllPaint 推进它，
        // 不再遍历整树标脏；下一帧 PaintEnv 携带新代次，fragment 对比不一致即重新录制。
        std::atomic<std::uint64_t> g_paintAllEpoch{ 1 };
        std::atomic<std::uint64_t> g_measureEpoch{ 1 };

        // Shared de-duplication for one-shot defense diagnostics (thread-safe).
        std::mutex& DefenseLogMutex() {
            static std::mutex m;
            return m;
        }

        bool DefenseLogOnce(const std::string& key) {
            static std::set<std::string> seen;
            std::lock_guard<std::mutex> lock(DefenseLogMutex());
            return seen.insert(key).second;
        }

        std::string DemangleTypeName(const std::type_info& ti) {
            const char* raw = ti.name();
#if defined(__GNUG__)
            int st = 0;
            char* demangled = abi::__cxa_demangle(raw, nullptr, nullptr, &st);
            if (st == 0 && demangled) {
                std::string out(demangled);
                std::free(demangled);
                return out;
            }
            std::free(demangled);
#endif
            return raw ? std::string(raw) : std::string("?");
        }
    }

    uint64_t LayoutEpochNow() {
        return g_layoutEpoch.load(std::memory_order_relaxed);
    }

    void BumpLayoutEpoch() {
        g_layoutEpoch.fetch_add(1, std::memory_order_relaxed);
    }

    uint64_t PaintDirtyEpochNow() {
        return g_paintDirtyEpoch.load(std::memory_order_relaxed);
    }

    void BumpPaintDirtyEpoch() {
        g_paintDirtyEpoch.fetch_add(1, std::memory_order_relaxed);
    }

    uint64_t MeasureEpochNow() {
        return g_measureEpoch.load(std::memory_order_relaxed);
    }

    void BumpMeasureEpoch() {
        g_measureEpoch.fetch_add(1, std::memory_order_relaxed);
    }

    uint64_t PaintAllEpochNow() {
        return g_paintAllEpoch.load(std::memory_order_relaxed);
    }

    void BumpPaintAllEpoch() {
        g_paintAllEpoch.fetch_add(1, std::memory_order_relaxed);
    }

    namespace {
        // 子树脱离窗口/被移出父容器时，把其中所有 LayoutBase 从窗口的
        // "帧前统一触发布局回调"队列同步摘除。否则已 detach 但仍由父容器
        // owned_ 暂存（或随后被销毁）的节点会在队列里留下悬垂指针，
        // 下一帧 flushPendingLayoutCallbacks 访问 parent() 即 UAF。
        void PurgeLayoutCallbacks(Window* win, Widget& root) {
            if (!win) return;
            std::vector<Widget*> stack;
            stack.push_back(&root);
            while (!stack.empty()) {
                Widget* w = stack.back();
                stack.pop_back();
                if (!w) continue;
                if (auto* lb = dynamic_cast<LayoutBase*>(w))
                    WindowAccess::RemoveLayoutChanged(*win, *lb);
                for (Widget* c : w->children()) {
                    if (c) stack.push_back(c);
                }
            }
        }
    }

    Widget::Widget(Widget&& other) noexcept
        : x_(other.x_), y_(other.y_), w_(other.w_), h_(other.h_)
        , prefW_(other.prefW_), prefH_(other.prefH_)
        , layoutHintW_(other.layoutHintW_), layoutHintH_(other.layoutHintH_)
        , layoutHintWValid_(other.layoutHintWValid_), layoutHintHValid_(other.layoutHintHValid_)
        , animOpacity_(other.animOpacity_), animScale_(other.animScale_)
        , animRotation_(other.animRotation_)
        , minW_(other.minW_), minH_(other.minH_)
        , maxW_(other.maxW_), maxH_(other.maxH_)
        // geoBase* / geoOverridden_ are declared before defaultW_ and the size-policy
        // block in ZeWidget.h, so they come first here too. The list used to be written
        // in a different order than the declarations (-Wreorder): harmless as written
        // (every initializer reads `other`) but the ordering must match to stay honest.
        , geoBaseW_(other.geoBaseW_), geoBaseH_(other.geoBaseH_)
        , geoBaseMinW_(other.geoBaseMinW_), geoBaseMinH_(other.geoBaseMinH_)
        , geoBaseMaxW_(other.geoBaseMaxW_), geoBaseMaxH_(other.geoBaseMaxH_)
        , geoOverridden_(other.geoOverridden_)
        , defaultW_(other.defaultW_)
        , defaultH_(other.defaultH_)
        , hPolicy_(other.hPolicy_)
        , vPolicy_(other.vPolicy_)
        , visible_(other.visible_)
        , fillWindow_(other.fillWindow_)
        , nativeSurface_(other.nativeSurface_)
        , cursor_(other.cursor_)
        , objectName_(std::move(other.objectName_))
        , focusable_(other.focusable_)
        , imeEnabled_(other.imeEnabled_)
        , disabled_(other.disabled_)
        , styled_(other.styled_)
        , useGlobalStyle_(other.useGlobalStyle_)
        , styleTag_(other.styleTag_)
        , margin_(other.margin_)
        , flexGrow_(other.flexGrow_)
        , alignSelf_(other.alignSelf_)
        , hasAlignSelf_(other.hasAlignSelf_)
        , nextFilterId_(other.nextFilterId_)
        , acceptFileDrop_(other.acceptFileDrop_)
        , dragEnabled_(other.dragEnabled_)
        , dragThreshold_(other.dragThreshold_)
        , dropTargetEnabled_(other.dropTargetEnabled_)
        , dropEffect_(other.dropEffect_)
{
        // Cold state (tooltip / drag payload / callbacks) is one lazily allocated block:
        // moving it is a pointer transfer instead of a dozen string/function/vector moves.
        aux_ = std::move(other.aux_);
        if (aux_ && aux_->dragPreviewWidget == &other) aux_->dragPreviewWidget = this;

        children_ = std::move(other.children_);
        other.children_.clear();
        for (Widget* c : children_)
            c->parent_ = this;

        owned_ = std::move(other.owned_);
        other.owned_.clear();

        ownedSlot_ = kNoOwnedSlot;
        other.ownedSlot_ = kNoOwnedSlot;

        filters_ = std::move(other.filters_);
        other.filters_.clear();
        for (FilterSlot& s : filters_)
            if (s.filter) s.filter->relinkWidget(&other, this);
        other.nextFilterId_ = 1;

        other.parent_ = nullptr;
        other.owner_  = nullptr;
        other.detachingAll_ = false;

        focused_ = false;

        // Leave the source in a well-defined default state as defense in depth: reads are
        // still intercepted by rejectIfMovedFrom(), but any unguarded internal read sees defaults.
        other.x_ = other.y_ = other.w_ = other.h_ = 0.0f;
        other.prefW_ = other.prefH_ = 0.0f;
        other.layoutHintW_ = other.layoutHintH_ = 0.0f;
        other.layoutHintWValid_ = other.layoutHintHValid_ = false;
        other.minW_ = other.minH_ = 0.0f;
        other.maxW_ = other.maxH_ = FLT_MAX;
        other.geoBaseW_ = other.geoBaseH_ = 0.0f;
        other.geoBaseMinW_ = other.geoBaseMinH_ = 0.0f;
        other.geoBaseMaxW_ = other.geoBaseMaxH_ = FLT_MAX;
        other.geoOverridden_ = false;
        other.defaultW_ = other.defaultH_ = 0.0f;
        other.hPolicy_ = other.vPolicy_ = SizePolicy::Preferred;
        other.visible_ = true;
        other.fillWindow_ = false;
        other.nativeSurface_ = false;
        other.cursor_ = Cursor::Arrow;
        other.focusable_ = false;
        other.imeEnabled_ = true;
        other.focused_ = false;
        other.disabled_ = false;
        other.styled_ = false;
        other.useGlobalStyle_ = true;
        other.styleTag_ = std::type_index(typeid(void));
        other.margin_ = Margin{};
        other.flexGrow_ = 0.0f;
        other.alignSelf_ = AlignItems::Stretch;
        other.hasAlignSelf_ = false;
        other.acceptFileDrop_ = false;
        other.dragEnabled_ = false;
        other.dragThreshold_ = 4.0f;
        other.dropTargetEnabled_ = false;
        other.dropEffect_ = DropEffect::Move;
        other.paintDirty_ = true;
        other.paintTimed_ = false;
        other.animOpacity_ = 1.0f;
        other.animScale_ = 1.0f;
        other.animRotation_ = 0.0f;
        if (!other.animations_.empty()) {
            // Animations belong to the original object address; cancel rather than move.
            auto oldAnims = std::move(other.animations_);
            other.animations_.clear();
            for (auto& entry : oldAnims)
                if (entry.second && entry.second->isActive()) entry.second->Cancel();
        }

        other.movedFrom_ = true;

        liveness_.owner = this;
        RegisterWidgetAlive(this);

        // The moved object is a fresh root with no parent/owner: cached context is
        // "root = self, window = none". Only a subtree needs the iterative pass.
        cachedRoot_ = this;
        cachedWindow_ = nullptr;
        if (!children_.empty()) refreshTreeCaches();
    }

    void Widget::refreshPlatformIme() {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* win = window()) win->syncPlatformIme();
    }

    void Widget::SetImeEnabled(bool enabled) {
        if (rejectIfMovedFrom(__func__)) return;
        if (imeEnabled_ == enabled) return;
        imeEnabled_ = enabled;
        // If this widget currently owns focus, push the new state to the platform
        // IME context right away (otherwise the next focus change would apply it).
        // Disabling also ends any inline composition so no stale preedit remains.
        if (hasFocus()) {
            if (!enabled) OnImeEndComposition();
            if (Window* win = window()) win->syncPlatformIme();
        }
    }

    bool Widget::isImeEnabled() const {
        if (rejectIfMovedFrom(__func__)) return false;
        return imeEnabled_;
    }

    bool Widget::wantsIme() const {
        if (movedFrom_) return false;
        // Editable widgets advertise themselves through WantsSoftKeyboard();
        // non-editable widgets never turn the platform IME on.
        return imeEnabled_ && !disabled_ && WantsSoftKeyboard();
    }

    bool Widget::OnImeCommitText(const std::string& text) {
        // Default: keep the legacy single-character path alive for widgets that
        // override OnImeChar but not OnImeCommitText. Decode UTF-8 code points
        // and feed them one by one; stop as soon as one is consumed.
        const auto* u = reinterpret_cast<const unsigned char*>(text.data());
        const std::size_t n = text.size();
        std::size_t i = 0;
        bool handled = false;
        while (i < n) {
            const unsigned char c0 = u[i];
            uint32_t cp = 0;
            int extra = 0;
            if (c0 < 0x80)                 { cp = c0;        extra = 0; }
            else if ((c0 & 0xE0) == 0xC0)  { cp = c0 & 0x1F; extra = 1; }
            else if ((c0 & 0xF0) == 0xE0)  { cp = c0 & 0x0F; extra = 2; }
            else if ((c0 & 0xF8) == 0xF0)  { cp = c0 & 0x07; extra = 3; }
            else { ++i; continue; }
            if (i + static_cast<std::size_t>(extra) >= n) break;
            bool ok = true;
            for (int k = 1; k <= extra; ++k) {
                if ((u[i + k] & 0xC0) != 0x80) { ok = false; break; }
                cp = (cp << 6) | (u[i + k] & 0x3F);
            }
            i += static_cast<std::size_t>(extra) + 1;
            if (!ok) continue;
            // wchar_t is 16-bit on Windows and 32-bit elsewhere. Surrogate pairs
            // are only reachable when wchar_t can hold them; the legacy OnImeChar
            // contract is one UTF-16 code unit, so split astral code points.
            const uint32_t v = cp;
            if (v > 0xFFFF) {
                const uint32_t t = v - 0x10000;
                const wchar_t hi = static_cast<wchar_t>(0xD800 + (t >> 10));
                const wchar_t lo = static_cast<wchar_t>(0xDC00 + (t & 0x3FF));
                if (sizeof(wchar_t) > 2) {
                    if (OnImeChar(static_cast<wchar_t>(v))) handled = true;
                } else {
                    if (OnImeChar(hi)) handled = true;
                    if (OnImeChar(lo)) handled = true;
                }
            } else if (OnImeChar(static_cast<wchar_t>(v))) {
                handled = true;
            }
        }
        return handled;
    }

    void Widget::diagnoseMovedFrom(const char* what) const {
        const std::string type = DemangleTypeName(typeid(*this));
        const std::string key = "moved:" + type + "::" + (what ? what : "?");
        if (!DefenseLogOnce(key)) return;

        ZEKIT_LOGE("widget",
            "DEF_MOVED %s::%s() called on a moved-from widget: this object is the source of a move "
            "and is now a hollow shell. Common cause: capturing a widget reference before "
            "mounting it, e.g. a.SetOnClick([&a]{ a.Text(); }); (&a dangles after return a). "
            "Fix: use the sender-parameter callback, e.g. "
            "a.SetOnClick([](Kit::Widget& self){ Kit::As<Kit::Button>(self).Text(); }); "
            "(see ZeSelfAction.h)",
            type.c_str(), what ? what : "?");
    }

    void Widget::diagnoseDestroyed(const char* what) const {
        const std::string key = std::string("destroyed:") + (what ? what : "?");
        if (!DefenseLogOnce(key)) return;

        ZEKIT_LOGE("widget",
            "DEF_LIFETIME %s() called on a destroyed widget (stale reference): the widget was "
            "removed by ClearChildren / DestroyWidget / SetWidget or its parent or window was "
            "destroyed. Use Kit::WidgetHandle for a weak reference that turns null on destruction.",
            what ? what : "?");
    }

    bool Widget::validateIncomingChild(const Widget& parent, const Widget& child) {
        if (child.movedFrom_) {
            reportTreeViolation("moved-from", parent, child);
            return false;
        }
        if (&child == &parent) {
            reportTreeViolation("self", parent, child);
            return false;
        }
        // Cycle check. An ancestor of `parent` is either the tree root (cachedRoot_, an
        // O(1) compare) or a widget that has a parent itself. A freshly built child has no
        // parent, so the O(depth) parent-chain walk is only needed when the child is already
        // attached somewhere (which is rejected below anyway). This keeps AddWidget O(1)
        // on deep trees instead of O(depth) per add.
        bool isAncestor = (&child == parent.cachedRoot_);
        if (!isAncestor && child.parent_ != nullptr) {
            for (const Widget* a = &parent; a; a = a->parent_) {
                if (a == &child) { isAncestor = true; break; }
            }
        }
        if (isAncestor) {
            reportTreeViolation("cycle", parent, child);
            return false;
        }
        // Fast path: every attach/detach path keeps parent_ and children_ in sync, so an
        // unattached child (no parent, no owner) cannot be listed in any children_ table.
        // Skipping the linear scan here keeps repeated AddWidget O(1) instead of O(n) per add.
        if (child.parent_ == &parent) {
            reportTreeViolation("duplicate", parent, child);
            return false;
        }
        if ((child.parent_ != nullptr || child.owner_ != nullptr) &&
            std::find(parent.children_.begin(), parent.children_.end(), &child) != parent.children_.end()) {
            reportTreeViolation("duplicate", parent, child);
            return false;
        }
        if (child.parent_ != nullptr) {
            reportTreeViolation("existing-parent", parent, child);
            return false;
        }
        if (child.owner_ != nullptr) {
            reportTreeViolation("attached-to-window", parent, child);
            return false;
        }
        return true;
    }

    void Widget::reportTreeViolation(const char* violation, const Widget& target, const Widget& child) {
        const std::string targetName = DemangleTypeName(typeid(target));
        const std::string childName = DemangleTypeName(typeid(child));
        const std::string key = std::string("tree:") + violation + ":" + targetName + ":" + childName;
        if (!DefenseLogOnce(key)) return;
        ZEKIT_LOGE("widget",
            "DEF_PARENT rejected widget attach (violation=%s): child=%s target=%s; "
            "tree left unchanged (detach first, and never add self/ancestor/null/moved-from widgets)",
            violation ? violation : "?", childName.c_str(), targetName.c_str());
    }

    void Widget::reportTreeViolationNull(const char* violation, const Widget& target) {
        const std::string targetName = DemangleTypeName(typeid(target));
        const std::string key = std::string("tree:") + violation + ":" + targetName + ":null";
        if (!DefenseLogOnce(key)) return;
        ZEKIT_LOGE("widget",
            "DEF_PARENT rejected widget attach (violation=%s): child=nullptr target=%s; "
            "tree left unchanged",
            violation ? violation : "?", targetName.c_str());
    }

    void Widget::reportTreeViolationForWindow(const char* violation, const Widget& child) {
        const std::string childName = DemangleTypeName(typeid(child));
        const std::string key = std::string("tree:") + violation + ":Kit::Window:" + childName;
        if (!DefenseLogOnce(key)) return;
        ZEKIT_LOGE("widget",
            "DEF_PARENT rejected widget attach (violation=%s): child=%s target=Kit::Window; "
            "tree left unchanged",
            violation ? violation : "?", childName.c_str());
    }

    float Widget::sanitizeDimension(const Widget& self, float v, const char* what, const char* axis) {
        static constexpr float kMaxDimension = 65536.0f;
        const char* kind = nullptr;
        float out = v;
        if (std::isnan(v)) {
            kind = "NaN";
            out = 0.0f;
        } else if (std::isinf(v)) {
            kind = (v > 0.0f) ? "+Inf" : "-Inf";
            out = (v > 0.0f) ? kMaxDimension : 0.0f;
        } else if (v < 0.0f) {
            kind = "negative";
            out = 0.0f;
        } else if (v > kMaxDimension) {
            kind = "too-large";
            out = kMaxDimension;
        }
        if (!kind) return v;

        const std::string type = DemangleTypeName(typeid(self));
        const std::string key = "clamp:" + type + ":" + (what ? what : "?") + ":" + kind;
        if (DefenseLogOnce(key)) {
            ZEKIT_LOGW("widget",
                "DEF_CLAMP %s::%s %s value %g (%s) clamped to %g",
                type.c_str(), what ? what : "?", axis ? axis : "?",
                static_cast<double>(v), kind, static_cast<double>(out));
        }
        return out;
    }

    void Widget::SetTooltip(std::string text) {
        if (rejectIfMovedFrom(__func__)) return;
        WidgetAux& a = ensureAux();
        a.tooltipTitle.clear();
        a.tooltipIcon.clear();
        a.tooltipText = std::move(text);
        RequestWindowRedraw();
    }

    void Widget::SetTooltip(const TooltipContent& content) {
        if (rejectIfMovedFrom(__func__)) return;
        WidgetAux& a = ensureAux();
        a.tooltipTitle = content.title;
        a.tooltipText = content.text;
        a.tooltipIcon = content.icon;
        RequestWindowRedraw();
    }

    void Widget::ClearTooltip() {
        if (rejectIfMovedFrom(__func__)) return;
        if (aux_) {
            aux_->tooltipText.clear();
            aux_->tooltipTitle.clear();
            aux_->tooltipIcon.clear();
        }
        RequestWindowRedraw();
    }

    void Widget::SetEnabled(bool enabled) {
        if (rejectIfMovedFrom(__func__)) return;
        onSetEnabled(enabled);
    }

    void Widget::onSetEnabled(bool enabled) {
        if (rejectIfMovedFrom(__func__)) return;
        if (disabled_ == !enabled) return;
        disabled_ = !enabled;

        if (disabled_) clearFocus();

        RequestWindowRedraw();
    }

    namespace {
        enum WidgetAnimKey : int {
            kAnimPosition = 1,
            kAnimSize,
            kAnimOpacity,
            kAnimScale,
            kAnimRotation,
            kAnimBackground,
            kAnimText,
        };
    }

    void Widget::setAnimatedOpacity(float value) {
        if (!(value >= 0.0f)) value = 0.0f;
        if (value > 1.0f) value = 1.0f;
        animOpacity_ = value;
        InvalidatePaint();
    }

    void Widget::setAnimatedColor(ColorTarget, const Color4f&) {}
    Color4f Widget::animatedColor(ColorTarget) const { return Color4f(0.0f, 0.0f, 0.0f, 0.0f); }

    float Widget::opacity() const { return animOpacity_; }
    float Widget::scale() const { return animScale_; }
    float Widget::rotation() const { return animRotation_; }

    Animation& Widget::launchAnimation(int key, float durationMs, Easing easing,
        std::function<void(float)> update, std::function<void()> onDone) {
        if (rejectIfMovedFrom(__func__)) {
            static Animation dummy;
            return dummy;
        }
        // Interrupt: cancel and remove any animation in the same property slot.
        std::vector<std::shared_ptr<Animation>> old;
        for (auto it = animations_.begin(); it != animations_.end();) {
            if (it->first == key) {
                old.push_back(it->second);
                it = animations_.erase(it);
            } else {
                ++it;
            }
        }
        for (auto& a : old)
            if (a && a->isActive()) a->Cancel();  // OnCancel fires; OnDone does not

        auto anim = std::make_shared<Animation>(durationMs, easing);
        anim->OnUpdate(std::move(update));
        if (onDone) anim->OnDone(std::move(onDone));
        animations_.emplace_back(key, anim);
        anim->Start();
        if (!anim->isActive()) InvalidatePaint();
        return *anim;
    }

    Animation& Widget::AnimateOpacity(float target, float durationMs, Easing easing,
        std::function<void()> onDone) {
        if (rejectIfMovedFrom(__func__)) { static Animation dummy; return dummy; }
        const float start = opacity();
        if (!(target >= 0.0f)) target = 0.0f;
        if (target > 1.0f) target = 1.0f;
        return launchAnimation(kAnimOpacity, durationMs, easing,
            [this, start, target](float v) {
                const float value = (v <= 0.0f) ? start
                    : (v >= 1.0f) ? target
                    : start + (target - start) * v;
                setAnimatedOpacity(value);
            }, std::move(onDone));
    }

    Animation& Widget::AnimatePosition(float x, float y, float durationMs, Easing easing,
        std::function<void()> onDone) {
        if (rejectIfMovedFrom(__func__)) { static Animation dummy; return dummy; }
        const float sx = this->x();
        const float sy = this->y();
        return launchAnimation(kAnimPosition, durationMs, easing,
            [this, sx, sy, x, y](float v) {
                const float nx = (v <= 0.0f) ? sx : (v >= 1.0f) ? x : sx + (x - sx) * v;
                const float ny = (v <= 0.0f) ? sy : (v >= 1.0f) ? y : sy + (y - sy) * v;
                SetPosition(nx, ny);
                InvalidatePaint();
            }, std::move(onDone));
    }

    Animation& Widget::AnimateSize(float width, float height, float durationMs, Easing easing,
        std::function<void()> onDone) {
        if (rejectIfMovedFrom(__func__)) { static Animation dummy; return dummy; }
        const float sw = this->width();
        const float sh = this->height();
        return launchAnimation(kAnimSize, durationMs, easing,
            [this, sw, sh, width, height](float v) {
                const float nw = (v <= 0.0f) ? sw : (v >= 1.0f) ? width : sw + (width - sw) * v;
                const float nh = (v <= 0.0f) ? sh : (v >= 1.0f) ? height : sh + (height - sh) * v;
                SetSize(nw, nh);
                InvalidatePaint();
            }, std::move(onDone));
    }

    Animation& Widget::AnimateScale(float target, float durationMs, Easing easing,
        std::function<void()> onDone) {
        if (rejectIfMovedFrom(__func__)) { static Animation dummy; return dummy; }
        const float start = animScale_;
        return launchAnimation(kAnimScale, durationMs, easing,
            [this, start, target](float v) {
                animScale_ = (v <= 0.0f) ? start : (v >= 1.0f) ? target
                    : start + (target - start) * v;
                InvalidatePaint();
            }, std::move(onDone));
    }

    Animation& Widget::AnimateRotation(float targetDegrees, float durationMs, Easing easing,
        std::function<void()> onDone) {
        if (rejectIfMovedFrom(__func__)) { static Animation dummy; return dummy; }
        const float start = animRotation_;
        return launchAnimation(kAnimRotation, durationMs, easing,
            [this, start, targetDegrees](float v) {
                animRotation_ = (v <= 0.0f) ? start : (v >= 1.0f) ? targetDegrees
                    : start + (targetDegrees - start) * v;
                InvalidatePaint();
            }, std::move(onDone));
    }

    Animation& Widget::AnimateColor(ColorTarget target, const Color4f& color,
        float durationMs, Easing easing, std::function<void()> onDone) {
        if (rejectIfMovedFrom(__func__)) { static Animation dummy; return dummy; }
        const Color4f start = animatedColor(target);
        const int key = (target == ColorTarget::Text) ? kAnimText : kAnimBackground;
        return launchAnimation(key, durationMs, easing,
            [this, target, start, color](float v) {
                Color4f c;
                if (v <= 0.0f) c = start;
                else if (v >= 1.0f) c = color;
                else {
                    c.r = start.r + (color.r - start.r) * v;
                    c.g = start.g + (color.g - start.g) * v;
                    c.b = start.b + (color.b - start.b) * v;
                    c.a = start.a + (color.a - start.a) * v;
                }
                setAnimatedColor(target, c);
            }, std::move(onDone));
    }

    Animation& Widget::AnimateColor(const Color4f& color, ColorTarget target,
        float durationMs, Easing easing, std::function<void()> onDone) {
        return AnimateColor(target, color, durationMs, easing, std::move(onDone));
    }

    Animation& Widget::AnimateColor(const Color4f& backgroundColor, const Color4f& textColor,
        float durationMs, Easing easing, std::function<void()> onDone) {
        if (rejectIfMovedFrom(__func__)) { static Animation dummy; return dummy; }
        auto remaining = std::make_shared<int>(2);
        auto userDone = std::make_shared<std::function<void()>>(std::move(onDone));
        auto stepDone = [remaining, userDone]() {
            if (--(*remaining) != 0) return;
            if (userDone && *userDone) {
                std::function<void()> cb = std::move(*userDone);
                *userDone = nullptr;
                cb();
            }
        };
        Animation& bg = AnimateColor(ColorTarget::Background, backgroundColor,
            durationMs, easing, stepDone);
        AnimateColor(ColorTarget::Text, textColor, durationMs, easing, stepDone);
        return bg;
    }

    Animation& Widget::AnimateColor(const Color4f& color, bool textSlot,
        float durationMs, Easing easing, std::function<void()> onDone) {
        return AnimateColor(textSlot ? ColorTarget::Text : ColorTarget::Background,
            color, durationMs, easing, std::move(onDone));
    }

    Animation& Widget::AnimateColor(const Color4f& color,
        float durationMs, Easing easing, std::function<void()> onDone) {
        return AnimateColor(ColorTarget::Background, color, durationMs, easing, std::move(onDone));
    }

    Animation& Widget::AnimateBackgroundColor(const Color4f& color,
        float durationMs, Easing easing, std::function<void()> onDone) {
        return AnimateColor(ColorTarget::Background, color, durationMs, easing, std::move(onDone));
    }

    Animation& Widget::AnimateTextColor(const Color4f& color,
        float durationMs, Easing easing, std::function<void()> onDone) {
        return AnimateColor(ColorTarget::Text, color, durationMs, easing, std::move(onDone));
    }

    void Widget::cancelAnimations() {
        auto entries = std::move(animations_);
        animations_.clear();
        for (auto& entry : entries) {
            auto& anim = entry.second;
            if (anim && anim->isActive()) anim->Cancel();
        }
    }

    bool Widget::isAnimating() const {
        for (const auto& entry : animations_)
            if (entry.second && entry.second->isActive()) return true;
        return false;
    }

    Widget::~Widget() {
        if (!animations_.empty()) cancelAnimations();
        if (paintCache_) {
            delete paintCache_;
            paintCache_ = nullptr;
        }
        // 先清空窗口指向本控件的 hover / pressed / focus 弱指针，
        // 避免子树销毁后指针复位流程解引用已释放内存。子控件 owner_ 为空，
        // 沿父链取所属窗口。
        if (Window* win = window()) win->DetachWidget(*this);
        if (parent_) parent_->RemoveWidget(*this);
        if (owner_)  owner_->RemoveWidget(*this);

        // Children are released right after this body by owned_'s destructor. Flag the
        // bulk teardown so each child destructor's RemoveWidget call only breaks its
        // back-link instead of erasing from this children_ table (O(n) each, making a
        // container destructor O(n^2)). The window links and pending layout callbacks
        // for the whole subtree were already cleared above via RemoveWidget ->
        // Window::DetachSubtree, so no per-child window work is needed here.
        detachingAll_ = true;

        for (const FilterSlot& slot : filters_) {
            if (slot.filter) slot.filter->forgetInstall(this);
        }
        filters_.clear();
    }

    void Widget::setFocused(bool focused) {
        if (focused_ == focused) return;

        focused_ = focused;
        if (focused_) OnFocusIn();
        else          OnFocusOut();
    }

    Window* Widget::window() const {
        // Intentionally silent on hollow shells: destructors and move-cleanup paths call window().
        // cachedWindow_ is maintained by refreshTreeCaches() on every attach/detach path, so
        // this is O(1) instead of walking the parent chain (which was O(depth) per query).
        if (movedFrom_) return nullptr;
        return cachedWindow_;
    }

    void Widget::refreshTreeCaches() {
        if (movedFrom_) return;
        cachedRoot_ = parent_ ? parent_->cachedRoot_ : this;
        cachedWindow_ = owner_ ? owner_ : (parent_ ? parent_->cachedWindow_ : nullptr);
        if (children_.empty()) return;

        // Iterative DFS: deep subtrees must not overflow the stack.
        std::vector<Widget*> stack;
        stack.reserve(children_.size());
        for (Widget* c : children_) if (c) stack.push_back(c);
        while (!stack.empty()) {
            Widget* w = stack.back();
            stack.pop_back();
            w->cachedRoot_ = w->parent_ ? w->parent_->cachedRoot_ : w;
            w->cachedWindow_ = w->owner_ ? w->owner_ : (w->parent_ ? w->parent_->cachedWindow_ : nullptr);
            for (Widget* c : w->children_) if (c) stack.push_back(c);
        }
    }

    bool Widget::showsFocusRing(const Theme& theme) const {
        if (movedFrom_ || disabled_ || !focused_) return false;
        if (!theme.focusRing.enabled || theme.focusRing.width <= 0.0f) return false;
        const Window* w = window();
        return w && w->focusRingVisible();
    }

    void Widget::CloseWindow() {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->Close();
    }
    void Widget::ShowWindow() {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->Show();
    }
    void Widget::HideWindow() {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->Hide();
    }
    void Widget::MinimizeWindow() {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->Minimize();
    }
    void Widget::MaximizeWindow() {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->Maximize();
    }
    void Widget::RestoreWindow() {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->Restore();
    }

    void Widget::SetWindowTitle(const std::string& title) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->SetTitle(title);
    }
    void Widget::SetWindowIcon(const std::string& path) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->SetWindowIcon(path);
    }
    void Widget::SetWindowIconFromResource(int resId) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->SetWindowIconFromResource(resId);
    }

    void Widget::SetWindowSize(int w, int h) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* win = window()) win->SetSize(w, h);
    }
    void Widget::SetWindowPosition(int x, int y) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* win = window()) win->SetPosition(x, y);
    }
    void Widget::SetWindowMinimumSize(int w, int h) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* win = window()) win->SetMinimumSize(w, h);
    }
    void Widget::SetWindowMaximumSize(int w, int h) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* win = window()) win->SetMaximumSize(w, h);
    }
    void Widget::GetWindowSize(int& w, int& h) const {
        if (rejectIfMovedFrom(__func__)) { w = 0; h = 0; return; }
        if (Window* win = window()) win->GetClientSize(w, h);
        else { w = 0; h = 0; }
    }
    int  Widget::GetWindowWidth() const  {
        if (rejectIfMovedFrom(__func__)) return 0;
        return window() ? window()->width() : 0;
    }
    int  Widget::GetWindowHeight() const {
        if (rejectIfMovedFrom(__func__)) return 0;
        return window() ? window()->height() : 0;
    }
    void Widget::AdjustWindowSize() {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->adjustSize();
    }
    void Widget::CenterWindowOnScreen() {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->CenterOnScreen();
    }

    void Widget::SetWindowResizable(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->SetResizable(on);
    }
    void Widget::SetWindowBorderless(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->SetBorderless(on);
    }
    void Widget::SetWindowBorderlessResizable(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->SetBorderlessResizable(on);
    }
    void Widget::SetWindowTitleBarVisible(bool visible) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->SetTitleBarVisible(visible);
    }
    void Widget::SetWindowTopmost(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->SetTopmost(on);
    }
    void Widget::SetWindowFullscreen(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->SetFullscreen(on);
    }
    bool Widget::IsWindowFullscreen() const {
        if (rejectIfMovedFrom(__func__)) return false;
        return window() ? window()->IsFullscreen() : false;
    }
    void Widget::SetWindowRoundedCorners(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->SetRoundedCorners(on);
    }
    bool Widget::IsWindowRoundedCorners() const {
        if (rejectIfMovedFrom(__func__)) return false;
        return window() ? window()->IsRoundedCorners() : false;
    }
    void Widget::StartWindowDrag() {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->StartWindowDrag();
    }

    void Widget::RequestWindowRedraw() const {
        if (rejectIfMovedFrom(__func__)) return;
        paintDirty_ = true;
        BumpPaintDirtyEpoch();
        // Any visual/style setter going through here may have changed a hint input;
        // invalidate this widget's cached measurement.
        invalidateHintCache();
        if (Window* w = window()) w->requestFrameOnly(this);
    }

    void Widget::InvalidatePaint() const {
        if (rejectIfMovedFrom(__func__)) return;
        paintDirty_ = true;
        BumpPaintDirtyEpoch();
        invalidateHintCache();
    }

    void Widget::noteHoverResync() const {
        if (Window* w = window()) w->requestHoverResync();
    }

    PaintFragment* PaintCacheAccess::Get(const Widget& w) {
        return w.paintCache_;
    }

    PaintFragment& PaintCacheAccess::Ensure(Widget& w) {
        if (!w.paintCache_) w.paintCache_ = new PaintFragment();
        return *w.paintCache_;
    }

    bool PaintCacheAccess::IsDirty(const Widget& w) { return w.paintDirty_; }
    void PaintCacheAccess::MarkDirty(const Widget& w) {
        w.paintDirty_ = true;
        BumpPaintDirtyEpoch();
    }
    void PaintCacheAccess::ClearDirty(const Widget& w) { w.paintDirty_ = false; }
    bool PaintCacheAccess::Timed(const Widget& w) { return w.paintTimed_; }
    void PaintCacheAccess::SetTimed(const Widget& w, bool v) { w.paintTimed_ = v; }

    void Widget::requestFocus() {
        if (rejectIfMovedFrom(__func__)) return;
        if (Window* w = window()) w->setFocusedWidget(this);
    }

    void Widget::clearFocus() {
        if (rejectIfMovedFrom(__func__)) return;
        if (!focused_) return;
        if (Window* w = window()) w->setFocusedWidget(nullptr);
    }

    Widget::FilterId Widget::InstallEventFilter(EventFilter& filter) {
        if (rejectIfMovedFrom(__func__)) return 0;
        for (const FilterSlot& slot : filters_) {
            if (slot.filter == &filter) return slot.id;
        }

        FilterId id = allocFilterId();
        filters_.push_back(FilterSlot{ &filter, id });
        filter.addInstall(this, id);
        return id;
    }

    void Widget::RemoveEventFilter(FilterId id) {
        if (rejectIfMovedFrom(__func__)) return;
        if (id == 0) return;
        detachEventFilter(id);
    }

    void Widget::detachEventFilter(FilterId id) {
        auto& v = filters_;
        for (auto it = v.begin(); it != v.end(); ++it) {
            if (it->id != id) continue;

            if (it->filter) it->filter->forgetInstall(this);
            v.erase(it);
            return;
        }
    }

    bool Widget::runMouseFilters(Window& win, MouseEvent& e) {
        WidgetHandle<Widget> self(*this);
        std::vector<FilterId> ids;
        ids.reserve(filters_.size());
        for (const FilterSlot& slot : filters_) if (slot.filter) ids.push_back(slot.id);
        bool blocked = false;
        for (FilterId id : ids) {
            if (!self) break;
            EventFilter* filter = nullptr;
            for (const FilterSlot& slot : filters_) {
                if (slot.id == id) { filter = slot.filter; break; }
            }
            if (!filter) continue;
            if (filter->onMouse(win, e)) blocked = true;
        }
        return blocked;
    }

    bool Widget::runKeyFilters(Window& win, KeyEvent& e) {
        WidgetHandle<Widget> self(*this);
        std::vector<FilterId> ids;
        ids.reserve(filters_.size());
        for (const FilterSlot& slot : filters_) if (slot.filter) ids.push_back(slot.id);
        bool blocked = false;
        for (FilterId id : ids) {
            if (!self) break;
            EventFilter* filter = nullptr;
            for (const FilterSlot& slot : filters_) {
                if (slot.id == id) { filter = slot.filter; break; }
            }
            if (!filter) continue;
            if (filter->onKey(win, e)) blocked = true;
        }
        return blocked;
    }

    void Widget::checkTreeMutationThread() const {
        if (Window* win = window()) win->checkTreeMutationThread();
    }

    void Widget::RemoveWidget(Widget& child) {
        if (rejectIfMovedFrom(__func__)) return;
        checkTreeMutationThread();
        if (&child == this) return;
        if (detachingAll_) {
            // Bulk teardown is in progress here (~Widget / ClearChildren): the owner
            // releases the child table and the window links in one pass, so only
            // break the back-link. Avoids an O(n) children_ erase per child.
            if (child.parent_ == this) child.parent_ = nullptr;
            return;
        }
        if (Window* win = window()) {
            win->DetachSubtree(child);
            PurgeLayoutCallbacks(win, child);
        }
        if (child.parent_ == this) OnChildRemoved(child);
        auto& v = children_;
        auto it = std::find(v.begin(), v.end(), &child);
        if (it != v.end()) v.erase(it);
        if (child.parent_ == this) child.parent_ = nullptr;
        child.refreshTreeCaches();

        // 子树结构变化：祖先容器的 hint 聚合值改变，推进布局轮使缓存失效
        BumpLayoutEpoch();
        BumpHitIndexEpoch();

        // 子项移除必须显式标脏本容器并请求重绘/传播布局失效（静止帧早退不会遍历树发现变化）。
        OnLayoutInputChanged();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    bool Widget::DestroyWidget(Widget& child) {
        if (rejectIfMovedFrom(__func__)) return false;
        // Ownership probe through the slot recorded at attach time; fall back to a
        // scan only if that slot is stale.
        const std::size_t slot = child.ownedSlot_;
        bool ownedHere = (slot < owned_.size());
        if (ownedHere && owned_[slot].get() != &child) ownedHere = false;
        if (!ownedHere) {
            for (const std::unique_ptr<Widget>& p : owned_) {
                if (p.get() == &child) { ownedHere = true; break; }
            }
        }
        if (!ownedHere) return false;

        destroyChild(child);
        return true;
    }

    void Widget::ClearChildren() {
        if (rejectIfMovedFrom(__func__)) return;
        if (children_.empty() && owned_.empty()) return;

        if (Window* win = window()) {
            // 子树销毁前 parent 链仍有效，先解绑窗口指向本子树的悬停/按压/焦点弱指针，
            // 避免销毁后指针复位流程解引用已释放内存。
            win->DetachSubtree(*this);
            // Pending layout callbacks: purge each child subtree in one pass. The
            // root's own entry is left alone, as before.
            for (Widget* c : children_) {
                if (c) PurgeLayoutCallbacks(win, *c);
            }
        }
        for (Widget* c : children_) {
            if (c) OnChildRemoved(*c);
        }

        // Children are released in bulk now: the flag makes each child destructor's
        // RemoveWidget call a back-link break only (no per-child linear children_
        // erase / window work), keeping a large clear linear instead of O(n^2).
        detachingAll_ = true;
        children_.clear();
        owned_.clear();
        detachingAll_ = false;

        BumpLayoutEpoch();
        BumpHitIndexEpoch();
        OnLayoutInputChanged();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    std::unique_ptr<Widget> Widget::releaseChild(Widget& child) {
        if (rejectIfMovedFrom(__func__)) return nullptr;
        checkTreeMutationThread();
        if (&child == this) return nullptr;
        auto& owned = owned_;
        std::size_t slot = child.ownedSlot_;
        if (!(slot < owned.size() && owned[slot].get() == &child)) {
            slot = owned.size();
            for (std::size_t i = 0; i < owned.size(); ++i) {
                if (owned[i].get() == &child) { slot = i; break; }
            }
        }
        if (slot >= owned.size()) return nullptr;

        if (Window* win = window()) {
            win->DetachSubtree(child);
            PurgeLayoutCallbacks(win, child);
            for (Widget* f = win->focusedWidget(); f; f = f->parent()) {
                if (f == &child) { win->setFocusedWidget(nullptr); break; }
            }
        }
        auto cit = std::find(children_.begin(), children_.end(), &child);
        if (cit != children_.end()) {
            OnChildRemoved(child);
            children_.erase(cit);
        }
        if (child.parent_ == this) child.parent_ = nullptr;
        child.refreshTreeCaches();

        std::unique_ptr<Widget> p = std::move(owned[slot]);
        const std::size_t last = owned.size() - 1;
        if (slot != last) {
            owned[slot] = std::move(owned[last]);
            owned[slot]->ownedSlot_ = slot;
        }
        owned.pop_back();
        child.ownedSlot_ = kNoOwnedSlot;

        // 子树结构变化：hint 缓存失效；并显式请求重绘/传播布局失效
        BumpLayoutEpoch();
        BumpHitIndexEpoch();
        OnLayoutInputChanged();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
        return p;
    }

    Widget& Widget::adoptChild(std::unique_ptr<Widget> p) {
        if (rejectIfMovedFrom(__func__)) return *this;
        checkTreeMutationThread();
        if (!p) {
            reportTreeViolationNull("null", *this);
            return *this;
        }
        Widget& ref = *p;
        bool isAncestor = (&ref == this);
        if (!isAncestor) {
            for (Widget* a = this; a; a = a->parent_) {
                if (a == &ref) { isAncestor = true; break; }
            }
        }
        if (isAncestor) {
            reportTreeViolation((&ref == this) ? "self" : "cycle", *this, ref);
            p.release();   // never delete self or an ancestor
            return *this;
        }
        if (ref.movedFrom_) {
            reportTreeViolation("moved-from", *this, ref);
            return *this;
        }
        if (ref.parent_ == this ||
            ((ref.parent_ != nullptr || ref.owner_ != nullptr) &&
             std::find(children_.begin(), children_.end(), &ref) != children_.end())) {
            reportTreeViolation("duplicate", *this, ref);
            p.release();   // the widget is already owned by this tree
            return *this;
        }
        if (ref.parent_ != nullptr) {
            reportTreeViolation("existing-parent", *this, ref);
            p.release();   // the widget is owned by another parent
            return *this;
        }
        if (ref.owner_ != nullptr) {
            reportTreeViolation("attached-to-window", *this, ref);
            p.release();   // the widget is owned by a window
            return *this;
        }

        ref.parent_ = this;
        children_.push_back(&ref);
        owned_.push_back(std::move(p));
        ref.ownedSlot_ = owned_.size() - 1;
        ref.refreshTreeCaches();

        // 子树结构变化：hint 缓存失效；并显式请求重绘/传播布局失效
        BumpLayoutEpoch();
        BumpHitIndexEpoch();
        OnLayoutInputChanged();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
        return ref;
    }

    Widget* Widget::findChildByName(const std::string& name) {
        if (name.empty()) return nullptr;
        for (Widget* c : children_) {
            if (c && c->hasObjectName(name)) return c;
        }
        return nullptr;
    }

    void Widget::findAllByName(const std::string& name, std::vector<Widget*>& out) {
        if (name.empty()) return;
        for (Widget* c : children_) {
            if (!c) continue;
            if (c->hasObjectName(name)) out.push_back(c);
            c->findAllByName(name, out);
        }
    }

    Widget* Widget::findDeepByName(const std::string& name) {
        if (name.empty()) return nullptr;
        for (Widget* c : children_) {
            if (!c) continue;
            if (c->hasObjectName(name)) return c;
            if (Widget* hit = c->findDeepByName(name)) return hit;
        }
        return nullptr;
    }

    void Widget::visitTreeRaw(void (*fn)(Widget&, int, void*), void* ctx, int depth) {
        fn(*this, depth, ctx);
        for (Widget* c : children_) {
            if (!c) continue;
            c->visitTreeRaw(fn, ctx, depth + 1);
        }
    }

    void Widget::reportMisplacedChild(const char* hostType, const char* childType) {
        static std::set<std::string> reported;
        const std::string key = std::string(hostType ? hostType : "?") + " <- " +
                                std::string(childType ? childType : "?");
        if (!reported.insert(key).second) return;

        ZEKIT_LOGW("layout",
            "%s is not a layout container (derived from Widget) but has child %s: the child "
            "will not be laid out (geometry stays 0x0 and it is invisible, with no compiler "
            "error). Derive from Kit::Panel (recommended) or a LayoutBase container "
            "(Kit::VBoxLayout / Kit::HBoxLayout / Kit::FlowLayout / Kit::GridLayout / "
            "Kit::ScrollView). If this widget manages layout itself, ignore this hint "
            "(AddWidgetUnchecked expresses that intent) — printed once",
            hostType ? hostType : "?", childType ? childType : "?");
    }

    void Widget::destroyChild(Widget& child) {
        RemoveWidget(child);

        OnLayoutInputChanged();
        RequestWindowRedraw();

        if (Window* win = window()) win->RemoveWidget(child);

        auto& owned = owned_;
        std::size_t slot = child.ownedSlot_;
        if (!(slot < owned.size() && owned[slot].get() == &child)) {
            slot = owned.size();
            for (std::size_t i = 0; i < owned.size(); ++i) {
                if (owned[i].get() == &child) { slot = i; break; }
            }
        }
        if (slot >= owned.size()) return;

        // Release in O(1): owned_ order is irrelevant, so swap the last entry into
        // the hole instead of shifting. The child dies at the assignment / pop_back
        // below; clear its slot before that so its destructor sees a clean state.
        child.ownedSlot_ = kNoOwnedSlot;
        const std::size_t last = owned.size() - 1;
        if (slot != last) {
            owned[slot] = std::move(owned[last]);
            owned[slot]->ownedSlot_ = slot;
        }
        owned.pop_back();
    }

    bool Widget::HitTest(float x, float y) const {
        return x >= x_ && x < x_ + w_ && y >= y_ && y < y_ + h_;
    }

    void Widget::SetFillWindow(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        fillWindow_ = on;
    }

    void Widget::notifyLayoutInputChanged() {
        if (movedFrom_) return;
        if (!parent_) {
            if (Window* win = window(); win && win->hostUnavailable()) {
                const std::string type = DemangleTypeName(typeid(*this));
                if (DefenseLogOnce("lifetime:state:" + type)) {
                    ZEKIT_LOGD("widget",
                        "DEF_LIFETIME widget state/data changed on a closed or destroying window "
                        "(type=%s); change accepted, redraw/layout dropped", type.c_str());
                }
            }
        }
        // L3：上行传播只标脏/登记回调，窗口侧动作（布局轮推进/帧请求/hover 重同步）
        // 整条传播只做一次；窗口定位惰性化——只有未被 laying_/propagating_ 门过滤的
        // 层级才真正做一次 window() 上行查找（布局写回路径整条链被门过滤，零额外开销）。
        detail::PropagationCtx& ctx = detail::g_propCtx;
        const bool outermost = (ctx.depth == 0);
        if (outermost) {
            ctx.origin = this;
            ctx.win = nullptr;
            ctx.winResolved = false;
            ctx.windowTouched = false;
        }
        ++ctx.depth;
        // A parent inside its own DoLayout recomputes all child geometry anyway; skip the
        // per-child notification. Hit-index invalidation is driven by actual geometry
        // changes (see EnsureLayout / the geometry setters), not by layout-input hints.
        if (parent_ && !parent_->performingLayout()) parent_->OnLayoutInputChanged();
        --ctx.depth;
        if (!(parent_ && parent_->performingLayout()))
            invalidateHintCache();
        if (outermost) {
            ctx.win = nullptr;
            ctx.origin = nullptr;
            ctx.winResolved = false;
        }
    }

    void Widget::SetPosition(float x, float y) {
        if (rejectIfMovedFrom(__func__)) return;
        // 静默覆盖提示：父容器是布局容器时，位置每轮都会被排版结果重写（与 SetSize 交叉轴被 Stretch 覆盖同类）。
        // 只提示一次，不改变布局结果。
        if (parent_ && parent_->arrangesChildren() && (x_ != x || y_ != y)) {
            static std::atomic<bool> warned{ false };
            if (!warned.exchange(true, std::memory_order_relaxed)) {
                char* demangled = nullptr;
#if defined(__GNUG__)
                int st = 0;
                demangled = abi::__cxa_demangle(typeid(*this).name(), nullptr, nullptr, &st);
                if (st != 0) { std::free(demangled); demangled = nullptr; }
#endif
                const char* typeName = demangled ? demangled : typeid(*this).name();
                ZEKIT_LOGW("layout",
                    "%s SetPosition is overridden by the parent layout container: position is "
                    "managed by the parent layout; SetPosition is only effective in non-layout "
                    "(absolute) containers — printed once",
                    typeName);
                if (demangled) std::free(demangled);
            }
        }

        const float ox = x_, oy = y_;
        x_ = x;
        y_ = y;
        if (x_ == ox && y_ == oy) return;
        BumpHitIndexEpoch();
        notifyLayoutInputChanged();
    }

    void Widget::applyThemeToNewChild(Widget& child) {
        if (Window* win = child.window()) win->applyThemeToPristine(child);
    }

    void Widget::setActualPosition(float x, float y) {
        const float ox = x_, oy = y_;
        x_ = x;
        y_ = y;
        if (x_ == ox && y_ == oy) return;
        notifyLayoutInputChanged();
    }

    void Widget::SetSize(float width, float height) {
        if (rejectIfMovedFrom(__func__)) return;
        onSetSize(width, height);
    }

    void Widget::onSetSize(float width, float height) {
        if (rejectIfMovedFrom(__func__)) return;
        width = sanitizeDimension(*this, width, __func__, "width");
        height = sanitizeDimension(*this, height, __func__, "height");
        const float ow = w_, oh = h_;
        w_ = width;
        h_ = height;
        clampSize();
        prefW_ = w_;
        prefH_ = h_;
        if (w_ == ow && h_ == oh) return;
        BumpHitIndexEpoch();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void Widget::SetGeometry(float x, float y, float width, float height) {
        if (rejectIfMovedFrom(__func__)) return;
        const bool posChanged = (x_ != x || y_ != y);
        x_ = x;
        y_ = y;
        SetSize(width, height);
        if (posChanged) BumpHitIndexEpoch();
    }

    void Widget::SetX(float x) {
        if (rejectIfMovedFrom(__func__)) return;
        if (x_ == x) return;
        x_ = x;
        BumpHitIndexEpoch();
        notifyLayoutInputChanged();
    }

    void Widget::SetY(float y) {
        if (rejectIfMovedFrom(__func__)) return;
        if (y_ == y) return;
        y_ = y;
        BumpHitIndexEpoch();
        notifyLayoutInputChanged();
    }

    void Widget::SetWidth(float width) {
        if (rejectIfMovedFrom(__func__)) return;
        width = sanitizeDimension(*this, width, __func__, "width");
        const float ow = w_;
        w_ = width;
        clampSize();
        prefW_ = w_;
        if (w_ == ow) return;
        BumpHitIndexEpoch();
        notifyLayoutInputChanged();
    }

    void Widget::SetHeight(float height) {
        if (rejectIfMovedFrom(__func__)) return;
        height = sanitizeDimension(*this, height, __func__, "height");
        const float oh = h_;
        h_ = height;
        clampSize();
        prefH_ = h_;
        if (h_ == oh) return;
        BumpHitIndexEpoch();
        notifyLayoutInputChanged();
    }

    float Widget::x() const {
        if (rejectIfMovedFrom(__func__)) return 0.0f;
        return x_;
    }
    float Widget::y() const {
        if (rejectIfMovedFrom(__func__)) return 0.0f;
        return y_;
    }
    float Widget::width() const {
        if (rejectIfMovedFrom(__func__)) return 0.0f;
        return w_;
    }
    float Widget::height() const {
        if (rejectIfMovedFrom(__func__)) return 0.0f;
        return h_;
    }

    float Widget::prefWidth() const {
        if (rejectIfMovedFrom(__func__)) return 0.0f;
        float v = prefW_;
        if (v < minW_) v = minW_;
        if (v > maxW_) v = maxW_;
        return v;
    }

    float Widget::prefHeight() const {
        if (rejectIfMovedFrom(__func__)) return 0.0f;
        float v = prefH_;
        if (v < minH_) v = minH_;
        if (v > maxH_) v = maxH_;
        return v;
    }

    bool Widget::AutoSize() {
        if (rejectIfMovedFrom(__func__)) return false;
        if (prefW_ > 0.0f && prefH_ > 0.0f) return false;

        const float ow = w_, oh = h_;

        if (prefW_ > 0.0f) {
            w_ = prefW_;
        } else {
            const float hw = cachedHintWidth();
            w_ = (hw > 0.0f) ? hw : defaultW_;
        }
        if (prefH_ > 0.0f) {
            h_ = prefH_;
        } else {
            const float hh = cachedHintHeight();
            h_ = (hh > 0.0f) ? hh : defaultH_;
        }
        clampSize();

        if (w_ == ow && h_ == oh) return false;

        BumpHitIndexEpoch();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
        return true;
    }

    void Widget::clampSize() {
        if (w_ < minW_) w_ = minW_;
        if (w_ > maxW_) w_ = maxW_;
        if (h_ < minH_) h_ = minH_;
        if (h_ > maxH_) h_ = maxH_;
    }

    void Widget::restorePrefSize() {
        float pw = prefW_;
        if (pw <= 0.0f) {
            const float hw = cachedHintWidth();
            layoutHintW_ = hw;
            layoutHintWValid_ = true;
            pw = (hw > 0.0f) ? hw : defaultW_;
        } else {
            layoutHintWValid_ = false;
        }
        float ph = prefH_;
        if (ph <= 0.0f) {
            const float hh = cachedHintHeight();
            layoutHintH_ = hh;
            layoutHintHValid_ = true;
            ph = (hh > 0.0f) ? hh : defaultH_;
        } else {
            layoutHintHValid_ = false;
        }
        w_ = pw;
        h_ = ph;
        clampSize();
    }

    bool Widget::geometryMatchesHint(float hintW, float hintH) const {
        const bool wOk = prefWidth() > 0.0f
            || (layoutHintWValid_ && layoutHintW_ == hintW)
            || width() == hintW;
        const bool hOk = prefHeight() > 0.0f
            || (layoutHintHValid_ && layoutHintH_ == hintH)
            || height() == hintH;
        return wOk && hOk;
    }

    void Widget::setActualSize(float w, float h) {
        if (w == w_ && h == h_) return;
        w_ = w;
        h_ = h;
        clampSize();
    }

    void Widget::SetMinSize(float minWidth, float minHeight) {
        if (rejectIfMovedFrom(__func__)) return;
        const float nw = (std::isfinite(minWidth)  && minWidth  > 0.0f) ? std::min(minWidth,  65536.0f) : 0.0f;
        const float nh = (std::isfinite(minHeight) && minHeight > 0.0f) ? std::min(minHeight, 65536.0f) : 0.0f;
        if (minW_ == nw && minH_ == nh) return;

        minW_ = nw;
        minH_ = nh;

        if (maxW_ < minW_) maxW_ = minW_;
        if (maxH_ < minH_) maxH_ = minH_;

        const float ow = w_, oh = h_;
        clampSize();
        if (w_ != ow || h_ != oh) BumpHitIndexEpoch();
        notifyLayoutInputChanged();
    }

    void Widget::SetMaxSize(float maxWidth, float maxHeight) {
        if (rejectIfMovedFrom(__func__)) return;
        const float nw = (std::isfinite(maxWidth)  && maxWidth  > 0.0f) ? maxWidth  : FLT_MAX;
        const float nh = (std::isfinite(maxHeight) && maxHeight > 0.0f) ? maxHeight : FLT_MAX;
        if (maxW_ == nw && maxH_ == nh) return;

        maxW_ = nw;
        maxH_ = nh;

        if (minW_ > maxW_) minW_ = maxW_;
        if (minH_ > maxH_) minH_ = maxH_;

        const float ow = w_, oh = h_;
        clampSize();
        if (w_ != ow || h_ != oh) BumpHitIndexEpoch();
        notifyLayoutInputChanged();
    }

    void Widget::SetMinWidth(float w) {
        if (rejectIfMovedFrom(__func__)) return;
        const float v = (std::isfinite(w) && w > 0.0f) ? std::min(w, 65536.0f) : 0.0f;
        if (minW_ == v) return;
        minW_ = v;
        if (maxW_ < minW_) maxW_ = minW_;
        const float ow = w_, oh = h_;
        clampSize();
        if (w_ != ow || h_ != oh) BumpHitIndexEpoch();
        notifyLayoutInputChanged();
    }

    void Widget::SetMinHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        const float v = (std::isfinite(h) && h > 0.0f) ? std::min(h, 65536.0f) : 0.0f;
        if (minH_ == v) return;
        minH_ = v;
        if (maxH_ < minH_) maxH_ = minH_;
        const float ow = w_, oh = h_;
        clampSize();
        if (w_ != ow || h_ != oh) BumpHitIndexEpoch();
        notifyLayoutInputChanged();
    }

    void Widget::SetMaxWidth(float w) {
        if (rejectIfMovedFrom(__func__)) return;
        const float v = (std::isfinite(w) && w > 0.0f) ? w : FLT_MAX;
        if (maxW_ == v) return;
        maxW_ = v;
        if (minW_ > maxW_) minW_ = maxW_;
        const float ow = w_, oh = h_;
        clampSize();
        if (w_ != ow || h_ != oh) BumpHitIndexEpoch();
        notifyLayoutInputChanged();
    }

    void Widget::SetMaxHeight(float h) {
        if (rejectIfMovedFrom(__func__)) return;
        const float v = (std::isfinite(h) && h > 0.0f) ? h : FLT_MAX;
        if (maxH_ == v) return;
        maxH_ = v;
        if (minH_ > maxH_) minH_ = maxH_;
        const float ow = w_, oh = h_;
        clampSize();
        if (w_ != ow || h_ != oh) BumpHitIndexEpoch();
        notifyLayoutInputChanged();
    }

    float Widget::minWidth() const {
        if (rejectIfMovedFrom(__func__)) return 0.0f;
        return minW_;
    }
    float Widget::maxWidth() const {
        if (rejectIfMovedFrom(__func__)) return FLT_MAX;
        return maxW_;
    }
    float Widget::minHeight() const {
        if (rejectIfMovedFrom(__func__)) return 0.0f;
        return minH_;
    }
    float Widget::maxHeight() const {
        if (rejectIfMovedFrom(__func__)) return FLT_MAX;
        return maxH_;
    }

    void Widget::SetMargin(float left, float top, float right, float bottom) {
        if (rejectIfMovedFrom(__func__)) return;
        if (margin_.left == left && margin_.top == top &&
            margin_.right == right && margin_.bottom == bottom) return;
        margin_ = { left, top, right, bottom };
        notifyLayoutInputChanged();
    }

    void Widget::SetMargin(float horizontal, float vertical) {
        if (rejectIfMovedFrom(__func__)) return;
        if (margin_.left == horizontal && margin_.top == vertical &&
            margin_.right == horizontal && margin_.bottom == vertical) return;
        margin_ = { horizontal, vertical, horizontal, vertical };
        notifyLayoutInputChanged();
    }

    void Widget::SetFlexGrow(float grow) {
        if (rejectIfMovedFrom(__func__)) return;
        const float v = (std::isfinite(grow) && grow > 0.0f) ? grow : 0.0f;
        if (flexGrow_ == v) return;
        flexGrow_ = v;
        notifyLayoutInputChanged();
    }

    void Widget::SetAlignSelf(AlignItems a) {
        if (rejectIfMovedFrom(__func__)) return;
        if (hasAlignSelf_ && alignSelf_ == a) return;
        alignSelf_ = a;
        hasAlignSelf_ = true;
        notifyLayoutInputChanged();
    }

    void Widget::ClearAlignSelf() {
        if (rejectIfMovedFrom(__func__)) return;
        if (!hasAlignSelf_) return;

        alignSelf_ = AlignItems::Stretch;
        hasAlignSelf_ = false;
        notifyLayoutInputChanged();
    }

    void Widget::SetAcceptFileDrop(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (acceptFileDrop_ == on) return;
        acceptFileDrop_ = on;
        if (on) {
            if (Window* w = window()) w->SetAcceptFileDrop(true);
        }
        RequestWindowRedraw();
    }

    void Widget::SetUseGlobalStyle(bool use) {
        if (rejectIfMovedFrom(__func__)) return;
        if (useGlobalStyle_ == use) return;
        useGlobalStyle_ = use;

        // Already attached: re-inject this subtree now, otherwise the switch
        // would only take effect at the next theme switch -- which reads as
        // "the setter did nothing". Detached widgets just carry the flag; the
        // attach-time injection reads it.
        if (Window* win = window())
            win->RefreshWidgetStyle(*this);

        RequestWindowRedraw();
    }

    void Widget::SetStyleTag(std::type_index tag) {
        if (rejectIfMovedFrom(__func__)) return;
        if (styleTag_ == tag && useGlobalStyle_) return;
        styleTag_ = tag;
        useGlobalStyle_ = true;      // "use this style" implies "use the global table"

        if (Window* win = window())
            win->RefreshWidgetStyle(*this);

        RequestWindowRedraw();
    }

    void Widget::ClearStyle() {
        if (rejectIfMovedFrom(__func__)) return;
        if (!hasStyleTag()) return;
        styleTag_ = std::type_index(typeid(void));

        if (Window* win = window())
            win->RefreshWidgetStyle(*this);

        RequestWindowRedraw();
    }

    void Widget::PushGlobalGeometry() {
        if (rejectIfMovedFrom(__func__)) return;
        if (geoOverridden_) return;

        // Save the size intent as it was BEFORE the override. prefW_/prefH_ are
        // the "what the user asked for" values that layout restores each round,
        // so they are the right thing to put back.
        geoBaseW_    = prefW_;
        geoBaseH_    = prefH_;
        geoBaseMinW_ = minW_;
        geoBaseMinH_ = minH_;
        geoBaseMaxW_ = maxW_;
        geoBaseMaxH_ = maxH_;
        geoOverridden_ = true;
    }

    void Widget::PopGlobalGeometry() {
        if (rejectIfMovedFrom(__func__)) return;
        if (!geoOverridden_) return;
        geoOverridden_ = false;

        // Constraints first, then the size (SetSize clamps), mirroring the
        // order ApplyGeometryTo uses on the way in.
        SetMinSize(geoBaseMinW_, geoBaseMinH_);
        SetMaxSize(geoBaseMaxW_, geoBaseMaxH_);
        SetSize(geoBaseW_, geoBaseH_);

        // Sizes are layout input: tell the parent so the row/column reflows
        // around the restored natural size.
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

}
