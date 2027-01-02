#include "pch.h"
#include "framework.h"

#include "include/Zekit.h"
#include "include/ZeAnimation.h"
#include "ZeAnimationInternal.h"
#include "ZeInspectorInternal.h"
#include "include/ZeLog.h"
#include "include/ZeCrash.h"
#include "ZePlatformWindow.h"
#include "ZeRhiBackend.h"
#include "ZeExternalBackend.h"
#include "include/ZeCanvasRenderer.h"
#include "ZeHitTest.h"
#include "ZeHitIndex.h"
#include "ZeFrameCollector.h"
#include "ZePaintCache.h"
#include "ZeFontRenderer.h"
#include "ZeImageStore.h"
#include "include/ZeLayoutBase.h"
#include "include/ZeScrollView.h"
#include "ZeDragDropInternal.h"
#include "include/ZeTooltip.h"
#include "include/ZeCanvasView.h"
#include "include/ZePopupHost.h"
#include "ZeOverlayHost.h"
#include "ZeSubWindow.h"
#include "ZeBuiltinFileDialog.h"
#include "ZeDefenseInternal.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <array>
#include <chrono>
#include <thread>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <typeinfo>
#include <iostream>
#include <limits>
#include <mutex>
#include <string>
#include <vector>
#include <deque>
#include <unordered_map>
#include <unordered_set>

#define ZEKIT_VERSION "1.0.0"

#if defined(_WIN32)
#  define ZEKIT_HAS_COMPOSITION_API 1
#else
#  define ZEKIT_HAS_COMPOSITION_API 0
#endif

namespace {
    // Weak reference helper for event dispatch: survives callback-driven destruction.
    inline Kit::WidgetHandle<Kit::Widget> HoldWidget(Kit::Widget* w) {
        if (!w) return Kit::WidgetHandle<Kit::Widget>();
        return Kit::WidgetHandle<Kit::Widget>::from(*w);
    }

    int& LiveWindowCount() { static int n = 0; return n; }
    int& AnchorWindowCount() { static int n = 0; return n; }
    int& ExecLoopCount()   { static int n = 0; return n; }

    inline bool EnvFlag(const char* name) {
        const char* v = std::getenv(name);
        return v && *v != '\0' && *v != '0';
    }

    inline bool TraceLoopVerbose() {
        static const bool on = EnvFlag("ZEKIT_TRACE_LOOP");
        return on;
    }

    inline bool PaintCacheOff() {
        static const bool off = EnvFlag("ZEKIT_NO_PAINT_CACHE");
        return off;
    }

    /// @brief 静止帧整帧跳过的兜底开关：ZEKIT_NO_FRAME_SKIP=1 时永不跳过。
    inline bool FrameSkipOff() {
        static const bool off = EnvFlag("ZEKIT_NO_FRAME_SKIP");
        return off;
    }

    inline bool TracePaint() {
        static const bool on = [] {
            const bool enabled = EnvFlag("ZEKIT_TRACE_PAINT");
            if (enabled) Kit::Log::SetLevel(Kit::Log::Level::Debug);
            return enabled;
        }();
        return on;
    }

    void DismissWindowPopups(Kit::Window& w) {
        w.VisitTree([](Kit::Widget& wd, int) {
            if (auto* ph = dynamic_cast<Kit::PopupHostWidget*>(&wd))
                ph->CollapsePopup();
        });
        Kit::OverlayHost::Dismiss(w);
    }

    [[maybe_unused]] std::string ThemeHex(const Kit::Color4f& c) {
        const auto ch = [](float v) {
            if (v < 0.0f) v = 0.0f;
            if (v > 1.0f) v = 1.0f;
            return static_cast<unsigned>(v * 255.0f + 0.5f);
            };
        char buf[8];
        std::snprintf(buf, sizeof buf, "#%06X", (ch(c.r) << 16) | (ch(c.g) << 8) | ch(c.b));
        return buf;
    }

    constexpr std::size_t kKeySlots = 256;

    constexpr int kAutoGeometry = (std::numeric_limits<int>::min)();

    constexpr int kAutoSizeNum = 3;
    constexpr int kAutoSizeDen = 5;
    constexpr int kAutoMinW = 320;
    constexpr int kAutoMinH = 240;
    constexpr int kAutoFallbackW = 480;
    constexpr int kAutoFallbackH = 320;

    // Upper bound for window client dimensions: stays inside GPU swapchain/texture limits,
    // X11's 16-bit geometry values, and keeps the frame buffer size bounded in memory.
    constexpr int kMaxWindowDimension = 8192;

    int ClampWindowDimension(int v) {
        if (v < 1) return 1;
        if (v > kMaxWindowDimension) return kMaxWindowDimension;
        return v;
    }

    int AutoLength(int hostLen, int floorLen, int fallbackLen) {
        if (hostLen <= 0) return fallbackLen;
        int v = hostLen * kAutoSizeNum / kAutoSizeDen;
        if (v < floorLen) v = floorLen;
        if (v > hostLen) v = hostLen;
        return std::max(1, v);
    }

    void ResolveChildGeometry(Kit::Window& host, int& x, int& y, int& w, int& h) {
        const bool autoW = (w <= 0);
        const bool autoH = (h <= 0);
        const bool autoX = (x == kAutoGeometry);
        const bool autoY = (y == kAutoGeometry);
        if (!autoW && !autoH && !autoX && !autoY) return;

        int hostW = 0, hostH = 0;
        host.GetClientSize(hostW, hostH);

        if (autoW) w = AutoLength(hostW, kAutoMinW, kAutoFallbackW);
        if (autoH) h = AutoLength(hostH, kAutoMinH, kAutoFallbackH);

        if (autoX) x = (hostW > 0) ? std::max(0, (hostW - w) / 2) : 0;
        if (autoY) y = (hostH > 0) ? std::max(0, (hostH - h) / 2) : 0;
    }
}

extern "C" const char* zekit_version() {
    return "Zekit version: " ZEKIT_VERSION;
}

namespace Kit {

    void AttachPlatformHost(void* host) {
        Plat::AttachPlatformHost(host);
    }

    bool HideConsole() {
        return Plat::HideConsole();
    }

    bool ShowConsole() {
        return Plat::ShowConsole();
    }

    void SetupEntryConsole() {
        Plat::SetupEntryConsole();
    }

    struct Window::Impl : Plat::IWindowHost {
        std::unique_ptr<Plat::IWindow> m_native;

        void* hostKitWindow() override { return m_ownerWindow; }

        // 创建本窗口的 UI 线程：控件树只能由该线程访问/修改。
        // 在 Impl 构造时（= Window 构造线程）捕获，不新增公开 API。
        std::thread::id uiThread = std::this_thread::get_id();

        void* NativeHandle() const { return m_native ? m_native->NativeHandle() : nullptr; }

        bool NativeClosed() const { return !m_native || m_native->IsClosed(); }

        void* m_nativeHandle = nullptr;

        bool  m_isChild = false;

        bool  m_gadget = false;

        Impl* m_parentImpl = nullptr;

        bool m_inheritOnParentClose = false;
        bool m_inherited = false;
        bool m_countsAsLive = false;
        bool m_countsAsAnchor = false;
        std::function<void(Window&)> m_onInherited;
        std::vector<Impl*> m_dependents;

        bool m_backendShared = false;

        SubWindow* m_emulated = nullptr;

        bool m_emulatedClosed = false;

        bool m_childDisplayPrimed = false;

        bool m_userHidden = false;

        void createEmulatedChild(Window& parent, int x, int y, int width, int height) {
            SubWindowDesc d;
            d.x      = static_cast<float>(x);
            d.y      = static_cast<float>(y);
            d.width  = static_cast<float>(width);
            d.height = static_cast<float>(height);
            d.closable = true;
            d.movable  = true;

            SubWindow& sw = parent.AddWidget(SubWindow(d));
            sw.SetClosable(true);
            sw.SetMovable(true);
            m_emulated = &sw;

            sw.Open();

            sw.SetOnClosed([this](Widget&) {
                m_emulatedClosed = true;
                if (m_onClosed && m_ownerWindow) {
                    std::function<void(Window&)> cb = m_onClosed;
                    cb(*m_ownerWindow);
                }
            });

            m_followSystem = false;
            m_dark = parent.m_impl->m_dark;
            m_userTheme = false;
            m_theme = parent.m_impl->m_theme;
            m_api  = parent.m_impl->m_api;
            m_gpu  = parent.m_impl->m_gpu;

        }

        void registerDependent(Impl* child) {
            if (!child) return;
            m_dependents.push_back(child);
        }

        void unregisterDependent(Impl* child) {
            m_dependents.erase(
                std::remove(m_dependents.begin(), m_dependents.end(), child),
                m_dependents.end());
        }

        static std::vector<Impl*>& HeirRegistry() { static std::vector<Impl*> v; return v; }

        static void RegisterHeir(Impl* p) {
            if (!p) return;
            auto& v = HeirRegistry();
            if (std::find(v.begin(), v.end(), p) == v.end()) v.push_back(p);
        }

        static void UnregisterHeir(Impl* p) {
            auto& v = HeirRegistry();
            v.erase(std::remove(v.begin(), v.end(), p), v.end());
        }

        static bool AnyHeirWantsFrame() {
            for (Impl* h : HeirRegistry())
                if (h && !h->NativeClosed() && h->anyWidgetWantsFrame()) return true;
            return false;
        }

        static void RenderHeirFrames(bool force) {
            std::vector<Impl*> heirs = HeirRegistry();
            for (Impl* h : heirs) {
                if (!h || h->NativeClosed()) continue;
                if (!force && !h->anyWidgetWantsFrame()) continue;
                h->RenderFrame();
            }
        }

        static std::vector<Impl*>& ExecHosts() { static std::vector<Impl*> v; return v; }

        bool hasSharedDependents() const {
            for (Impl* kid : m_dependents) {
                if (!kid) continue;
                if (kid->NativeClosed()) continue;
                if (kid->m_backendShared) return true;
            }
            return false;
        }

        void promoteInheritingChildren() {
            if (m_dependents.empty()) return;

            std::vector<Impl*> kids = m_dependents;
            for (Impl* kid : kids) {
                if (!kid || kid->m_inherited) continue;
                if (!kid->m_inheritOnParentClose) continue;
                if (kid->NativeClosed()) continue;
                if (!kid->m_native) continue;
                if (!kid->m_native->ReleaseFromHost()) continue;

                kid->m_parentImpl->unregisterDependent(kid);
                kid->m_parentImpl = nullptr;
                kid->m_isChild = false;
                kid->m_inherited = true;
                if (!kid->m_countsAsLive) {
                    kid->m_countsAsLive = true;
                    ++LiveWindowCount();
                }
                if (!kid->m_countsAsAnchor) {
                    kid->m_countsAsAnchor = true;
                    ++AnchorWindowCount();
                }
                RegisterHeir(kid);

                if (kid->m_onInherited && kid->m_ownerWindow) {
                    std::function<void(Window&)> cb = kid->m_onInherited;
                    cb(*kid->m_ownerWindow);
                }
            }
        }

        void dismissOwnedSurfaces() {
            if (!m_ownerWindow) return;

            OverlayHost::Dismiss(*m_ownerWindow);
            NotifyToastHostClosing(*m_ownerWindow);

            std::vector<Impl*> kids = m_dependents;
            for (Impl* kid : kids) {
                if (!kid || kid->NativeClosed()) continue;
                if (!kid->m_ownerWindow) continue;
                kid->m_ownerWindow->Close();
            }
        }

        std::unique_ptr<Rhi::IBackend> m_renderBackend;

        Rhi::Api m_api = Rhi::DefaultApi();

        Rhi::Gpu m_gpu = Rhi::DefaultGpu();

        float m_clearAlpha = 1.0f;

        std::shared_ptr<Kit::ICanvasRenderer> m_externalRenderer;

        bool m_geomValid = false;
        int  m_geomOx = 0;
        int  m_geomOy = 0;
        int  m_geomW = 0;
        int  m_geomH = 0;

        bool createBackendObject() {
            if (m_renderBackend) return true;

            if (m_externalRenderer) {
                m_renderBackend = std::make_unique<Rhi::ExternalBackend>(m_externalRenderer);
                m_api = Rhi::Api::External;
                return true;
            }

            if (m_isChild && m_parentImpl) {
                if (!m_parentImpl->m_renderBackend || !m_parentImpl->m_renderBackend->IsReady())
                    m_parentImpl->ensureBackend();

                if (m_parentImpl->m_renderBackend
                    && m_parentImpl->m_renderBackend->CanShareContext()) {
                    int W = 0, H = 0;
                    if (m_native) m_native->GetClientSize(W, H);
                    m_renderBackend.reset(
                        m_parentImpl->m_renderBackend->CreateShared(m_nativeHandle, W, H,
                                                                    m_clearAlpha));
                    if (m_renderBackend) {
                        m_renderBackend->SetClearAlpha(m_clearAlpha);
                        m_backendShared = true;
                        return true;
                    }
                }
            }

            m_renderBackend.reset(Rhi::CreateBackend(m_api));
            if (!m_renderBackend) return false;
            m_backendShared = false;

            m_renderBackend->SetGpu(m_gpu);
            m_renderBackend->SetClearAlpha(m_clearAlpha);
            return true;
        }

        bool preheatBackend() {
            if (const char* v = std::getenv("ZEKIT_PREHEAT_DEVICE"))
                if (*v == '0' || *v == '\0') return false;

            if (!m_native || m_native->IsClosed()) return false;
            if (!m_nativeHandle) return false;
            if (!createBackendObject()) return false;
            return m_renderBackend->Preheat(m_nativeHandle);
        }

        bool ensureBackend() {
            if (m_renderBackend && m_renderBackend->IsReady()) {
                // 共享上下文的子窗口（通知窗等）在 preheatBackend() 阶段就已就绪，
                // 直接返回会跳过纹理 sink 挂接：FontRenderer 的 sink_ 为空，Resolve()
                // 永远返回空指针，条体/图标能画而文字一个顶点都产不出来。
                // 重复挂接只是指针赋值，幂等且开销可忽略。
                m_renderBackend->AttachTextureSinks(&m_fontRenderer, &m_imageStore);
                publishCrashSummary();
                return true;
            }
            if (!m_renderEnabled) return false;
            if (!m_native || m_native->IsClosed()) return false;

            if (m_nativeHandle == nullptr) return false;

            int W = 0, H = 0;
            m_native->GetClientSize(W, H);

            if (!createBackendObject()) return false;

            if (!m_renderBackend->Init(m_nativeHandle, W, H)) {
                if (m_renderBackend->api() == Rhi::Api::External) return false;

                const Rhi::Api requested = m_renderBackend->api();

                if (requested == Rhi::Api::Software) {
                    m_renderBackend.reset();
                    return false;
                }

                Rhi::Api fallback[2];
                int n = 0;
                if (requested != Rhi::Api::OpenGL) fallback[n++] = Rhi::Api::OpenGL;
                fallback[n++] = Rhi::Api::Software;

                Rhi::Api landed = requested;
                bool ok = false;
                for (int i = 0; i < n && !ok; ++i) {
                    const Rhi::Api next = fallback[i];
                    m_renderBackend.reset(Rhi::CreateBackend(next));
                    if (!m_renderBackend) continue;
                    m_renderBackend->SetGpu(m_gpu);
                    m_renderBackend->SetClearAlpha(m_clearAlpha);
                    if (m_renderBackend->Init(m_nativeHandle, W, H)) {
                        ok = true;
                        landed = next;
                    } else {
                        m_renderBackend.reset();
                    }
                }
                if (!ok) {
                    ZEKIT_LOGE("render", "all render backends failed (requested %s)",
                        Rhi::ApiName(requested));
                    return false;
                }

                ZEKIT_LOGW("render", "%s init failed, falling back to %s",
                    Rhi::ApiName(requested), Rhi::ApiName(landed));
            }
            else {
            }

            m_renderBackend->AttachTextureSinks(&m_fontRenderer, &m_imageStore);

            // Replay the clear alpha the window was configured with before the
            // backend existed: SetClearAlpha only forwards to a live backend, and
            // an overlay sets it during construction. Without this the backend
            // kept its opaque default and cleared the surface to the theme canvas
            // colour, covering whatever the mounted widget painted.
            m_renderBackend->SetClearAlpha(m_clearAlpha);

            if (m_clearAlpha <= 0.0f && m_native && !m_native->IsClosed()) {
                const bool perPixel = m_renderBackend->IsPerPixelTransparent();
                m_native->SetPerPixelTransparent(perPixel);
                if (Plat::TraceLifecycle())
                    ZEKIT_LOGD("render",
                        "per-pixel transparency check: backend reports %s",
                        perPixel ? "true (background is transparent)"
                                 : "false (composition chain lacks alpha, falling back to opaque)");
            }

            // 新后端/重建后端的交换链内容是未知的，必须真实绘制一帧，禁止早退/跳过。
            m_lastDrawOk = false;
            publishCrashSummary();
            return true;
        }

        FontRenderer  m_fontRenderer;
        ImageStore    m_imageStore;
        Theme         m_theme = Themes::Light();

        // The theme widgets are injected with: m_theme plus the global
        // per-type overrides (see ZeGlobalStyle.h). Kept as a second copy so
        // that a single widget can opt out (Widget::SetUseGlobalStyle) and
        // still receive the PLAIN m_theme -- one copy could not express
        // "global for everyone except this one".
        Theme         m_themeGlobal = Themes::Light();

        // One augmented copy per style tag (PrimaryButton, GhostButton, ...),
        // same idea as m_themeGlobal but with that tag's patches folded in on
        // top of the unnamed default. Built once per theme application;
        // widgets pick their copy by Widget::styleTag().
        std::unordered_map<std::type_index, Theme> m_themeByTag;

        bool m_dark = false;
        bool m_followSystem = true;
        bool m_userTheme = false;
        Theme m_baseTheme = Themes::Light();

        std::vector<Widget*> m_widgets;

        // Spatial hit-test index over m_widgets. Rebuilt lazily when HitIndexEpochNow()
        // advances (geometry/visibility/tree/layout changes); scroll offsets do not
        // advance the epoch, so scrolling keeps the index valid.
        detail::HitIndex m_hitIndex;

        // Built-in canvas surface: optional paint source owned by this window's caller.
        // When set, RenderFrame collects this subtree instead of m_widgets, translated into surface-local coordinates.
        Widget*     m_canvasRoot = nullptr;
        float       m_canvasOriginX = 0.0f;
        float       m_canvasOriginY = 0.0f;
        Color4f     m_canvasClear{ 0.0f, 0.0f, 0.0f, 1.0f };

        bool m_sawNativeSurface = false;

        // —— 布局传播去抖（L3）：帧前统一触发的布局回调队列 ——
        // push_front 保持"最远祖先先触发"的旧逐层即时语义；set 用于去重。
        // 注意：必须声明在 m_owned 之前——成员按声明逆序析构，控件（m_owned）析构时
        // ~LayoutBase 会调用 removeLayoutChanged 访问本队列，晚于控件析构才安全。
        std::deque<LayoutBase*>         m_pendingLayoutCallbacks;
        std::unordered_set<LayoutBase*> m_pendingLayoutCallbackSet;

        std::vector<std::unique_ptr<Widget>> m_owned;

        std::vector<std::unique_ptr<Window>> m_childWindows;

        FrameCollector       m_collector;
        FrameCollector       m_canvasCollector;
        // Last frame payload actually submitted to DrawFrame (swapped with m_collector in O(1)
        // after a successful draw) — the reference for the "no visual change" skip gate.
        FrameCollector::Fragment m_lastDrawnFrame;

        FrameCollector       m_recorder;
        std::atomic<Widget*> m_paintingWidget{ nullptr };
        uint64_t             m_themeEpoch = 1;
        bool                 m_frameAllDirty = false;

        // —— L1：上次帧的字体渲染缩放（DPI 变化检测 → hint 缓存失效）——
        float m_lastFontScale = -1.0f;
        // 上次布局用到的字体面代次（FontRenderer::FacesEpoch）：首帧前布局会以 0 度量
        // 跑过一次，字体就绪/重建后需要整树重新标脏布局，否则旧尺寸会一直留着。
        uint64_t m_lastFontFacesEpoch = 0;

        std::atomic<uint32_t> m_frameRequests{ 0 };
        uint32_t              m_frameRequestLogs = 0;

        int  m_lastPaintW = -1;
        int  m_lastPaintH = -1;
        std::chrono::steady_clock::time_point m_lastPaintAt{};

        // —— P2/D1：静止帧整帧跳过状态 ——
        /// @brief 上一帧 DrawFrame 是否确实产出了画面（false 时绝不允许跳过）。
        bool m_lastDrawOk = false;
        /// @brief 上一帧实际提交给后端的顶点数，作为跳过前的额外一致性校验。
        std::size_t m_lastDrawVertCount = 0;
        /// @brief 平台层要求强制重绘（Expose/遮挡恢复等）时置位，帧首消费。
        bool m_forceDraw = false;
        /// @brief 上一帧是否有控件处于动画中（paintTree 统计得到，帧尾更新；早退分支不修改）。
        bool m_lastFrameAnimated = false;
        /// @brief 最近一次真正绘制帧所依据的缓存依赖状态：字形内容/丢弃 epoch、主题 epoch、渲染缩放。
        /// 早退前逐项核对，任何一项变化（异步字形落地、后端重建字形纹理、主题/DPI 切换）都拒绝早退。
        uint64_t m_lastPaintGlyphContentEpoch = 0;
        uint64_t m_lastPaintGlyphDropEpoch = 0;
        uint64_t m_lastPaintThemeEpoch = 0;
        uint64_t m_lastPaintDirtyEpoch = 0;
        /// @brief 最近一次成功绘制帧所使用的全量重绘代次（帧末按 env.paintAllEpoch 快照）。
        uint64_t m_lastPaintAllEpoch = PaintAllEpochNow();
        float    m_lastPaintRenderScale = -1.0f;

        /// @brief 本窗口是否还有待帧前统一触发的布局回调（供早退判定；只读，内部使用）。
        bool hasPendingLayoutCallbacks() const { return !m_pendingLayoutCallbacks.empty(); }

        std::chrono::steady_clock::time_point m_lastSizeChangeAt{};

        bool m_geometrySync = false;

        int m_framePhase = 0;

        void verifyFragments() {
            static const bool enabled = [] {
                const char* v = std::getenv("ZEKIT_VERIFY_PAINT");
                return v && *v && *v != '0';
                }();
            if (!enabled) return;

            std::size_t checked = 0, bad = 0;
            std::vector<Widget*> stack(m_widgets.begin(), m_widgets.end());
            while (!stack.empty()) {
                Widget* w = stack.back();
                stack.pop_back();
                if (!w) continue;
                for (Widget* c : w->children()) if (c) stack.push_back(c);

                if (!w->isVisible() || w->paintsOnTop()) continue;
                if (w->wantsAnimationFrame()) continue;
                PaintFragment* pf = PaintCacheAccess::Get(*w);
                if (!pf || !pf->valid || pf->timed) continue;

                FrameCollector::Fragment fresh;
                const uint64_t ce0 = m_fontRenderer.ContentEpoch();
                const uint64_t miss0 = m_fontRenderer.MissCount();

                m_recorder.BeginCapture(fresh);
                if (pf->hasClip && pf->clipW > 0.0f && pf->clipH > 0.0f)
                    m_recorder.PushClip(pf->clipX, pf->clipY, pf->clipW, pf->clipH);
                m_paintingWidget = w;
                w->Paint(m_recorder);
                m_paintingWidget = nullptr;
                m_recorder.EndCapture(fresh);

                if (m_fontRenderer.ContentEpoch() != ce0 || m_fontRenderer.MissCount() != miss0)
                    continue;
                if (pf->env.glyphContentEpoch != m_fontRenderer.ContentEpoch())
                    continue;

                ++checked;
                if (!SameFragment(fresh, pf->frag)) {
                    ++bad;
                    if (bad <= 8) {
                        const std::size_t n = std::min(fresh.verts.size(), pf->frag.verts.size());
                        std::size_t firstDiff = n;
                        for (std::size_t i = 0; i < n; ++i) {
                            if (std::memcmp(&fresh.verts[i], &pf->frag.verts[i], sizeof(UIVertex)) != 0) {
                                firstDiff = i; break;
                            }
                        }
                        if (firstDiff < n) {
                            const UIVertex& rv = pf->frag.verts[firstDiff];
                            const UIVertex& fv = fresh.verts[firstDiff];
                            ZEKIT_LOGE("paint",
                                "cached fragment differs from re-record: %s (%gx%g @ %g,%g) "
                                "recorded %zu verts / %zu indices, fresh %zu verts / %zu indices; "
                                "first differing vertex #%zu recorded=(%g,%g) fresh=(%g,%g)",
                                typeid(*w).name(), static_cast<double>(w->width()),
                                static_cast<double>(w->height()), static_cast<double>(w->x()),
                                static_cast<double>(w->y()), pf->frag.verts.size(),
                                pf->frag.idx.size(), fresh.verts.size(), fresh.idx.size(),
                                firstDiff, static_cast<double>(rv.x), static_cast<double>(rv.y),
                                static_cast<double>(fv.x), static_cast<double>(fv.y));
                        } else {
                            ZEKIT_LOGE("paint",
                                "cached fragment differs from re-record: %s (%gx%g @ %g,%g) "
                                "recorded %zu verts / %zu indices, fresh %zu verts / %zu indices; "
                                "first %zu vertices identical, lengths differ",
                                typeid(*w).name(), static_cast<double>(w->width()),
                                static_cast<double>(w->height()), static_cast<double>(w->x()),
                                static_cast<double>(w->y()), pf->frag.verts.size(),
                                pf->frag.idx.size(), fresh.verts.size(), fresh.idx.size(), n);
                        }
                        if (std::getenv("ZEKIT_VERIFY_DUMP")) {
                            std::string rec, cur;
                            for (const auto& v : pf->frag.verts) {
                                rec += " (";
                                rec += std::to_string(v.x);
                                rec += ",";
                                rec += std::to_string(v.y);
                                rec += ")";
                            }
                            for (const auto& v : fresh.verts) {
                                cur += " (";
                                cur += std::to_string(v.x);
                                cur += ",";
                                cur += std::to_string(v.y);
                                cur += ")";
                            }
                            ZEKIT_LOGE("paint", "recorded verts:%s", rec.c_str());
                            ZEKIT_LOGE("paint", "fresh verts:%s", cur.c_str());
                        }
                    }
                }
            }
            if (bad) {
                ZEKIT_LOGE("paint",
                    "this frame has %zu stale fragments out of %zu checked "
                    "(state changed without marking dirty)", bad, checked);
            }
        }

        static bool SameFragment(const FrameCollector::Fragment& a,
                                 const FrameCollector::Fragment& b) {
            if (a.idx.size() != b.idx.size()) return false;
            if (a.verts.size() != b.verts.size()) return false;
            if (a.batches.size() != b.batches.size()) return false;
            if (!a.verts.empty() && std::memcmp(a.verts.data(), b.verts.data(),
                    a.verts.size() * sizeof(UIVertex)) != 0) return false;
            if (!a.idx.empty() && std::memcmp(a.idx.data(), b.idx.data(),
                    a.idx.size() * sizeof(uint32_t)) != 0) return false;
            for (std::size_t i = 0; i < a.batches.size(); ++i) {
                const auto& x = a.batches[i];
                const auto& y = b.batches[i];
                if (x.texture != y.texture || x.indexOffset != y.indexOffset
                    || x.indexCount != y.indexCount || x.isColor != y.isColor) return false;
            }
            return true;
        }

        // Whether the frame collected this round is byte-identical to the last submitted frame.
        static bool SameFramePayload(const FrameCollector& fc,
                                     const FrameCollector::Fragment& prev) {
            const auto& vs = fc.Vertices();
            const auto& ix = fc.Indices();
            const auto& bs = fc.Batches();
            if (vs.size() != prev.verts.size()) return false;
            if (ix.size() != prev.idx.size()) return false;
            if (bs.size() != prev.batches.size()) return false;
            if (!vs.empty() && std::memcmp(vs.data(), prev.verts.data(),
                    vs.size() * sizeof(UIVertex)) != 0) return false;
            if (!ix.empty() && std::memcmp(ix.data(), prev.idx.data(),
                    ix.size() * sizeof(uint32_t)) != 0) return false;
            for (std::size_t i = 0; i < bs.size(); ++i) {
                const auto& x = bs[i];
                const auto& y = prev.batches[i];
                if (x.texture != y.texture || x.indexOffset != y.indexOffset
                    || x.indexCount != y.indexCount || x.isColor != y.isColor) return false;
            }
            return true;
        }

        Widget*    m_hover = nullptr;
        Widget*    m_pressed = nullptr;
        Widget*    m_focused = nullptr;
        // Keyboard-navigation modality: focus rings appear only after a key event and
        // are dismissed by a mouse press, so mouse click-to-focus stays outline-free.
        bool       m_focusRingVisible = false;

        static constexpr const char* kAutoTooltipName = "__zekit_auto_tooltip";
        Widget* m_tipTarget = nullptr;
        // Cached auto-tooltip widget (owned by the window tree). Kept in sync by
        // DetachWidget; avoids a full-tree FindWidgetDeep search on every hover update.
        Tooltip* m_autoTooltip = nullptr;
        int     m_tipDelay = 400;
        bool    m_tipEnabled = true;

        Tooltip* findAutoTooltip() {
            return m_autoTooltip;
        }

        Tooltip* ensureAutoTooltip() {
            if (!m_ownerWindow) return nullptr;
            if (m_autoTooltip) return m_autoTooltip;
            Tooltip fresh;
            fresh.SetObjectName(kAutoTooltipName);
            fresh.SetShowDelay(0);
            Tooltip& placed = m_ownerWindow->AddWidget(std::move(fresh));
            m_autoTooltip = &placed;
            return &placed;
        }

        void syncAutoTooltip() {
            if (!m_ownerWindow) return;

            if (m_tipTarget && m_tipTarget->window() != m_ownerWindow)
                m_tipTarget = nullptr;

            if (!m_tipEnabled) {
                if (Tooltip* tip = findAutoTooltip()) tip->Dismiss();
                m_tipTarget = nullptr;
                return;
            }

            Widget* want = nullptr;
            for (Widget* w = m_hover; w; w = w->parent()) {
                if (w->hasTooltip()) { want = w; break; }
            }

            Tooltip* tip = findAutoTooltip();
            if (!want) {
                m_tipTarget = nullptr;
                if (tip) tip->Dismiss();
                return;
            }

            if (!tip) {
                m_tipTarget = nullptr;
                ensureAutoTooltip();
                if (m_ownerWindow) m_ownerWindow->RequestRedraw();
                syncAutoTooltip();
                return;
            }

            if (want == m_tipTarget) return;

            m_tipTarget = want;
            TooltipContent c;
            c.title = want->tooltipTitle();
            c.text = want->tooltipText();
            c.icon = want->tooltipIcon();
            tip->RequestShowFor(*want, std::move(c), m_tipDelay);
        }

        float       m_pointerX = 0.0f;
        float       m_pointerY = 0.0f;
        bool        m_pointerInside = false;
        bool        m_hoverStale = false;
        std::array<Widget*, kKeySlots> m_keyDownTarget{};
        MouseButton m_pressedButton = MouseButton::None;

        Kit::Cursor m_cursor = Kit::Cursor::Arrow;

        uint32_t m_primaryPointerId = 0;
        bool     m_primaryActive = false;
        Widget*  m_touchTarget = nullptr;

        float m_softKeyboardHeight = 0.0f;
        bool  m_softKeyboardVisible = false;
        std::function<void(AppLifecycle)> m_lifecycleFn;

        std::function<void(float, float, float, float)> m_safeAreaFn;
        float m_lastSaL = -1.0f, m_lastSaT = -1.0f;
        float m_lastSaR = -1.0f, m_lastSaB = -1.0f;

        bool m_hasIconBig = false;
        bool m_hasIconSmall = false;
        Window*    m_ownerWindow = nullptr;

        Window::DriveMode m_driveMode = Window::DriveMode::EventDriven;
        int m_frameRate = 60;
        Key m_inspectorHotkey = Key::F12;

        bool m_renderEnabled = true;

        std::chrono::steady_clock::time_point m_wakeAt{};
        bool m_wakePending = false;

        std::chrono::steady_clock::time_point m_lastInputAt{};
        std::chrono::steady_clock::time_point m_lastFrameAt{};

        int m_swapIntervalMode = -1;
        int m_lastSwapSent = -1;

        std::atomic<bool> m_redrawPending{ false };

        struct TimerTask {
            uint64_t id = 0;
            int      intervalMs = 0;
            std::chrono::steady_clock::time_point due{};
            std::function<void()> fn;
            bool     repeat = false;
        };
        std::vector<TimerTask> m_timers;
        uint64_t m_nextTimerId = 1;

        Window* timerRoot() {
            Impl* p = this;
            while (p->m_parentImpl) p = p->m_parentImpl;
            return p->m_ownerWindow;
        }

        bool runDueTimers() {
            if (m_timers.empty()) return false;
            const auto now = std::chrono::steady_clock::now();

            std::vector<uint64_t> dueIds;
            dueIds.reserve(m_timers.size());
            for (const TimerTask& t : m_timers)
                if (t.due <= now) dueIds.push_back(t.id);
            if (dueIds.empty()) return false;

            bool ran = false;
            for (uint64_t id : dueIds) {
                const auto it = std::find_if(m_timers.begin(), m_timers.end(),
                    [id](const TimerTask& t) { return t.id == id; });
                if (it == m_timers.end()) continue;

                std::function<void()> fn = it->fn;
                if (it->repeat) {
                    it->due = now + std::chrono::milliseconds(it->intervalMs);
                } else {
                    m_timers.erase(it);
                }
                if (fn) { fn(); ran = true; }
            }
            return ran;
        }

        int nextTimerWaitMs() const {
            if (m_timers.empty()) return -1;
            auto soonest = m_timers.front().due;
            for (const TimerTask& t : m_timers)
                if (t.due < soonest) soonest = t.due;
            const auto d = std::chrono::duration_cast<std::chrono::milliseconds>(
                soonest - std::chrono::steady_clock::now()).count();
            return d < 0 ? 0 : static_cast<int>(d);
        }

        std::mutex m_postMutex;
        std::vector<std::function<void()>> m_posts;

        bool drainPosts() {
            std::vector<std::function<void()>> batch;
            {
                std::lock_guard<std::mutex> lock(m_postMutex);
                if (m_posts.empty()) return false;
                batch.swap(m_posts);
            }
            for (auto& fn : batch)
                if (fn) fn();
            return true;
        }

        bool m_acceptFileDrop = false;
        std::function<void(const std::vector<std::string>&)> m_onFileDrop;
        Widget* m_fileDropWidget = nullptr;

        Widget* m_dropCand = nullptr;

        bool m_dropAccepted = false;

        std::vector<std::string> m_dropFiles;

        // ---- Widget-to-widget drag state (one active drag per window) ----
        struct DragState {
            bool active = false;
            Widget* source = nullptr;
            Widget* target = nullptr;
            DragContext ctx;
            bool hasPreview = false;
            bool customPreview = false;
            DragPreviewPainter previewPainter;
            FrameCollector::Fragment previewFrag;
            float previewOriginX = 0.0f;
            float previewOriginY = 0.0f;
            float previewW = 0.0f;
            float previewH = 0.0f;
            bool autoTickPrimed = false;
            std::chrono::steady_clock::time_point lastAutoTick{};
        };
        DragState m_drag;
        Widget* m_dragCallbackWidget = nullptr;   /// < Guarded raw pointer cleared on detach during callbacks
        float m_pressX = 0.0f;
        float m_pressY = 0.0f;
        bool  m_pressValid = false;

        bool widgetAlive(const Widget* w) const {
            if (!w) return false;
            return isAliveInWindow(w);
        }

        Widget* fileDropTargetAt(float x, float y) {
            if (!m_ownerWindow) return nullptr;
            Widget* hit = m_ownerWindow->hitTestTopmost(x, y);
            for (Widget* w = hit; w; w = w->parent())
                if (w->acceptsFileDrop()) return w;
            return nullptr;
        }

        int SwapIntervalForThisFrame() const {
            if (m_swapIntervalMode >= 0) return m_swapIntervalMode;
            if (m_lastInputAt.time_since_epoch().count() == 0) return 1;
            const auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - m_lastInputAt).count();
            return (ageMs < 300) ? 0 : 1;
        }

        int  m_minW = 0, m_minH = 0;
        int  m_maxW = 0, m_maxH = 0;
        bool m_centerOnResize = true;
        bool m_borderless = false;
        bool m_fullscreen = false;

        bool m_titleBarVisible = true;
        bool m_minBtnEnabled   = true;
        bool m_maxBtnEnabled   = true;
        bool m_closeBtnEnabled = true;

        bool m_enabled = true;

        // 尺寸沉降后的延迟校验：SetSize 只是“请求”，平台可能静默钳制，也可能先送来旧的
        // ConfigureNotify（例如 Show/map 时默认初始尺寸），因此不能把“下一条 Resize 事件”
        // 当作请求的回声——陈旧 ConfigureNotify 与真实钳制在事件流上无法区分，按事件比对会误报。
        // 改为在帧循环里延迟若干帧且距最后一次 SetSize 至少 100ms 再读真实客户区比对。
        int  m_reqW = 0;
        int  m_reqH = 0;
        unsigned m_reqGen = 0;        // 每次 SetSize 自增，旧请求作废
        bool m_reqChecking = false;
        int  m_reqFrames = 0;
        std::chrono::steady_clock::time_point m_reqAt{};

        // 程序化关闭标记：Window::Close() 置位，仅有下一条平台 Close 事件消费；
        // 用户点关闭按钮 / WM_DELETE 不会置位，仍受关闭按钮与 OnCloseRequest 否决约束。
        bool m_programmaticClose = false;

        // 析构期标记：Window::~Window 一开始置位，IsClosed() 立即返回 true，
        // 让宿主的子窗口在宿主析构期间的回调不再触碰宿主半销毁状态。
        bool m_destroying = false;

        std::function<void(Window&)> m_onClosed;

        std::function<bool(Window&)> m_onCloseRequest;

        // Window maximized/restore state: single app callback + widget-scoped observer slots.
        std::function<void(bool)> m_onStateChanged;
        std::function<void(float)> m_onDpiChanged;
        struct StateSlot { const Widget* owner = nullptr; int id = 0; std::function<void(bool)> fn; };
        std::vector<StateSlot> m_stateSlots;
        int m_nextStateSlotId = 1;

        int m_lastMouseX = -1;
        int m_lastMouseY = -1;

        struct FilterSlot {
            EventFilter* filter = nullptr;
            Window::FilterId id = 0;
        };
        std::vector<FilterSlot> m_filters;
        Window::FilterId        m_nextFilterId = 1;

        Window::FilterId AllocFilterId() { return m_nextFilterId++; }

        void OnPointer(const Plat::Event& e) {
            Window* win = m_ownerWindow;
            if (!win) return;

            const KeyboardModifiers mods = FromPlatMods(e.mods);
            const float x = e.x, y = e.y;

            switch (e.kind) {
            case Plat::EventKind::PointerDown:
                if (!m_primaryActive) {
                    m_primaryActive = true;
                    m_primaryPointerId = e.pointerId;
                    WindowAccess::MouseMove(*win, x, y, mods);
                    WindowAccess::MousePress(*win, x, y, MouseButton::Left, mods);
                    frameAfterInput();
                }
                break;

            case Plat::EventKind::PointerMove:
                if (m_primaryActive && e.pointerId == m_primaryPointerId)
                    WindowAccess::MouseMove(*win, x, y, mods);
                break;

            case Plat::EventKind::PointerUp:
                if (m_primaryActive && e.pointerId == m_primaryPointerId) {
                    m_primaryActive = false;
                    WindowAccess::MouseRelease(*win, x, y, MouseButton::Left, mods);
                    WindowAccess::ClearMouse(*win);
                    frameAfterInput();
                }
                break;

            case Plat::EventKind::PointerCancel:
                if (m_primaryActive) {
                    m_primaryActive = false;
                    WindowAccess::CancelPointerCapture(*win);
                    WindowAccess::ClearMouse(*win);
                    frameAfterInput();
                }
                break;

            default: break;
            }

            TouchEvent te;
            switch (e.kind) {
            case Plat::EventKind::PointerDown: te.phase = TouchPhase::Begin;  break;
            case Plat::EventKind::PointerMove: te.phase = TouchPhase::Update; break;
            case Plat::EventKind::PointerUp:   te.phase = TouchPhase::End;    break;
            default:                           te.phase = TouchPhase::Cancel; break;
            }
            te.pointerId = e.pointerId;
            te.x = x; te.y = y;
            te.pointerCount = e.pointerCount > TouchEvent::kMaxPointers
                ? TouchEvent::kMaxPointers : e.pointerCount;
            for (uint32_t i = 0; i < te.pointerCount; ++i) {
                te.pointers[i].id = e.pointers[i].id;
                te.pointers[i].x = e.pointers[i].x;
                te.pointers[i].y = e.pointers[i].y;
            }
            te.modifiers = mods;
            WindowAccess::Touch(*win, te);
        }

        bool AcceptsFileDropAt(float x, float y) override {
            (void)x; (void)y;
            return m_dropAccepted;
        }

        bool IsOpaqueAt(float x, float y) override {
            Window* win = m_ownerWindow;
            if (!win) return true;

            return win->hitTestTopmost(x, y) != nullptr;
        }

        std::shared_ptr<void> PinHost() override {
            if (!m_ownerWindow) return {};
            std::shared_ptr<Window> self = m_ownerWindow->weak_from_this().lock();
            return std::static_pointer_cast<void>(self);
        }

        bool OnPlatformEvent(const Plat::Event& e) override {
            Window* win = m_ownerWindow;
            if (!win) return false;

            // Overlay popup windows are owned by a shared_ptr. A selection callback can rebuild
            // the popup's owner, dropping that shared_ptr while this event is still being handled;
            // keep the window alive until the event dispatch has returned.
            std::shared_ptr<Window> eventPin = win->weak_from_this().lock();

            if (!m_enabled) {
                bool overlayClaims = false;
                switch (e.kind) {
                case Plat::EventKind::MouseMove:
                case Plat::EventKind::MouseDown:
                case Plat::EventKind::MouseUp:
                case Plat::EventKind::MouseWheel: {
                    Widget* hit = m_ownerWindow->hitTestTopmost(e.x, e.y);
                    for (Widget* w = hit; w; w = w->parent()) {
                        if (w->paintsOnTop()) { overlayClaims = true; break; }
                    }
                    break;
                }
                default:
                    break;
                }
                if (!overlayClaims) {
                    switch (e.kind) {
                    case Plat::EventKind::MouseMove:
                    case Plat::EventKind::MouseLeave:
                    case Plat::EventKind::MouseDown:
                    case Plat::EventKind::MouseUp:
                    case Plat::EventKind::MouseWheel:
                    case Plat::EventKind::KeyDown:
                    case Plat::EventKind::KeyUp:
                    case Plat::EventKind::CharInput:
                        return true;
                    default:
                        break;
                    }
                }
            }

            switch (e.kind) {
            case Plat::EventKind::Quit:
                m_quit = true;
                return true;

            case Plat::EventKind::Resize: {
                // 不在这里比对 SetSize 请求值：ConfigureNotify 可能只是窗口 map 时的陈旧初始尺寸，
                // 与真实钳制无法区分；钳制校验统一在帧循环里延迟进行（见 TickSizeRequestCheck）。
                float l = 0, t = 0, r = 0, b = 0;
                win->GetSafeAreaInsets(l, t, r, b);
                if (l != m_lastSaL || t != m_lastSaT || r != m_lastSaR || b != m_lastSaB) {
                    m_lastSaL = l; m_lastSaT = t; m_lastSaR = r; m_lastSaB = b;
                    if (m_safeAreaFn) m_safeAreaFn(l, t, r, b);
                }
                // 尺寸变化可能早于（或未送达）显式脏标记，必须穿透早退判定。
                m_forceDraw = true;
                RenderFrame();
                return true;
            }

            case Plat::EventKind::StateChanged: {
                const bool maximized = e.stateMaximized;
                if (m_onStateChanged) {
                    std::function<void(bool)> cb = m_onStateChanged;
                    cb(maximized);
                }
                // Snapshot the observer list: a slot callback may rebuild the widget subtree and detach slots.
                std::vector<std::pair<int, std::function<void(bool)>>> snap;
                snap.reserve(m_stateSlots.size());
                for (const auto& s : m_stateSlots) snap.emplace_back(s.id, s.fn);
                for (const auto& [id, fn] : snap) {
                    const bool alive = std::any_of(m_stateSlots.begin(), m_stateSlots.end(),
                        [id](const auto& x) { return x.id == id; });
                    if (alive && fn) fn(maximized);
                }
                return true;
            }

            case Plat::EventKind::Redraw:
                // 系统 Expose/遮挡恢复不经过 dirty 标记，必须穿透静止帧跳过快速路径强制重绘；
                // 本窗口自己排出的帧请求（RequestRedraw 回声）只负责驱一帧，是否真的重画
                // 交给跳过判定（无变化就跳过）。
                if (!e.redrawRequested) m_forceDraw = true;
                RenderFrame();
                return true;

            case Plat::EventKind::Wake:
                drainPosts();
                frameAfterInput();
                return true;

            case Plat::EventKind::FileDragEnter:
            case Plat::EventKind::FileDragOver:
            case Plat::EventKind::FileDragLeave:
            case Plat::EventKind::FileDrop: {
                const bool leaving = e.kind == Plat::EventKind::FileDragLeave;

                if (!e.files.empty()) m_dropFiles = e.files;

                auto resolveTarget = [&](float px, float py) -> Widget* {
                    Widget* innermost = fileDropTargetAt(px, py);
                    Widget* took = nullptr;
                    for (Widget* w = innermost; w; w = w->parent()) {
                        if (!w->acceptsFileDrop() || !w->isEnabled()) continue;
                        if (w->OnFileDragEnter(px, py, m_dropFiles)) { took = w; break; }
                        w->RequestWindowRedraw();
                    }
                    if (m_fileDropWidget && m_fileDropWidget != took) {
                        m_fileDropWidget->OnFileDragLeave();
                        m_fileDropWidget->RequestWindowRedraw();
                    }
                    m_fileDropWidget = took;
                    m_dropCand = innermost;
                    if (took) took->RequestWindowRedraw();
                    m_dropAccepted = (took != nullptr) || (m_onFileDrop != nullptr);
                    return took;
                };

                if (leaving) {
                    if (m_fileDropWidget) {
                        m_fileDropWidget->OnFileDragLeave();
                        m_fileDropWidget->RequestWindowRedraw();
                        m_fileDropWidget = nullptr;
                    }
                    m_dropFiles.clear();
                    m_dropCand = nullptr;
                    m_dropAccepted = false;
                    frameAfterInput();
                    return true;
                }

                if (e.kind == Plat::EventKind::FileDrop) {
                    if (!m_fileDropWidget) resolveTarget(e.x, e.y);
                    if (m_fileDropWidget) {
                        m_fileDropWidget->OnFileDrop(e.x, e.y, m_dropFiles);
                        m_fileDropWidget->OnFileDragLeave();
                        m_fileDropWidget->RequestWindowRedraw();
                        m_fileDropWidget = nullptr;
                    } else if (m_onFileDrop) {
                        m_onFileDrop(m_dropFiles);
                    }
                    m_dropFiles.clear();
                    m_dropCand = nullptr;
                    m_dropAccepted = false;
                    frameAfterInput();
                    return true;
                }

                if (e.kind == Plat::EventKind::FileDragEnter) {
                    resolveTarget(e.x, e.y);
                } else {
                    Widget* cand = fileDropTargetAt(e.x, e.y);
                    if (cand != m_dropCand) {
                        resolveTarget(e.x, e.y);
                    } else if (m_fileDropWidget) {
                        m_fileDropWidget->OnFileDragOver(e.x, e.y);
                        m_dropAccepted = true;
                    } else {
                        m_dropAccepted = (m_onFileDrop != nullptr);
                    }
                }

                if (m_fileDropWidget) frameAfterInput();
                return true;
            }

            case Plat::EventKind::Close: {
                // Window close aborts any active widget drag before teardown.
                if (m_ownerWindow && m_drag.active) m_ownerWindow->abortWidgetDragSilently();
                // 窗口关闭：放弃尚未完成的尺寸校验，避免析构后读客户区。
                m_reqChecking = false;
                const bool programmatic = m_programmaticClose;
                m_programmaticClose = false;
                // 程序化 Close() 必须真正关闭：跳过关闭按钮与 OnCloseRequest 否决；
                // 用户/WM 发起的关闭仍完整走两道闸门（真模态必须保住）。
                if (!programmatic) {
                    if (!m_closeBtnEnabled) return true;
                    if (m_onCloseRequest && m_ownerWindow) {
                        std::function<bool(Window&)> ask = m_onCloseRequest;
                        if (!ask(*m_ownerWindow)) return true;
                    }
                }
                const bool sharedDeps = hasSharedDependents();
                if (Plat::TraceLifecycle())
                    ZEKIT_LOGD("window",
                        "Close allowed: early backend teardown=%s, backend=%s",
                        sharedDeps ? "no (shared child windows)" : "yes",
                        m_renderBackend ? Rhi::ApiName(m_renderBackend->api()) : "none");
                promoteInheritingChildren();

                dismissOwnedSurfaces();

                // Window close cancels every animation owned by its widget tree.
                {
                    auto cancelDeep = [](auto&& self, Widget* w) -> void {
                        if (!w) return;
                        w->cancelAnimations();
                        for (Widget* c : w->children()) self(self, c);
                    };
                    for (Widget* w : m_widgets) cancelDeep(cancelDeep, w);
                }
                AnimRuntime::CancelAll();

                if (!sharedDeps) shutdownRenderer();
                return false;
            }

            case Plat::EventKind::MouseMove: {
                m_lastMouseX = static_cast<int>(e.x);
                m_lastMouseY = static_cast<int>(e.y);
                WindowAccess::MouseMove(*win, e.x, e.y, FromPlatMods(e.mods));
                return true;
            }

            case Plat::EventKind::MouseLeave:
                if (m_drag.active) win->finishWidgetDrag(true);
                m_lastMouseX = -1;
                m_lastMouseY = -1;
                WindowAccess::ClearMouse(*win);
                if (m_cursor != Kit::Cursor::Arrow) {
                    m_cursor = Kit::Cursor::Arrow;
                    if (m_native) m_native->SetMouseCursor(Kit::Cursor::Arrow);
                }
                frameAfterInput();
                return true;

            case Plat::EventKind::MouseDown:
                WindowAccess::MousePress(*win, e.x, e.y, FromPlatButton(e.button), FromPlatMods(e.mods));
                frameAfterInput();
                return true;

            case Plat::EventKind::MouseUp:
                WindowAccess::MouseRelease(*win, e.x, e.y, FromPlatButton(e.button), FromPlatMods(e.mods));
                frameAfterInput();
                return true;

            case Plat::EventKind::MouseWheel:
                WindowAccess::MouseWheel(*win, e.x, e.y, e.wheelDelta, FromPlatMods(e.mods));
                return true;

            case Plat::EventKind::PointerDown:
            case Plat::EventKind::PointerMove:
            case Plat::EventKind::PointerUp:
            case Plat::EventKind::PointerCancel:
                OnPointer(e);
                return true;

            case Plat::EventKind::SurfaceChanged: {
                if (m_renderBackend) {
                    m_renderBackend->DetachTextureSinks(&m_fontRenderer, &m_imageStore);
                    m_renderBackend->Shutdown();
                    m_renderBackend.reset();
                }
                m_nativeHandle = NativeHandle();
                if (Plat::TraceLifecycle())
                    ZEKIT_LOGD("window",
                        "SurfaceChanged: render backend torn down, new handle=%s",
                        m_nativeHandle ? "present" : "none (waiting for INIT_WINDOW)");
                if (m_nativeHandle) frameAfterInput();
                return true;
            }

            case Plat::EventKind::SoftKeyboard:
                m_softKeyboardHeight = static_cast<float>(e.height);
                m_softKeyboardVisible = (e.height > 0) || (m_native && m_native->IsSoftKeyboardVisible());
                frameAfterInput();
                return true;

            case Plat::EventKind::AppLifecycleEvent:
                if (e.lifecycle == Plat::AppLifecycle::Paused && m_native)
                    m_native->ShowSoftKeyboard(false);
                if (m_lifecycleFn) m_lifecycleFn(FromPlatLifecycle(e.lifecycle));
                return true;

            case Plat::EventKind::KeyDown:
                WindowAccess::Key(*win, EventType::KeyPress, static_cast<Key>(e.key),
                    e.virtualKey, e.scanCode, e.isRepeat, FromPlatMods(e.mods), 0);
                frameAfterInput();
                return true;

            case Plat::EventKind::KeyUp:
                WindowAccess::Key(*win, EventType::KeyRelease, static_cast<Key>(e.key),
                    e.virtualKey, e.scanCode, false, FromPlatMods(e.mods), 0);
                frameAfterInput();
                return true;

            case Plat::EventKind::CharInput:
                WindowAccess::Key(*win, EventType::CharInput, Key::None,
                    0, 0, false, FromPlatMods(e.mods),
                    static_cast<char32_t>(e.codepoint));
                frameAfterInput();
                return true;

            case Plat::EventKind::Activated:
                frameAfterInput();
                return true;

            case Plat::EventKind::Deactivated:
                if (m_drag.active) win->finishWidgetDrag(true);
                DismissWindowPopups(*win);
                WindowAccess::ClearMouse(*win);
                m_keyDownTarget.fill(nullptr);
                frameAfterInput();
                return true;

            case Plat::EventKind::ThemeChanged:
                win->refreshDarkModeFromSystem();
                frameAfterInput();
                return true;

            case Plat::EventKind::DpiChanged: {
                const int dpi = (e.dpi > 0) ? e.dpi
                    : (m_native ? m_native->Dpi() : 0);
                BumpLayoutEpoch();
                BumpMeasureEpoch();
                if (m_ownerWindow) m_ownerWindow->RequestRedraw();
                if (m_onDpiChanged) {
                    std::function<void(float)> cb = m_onDpiChanged;
                    cb(dpi > 0 ? static_cast<float>(dpi) / 96.0f : 1.0f);
                }
                frameAfterInput();
                return true;
            }

            case Plat::EventKind::ImeStart:
                if (Widget* f = m_focused)
                    if (f->OnImeStartComposition()) { frameAfterInput(); return true; }
                return false;

            case Plat::EventKind::ImeCompose:
                if (Widget* f = m_focused) {
#if defined(_WIN32)
                    if (f->OnImeComposition(static_cast<uint32_t>(e.nativeData),
                        static_cast<uintptr_t>(e.nativeData2))) {
                        frameAfterInput();
                        return true;
                    }
#else
                    // No HIMC outside Windows, so the platform layer hands over
                    // the decoded preedit: nativeData is a NUL-terminated UTF-8
                    // string, nativeData2 its byte length, both valid only for
                    // this dispatch.
                    const char* raw = reinterpret_cast<const char*>(e.nativeData);
                    std::string preedit = raw
                        ? std::string(raw, static_cast<size_t>(e.nativeData2))
                        : std::string();
                    if (f->OnImeCompositionText(preedit)) {
                        frameAfterInput();
                        return true;
                    }
#endif
                }
                return false;

            case Plat::EventKind::ImeEnd:
                if (Widget* f = m_focused)
                    if (f->OnImeEndComposition()) { frameAfterInput(); return true; }
                return false;

            case Plat::EventKind::ImeChar:
                if (Widget* f = m_focused)
                    if (f->OnImeChar(static_cast<wchar_t>(e.codepoint))) { frameAfterInput(); return true; }
                return false;

            case Plat::EventKind::ImeCommit: {
                if (Widget* f = m_focused) {
                    // Platform-private payload: UTF-8 bytes + byte length, valid only
                    // during this dispatch (same convention as ImeCompose on non-Win32).
                    const char* raw = reinterpret_cast<const char*>(e.nativeData);
                    std::string text = raw
                        ? std::string(raw, static_cast<size_t>(e.nativeData2))
                        : std::string();
                    if (f->OnImeCommitText(text)) { frameAfterInput(); return true; }
                }
                return false;
            }

            case Plat::EventKind::SystemButtonGate: {
                switch (e.systemButton) {
                case Plat::SystemButton::Close:      return !m_closeBtnEnabled;
                case Plat::SystemButton::Minimize:   return !m_minBtnEnabled;
                case Plat::SystemButton::Maximize:   return !m_maxBtnEnabled;
                default:                             return false;
                }
            }

            default:
                return false;
            }
        }

        void OnRequestRedraw(Plat::IWindowHost::RedrawReason reason =
                             Plat::IWindowHost::RedrawReason::System) override {
            // 平台侧系统重绘（如 Win32 WM_PAINT / WM_SIZE）不经过 EventKind::Redraw，
            // 同样必须穿透静止帧跳过强制重绘；Scheduled（定时唤醒）与 Requested（本窗口
            // 自己 RequestRedraw 排出的帧请求）交给跳过判定决定是否真的重画。
            const bool scheduled = (reason == Plat::IWindowHost::RedrawReason::Scheduled);
            const bool mustDraw  = (reason == Plat::IWindowHost::RedrawReason::System);

            if (m_isChild) {
                if (mustDraw) m_forceDraw = true;
                m_redrawPending.store(false, std::memory_order_relaxed);
                RenderFrame();
                return;
            }

            if (m_native && !scheduled) {
                int w = 0, h = 0;
                m_native->GetClientSize(w, h);
                const auto now = std::chrono::steady_clock::now();
                const bool sameSize = (w == m_lastPaintW && h == m_lastPaintH);
                const bool tooSoon = (m_lastPaintAt.time_since_epoch().count() != 0)
                    && (std::chrono::duration<double, std::milli>(now - m_lastPaintAt).count() < 6.0);
                const bool inResizeStream =
                    (m_lastSizeChangeAt.time_since_epoch().count() != 0)
                    && (std::chrono::duration<double, std::milli>(now - m_lastSizeChangeAt).count() < 200.0);
                if (sameSize && (tooSoon || inResizeStream)
                    && !m_redrawPending.load(std::memory_order_acquire))
                    return;
            }
            if (mustDraw) m_forceDraw = true;
            m_redrawPending.store(false, std::memory_order_relaxed);
            RenderFrame();
        }

        void OnNativeClosed() override {
            m_reqChecking = false;   // 原生窗口已关闭：放弃延迟尺寸校验
            m_nativeHandle = nullptr;

            UnregisterHeir(this);
            const bool closedAnchor = m_countsAsAnchor;
            if (m_countsAsAnchor) {
                m_countsAsAnchor = false;
                --AnchorWindowCount();
            }
            if (m_countsAsLive) {
                m_countsAsLive = false;
                const int liveLeft = --LiveWindowCount();
                const bool lastLive = (liveLeft == 0);
                const bool lastAnchor = closedAnchor && (AnchorWindowCount() == 0);
                if ((lastLive || lastAnchor) && ExecLoopCount() > 0) {
                    if (!ExecHosts().empty() && ExecHosts().back())
                        ExecHosts().back()->m_quit = true;
                    if (m_native) m_native->RequestQuit(0);
                    if (Plat::TraceLifecycle() && !lastLive && lastAnchor)
                        ZEKIT_LOGD("window",
                            "all main windows closed (%d auxiliary windows still alive) "
                            "-> requesting message-loop exit", liveLeft);
                }
            }
            if (Plat::TraceLifecycle())
                ZEKIT_LOGD("window",
                    "OnNativeClosed: live windows=%d main(anchor)=%d exec loops=%d "
                    "native window=%s (exit is requested when live count reaches zero "
                    "or all main windows are closed while a loop is running)",
                    LiveWindowCount(), AnchorWindowCount(), ExecLoopCount(),
                    m_native ? "present" : "null");
            publishCrashSummary();

            if (m_onClosed && m_ownerWindow) {
                std::function<void(Window&)> cb = m_onClosed;
                cb(*m_ownerWindow);
            }
        }

        void QuerySizeLimits(int& minW, int& minH, int& maxW, int& maxH) const override {
            minW = m_minW; minH = m_minH; maxW = m_maxW; maxH = m_maxH;
        }

        void OnSystemSettingsChanged() override {
            if (m_ownerWindow) m_ownerWindow->refreshDarkModeFromSystem();
            frameAfterInput();
        }

        void OnHostGeometryChanged() override {
            if (!m_native || m_native->IsClosed()) return;

            int ox = 0, oy = 0, w = 0, h = 0;
            m_native->ClientOriginToScreen(ox, oy);
            m_native->GetClientSize(w, h);
            if (m_geomValid && ox == m_geomOx && oy == m_geomOy
                && w == m_geomW && h == m_geomH)
                return;
            m_geomValid = true;
            m_geomOx = ox; m_geomOy = oy; m_geomW = w; m_geomH = h;

            if (!m_ownerWindow) return;

            OverlayHost::NotifyGeometryChanged(*m_ownerWindow);

            m_ownerWindow->VisitTree([](Widget& w, int) {
                if (auto* cv = dynamic_cast<CanvasView*>(&w)) cv->SyncToHost();
            });
        }

        static KeyboardModifiers FromPlatMods(Plat::Modifiers m) {
            KeyboardModifiers out = KeyboardModifiers::NoModifier;
            if (Plat::Has(m, Plat::Modifiers::Shift))   out |= KeyboardModifiers::Shift;
            if (Plat::Has(m, Plat::Modifiers::Control)) out |= KeyboardModifiers::Control;
            if (Plat::Has(m, Plat::Modifiers::Alt))     out |= KeyboardModifiers::Alt;
            return out;
        }
        static MouseButton FromPlatButton(Plat::MouseButton b) {
            switch (b) {
            case Plat::MouseButton::Left:   return MouseButton::Left;
            case Plat::MouseButton::Right:  return MouseButton::Right;
            case Plat::MouseButton::Middle: return MouseButton::Middle;
            case Plat::MouseButton::X1:     return MouseButton::X1;
            case Plat::MouseButton::X2:     return MouseButton::X2;
            default:                        return MouseButton::None;
            }
        }
        static AppLifecycle FromPlatLifecycle(Plat::AppLifecycle l) {
            switch (l) {
            case Plat::AppLifecycle::Resumed:     return AppLifecycle::Resumed;
            case Plat::AppLifecycle::Paused:      return AppLifecycle::Paused;
            case Plat::AppLifecycle::LowMemory:   return AppLifecycle::LowMemory;
            case Plat::AppLifecycle::Terminating: return AppLifecycle::Terminating;
            default:                              return AppLifecycle::None;
            }
        }

        bool m_inFrame = false;

        static constexpr int kGlyphUploadsPerFrame = 256;

        bool m_glyphWakeInstalled = false;

        bool m_firstFramePatched = false;

        std::shared_ptr<int> m_aliveToken = std::make_shared<int>(0);

        struct FrameGuard {
            bool& flag;
            explicit FrameGuard(bool& f) : flag(f) { flag = true; }
            ~FrameGuard() { flag = false; }
            FrameGuard(const FrameGuard&) = delete;
            FrameGuard& operator=(const FrameGuard&) = delete;
        };

        void shutdownRenderer() {
            if (m_renderBackend) {
                m_renderBackend->DetachTextureSinks(&m_fontRenderer, &m_imageStore);
                m_renderBackend->Shutdown();
                m_renderBackend.reset();
            }
            m_fontRenderer.Shutdown();
            m_lastDrawOk = false;
        }

        // Feeds the crash reporter's fixed preallocated summary. Called on
        // window lifecycle and renderer changes; the crash handler only reads
        // this lock-free snapshot, never touches Window state.
        void publishCrashSummary() const {
            int W = 0, H = 0;
            if (m_native) m_native->GetClientSize(W, H);
            const char* active = m_renderBackend
                ? Rhi::ApiName(m_renderBackend->api())
                : Rhi::ApiName(m_api);
            const bool ready = m_renderBackend && m_renderBackend->IsReady();
            char buf[320];
            std::snprintf(buf, sizeof buf,
                "windows=%d anchors=%d backend=%s configured=%s window=%dx%d ready=%d gadget=%d",
                LiveWindowCount(), AnchorWindowCount(), active,
                Rhi::ApiName(m_api), W, H, ready ? 1 : 0, m_gadget ? 1 : 0);
            Kit::CrashDetail::SetRuntimeSummary(buf);
        }

        void syncBackdropColor() {
            if (!m_native) return;
            const Color4f& bg = m_theme.bg;
            const auto ch = [](float v) {
                if (v < 0.0f) v = 0.0f;
                if (v > 1.0f) v = 1.0f;
                return static_cast<unsigned int>(v * 255.0f + 0.5f);
            };
            m_native->SetBackdropColor((ch(bg.r) << 16) | (ch(bg.g) << 8) | ch(bg.b));
        }

        void applyTheme(const Theme& t) {
            m_theme = t;

            // System default font: when the active theme does not name a font
            // file, fall back to the OS/desktop default. A downstream theme can
            // override it by setting Theme::fontFile; ZEKIT_SYSTEM_FONT=0
            // disables the fallback. Built-in light/dark end up here too, so
            // even a custom palette renders with the native UI font.
            if (m_theme.fontFile.empty()) {
                if (auto font = Themes::SystemFont()) {
                    m_theme.fontFamily = font->family;
                    m_theme.fontFile = font->file;
                }
            }

            // Point the shared face builder at the resolved file before widgets
            // are re-injected; a live change rebuilds faces and bumps glyph epochs.
            ftw::SetPreferredFontFile(m_theme.fontFile);
            m_fontRenderer.RefreshDefaultFont();

            if (t.reduceMotion) Kit::SetReduceMotion(true);

            // Fold the global per-type overrides into the copy that widgets
            // are injected with. Recomputed on every theme application, so
            // overrides survive SetTheme / dark-mode flips / child windows
            // without any extra bookkeeping.
            m_themeGlobal = m_theme;
            Detail::ApplyGlobalStyles(m_themeGlobal);

            // One copy per style tag. Tags come from the tables, so a tag that
            // exists only for geometry still gets a (plain) theme copy --
            // cheaper than special-casing "tag without theme patches".
            m_themeByTag.clear();
            for (std::type_index tag : Detail::GlobalStyleTable::Instance().Tags()) {
                Theme named = m_theme;
                Detail::ApplyGlobalStyles(named, tag);
                m_themeByTag.emplace(tag, std::move(named));
            }

            syncBackdropColor();

            ++m_themeEpoch;
            // L1：主题切换会重新注入字体/样式，文本测量结果可能改变 → hint 缓存失效
            BumpLayoutEpoch();
            BumpMeasureEpoch();

            if (Plat::TraceTheme())
                ZEKIT_LOGD("theme",
                    "applyTheme: canvas background %s (used for every frame clear)",
                    ThemeHex(m_theme.bg).c_str());
        }

        // Base theme precedence:
        //   1. App override (SetTheme/SetThemeByName): user palette wins; system
        //      changes only recolor its polarity, never replace its colors.
        //   2. System theme (Themes::System): default look on supported desktops.
        //   3. Zekit built-ins (Light/Dark): fallback when no system theme exists.
        Theme themeForPolarity(bool dark) const {
            if (m_userTheme) return Themes::ForDarkMode(m_baseTheme, dark);
            if (auto system = Themes::System(dark)) return std::move(*system);
            return Themes::ForDarkMode(dark);
        }

        // Which of the three copies a given widget should see:
        //   opted out            -> plain theme (no global overrides at all)
        //   no tag / no entry    -> unnamed default + overrides
        //   tag with an entry    -> that tag's copy
        const Theme& themeFor(const Widget& w) const {
            if (!w.usesGlobalStyle()) return m_theme;
            if (!w.hasStyleTag()) return m_themeGlobal;
            auto it = m_themeByTag.find(w.styleTag());
            return it != m_themeByTag.end() ? it->second : m_themeGlobal;
        }

        void applyDarkMode(bool dark, bool force = false) {
            const bool changed = (dark != m_dark);
            m_dark = dark;
            if (m_ownerWindow) m_ownerWindow->applyTitleBarDarkMode();
            if (!changed && !force) return;

            applyTheme(themeForPolarity(dark));
            if (m_ownerWindow) {
                for (Widget* w : m_widgets)
                    if (w) m_ownerWindow->applyThemeToAll(*w);
            }
            if (m_ownerWindow) m_ownerWindow->RequestRedraw();
            propagateThemeToDependents();
        }

        void propagateThemeToDependents() {
            if (m_dependents.empty()) return;

            std::vector<Impl*> kids = m_dependents;
            for (Impl* kid : kids)
                if (kid) kid->inheritThemeFrom(*this);
        }

        void inheritThemeFrom(const Impl& parent) {
            m_dark = parent.m_dark;
            applyTheme(m_userTheme ? themeForPolarity(m_dark) : parent.m_theme);
            if (m_ownerWindow) {
                for (Widget* w : m_widgets)
                    if (w) m_ownerWindow->applyThemeToAll(*w);
                m_ownerWindow->RequestRedraw();
            }
            propagateThemeToDependents();
            frameAfterInput();
        }

        // 延迟尺寸校验：只有连续走过 kReqCheckFrames 帧、且距最后一次 SetSize 至少
        // kReqCheckDelayMs 毫秒之后，才读取真实客户区与最新请求值比较（两者取较晚者）。
        // 期间若再次 SetSize 则由调用方覆盖请求值、归零帧计数，旧请求不会事后告警。
        void TickSizeRequestCheck() {
            if (!m_reqChecking) return;
            if (m_destroying || !m_native || m_native->IsClosed()
                || (m_ownerWindow && m_ownerWindow->IsClosed())) {
                m_reqChecking = false;
                return;
            }
            ++m_reqFrames;
            if (m_reqFrames >= kReqCheckFrames) {
                const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - m_reqAt).count();
                if (elapsedMs >= kReqCheckDelayMs) {
                    const unsigned gen = m_reqGen;
                    int actualW = 0, actualH = 0;
                    m_native->GetClientSize(actualW, actualH);
                    if (gen == m_reqGen && actualW > 0 && actualH > 0
                        && (actualW != m_reqW || actualH != m_reqH)) {
                        static std::atomic<bool> warned{ false };
                        if (!warned.exchange(true, std::memory_order_relaxed)) {
                            ZEKIT_LOGW("window",
                                "requested client size %dx%d was clamped by the platform "
                                "to %dx%d (excess dropped without returning an error)",
                                m_reqW, m_reqH, actualW, actualH);
                        }
                    }
                    if (gen == m_reqGen) m_reqChecking = false;
                    return;
                }
            }
            // 尚未到期：预约下一次唤醒，保证 EventDriven 模式下也持续推进帧计数与时间条件。
            m_native->RequestWakeup(16);
        }

        static constexpr int kReqCheckFrames = 5;
        static constexpr int kReqCheckDelayMs = 100;

        void RenderFrame() {
            if (m_inFrame) return;
            if (!m_native || m_native->IsClosed()) return;
            if (!m_renderEnabled) return;
            const bool inspectorOn = Inspector::IsEnabled();
            // A Wayland surface must not receive a buffer before its first
            // xdg_surface.configure; committing one early is a protocol error.
            // Skip the frame until it is ready -- the platform layer emits
            // EventKind::Redraw when the configure lands, so the frame is
            // painted right after instead of being lost.
            if (!m_native->SurfaceReady()) return;
            if (!ensureBackend()) return;

            // 帧循环必经点：本帧事件已在 PollEvent 阶段处理完，这里推进延迟尺寸校验。
            TickSizeRequestCheck();

            const bool traceFrame = Plat::TraceFrame();
            const auto tFrame0 = std::chrono::steady_clock::now();
            auto msSince = [](std::chrono::steady_clock::time_point t0) {
                return std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
                };
            double msAuto = 0.0, msFill = 0.0, msPaint = 0.0, msDraw = 0.0;
            double inputAgeAtStart = -1.0;
            std::size_t paintedNodes = 0;

            int W = 0, H = 0;
            // 早退判定优先用平台缓存的客户区尺寸（X11 上避免 XGetWindowAttributes 的系统往返）；
            // 若平台不支持缓存，或进入完整绘制路径，则刷新为平台真实尺寸。
            const bool sizeFromCache = m_native->CachedClientSize(W, H) && W > 0 && H > 0;
            if (!sizeFromCache) {
                m_native->GetClientSize(W, H);
                if (W <= 0 || H <= 0) return;
            }

            const FrameGuard frameGuard(m_inFrame);
            // 帧首消费强制重绘标记：本帧保证走真实绘制路径。
            const bool forceDrawThisFrame = m_forceDraw;
            m_forceDraw = false;
            // 进入本帧之前是否已有挂起的请求（应用/控件在上一帧结束后登记的）。
            // 这些请求正是本帧需要响应的内容：早退分支不遍历控件树，不能把它们清掉后
            // 当作“无事发生”而跳过。本帧内新产生的请求仍由下方清零后的检查捕获。
            const bool hadPendingRequest =
                m_frameRequests.load(std::memory_order_relaxed) != 0
                || m_redrawPending.load(std::memory_order_acquire);
            m_frameRequests.store(0, std::memory_order_relaxed);
            // 本帧即是在处理此前挂起的重绘请求（RenderNow 直接调用时泵循环不会替我们清理），
            // 帧内新产生的请求会重新置位，届时跳过判定会拒绝跳过。
            m_redrawPending.store(false, std::memory_order_relaxed);
            m_frameRequestLogs = 0;

            // Advance the animation runtime on the UI thread with real elapsed time.
            // AdvanceAll is a cheap empty check when no animation is active.
            const bool animHadActive = AnimRuntime::HasActive();
            {
                const double nowSec = std::chrono::duration<double>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                AnimRuntime::AdvanceAll(nowSec);
            }
            const bool animActiveThisFrame = animHadActive || AnimRuntime::HasActive();
            if (animHadActive) {
                // Animation-driven property updates mark the widget dirty; this frame
                // paints them, so clear the queued redraw bits to avoid a trailing
                // no-op frame after the animation finishes.
                m_frameRequests.store(0, std::memory_order_relaxed);
                m_redrawPending.store(false, std::memory_order_relaxed);
            }

            // Drag auto-scroll advances once per frame while a widget drag is active.
            if (m_ownerWindow && m_drag.active)
                m_ownerWindow->tickWidgetDragAutoScroll();

            // Hint caches are invalidated per node (layout-input propagation, style
            // setters, theme/DPI changes) instead of globally every frame: a frame that
            // lays out a huge list after one row changed only re-measures that row.

            // L3：帧前统一处理——把上行传播去抖后延迟的布局回调一次性触发。
            // 回调里改树会重新登记，循环直到收敛（此时无树遍历在途，回调内改树安全）。
            if (m_ownerWindow) m_ownerWindow->flushPendingLayoutCallbacks();

            if (m_lastInputAt.time_since_epoch().count() != 0)
                inputAgeAtStart = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - m_lastInputAt).count();

            // 懒全量失效：不再遍历整树 markAllPaintDirty()。全量代次与上次成功帧快照不一致
            // 即表示本帧需要全量刷新（m_frameAllDirty 仅用于跳过判定）；
            // 旧 fragment 的失效由 env.paintAllEpoch 对比在 Reusable() 中按控件惰性判定。
            m_frameAllDirty = (PaintAllEpochNow() != m_lastPaintAllEpoch);

            if (!m_glyphWakeInstalled) {
                m_fontRenderer.SetWakeCallback([this]() {
                    if (m_native && !m_native->IsClosed()) {
                        m_redrawPending.store(true, std::memory_order_release);
                        m_native->RequestRedraw();
                    }
                    });
                m_glyphWakeInstalled = true;
            }
            m_fontRenderer.PumpReadyGlyphs(kGlyphUploadsPerFrame);

            // First frame (or a frame after pre-Show rendering) can lay out text before the
            // font faces exist; MeasureText() returns 0 then, so Label reports no natural size.
            // When the face set first appears or is rebuilt (theme font change, font reload),
            // mark every container dirty once so text dependent geometry is recomputed instead
            // of staying stale forever.
            const uint64_t facesEpoch = m_fontRenderer.FacesEpoch();
            const bool fontReadyNow = m_fontRenderer.HasFaces();
            const bool fontChanged = fontReadyNow && facesEpoch != m_lastFontFacesEpoch;
            if (fontReadyNow) m_lastFontFacesEpoch = facesEpoch;
            if (fontChanged) {
                BumpLayoutEpoch();
                BumpMeasureEpoch();
                auto markLayoutDirty = [](auto&& self, Widget* w) -> void {
                    if (!w) return;
                    if (auto* lb = dynamic_cast<LayoutBase*>(w))
                        lb->Invalidate();
                    else
                        w->invalidateHintCache();
                    for (Widget* c : w->children())
                        self(self, c);
                };
                for (Widget* w : m_widgets)
                    markLayoutDirty(markLayoutDirty, w);
            }

            // —— P2/D1-b：静止帧早退判定（paintTree 之前）——
            // 全部条件满足时完全不遍历控件树（不做 AutoSize / EnsureLayout / AppendFragment），
            // 也不调用 DrawFrame，直接沿用上一帧画面返回。任何一条不确定都走完整路径（正确性优先）。
            const Impl* ownerImpl = m_ownerWindow ? m_ownerWindow->m_impl.get() : nullptr;
            // A pending timed wakeup (e.g. caret blink) only forces a frame once its
            // deadline is actually due; a far-future wake must not defeat static-frame skip.
            const bool wakeDueNow = m_wakePending &&
                std::chrono::steady_clock::now() >= m_wakeAt;
            const bool canEarlySkip =
                !FrameSkipOff()                                   // 1. ZEKIT_NO_FRAME_SKIP=1 兜底
                && !forceDrawThisFrame                            // 2. 帧首 Expose/强制重绘
                && !m_forceDraw                                   // 2. 帧内新到达的强制重绘
                && !m_frameAllDirty                               // 3. 非全量脏帧
                && m_frameRequests.load(std::memory_order_relaxed) == 0  // 4. 没有任何本帧请求
                && !m_redrawPending.load(std::memory_order_acquire)      // 5. 没有待处理重绘请求
                && !hadPendingRequest                             // 4/5. 帧前也无挂起请求（本帧需响应它）
                && m_lastDrawOk                                   // 6. 上一帧 DrawFrame 成功
                && W == m_lastPaintW && H == m_lastPaintH         // 6. 尺寸与上次实际绘制一致
                && !m_lastFrameAnimated                           // 7. 上一帧无控件在动画中
                && (!ownerImpl || !ownerImpl->hasPendingLayoutCallbacks()) // 8. 无待触发布局回调
                && !wakeDueNow                                     // 9. 无到点的定时唤醒
                // 额外保守项（任何缓存依赖变化都不早退）：
                && m_fontRenderer.ContentEpoch() == m_lastPaintGlyphContentEpoch
                && m_fontRenderer.DropEpoch() == m_lastPaintGlyphDropEpoch
                && m_themeEpoch == m_lastPaintThemeEpoch
                && PaintDirtyEpochNow() == m_lastPaintDirtyEpoch  // 无控件缓存被标脏（悬停/按压等 MarkDirty）
                && PaintAllEpochNow() == m_lastPaintAllEpoch      // 无全量重绘请求（主题/RequestRedraw 等）
                && m_native->RenderScale() == m_lastPaintRenderScale
                && !m_canvasRoot
                && !animActiveThisFrame
                && !m_drag.active
                && !m_hoverStale
                && !inspectorOn
                && !fontChanged;

            if (canEarlySkip) {
                // 与后置跳过分支保持一致：维护状态与收尾，不遍历树、不调用 DrawFrame。
                // 注意：不动 m_lastFrameAnimated（它描述的是上一完整帧的动画状态）。
                verifyFragments();
                const auto nowT = std::chrono::steady_clock::now();
                m_lastPaintW = W;
                m_lastPaintH = H;
                m_lastPaintAt = nowT;
                double frameGapMs = -1.0;
                if (m_lastFrameAt.time_since_epoch().count() != 0)
                    frameGapMs = std::chrono::duration<double, std::milli>(nowT - m_lastFrameAt).count();
                m_lastFrameAt = nowT;
                if (traceFrame) {
                    ZEKIT_LOGD("frame",
                        "[Zekit/frame] SKIP(early) total=%.3fms size=%dx%d "
                        "auto=%.3f fill=%.3f paint=%.3f draw=%.3f gap=%.3f inputAge=%.3f "
                        "swapInterval=%d requests=%lld nodes=0 culled=0 reused=0 recorded=0 "
                        "verts=0 batches=0 %dx%d skip=1",
                        msSince(tFrame0), W, H, 0.0, 0.0, 0.0, 0.0, frameGapMs,
                        inputAgeAtStart, m_lastSwapSent,
                        static_cast<long long>(m_frameRequests.load()), W, H);
                }
                return;
            }

            // 进入完整绘制路径：缓存尺寸仅用于早退判定，这里刷新为平台真实尺寸。
            if (sizeFromCache) {
                m_native->GetClientSize(W, H);
                if (W <= 0 || H <= 0) return;
            }

            m_geometrySync = true;
            m_framePhase = 1;
            if (inspectorOn && m_ownerWindow)
                InspectorDetail::BeginFrame(*m_ownerWindow, W, H);

            if (W != m_lastPaintW || H != m_lastPaintH)
                m_hoverStale = true;
            {
                auto autoSizeTree = [](auto&& self, Widget* w, bool arrangedByParent) -> void {
                    if (!w || !w->isVisible()) return;

                    if (!arrangedByParent && !w->fillWindow()) {
                        const bool implicitFill =
                            w->isTopLevel() && dynamic_cast<LayoutBase*>(w) &&
                            w->prefWidth() <= 0.0f && w->prefHeight() <= 0.0f;
                        if (!implicitFill) w->AutoSize();
                    }

                    const bool arranges = w->arrangesChildren();
                    // A linear layout whose children are leaves cannot contain any widget that
                    // still needs AutoSize: skip the recursive walk over huge leaf lists.
                    if (arranges && w->childrenLeafOnly()) return;
                    for (Widget* c : w->children())
                        self(self, c, arranges);
                };
                for (Widget* w : m_widgets)
                    autoSizeTree(autoSizeTree, w, false);
            }
            if (traceFrame) msAuto = msSince(tFrame0);

            for (Widget* w : m_widgets) {
                if (!w || !w->fillWindow()) continue;
                const float cw = static_cast<float>(W), ch = static_cast<float>(H);
                if (w->x() != 0.0f || w->y() != 0.0f ||
                    w->width() != cw || w->height() != ch)
                    w->SetGeometry(0.0f, 0.0f, cw, ch);
            }

            for (Widget* w : m_widgets) {
                if (!w || !w->isVisible() || w->fillWindow()) continue;
                if (!dynamic_cast<LayoutBase*>(w)) continue;
                if (w->prefWidth() > 0.0f || w->prefHeight() > 0.0f) continue;

                const float cw = static_cast<float>(W), ch = static_cast<float>(H);
                if (w->x() != 0.0f || w->y() != 0.0f ||
                    w->width() != cw || w->height() != ch) {
                    w->SetPosition(0.0f, 0.0f);
                    LayoutAccess::SetActual(*w, cw, ch);
                }
            }

            if (m_hoverStale) {
                m_hoverStale = false;

                auto ensureTree = [](auto&& self, Widget* w) -> void {
                    if (!w || !w->isVisible()) return;
                    if (w->arrangesChildren())
                        if (auto* lb = dynamic_cast<LayoutBase*>(w)) lb->EnsureLayout();
                    if (w->childrenLeafOnly()) return;
                    for (Widget* c : w->children()) self(self, c);
                };
                for (Widget* w : m_widgets) ensureTree(ensureTree, w);

                if (m_ownerWindow) WindowAccess::ResyncHover(*m_ownerWindow);
            }

            m_geometrySync = false;
            m_framePhase = 2;

            // 进入绘制阶段前快照脏标记版本：本帧布局期间产生的标脏已被本帧 paintTree 消费；
            // 若 paintTree 期间又有控件被标脏（快照之后版本变化），下一帧会保守拒绝早退。
            m_lastPaintDirtyEpoch = PaintDirtyEpochNow();

            // The render surface must follow the WINDOW size, not just the
            // viewport. On X11/GLX the drawable is the window, so nothing is
            // needed; on Wayland the EGL surface wraps a wl_egl_window that only
            // resizes through wl_egl_window_resize, and the software path needs
            // fresh wl_shm buffers. Both go through IBackend::Resize(), which was
            // never called -- so the compositor kept showing the surface at its
            // creation size while the layout was computed for the new one.
            if (m_renderBackend && (W != m_lastPaintW || H != m_lastPaintH))
                m_renderBackend->Resize(W, H);

            if (traceFrame) msFill = msSince(tFrame0) - msAuto;
            FrameCollector& fc = m_collector;
            fc.Clear();

            const float fontScale = m_native->RenderScale();
            if (fontScale != m_lastFontScale) {
                // L1：DPI/缩放变化——所有文本测量结果改变，hint 缓存失效
                m_lastFontScale = fontScale;
                BumpLayoutEpoch();
                BumpMeasureEpoch();
            }
            m_fontRenderer.SetScale(fontScale);

            fc.SetFontRenderer(&m_fontRenderer);
            fc.SetImageStore(&m_imageStore);
            fc.SetTheme(&m_theme);

            m_recorder.SetFontRenderer(&m_fontRenderer);
            m_recorder.SetImageStore(&m_imageStore);
            m_recorder.SetTheme(&m_theme);

            struct OverlayRoot {
                Widget* w;
                bool ancestorFade;
                float offX;
                float offY;
            };
            std::vector<OverlayRoot> overlayRoots;

            PaintEnv env;
            env.theme = &m_theme;
            env.themeEpoch = m_themeEpoch;
            env.glyphDropEpoch = m_fontRenderer.DropEpoch();
            env.glyphContentEpoch = m_fontRenderer.ContentEpoch();
            env.paintAllEpoch = PaintAllEpochNow();

            auto culledNodes = std::size_t{ 0 };
            auto reusedNodes = std::size_t{ 0 };
            auto recordedNodes = std::size_t{ 0 };
            auto animatingNodes = std::size_t{ 0 };
            // 本帧是否有控件被直接绘制或重录。全量失效帧中 Reusable() 因代次不匹配而拒绝复用，
            // 所有非裁剪控件都会走 RECORD/DIRECT 分支置位 touched，无需依赖 m_frameAllDirty。
            bool touched = false;
            auto syncNativeDeep = [](auto&& self, Widget* w) -> void {
                if (!w) return;
                if (w->hasNativeSurface()) w->syncNativeSurface();
                for (Widget* c : w->children()) self(self, c);
            };

            auto appendFragmentWithFade = [](FrameCollector& target,
                const FrameCollector::Fragment& frag, float mul) {
                if (mul < 1.0f) {
                    target.PushOpacity(mul);
                    target.AppendFragment(frag);
                    target.PopOpacity();
                } else {
                    target.AppendFragment(frag);
                }
            };

            const Widget* inspectorSelected =
                (inspectorOn && m_ownerWindow)
                    ? InspectorDetail::SelectedForWindow(*m_ownerWindow)
                    : nullptr;

            auto paintTree = [&](auto&& self, Widget* w, bool overlayPass, bool ancestorFade,
                                 float offX, float offY) -> void {
                if (!w) return;

                if (w->hasNativeSurface()) {
                    m_sawNativeSurface = true;
                    w->syncNativeSurface();
                }

                if (!w->isVisible()) {
                    if (m_sawNativeSurface)
                        for (Widget* c : w->children()) syncNativeDeep(syncNativeDeep, c);
                    return;
                }
                ++paintedNodes;

                const bool timeSelected = inspectorOn && inspectorSelected == w;
                std::chrono::steady_clock::time_point nodeT0{};
                if (timeSelected) nodeT0 = std::chrono::steady_clock::now();

                const bool animating = w->wantsAnimationFrame() || w->isAnimating();
                if (animating) ++animatingNodes;

                // 统一 disabled 淡出：仅 opt-in 控件触发，容器禁用时向子树传播且不变更子控件状态。
                const bool fadeActive = ancestorFade || (!w->isEnabled() && w->fadesWhenDisabled());
                const float fadeMul = fadeActive ? m_theme.disabledContentOpacity : 1.0f;

                if (w->arrangesChildren()) {
                    if (auto* lb = dynamic_cast<LayoutBase*>(w))
                        lb->EnsureLayout();
                }

                const bool onTop = w->paintsOnTop();
                if (!overlayPass && onTop) {
                    overlayRoots.push_back({ w, fadeActive, offX, offY });
                    return;
                }

                // Raw layout coordinates vs client coordinates: scroll containers shift their
                // descendants by a translation recorded in offX/offY (see childContentOffset).
                const float rawX = w->x(), rawY = w->y();
                const float wx = rawX - offX, wy = rawY - offY;
                const float ww = w->width(), wh = w->height();
                float clx = 0.0f, cly = 0.0f, clw = 0.0f, clh = 0.0f;
                const bool hasClip = fc.CurrentClip(clx, cly, clw, clh);

                // Widget-level opacity / transform animations (identity = zero overhead).
                const float animOpacity = w->animationOpacity();
                const bool pushWidgetOpacity = animOpacity < 1.0f;
                const float animScale = w->scale();
                const float animRot = w->rotation();
                const bool pushWidgetTransform = (animScale != 1.0f || animRot != 0.0f);
                if (pushWidgetOpacity) fc.PushOpacity(animOpacity);
                if (pushWidgetTransform)
                    fc.PushTransform(rawX + ww * 0.5f, rawY + wh * 0.5f,
                                     animScale, animScale, animRot * 3.14159265358979f / 180.0f);

                bool outsideView = false;
                if (ww > 0.0f && wh > 0.0f) {
                    float vx0 = 0.0f, vy0 = 0.0f;
                    float vx1 = static_cast<float>(W), vy1 = static_cast<float>(H);
                    if (hasClip) {
                        if (clx > vx0) vx0 = clx;
                        if (cly > vy0) vy0 = cly;
                        if (clx + clw < vx1) vx1 = clx + clw;
                        if (cly + clh < vy1) vy1 = cly + clh;
                        if (vx1 <= vx0 || vy1 <= vy0) outsideView = true;
                    }
                    if (!outsideView) {
                        outsideView = (wx >= vx1) || (wy >= vy1) ||
                                      (wx + ww <= vx0) || (wy + wh <= vy0);
                    }
                }

                if (outsideView) {
                    ++culledNodes;
                    if (TracePaint() && paintedNodes < 400)
                        ZEKIT_LOGD("paint", "[paint] CULL   %s %g,%g %gx%g",
                            typeid(*w).name(), static_cast<double>(wx),
                            static_cast<double>(wy), static_cast<double>(ww),
                            static_cast<double>(wh));
                }
                else {
                    const bool cacheable = !animating && !onTop && !pushWidgetTransform
                        && PaintCacheOff() == false;
                    PaintFragment* pf = cacheable ? PaintCacheAccess::Get(*w) : nullptr;

                    if (pf && !PaintCacheAccess::IsDirty(*w)
                        && pf->Reusable(env, animating, wx, wy, ww, wh,
                                        hasClip, clx, cly, clw, clh)) {
                        appendFragmentWithFade(fc, pf->frag, fadeMul);
                        ++reusedNodes;
                        if (TracePaint() && paintedNodes < 400)
                            ZEKIT_LOGD("paint",
                                "[paint] REUSE  %s %g,%g %gx%g verts=%zu",
                                typeid(*w).name(), static_cast<double>(wx),
                                static_cast<double>(wy), static_cast<double>(ww),
                                static_cast<double>(wh), pf->frag.verts.size());
                    }
                    else if (!cacheable) {
                        touched = true;   // DIRECT：控件被直接绘制
                        if (inspectorOn && m_ownerWindow)
                            InspectorDetail::RecordDamage(*m_ownerWindow, *w);
                        if (pf) pf->Invalidate();
                        if (fadeMul < 1.0f) {
                            fc.PushOpacity(fadeMul);
                            w->Paint(fc);
                            fc.PopOpacity();
                        } else {
                            w->Paint(fc);
                        }
                        if (TracePaint() && paintedNodes < 400)
                            ZEKIT_LOGD("paint",
                                "[paint] DIRECT %s %g,%g %gx%g%s%s%s",
                                typeid(*w).name(), static_cast<double>(wx),
                                static_cast<double>(wy), static_cast<double>(ww),
                                static_cast<double>(wh),
                                animating ? " anim" : "",
                                m_frameAllDirty ? " allDirty" : "",
                                cacheable ? "" : " noCache");
                    }
                    else {
                        touched = true;   // RECORD：控件被重新录制
                        if (inspectorOn && m_ownerWindow)
                            InspectorDetail::RecordDamage(*m_ownerWindow, *w);
                        PaintFragment& out = PaintCacheAccess::Ensure(*w);
                        m_recorder.BeginCapture(out.frag);
                        if (hasClip && clw > 0.0f && clh > 0.0f)
                            m_recorder.PushClip(clx + offX, cly + offY, clw, clh);

                        const uint64_t miss0 = m_fontRenderer.MissCount();
                        PaintCacheAccess::SetTimed(*w, false);
                        m_paintingWidget = w;
                        w->Paint(m_recorder);
                        m_paintingWidget = nullptr;

                        const bool clipClean = (m_recorder.ClipDepth() == (hasClip ? 1 : 0));

                        m_recorder.EndCapture(out.frag);
                        out.x = wx; out.y = wy; out.w = ww; out.h = wh;

                        out.hasClip = hasClip;
                        out.clipX = clx; out.clipY = cly;
                        out.clipW = clw; out.clipH = clh;
                        out.env = env;
                        out.hadMissingGlyph = (m_fontRenderer.MissCount() != miss0);
                        out.timed = PaintCacheAccess::Timed(*w);
                        out.valid = clipClean;
                        PaintCacheAccess::ClearDirty(*w);
                        ++recordedNodes;
                        appendFragmentWithFade(fc, out.frag, fadeMul);
                        if (TracePaint() && paintedNodes < 400)
                            ZEKIT_LOGD("paint",
                                "[paint] RECORD %s %g,%g %gx%g verts=%zu valid=%d",
                                typeid(*w).name(), static_cast<double>(wx),
                                static_cast<double>(wy), static_cast<double>(ww),
                                static_cast<double>(wh), out.frag.verts.size(),
                                out.valid ? 1 : 0);
                    }
                }

                if (timeSelected && !outsideView && m_ownerWindow) {
                    const double nodeMs = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - nodeT0).count();
                    InspectorDetail::SetSelectedPaintMs(*m_ownerWindow, nodeMs);
                }

                float cx = 0, cy = 0, cw = 0, ch = 0;
                const bool clip = w->clipChildrenRect(cx, cy, cw, ch);
                if (clip) fc.PushClip(cx, cy, cw, ch);

                // Children may be translated by this widget's scroll offset.
                float sdx = 0.0f, sdy = 0.0f;
                const bool scrolls = w->childContentOffset(sdx, sdy);
                const float childOffX = offX + sdx;
                const float childOffY = offY + sdy;
                const bool pushChildTranslate = scrolls && (sdx != 0.0f || sdy != 0.0f);
                if (pushChildTranslate) fc.PushTranslate(-sdx, -sdy);

                const std::vector<Widget*>& kids = w->children();
                std::size_t i0 = 0, i1 = kids.size();
                if (auto* lb = dynamic_cast<LayoutBase*>(w)) {
                    if (lb->linearSpanAxis() != 0) {
                        // Restrict the child walk to the visible main-axis range of linear
                        // layouts: a million-row list only visits the rows on screen.
                        float vcx = 0.0f, vcy = 0.0f, vcw = 0.0f, vch = 0.0f;
                        bool hasVis = fc.CurrentClip(vcx, vcy, vcw, vch);
                        float x0 = hasVis ? vcx : 0.0f;
                        float y0 = hasVis ? vcy : 0.0f;
                        float x1 = hasVis ? vcx + vcw : static_cast<float>(W);
                        float y1 = hasVis ? vcy + vch : static_cast<float>(H);
                        if (x1 > static_cast<float>(W)) x1 = static_cast<float>(W);
                        if (y1 > static_cast<float>(H)) y1 = static_cast<float>(H);
                        if (x1 < 0.0f) x1 = 0.0f;
                        if (y1 < 0.0f) y1 = 0.0f;
                        if (x0 < 0.0f) x0 = 0.0f;
                        if (y0 < 0.0f) y0 = 0.0f;
                        if (lb->linearSpanAxis() == 1) {
                            lb->visibleLinearRange(y0 + childOffY, y1 + childOffY, i0, i1);
                        } else {
                            lb->visibleLinearRange(x0 + childOffX, x1 + childOffX, i0, i1);
                        }
                        if (i1 > kids.size()) i1 = kids.size();
                        if (i0 > i1) i0 = i1;
                    }
                }
                for (std::size_t i = i0; i < i1; ++i) {
                    self(self, kids[i], overlayPass, fadeActive, childOffX, childOffY);
                }

                if (pushChildTranslate) fc.PopTransform();
                if (clip) fc.PopClip();
                if (pushWidgetTransform) fc.PopTransform();
                if (pushWidgetOpacity) fc.PopOpacity();
            };

            if (m_canvasRoot) {
                Widget* srcRoot = m_canvasRoot;
                FrameCollector& sfc = m_canvasCollector;
                sfc.Clear();
                sfc.SetFontRenderer(&m_fontRenderer);
                sfc.SetImageStore(&m_imageStore);
                sfc.SetTheme(&m_theme);
                sfc.PushClip(m_canvasOriginX, m_canvasOriginY,
                             static_cast<float>(W), static_cast<float>(H));

                std::vector<OverlayRoot> canvasOverlays;
                auto paintCanvasTree = [&](auto&& self, Widget* w, bool overlayPass,
                                           bool ancestorFade, float offX, float offY) -> void {
                    if (!w) return;
                    if (!w->isVisible()) return;
                    ++paintedNodes;

                    const bool animating = w->wantsAnimationFrame() || w->isAnimating();
                    if (animating) ++animatingNodes;

                    const bool fadeActive = ancestorFade ||
                        (!w->isEnabled() && w->fadesWhenDisabled());
                    const float fadeMul = fadeActive ? m_theme.disabledContentOpacity : 1.0f;

                    if (w->arrangesChildren()) {
                        if (auto* lb = dynamic_cast<LayoutBase*>(w))
                            lb->EnsureLayout();
                    }

                    const bool onTop = w->paintsOnTop();
                    if (!overlayPass && onTop) {
                        canvasOverlays.push_back({ w, fadeActive, offX, offY });
                        return;
                    }

                    const float rawX = w->x(), rawY = w->y();
                    const float cww = w->width(), cwh = w->height();
                    const float cAnimOpacity = w->animationOpacity();
                    const bool pushWidgetOpacity = cAnimOpacity < 1.0f;
                    const float cAnimScale = w->scale();
                    const float cAnimRot = w->rotation();
                    const bool pushWidgetTransform = (cAnimScale != 1.0f || cAnimRot != 0.0f);

                    if (fadeMul < 1.0f) sfc.PushOpacity(fadeMul);
                    if (pushWidgetOpacity) sfc.PushOpacity(cAnimOpacity);
                    if (pushWidgetTransform)
                        sfc.PushTransform(rawX + cww * 0.5f, rawY + cwh * 0.5f,
                                          cAnimScale, cAnimScale,
                                          cAnimRot * 3.14159265358979f / 180.0f);
                    if (w == srcRoot) {
                        if (auto* cv = dynamic_cast<CanvasView*>(w))
                            cv->PaintSurface(sfc);
                        else
                            w->Paint(sfc);
                    } else {
                        w->Paint(sfc);
                    }

                    float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
                    const bool clip = w->clipChildrenRect(cx, cy, cw, ch);
                    if (clip) sfc.PushClip(cx, cy, cw, ch);

                    float sdx = 0.0f, sdy = 0.0f;
                    const bool scrolls = w->childContentOffset(sdx, sdy);
                    const float childOffX = offX + sdx;
                    const float childOffY = offY + sdy;
                    const bool pushChildTranslate = scrolls && (sdx != 0.0f || sdy != 0.0f);
                    if (pushChildTranslate) sfc.PushTranslate(-sdx, -sdy);

                    const std::vector<Widget*>& kids = w->children();
                    std::size_t i0 = 0, i1 = kids.size();
                    if (auto* lb = dynamic_cast<LayoutBase*>(w)) {
                        if (lb->linearSpanAxis() != 0) {
                            float vcx = 0.0f, vcy = 0.0f, vcw = 0.0f, vch = 0.0f;
                            bool hasVis = sfc.CurrentClip(vcx, vcy, vcw, vch);
                            float x0 = hasVis ? vcx : 0.0f;
                            float y0 = hasVis ? vcy : 0.0f;
                            float x1 = hasVis ? vcx + vcw : static_cast<float>(W);
                            float y1 = hasVis ? vcy + vch : static_cast<float>(H);
                            if (lb->linearSpanAxis() == 1) {
                                lb->visibleLinearRange(y0 + childOffY, y1 + childOffY, i0, i1);
                            } else {
                                lb->visibleLinearRange(x0 + childOffX, x1 + childOffX, i0, i1);
                            }
                            if (i1 > kids.size()) i1 = kids.size();
                            if (i0 > i1) i0 = i1;
                        }
                    }
                    for (std::size_t i = i0; i < i1; ++i) {
                        self(self, kids[i], overlayPass, fadeActive, childOffX, childOffY);
                    }

                    if (pushChildTranslate) sfc.PopTransform();
                    if (clip) sfc.PopClip();
                    if (pushWidgetTransform) sfc.PopTransform();
                    if (pushWidgetOpacity) sfc.PopOpacity();
                    if (fadeMul < 1.0f) sfc.PopOpacity();
                };

                paintCanvasTree(paintCanvasTree, srcRoot, false, false, 0.0f, 0.0f);
                const std::vector<OverlayRoot> canvasOverlaysCopy = canvasOverlays;
                for (const OverlayRoot& r : canvasOverlaysCopy) {
                    const bool tr = (r.offX != 0.0f || r.offY != 0.0f);
                    if (tr) sfc.PushTranslate(-r.offX, -r.offY);
                    paintCanvasTree(paintCanvasTree, r.w, true, r.ancestorFade, r.offX, r.offY);
                    if (tr) sfc.PopTransform();
                }

                sfc.PopClip();
                fc.AppendTranslated(sfc, -m_canvasOriginX, -m_canvasOriginY);
            }

            // The built-in canvas window may also carry its own widget tree (the same tree an
            // external renderer receives); paint it after the host widget subtree into the same surface.
            for (Widget* w : m_widgets)
                paintTree(paintTree, w, false, false, 0.0f, 0.0f);
            const std::vector<OverlayRoot> overlayRootsCopy = overlayRoots;
            for (const OverlayRoot& r : overlayRootsCopy) {
                // The normal pass has already popped the scroll translation stack; restore
                // the overlay root's ancestor shift so it paints at the same place as it did
                // in the normal pass (overlay roots skip ancestor clips, not ancestor offsets).
                const bool tr = (r.offX != 0.0f || r.offY != 0.0f);
                if (tr) fc.PushTranslate(-r.offX, -r.offY);
                paintTree(paintTree, r.w, true, r.ancestorFade, r.offX, r.offY);
                if (tr) fc.PopTransform();
            }

            // Dragged preview and drop indicator are painted above every widget.
            if (m_ownerWindow && m_drag.active)
                m_ownerWindow->paintWidgetDragOverlay(fc);

            // Debug inspector overlay (drawn last, above every widget).
            if (inspectorOn && m_ownerWindow)
                InspectorDetail::PaintOverlay(*m_ownerWindow, fc, W, H);

            // 记录本帧是否有控件在动画中，供下一帧早退判定（早退分支不修改该标志）。
            m_lastFrameAnimated = (animatingNodes > 0);

            if (!m_firstFramePatched && m_ownerWindow) {
                m_firstFramePatched = true;
                Window* w = m_ownerWindow;
                std::weak_ptr<int> alive = m_aliveToken;
                w->SetTimeout(80, [w, alive] {
                    if (alive.expired()) return;
                    w->RequestRedraw();
                });
            }

            if (traceFrame) msPaint = msSince(tFrame0) - msAuto - msFill;

            if (const char* dumpPath = std::getenv("ZEKIT_DUMP_FRAME")) {
                FILE* df = std::fopen(dumpPath, "wb");
                if (df) {
                    const auto& vs = fc.Vertices();
                    const auto& ix = fc.Indices();
                    const auto& bs = fc.Batches();
                    const uint64_t nv = vs.size(), ni = ix.size(), nb = bs.size();
                    std::fwrite(&nv, sizeof(nv), 1, df);
                    std::fwrite(vs.data(), sizeof(UIVertex), nv, df);
                    std::fwrite(&ni, sizeof(ni), 1, df);
                    std::fwrite(ix.data(), sizeof(uint32_t), ni, df);
                    std::fwrite(&nb, sizeof(nb), 1, df);
                    std::fwrite(bs.data(), sizeof(FrameCollector::Batch), nb, df);
                    std::fclose(df);
                }
            }

            // —— P2/D1：静止帧整帧跳过判定 ——
            // 仅当画面与上一帧完全一致时才跳过 DrawFrame（不交换缓冲、不上传、不清屏）。
            // 两种一致：没有任何控件被重录/直绘（!touched），或者虽发生了重录/直绘，
            // 但本帧最终图元与上一提交帧逐字节相同（重录结果无变化 —— 悬停到无悬停样式的控件、
            // 同值 setter 触发的标脏等）。
            const bool skipBase =
                !FrameSkipOff()                              // 兜底开关：ZEKIT_NO_FRAME_SKIP=1 时永不跳过
                && !forceDrawThisFrame                       // Expose/遮挡恢复必须强制重绘
                && !m_forceDraw                              // 帧内新到达的强制重绘请求同样不跳过
                && animatingNodes == 0                       // 没有控件处于动画中
                && m_lastDrawOk                              // 上一帧确实成功产出画面
                && W == m_lastPaintW && H == m_lastPaintH    // 尺寸与上一帧实际绘制一致
                && fc.Vertices().size() == m_lastDrawVertCount // 顶点流规模与上一帧一致（防隐藏/移除漏检）
                && m_frameRequests.load(std::memory_order_relaxed) == 0 // 帧内无新的重绘请求
                && !m_canvasRoot                                  // 内建画布表面每帧重建子树显示列表
                && !animActiveThisFrame                           // active animations require a real draw this frame
                && !m_drag.active                                 // drag overlay must be drawn every frame
                && !m_redrawPending.load(std::memory_order_acquire)    // 无待处理的重绘请求
                && !inspectorOn;

            // 无变化就跳过：重录后的整帧图元与上一提交帧逐字节一致。清屏色/主题/字形纹理
            // 句柄空间与渲染缩放必须都与上一帧一致，否则 byte 相同也不能等价（例如全量失效帧
            // 是调用方明确要求重画，一律不跳）。
            bool payloadUnchanged = false;
            if (skipBase && touched && !m_frameAllDirty
                && m_themeEpoch == m_lastPaintThemeEpoch
                && env.glyphDropEpoch == m_lastPaintGlyphDropEpoch
                && fontScale == m_lastPaintRenderScale) {
                payloadUnchanged = SameFramePayload(fc, m_lastDrawnFrame);
            }
            const bool canSkipFrame = skipBase && (!touched || payloadUnchanged);

            if (canSkipFrame) {
                // 与正常帧一致地维护状态与收尾（画面保持上一帧内容）。
                // 注意：不再无条件往 stderr 打印 SKIP，避免静止应用每帧刷屏；只在 traceFrame 时输出。
                verifyFragments();
                const auto nowT = std::chrono::steady_clock::now();
                m_lastPaintW = W;
                m_lastPaintH = H;
                m_lastPaintAt = nowT;
                double frameGapMs = -1.0;
                if (m_lastFrameAt.time_since_epoch().count() != 0)
                    frameGapMs = std::chrono::duration<double, std::milli>(nowT - m_lastFrameAt).count();
                m_lastFrameAt = nowT;
                if (traceFrame) {
                    ZEKIT_LOGD("frame",
                        "[Zekit/frame] SKIP(late) total=%.3fms size=%dx%d "
                        "auto=%.3f fill=%.3f paint=%.3f draw=%.3f gap=%.3f inputAge=%.3f "
                        "swapInterval=%d requests=%lld nodes=%zu culled=%zu reused=%zu "
                        "recorded=%zu verts=%zu batches=%zu %dx%d skip=1",
                        msSince(tFrame0), W, H, msAuto, msFill, msPaint, 0.0, frameGapMs,
                        inputAgeAtStart, m_lastSwapSent,
                        static_cast<long long>(m_frameRequests.load()), paintedNodes,
                        culledNodes, reusedNodes, recordedNodes,
                        fc.Vertices().size(), fc.Batches().size(), W, H);
                }
                return;
            }

            const Color4f& canvas = m_theme.bg;
            if (Plat::TraceTheme()) {
                static unsigned lastRgb = 0xFFFFFFFFu;
                const auto ch = [](float v) {
                    if (v < 0.0f) v = 0.0f;
                    if (v > 1.0f) v = 1.0f;
                    return static_cast<unsigned>(v * 255.0f + 0.5f);
                    };
                const unsigned rgb = (ch(canvas.r) << 16) | (ch(canvas.g) << 8) | ch(canvas.b);
                if (rgb != lastRgb) {
                    lastRgb = rgb;
                    ZEKIT_LOGD("theme",
                        "frame clear color %s (%dx%d, backend r/g/b=%g,%g,%g)",
                        ThemeHex(canvas).c_str(), static_cast<int>(W), static_cast<int>(H),
                        static_cast<double>(canvas.r), static_cast<double>(canvas.g),
                        static_cast<double>(canvas.b));
                }
            }
            m_lastSwapSent = SwapIntervalForThisFrame();
            m_renderBackend->SetSwapInterval(m_lastSwapSent);
            const Color4f clearCol = m_canvasRoot ? m_canvasClear : canvas;
            m_lastDrawOk = m_renderBackend->DrawFrame(fc, W, H,
                                                      clearCol.r, clearCol.g, clearCol.b);
            if (m_lastDrawOk) {
                m_lastDrawVertCount = fc.Vertices().size();
                // 记录本帧绘制所依据的缓存依赖状态（取绘制前的 env / fontScale，绘制中若发生
                // 字形同步落地等变化，下一帧核对会保守拒绝早退，多走一帧完整路径）。
                m_lastPaintGlyphContentEpoch = env.glyphContentEpoch;
                m_lastPaintGlyphDropEpoch = env.glyphDropEpoch;
                m_lastPaintThemeEpoch = env.themeEpoch;
                m_lastPaintAllEpoch = env.paintAllEpoch;
                m_lastPaintRenderScale = fontScale;
            }

            if (inspectorOn && m_ownerWindow) {
                int totalNodes = 0;
                m_ownerWindow->VisitTree([&](Widget& w, int) {
                    if (!w.isMovedFrom()) ++totalNodes;
                });
                const double totalMs = msSince(tFrame0);
                InspectorDetail::EndFrame(*m_ownerWindow, totalMs, totalNodes,
                                          static_cast<int>(fc.Batches().size()));
            }

            if (m_renderBackend->ResizeDeferred() && m_native && !m_native->IsClosed())
                m_native->RequestWakeup(120);

            verifyFragments();

            if (W != m_lastPaintW || H != m_lastPaintH)
                m_lastSizeChangeAt = std::chrono::steady_clock::now();
            m_lastPaintW = W;
            m_lastPaintH = H;
            m_lastPaintAt = std::chrono::steady_clock::now();

            if (traceFrame) {
                msDraw = msSince(tFrame0) - msAuto - msFill - msPaint;
                const auto nowT = std::chrono::steady_clock::now();
                double frameGapMs = -1.0;
                if (m_lastFrameAt.time_since_epoch().count() != 0)
                    frameGapMs = std::chrono::duration<double, std::milli>(nowT - m_lastFrameAt).count();
                m_lastFrameAt = nowT;

                ZEKIT_LOGD("frame",
                    "[Zekit/frame] total=%.3fms size=%dx%d auto=%.3f fill=%.3f "
                    "paint=%.3f draw=%.3f gap=%.3f inputAge=%.3f swapInterval=%d "
                    "requests=%lld nodes=%zu culled=%zu reused=%zu recorded=%zu "
                    "verts=%zu batches=%zu %dx%d skip=0",
                    msSince(tFrame0), W, H, msAuto, msFill, msPaint, msDraw, frameGapMs,
                    inputAgeAtStart, m_lastSwapSent,
                    static_cast<long long>(m_frameRequests.load()), paintedNodes,
                    culledNodes, reusedNodes, recordedNodes,
                    fc.Vertices().size(), fc.Batches().size(), W, H);
            }

            if (m_lastDrawOk) {
                // O(1) hand the submitted payload to the skip reference; the collector keeps
                // the previous snapshot's buffers for the next frame's accumulation.
                fc.SwapPayload(m_lastDrawnFrame);
            }
        }

        void frameAfterInput() {
            if (m_driveMode == Window::DriveMode::Immediate) return;
            if (m_native && !m_native->IsClosed()) {
                m_redrawPending.store(true, std::memory_order_release);
                m_native->RequestRedraw();
            }
        }

        bool anyWidgetWantsFrame() const {
            std::vector<const Widget*> stack;
            stack.reserve(m_widgets.size());
            for (Widget* w : m_widgets) if (w) stack.push_back(w);
            while (!stack.empty()) {
                const Widget* w = stack.back();
                stack.pop_back();
                if (!w || !w->isVisible()) continue;
                if (w->wantsAnimationFrame() || w->isAnimating()) return true;
                for (Widget* c : w->children()) if (c) stack.push_back(c);
            }
            return false;
        }

        bool isAliveInWindow(const Widget* w) const {
            if (!w) return false;
            for (const Widget* p = w; p; p = p->parent()) {
                if (!p->parent()) {
                    const auto& v = m_widgets;
                    return std::find(v.begin(), v.end(), p) != v.end();
                }
            }
            return false;
        }

        bool m_quit = false;
        bool m_closedAttachWarned = false;

        bool isInEmulatedTree(const Widget* w) const {
            if (!m_emulated || !w) return false;
            for (const Widget* p = w; p; p = p->parent()) {
                if (p == m_emulated) return true;
            }
            return false;
        }

        bool ensurePump() {
            if (m_pumpStarted) return true;
            m_pumpStarted = true;

            m_fontRenderer.Init();

            if (!m_renderEnabled) {
                if (Plat::TraceLifecycle())
                    ZEKIT_LOGD("render",
                        "single-step drive: render ownership is external, pumping messages only");
                resetPacing();
                return true;
            }

            if (!ensureBackend()) {
                m_pumpStarted = false;
                if (!m_pumpInitWarned) {
                    m_pumpInitWarned = true;
                    ZEKIT_LOGE("render",
                        "no usable render backend; PollEvents will keep pumping messages only");
                }
                return false;
            }

            if (m_driveMode != Window::DriveMode::EventDriven) acquireTimerPrecision();

            resetPacing();
            RenderFrame();
            return true;
        }

        void acquireTimerPrecision() {
            if (m_timerPrecisionHeld || !m_native) return;
            m_native->SetTimerPrecision(true);
            m_timerPrecisionHeld = true;
        }

        void resetPacing() {
            m_paceT0 = std::chrono::steady_clock::now();
            m_paceNextFrame = 1;
            m_paceWasPaced = false;
        }

        bool pumpOnce(int waitCapMs) {
            if (m_quit) return false;
            if (!m_native) { m_quit = true; return false; }

            if (m_native->IsClosed() && LiveWindowCount() == 0) {
                m_quit = true;
                if (Plat::TraceLifecycle())
                    ZEKIT_LOGD("window",
                        "platform layer torn down (native window destroyed, no live "
                        "windows) -> message loop exiting");
                return false;
            }

            const bool traceLife = Plat::TraceLifecycle() && TraceLoopVerbose();
            if (traceLife)
                ZEKIT_LOGD("window", "message loop round %d: waiting for events...",
                    ++m_pumpRound);

            const bool immediate = (m_driveMode == Window::DriveMode::Immediate);
            const bool onDemand = (m_driveMode == Window::DriveMode::OnDemand);
            const auto frameDelta = std::chrono::microseconds(1000000 / std::max(1, m_frameRate));

            const bool heirWants = AnyHeirWantsFrame();
            const bool animActive = AnimRuntime::HasActive();
            if (animActive) acquireTimerPrecision();
            const bool pacedNow = immediate || animActive
                || (onDemand && (anyWidgetWantsFrame() || heirWants));

            int waitMs = -1;
            if (pacedNow) {
                const auto target = m_paceT0 + frameDelta * m_paceNextFrame;
                const auto remain = target - std::chrono::steady_clock::now();
                const auto remainUs =
                    std::chrono::duration_cast<std::chrono::microseconds>(remain).count();
                waitMs = remainUs <= 0 ? 0
                    : static_cast<int>((remainUs + 999) / 1000);
            }
            if (m_wakePending) {
                const int wakeMs = static_cast<int>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        m_wakeAt - std::chrono::steady_clock::now()).count());
                const int w = wakeMs < 0 ? 0 : wakeMs;
                if (waitMs < 0 || w < waitMs) waitMs = w;
            }
            {
                const int timerMs = nextTimerWaitMs();
                if (timerMs >= 0 && (waitMs < 0 || timerMs < waitMs)) waitMs = timerMs;
            }
            if (waitCapMs >= 0 && (waitMs < 0 || waitMs > waitCapMs)) waitMs = waitCapMs;

            m_native->WaitEvents(waitMs);

            int traceDrained = 0;
            while (m_native->PollEvent()) {
                ++traceDrained;
                if (m_quit) break;
            }
            if (traceLife)
                ZEKIT_LOGD("window",
                    "message loop round %d: drained %d events, m_quit=%d",
                    m_pumpRound, traceDrained, m_quit ? 1 : 0);
            if (m_quit) return false;

            {
                const bool ranTimers = runDueTimers();
                const bool ranPosts = drainPosts();
                if (ranTimers || ranPosts)
                    m_redrawPending.store(true, std::memory_order_release);
            }

            if (!pacedNow && m_redrawPending.exchange(false, std::memory_order_acq_rel)) {
                RenderFrame();
                if (traceLife)
                    ZEKIT_LOGD("window",
                        "event-batch frame (round %d, drained %d events)",
                        m_pumpRound, traceDrained);
            }

            if (pacedNow) {
                if (!m_paceWasPaced) {
                    m_paceT0 = std::chrono::steady_clock::now();
                    m_paceNextFrame = 1;
                }
                const auto now = std::chrono::steady_clock::now();
                if (now >= m_paceT0 + frameDelta * m_paceNextFrame) {
                    RenderFrame();
                    RenderHeirFrames(immediate);
                    do { ++m_paceNextFrame; }
                    while (m_paceT0 + frameDelta * m_paceNextFrame <= now);
                }
            }
            else if (m_wakePending &&
                std::chrono::steady_clock::now() >= m_wakeAt) {
                m_wakePending = false;
                if (traceLife)
                    ZEKIT_LOGD("window",
                        "timer wakeup due -> rendering a frame (round %d)", m_pumpRound);
                // 定时唤醒到点（光标闪烁/动画补帧）必须真实绘制：m_wakePending 已在此清除，
                // 若不置强制标记，早退判定会把这次唤醒当成“静止”而跳过。
                m_forceDraw = true;
                RenderFrame();
            }
            else if (traceLife) {
                ZEKIT_LOGD("window", "no frame this round: pacedNow=%d wakePending=%d",
                    pacedNow ? 1 : 0, m_wakePending ? 1 : 0);
            }

            for (Impl* kid : m_dependents) {
                if (!kid || kid->NativeClosed()) continue;
                const bool wakeDue = kid->m_wakePending &&
                    std::chrono::steady_clock::now() >= kid->m_wakeAt;
                if (wakeDue) {
                    kid->m_wakePending = false;
                    kid->m_forceDraw = true;   // 唤醒到点的子窗口同样必须真实绘制
                }
                if (wakeDue || kid->m_redrawPending.exchange(false,
                        std::memory_order_acq_rel))
                    kid->RenderFrame();
            }

            m_paceWasPaced = pacedNow;
            return true;
        }

        bool m_pumpStarted = false;
        bool m_pumpInitWarned = false;
        bool m_timerPrecisionHeld = false;
        std::chrono::steady_clock::time_point m_paceT0{};
        long long m_paceNextFrame = 1;
        bool m_paceWasPaced = false;
        int m_pumpRound = 0;

        ~Impl() {
            m_reqChecking = false;
            if (m_timerPrecisionHeld && m_native) m_native->SetTimerPrecision(false);
        }
    };

    Window::FilterId Window::InstallEventFilter(EventFilter& filter) {
        for (const Impl::FilterSlot& slot : m_impl->m_filters) {
            if (slot.filter == &filter) return slot.id;
        }

        const FilterId id = m_impl->AllocFilterId();
        m_impl->m_filters.push_back(Impl::FilterSlot{ &filter, id });
        filter.addInstall(this, id);
        return id;
    }

    void Window::detachEventFilter(FilterId id) {
        auto& v = m_impl->m_filters;
        for (auto it = v.begin(); it != v.end(); ++it) {
            if (it->id != id) continue;
            if (it->filter) it->filter->forgetInstall(this);
            v.erase(it);
            return;
        }
    }

    void Window::RemoveEventFilter(FilterId id) {
        if (id == 0) return;
        detachEventFilter(id);
    }

    bool Window::runMouseFilters(MouseEvent& e) {
        std::vector<FilterId> ids;
        ids.reserve(m_impl->m_filters.size());
        for (const Impl::FilterSlot& slot : m_impl->m_filters)
            if (slot.filter) ids.push_back(slot.id);
        bool blocked = false;
        for (FilterId id : ids) {
            EventFilter* filter = nullptr;
            for (const Impl::FilterSlot& slot : m_impl->m_filters)
                if (slot.id == id) { filter = slot.filter; break; }
            if (filter && filter->onMouse(*this, e)) blocked = true;
        }
        return blocked;
    }

    bool Window::runKeyFilters(KeyEvent& e) {
        std::vector<FilterId> ids;
        ids.reserve(m_impl->m_filters.size());
        for (const Impl::FilterSlot& slot : m_impl->m_filters)
            if (slot.filter) ids.push_back(slot.id);
        bool blocked = false;
        for (FilterId id : ids) {
            EventFilter* filter = nullptr;
            for (const Impl::FilterSlot& slot : m_impl->m_filters)
                if (slot.id == id) { filter = slot.filter; break; }
            if (filter && filter->onKey(*this, e)) blocked = true;
        }
        return blocked;
    }

    bool Window::runTouchFilters(TouchEvent& e) {
        std::vector<FilterId> ids;
        ids.reserve(m_impl->m_filters.size());
        for (const Impl::FilterSlot& slot : m_impl->m_filters)
            if (slot.filter) ids.push_back(slot.id);
        bool blocked = false;
        for (FilterId id : ids) {
            EventFilter* filter = nullptr;
            for (const Impl::FilterSlot& slot : m_impl->m_filters)
                if (slot.id == id) { filter = slot.filter; break; }
            if (filter && filter->onTouch(*this, e)) blocked = true;
        }
        return blocked;
    }

    EventFilter::~EventFilter() {
        while (!installs_.empty()) {
            const Install rec = installs_.back();
            if (rec.window)      rec.window->detachEventFilter(rec.id);
            else if (rec.widget) rec.widget->detachEventFilter(rec.id);
            else                 installs_.pop_back();
        }
    }

    void EventFilter::forgetInstall(Window* w) {
        auto& v = installs_;
        v.erase(std::remove_if(v.begin(), v.end(),
            [w](const Install& r) { return r.window == w; }), v.end());
    }

    void EventFilter::forgetInstall(Widget* w) {
        auto& v = installs_;
        v.erase(std::remove_if(v.begin(), v.end(),
            [w](const Install& r) { return r.widget == w; }), v.end());
    }

    void Window::SetTooltipDelay(int ms) {
        if (!m_impl) return;
        m_impl->m_tipDelay = (ms > 0) ? ms : 0;
    }

    int Window::tooltipDelay() const {
        return m_impl ? m_impl->m_tipDelay : 400;
    }

    void Window::SetTooltipEnabled(bool on) {
        if (!m_impl) return;
        m_impl->m_tipEnabled = on;
        if (!on) m_impl->syncAutoTooltip();
    }

    bool Window::isTooltipEnabled() const {
        return m_impl ? m_impl->m_tipEnabled : false;
    }

    void Window::requestHoverResync() {
        if (!m_impl || hostUnavailable()) return;
        m_impl->m_hoverStale = true;
    }

    void Window::scheduleLayoutChanged(LayoutBase& lb) {
        if (!m_impl || hostUnavailable()) return;
        // 去重：同一节点在一次"帧前统一触发"里只发一次
        if (m_impl->m_pendingLayoutCallbackSet.insert(&lb).second) {
            // push_front：链尾（最远祖先）先触发，与旧"逐层即时回调"的触发顺序一致
            m_impl->m_pendingLayoutCallbacks.push_front(&lb);
        }
    }

    void Window::removeLayoutChanged(LayoutBase& lb) {
        if (!m_impl) return;
        auto& q = m_impl->m_pendingLayoutCallbacks;
        for (auto it = q.begin(); it != q.end(); ++it) {
            if (*it == &lb) { q.erase(it); break; }
        }
        m_impl->m_pendingLayoutCallbackSet.erase(&lb);
    }

    void Window::flushPendingLayoutCallbacks() {
        if (!m_impl) return;
        auto& pending = m_impl->m_pendingLayoutCallbacks;
        auto& pendingSet = m_impl->m_pendingLayoutCallbackSet;
        int fired = 0;
        while (!pending.empty()) {
            if (fired >= 4096) {
                // 防病态回调自激死循环：旧同步路径靠 propagating_ 门自然收敛；
                // 统一触发后由触发数上限兜底（正常收敛循环远低于此数）。
                if (Plat::TraceFrame())
                    ZEKIT_LOGD("layout",
                        "layout callbacks re-entered more than 4096 consecutive times; "
                        "forcing this round's unified dispatch to stop");
                pending.clear();
                pendingSet.clear();
                break;
            }

            // 一次只取链尾一个节点触发（front = 最远祖先，与旧逐层即时触发顺序一致）。
            // 关键：绝不先拷贝整批——回调里可能销毁其他待触发容器，被销毁者由
            // ~LayoutBase 从本队列与集合中同步摘除，活队列遍历天然免悬挂指针。
            LayoutBase* lb = pending.front();
            pending.pop_front();
            pendingSet.erase(lb);
            ++fired;

            if (!lb) continue;
            // 节点可能已被前面的回调移出窗口（未销毁）：跳过游离节点
            if (!m_impl->isAliveInWindow(lb)) continue;
            // 本轮变更已送达：清掉脏传播标记，后续（或回调内）的新编辑可再次登记。
            lb->dirtyPropagated_ = false;
            // 触发语义与旧路径一致：无 sender 先、带 sender 后
            WidgetHandle<LayoutBase> hold(*lb);
            {
                auto cb = lb->onLayoutChanged_;
                if (cb) cb();
            }
            if (!hold) continue;
            {
                auto cb = hold->selfOnLayoutChanged_;
                if (cb) cb(*hold);
            }
        }
    }

    void Window::resyncHover() {
        if (!m_impl || !m_impl->m_pointerInside) return;
        if (Inspector::IsEnabled()) return;

        if (m_impl->m_hover && !m_impl->isAliveInWindow(m_impl->m_hover))
            m_impl->m_hover = nullptr;

        Widget* hitRaw = hitTestTopmost(m_impl->m_pointerX, m_impl->m_pointerY);
        WidgetHandle<Widget> hitH = HoldWidget(hitRaw);

        if (hitRaw != m_impl->m_hover) {
            if (m_impl->m_hover) {
                WidgetHandle<Widget> oldH = HoldWidget(m_impl->m_hover);
                if (oldH) PaintCacheAccess::MarkDirty(*oldH);
                if (oldH) oldH->OnMouseLeave();
            }
            if (!hitH) {
                m_impl->m_hover = nullptr;
                m_impl->syncAutoTooltip();
                return;
            }
            m_impl->m_hover = hitH.get();
            PaintCacheAccess::MarkDirty(*hitH);
            hitH->OnMouseEnter();
        }

        {
            Widget* targetRaw = m_impl->m_pressed ? m_impl->m_pressed : hitH.get();
            WidgetHandle<Widget> targetH = HoldWidget(targetRaw);
            float sx = 0.0f, sy = 0.0f;
            if (targetH) targetH->contentShift(sx, sy);
            const Kit::Cursor want = (targetH && targetH->isEnabled())
                ? targetH->cursorAt(m_impl->m_pointerX + sx, m_impl->m_pointerY + sy)
                : Kit::Cursor::Arrow;
            if (want != m_impl->m_cursor) {
                m_impl->m_cursor = want;
                if (m_impl->m_native) m_impl->m_native->SetMouseCursor(want);
            }
        }

        m_impl->syncAutoTooltip();
    }

    void Window::clearMouseState() {
        if (Widget* hover = m_impl->m_hover) {
            m_impl->m_hover = nullptr;
            WidgetHandle<Widget> hoverH = HoldWidget(hover);
            if (hoverH) hoverH->OnMouseLeave();
        }
        m_impl->m_pointerInside = false;
        m_impl->syncAutoTooltip();
    }

    void Window::dispatchTouch(TouchEvent& e) {
        m_impl->m_lastInputAt = std::chrono::steady_clock::now();
        if (runTouchFilters(e)) return;
        if (e.phase == TouchPhase::Begin) {
            m_impl->m_touchTarget = hitTestTopmost(e.x, e.y);
        }
        Widget* targetRaw = m_impl->m_touchTarget;
        if (!targetRaw) targetRaw = hitTestTopmost(e.x, e.y);
        WidgetHandle<Widget> targetH = HoldWidget(targetRaw);
        if (e.phase == TouchPhase::Begin && !targetH) m_impl->m_touchTarget = nullptr;

        // Child layout coordinates are shifted from client coordinates by scroll offsets;
        // deliver the point in the target's layout space (same space as its x()/y()).
        if (targetH) {
            float sx = 0.0f, sy = 0.0f;
            targetH->contentShift(sx, sy);
            if (sx != 0.0f || sy != 0.0f) {
                e.x += sx;
                e.y += sy;
                for (uint32_t i = 0; i < e.pointerCount; ++i) {
                    e.pointers[i].x += sx;
                    e.pointers[i].y += sy;
                }
            }
        }

        for (Widget* w = targetH ? targetH.get() : nullptr; w; ) {
            WidgetHandle<Widget> wh = HoldWidget(w);
            if (!wh) break;
            bool handled = false;
            switch (e.phase) {
            case TouchPhase::Begin:  handled = wh->OnTouchBegin(e);  break;
            case TouchPhase::Update: handled = wh->OnTouchUpdate(e); break;
            case TouchPhase::End:    handled = wh->OnTouchEnd(e);    break;
            case TouchPhase::Cancel: handled = wh->OnTouchCancel(e); break;
            }
            if (handled || e.accepted) break;
            w = wh ? wh->parent() : nullptr;
        }

        if (e.phase == TouchPhase::End || e.phase == TouchPhase::Cancel)
            m_impl->m_touchTarget = nullptr;
    }

    void Window::cancelPointerCapture() {
        if (Widget* pressed = m_impl->m_pressed) {
            m_impl->m_pressed = nullptr;
            WidgetHandle<Widget> ph = HoldWidget(pressed);
            if (ph) ph->OnMouseLeave();
        }
        m_impl->m_pressedButton = MouseButton::None;
        m_impl->m_touchTarget = nullptr;
    }

    Widget* Window::hitTestTopmost(float x, float y) const {
        if (!m_impl) return nullptr;
        const std::vector<Widget*>& roots = m_impl->m_widgets;
        if (roots.empty()) return nullptr;
        const uint64_t epoch = HitIndexEpochNow();
        if (!m_impl->m_hitIndex.ValidFor(epoch))
            m_impl->m_hitIndex.Build(roots, epoch);
        return m_impl->m_hitIndex.Topmost(x, y);
    }

    // ===================================================================
    // Widget-to-widget drag and drop (driven by Window)
    // ===================================================================

    bool Window::IsDragging() const {
        return m_impl && m_impl->m_drag.active;
    }

    const DragContext* Window::ActiveDrag() const {
        if (!m_impl || !m_impl->m_drag.active) return nullptr;
        return &m_impl->m_drag.ctx;
    }

    void Window::CancelDrag() {
        if (m_impl && m_impl->m_drag.active) {
            finishWidgetDrag(true);
            m_impl->frameAfterInput();
        }
    }

    bool Window::hasDragPreview() const {
        return m_impl && m_impl->m_drag.active && m_impl->m_drag.hasPreview;
    }

    Cursor Window::activeCursor() const {
        return m_impl ? m_impl->m_cursor : Cursor::Arrow;
    }

    void Window::captureDragPreviewFragment(const Widget& w, void* outFragment) {
        if (!m_impl || !outFragment) return;
        auto* frag = static_cast<FrameCollector::Fragment*>(outFragment);
        FrameCollector snap;
        snap.SetFontRenderer(&m_impl->m_fontRenderer);
        snap.SetImageStore(&m_impl->m_imageStore);
        snap.SetTheme(&m_impl->m_theme);
        snap.BeginCapture(*frag);
        auto paintSub = [&](auto&& self, const Widget* cur) -> void {
            if (!cur || cur->isMovedFrom()) return;
            // Paint only visible widgets; hidden subtrees contribute nothing.
            if (!cur->isVisible()) return;
            const_cast<Widget*>(cur)->Paint(snap);
            float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
            const bool clip = cur->clipChildrenRect(cx, cy, cw, ch);
            if (clip) snap.PushClip(cx, cy, cw, ch);
            for (const Widget* c : cur->children()) self(self, c);
            if (clip) snap.PopClip();
        };
        paintSub(paintSub, &w);
        snap.EndCapture(*frag);
    }

    bool Window::beginWidgetDrag(Widget* source, float x, float y, KeyboardModifiers mods) {
        if (!m_impl || !source || m_impl->m_drag.active) return false;
        if (source->isMovedFrom() || !source->isVisible() || !source->isEnabled()) return false;

        DragContext ctx;
        ctx.source = source;
        ctx.target = nullptr;
        ctx.x = x;
        ctx.y = y;
        ctx.startX = m_impl->m_pressX;
        ctx.startY = m_impl->m_pressY;
        ctx.modifiers = mods;

        DragPayload payload = source->buildDragPayload(ctx);
        if (payload.empty()) return false;
        ctx.payload = payload;

        Impl::DragState st;
        st.active = true;
        st.source = source;
        st.ctx = ctx;
        st.customPreview = source->aux_ && static_cast<bool>(source->aux_->dragPreviewPainter);
        if (st.customPreview) {
            st.previewPainter = source->aux_->dragPreviewPainter;
            st.hasPreview = true;
            st.previewW = source->width();
            st.previewH = source->height();
        } else {
            const Widget* pw = (source->aux_ && source->aux_->dragPreviewWidget)
                ? source->aux_->dragPreviewWidget
                : source->dragPreviewWidgetFor(ctx);
            if (pw && !pw->isMovedFrom()) {
                st.previewOriginX = pw->x();
                st.previewOriginY = pw->y();
                st.previewW = pw->width();
                st.previewH = pw->height();
                captureDragPreviewFragment(*pw, &st.previewFrag);
                st.hasPreview = true;
            }
        }

        m_impl->m_drag = std::move(st);
        resolveWidgetDragTarget(x, y);
        if (!m_impl->m_drag.active) return false;
        syncWidgetDragCursor();
        m_impl->m_drag.autoTickPrimed = false;
        if (m_impl->m_native && !m_impl->m_native->IsClosed()) {
            m_impl->m_redrawPending.store(true, std::memory_order_release);
            m_impl->m_native->RequestRedraw();
        }
        return true;
    }

    void Window::resolveWidgetDragTarget(float x, float y) {
        if (!m_impl || !m_impl->m_drag.active) return;
        auto& d = m_impl->m_drag;
        d.ctx.x = x;
        d.ctx.y = y;

        // Candidate chain: innermost matching drop target first, walking up the parent chain.
        std::vector<Widget*> candidates;
        Widget* hit = hitTestTopmost(x, y);
        for (Widget* w = hit; w; w = w->parent()) {
            if (!w->isEnabled() || !w->isVisible() || !w->isDropTarget()) continue;
            if (!w->acceptsDropType(d.ctx.payload.type)) continue;
            candidates.push_back(w);
        }

        Widget* cur = d.target;
        if (cur && !m_impl->isAliveInWindow(cur)) cur = nullptr;

        // Drag callbacks receive the pointer in the receiving widget's layout space.
        auto toTargetSpace = [](DragContext c, Widget* t) {
            if (t) {
                float sx = 0.0f, sy = 0.0f;
                t->contentShift(sx, sy);
                c.x += sx;
                c.y += sy;
            }
            return c;
        };

        auto applyVerdict = [&](Widget* t, const DragContext& c, bool ret) {
            bool accepted = (ret || c.accepted) && c.effect != DropEffect::None && !c.cancelled;
            if (!accepted) {
                d.ctx.target = t;
                d.ctx.accepted = false;
                d.ctx.effect = DropEffect::None;
            } else {
                d.ctx.target = t;
                d.ctx.accepted = true;
                d.ctx.effect = c.effect;
            }
        };

        if (cur && !candidates.empty() && cur == candidates.front()) {
            // Same target: deliver OnDragOver.
            DragContext ec = toTargetSpace(d.ctx, cur);
            ec.target = cur;
            ec.accepted = false;
            ec.effect = cur->dropEffect();
            ec.cancelled = false;
            m_impl->m_dragCallbackWidget = cur;
            bool ret = cur->OnDragOver(ec);
            const bool alive = (m_impl->m_dragCallbackWidget == cur);
            m_impl->m_dragCallbackWidget = nullptr;
            if (!m_impl->m_drag.active) return;   // source/target detached during callback
            if (!alive) {
                // Current target was destroyed in its own callback.
                abortWidgetDragSilently();
                return;
            }
            applyVerdict(cur, ec, ret);
            return;
        }

        // Leave the old target if any.
        if (cur) {
            DragContext lc = toTargetSpace(d.ctx, cur);
            lc.target = cur;
            lc.accepted = false;
            lc.cancelled = false;
            m_impl->m_dragCallbackWidget = cur;
            cur->OnDragLeave(lc);
            const bool alive = (m_impl->m_dragCallbackWidget == cur);
            m_impl->m_dragCallbackWidget = nullptr;
            if (!m_impl->m_drag.active) return;
            d.target = nullptr;
            d.ctx.target = nullptr;
            d.ctx.accepted = false;
            d.ctx.effect = DropEffect::None;
            if (!alive) {
                // Old target was destroyed inside OnDragLeave; drag cannot continue safely.
                abortWidgetDragSilently();
                return;
            }
        }

        Widget* chosen = nullptr;
        DragContext chosenCtx;
        for (Widget* c : candidates) {
            if (!c || !m_impl->isAliveInWindow(c)) continue;
            DragContext ec = toTargetSpace(d.ctx, c);
            ec.target = c;
            ec.accepted = false;
            ec.effect = c->dropEffect();
            ec.cancelled = false;
            m_impl->m_dragCallbackWidget = c;
            bool ret = c->OnDragEnter(ec);
            const bool alive = (m_impl->m_dragCallbackWidget == c);
            m_impl->m_dragCallbackWidget = nullptr;
            if (!m_impl->m_drag.active) return;
            if (!alive) continue;
            const bool accepted = (ret || ec.accepted) && ec.effect != DropEffect::None && !ec.cancelled;
            if (accepted) {
                chosen = c;
                chosenCtx = std::move(ec);
                break;
            }
            // Rejected candidate: let it clear any visual state, guarded against deletion.
            DragContext lc = ec;
            lc.accepted = false;
            m_impl->m_dragCallbackWidget = c;
            c->OnDragLeave(lc);
            const bool stillAlive = (m_impl->m_dragCallbackWidget == c);
            m_impl->m_dragCallbackWidget = nullptr;
            if (!m_impl->m_drag.active) return;
            if (!stillAlive) continue;
        }

        if (chosen) {
            d.target = chosen;
            d.ctx.target = chosen;
            d.ctx.accepted = true;
            d.ctx.effect = chosenCtx.effect;
        } else {
            d.target = nullptr;
            d.ctx.target = nullptr;
            d.ctx.accepted = false;
            d.ctx.effect = DropEffect::None;
        }
    }

    void Window::updateWidgetDrag(float x, float y, KeyboardModifiers mods) {
        if (!m_impl || !m_impl->m_drag.active) return;
        m_impl->m_drag.ctx.x = x;
        m_impl->m_drag.ctx.y = y;
        m_impl->m_drag.ctx.modifiers = mods;
        resolveWidgetDragTarget(x, y);
        if (!m_impl->m_drag.active) return;
        syncWidgetDragCursor();
        if (m_impl->m_native && !m_impl->m_native->IsClosed()) {
            m_impl->m_redrawPending.store(true, std::memory_order_release);
            m_impl->m_native->RequestRedraw();
        }
    }

    void Window::syncWidgetDragCursor() {
        if (!m_impl) return;
        Cursor want = Cursor::Arrow;
        if (m_impl->m_drag.active) {
            const DragContext& c = m_impl->m_drag.ctx;
            want = (c.accepted && c.effect != DropEffect::None)
                ? CursorForDropEffect(c.effect) : Cursor::NotAllowed;
        }
        if (want != m_impl->m_cursor) {
            m_impl->m_cursor = want;
            if (m_impl->m_native && !m_impl->m_native->IsClosed())
                m_impl->m_native->SetMouseCursor(want);
        }
    }

    void Window::abortWidgetDragSilently() {
        if (!m_impl) return;
        m_impl->m_drag = Impl::DragState{};
        m_impl->m_dragCallbackWidget = nullptr;
        m_impl->m_pressValid = false;
        if (m_impl->m_cursor != Cursor::Arrow) {
            m_impl->m_cursor = Cursor::Arrow;
            if (m_impl->m_native && !m_impl->m_native->IsClosed())
                m_impl->m_native->SetMouseCursor(Cursor::Arrow);
        }
        if (m_impl->m_native && !m_impl->m_native->IsClosed()) {
            m_impl->m_redrawPending.store(true, std::memory_order_release);
            m_impl->m_native->RequestRedraw();
        }
    }

    void Window::finishWidgetDrag(bool cancelled) {
        if (!m_impl || !m_impl->m_drag.active) return;
        Impl::DragState st = std::move(m_impl->m_drag);
        m_impl->m_drag = Impl::DragState{};
        Widget* target = st.target;
        Widget* source = st.source;
        DragContext ctx = std::move(st.ctx);
        ctx.cancelled = cancelled;

        // Keep guarded slots in m_drag so DetachWidget/DetachSubtree can null them if a callback deletes a widget.
        m_impl->m_drag.source = source;
        m_impl->m_drag.target = target;

        bool didDrop = false;
        {
            float sx = 0.0f, sy = 0.0f;
            if (target) target->contentShift(sx, sy);
            ctx.x += sx;
            ctx.y += sy;
        }
        if (!cancelled && target && ctx.accepted && ctx.effect != DropEffect::None) {
            m_impl->m_dragCallbackWidget = target;
            if (m_impl->m_drag.target == target && target) {
                bool handled = target->OnDrop(ctx);
                didDrop = handled;
            }
            m_impl->m_dragCallbackWidget = nullptr;
            if (m_impl->m_drag.target == target && target) {
                m_impl->m_dragCallbackWidget = target;
                target->OnDragLeave(ctx);
                m_impl->m_dragCallbackWidget = nullptr;
            }
        } else if (target && m_impl->m_drag.target == target) {
            m_impl->m_dragCallbackWidget = target;
            target->OnDragLeave(ctx);
            m_impl->m_dragCallbackWidget = nullptr;
        }

        if (source && m_impl->m_drag.source == source) {
            m_impl->m_dragCallbackWidget = source;
            source->OnDragEnd(didDrop);
            m_impl->m_dragCallbackWidget = nullptr;
        }
        m_impl->m_drag = Impl::DragState{};

        // Restore the hover cursor for the current pointer position.
        Widget* hit = hitTestTopmost(m_impl->m_pointerX, m_impl->m_pointerY);
        Cursor want = (hit && hit->isEnabled())
            ? hit->cursorAt(m_impl->m_pointerX, m_impl->m_pointerY) : Cursor::Arrow;
        if (want != m_impl->m_cursor) {
            m_impl->m_cursor = want;
            if (m_impl->m_native && !m_impl->m_native->IsClosed())
                m_impl->m_native->SetMouseCursor(want);
        }
        if (m_impl->m_native && !m_impl->m_native->IsClosed()) {
            m_impl->m_redrawPending.store(true, std::memory_order_release);
            m_impl->m_native->RequestRedraw();
        }
    }

    void Window::tickWidgetDragAutoScroll() {
        if (!m_impl || !m_impl->m_drag.active) return;
        auto& d = m_impl->m_drag;
        const float px = m_impl->m_pointerX;
        const float py = m_impl->m_pointerY;

        ScrollView* sv = nullptr;
        Widget* hit = hitTestTopmost(px, py);
        for (Widget* w = hit; w; w = w->parent()) {
            if (auto* s = dynamic_cast<ScrollView*>(w)) { sv = s; break; }
        }
        if (!sv) {
            d.autoTickPrimed = false;
            return;
        }

        float rx = sv->x(), ry = sv->y(), rw = sv->width(), rh = sv->height();
        {
            float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
            if (sv->clipChildrenRect(cx, cy, cw, ch) && cw > 0.0f && ch > 0.0f) {
                rx = cx; ry = cy; rw = cw; rh = ch;
            }
        }
        if (rw <= 0.0f || rh <= 0.0f) {
            d.autoTickPrimed = false;
            return;
        }

        constexpr float kEdge = 24.0f;
        constexpr float kMaxSpeedV = 600.0f;
        constexpr float kMaxSpeedH = 400.0f;
        const ScrollDirection dir = sv->scrollDirection();

        float velY = 0.0f;
        float velX = 0.0f;
        if ((dir == ScrollDirection::Vertical || dir == ScrollDirection::Both)
            && px >= rx && px <= rx + rw && py >= ry && py <= ry + rh) {
            const float top = py - ry;
            const float bottom = (ry + rh) - py;
            if (top < kEdge && top <= bottom) {
                velY = -kMaxSpeedV * std::max(0.0f, (kEdge - top) / kEdge);
            } else if (bottom < kEdge) {
                velY = kMaxSpeedV * std::max(0.0f, (kEdge - bottom) / kEdge);
            }
        }
        if ((dir == ScrollDirection::Horizontal || dir == ScrollDirection::Both)
            && py >= ry && py <= ry + rh && px >= rx && px <= rx + rw) {
            const float left = px - rx;
            const float right = (rx + rw) - px;
            if (left < kEdge && left <= right) {
                velX = -kMaxSpeedH * std::max(0.0f, (kEdge - left) / kEdge);
            } else if (right < kEdge) {
                velX = kMaxSpeedH * std::max(0.0f, (kEdge - right) / kEdge);
            }
        }

        if (velX == 0.0f && velY == 0.0f) {
            d.autoTickPrimed = false;
            return;
        }

        const auto now = std::chrono::steady_clock::now();
        float dt = 0.016f;
        if (d.autoTickPrimed) {
            dt = std::chrono::duration<float>(now - d.lastAutoTick).count();
            if (dt < 0.0f) dt = 0.0f;
            if (dt > 0.05f) dt = 0.05f;
            if (dt <= 0.0f) dt = 0.001f;
        }
        d.autoTickPrimed = true;
        d.lastAutoTick = now;

        bool changed = false;
        if (velY != 0.0f && sv->maxScrollYExact() > 0.0) {
            const double before = sv->scrollYExact();
            const double target = std::clamp(before + static_cast<double>(velY) * dt, 0.0, sv->maxScrollYExact());
            if (target != before) { sv->SetScrollYExact(target); changed = true; }
        }
        if (velX != 0.0f && sv->maxScrollXExact() > 0.0) {
            const double before = sv->scrollXExact();
            const double target = std::clamp(before + static_cast<double>(velX) * dt, 0.0, sv->maxScrollXExact());
            if (target != before) { sv->SetScrollXExact(target); changed = true; }
        }
        if (changed) RequestFrameWake(16);
        else RequestFrameWake(16);   // keep frames flowing while still in the edge zone
    }

    void Window::paintWidgetDragOverlay(FrameCollector& fc) {
        if (!m_impl || !m_impl->m_drag.active) return;
        auto& d = m_impl->m_drag;
        fc.ResetClip();

        Widget* tgt = (d.target && m_impl->isAliveInWindow(d.target)) ? d.target : nullptr;
        if (tgt && d.ctx.accepted && d.ctx.effect != DropEffect::None) {
            if (tgt->aux_ && tgt->aux_->dropIndicatorPainter) {
                DragPreviewCanvas canvas;
                DragPreviewCanvasBridge::Bind(canvas, &fc, 0.0f, 0.0f,
                    tgt->width(), tgt->height());
                tgt->aux_->dropIndicatorPainter(canvas, d.ctx);
            } else {
                const DropIndicator& ind = tgt->dropIndicator();
                if (ind.style == DropIndicatorStyle::Line) {
                    if (ind.hasRect) {
                        if (!ind.vertical) {
                            const float h = ind.h > 0.0f ? ind.h : std::max(0.0f, ind.thickness);
                            if (ind.w > 0.0f && h > 0.0f) fc.AddRect(ind.x, ind.y, ind.w, h, ind.color);
                        } else {
                            const float w = ind.w > 0.0f ? ind.w : std::max(0.0f, ind.thickness);
                            if (w > 0.0f && ind.h > 0.0f) fc.AddRect(ind.x, ind.y, w, ind.h, ind.color);
                        }
                    } else {
                        const float t = std::max(0.0f, ind.thickness);
                        if (t > 0.0f)
                            fc.AddRect(tgt->x(), tgt->y() + tgt->height() - t * 0.5f,
                                tgt->width(), t, ind.color);
                    }
                } else if (ind.style == DropIndicatorStyle::Highlight) {
                    const float x = ind.hasRect ? ind.x : tgt->x();
                    const float y = ind.hasRect ? ind.y : tgt->y();
                    const float w = ind.hasRect ? ind.w : tgt->width();
                    const float h = ind.hasRect ? ind.h : tgt->height();
                    const float t = std::clamp(ind.thickness, 0.0f,
                        std::min(w, h) * 0.5f);
                    if (w > 0.0f && h > 0.0f && t > 0.0f) {
                        fc.AddRect(x, y, w, t, ind.color);
                        fc.AddRect(x, y + h - t, w, t, ind.color);
                        fc.AddRect(x, y + t, t, std::max(0.0f, h - 2.0f * t), ind.color);
                        fc.AddRect(x + w - t, y + t, t, std::max(0.0f, h - 2.0f * t), ind.color);
                    }
                }
            }
        }

        if (d.hasPreview) {
            const float px = d.ctx.x + 8.0f;
            const float py = d.ctx.y + 8.0f;
            if (d.customPreview && d.previewPainter) {
                DragPreviewCanvas canvas;
                DragPreviewCanvasBridge::Bind(canvas, &fc, px, py, d.previewW, d.previewH);
                fc.PushOpacity(0.75f);
                d.previewPainter(canvas, d.ctx);
                fc.PopOpacity();
            } else if (!d.previewFrag.idx.empty()) {
                const float dx = px - d.previewOriginX;
                const float dy = py - d.previewOriginY;
                fc.AppendFragmentTranslated(d.previewFrag, dx, dy, 0.70f);
            }
        }
        fc.ResetClip();
    }

    void Window::dispatchMouseMove(float x, float y, KeyboardModifiers mods) {
        m_impl->m_lastInputAt = std::chrono::steady_clock::now();

        m_impl->m_pointerX = x;
        m_impl->m_pointerY = y;
        m_impl->m_pointerInside = true;

        if (Inspector::IsEnabled()) {
            InspectorDetail::OnMouseMove(*this, x, y, mods);
            m_impl->frameAfterInput();
            return;
        }

        // An active widget drag consumes pointer moves (targets get OnDragOver, not OnMouseMove).
        if (m_impl->m_drag.active) {
            updateWidgetDrag(x, y, mods);
            m_impl->frameAfterInput();
            return;
        }

        MouseEvent e;
        e.type = EventType::MouseMove;
        e.x = x; e.y = y;
        e.modifiers = mods;
        if (runMouseFilters(e)) return;

        // Turn a left-button press on a drag-enabled widget into a drag once the threshold is exceeded.
        if (m_impl->m_pressValid && m_impl->m_pressed
            && m_impl->m_pressedButton == MouseButton::Left) {
            const float dx = x - m_impl->m_pressX;
            const float dy = y - m_impl->m_pressY;
            Widget* src = nullptr;
            for (Widget* w = m_impl->m_pressed; w; w = w->parent()) {
                if (w->isVisible() && w->isEnabled() && w->isDragEnabled()) { src = w; break; }
            }
            if (!src) {
                m_impl->m_pressValid = false;
            } else {
                const float th = std::max(0.5f, src->dragThreshold());
                if (dx * dx + dy * dy >= th * th) {
                    float psx = 0.0f, psy = 0.0f;
                    src->contentShift(psx, psy);
                    const bool allow = src->allowDragStartAt(m_impl->m_pressX + psx, m_impl->m_pressY + psy);
                    const bool started = allow && beginWidgetDrag(src, x, y, mods);
                    m_impl->m_pressValid = false;
                    if (started) {
                        m_impl->m_pressed = nullptr;
                        m_impl->m_pressedButton = MouseButton::None;
                        m_impl->frameAfterInput();
                        return;
                    }
                }
            }
        }

        const Widget* prevHover = m_impl->m_hover;
        const bool wasPressed = (m_impl->m_pressed != nullptr);

        Widget* hitRaw = hitTestTopmost(x, y);
        WidgetHandle<Widget> hitH = HoldWidget(hitRaw);
        if (hitRaw != m_impl->m_hover) {
            if (Widget* oldRaw = m_impl->m_hover) {
                WidgetHandle<Widget> oldH = HoldWidget(oldRaw);
                if (oldH) PaintCacheAccess::MarkDirty(*oldH);
                if (oldH) oldH->OnMouseLeave();
            }
            if (!hitH) {
                m_impl->m_hover = nullptr;
                m_impl->syncAutoTooltip();
                if (prevHover || wasPressed) m_impl->frameAfterInput();
                return;
            }
            m_impl->m_hover = hitH.get();
            PaintCacheAccess::MarkDirty(*hitH);
            hitH->OnMouseEnter();
        }

        m_impl->syncAutoTooltip();

        Widget* targetRaw = m_impl->m_pressed ? m_impl->m_pressed : hitH.get();
        WidgetHandle<Widget> targetH = HoldWidget(targetRaw);

        // Convert the client point to the target's layout coordinate space (scroll offsets).
        float coordSX = 0.0f, coordSY = 0.0f;
        if (targetH) targetH->contentShift(coordSX, coordSY);
        e.x = x + coordSX;
        e.y = y + coordSY;

        if (targetH) {
            const Kit::Cursor want = targetH->isEnabled()
                ? targetH->cursorAt(e.x, e.y) : Kit::Cursor::Arrow;
            if (want != m_impl->m_cursor) {
                m_impl->m_cursor = want;
                if (m_impl->m_native) m_impl->m_native->SetMouseCursor(want);
            }
        } else if (m_impl->m_cursor != Kit::Cursor::Arrow) {
            m_impl->m_cursor = Kit::Cursor::Arrow;
            if (m_impl->m_native) m_impl->m_native->SetMouseCursor(Kit::Cursor::Arrow);
        }

        bool consumed = false;
        for (Widget* w = targetH ? targetH.get() : nullptr; w; ) {
            WidgetHandle<Widget> wh = HoldWidget(w);
            if (!wh) break;
            if (wh->runMouseFilters(*this, e)) return;
            if (!wh) break;
            if (wh->OnMouseMove(e) || e.accepted) {
                if (wh) PaintCacheAccess::MarkDirty(*wh);
                consumed = true;
                break;
            }
            w = wh ? wh->parent() : nullptr;
        }

        if (m_impl->m_hover != prevHover || m_impl->m_pressed || wasPressed || consumed)
            m_impl->frameAfterInput();
    }

    void Window::dispatchMousePress(float x, float y, MouseButton button, KeyboardModifiers mods) {
        m_impl->m_lastInputAt = std::chrono::steady_clock::now();
        m_impl->m_pointerX = x; m_impl->m_pointerY = y; m_impl->m_pointerInside = true;
        // Pointer input switches focus rings off again (keyboard modality ends).
        if (m_impl->m_focusRingVisible) {
            m_impl->m_focusRingVisible = false;
            RequestRedraw();
        }
        if (Inspector::IsEnabled()) {
            InspectorDetail::OnMousePress(*this, x, y, button, mods);
            m_impl->frameAfterInput();
            return;
        }
        if (m_impl->m_drag.active) return;

        OverlayHost::NotifyHostPressed(*this, x, y);
        MouseEvent e;
        e.type = EventType::MousePress;
        e.x = x; e.y = y;
        e.button = button;
        e.modifiers = mods;
        if (runMouseFilters(e)) return;

        Widget* hitRaw = hitTestTopmost(x, y);
        WidgetHandle<Widget> hitH = HoldWidget(hitRaw);

        // Capture pass runs top-down with client coordinates before the point is converted
        // to the hit widget's local space, so ancestors can observe presses consumed by a
        // descendant (e.g. a row host that is a Button).
        {
            auto capture = [&](auto&& self, WidgetHandle<Widget> w) -> bool {
                if (!w) return false;
                WidgetHandle<Widget> parentH = HoldWidget(w->parent());
                if (self(self, parentH)) return true;
                if (!w) return false;   // destroyed while capturing an ancestor
                const bool handled = w->OnMousePressCapture(e) || e.accepted;
                if (handled && w) PaintCacheAccess::MarkDirty(*w);
                return handled;
            };
            if (capture(capture, hitH)) return;
        }
        if (!hitH) return;
        hitRaw = hitH.get();
        if (!m_impl->isAliveInWindow(hitRaw)) return;

        {
            float sx = 0.0f, sy = 0.0f;
            if (hitH) hitH->contentShift(sx, sy);
            e.x = x + sx;
            e.y = y + sy;
        }

        {
            Widget* focusTarget = nullptr;
            for (Widget* w = hitH ? hitH.get() : nullptr; w; w = w->parent()) {
                if (w->isFocusTarget()) { focusTarget = w; break; }
            }
            WidgetHandle<Widget> ftH = HoldWidget(focusTarget);
            setFocusedWidget(ftH.get());
            if (!hitH) return;
            hitRaw = hitH.get();
            if (!m_impl->isAliveInWindow(hitRaw)) return;
        }

        for (Widget* w = hitH ? hitH.get() : nullptr; w; ) {
            WidgetHandle<Widget> wh = HoldWidget(w);
            if (!wh) return;
            if (wh->runMouseFilters(*this, e)) return;
            if (!wh) return;
            w = wh ? wh->parent() : nullptr;
        }
        if (!hitH) return;

        m_impl->m_pressed = hitH.get();
        m_impl->m_pressedButton = button;
        m_impl->m_pressX = x;
        m_impl->m_pressY = y;
        m_impl->m_pressValid = (hitH && button == MouseButton::Left);

        for (Widget* w = hitH ? hitH.get() : nullptr; w; ) {
            WidgetHandle<Widget> wh = HoldWidget(w);
            if (!wh) break;
            if (wh->OnMousePress(e) || e.accepted) {
                if (wh) PaintCacheAccess::MarkDirty(*wh);
                break;
            }
            w = wh ? wh->parent() : nullptr;
        }
    }

    void Window::dispatchMouseRelease(float x, float y, MouseButton button, KeyboardModifiers mods) {
        m_impl->m_lastInputAt = std::chrono::steady_clock::now();
        m_impl->m_pointerX = x; m_impl->m_pointerY = y; m_impl->m_pointerInside = true;
        if (Inspector::IsEnabled()) {
            InspectorDetail::OnMouseRelease(*this, x, y, button, mods);
            m_impl->frameAfterInput();
            return;
        }
        if (m_impl->m_drag.active) {
            if (button == MouseButton::Left) {
                updateWidgetDrag(x, y, mods);
                m_impl->m_pressed = nullptr;
                m_impl->m_pressedButton = MouseButton::None;
                m_impl->m_pressValid = false;
                finishWidgetDrag(false);
                m_impl->frameAfterInput();
            }
            return;
        }
        m_impl->m_pressValid = false;
        MouseEvent e;
        e.type = EventType::MouseRelease;
        e.x = x; e.y = y;
        e.button = button;
        e.modifiers = mods;

        if (runMouseFilters(e)) {
            m_impl->m_pressed = nullptr;
            m_impl->m_pressedButton = MouseButton::None;
            return;
        }

        Widget* targetRaw = m_impl->m_pressed;
        if (!targetRaw || m_impl->m_pressedButton != button)
            targetRaw = hitTestTopmost(x, y);
        WidgetHandle<Widget> targetH = HoldWidget(targetRaw);

        {
            auto capture = [&](auto&& self, WidgetHandle<Widget> w) -> bool {
                if (!w) return false;
                WidgetHandle<Widget> parentH = HoldWidget(w->parent());
                if (self(self, parentH)) return true;
                if (!w) return false;
                const bool handled = w->OnMouseReleaseCapture(e) || e.accepted;
                if (handled && w) PaintCacheAccess::MarkDirty(*w);
                return handled;
            };
            if (capture(capture, targetH)) {
                m_impl->m_pressed = nullptr;
                m_impl->m_pressedButton = MouseButton::None;
                return;
            }
        }
        if (!targetH) {
            m_impl->m_pressed = nullptr;
            m_impl->m_pressedButton = MouseButton::None;
            return;
        }

        {
            float sx = 0.0f, sy = 0.0f;
            targetH->contentShift(sx, sy);
            e.x = x + sx;
            e.y = y + sy;
        }

        m_impl->m_pressed = nullptr;
        m_impl->m_pressedButton = MouseButton::None;

        for (Widget* w = targetH ? targetH.get() : nullptr; w; ) {
            WidgetHandle<Widget> wh = HoldWidget(w);
            if (!wh) return;
            if (wh->runMouseFilters(*this, e)) return;
            if (!wh) return;
            w = wh ? wh->parent() : nullptr;
        }

        for (Widget* w = targetH ? targetH.get() : nullptr; w; ) {
            WidgetHandle<Widget> wh = HoldWidget(w);
            if (!wh) break;
            if (wh->OnMouseRelease(e) || e.accepted) {
                if (wh) PaintCacheAccess::MarkDirty(*wh);
                break;
            }
            w = wh ? wh->parent() : nullptr;
        }
    }

    void Window::dispatchMouseWheel(float x, float y, int wheelDelta, KeyboardModifiers mods) {
        m_impl->m_lastInputAt = std::chrono::steady_clock::now();
        m_impl->m_pointerX = x; m_impl->m_pointerY = y; m_impl->m_pointerInside = true;
        if (Inspector::IsEnabled()) {
            InspectorDetail::OnMouseWheel(*this, x, y, wheelDelta, mods);
            m_impl->frameAfterInput();
            return;
        }
        MouseEvent e;
        e.type = EventType::MouseWheel;
        e.x = x; e.y = y;
        e.wheelDelta = wheelDelta;
        e.modifiers = mods;
        if (runMouseFilters(e)) return;

        Widget* hitRaw = hitTestTopmost(x, y);
        WidgetHandle<Widget> hitH = HoldWidget(hitRaw);
        if (!hitH) return;

        {
            float sx = 0.0f, sy = 0.0f;
            hitH->contentShift(sx, sy);
            e.x = x + sx;
            e.y = y + sy;
        }

        bool consumed = false;
        for (Widget* w = hitH ? hitH.get() : nullptr; w; ) {
            WidgetHandle<Widget> wh = HoldWidget(w);
            if (!wh) break;
            if (wh->runMouseFilters(*this, e)) return;
            if (!wh) break;
            if (wh->OnMouseWheel(e) || e.accepted) {
                if (wh) PaintCacheAccess::MarkDirty(*wh);
                consumed = true;
                break;
            }
            w = wh ? wh->parent() : nullptr;
        }

        if (consumed)
            m_impl->frameAfterInput();
    }

    void Window::dispatchKey(EventType type, Key key, uint32_t virtualKey,
        uint32_t scanCode, bool isRepeat, KeyboardModifiers mods, char32_t ch) {
        m_impl->m_lastInputAt = std::chrono::steady_clock::now();
        // Any key interaction enables keyboard focus rings (focus-visible semantics).
        if (type == EventType::KeyPress || type == EventType::CharInput) {
            if (!m_impl->m_focusRingVisible) {
                m_impl->m_focusRingVisible = true;
                RequestRedraw();
            }
        }

        KeyEvent e;
        e.type = type;
        e.key = key;
        e.virtualKey = virtualKey;
        e.nativeScanCode = scanCode;
        e.isRepeat = isRepeat;
        e.modifiers = mods;
        e.character = ch;

        if (key != Key::None && key == m_impl->m_inspectorHotkey) {
            if (type == EventType::KeyPress) {
                if (!isRepeat) Inspector::Toggle();
                e.accept();
                return;
            }
            if (type == EventType::KeyRelease) {
                e.accept();
                return;
            }
        }

        if (type == EventType::KeyPress && key == Key::Escape && m_impl->m_drag.active) {
            finishWidgetDrag(true);
            m_impl->frameAfterInput();
            e.accept();
            return;
        }

        if (runKeyFilters(e)) return;

        Widget* focused = focusedWidget();
        WidgetHandle<Widget> focusedH = HoldWidget(focused);

        auto deliverKey = [&](Widget& w) -> bool {
            switch (type) {
            case EventType::KeyPress:   return w.OnKeyPress(e);
            case EventType::KeyRelease: return w.OnKeyRelease(e);
            case EventType::CharInput:  return w.OnCharInput(e);
            default: return false;
            }
        };

        if (type == EventType::KeyRelease) {
            Widget*& slot = m_impl->m_keyDownTarget[static_cast<uint32_t>(key) % kKeySlots];
            if (Widget* owner = slot) {
                slot = nullptr;
                WidgetHandle<Widget> ownerH = HoldWidget(owner);
                if (ownerH && m_impl->isAliveInWindow(ownerH.get())) {
                    for (Widget* w = ownerH ? ownerH.get() : nullptr; w; ) {
                        WidgetHandle<Widget> wh = HoldWidget(w);
                        if (!wh) break;
                        const bool consumed = deliverKey(*wh);
                        if (consumed && wh) PaintCacheAccess::MarkDirty(*wh);
                        if (consumed || e.accepted) return;
                        w = wh ? wh->parent() : nullptr;
                    }
                    return;
                }
            }
        }

        if (key == Key::Tab && (type == EventType::KeyPress || type == EventType::KeyRelease)) {
            if (type == EventType::KeyRelease) return;

            // Let the focused widget consume Tab first (multi-line editors insert
            // indentation); fall through to focus traversal only when it declines.
            if (focusedH) {
                for (Widget* w = focusedH ? focusedH.get() : nullptr; w; ) {
                    WidgetHandle<Widget> wh = HoldWidget(w);
                    if (!wh) break;
                    const bool consumed = wh->OnKeyPress(e);
                    if (consumed || e.accepted) {
                        if (!isRepeat && wh)
                            m_impl->m_keyDownTarget[static_cast<uint32_t>(key) % kKeySlots] = wh.get();
                        return;
                    }
                    w = wh ? wh->parent() : nullptr;
                }
            }

            std::vector<WidgetHandle<Widget>> order;
            auto collect = [&order](auto&& self, Widget* w) -> void {
                if (!w || !w->isVisible()) return;
                if (w->isFocusTarget()) order.push_back(HoldWidget(w));
                for (Widget* c : w->children()) self(self, c);
            };
            for (Widget* root : m_impl->m_widgets) collect(collect, root);

            if (!order.empty()) {
                const std::size_t n = order.size();
                const bool back = hasModifier(mods, KeyboardModifiers::Shift);

                std::size_t i = 0;
                bool found = false;
                if (focusedH) {
                    // 内部焦点子控件（如 EditableComboBox 的面内编辑器、非 Tab 目标）时，
                    // 沿父链找到它在焦点链中的归属控件，保证 Tab / Shift+Tab 从当前控件继续。
                    Widget* anchor = focusedH.get();
                    auto matches = [&](const WidgetHandle<Widget>& h) {
                        return h.get() == anchor;
                    };
                    auto it = std::find_if(order.begin(), order.end(), matches);
                    while (it == order.end() && anchor && anchor->parent()) {
                        anchor = anchor->parent();
                        it = std::find_if(order.begin(), order.end(), matches);
                    }
                    if (it != order.end()) {
                        i = static_cast<std::size_t>(it - order.begin());
                        found = true;
                    }
                }
                if (found)
                    i = back ? (i + n - 1) % n : (i + 1) % n;
                else
                    i = back ? (n - 1) : 0;
                Widget* pick = order[i] ? order[i].get() : nullptr;
                setFocusedWidget(pick);
                return;
            }
        }

        if (focusedH) {
            for (Widget* w = focusedH ? focusedH.get() : nullptr; w; ) {
                WidgetHandle<Widget> wh = HoldWidget(w);
                if (!wh) break;
                const bool consumed = deliverKey(*wh);
                if (consumed || e.accepted) {
                    if (type == EventType::KeyPress && !isRepeat && wh)
                        m_impl->m_keyDownTarget[static_cast<uint32_t>(key) % kKeySlots] = wh.get();
                    return;
                }
                w = wh ? wh->parent() : nullptr;
            }
            return;
        }

        if (type == EventType::CharInput) return;

        std::vector<WidgetHandle<Widget>> roots;
        roots.reserve(m_impl->m_widgets.size());
        for (Widget* root : m_impl->m_widgets)
            if (root) roots.push_back(HoldWidget(root));

        for (WidgetHandle<Widget>& rootH : roots) {
            if (!rootH) continue;
            if (!rootH->isVisible()) continue;

            bool filtered = false;
            for (Widget* w = rootH.get(); w; ) {
                WidgetHandle<Widget> wh = HoldWidget(w);
                if (!wh) { filtered = true; break; }
                if (wh->runKeyFilters(*this, e)) { filtered = true; break; }
                w = wh ? wh->parent() : nullptr;
            }
            if (filtered) continue;
            if (!rootH) continue;

            const bool consumed = deliverKey(*rootH);
            if (consumed && rootH) PaintCacheAccess::MarkDirty(*rootH);
            if (consumed || e.accepted) {
                if (type == EventType::KeyPress && !isRepeat && rootH)
                    m_impl->m_keyDownTarget[static_cast<uint32_t>(key) % kKeySlots] = rootH.get();
                return;
            }
        }
    }

    void Window::checkTreeMutationThread() const {
        if (!m_impl) return;
        if (std::this_thread::get_id() == m_impl->uiThread) return;

        static std::atomic<bool> warned{ false };
        if (!warned.exchange(true, std::memory_order_relaxed)) {
            ZEKIT_LOGE("widget",
                "widget tree modified from a non-UI thread (the widget tree may only be "
                "accessed by the thread that created the window); in Release this is a "
                "common source of heap-use-after-free");
        }
        assert(false && "Zekit: widget tree modified from a non-UI thread "
                        "(the widget tree may only be accessed by the thread that created the window)");
    }

    bool Window::hostUnavailable() const {
        if (!m_impl) return true;
        if (m_impl->m_destroying || m_impl->m_programmaticClose) return true;
        if (m_impl->m_emulated && m_impl->m_emulatedClosed) return true;
        return IsClosed();
    }

    bool Window::rejectAttachWhenClosed(const char* what, const std::type_info& childType) {
        if (!hostUnavailable()) return false;
        if (m_impl) {
            if (m_impl->m_closedAttachWarned) return true;
            m_impl->m_closedAttachWarned = true;
        }
        const std::string childName = Defense::Demangle(childType);
        ZEKIT_LOGE("widget",
            "DEF_LIFETIME %s rejected: target=Kit::Window is closed or destroying, child=%s; "
            "widget tree left unchanged",
            what ? what : "AddWidget", childName.c_str());
        return true;
    }

    bool Window::validateTopLevelIncoming(const Widget& child) {
        if (child.movedFrom_) {
            Widget::reportTreeViolationForWindow("moved-from", child);
            return false;
        }
        // Fast path: m_widgets only holds widgets adoptTop already stamped with
        // owner_ == this, and parent_ is null for every top-level widget. A widget
        // with neither parent nor owner cannot be listed there, so skip the linear
        // duplicate scan; repeated AddWidget stays O(1) instead of O(n) per add.
        if (child.owner_ == nullptr && child.parent_ == nullptr) return true;
        if (m_impl && m_impl->m_emulated && child.parent_ == m_impl->m_emulated) {
            Widget::reportTreeViolationForWindow("duplicate", child);
            return false;
        }
        if (m_impl && std::find(m_impl->m_widgets.begin(), m_impl->m_widgets.end(), &child)
            != m_impl->m_widgets.end()) {
            Widget::reportTreeViolationForWindow("duplicate", child);
            return false;
        }
        if (child.owner_ == this) {
            Widget::reportTreeViolationForWindow("duplicate", child);
            return false;
        }
        if (child.parent_ != nullptr) {
            Widget::reportTreeViolationForWindow("existing-parent", child);
            return false;
        }
        if (child.owner_ != nullptr || child.window() != nullptr) {
            Widget::reportTreeViolationForWindow("attached-to-window", child);
            return false;
        }
        return true;
    }

    void Window::adoptTop(std::unique_ptr<Widget> p) {
        checkTreeMutationThread();
        Widget& ref = *p;

        if (m_impl->m_emulated) {
            ref.parent_ = m_impl->m_emulated;
            if (m_impl->m_parentImpl && m_impl->m_parentImpl->m_ownerWindow)
                ref.setOwner(m_impl->m_parentImpl->m_ownerWindow);
            m_impl->m_emulated->children_.push_back(&ref);
            m_impl->m_emulated->owned_.push_back(std::move(p));
            ref.ownedSlot_ = m_impl->m_emulated->owned_.size() - 1;
            ref.refreshTreeCaches();
            applyThemeToPristine(ref);
            ref.AutoSize();
            primeChildDisplay();
            requestFrameOnly(&ref);
            return;
        }

        ref.setOwner(this);
        m_impl->m_widgets.push_back(&ref);
        m_impl->m_owned.push_back(std::move(p));
        ref.refreshTreeCaches();
        BumpHitIndexEpoch();

        applyThemeToPristine(ref);

        if (!m_impl->m_acceptFileDrop) {
            bool anyDrop = false;
            ref.VisitTree([&anyDrop](Widget& w, int) {
                if (w.acceptsFileDrop()) anyDrop = true;
            });
            if (anyDrop) SetAcceptFileDrop(true);
        }

        ref.AutoSize();

        primeChildDisplay();
        // 顶层控件新增必须请求一帧，避免静止帧早退漏掉控件树结构变化。
        requestFrameOnly(&ref);
    }

    void Window::primeChildDisplay() {
        if (!m_impl || !m_impl->m_isChild) return;
        if (m_impl->m_childDisplayPrimed) return;
        if (m_impl->m_userHidden) return;
        m_impl->m_childDisplayPrimed = true;
        Show();
    }

    void Window::RemoveWidget(Widget& widget) {
        checkTreeMutationThread();
        if (m_impl->m_emulated) {
            m_impl->m_emulated->RemoveWidget(widget);
            return;
        }
        DetachSubtree(widget);
        // 顶层控件脱离窗口时，把整棵子树的待触发布局回调从本窗口队列摘除，
        // 避免控件随后被销毁后队列留下悬垂指针（A 从父容器 detach 的路径由
        // Widget::RemoveWidget/ClearChildren/releaseChild 同步处理）。
        {
            std::vector<Widget*> stack;
            stack.push_back(&widget);
            while (!stack.empty()) {
                Widget* w = stack.back();
                stack.pop_back();
                if (!w) continue;
                if (auto* lb = dynamic_cast<LayoutBase*>(w))
                    removeLayoutChanged(*lb);
                for (Widget* c : w->children()) {
                    if (c) stack.push_back(c);
                }
            }
        }
        auto& v = m_impl->m_widgets;
        v.erase(std::remove(v.begin(), v.end(), &widget), v.end());
        if (widget.owner_ == this) widget.setOwner(nullptr);
        widget.refreshTreeCaches();
        BumpHitIndexEpoch();
        // 顶层控件移除必须请求一帧，避免静止帧早退漏掉控件树结构变化。
        requestFrameOnly(&widget);
    }

    void Window::DetachWidget(const Widget& widget) {
        if (!m_impl) return;
        if (Inspector::IsEnabled()) InspectorDetail::OnWidgetDetached(*this, &widget);
        const Widget* p = &widget;
        if (m_impl->m_hover == p) m_impl->m_hover = nullptr;
        if (m_impl->m_pressed == p) {
            m_impl->m_pressed = nullptr;
            m_impl->m_pressedButton = MouseButton::None;
            m_impl->m_pressValid = false;
        }
        if (m_impl->m_tipTarget == p) m_impl->m_tipTarget = nullptr;
        if (m_impl->m_autoTooltip == p) m_impl->m_autoTooltip = nullptr;
        if (m_impl->m_touchTarget == p) m_impl->m_touchTarget = nullptr;
        if (m_impl->m_fileDropWidget == p) m_impl->m_fileDropWidget = nullptr;
        if (m_impl->m_dropCand == p) m_impl->m_dropCand = nullptr;
        if (m_impl->m_dragCallbackWidget == p) m_impl->m_dragCallbackWidget = nullptr;
        {
            const bool touched = (m_impl->m_drag.source == p || m_impl->m_drag.target == p);
            if (m_impl->m_drag.source == p) m_impl->m_drag.source = nullptr;
            if (m_impl->m_drag.target == p) m_impl->m_drag.target = nullptr;
            if (touched && m_impl->m_drag.active) abortWidgetDragSilently();
        }
        if (m_impl->m_canvasRoot == p) m_impl->m_canvasRoot = nullptr;
        if (m_impl->m_paintingWidget.load(std::memory_order_relaxed) == p)
            m_impl->m_paintingWidget.store(nullptr, std::memory_order_relaxed);
        for (Widget*& slot : m_impl->m_keyDownTarget)
            if (slot == p) slot = nullptr;
        if (m_impl->m_focused) {
            for (Widget* f = m_impl->m_focused; f; f = f->parent()) {
                if (f == p) { setFocusedWidget(nullptr); break; }
            }
        }
        // Drop any state observer owned by this widget (it is being detached / destroyed).
        auto& slots = m_impl->m_stateSlots;
        slots.erase(std::remove_if(slots.begin(), slots.end(),
            [p](const auto& s) { return s.owner == p; }), slots.end());
    }

    void Window::DetachSubtree(const Widget& root) {
        if (!m_impl) return;
        if (Inspector::IsEnabled()) InspectorDetail::OnSubtreeDetaching(*this, root);
        auto inSubtree = [&](const Widget* w) {
            if (!w) return false;
            for (const Widget* p = w; p; p = p->parent())
                if (p == &root) return true;
            return false;
        };
        if (m_impl->m_hover && inSubtree(m_impl->m_hover)) m_impl->m_hover = nullptr;
        if (m_impl->m_pressed && inSubtree(m_impl->m_pressed)) {
            m_impl->m_pressed = nullptr;
            m_impl->m_pressedButton = MouseButton::None;
            m_impl->m_pressValid = false;
        }
        if (m_impl->m_tipTarget && inSubtree(m_impl->m_tipTarget)) m_impl->m_tipTarget = nullptr;
        if (m_impl->m_autoTooltip && inSubtree(m_impl->m_autoTooltip)) m_impl->m_autoTooltip = nullptr;
        if (m_impl->m_touchTarget && inSubtree(m_impl->m_touchTarget)) m_impl->m_touchTarget = nullptr;
        if (m_impl->m_fileDropWidget && inSubtree(m_impl->m_fileDropWidget)) m_impl->m_fileDropWidget = nullptr;
        if (m_impl->m_dropCand && inSubtree(m_impl->m_dropCand)) m_impl->m_dropCand = nullptr;
        if (m_impl->m_dragCallbackWidget && inSubtree(m_impl->m_dragCallbackWidget))
            m_impl->m_dragCallbackWidget = nullptr;
        {
            const bool srcIn = m_impl->m_drag.source && inSubtree(m_impl->m_drag.source);
            const bool tgtIn = m_impl->m_drag.target && inSubtree(m_impl->m_drag.target);
            if (srcIn) m_impl->m_drag.source = nullptr;
            if (tgtIn) m_impl->m_drag.target = nullptr;
            if ((srcIn || tgtIn) && m_impl->m_drag.active) abortWidgetDragSilently();
        }
        if (m_impl->m_canvasRoot && inSubtree(m_impl->m_canvasRoot)) m_impl->m_canvasRoot = nullptr;
        if (m_impl->m_paintingWidget.load(std::memory_order_relaxed)
            && inSubtree(m_impl->m_paintingWidget.load(std::memory_order_relaxed)))
            m_impl->m_paintingWidget.store(nullptr, std::memory_order_relaxed);
        for (Widget*& slot : m_impl->m_keyDownTarget)
            if (slot && inSubtree(slot)) slot = nullptr;
        auto& slots = m_impl->m_stateSlots;
        slots.erase(std::remove_if(slots.begin(), slots.end(),
            [&](const auto& s) { return inSubtree(s.owner); }), slots.end());
        if (m_impl->m_focused && inSubtree(m_impl->m_focused)) setFocusedWidget(nullptr);
    }

    void Window::destroyTop(Widget& w) {
        RemoveWidget(w);

        auto& owned = m_impl->m_owned;
        for (auto it = owned.begin(); it != owned.end(); ++it) {
            if (it->get() == &w) {
                owned.erase(it);
                return;
            }
        }
    }

    Widget* Window::findTopByName(const std::string& name) {
        if (name.empty() || !m_impl) return nullptr;
        if (m_impl->m_emulated) return m_impl->m_emulated->FindWidget<Widget>(name);
        for (Widget* w : m_impl->m_widgets) {
            if (w && w->hasObjectName(name)) return w;
        }
        return nullptr;
    }

    void Window::forEachTopImpl(void (*fn)(Widget&, void*), void* ctx) {
        if (!m_impl || !fn) return;
        if (m_impl->m_emulated) {
            for (Widget* w : m_impl->m_emulated->children_) {
                if (w) fn(*w, ctx);
            }
            return;
        }
        for (Widget* w : m_impl->m_widgets) {
            if (w) fn(*w, ctx);
        }
    }

    void Window::setFocusedWidget(Widget* w) {
        if (!m_impl) return;
        if (m_impl->m_focused == w) return;
        WidgetHandle<Widget> newH;
        if (w) {
            newH = HoldWidget(w);
            const char* reason = nullptr;
            if (!newH) reason = "destroyed";
            else if (w->isMovedFrom()) reason = "moved-from";
            else if (!w->isVisible()) reason = "invisible";
            else if (!m_impl->isAliveInWindow(w) && !m_impl->isInEmulatedTree(w)
                     && w->window() != this)
                reason = "detached";
            if (reason) {
                if (newH) {
                    const std::string type = Defense::Demangle(typeid(*w));
                    if (Defense::LogOnce(std::string("focus:") + reason + ":" + type)) {
                        ZEKIT_LOGD("widget",
                            "DEF_FOCUS ignored setFocusedWidget(%s): %s widgets cannot take focus",
                            type.c_str(), reason);
                    }
                } else if (Defense::LogOnce(std::string("focus:") + reason)) {
                    ZEKIT_LOGD("widget",
                        "DEF_FOCUS ignored setFocusedWidget: %s widgets cannot take focus",
                        reason);
                }
                return;
            }
        }
        // Moving focus directly between two IME-capable widgets keeps the platform
        // IME enabled, so the platform would otherwise retain an in-flight composition.
        // Cancel/reset it first (syncPlatformIme below re-enables for the new widget).
        if (Widget* old = m_impl->m_focused) {
            if (newH && old != w && old->wantsIme() && newH->wantsIme()
                && !m_impl->m_emulated && m_impl->m_native) {
                m_impl->m_native->SetImeEnabled(false);
            }
            WidgetHandle<Widget> oldH = HoldWidget(old);
            if (oldH) oldH->setFocused(false);
            else m_impl->m_focused = nullptr;
        }
        if (w && !newH) {
            // The old focused widget's OnFocusOut destroyed the requested new target.
            m_impl->m_focused = nullptr;
            syncPlatformIme();
            if (!IsClosed()) RequestRedraw();
            return;
        }
        m_impl->m_focused = newH ? newH.get() : nullptr;
        if (newH) newH->setFocused(true);

        // Focus changed: enable the platform IME only when the new focused widget
        // is editable and has not opted out via SetImeEnabled(false).
        syncPlatformIme();

        if (IsClosed()) return;
        RequestRedraw();

        if (Supports(Capability::InputOnScreenKeyboard)) {
            WidgetHandle<Widget> liveFocus = HoldWidget(m_impl->m_focused);
            if (m_impl->m_native)
                m_impl->m_native->ShowSoftKeyboard(liveFocus && liveFocus->WantsSoftKeyboard());
        }
    }

    Widget* Window::focusedWidget() const {
        Widget* f = m_impl->m_focused;
        if (!f) return nullptr;
        WidgetHandle<Widget> fh = HoldWidget(f);
        if (!fh) {
            m_impl->m_focused = nullptr;
            return nullptr;
        }
        for (Widget* w = fh.get(); w; w = w->parent()) {
            if (!w->parent()) {
                const auto& v = m_impl->m_widgets;
                if (std::find(v.begin(), v.end(), w) != v.end()) return fh.get();
                break;
            }
        }
        m_impl->m_focused = nullptr;
        return nullptr;
    }

    bool Window::focusRingVisible() const {
        return m_impl && m_impl->m_focusRingVisible;
    }

    void Window::SetTheme(const Theme& theme) {
        if (!m_impl) return;

        m_impl->m_baseTheme = theme;
        m_impl->m_userTheme = true;

        m_impl->m_dark = Themes::Luminance(theme.bg) < 0.5f;
        m_impl->applyTheme(theme);

        RequestRedraw();

        applyTitleBarDarkMode();

        for (Widget* w : m_impl->m_widgets)
            if (w) applyThemeToAll(*w);

        m_impl->propagateThemeToDependents();
        m_impl->frameAfterInput();
    }

    const Theme& Window::theme() const {
        static const Theme kFallback = Themes::Light();
        return m_impl ? m_impl->m_theme : kFallback;
    }

    bool Window::SetThemeByName(const std::string& name) {
        if (!Themes::Has(name)) return false;
        SetTheme(Themes::Get(name));
        return true;
    }

    void Window::applyThemeToAll(Widget& w) {
        w.ApplyTheme(m_impl->themeFor(w));
        Detail::ApplyGlobalGeometry(w);
        for (Widget* c : w.children())
            if (c) applyThemeToAll(*c);
    }

    void Window::applyThemeToPristine(Widget& w) {
        // Merge-safe widgets (rethemeMergesUserStyle) get re-themed even when
        // the user styled them: ApplyTheme restores user-set fields and lets
        // the rest follow the theme, so stale construction-time (light) state
        // colors no longer survive a dark-theme injection. Everything else
        // keeps the legacy skip.
        if (!w.hasCustomStyle() || w.rethemeMergesUserStyle()) {
            w.ApplyTheme(m_impl->themeFor(w));
            Detail::ApplyGlobalGeometry(w);
        }
        for (Widget* c : w.children())
            if (c) applyThemeToPristine(*c);
    }

    void Window::RefreshGlobalStyles() {
        if (!m_impl) return;

        // Rebuild every augmented copy from the plain theme (not from the old
        // augmented one): an override that was Reset must disappear, which
        // only holds if we start from m_theme again.
        m_impl->m_themeGlobal = m_impl->m_theme;
        Detail::ApplyGlobalStyles(m_impl->m_themeGlobal);

        m_impl->m_themeByTag.clear();
        for (std::type_index tag : Detail::GlobalStyleTable::Instance().Tags()) {
            Theme named = m_impl->m_theme;
            Detail::ApplyGlobalStyles(named, tag);
            m_impl->m_themeByTag.emplace(tag, std::move(named));
        }

        ++m_impl->m_themeEpoch;
        // L1：全局样式/主题再注入可能改变字体等测量输入 → hint 缓存失效
        BumpLayoutEpoch();
        BumpMeasureEpoch();

        for (Widget* w : m_impl->m_widgets)
            if (w) applyThemeToAll(*w);

        m_impl->propagateThemeToDependents();
        m_impl->frameAfterInput();
        RequestRedraw();
    }

    void Window::RefreshWidgetStyle(Widget& root) {
        if (!m_impl) return;

        // The per-instance switches only change which theme copy (and which
        // geometry entries) one subtree sees, so re-injecting that subtree is
        // enough; the epoch bump keeps the paint cache from serving the
        // pre-switch frame.
        ++m_impl->m_themeEpoch;
        // L1：子树样式再注入可能改变字体等测量输入 → hint 缓存失效
        BumpLayoutEpoch();
        BumpMeasureEpoch();
        applyThemeToAll(root);

        m_impl->frameAfterInput();
        RequestRedraw();
    }

    bool Window::SystemPrefersDarkMode() { return Plat::SystemPrefersDark(); }

    bool Window::isFollowingSystemDarkMode() const { return m_impl && m_impl->m_followSystem; }
    bool Window::isDarkMode() const { return m_impl && m_impl->m_dark; }

    void* Window::hwnd() const { return m_impl ? m_impl->m_nativeHandle : nullptr; }
    bool  Window::isWindowActive() const {
        if (!m_impl) return false;
        if (m_impl->m_emulated && m_impl->m_parentImpl && m_impl->m_parentImpl->m_ownerWindow)
            return m_impl->m_parentImpl->m_ownerWindow->isWindowActive();
        return m_impl->m_native && m_impl->m_native->IsActive();
    }

    void Window::reportImeSpot(float x, float lineTop, float lineBottom) {
        if (!m_impl) return;
        if (m_impl->m_emulated) {
            if (m_impl->m_parentImpl && m_impl->m_parentImpl->m_ownerWindow) {
                m_impl->m_parentImpl->m_ownerWindow->reportImeSpot(x, lineTop, lineBottom);
            }
            return;
        }
        if (!m_impl->m_native) return;
        // Boundary guard: a focused caret can sit outside the viewport (scrolled
        // away / clipped). Clamp the reported line box into the client area so the
        // IME candidate window stays attached to the window instead of off-screen.
        int cw = 0, ch = 0;
        m_impl->m_native->GetClientSize(cw, ch);
        if (cw > 0 && ch > 0) {
            x = std::clamp(x, 0.0f, static_cast<float>(cw));
            lineTop = std::clamp(lineTop, 0.0f, static_cast<float>(ch));
            lineBottom = std::clamp(lineBottom, 0.0f, static_cast<float>(ch));
            if (lineBottom < lineTop) lineBottom = lineTop;
        }
        m_impl->m_native->SetImeSpot(x, lineTop, lineBottom);
    }

    void Window::syncPlatformIme() {
        if (!m_impl || !m_impl->m_native) return;
        Widget* f = m_impl->m_focused;
        const bool on = f && f->wantsIme();
        m_impl->m_native->SetImeEnabled(on);
    }

    std::string Window::GetClipboardText() const {
        if (!m_impl || !m_impl->m_native) return std::string();
        return m_impl->m_native->GetClipboardText();
    }

    void Window::SetClipboardText(const std::string& utf8) {
        if (!m_impl || !m_impl->m_native) return;
        m_impl->m_native->SetClipboardText(utf8);
    }

    std::string Widget::GetClipboardText() const {
        Window* w = window();
        return w ? w->GetClipboardText() : std::string();
    }

    void Widget::SetClipboardText(const std::string& utf8) {
        Window* w = window();
        if (w) w->SetClipboardText(utf8);
    }

    void Window::applyTitleBarDarkMode() {
        if (!m_impl) return;
        m_impl->m_native->SetDarkTitleBar(m_impl->m_dark);
    }

    void Window::refreshDarkModeFromSystem() {
        if (!m_impl) return;
        if (!m_impl->m_followSystem) return;

        const bool dark = Plat::SystemPrefersDark();
        // With no app theme override, re-read the whole system appearance:
        // the accent / neutral palette can change without the polarity bit
        // flipping, so force re-injection instead of returning early.
        m_impl->applyDarkMode(dark, /*force=*/!m_impl->m_userTheme);
        m_impl->frameAfterInput();
    }

    void Window::SetFollowSystemDarkMode(bool follow) {
        if (!m_impl) return;
        m_impl->m_followSystem = follow;
        if (!follow) return;

        m_impl->applyDarkMode(Plat::SystemPrefersDark(), true);
        m_impl->frameAfterInput();
    }

    void Window::SetDarkMode(bool dark) {
        if (!m_impl) return;

        m_impl->m_followSystem = false;
        m_impl->applyDarkMode(dark, true);
        m_impl->frameAfterInput();
    }

    // =====================================================================
    //  Live-window registry for global style overrides (ZeGlobalStyle.h)
    // =====================================================================
    //  Kit::style<Button>.Set(...) is process-wide, so the table has to reach
    //  every existing window, not just "the next one created". Windows register
    //  themselves in their constructors and unregister in the destructor; the
    //  list is guarded by a mutex because the table may be mutated from a
    //  worker thread while the UI thread is creating a window.
    //
    //  Window is non-copyable and non-movable (Zekit.h), so the stored pointer
    //  stays valid for the whole lifetime -- no weak-handle machinery needed.
    namespace Detail {

        namespace {
            std::mutex            g_liveWindowMutex;
            std::vector<Window*>  g_liveWindows;

            void RegisterLiveWindow(Window* w) {
                if (!w) return;
                std::lock_guard<std::mutex> lock(g_liveWindowMutex);
                if (std::find(g_liveWindows.begin(), g_liveWindows.end(), w) == g_liveWindows.end())
                    g_liveWindows.push_back(w);
            }

            void UnregisterLiveWindow(Window* w) {
                std::lock_guard<std::mutex> lock(g_liveWindowMutex);
                g_liveWindows.erase(std::remove(g_liveWindows.begin(), g_liveWindows.end(), w),
                                    g_liveWindows.end());
            }
        } // namespace

        void NotifyGlobalStyleChanged() {
            // Snapshot first, then release the lock: RefreshGlobalStyles runs
            // user-visible work (layout / redraw) and must never hold a lock
            // that a concurrent window destruction needs.
            std::vector<Window*> snapshot;
            {
                std::lock_guard<std::mutex> lock(g_liveWindowMutex);
                snapshot = g_liveWindows;
            }
            for (Window* w : snapshot)
                if (w) w->RefreshGlobalStyles();
        }

        void RequestRedrawAllLiveWindows() {
            std::vector<Window*> snapshot;
            {
                std::lock_guard<std::mutex> lock(g_liveWindowMutex);
                snapshot = g_liveWindows;
            }
            for (Window* w : snapshot)
                if (w && !w->IsClosed()) w->RequestRedraw();
        }

    } // namespace Detail

    namespace InspectorDetail {
        void RequestRedrawAllWindows() {
            Detail::RequestRedrawAllLiveWindows();
        }
    } // namespace InspectorDetail

    Window::Window()
        :m_impl(std::make_unique<Impl>()) {
        m_impl->m_ownerWindow = this;
        Detail::RegisterLiveWindow(this);
        AnimRuntime::RegisterWindow(this, [this]() {
            if (!m_impl || !m_impl->m_native || m_impl->m_native->IsClosed()) return;
            requestFrameOnly(nullptr);
        });

        m_impl->m_native = std::unique_ptr<Plat::IWindow>(Plat::CreateNativeWindow());

        Plat::WindowDesc desc;
        desc.title = "";
        desc.centered = true;

        if (!m_impl->m_native->Create(desc, *m_impl)) {
            return;
        }

        m_impl->m_nativeHandle = m_impl->m_native->NativeHandle();

        m_impl->m_fontRenderer.SetScale(m_impl->m_native->RenderScale());

        m_impl->m_fullscreen = m_impl->m_native->StartsImmersive();

        m_impl->m_countsAsLive = true;
        ++LiveWindowCount();

        m_impl->m_countsAsAnchor = true;
        ++AnchorWindowCount();

        m_impl->m_dark = m_impl->m_followSystem ? Plat::SystemPrefersDark() : m_impl->m_dark;
        m_impl->applyTheme(m_impl->themeForPolarity(m_impl->m_dark));
        m_impl->publishCrashSummary();

    }

    Window::Window(const GadgetDesc& desc)
        : m_impl(std::make_unique<Impl>()) {
        m_impl->m_ownerWindow = this;
        Detail::RegisterLiveWindow(this);
        AnimRuntime::RegisterWindow(this, [this]() {
            if (!m_impl || !m_impl->m_native || m_impl->m_native->IsClosed()) return;
            requestFrameOnly(nullptr);
        });

#if ZEKIT_HAS_COMPOSITION_API
        m_impl->m_api = Rhi::Api::D3D12;
#endif
        m_impl->m_clearAlpha = 0.0f;

        m_impl->m_native = std::unique_ptr<Plat::IWindow>(Plat::CreateNativeWindow());

        Plat::WindowDesc wd;
        wd.title = "";
        wd.width  = ClampWindowDimension(desc.width);
        wd.height = ClampWindowDimension(desc.height);
        wd.frameless = true;
        wd.perPixelTransparent = true;
        wd.centered = false;
        wd.x = desc.x;
        wd.y = desc.y;

        if (!m_impl->m_native->Create(wd, *m_impl)) return;

        m_impl->m_nativeHandle = m_impl->m_native->NativeHandle();
        m_impl->m_gadget = true;
        m_impl->m_fontRenderer.SetScale(m_impl->m_native->RenderScale());
        m_impl->m_fullscreen = false;

        if (!desc.topmost) m_impl->m_native->SetTopmost(false);

        m_impl->m_countsAsLive = true;
        ++LiveWindowCount();

        if (desc.keepsAppAlive) {
            m_impl->m_countsAsAnchor = true;
            ++AnchorWindowCount();
        }

        m_impl->m_dark = m_impl->m_followSystem ? Plat::SystemPrefersDark() : m_impl->m_dark;
        m_impl->applyTheme(m_impl->themeForPolarity(m_impl->m_dark));
        m_impl->publishCrashSummary();
    }

    bool Window::IsGadget() const {
        return m_impl && m_impl->m_gadget;
    }

    bool Window::IsPerPixelTransparent() const {
        if (!m_impl || !m_impl->m_renderBackend) return false;
        return m_impl->m_renderBackend->IsPerPixelTransparent();
    }

    Window::Window(Window& parent, int x, int y, int width, int height, ChildKind kind,
                   bool borderlessAtBirth)
        : Window(parent, x, y, width, height, kind, borderlessAtBirth,
                 true) {}

    Window::Window(Window& parent, int x, int y, int width, int height, ChildKind kind,
                   bool borderlessAtBirth, bool systemShadow)
        : m_impl(std::make_unique<Impl>()) {
        m_impl->m_ownerWindow = this;
        Detail::RegisterLiveWindow(this);
        AnimRuntime::RegisterWindow(this, [this]() {
            if (!m_impl || !m_impl->m_native || m_impl->m_native->IsClosed()) return;
            requestFrameOnly(nullptr);
        });
        m_impl->m_isChild = true;
        m_impl->m_parentImpl = parent.m_impl.get();

        const bool overlayAtBirth = (kind == ChildKind::Overlay);
        if (overlayAtBirth) m_impl->m_clearAlpha = 0.0f;

        m_impl->m_parentImpl->registerDependent(m_impl.get());

        const bool autoPos = (x == kAutoGeometry && y == kAutoGeometry);
        ResolveChildGeometry(parent, x, y, width, height);
        width = ClampWindowDimension(width);
        height = ClampWindowDimension(height);

        const bool forceSoft = [] {
            const char* v = std::getenv("ZEKIT_FORCE_SOFT_SUBWINDOW");
            return v && *v != '0' && *v != '\0';
        }();
        const bool nativeChildOk = !forceSoft
            && parent.m_impl->m_native != nullptr
            && Has(parent.m_impl->m_native->Capabilities(), Capability::ChildWindow)
            && parent.m_impl->NativeHandle() != nullptr;

        if (!nativeChildOk) {
            m_impl->createEmulatedChild(parent, x, y, width, height);
            if (autoPos) CenterInHost();
            return;
        }

        void* parentHandle = parent.m_impl->NativeHandle();
        m_impl->m_native = std::unique_ptr<Plat::IWindow>(Plat::CreateNativeWindow());

        const bool owned = (kind == ChildKind::Owned);
        const bool overlay = (kind == ChildKind::Overlay);
        const bool popup = (kind == ChildKind::Popup) || overlay;
        const bool freed = (kind == ChildKind::Free);

        Plat::WindowDesc desc;
        desc.parent    = parentHandle;
        desc.x         = x;
        desc.y         = y;
        desc.width     = width;
        desc.height    = height;
        desc.centered  = false;
        desc.relation  = popup ? Plat::Relation::Popup
                       : owned ? Plat::Relation::Owned
                       : freed ? Plat::Relation::Free
                               : Plat::Relation::Child;

#if ZEKIT_HAS_COMPOSITION_API
        desc.perPixelTransparent = overlay && (m_impl->m_api == Rhi::Api::D3D12);
#else
        desc.perPixelTransparent = overlay || popup;
#endif
        desc.systemShadow = systemShadow;

        if (!m_impl->m_native->Create(desc, *m_impl)) {
            return;
        }

        m_impl->m_nativeHandle = m_impl->m_native->NativeHandle();

        m_impl->m_fontRenderer.SetScale(m_impl->m_native->RenderScale());

        m_impl->m_fontRenderer.Init();

        m_impl->m_fullscreen = false;

        if (borderlessAtBirth && (owned || freed)) {
            m_impl->m_native->SetBorderless(true);
            SetSize(width, height);
        }

        if (autoPos) CenterInHost();

        // Owned windows map with their parent and are shown immediately. Popups
        // and overlays are NOT shown here: their owner sets the final size and
        // anchor first and calls Show() itself. Showing at construction time
        // would map the surface with the placeholder geometry it was built from
        // (16x16), and on Wayland the popup's positioner is snapshotted at that
        // very moment -- there is no second chance to correct it before the
        // first frame.
        if (owned) m_impl->m_native->Show();

        m_impl->m_userHidden = false;

        m_impl->m_followSystem = false;
        m_impl->m_dark = parent.m_impl->m_dark;
        m_impl->m_userTheme = false;
        m_impl->applyTheme(parent.m_impl->m_theme);

        m_impl->m_api = parent.m_impl->m_api;
        m_impl->m_gpu = parent.m_impl->m_gpu;
        m_impl->publishCrashSummary();

    }

    Window::Window(Window& parent, int x, int y, ChildKind kind)
        : Window(parent, x, y, 0, 0, kind) {}

    Window::Window(Window& parent, ChildKind kind)
        : Window(parent, kAutoGeometry, kAutoGeometry, 0, 0, kind) {}

    bool Window::IsChildWindow() const {
        return m_impl && m_impl->m_isChild;
    }

    void Window::SetInheritOnParentClose(bool on) {
        if (!m_impl) return;
        m_impl->m_inheritOnParentClose = on;
    }

    bool Window::inheritOnParentClose() const {
        return m_impl && m_impl->m_inheritOnParentClose;
    }

    bool Window::IsInherited() const {
        return m_impl && m_impl->m_inherited;
    }

    void Window::SetOnInherited(std::function<void(Window&)> cb) {
        if (!m_impl) return;
        m_impl->m_onInherited = std::move(cb);
    }

    Window& Window::CreateChildWindow(int x, int y, int width, int height,
                                      ChildKind kind, bool borderlessAtBirth) {
        auto child = std::make_unique<Window>(*this, x, y, width, height, kind,
                                              borderlessAtBirth);
        Window& ref = *child;
        m_impl->m_childWindows.push_back(std::move(child));
        return ref;
    }

    Window& Window::CreateChildWindow(int x, int y, ChildKind kind) {
        return CreateChildWindow(x, y, 0, 0, kind);
    }

    Window& Window::CreateChildWindow(ChildKind kind) {
        return CreateChildWindow(kAutoGeometry, kAutoGeometry, 0, 0, kind);
    }

    void Window::DestroyChildWindow(Window& child) {
        if (!m_impl) return;
        auto& table = m_impl->m_childWindows;
        for (auto it = table.begin(); it != table.end(); ++it) {
            if (it->get() == &child) {
                table.erase(it);
                return;
            }
        }
    }

    int Window::DestroyClosedChildWindows() {
        if (!m_impl) return 0;
        auto& table = m_impl->m_childWindows;
        int n = 0;
        for (auto it = table.begin(); it != table.end(); ) {
            if ((*it) && (*it)->IsClosed()) {
                it = table.erase(it);
                ++n;
            } else {
                ++it;
            }
        }
        return n;
    }

    int Window::childWindowCount() const {
        return m_impl ? static_cast<int>(m_impl->m_childWindows.size()) : 0;
    }

    bool WindowAccess::IsInFrame(const Window& w) {
        return w.m_impl && w.m_impl->m_inFrame;
    }

    void Window::Show() {
        if (IsClosed()) return;

        m_impl->m_userHidden = false;

        if (m_impl->m_emulated) { m_impl->m_emulated->Open(); return; }

        const bool trace = Plat::TraceLifecycle();
        const auto tShow = std::chrono::steady_clock::now();
        const auto msSince = [](std::chrono::steady_clock::time_point t) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t).count();
            };
        m_impl->m_fontRenderer.Init();
        if (trace)
            ZEKIT_LOGD("window", "Show step 1: font faces (FreeType) %lldms",
                static_cast<long long>(msSince(tShow)));

        if (!m_impl->m_renderEnabled) {
            m_impl->m_native->Show();
            if (m_impl->m_isChild) RequestRedraw();
            if (trace)
                ZEKIT_LOGD("window",
                    "render ownership handed to external renderer: skipping backend creation");
            return;
        }

        m_impl->preheatBackend();

        const bool preHeat = m_impl->m_native->CanPrepareRendererBeforeShow();

        bool backendReady = false;
        if (preHeat) backendReady = m_impl->ensureBackend();

        const auto tMap = std::chrono::steady_clock::now();
        m_impl->m_native->Show();
        if (trace)
            ZEKIT_LOGD("window", "Show step 3: mapped (platform layer) %lldms",
                static_cast<long long>(msSince(tMap)));

        if (!preHeat) backendReady = m_impl->ensureBackend();

        const auto tFrame = std::chrono::steady_clock::now();
        // Show/重新 Show 后窗口内容需要重新呈现，不允许被静止帧早退跳过。
        m_impl->m_forceDraw = true;
        if (backendReady) m_impl->RenderFrame();
        if (trace)
            ZEKIT_LOGD("window",
                "Show step 6: first frame %lldms (whole Show %lldms)",
                static_cast<long long>(msSince(tFrame)),
                static_cast<long long>(msSince(tShow)));

        if (m_impl->m_isChild) RequestRedraw();
    }

    void Window::Activate() {
        if (IsClosed()) return;
        if (!m_impl || m_impl->m_emulated) return;
        if (m_impl->m_native) m_impl->m_native->Activate();
    }

    void Window::Hide() {
        if (m_impl) m_impl->m_userHidden = true;

        if (m_impl->m_emulated) { m_impl->m_emulated->SetVisible(false); return; }
        if (m_impl->m_native) m_impl->m_native->Hide();
    }

    void Window::Close() {
        // 窗口已进入关闭流程：放弃尚未到期的延迟尺寸校验，之后不再读客户区。
        if (m_impl) m_impl->m_reqChecking = false;
        if (m_impl->m_emulated) { m_impl->m_emulated->Close(); return; }
        if (m_impl->m_native && !m_impl->m_native->IsClosed()) {
            m_impl->m_programmaticClose = true;
            m_impl->m_native->PostClose();
        }
    }

    bool Window::IsClosed() const {
        if (!m_impl) return true;
        if (m_impl->m_destroying) return true;

        if (m_impl->m_emulated) {
            if (m_impl->m_emulatedClosed) return true;
            if (m_impl->m_parentImpl && m_impl->m_parentImpl->NativeClosed()) return true;
            return false;
        }

        if (m_impl->m_native && m_impl->m_native->IsClosed()) return true;
        return m_impl->m_nativeHandle == nullptr;
    }

    void Window::GetClientSize(int& w, int& h) const {
        w = 0; h = 0;
        if (IsClosed()) return;
        if (m_impl->m_emulated) {
            w = static_cast<int>(m_impl->m_emulated->width());
            h = static_cast<int>(m_impl->m_emulated->height());
            return;
        }
        m_impl->m_native->GetClientSize(w, h);
    }

    int Window::width() const  { int w = 0, h = 0; GetClientSize(w, h); return w; }
    int Window::height() const { int w = 0, h = 0; GetClientSize(w, h); return h; }

    void Window::SetSize(int w, int h) {
        if (IsClosed()) return;
        const int requestedW = w;
        const int requestedH = h;
        w = ClampWindowDimension(w);
        h = ClampWindowDimension(h);
        if (w != requestedW || h != requestedH) {
            ZEKIT_LOGW("window",
                "requested client size %dx%d was clamped to %dx%d by the window dimension limit",
                requestedW, requestedH, w, h);
        }
        if (m_impl->m_minW > 0) w = std::max(w, m_impl->m_minW);
        if (m_impl->m_minH > 0) h = std::max(h, m_impl->m_minH);
        if (m_impl->m_maxW > 0) w = std::min(w, m_impl->m_maxW);
        if (m_impl->m_maxH > 0) h = std::min(h, m_impl->m_maxH);
        w = ClampWindowDimension(w);
        h = ClampWindowDimension(h);

        if (m_impl->m_emulated) {
            m_impl->m_emulated->SetWindowSize(static_cast<float>(w), static_cast<float>(h));
            return;
        }
        // 平台可能静默钳制尺寸（无返回值）：记录本次请求值，交给帧循环延迟校验
        // （连续 5 帧且距本次 SetSize 至少 100ms 后再读真实客户区；不依赖 Resize 事件，
        // 因为 Show/map 时的陈旧 ConfigureNotify 会冒充“回执”造成假阳性）。
        // 期间再次 SetSize 会用最新请求值覆盖并归零帧计数，旧请求作废。
        m_impl->m_reqW = requestedW;
        m_impl->m_reqH = requestedH;
        ++m_impl->m_reqGen;
        m_impl->m_reqChecking = true;
        m_impl->m_reqFrames = 0;
        m_impl->m_reqAt = std::chrono::steady_clock::now();
        m_impl->m_native->SetClientSize(w, h);
        // 程序化改尺寸必须穿透静止帧早退，保证立刻按新尺寸重排重绘。
        m_impl->m_forceDraw = true;
        // Ask for a frame right away. X11 and Win32 echo the new size through
        // ConfigureNotify / WM_SIZE and drive the next frame by themselves;
        // Wayland has no such echo -- the new size only reaches the compositor
        // when the next frame swaps a buffer of that size.
        m_impl->m_native->RequestRedraw();
    }

    void Window::SetCenterOnResize(bool on) {
        if (IsClosed()) return;
        m_impl->m_centerOnResize = on;
        m_impl->m_native->SetCenterOnResize(on);
    }

    bool Window::centerOnResize() const {
        return m_impl && m_impl->m_centerOnResize;
    }

    void Window::SetPosition(int x, int y) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) {
            m_impl->m_emulated->SetWindowPosition(static_cast<float>(x), static_cast<float>(y));
            return;
        }
        m_impl->m_native->SetPosition(x, y);
    }

    void Window::adjustSize() {
        if (IsClosed()) return;
        if (!m_impl) return;

        float needW = 0.0f, needH = 0.0f;
        for (Widget* w : m_impl->m_widgets) {
            if (!w || !w->isVisible()) continue;
            if (w->fillWindow()) continue;

            const float cw = w->prefWidth()  > 0.0f ? w->prefWidth()  : w->hintWidth();
            const float ch = w->prefHeight() > 0.0f ? w->prefHeight() : w->hintHeight();

            needW = std::max(needW, w->x() + cw + w->margin().left + w->margin().right);
            needH = std::max(needH, w->y() + ch + w->margin().top + w->margin().bottom);
        }

        if (needW <= 0.0f || needH <= 0.0f) return;

        SetSize(static_cast<int>(std::ceil(needW)), static_cast<int>(std::ceil(needH)));
    }

    TextMetrics Window::MeasureText(std::string_view utf8, const FontDesc& font,
        float letterSpacing) const {
        if (!m_impl) return TextMetrics{};
        return m_impl->m_fontRenderer.MeasureText(utf8, font, letterSpacing);
    }

    void Window::CenterOnScreen() {
        if (IsClosed()) return;
        if (m_impl->m_isChild) { CenterInHost(); return; }
        if (m_impl->m_emulated) return;
        m_impl->m_native->CenterOnScreen();
    }

    void Window::CenterInHost() {
        if (IsClosed()) return;

        Window* host = (m_impl->m_parentImpl) ? m_impl->m_parentImpl->m_ownerWindow
                                              : nullptr;
        if (!host) { CenterOnScreen(); return; }

        int hostW = 0, hostH = 0;
        host->GetClientSize(hostW, hostH);
        if (hostW <= 0 || hostH <= 0) return;

        int w = 0, h = 0;
        GetClientSize(w, h);

        int l = 0, t = 0, r = 0, b = 0;
        if (m_impl->m_native) m_impl->m_native->GetFrameInsets(l, t, r, b);
        const int outerW = w + l + r;
        const int outerH = h + t + b;

        SetPositionRelativeToHost((hostW - outerW) / 2, (hostH - outerH) / 2);
    }

    bool Window::GetScreenWorkArea(int& x, int& y, int& w, int& h) const {
        if (!m_impl || IsClosed()) return false;
        if (m_impl->m_emulated) return false;
        if (!m_impl->m_native) return false;
        return m_impl->m_native->GetScreenWorkArea(x, y, w, h);
    }

    namespace Screen {

        namespace {
            void CopyFrom(const Plat::DisplayGeometry& src, Display& dst) {
                dst.x      = src.x;
                dst.y      = src.y;
                dst.width  = src.width;
                dst.height = src.height;

                dst.workX      = src.workX;
                dst.workY      = src.workY;
                dst.workWidth  = src.workWidth;
                dst.workHeight = src.workHeight;

                dst.primary = src.primary;
            }
        }

        bool Primary(Display& out) {
            Plat::DisplayGeometry g;
            if (!Plat::QueryPrimaryDisplay(g)) return false;
            CopyFrom(g, out);
            return true;
        }

        int Count() {
            return List(nullptr, 0);
        }

        int List(Display* out, int maxCount) {
            if (out && maxCount > 0) {
                std::vector<Plat::DisplayGeometry> buf(static_cast<std::size_t>(maxCount));
                const int n = Plat::QueryDisplays(buf.data(), maxCount);
                const int write = (n < maxCount) ? n : maxCount;
                for (int i = 0; i < write; ++i) CopyFrom(buf[static_cast<std::size_t>(i)], out[i]);
                return n;
            }
            return Plat::QueryDisplays(nullptr, 0);
        }

        bool PrimaryWorkArea(int& x, int& y, int& w, int& h) {
            Display d;
            if (!Primary(d)) return false;
            x = d.workX;
            y = d.workY;
            w = d.workWidth;
            h = d.workHeight;
            return w > 0 && h > 0;
        }

    }

    void Window::GetClientOrigin(int& x, int& y) const {
        x = 0; y = 0;
        if (!m_impl || IsClosed()) return;
        if (m_impl->m_emulated) return;
        if (!m_impl->m_native) return;
        m_impl->m_native->ClientOriginToScreen(x, y);
    }

    void Window::SetTitle(const std::string& title) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) { m_impl->m_emulated->SetTitle(title); return; }
        m_impl->m_native->SetTitle(title);
    }

    int Window::GetDpi() const {
        if (IsClosed()) return 0;
        if (m_impl->m_emulated) {
            if (m_impl->m_parentImpl && m_impl->m_parentImpl->m_ownerWindow)
                return m_impl->m_parentImpl->m_ownerWindow->GetDpi();
            return 96;
        }
        return m_impl->m_native ? m_impl->m_native->Dpi() : 0;
    }

    float Window::GetScaleFactor() const {
        if (IsClosed()) return 1.0f;
        if (m_impl->m_emulated) {
            if (m_impl->m_parentImpl && m_impl->m_parentImpl->m_ownerWindow)
                return m_impl->m_parentImpl->m_ownerWindow->GetScaleFactor();
            return 1.0f;
        }
        return m_impl->m_native ? m_impl->m_native->ScaleFactor() : 1.0f;
    }

    void Window::SetInspectorHotkey(Key key) {
        if (m_impl) m_impl->m_inspectorHotkey = key;
    }

    Key Window::inspectorHotkey() const {
        return m_impl ? m_impl->m_inspectorHotkey : Key::F12;
    }

    void Window::RequestRedraw() {
        if (hostUnavailable()) return;
        if (Widget* pw = m_impl->m_paintingWidget.load(std::memory_order_relaxed))
            PaintCacheAccess::MarkDirty(*pw);
        else
            BumpPaintAllEpoch();   // O(1) 懒全量失效，不再遍历整树标脏
        requestFrameOnly();
    }

    void Window::SetSwapInterval(int mode) {
        m_impl->m_swapIntervalMode = (mode >= 0) ? ((mode == 0) ? 0 : 1) : -1;
    }

    void Window::requestFrameOnly(const Widget* from) {
        if (hostUnavailable()) {
            const std::string source = from ? Defense::Demangle(typeid(*from)) : "app/platform";
            if (Defense::LogOnce("lifetime:redraw:" + source)) {
                ZEKIT_LOGD("widget",
                    "DEF_LIFETIME redraw/layout request dropped: window is closed or destroying "
                    "(source=%s); widget data changes are still allowed",
                    source.c_str());
            }
            return;
        }
        if (m_impl->m_geometrySync) {
            if (Plat::TraceRedraw())
                ZEKIT_LOGD("paint", "redraw request during geometry sync (ignored): %s",
                    from ? typeid(*from).name() : "app/platform");
            return;
        }
        m_impl->m_frameRequests.fetch_add(1, std::memory_order_relaxed);
        if (m_impl->m_inFrame && Plat::TraceRedraw()
            && m_impl->m_frameRequestLogs < 200) {
            ++m_impl->m_frameRequestLogs;
            if (from)
                ZEKIT_LOGD("paint",
                    "in-frame request %lld (phase %d): %s @ %g,%g %gx%g",
                    static_cast<long long>(m_impl->m_frameRequests.load()),
                    m_impl->m_framePhase, typeid(*from).name(),
                    static_cast<double>(from->x()), static_cast<double>(from->y()),
                    static_cast<double>(from->width()), static_cast<double>(from->height()));
            else
                ZEKIT_LOGD("paint", "in-frame request %lld (phase %d): app/platform",
                    static_cast<long long>(m_impl->m_frameRequests.load()),
                    m_impl->m_framePhase);
        }
        m_impl->m_redrawPending.store(true, std::memory_order_release);
        m_impl->m_native->RequestRedraw();
    }

    void Window::invalidateAllPaint() {
        if (IsClosed()) return;
        BumpPaintAllEpoch();   // O(1) 懒全量失效，不再遍历整树标脏
    }

    void Window::RequestFrameWake(int afterMs) {
        if (hostUnavailable()) return;
        if (Widget* pw = m_impl->m_paintingWidget.load(std::memory_order_relaxed))
            PaintCacheAccess::SetTimed(*pw, true);
        if (m_impl->m_driveMode == Window::DriveMode::Immediate) return;

        const auto now = std::chrono::steady_clock::now();
        const auto due = now + std::chrono::milliseconds(afterMs > 0 ? afterMs : 0);
        // 旧截止时间已过期（但 m_wakePending 尚未被消费）时必须用新的未来时刻覆盖，
        // 否则 pumpOnce 的 kid 补帧检查会认为立刻到期，每轮多画一帧、节流失效。
        if (!m_impl->m_wakePending || m_impl->m_wakeAt <= now || due < m_impl->m_wakeAt)
            m_impl->m_wakeAt = due;
        m_impl->m_wakePending = true;

        m_impl->m_native->RequestWakeup(afterMs);
    }

    void Window::CancelFrameWake() {
        if (IsClosed()) return;
        m_impl->m_wakePending = false;
        m_impl->m_native->CancelWakeup();
    }

    Window::TimerId Window::SetInterval(int intervalMs, std::function<void()> fn) {
        if (!m_impl || IsClosed() || !fn) return 0;
        if (Window* root = m_impl->timerRoot(); root && root != this)
            return root->SetInterval(intervalMs, std::move(fn));
        if (intervalMs < 1) intervalMs = 1;

        const TimerId id = m_impl->m_nextTimerId++;
        Impl::TimerTask task;
        task.id = id;
        task.intervalMs = intervalMs;
        task.repeat = true;
        task.due = std::chrono::steady_clock::now() + std::chrono::milliseconds(intervalMs);
        task.fn = std::move(fn);
        m_impl->m_timers.push_back(std::move(task));

        if (m_impl->m_native) m_impl->m_native->RequestWakeup(intervalMs);
        return id;
    }

    Window::TimerId Window::SetTimeout(int delayMs, std::function<void()> fn) {
        if (!m_impl || IsClosed() || !fn) return 0;
        if (Window* root = m_impl->timerRoot(); root && root != this)
            return root->SetTimeout(delayMs, std::move(fn));
        if (delayMs < 0) delayMs = 0;

        const TimerId id = m_impl->m_nextTimerId++;
        Impl::TimerTask task;
        task.id = id;
        task.intervalMs = delayMs;
        task.repeat = false;
        task.due = std::chrono::steady_clock::now() + std::chrono::milliseconds(delayMs);
        task.fn = std::move(fn);
        m_impl->m_timers.push_back(std::move(task));

        if (m_impl->m_native) m_impl->m_native->RequestWakeup(delayMs);
        return id;
    }

    void Window::ClearTimer(TimerId id) {
        if (!m_impl || id == 0) return;
        if (Window* root = m_impl->timerRoot(); root && root != this)
            return root->ClearTimer(id);
        auto& timers = m_impl->m_timers;
        timers.erase(std::remove_if(timers.begin(), timers.end(),
            [id](const Impl::TimerTask& t) { return t.id == id; }), timers.end());
    }

    void Window::Post(std::function<void()> fn) {
        if (!fn || !m_impl) return;
        {
            std::lock_guard<std::mutex> lock(m_impl->m_postMutex);
            m_impl->m_posts.push_back(std::move(fn));
        }
        if (m_impl->m_native) m_impl->m_native->PostWake();
    }

    void Window::SetAcceptFileDrop(bool on) {
        if (!m_impl || IsClosed()) return;
        if (m_impl->m_acceptFileDrop == on) return;
        m_impl->m_acceptFileDrop = on;
        if (m_impl->m_native) m_impl->m_native->SetAcceptFileDrop(on);
    }

    bool Window::acceptsFileDrop() const {
        return m_impl && m_impl->m_acceptFileDrop;
    }

    void Window::SetOnFileDrop(std::function<void(const std::vector<std::string>&)> cb) {
        if (!m_impl) return;
        m_impl->m_onFileDrop = std::move(cb);
        if (m_impl->m_onFileDrop && !m_impl->m_acceptFileDrop) SetAcceptFileDrop(true);
    }

    bool Window::ShowFileDialog(const FileDialogDesc& desc, std::vector<std::string>& out) {
        out.clear();
        if (!m_impl || IsClosed()) return false;
        if (!Supports(Capability::NativeFileDialog)) {
            // Explicit `ZEKIT_FILE_DIALOG=native` keeps the platform's diagnostic path;
            // every other case can fall back to the in-process dialog.
            const char* env = std::getenv("ZEKIT_FILE_DIALOG");
            const std::string mode = env ? env : "";
            if (mode != "native" && BuiltinFileDialog::Available())
                return BuiltinFileDialog::Show(*this, desc, out);
            ZEKIT_LOGW("file",
                "ShowFileDialog: this platform has no native file dialog "
                "(Capability::NativeFileDialog is false). "
                "Use Kit::FileDropZone or implement a custom picker instead.");
            return false;
        }
        return m_impl->m_native->ShowFileDialog(desc, out);
    }

    void Window::Minimize() {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        m_impl->m_native->Minimize();
    }

    void Window::Maximize() {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        if (m_impl->m_fullscreen) SetFullscreen(false);
        if (m_impl->m_native->IsMinimized()) Restore();
        m_impl->m_native->Maximize();
    }

    void Window::Restore() {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        if (m_impl->m_fullscreen) { SetFullscreen(false); return; }
        m_impl->m_native->Restore();
    }

    bool Window::IsMaximized() const {
        if (IsClosed()) return false;
        if (m_impl->m_emulated) return false;
        return m_impl->m_native->IsMaximized();
    }

    void Window::SetTopmost(bool on) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        m_impl->m_native->SetTopmost(on);
    }

    void Window::prepareBuiltinCanvasSurface(Rhi::Api api, Rhi::Gpu gpu) {
        if (!m_impl) return;
        if (m_impl->m_renderBackend) return;
        m_impl->m_api = api;
        m_impl->m_gpu = gpu;
    }

    void Window::setBuiltinCanvasSource(Widget* root, float originX, float originY,
                                        const Color4f& clear) {
        if (!m_impl) return;
        m_impl->m_canvasRoot = root;
        m_impl->m_canvasOriginX = originX;
        m_impl->m_canvasOriginY = originY;
        m_impl->m_canvasClear = clear;
        if (!root) return;
        m_impl->m_forceDraw = true;
        m_impl->m_redrawPending.store(true, std::memory_order_release);
        if (m_impl->m_native && !m_impl->m_native->IsClosed())
            m_impl->m_native->RequestRedraw();
    }

    void Window::clearBuiltinCanvasSource() {
        if (m_impl) m_impl->m_canvasRoot = nullptr;
    }

    void* Window::renderImageStoreHandle() {
        return m_impl ? static_cast<void*>(&m_impl->m_imageStore) : nullptr;
    }

    bool Window::makeRenderContextCurrent() {
        if (!m_impl || !m_impl->m_renderBackend || !m_impl->m_renderBackend->IsReady())
            return false;
        return m_impl->m_renderBackend->MakeCurrent();
    }

    void Window::SetRenderEnabled(bool on) {
        if (!m_impl) return;
        const bool was = m_impl->m_renderEnabled;
        m_impl->m_renderEnabled = on;

        if (!on && was && m_impl->m_renderBackend) {
            m_impl->m_renderBackend->DetachTextureSinks(&m_impl->m_fontRenderer,
                                                        &m_impl->m_imageStore);
            m_impl->m_renderBackend->Shutdown();
            m_impl->m_renderBackend.reset();
            if (Plat::TraceLifecycle())
                ZEKIT_LOGD("render",
                    "render ownership handed over: Kit backend torn down "
                    "(HWND belongs to the external renderer)");
        }

        if (on && m_impl->m_native && !m_impl->m_native->IsClosed() && !m_impl->m_emulated)
            RequestRedraw();
    }

    bool Window::isRenderEnabled() const {
        return m_impl ? m_impl->m_renderEnabled : false;
    }

    void Window::SetMinimumSize(int w, int h) {
        if (IsClosed()) return;
        m_impl->m_minW = std::min(std::max(w, 0), kMaxWindowDimension);
        m_impl->m_minH = std::min(std::max(h, 0), kMaxWindowDimension);
        m_impl->m_native->SetSizeLimits(m_impl->m_minW, m_impl->m_minH,
                                        m_impl->m_maxW, m_impl->m_maxH);
        if (m_impl->m_minW > 0 || m_impl->m_minH > 0) {
            int cw, ch; GetClientSize(cw, ch);
            const int nw = m_impl->m_minW > 0 ? std::max(cw, m_impl->m_minW) : cw;
            const int nh = m_impl->m_minH > 0 ? std::max(ch, m_impl->m_minH) : ch;
            if (nw != cw || nh != ch) SetSize(nw, nh);
        }
    }

    void Window::SetMaximumSize(int w, int h) {
        if (IsClosed()) return;
        m_impl->m_maxW = std::min(std::max(w, 0), kMaxWindowDimension);
        m_impl->m_maxH = std::min(std::max(h, 0), kMaxWindowDimension);
        m_impl->m_native->SetSizeLimits(m_impl->m_minW, m_impl->m_minH,
                                        m_impl->m_maxW, m_impl->m_maxH);
        if (m_impl->m_maxW > 0 || m_impl->m_maxH > 0) {
            int cw, ch; GetClientSize(cw, ch);
            const int nw = m_impl->m_maxW > 0 ? std::min(cw, m_impl->m_maxW) : cw;
            const int nh = m_impl->m_maxH > 0 ? std::min(ch, m_impl->m_maxH) : ch;
            if (nw != cw || nh != ch) SetSize(nw, nh);
        }
    }

    void Window::SetResizable(bool on) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        m_impl->m_native->SetResizable(on);
    }

    void Window::applyTitleBarStyle() {
        if (IsClosed()) return;
        m_impl->m_native->ApplyTitleBar(
            m_impl->m_titleBarVisible,
            m_impl->m_minBtnEnabled,
            m_impl->m_maxBtnEnabled,
            m_impl->m_closeBtnEnabled);
    }

    void Window::SetTitleBarVisible(bool visible) {
        if (IsClosed()) return;
        if (m_impl->m_titleBarVisible == visible) return;
        m_impl->m_titleBarVisible = visible;
        applyTitleBarStyle();
    }

    void Window::SetMinimizeButtonEnabled(bool enabled) {
        if (IsClosed()) return;
        if (m_impl->m_minBtnEnabled == enabled) return;
        m_impl->m_minBtnEnabled = enabled;
        applyTitleBarStyle();
    }

    void Window::SetMaximizeButtonEnabled(bool enabled) {
        if (IsClosed()) return;
        if (m_impl->m_maxBtnEnabled == enabled) return;
        m_impl->m_maxBtnEnabled = enabled;
        applyTitleBarStyle();
    }

    void Window::SetCloseButtonEnabled(bool enabled) {
        if (IsClosed()) return;
        if (m_impl->m_closeBtnEnabled == enabled) return;
        m_impl->m_closeBtnEnabled = enabled;
        applyTitleBarStyle();
    }

    bool Window::MinimizeButtonEnabled() const {
        return m_impl->m_minBtnEnabled;
    }

    bool Window::MaximizeButtonEnabled() const {
        return m_impl->m_maxBtnEnabled;
    }

    bool Window::CloseButtonEnabled() const {
        return m_impl->m_closeBtnEnabled;
    }

    void Window::SetEnabled(bool enabled) {
        if (IsClosed()) return;
        if (m_impl->m_enabled == enabled) return;
        m_impl->m_enabled = enabled;
        if (m_impl->m_emulated) return;
        if (m_impl->m_native) m_impl->m_native->SetEnabled(enabled);
    }

    bool Window::isEnabled() const {
        return m_impl ? m_impl->m_enabled : true;
    }

    void Window::SetOnClosed(std::function<void(Window&)> cb) {
        m_impl->m_onClosed = std::move(cb);
    }

    void Window::SetOnCloseRequest(std::function<bool(Window&)> cb) {
        m_impl->m_onCloseRequest = std::move(cb);
    }

    std::function<bool(Window&)> Window::OnCloseRequest() const {
        return m_impl->m_onCloseRequest;
    }

    void Window::SetOnStateChanged(std::function<void(bool)> cb) {
        m_impl->m_onStateChanged = std::move(cb);
    }

    void Window::SetOnDpiChanged(std::function<void(float)> cb) {
        if (m_impl) m_impl->m_onDpiChanged = std::move(cb);
    }

    int Window::AddStateObserver(const Widget& owner, std::function<void(bool)> fn) {
        if (!m_impl || !fn) return 0;
        const int id = m_impl->m_nextStateSlotId++;
        m_impl->m_stateSlots.emplace_back(&owner, id, std::move(fn));
        return id;
    }

    void Window::RemoveStateObserver(int id) {
        if (!m_impl || id == 0) return;
        auto& v = m_impl->m_stateSlots;
        v.erase(std::remove_if(v.begin(), v.end(),
            [id](const auto& s) { return s.id == id; }), v.end());
    }

    void Window::StartWindowDrag() const {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        m_impl->m_native->StartWindowDrag();
    }

    void Window::SetIcon(void* hIcon) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        m_impl->m_native->SetIconFromHandle(hIcon);
    }

    void Window::SetWindowIcon(const std::string& path) {
        if (IsClosed() || path.empty()) return;
        if (m_impl->m_emulated) return;
        m_impl->m_native->SetIconFromFile(path);
    }

    void Window::SetWindowIconFromResource(int resId) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        m_impl->m_native->SetIconFromResource(resId);
    }

    void Window::SetOpacity(float alpha) {
        if (hostUnavailable()) return;
        float v = alpha;
        const char* kind = nullptr;
        if (std::isnan(v)) { kind = "NaN"; v = 0.0f; }
        else if (v < 0.0f) { kind = "negative"; v = 0.0f; }
        else if (v > 1.0f) { kind = ">1"; v = 1.0f; }
        if (kind && Defense::LogOnce(std::string("clamp:Window:SetOpacity:") + kind)) {
            ZEKIT_LOGW("window",
                "DEF_CLAMP Window::SetOpacity value %g (%s) clamped to %g",
                static_cast<double>(alpha), kind, static_cast<double>(v));
        }
        if (m_impl->m_emulated) return;
        m_impl->m_native->SetOpacity(v);
    }

    void Window::SetBorderless(bool on) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        m_impl->m_native->SetBorderless(on);
    }

    void Window::SetBorderlessResizable(bool on) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        m_impl->m_native->SetBorderlessResizable(on);
    }

    bool Window::IsBorderlessResizable() const {
        if (IsClosed()) return false;
        if (m_impl->m_emulated) return false;
        return m_impl->m_native->IsBorderlessResizable();
    }

    void Window::SetRoundedCorners(bool on) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        m_impl->m_native->SetRoundedCorners(on);
    }

    bool Window::IsRoundedCorners() const {
        if (IsClosed()) return false;
        if (m_impl->m_emulated) return false;
        return m_impl->m_native->IsRoundedCorners();
    }

    void Window::SetShadow(bool on) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        m_impl->m_native->SetShadow(on);
    }

    bool Window::IsShadow() const {
        if (IsClosed()) return false;
        if (m_impl->m_emulated) return false;
        return m_impl->m_native->IsShadow();
    }

    void Window::SetClickThrough(bool on) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        m_impl->m_native->SetClickThrough(on);
    }

    void Window::SetPositionRelativeToHost(int x, int y) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) {
            m_impl->m_emulated->SetWindowPosition(static_cast<float>(x), static_cast<float>(y));
            return;
        }
        m_impl->m_native->SetPositionRelativeToHost(x, y);
    }

    void Window::SetFullscreen(bool on) {
        if (IsClosed()) return;
        if (m_impl->m_emulated) return;
        if (m_impl->m_fullscreen == on) return;
        m_impl->m_native->SetFullscreen(on);
        m_impl->m_fullscreen = on;
        if (!on) applyTitleBarStyle();
    }

    bool Window::IsFullscreen() const {
        return m_impl->m_fullscreen;
    }

    void Window::GetMousePosition(int& x, int& y) const {
        if (IsClosed()) { x = -1; y = -1; return; }
        x = m_impl->m_lastMouseX;
        y = m_impl->m_lastMouseY;
    }

    bool Window::IsMouseButtonDown(MouseButton b) const {
        if (IsClosed()) return false;
        return m_impl->m_native->IsMouseButtonDown(static_cast<Plat::MouseButton>(
            static_cast<uint32_t>(b)));
    }

    Capability Window::capabilities() const {
        if (!m_impl->m_native) return Capability::None;
        return m_impl->m_native->Capabilities();
    }

    bool Window::Supports(Capability c) const {
        return HasAll(capabilities(), c);
    }

    void Window::ShowSoftKeyboard(bool on) {
        if (IsClosed()) return;
        m_impl->m_native->ShowSoftKeyboard(on);
    }

    bool Window::IsSoftKeyboardVisible() const {
        if (IsClosed()) return false;
        return m_impl->m_native->IsSoftKeyboardVisible();
    }

    float Window::softKeyboardHeight() const {
        return m_impl->m_softKeyboardHeight;
    }

    void Window::GetSafeAreaInsets(float& left, float& top,
        float& right, float& bottom) const {
        if (IsClosed()) { left = top = right = bottom = 0.0f; return; }
        m_impl->m_native->GetSafeAreaInsets(left, top, right, bottom);
    }

    void Window::SetOnAppLifecycle(std::function<void(AppLifecycle)> fn) {
        m_impl->m_lifecycleFn = std::move(fn);
    }

    void Window::SetOnSafeAreaChanged(
        std::function<void(float, float, float, float)> fn) {
        m_impl->m_safeAreaFn = std::move(fn);
    }

    void Window::SetDriveMode(DriveMode mode) {
        m_impl->m_driveMode = mode;
    }

    Window::DriveMode Window::driveMode() const {
        return m_impl->m_driveMode;
    }

    void Window::SetFrameRate(int fps) {
        m_impl->m_frameRate = std::max(1, fps);
    }

    int Window::frameRate() const {
        return m_impl->m_frameRate;
    }

    bool Window::UseRenderer(Rhi::Api api) {
        if (!m_impl) return false;
        if (!m_impl->m_nativeHandle) return false;

        if (m_impl->m_renderBackend &&
            m_impl->m_renderBackend->api() == api &&
            m_impl->m_renderBackend->IsReady()) {
            m_impl->m_api = api;
            return true;
        }

        if (m_impl->m_renderBackend) {
            m_impl->m_renderBackend->DetachTextureSinks(&m_impl->m_fontRenderer,
                                                        &m_impl->m_imageStore);
            m_impl->m_renderBackend->Shutdown();
            m_impl->m_renderBackend.reset();
        }

        m_impl->m_api = api;
        if (!m_impl->ensureBackend()) {
            m_impl->m_api = Rhi::Api::Software;
            ZEKIT_LOGE("render", "switching renderer to %s failed", Rhi::ApiName(api));
            return false;
        }

        m_impl->publishCrashSummary();
        const bool fellBack = (m_impl->m_renderBackend->api() != api);
        return !fellBack;
    }

    Rhi::Api Window::rendererApi() const {
        if (!m_impl) return Rhi::Api::OpenGL;
        if (m_impl->m_renderBackend) return m_impl->m_renderBackend->api();
        return m_impl->m_api;
    }

    bool Window::UseExternalRenderer(std::shared_ptr<Kit::ICanvasRenderer> renderer) {
        if (!m_impl) return false;
        if (!m_impl->m_nativeHandle) return false;

        if (!renderer) {
            if (m_impl->m_renderBackend) {
                m_impl->m_renderBackend->DetachTextureSinks(&m_impl->m_fontRenderer,
                                                            &m_impl->m_imageStore);
                m_impl->m_renderBackend->Shutdown();
                m_impl->m_renderBackend.reset();
            }
            m_impl->m_externalRenderer.reset();
            m_impl->m_api = Rhi::DefaultApi();
            return true;
        }

        if (m_impl->m_externalRenderer == renderer) return true;

        if (m_impl->m_renderBackend) {
            ZEKIT_LOGE("render",
                "UseExternalRenderer: render backend already initialized; must be called "
                "before the first paint (recreate the window to switch)");
            return false;
        }

        m_impl->m_externalRenderer = std::move(renderer);
        m_impl->m_api = Rhi::Api::External;
        m_impl->publishCrashSummary();
        return true;
    }

    bool Window::UseGpu(Rhi::Gpu gpu) {
        if (!m_impl) return false;
        if (!m_impl->m_nativeHandle) return false;

        if (m_impl->m_gpu == gpu) return true;
        m_impl->m_gpu = gpu;

        if (!m_impl->m_renderBackend) return true;

        if (m_impl->m_renderBackend->IsReady()) {
            m_impl->m_renderBackend->DetachTextureSinks(&m_impl->m_fontRenderer,
                                                        &m_impl->m_imageStore);
        }
        m_impl->m_renderBackend->Shutdown();
        m_impl->m_renderBackend.reset();
        return true;
    }

    Rhi::Gpu Window::gpuPreference() const {
        if (!m_impl) return Rhi::DefaultGpu();
        return m_impl->m_gpu;
    }

    void Window::SetClearAlpha(float alpha) {
        if (!m_impl) return;
        m_impl->m_clearAlpha = (alpha <= 0.0f) ? 0.0f : 1.0f;
        if (m_impl->m_renderBackend)
            m_impl->m_renderBackend->SetClearAlpha(m_impl->m_clearAlpha);
    }

    Rhi::DeviceInfo Window::deviceInfo() const {
        if (!m_impl || !m_impl->m_renderBackend) return {};
        return m_impl->m_renderBackend->deviceInfo();
    }

    int Window::exec() {
        if (m_impl->m_isChild) return 0;

        if (!m_impl->m_native || m_impl->m_native->IsClosed())
            return -1;

        m_impl->m_quit = false;

        struct ExecLoopGuard {
            int& count;
            ExecLoopGuard() : count(ExecLoopCount()) { ++count; }
            ~ExecLoopGuard() { --count; }
        } execGuard;

        struct ExecHostGuard {
            explicit ExecHostGuard(Impl* self) { Impl::ExecHosts().push_back(self); }
            ~ExecHostGuard() { Impl::ExecHosts().pop_back(); }
        } hostGuard(m_impl.get());

        const bool traceInit = Plat::TraceLifecycle();
        const auto t0 = std::chrono::steady_clock::now();
        const auto since0 = [&t0] {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count();
            };

        m_impl->m_fontRenderer.Init();
        if (traceInit)
            ZEKIT_LOGD("window", "exec init 1: font faces ready +%lldms",
                static_cast<long long>(since0()));

        if (!m_impl->ensureBackend()) {
            if (m_impl->m_native->RenderBackendPending()) {
                if (Plat::TraceLifecycle())
                    ZEKIT_LOGD("window",
                        "render backend not ready yet (waiting for the system to deliver "
                        "a surface) -- normal timing, continuing the main loop");
            }
            else {
                ZEKIT_LOGE("render",
                    "no usable render backend; running message-only loop "
                    "(nothing will be drawn)");

                while (!m_impl->m_quit) {
                    if (m_impl->m_native->IsClosed() && LiveWindowCount() == 0) {
                        m_impl->m_quit = true;
                        if (traceInit)
                            ZEKIT_LOGD("window",
                                "platform layer torn down (native window destroyed, no "
                                "live windows) -> message-only loop exiting");
                        break;
                    }
                    m_impl->m_native->WaitEvents(-1);
                    while (m_impl->m_native->PollEvent()) {
                        if (m_impl->m_quit) break;
                    }
                }

                m_impl->shutdownRenderer();
                return m_impl->m_native->ExitCode();
            }
        }
        if (traceInit)
            ZEKIT_LOGD("window", "exec init 2: render backend ready +%lldms (%s)",
                static_cast<long long>(since0()),
                Rhi::ApiName(m_impl->m_renderBackend->api()));

        const bool eventDriven = (m_impl->m_driveMode == Window::DriveMode::EventDriven);
        const bool immediate = (m_impl->m_driveMode == Window::DriveMode::Immediate);

        struct TimerPrecisionGuard {
            Plat::IWindow* win = nullptr;
            explicit TimerPrecisionGuard(Plat::IWindow* w, bool need) : win(need ? w : nullptr) {
                if (win) win->SetTimerPrecision(true);
            }
            ~TimerPrecisionGuard() { if (win) win->SetTimerPrecision(false); }
        } timerGuard(m_impl->m_native.get(), !eventDriven);

        if (!immediate) {
            m_impl->RenderFrame();
            if (traceInit)
                ZEKIT_LOGD("window", "exec init 3: first frame submitted +%lldms",
                    static_cast<long long>(since0()));
        }

        m_impl->resetPacing();
        while (!m_impl->m_quit) {
            if (!m_impl->pumpOnce(-1)) break;
        }

        m_impl->shutdownRenderer();

        return m_impl->m_native->ExitCode();
    }

    bool Window::PollEvents(int waitMs) {
        if (!m_impl) return false;
        if (m_impl->m_quit) return false;

        if (!m_impl->m_native || m_impl->m_native->IsClosed()) return false;

        m_impl->ensurePump();

        if (waitMs < -1) waitMs = -1;

        if (waitMs > 0) m_impl->acquireTimerPrecision();

        const bool alive = m_impl->pumpOnce(waitMs);

        if (IsClosed()) return false;
        return alive;
    }

    int Window::RunRealtime(const std::function<void(double)>& onFrame, int fps) {
        if (!onFrame) return 0;

        if (!PollEvents(0)) return 0;
        if (fps < 0) fps = 0;

        if (fps > 0) m_impl->acquireTimerPrecision();

        const auto period = std::chrono::microseconds(
            fps > 0 ? static_cast<long long>(1000000.0 / fps) : 0);
        auto prev = std::chrono::steady_clock::now();

        auto nextAt = prev;

        while (!ShouldQuit()) {
            const auto frameStart = std::chrono::steady_clock::now();
            const double dt = std::chrono::duration<double>(frameStart - prev).count();
            prev = frameStart;

            onFrame(dt);

            PollEvents(0);
            if (ShouldQuit()) break;
            if (fps <= 0) continue;

            nextAt += period;
            const auto now = std::chrono::steady_clock::now();
            if (now < nextAt) {
                std::this_thread::sleep_for(nextAt - now);
            }
            else if (now - nextAt >= period) {
                nextAt = now;
            }
        }
        return 0;
    }

    bool Window::ShouldQuit() const {
        if (!m_impl) return true;
        if (m_impl->m_quit) return true;
        return IsClosed();
    }

    void Window::RenderNow() {
        if (!m_impl) return;
        if (IsClosed()) return;

        if (!m_impl->m_renderEnabled) return;

        if (!m_impl->ensurePump()) return;
        m_impl->RenderFrame();
    }

    Window::~Window() {
        if (m_impl) m_impl->m_destroying = true;
        if (m_impl && Inspector::IsEnabled()) InspectorDetail::OnWindowDestroyed(*this);
        if (m_impl) {
            m_impl->m_dragCallbackWidget = nullptr;
            m_impl->m_drag = Impl::DragState{};
            m_impl->m_pressValid = false;
        }
        AnimRuntime::UnregisterWindow(this);
        Detail::UnregisterLiveWindow(this);
        Impl::UnregisterHeir(m_impl.get());
        m_impl->m_onInherited = nullptr;
        if (m_impl->m_parentImpl)
            m_impl->m_parentImpl->unregisterDependent(m_impl.get());

        if (m_impl)
            m_impl->shutdownRenderer();
        if (m_impl) m_impl->publishCrashSummary();

        if (m_impl) m_impl->m_childWindows.clear();

        if (m_impl->m_emulated) {
            m_impl->m_emulated->SetOnClosed(nullptr);
            if (m_impl->m_parentImpl && m_impl->m_parentImpl->m_ownerWindow)
                m_impl->m_parentImpl->m_ownerWindow->RemoveWidget(*m_impl->m_emulated);
            m_impl->m_emulated = nullptr;
        }

        // Window destruction cancels every animation belonging to its widgets.
        {
            auto cancelDeep = [](auto&& self, Widget* w) -> void {
                if (!w) return;
                w->cancelAnimations();
                for (Widget* c : w->children_) self(self, c);
            };
            for (const auto& owned : m_impl->m_owned)
                if (owned) cancelDeep(cancelDeep, owned.get());
            for (Widget* w : m_impl->m_widgets) cancelDeep(cancelDeep, w);
        }

        // Clear owner_ on the whole tree (not just top-levels), leaving movedFrom_ untouched.
        auto clearOwners = [](auto&& self, Widget* w) -> void {
            if (!w) return;
            w->setOwner(nullptr);
            w->cachedWindow_ = nullptr;
            for (Widget* c : w->children_) self(self, c);
        };
        for (const auto& owned : m_impl->m_owned)
            if (owned) clearOwners(clearOwners, owned.get());
        for (Widget* w : m_impl->m_widgets) clearOwners(clearOwners, w);
        m_impl->m_widgets.clear();
        m_impl->m_hitIndex.Clear();
        BumpHitIndexEpoch();

        OverlayHost::Forget(*this);

        if (m_impl->m_native) {
            m_impl->m_native->Destroy();
            m_impl->m_native.reset();
        }

        // Drop every weak widget reference before widget storage is destroyed.
        m_impl->m_hover = nullptr;
        m_impl->m_pressed = nullptr;
        m_impl->m_focused = nullptr;
        m_impl->m_tipTarget = nullptr;
        m_impl->m_autoTooltip = nullptr;
        m_impl->m_touchTarget = nullptr;
        m_impl->m_fileDropWidget = nullptr;
        m_impl->m_dropCand = nullptr;
        m_impl->m_canvasRoot = nullptr;
        m_impl->m_keyDownTarget.fill(nullptr);
        m_impl->m_paintingWidget.store(nullptr, std::memory_order_relaxed);
        m_impl->m_stateSlots.clear();
        m_impl->m_pendingLayoutCallbacks.clear();
        m_impl->m_pendingLayoutCallbackSet.clear();
        m_impl->m_ownerWindow = nullptr;

        for (const Impl::FilterSlot& slot : m_impl->m_filters) {
            if (slot.filter) slot.filter->forgetInstall(this);
        }
        m_impl->m_filters.clear();
    }
}
