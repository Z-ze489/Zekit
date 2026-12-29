
#include "pch.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <functional>
#include <deque>
#include <exception>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "include/ZeCanvasView.h"

#if defined(_WIN32)
#  include "ZeGLContext.h"
#else
#  include <dlfcn.h>
#  include "ZeEglContext.h"
#  include "ZeWindowX11.h"
#  if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
extern "C" {
    struct _XDisplay;
    _XDisplay* XOpenDisplay(const char* displayName);
    int XCloseDisplay(_XDisplay* display);
}
#  endif
#endif
#include "include/Zekit.h"
#include "include/ZeLog.h"
#include "include/ZeLayoutBase.h"

#include "ZeFrameCollector.h"
#include "ZeUIRenderer.h"
#include "ZeFontRenderer.h"
#include "ZeImageStore.h"
#include "ZeGlTextureSink.h"
#include "ZeGLApi.h"

namespace Kit {

    namespace {
        constexpr float kDefaultW = 320.0f;
        constexpr float kDefaultH = 200.0f;
        constexpr std::size_t kMaxQueuedInput = 4096;

        // Identifies the CanvasView whose dedicated render thread is the current thread
        // without taking a lock on the hot path.
        thread_local const void* t_canvasRenderThreadState = nullptr;

        void FillRect(FrameCollector& fc, float x, float y, float w, float h,
                      const Color4f& c) {
            if (w <= 0.0f || h <= 0.0f || c.a <= 0.0f) return;
            fc.AddRect(x, y, w, h, c);
        }

        void AddCanvasBorder(FrameCollector& fc, float x, float y, float w, float h,
                             float borderW, const Color4f& c) {
            if (borderW <= 0.0f || c.a <= 0.0f) return;
            const float bw = std::min(borderW, std::min(w, h) * 0.5f);
            FillRect(fc, x, y, w, bw, c);
            FillRect(fc, x, y + h - bw, w, bw, c);
            FillRect(fc, x, y + bw, bw, h - bw * 2.0f, c);
            FillRect(fc, x + w - bw, y + bw, bw, h - bw * 2.0f, c);
        }
    }

    // All render-thread machinery lives behind one heap allocation so CanvasView stays
    // movable by the widget system (std::mutex / std::atomic / std::thread are not movable).
    struct CanvasView::RenderThreadState {
        struct Task {
            std::function<void()> fn;
            std::mutex m;
            std::condition_variable cv;
            bool done = false;
            bool ok = true;
        };

        std::thread thread;
        std::mutex lifeMutex;

        std::atomic<bool> enabled{ false };        // SetRenderThread(true)
        std::atomic<bool> alive{ false };          // Start..Stop thread object lifetime
        std::atomic<bool> loopRunning{ false };    // exec loop (incl. paused task service)
        std::atomic<bool> stopped{ true };         // not running / faulted
        std::atomic<bool> contextLost{ false };

        std::atomic<int> targetFps{ 0 };
        std::atomic<uint64_t> frames{ 0 };
        std::atomic<double> lastFrameMs{ 0.0 };
        std::atomic<double> fps{ 0.0 };
        // Cached canvas client size for the render thread (avoids touching the
        // UI thread's X11 connection from the render thread).
        std::atomic<int> cachedWidth{ 0 };
        std::atomic<int> cachedHeight{ 0 };

        std::atomic<uint64_t> inputEnqueued{ 0 };
        std::atomic<uint64_t> inputConsumed{ 0 };
        std::atomic<uint64_t> inputDropped{ 0 };

        // Loop / pause / pace state (loopMutex).
        std::mutex loopMutex;
        std::condition_variable loopCv;
        bool pauseRequested = false;
        bool pausedAck = false;
        std::atomic<bool> stopRequested{ false };
        bool threadFinished = false;
        bool destroyOnExit = false;
        bool haveNextDue = false;
        std::chrono::steady_clock::time_point nextDue{};
        int pauseDepth = 0;                        // UI thread only

        // Task queue (guarded by loopMutex; single lock keeps pause/task/pace
        // wakeups simple and avoids nested lock ordering).
        std::deque<std::shared_ptr<Task>> tasks;
        bool tasksAccepting = false;

        // Input SPSC queue (inputMutex; producer UI, consumer render thread swaps the vector).
        std::mutex inputMutex;
        std::vector<CanvasInputEvent> inputPending;

        // Guards onFrame_ / onCanvasInput_ / onRenderRelease_ between UI setter and render thread.
        std::mutex cbMutex;

        void requestStop() {
            {
                std::lock_guard<std::mutex> lk(loopMutex);
                stopRequested.store(true, std::memory_order_release);
            }
            loopCv.notify_all();
        }

        void executeTask(std::shared_ptr<Task> task) {
            bool ok = true;
            try {
                if (task->fn) task->fn();
            } catch (const std::exception& e) {
                ok = false;
                ZEKIT_LOGE("render",
                    "CanvasView: render thread task exception: %s; stopping loop", e.what());
            } catch (...) {
                ok = false;
                ZEKIT_LOGE("render",
                    "CanvasView: render thread task unknown exception; stopping loop");
            }
            if (!ok) requestStop();
            {
                std::lock_guard<std::mutex> lk(task->m);
                task->ok = ok;
                task->done = true;
            }
            task->cv.notify_all();
        }

        bool drainOneTask() {
            std::shared_ptr<Task> task;
            {
                std::lock_guard<std::mutex> lk(loopMutex);
                if (tasks.empty()) return false;
                task = tasks.front();
                tasks.pop_front();
            }
            executeTask(std::move(task));
            return true;
        }

        void drainAllTasks(bool stopOnError) {
            for (;;) {
                if (!drainOneTask()) break;
                if (stopOnError && stopRequested.load(std::memory_order_acquire)) break;
            }
        }

        ~RenderThreadState() {
            stopRequested.store(true, std::memory_order_release);
            loopCv.notify_all();
            if (thread.joinable()) thread.join();
        }
    };

    struct CanvasView::EscHook : EventFilter {
        CanvasView* self = nullptr;
        Window* win = nullptr;
        Window::FilterId id = 0;

        void install(Window& w) {
            win = &w;
            id = w.InstallEventFilter(*this);
        }

        void detach() {
            if (win && id) win->RemoveEventFilter(id);
            win = nullptr;
            id = 0;
        }

        bool onKey(Window& w, KeyEvent& e) override {
            (void)w;
            if (!self) return false;
            if (e.type != EventType::KeyPress) return false;
            if (e.key != Key::Escape || e.isRepeat) return false;
            if (!self->escapeTogglesFullscreen()) return false;
            self->ToggleFullscreen();
            e.accept();
            return true;
        }
    };

    // Observes input on the native canvas child window and copies it into CanvasView's queue.
    // Always returns false: it is a tap, never an interceptor.
    struct CanvasView::InputHook : EventFilter {
        CanvasView* self = nullptr;
        Window* win = nullptr;
        Window::FilterId id = 0;

        void install(Window& w) {
            if (win == &w && id != 0) return;
            detach();
            win = &w;
            id = w.InstallEventFilter(*this);
        }

        void detach() {
            if (win && id) win->RemoveEventFilter(id);
            win = nullptr;
            id = 0;
        }

        void enqueueMouse(MouseEvent& e) {
            if (!self) return;
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Mouse;
            ev.mouse = e;
            self->enqueueInputEvent(ev);
        }

        bool onMouse(Window&, MouseEvent& e) override {
            enqueueMouse(e);
            return false;
        }

        bool onKey(Window&, KeyEvent& e) override {
            if (!self) return false;
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Key;
            ev.key = e;
            self->enqueueInputEvent(ev);
            return false;
        }

        bool onTouch(Window&, TouchEvent& e) override {
            if (!self) return false;
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Touch;
            ev.touch = e;
            self->enqueueInputEvent(ev);
            return false;
        }
    };

    struct CanvasView::FboState {
        unsigned fbo = 0;
        unsigned colorTex = 0;
        int width = 0;
        int height = 0;
        int pixelsW = 0;
        int pixelsH = 0;
        std::unique_ptr<UIRenderer> ui;
        std::unique_ptr<FontRenderer> font;
        std::unique_ptr<ImageStore> images;
        std::unique_ptr<Rhi::GlTextureSink> sink;
        FrameCollector collector;
        FrameCollector localCollector;
        std::vector<unsigned char> pixels;
        std::vector<unsigned char> work;
        ImageHandle hostHandle = 0;
        std::string key;
        bool pixelsDirty = false;
    };

    namespace {
        struct FboOverlayRoot {
            Widget* w = nullptr;
            bool ancestorFade = false;
            float offX = 0.0f;
            float offY = 0.0f;
        };

        void PaintFboSubtree(FrameCollector& fc, const Theme* theme, Widget* w,
                             bool overlayPass, bool ancestorFade, float offX, float offY,
                             std::vector<FboOverlayRoot>& overlays,
                             float viewX, float viewY, float viewW, float viewH) {
            if (!w || !w->isVisible()) return;

            const bool fadeActive = ancestorFade || (!w->isEnabled() && w->fadesWhenDisabled());
            const float fadeMul = (fadeActive && theme) ? theme->disabledContentOpacity : 1.0f;

            if (!w->children().empty()) {
                if (auto* lb = dynamic_cast<LayoutBase*>(w)) lb->EnsureLayout();
            }

            if (!overlayPass && w->paintsOnTop()) {
                overlays.push_back(FboOverlayRoot{ w, fadeActive, offX, offY });
                return;
            }

            const float rawX = w->x(), rawY = w->y();
            const float wx = rawX - offX, wy = rawY - offY;
            const float ww = w->width(), wh = w->height();

            bool outsideView = false;
            if (ww > 0.0f && wh > 0.0f) {
                float vx0 = viewX, vy0 = viewY;
                float vx1 = viewX + viewW, vy1 = viewY + viewH;
                float clx = 0.0f, cly = 0.0f, clw = 0.0f, clh = 0.0f;
                if (fc.CurrentClip(clx, cly, clw, clh)) {
                    if (clx > vx0) vx0 = clx;
                    if (cly > vy0) vy0 = cly;
                    if (clx + clw < vx1) vx1 = clx + clw;
                    if (cly + clh < vy1) vy1 = cly + clh;
                }
                if (wx >= vx1 || wy >= vy1 || wx + ww <= vx0 || wy + wh <= vy0)
                    outsideView = true;
            }

            const float animOpacity = w->animationOpacity();
            const bool pushOpacity = animOpacity < 1.0f;
            const float animScale = w->scale();
            const float animRot = w->rotation();
            const bool pushTransform = (animScale != 1.0f || animRot != 0.0f);

            if (fadeMul < 1.0f) fc.PushOpacity(fadeMul);
            if (pushOpacity) fc.PushOpacity(animOpacity);
            if (pushTransform) {
                fc.PushTransform(rawX + ww * 0.5f, rawY + wh * 0.5f,
                                 animScale, animScale,
                                 animRot * 3.14159265358979f / 180.0f);
            }
            if (!outsideView) w->Paint(fc);

            float cx = 0.0f, cy = 0.0f, cw = 0.0f, ch = 0.0f;
            const bool clip = w->clipChildrenRect(cx, cy, cw, ch);
            if (clip) fc.PushClip(cx, cy, cw, ch);

            float sdx = 0.0f, sdy = 0.0f;
            const bool scrolls = w->childContentOffset(sdx, sdy);
            const float childOffX = offX + sdx;
            const float childOffY = offY + sdy;
            const bool pushTranslate = scrolls && (sdx != 0.0f || sdy != 0.0f);
            if (pushTranslate) fc.PushTranslate(-sdx, -sdy);

            const std::vector<Widget*>& kids = w->children();
            std::size_t i0 = 0, i1 = kids.size();
            if (auto* lb = dynamic_cast<LayoutBase*>(w)) {
                if (lb->linearSpanAxis() != 0) {
                    float vcx = 0.0f, vcy = 0.0f, vcw = 0.0f, vch = 0.0f;
                    const bool hasVis = fc.CurrentClip(vcx, vcy, vcw, vch);
                    float x0 = hasVis ? vcx : viewX;
                    float y0 = hasVis ? vcy : viewY;
                    float x1 = hasVis ? vcx + vcw : viewX + viewW;
                    float y1 = hasVis ? vcy + vch : viewY + viewH;
                    if (x1 > viewX + viewW) x1 = viewX + viewW;
                    if (y1 > viewY + viewH) y1 = viewY + viewH;
                    if (x1 < viewX) x1 = viewX;
                    if (y1 < viewY) y1 = viewY;
                    if (x0 < viewX) x0 = viewX;
                    if (y0 < viewY) y0 = viewY;
                    if (lb->linearSpanAxis() == 1)
                        lb->visibleLinearRange(y0 + childOffY, y1 + childOffY, i0, i1);
                    else
                        lb->visibleLinearRange(x0 + childOffX, x1 + childOffX, i0, i1);
                    if (i1 > kids.size()) i1 = kids.size();
                    if (i0 > i1) i0 = i1;
                }
            }
            for (std::size_t i = i0; i < i1; ++i) {
                PaintFboSubtree(fc, theme, kids[i], overlayPass, fadeActive,
                                childOffX, childOffY, overlays, viewX, viewY, viewW, viewH);
            }

            if (pushTranslate) fc.PopTransform();
            if (clip) fc.PopClip();
            if (pushTransform) fc.PopTransform();
            if (pushOpacity) fc.PopOpacity();
            if (fadeMul < 1.0f) fc.PopOpacity();
        }
    }

    CanvasView::CanvasView() {
        rt_ = std::make_unique<RenderThreadState>();
        markNativeSurface();

        ApplyTheme(Themes::Light());
    }

    void CanvasView::ApplyTheme(const Theme& t) {
        const CanvasStyle& s = t.canvas;
        if (s.background.a > 0.0f)  bg_ = s.background;
        if (s.borderColor.a > 0.0f) border_ = s.borderColor;
        if (s.borderWidth >= 0.0f)  borderW_ = s.borderWidth;
        updateBuiltinSurfaceSource();
        RequestWindowRedraw();
    }

    float CanvasView::hintWidth() const {
        if (prefWidth() > 0.0f) return prefWidth();
        return kDefaultW;
    }

    float CanvasView::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();
        return kDefaultH;
    }

    void* CanvasView::nativeHandle() const {
        if (!win_ || win_->IsClosed()) return nullptr;
        return win_->hwnd();
    }

    int CanvasView::canvasWidth() const {
        if (rt_ && t_canvasRenderThreadState == rt_.get()) {
            const int w = rt_->cachedWidth.load(std::memory_order_acquire);
            if (w > 0) return w;
        }
        if (win_ && !win_->IsClosed()) {
            int w = 0, h = 0;
            win_->GetClientSize(w, h);
            if (w > 0) return w;
        }
        // 窗口刚创建、客户区还没生效时（SetOnReady 就在这个窗口期触发），
        // 退回到建窗口时请求的尺寸，绝不能返回 0 —— 否则调用方拿 0 去建交换链。
        if (lastW_ > 0) return lastW_;
        return static_cast<int>(std::lround(width()));
    }

    int CanvasView::canvasHeight() const {
        if (rt_ && t_canvasRenderThreadState == rt_.get()) {
            const int h = rt_->cachedHeight.load(std::memory_order_acquire);
            if (h > 0) return h;
        }
        if (win_ && !win_->IsClosed()) {
            int w = 0, h = 0;
            win_->GetClientSize(w, h);
            if (h > 0) return h;
        }
        if (lastH_ > 0) return lastH_;
        return static_cast<int>(std::lround(height()));
    }

    void CanvasView::SetOnReady(SelfAction cb) {
        if (rejectIfMovedFrom(__func__)) return;
        onReady_ = std::move(cb);
    }

    void CanvasView::SetOnResized(SelfAction cb) {
        if (rejectIfMovedFrom(__func__)) return;
        onResized_ = std::move(cb);
    }

    void CanvasView::SetOnWindowModeChanged(SelfAction cb) {
        if (rejectIfMovedFrom(__func__)) return;
        onWindowModeChanged_ = std::move(cb);
    }

    void CanvasView::SetOnFullscreenChanged(SelfAction cb) {
        if (rejectIfMovedFrom(__func__)) return;
        onFullscreenChanged_ = std::move(cb);
    }

    void CanvasView::SetRenderer(std::shared_ptr<ICanvasRenderer> renderer) {
        if (rejectIfMovedFrom(__func__)) return;
        if (renderer_ == renderer) return;
        renderer_ = std::move(renderer);

        if (!win_ || win_->IsClosed()) {
            if (fbo_) {
                fbo_->hostHandle = 0;
                fbo_->pixelsDirty = false;
            }
            RequestWindowRedraw();
            return;
        }

        releaseCanvas();
        RequestWindowRedraw();
    }

    void CanvasView::SetBuiltinRenderer(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (builtinRenderer_ == on) return;
        builtinRenderer_ = on;

        if (win_ && !win_->IsClosed()) {
            releaseCanvas();
        }
        if (fbo_) {
            fbo_->hostHandle = 0;
            fbo_->pixelsDirty = false;
        }
        RequestWindowRedraw();
    }

    void CanvasView::SetBackgroundColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        bg_ = c;
        updateBuiltinSurfaceSource();
        RequestWindowRedraw();
    }

    void CanvasView::SetBorder(float width, const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        borderW_ = (width > 0.0f) ? width : 0.0f;
        border_ = c;
        RequestWindowRedraw();
    }

    void CanvasView::updateBuiltinSurfaceSource() {
        if (!builtinRenderer_ || renderer_) return;
        if (!win_ || win_->IsClosed()) return;
        float ox = 0.0f, oy = 0.0f;
        if (windowMode_ == CanvasWindowMode::Embedded) {
            ox = static_cast<float>(lastX_);
            oy = static_cast<float>(lastY_);
        } else {
            absoluteRect(ox, oy);
        }
        WindowAccess::SetBuiltinCanvasSource(*win_, this, ox, oy, bg_);
    }

    void CanvasView::absoluteRect(float& ax, float& ay) const {
        ax = x();
        ay = y();
    }

    bool CanvasView::computeSurfaceRect(float& ox, float& oy,
                                        float& ow, float& oh) const {
        if (!isVisible() || width() <= 0.0f || height() <= 0.0f) return false;

        for (const Widget* p = parent(); p; p = p->parent())
            if (!p->isVisible()) return false;

        float x = 0.0f, y = 0.0f;
        absoluteRect(x, y);
        float w = width(), h = height();

        for (const Widget* p = parent(); p; p = p->parent()) {
            float rx = 0.0f, ry = 0.0f, rw = 0.0f, rh = 0.0f;
            if (!p->clipChildrenRect(rx, ry, rw, rh)) continue;
            const float x1 = std::max(x, rx);
            const float y1 = std::max(y, ry);
            const float x2 = std::min(x + w, rx + rw);
            const float y2 = std::min(y + h, ry + rh);
            if (x2 <= x1 || y2 <= y1) return false;
            x = x1; y = y1; w = x2 - x1; h = y2 - y1;
        }

        if (w <= 0.0f || h <= 0.0f) return false;
        ox = x; oy = y; ow = w; oh = h;
        return true;
    }

    void CanvasView::ensureCanvas(int ix, int iy, int iw, int ih) {
        if (renderMode_ == CanvasRenderMode::TextureFbo) return;
        if (win_) {
            if (!win_->IsClosed()) return;
            win_.reset();
        }

        Window* host = window();
        if (!host || host->IsClosed()) return;

        const bool detached = (windowMode_ != CanvasWindowMode::Embedded);
        ChildKind kind;
        bool borderlessBirth;
        bool systemShadow;
        if (detached) {
            kind = ChildKind::Owned;
            borderlessBirth = (windowMode_ == CanvasWindowMode::Borderless);
            systemShadow = !borderlessBirth;
        } else {
            kind = (surface_ == CanvasSurface::Child)
                ? ChildKind::Embedded
                : ChildKind::Popup;
            borderlessBirth = true;
            systemShadow = false;
        }

        auto child = std::make_shared<Window>(*host, ix, iy, iw, ih, kind,
                                              borderlessBirth, systemShadow);

        if (renderer_) {
            if (!child->UseExternalRenderer(renderer_)) {
                ZEKIT_LOGW("widget",
                    "CanvasView: UseExternalRenderer rejected; falling back to "
                    "whole-surface external rendering");
                child->SetRenderEnabled(false);
            }
        } else if (builtinRenderer_) {
            Rhi::Api api = host->rendererApi();
            if (api == Rhi::Api::External) api = Rhi::DefaultApi();
            WindowAccess::PrepareBuiltinCanvasSurface(*child, api, host->gpuPreference());
            WindowAccess::SetBuiltinCanvasSource(*child, this,
                static_cast<float>(ix), static_cast<float>(iy), bg_);
        } else {
            child->SetRenderEnabled(false);
        }
        if (kind == ChildKind::Popup) {
            child->SetOpacity(1.0f);
        }
        child->Show();
        if (kind == ChildKind::Popup) {
            child->SetTopmost(false);
        }

        win_ = child;
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) ensureInputHook();

        if (detached) {
            int cw = 0, ch = 0;
            child->GetClientSize(cw, ch);
            lastX_ = ix;
            lastY_ = iy;
            lastW_ = (cw > 0) ? cw : iw;
            lastH_ = (ch > 0) ? ch : ih;
        } else {
            lastX_ = ix;
            lastY_ = iy;
            lastW_ = iw;
            lastH_ = ih;
        }
        winHidden_ = false;
        if (rt_) {
            rt_->cachedWidth.store(lastW_, std::memory_order_release);
            rt_->cachedHeight.store(lastH_, std::memory_order_release);
        }

        if (detached) applyStandaloneProps();

        if (onReady_) {
            SelfAction cb = onReady_;
            if (rt_ && rt_->loopRunning.load(std::memory_order_acquire) &&
                t_canvasRenderThreadState != rt_.get()) {
                InvokeOnRenderThread([this, cb] {
                    if (cb) cb(*this);
                });
            } else {
                cb(*this);
            }
        }
    }

    void CanvasView::releaseCanvas() {
        Release();
    }

    void CanvasView::applyStandaloneProps() {
        if (!win_ || win_->IsClosed()) return;

        if (!title_.empty()) win_->SetTitle(title_);

        if (windowMode_ == CanvasWindowMode::Borderless) win_->SetBorderlessResizable(true);

        if (fullscreenPending_ && !win_->IsFullscreen()) {
            win_->SetFullscreen(true);
            fullscreenPending_ = win_->IsFullscreen();
        }

        if (escTogglesFullscreen_) {
            if (!escHook_) escHook_ = std::make_shared<EscHook>();
            escHook_->self = this;
            escHook_->install(*win_);
        }
    }

    void CanvasView::syncStandaloneSurface() {
        if (escHook_) escHook_->self = this;
        if (inputHook_) inputHook_->self = this;

        if (win_ && win_->IsClosed()) {
            stopRenderThreadImpl(true);
            if (gl_) { gl_->Release(); gl_.reset(); }
            if (inputHook_) inputHook_->detach();
            escHook_ = nullptr;
            win_.reset();
            fullscreenPending_ = false;
            windowMode_ = CanvasWindowMode::Embedded;
            winHidden_ = false;
            lastX_ = lastY_ = lastW_ = lastH_ = 0;
            if (onWindowModeChanged_) onWindowModeChanged_(*this);
            RequestWindowRedraw();
            return;
        }

        if (!win_) {
            Window* host = window();
            if (!host || host->IsClosed()) return;
            const float w = (width() > 0.0f) ? width() : hintWidth();
            const float h = (height() > 0.0f) ? height() : hintHeight();
            ensureCanvas(static_cast<int>(std::lround(x())),
                         static_cast<int>(std::lround(y())),
                         std::max(1, static_cast<int>(std::lround(w))),
                         std::max(1, static_cast<int>(std::lround(h))));
            if (!win_) return;
            updateBuiltinSurfaceSource();
            tickFrame();
            return;
        }

        bool visible = isVisible();
        for (const Widget* p = parent(); p && visible; p = p->parent()) {
            if (!p->isVisible()) visible = false;
        }
        if (!visible) {
            if (!winHidden_) {
                pauseRenderThread();
                win_->Hide();
                winHidden_ = true;
                resumeRenderThread();
            }
            tickFrame();
            return;
        }
        if (winHidden_) {
            pauseRenderThread();
            win_->Show();
            winHidden_ = false;
            resumeRenderThread();
        }

        updateBuiltinSurfaceSource();

        int cw = 0, ch = 0;
        win_->GetClientSize(cw, ch);
        if (cw != lastW_ || ch != lastH_) {
            lastW_ = cw;
            lastH_ = ch;
            if (rt_) {
                rt_->cachedWidth.store(cw, std::memory_order_release);
                rt_->cachedHeight.store(ch, std::memory_order_release);
            }
            if (onResized_) {
                SelfAction cb = onResized_;
                if (rt_ && rt_->loopRunning.load(std::memory_order_acquire) &&
                    t_canvasRenderThreadState != rt_.get()) {
                    InvokeOnRenderThread([this, cb] {
                        if (cb) cb(*this);
                    });
                } else {
                    cb(*this);
                }
            }
        }

        tickFrame();
    }

    void CanvasView::SetWindowMode(CanvasWindowMode mode) {
        if (rejectIfMovedFrom(__func__)) return;
        if (windowMode_ == mode) return;

        windowMode_ = mode;
        if (windowMode_ == CanvasWindowMode::Embedded) fullscreenPending_ = false;

        releaseCanvas();

        if (onWindowModeChanged_) onWindowModeChanged_(*this);
        RequestWindowRedraw();
    }

    void CanvasView::SetWindowTitle(const std::string& title) {
        if (rejectIfMovedFrom(__func__)) return;
        title_ = title;
        if (win_ && !win_->IsClosed() && isWindowMode()) win_->SetTitle(title_);
    }

    void CanvasView::SetFullscreen(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (!isWindowMode()) { fullscreenPending_ = on; return; }
        if (!win_ || win_->IsClosed()) { fullscreenPending_ = on; return; }
        if (win_->IsFullscreen() == on) { fullscreenPending_ = on; return; }

        win_->SetFullscreen(on);
        const bool now = win_->IsFullscreen();
        fullscreenPending_ = now;
        if (now != on) return;

        if (onFullscreenChanged_) onFullscreenChanged_(*this);
        RequestWindowRedraw();
    }

    bool CanvasView::isFullscreen() const {
        if (win_ && !win_->IsClosed() && isWindowMode()) return win_->IsFullscreen();
        return fullscreenPending_;
    }

    void CanvasView::ToggleFullscreen() {
        if (rejectIfMovedFrom(__func__)) return;
        SetFullscreen(!isFullscreen());
    }

    void CanvasView::SetEscapeTogglesFullscreen(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (escTogglesFullscreen_ == on) return;
        escTogglesFullscreen_ = on;

        if (!win_ || win_->IsClosed()) return;
        if (on) {
            if (!escHook_) escHook_ = std::make_shared<EscHook>();
            escHook_->self = this;
            escHook_->install(*win_);
        } else if (escHook_) {
            escHook_->detach();
        }
    }

    void CanvasView::syncNativeSurface() {
        if (renderMode_ == CanvasRenderMode::TextureFbo) {
            syncFboSurface();
            return;
        }
        if (windowMode_ != CanvasWindowMode::Embedded) {
            syncStandaloneSurface();
            return;
        }
        if (inputHook_) inputHook_->self = this;

        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        if (!computeSurfaceRect(x, y, w, h)) {
            if (win_ && !win_->IsClosed() && !winHidden_) {
                pauseRenderThread();
                win_->Hide();
                winHidden_ = true;
                resumeRenderThread();
            }
            return;
        }

        const int vx = static_cast<int>(std::lround(x));
        const int vy = static_cast<int>(std::lround(y));
        const int vw = std::max(1, static_cast<int>(std::lround(w)));
        const int vh = std::max(1, static_cast<int>(std::lround(h)));

        if (!win_ || win_->IsClosed()) {
            if (win_ && win_->IsClosed()) {
                // Context belongs to the dead native window: destroy it on the render thread first.
                stopRenderThreadImpl(true);
                if (gl_) { gl_->Release(); gl_.reset(); }
            }
            ensureCanvas(vx, vy, vw, vh);
            return;
        }

        const bool moved = (vx != lastX_ || vy != lastY_);
        const bool resized = (vw != lastW_ || vh != lastH_);
        const bool needSync = moved || resized || winHidden_;

        // Serialize geometry changes with the dedicated render loop:
        // pause (loop stops touching the native surface) -> resize/reposition -> resume.
        if (needSync) pauseRenderThread();

        if (winHidden_) {
            win_->Show();
            winHidden_ = false;
        }
        if (moved) win_->SetPositionRelativeToHost(vx, vy);
        if (resized) win_->SetSize(vw, vh);

        lastX_ = vx;
        lastY_ = vy;
        lastW_ = vw;
        lastH_ = vh;
        if (rt_) {
            rt_->cachedWidth.store(vw, std::memory_order_release);
            rt_->cachedHeight.store(vh, std::memory_order_release);
        }

        updateBuiltinSurfaceSource();

        if (resized && onResized_) {
            SelfAction cb = onResized_;
            if (rt_ && rt_->loopRunning.load(std::memory_order_acquire) &&
                t_canvasRenderThreadState != rt_.get()) {
                // Runs on the render thread while paused: the paused loop still services tasks.
                InvokeOnRenderThread([this, cb] {
                    if (cb) cb(*this);
                });
            } else {
                cb(*this);
            }
        }

        if (needSync) resumeRenderThread();
    }

    CanvasView::~CanvasView() {
        if (isMovedFrom() || !rt_) return;
        stopRenderThreadImpl(true);
        if (gl_) {
            releaseFboResources();
            gl_->Release();
            gl_.reset();
        }
        releaseFboResources();
#  if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
        if (glDisplay_) {
            XCloseDisplay(static_cast<_XDisplay*>(glDisplay_));
            glDisplay_ = nullptr;
        }
#  endif
        detachInputHook();
        if (escHook_) {
            escHook_->detach();
            escHook_.reset();
        }
        if (win_ && !win_->IsClosed())
            WindowAccess::ClearBuiltinCanvasSource(*win_);
    }
    CanvasView::CanvasView(CanvasView&&) noexcept = default;

    bool CanvasView::CreateGLContext() {
        if (gl_ && gl_->IsValid()) return true;

        if (renderMode_ == CanvasRenderMode::TextureFbo) {
#if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
            void* hostDpy = Plat::X11DisplayHandle();
            Rhi::Gpu gpu = Rhi::Gpu::Auto;
            if (Window* host = window()) gpu = host->gpuPreference();
            auto gl = std::make_unique<GL::CanvasContext>();
            if (!gl->CreateOffscreen(hostDpy, 4, 6, true, gpu)
                && !gl->CreateOffscreen(hostDpy, 3, 3, true, gpu)
                && !gl->CreateOffscreen(hostDpy, 2, 1, false, gpu)) {
                ZEKIT_LOGW("gl",
                    "CanvasView: offscreen GL context unavailable; texture mode falls back to the placeholder");
                return false;
            }
            gl->MakeCurrent();
            gl->SetSwapInterval(swapInterval_);
            gl_ = std::move(gl);
            if (Window* host = window()) WindowAccess::MakeRenderContextCurrent(*host);
            return true;
#else
            ZEKIT_LOGW("gl", "CanvasView: offscreen GL context is not supported on this platform");
            return false;
#endif
        }

        if (!win_ || win_->IsClosed()) {
            float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
            if (!computeSurfaceRect(x, y, w, h)) return false;
            ensureCanvas(static_cast<int>(std::lround(x)),
                         static_cast<int>(std::lround(y)),
                         std::max(1, static_cast<int>(std::lround(w))),
                         std::max(1, static_cast<int>(std::lround(h))));
        }
        if (!win_ || win_->IsClosed()) return false;

#if defined(_WIN32)
        auto gl = std::make_unique<GL::GLContext>();
        HWND hwnd = static_cast<HWND>(win_->hwnd());
        if (!hwnd) return false;

        if (!gl->Create(hwnd, 3, 3, true)
            && !gl->Create(hwnd, 2, 1, false)) {
            return false;
        }
        gl->MakeCurrent();
        gl->SetSwapInterval(swapInterval_);
        gl_ = std::move(gl);
#elif defined(__linux__)
        void* hostDpy = Plat::X11DisplayHandle();
        void* dpy = hostDpy;
        void* ownDpy = nullptr;
#  if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
        // Use a private X11 connection for the canvas GL surface/present path:
        // software present (XPutImage) on the shared UI Display would hold the Xlib
        // lock and stall UI event/timer processing while the render thread swaps.
        if (auto* d = XOpenDisplay(nullptr)) {
            ownDpy = static_cast<void*>(d);
            dpy = ownDpy;
        }
        auto closeCanvasDisplay = [](void* d) {
            if (d) XCloseDisplay(static_cast<_XDisplay*>(d));
        };
#  else
        auto closeCanvasDisplay = [](void*) {};
#  endif
        unsigned long xid = Plat::X11WindowId(win_->hwnd());
        if (!dpy || xid == 0) {
            closeCanvasDisplay(ownDpy);
            ZEKIT_LOGE("gl", "Canvas: failed to create GL context: display=%s xid=0x%lx",
                dpy ? "ok" : "null", xid);
            return false;
        }

        auto gl = std::make_unique<GL::CanvasContext>();
        if (!gl->Create(dpy, xid, 3, 3, true)
            && !gl->Create(dpy, xid, 2, 1, false)) {
            closeCanvasDisplay(ownDpy);
            ZEKIT_LOGE("gl", "Canvas: failed to create EGL context (xid=0x%lx); "
                "the canvas will be empty", xid);
            return false;
        }
        gl->MakeCurrent();
        gl->SetSwapInterval(swapInterval_);
        gl_ = std::move(gl);
        if (glDisplay_ && glDisplay_ != ownDpy)
            closeCanvasDisplay(glDisplay_);
        glDisplay_ = ownDpy;
#else
        return false;
#endif
        // Context now exists: if the dedicated loop was requested, hand the context
        // over (DoneCurrent on this thread, MakeCurrent on the render thread).
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) {
            StartRenderThread();
        }
        return true;
    }

    bool CanvasView::isGLContextReady() const {
        return gl_ && gl_->IsValid();
    }

    bool CanvasView::MakeCurrent() {
        if (!rt_) return false;
        if (rt_->loopRunning.load(std::memory_order_acquire) &&
            t_canvasRenderThreadState != rt_.get()) {
            bool ok = false;
            if (!InvokeOnRenderThread([this, &ok] {
                    if (gl_ && gl_->IsValid()) {
                        gl_->MakeCurrent();
                        ok = true;
                    }
                })) {
                return false;
            }
            return ok;
        }
        if (!gl_ || !gl_->IsValid()) return false;
        gl_->MakeCurrent();
        return true;
    }

    void CanvasView::DoneCurrent() {
        if (!rt_) {
            if (gl_ && gl_->IsValid()) gl_->DoneCurrent();
            return;
        }
        if (rt_->loopRunning.load(std::memory_order_acquire) &&
            t_canvasRenderThreadState != rt_.get()) {
            InvokeOnRenderThread([this] {
                if (gl_ && gl_->IsValid()) gl_->DoneCurrent();
            });
            return;
        }
        if (gl_ && gl_->IsValid()) gl_->DoneCurrent();
    }

    void CanvasView::SwapBuffers() {
        if (!rt_) {
            if (gl_ && gl_->IsValid()) {
                gl_->MakeCurrent();
                gl_->SwapBuffers();
            }
            return;
        }
        if (rt_->loopRunning.load(std::memory_order_acquire) &&
            t_canvasRenderThreadState != rt_.get()) {
            InvokeOnRenderThread([this] {
                if (gl_ && gl_->IsValid()) {
                    gl_->MakeCurrent();
                    gl_->SwapBuffers();
                }
            });
            return;
        }
        if (!gl_ || !gl_->IsValid()) return;
        gl_->MakeCurrent();
        gl_->SwapBuffers();
    }

    void* CanvasView::procAddress(const char* name) const {
        if (!name || !isGLContextReady()) return nullptr;
#if defined(_WIN32)
        void* p = reinterpret_cast<void*>(::wglGetProcAddress(name));
        if (p && p != reinterpret_cast<void*>(1) && p != reinterpret_cast<void*>(2)
            && p != reinterpret_cast<void*>(3) && p != reinterpret_cast<void*>(-1)) {
            return p;
        }
        static HMODULE mod = ::LoadLibraryW(L"opengl32.dll");
        return mod ? reinterpret_cast<void*>(::GetProcAddress(mod, name)) : nullptr;
#elif defined(__linux__)
        using EglGetProcAddressFn = void* (*)(const char*);
        static EglGetProcAddressFn eglGetProc = []() -> EglGetProcAddressFn {
            void* h = ::dlopen("libEGL.so.1", RTLD_LAZY | RTLD_LOCAL);
            if (!h) h = ::dlopen("libEGL.so", RTLD_LAZY | RTLD_LOCAL);
            return h ? reinterpret_cast<EglGetProcAddressFn>(::dlsym(h, "eglGetProcAddress"))
                     : nullptr;
            }();
        if (eglGetProc) {
            if (void* p = eglGetProc(name)) return p;
        }
        static void* glLib = []() -> void* {
            void* h = ::dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);
            if (!h) h = ::dlopen("libGL.so", RTLD_LAZY | RTLD_LOCAL);
            return h;
            }();
        return glLib ? ::dlsym(glLib, name) : nullptr;
#else
        return nullptr;
#endif
    }

    void CanvasView::SetSwapInterval(int interval) {
        if (rejectIfMovedFrom(__func__)) return;
        swapInterval_ = (interval <= 0) ? 0 : 1;
        if (!gl_ || !gl_->IsValid()) return;
        if (rt_ && rt_->loopRunning.load(std::memory_order_acquire) &&
            t_canvasRenderThreadState != rt_.get()) {
            const int v = swapInterval_;
            InvokeOnRenderThread([this, v] {
                if (gl_ && gl_->IsValid()) {
                    gl_->MakeCurrent();
                    gl_->SetSwapInterval(v);
                }
            });
        } else {
            gl_->SetSwapInterval(swapInterval_);
        }
    }

    void CanvasView::SyncToHost() {
        syncNativeSurface();
    }

    void CanvasView::SetSurfaceKind(CanvasSurface kind) {
        if (rejectIfMovedFrom(__func__)) return;
        if (surface_ == kind) return;
        // Serialize with the render thread. Per the existing contract, changing the
        // surface kind after the window exists does not rebuild that window.
        if (rt_ && rt_->loopRunning.load(std::memory_order_acquire) &&
            t_canvasRenderThreadState != rt_.get()) {
            pauseRenderThread();
            surface_ = kind;
            resumeRenderThread();
        } else {
            surface_ = kind;
        }
    }

    void CanvasView::SetOnFrame(SelfAction1<double> cb) {
        if (rejectIfMovedFrom(__func__)) return;
        if (rt_) {
            std::lock_guard<std::mutex> lk(rt_->cbMutex);
            onFrame_ = std::move(cb);
        } else {
            onFrame_ = std::move(cb);
        }

        if (onFrame_) RequestWindowRedraw();
    }

    void CanvasView::SetRenderMode(CanvasRenderMode mode) {
        if (rejectIfMovedFrom(__func__)) return;
        if (renderMode_ == mode) return;

        releaseCanvas();
        renderMode_ = mode;
        RequestWindowRedraw();
    }

    bool CanvasView::ensureFboContext() {
        if (gl_ && gl_->IsValid()) return true;
        return CreateGLContext();
    }

    bool CanvasView::ensureFboResources() {
        if (!ensureFboContext()) return false;
        if (!gl_ || !gl_->IsValid()) return false;
        if (!fbo_) {
            fbo_ = std::make_unique<FboState>();
            static std::atomic<uint64_t> nextKey{ 0 };
            fbo_->key = ":canvas:fbo:" +
                std::to_string(nextKey.fetch_add(1, std::memory_order_relaxed) + 1);
        }
        if (fbo_->ui) return true;

        gl_->MakeCurrent();
        auto sink = std::make_unique<Rhi::GlTextureSink>();
        auto font = std::make_unique<FontRenderer>();
        font->SetTextureSink(sink.get());
        auto images = std::make_unique<ImageStore>();
        images->SetTextureSink(sink.get());
        auto ui = std::make_unique<UIRenderer>();

        const bool fontOk = font->Init();
        const bool uiOk = ui->Init();
        if (fontOk && uiOk) {
            fbo_->sink = std::move(sink);
            fbo_->font = std::move(font);
            fbo_->images = std::move(images);
            fbo_->ui = std::move(ui);
            if (Window* host = window()) WindowAccess::MakeRenderContextCurrent(*host);
            return true;
        }

        if (ui) ui->Shutdown();
        font->Shutdown();
        images->Shutdown();
        if (Window* host = window()) WindowAccess::MakeRenderContextCurrent(*host);
        ZEKIT_LOGW("gl", "CanvasView: failed to initialize texture-mode renderer");
        return false;
    }

    bool CanvasView::ensureFboTarget(int w, int h) {
        if (!fbo_ || !gl_ || !gl_->IsValid() || w <= 0 || h <= 0) return false;
        if (fbo_->fbo && fbo_->colorTex && fbo_->width == w && fbo_->height == h)
            return true;

        if (fbo_->fbo) {
            GLuint old = static_cast<GLuint>(fbo_->fbo);
            glDeleteFramebuffers(1, &old);
            fbo_->fbo = 0;
        }
        if (fbo_->colorTex) {
            GLuint old = static_cast<GLuint>(fbo_->colorTex);
            glDeleteTextures(1, &old);
            fbo_->colorTex = 0;
        }

        GLuint tex = 0, fb = 0;
        glGenTextures(1, &tex);
        if (!tex) return false;
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

        glGenFramebuffers(1, &fb);
        if (!fb) {
            glDeleteTextures(1, &tex);
            return false;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, fb);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, tex, 0);
        const bool complete =
            glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (!complete) {
            glDeleteFramebuffers(1, &fb);
            glDeleteTextures(1, &tex);
            return false;
        }

        fbo_->fbo = fb;
        fbo_->colorTex = tex;
        fbo_->width = w;
        fbo_->height = h;
        return true;
    }

    bool CanvasView::renderFboSurface(int vx, int vy, int w, int h) {
        if (!ensureFboResources()) return false;
        if (!fbo_ || !fbo_->ui || !fbo_->font || !fbo_->images) return false;
        if (!gl_ || !gl_->IsValid()) return false;

        Window* host = window();
        const Theme* theme = host ? &host->theme() : nullptr;

        gl_->MakeCurrent();

        FrameCollector& collect = fbo_->collector;
        collect.Clear();
        collect.SetFontRenderer(fbo_->font.get());
        collect.SetImageStore(fbo_->images.get());
        if (theme) collect.SetTheme(theme);
        fbo_->font->PumpReadyGlyphs(8);

        FillRect(collect, x(), y(), width(), height(), bg_);
        if (builtinRenderer_ && !renderer_) {
            std::vector<FboOverlayRoot> overlays;
            for (Widget* c : children()) {
                PaintFboSubtree(collect, theme, c, false, false, 0.0f, 0.0f,
                                overlays,
                                static_cast<float>(vx), static_cast<float>(vy),
                                static_cast<float>(w), static_cast<float>(h));
            }
            const std::vector<FboOverlayRoot> overlayCopy = overlays;
            for (const FboOverlayRoot& r : overlayCopy) {
                const bool tr = (r.offX != 0.0f || r.offY != 0.0f);
                if (tr) collect.PushTranslate(-r.offX, -r.offY);
                PaintFboSubtree(collect, theme, r.w, true, r.ancestorFade, r.offX, r.offY,
                                overlays,
                                static_cast<float>(vx), static_cast<float>(vy),
                                static_cast<float>(w), static_cast<float>(h));
                if (tr) collect.PopTransform();
            }
        }

        FrameCollector& local = fbo_->localCollector;
        local.Clear();
        local.AppendTranslated(collect, -static_cast<float>(vx), -static_cast<float>(vy));

        if (!ensureFboTarget(w, h)) {
            if (host) WindowAccess::MakeRenderContextCurrent(*host);
            return false;
        }

        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(fbo_->fbo));
        glViewport(0, 0, w, h);
        glDisable(GL_SCISSOR_TEST);
        const float alpha = std::max(0.0f, std::min(1.0f, bg_.a));
        glClearColor(bg_.r * alpha, bg_.g * alpha, bg_.b * alpha, alpha);
        glClear(GL_COLOR_BUFFER_BIT);
        if (!local.Empty()) fbo_->ui->Draw(local, w, h);

        fbo_->work.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, fbo_->work.data());
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        const std::size_t rowBytes = static_cast<std::size_t>(w) * 4u;
        unsigned char* base = fbo_->work.data();
        for (int y = 0; y < h / 2; ++y) {
            unsigned char* r0 = base + static_cast<std::size_t>(y) * rowBytes;
            unsigned char* r1 = base + static_cast<std::size_t>(h - 1 - y) * rowBytes;
            for (std::size_t i = 0; i < rowBytes; ++i) std::swap(r0[i], r1[i]);
        }
        for (int y = 0; y < h; ++y) {
            unsigned char* row = base + static_cast<std::size_t>(y) * rowBytes;
            for (int x = 0; x < w; ++x) {
                unsigned char* p = row + static_cast<std::size_t>(x) * 4u;
                const unsigned int pa = p[3];
                if (pa == 0) {
                    p[0] = p[1] = p[2] = p[3] = 0;
                } else if (pa != 255) {
                    p[0] = static_cast<unsigned char>(
                        std::min(255u, static_cast<unsigned>(p[0]) * 255u / pa));
                    p[1] = static_cast<unsigned char>(
                        std::min(255u, static_cast<unsigned>(p[1]) * 255u / pa));
                    p[2] = static_cast<unsigned char>(
                        std::min(255u, static_cast<unsigned>(p[2]) * 255u / pa));
                }
            }
        }

        const bool changed =
            fbo_->pixels.size() != fbo_->work.size() ||
            fbo_->pixelsW != w || fbo_->pixelsH != h ||
            (!fbo_->work.empty() &&
             std::memcmp(fbo_->pixels.data(), fbo_->work.data(), fbo_->work.size()) != 0);
        if (changed) {
            fbo_->pixels.swap(fbo_->work);
            fbo_->pixelsW = w;
            fbo_->pixelsH = h;
            fbo_->pixelsDirty = true;
        }

        if (host) WindowAccess::MakeRenderContextCurrent(*host);
        return true;
    }

    bool CanvasView::hostFboTextureValid() const {
        if (!fbo_ || fbo_->hostHandle == 0 || fbo_->pixelsW <= 0 || fbo_->pixelsH <= 0)
            return false;
        Window* host = window();
        if (!host || host->IsClosed()) return false;
        ImageStore* store = static_cast<ImageStore*>(WindowAccess::RenderImageStore(*host));
        if (!store) return false;
        if (store->FindByKey(fbo_->key) != fbo_->hostHandle) return false;
        const BackgroundImage* img = store->Get(fbo_->hostHandle);
        return img && img->width == fbo_->pixelsW && img->height == fbo_->pixelsH;
    }

    bool CanvasView::uploadFboToHost() {
        if (!fbo_ || fbo_->pixels.empty() || fbo_->pixelsW <= 0 || fbo_->pixelsH <= 0)
            return false;
        Window* host = window();
        if (!host || host->IsClosed()) return false;
        ImageStore* store = static_cast<ImageStore*>(WindowAccess::RenderImageStore(*host));
        if (!store) return false;
        if (!WindowAccess::MakeRenderContextCurrent(*host)) return false;

        const ImageHandle h = store->UpdateOrCreateRgba(
            fbo_->key, fbo_->pixelsW, fbo_->pixelsH,
            fbo_->pixels.data(), fbo_->pixelsW * 4);
        if (!h) return false;
        fbo_->hostHandle = h;
        fbo_->pixelsDirty = false;
        InvalidatePaint();
        host->RequestRedraw();
        return true;
    }

    void CanvasView::syncFboSurface() {
        if (inputHook_) inputHook_->self = this;
        if (rt_ && rt_->enabled.load(std::memory_order_acquire) &&
            !rt_->loopRunning.load(std::memory_order_acquire)) {
            consumeInputQueueOnRenderThread();
        }

        float rx = 0.0f, ry = 0.0f, rw = 0.0f, rh = 0.0f;
        if (!computeSurfaceRect(rx, ry, rw, rh)) return;

        const int vx = static_cast<int>(std::lround(rx));
        const int vy = static_cast<int>(std::lround(ry));
        const int vw = std::max(1, static_cast<int>(std::lround(rw)));
        const int vh = std::max(1, static_cast<int>(std::lround(rh)));

        const bool hadRect = (lastW_ > 0 && lastH_ > 0);
        const bool resized = hadRect && (vw != lastW_ || vh != lastH_);
        lastX_ = vx;
        lastY_ = vy;
        lastW_ = vw;
        lastH_ = vh;
        if (rt_) {
            rt_->cachedWidth.store(vw, std::memory_order_release);
            rt_->cachedHeight.store(vh, std::memory_order_release);
        }

        if (!builtinRenderer_ || renderer_) {
            if (fbo_) {
                fbo_->hostHandle = 0;
                fbo_->pixelsDirty = false;
            }
        } else if (renderFboSurface(vx, vy, vw, vh)) {
            const bool needUpload = fbo_->pixelsDirty || !hostFboTextureValid();
            if (needUpload) uploadFboToHost();
            if (fbo_->font && fbo_->font->HasGlyphWork()) {
                if (Window* host = window()) host->RequestRedraw();
            }
        }

        if (resized && onResized_) {
            SelfAction cb = onResized_;
            cb(*this);
        }
    }

    void CanvasView::releaseFboResources() {
        if (!fbo_) return;
        if (gl_ && gl_->IsValid()) gl_->MakeCurrent();
        if (fbo_->images) {
            fbo_->images->Shutdown();
            fbo_->images.reset();
        }
        if (fbo_->font) {
            fbo_->font->Shutdown();
            fbo_->font.reset();
        }
        if (fbo_->ui) {
            fbo_->ui->Shutdown();
            fbo_->ui.reset();
        }
        fbo_->sink.reset();
        if (gl_ && gl_->IsValid()) {
            if (fbo_->fbo) {
                GLuint old = static_cast<GLuint>(fbo_->fbo);
                glDeleteFramebuffers(1, &old);
                fbo_->fbo = 0;
            }
            if (fbo_->colorTex) {
                GLuint old = static_cast<GLuint>(fbo_->colorTex);
                glDeleteTextures(1, &old);
                fbo_->colorTex = 0;
            }
        } else {
            fbo_->fbo = 0;
            fbo_->colorTex = 0;
        }
        fbo_->width = 0;
        fbo_->height = 0;
        fbo_->pixels.clear();
        fbo_->work.clear();
        fbo_->pixelsW = 0;
        fbo_->pixelsH = 0;
        fbo_->collector.Clear();
        fbo_->localCollector.Clear();
        fbo_->hostHandle = 0;
        fbo_->pixelsDirty = false;
        if (!rt_ || t_canvasRenderThreadState != rt_.get()) {
            if (Window* host = window(); host && !host->IsClosed())
                WindowAccess::MakeRenderContextCurrent(*host);
        }
    }

    void CanvasView::PaintSurface(FrameCollector& fc) const {
        const float w = width(), h = height();
        if (w <= 0.0f || h <= 0.0f) return;

        FillRect(fc, x(), y(), w, h, bg_);

        AddCanvasBorder(fc, x(), y(), w, h, borderW_, border_);
    }

    void CanvasView::Paint(FrameCollector& fc) const {
        const float w = width(), h = height();
        if (w <= 0.0f || h <= 0.0f) return;

        if (renderMode_ == CanvasRenderMode::TextureFbo) {
            bool drew = false;
            if (builtinRenderer_ && !renderer_ && fbo_ && fbo_->hostHandle &&
                lastW_ > 0 && lastH_ > 0) {
                ImageStore* store = fc.GetImageStore();
                const BackgroundImage* img = store ? store->Get(fbo_->hostHandle) : nullptr;
                if (img && img->width > 0 && img->height > 0) {
                    drew = fc.AddImageHandle(
                        fbo_->hostHandle,
                        static_cast<float>(lastX_), static_cast<float>(lastY_),
                        static_cast<float>(lastW_), static_cast<float>(lastH_),
                        BgImageDrawMode::Stretch,
                        BgImageHAlign::Center, BgImageVAlign::Middle);
                }
            }
            if (!drew) FillRect(fc, x(), y(), w, h, bg_);
            AddCanvasBorder(fc, x(), y(), w, h, borderW_, border_);
            tickFrame();
            return;
        }

        // When the embedded native child window is live and visible it covers the
        // widget interior; the host-side placeholder only needs its border (kept
        // for the corners outside the child) instead of a full fill rect, which
        // saves a large software-rasterized quad on every host UI frame.
        const bool childCoversHost =
            windowMode_ == CanvasWindowMode::Embedded
            && win_ && !win_->IsClosed() && !winHidden_
            && !builtinRenderer_;
        if (childCoversHost) {
            AddCanvasBorder(fc, x(), y(), w, h, borderW_, border_);
        } else {
            PaintSurface(fc);
        }

        if (windowMode_ == CanvasWindowMode::Embedded) tickFrame();
    }

    void CanvasView::tickFrame() const {
        if (!onFrame_) return;
        // With the dedicated render thread enabled/active, frames are driven there;
        // the UI thread no longer invokes the user frame callback. Texture mode renders
        // through the host frame loop, so the UI thread always drives it there.
        if (rt_ && renderMode_ != CanvasRenderMode::TextureFbo) {
            const bool dedicated = rt_->enabled.load(std::memory_order_acquire)
                || rt_->loopRunning.load(std::memory_order_acquire)
                || rt_->alive.load(std::memory_order_acquire);
            if (dedicated) return;
        }

        const auto now = std::chrono::steady_clock::now();
        double dt = 1.0 / 60.0;
        if (frameTickValid_) {
            dt = std::chrono::duration<double>(now - lastFrameAt_).count();
            if (dt < 0.0) dt = 0.0;
            if (dt > 0.25) dt = 0.25;
        }
        frameTickValid_ = true;
        lastFrameAt_ = now;

        onFrame_(*const_cast<CanvasView*>(this), dt);

        if (onFrame_) {
            if (Kit::Window* host = window()) host->RequestFrameWake(8);
        }
    }

    bool CanvasView::wantsAnimationFrame() const {
        if (!onFrame_) return false;
        if (rt_ && renderMode_ != CanvasRenderMode::TextureFbo) {
            const bool dedicated = rt_->enabled.load(std::memory_order_acquire)
                || rt_->loopRunning.load(std::memory_order_acquire)
                || rt_->alive.load(std::memory_order_acquire);
            if (dedicated) return false;
        }
        return true;
    }

    bool CanvasView::HitTest(float x_, float y_) const {
        return isVisible() && x_ >= x() && x_ < x() + width()
            && y_ >= y() && y_ < y() + height();
    }

    // =====================================================================
    // Input queue
    // =====================================================================

    void CanvasView::enqueueInputEvent(const CanvasInputEvent& ev) const {
        if (!rt_) return;
        RenderThreadState& st = *rt_;
        if (!st.enabled.load(std::memory_order_acquire)) return;
        {
            std::lock_guard<std::mutex> lk(st.inputMutex);
            if (st.inputPending.size() >= kMaxQueuedInput) {
                st.inputDropped.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            st.inputPending.push_back(ev);
            st.inputEnqueued.fetch_add(1, std::memory_order_relaxed);
        }
    }

    void CanvasView::SetOnCanvasInput(std::function<void(const CanvasInputEvent&)> cb) {
        if (rejectIfMovedFrom(__func__)) return;
        if (!rt_) return;
        std::lock_guard<std::mutex> lk(rt_->cbMutex);
        onCanvasInput_ = std::move(cb);
    }

    uint64_t CanvasView::inputEventsEnqueued() const {
        return rt_ ? rt_->inputEnqueued.load(std::memory_order_relaxed) : 0;
    }

    uint64_t CanvasView::inputEventsConsumed() const {
        return rt_ ? rt_->inputConsumed.load(std::memory_order_relaxed) : 0;
    }

    uint64_t CanvasView::inputEventsDropped() const {
        return rt_ ? rt_->inputDropped.load(std::memory_order_relaxed) : 0;
    }

    void CanvasView::consumeInputQueueOnRenderThread() {
        RenderThreadState& st = *rt_;
        std::vector<CanvasInputEvent> local;
        {
            std::lock_guard<std::mutex> lk(st.inputMutex);
            if (st.inputPending.empty()) return;
            local.swap(st.inputPending);
        }
        std::function<void(const CanvasInputEvent&)> cb;
        {
            std::lock_guard<std::mutex> lk(st.cbMutex);
            cb = onCanvasInput_;
        }
        for (const CanvasInputEvent& ev : local) {
            st.inputConsumed.fetch_add(1, std::memory_order_relaxed);
            if (cb) cb(ev);
        }
    }

    void CanvasView::ensureInputHook() {
        if (!win_ || win_->IsClosed()) return;
        if (!inputHook_) inputHook_ = std::make_shared<InputHook>();
        inputHook_->self = this;
        inputHook_->install(*win_);
    }

    void CanvasView::detachInputHook() {
        if (inputHook_) inputHook_->detach();
    }

    bool CanvasView::OnMousePress(MouseEvent& e) {
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) {
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Mouse;
            ev.mouse = e;
            enqueueInputEvent(ev);
        }
        return false;
    }

    bool CanvasView::OnMouseRelease(MouseEvent& e) {
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) {
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Mouse;
            ev.mouse = e;
            enqueueInputEvent(ev);
        }
        return false;
    }

    bool CanvasView::OnMouseMove(MouseEvent& e) {
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) {
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Mouse;
            ev.mouse = e;
            enqueueInputEvent(ev);
        }
        return false;
    }

    bool CanvasView::OnMouseWheel(MouseEvent& e) {
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) {
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Mouse;
            ev.mouse = e;
            enqueueInputEvent(ev);
        }
        return false;
    }

    bool CanvasView::OnKeyPress(KeyEvent& e) {
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) {
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Key;
            ev.key = e;
            enqueueInputEvent(ev);
        }
        return false;
    }

    bool CanvasView::OnKeyRelease(KeyEvent& e) {
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) {
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Key;
            ev.key = e;
            enqueueInputEvent(ev);
        }
        return false;
    }

    bool CanvasView::OnCharInput(KeyEvent& e) {
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) {
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Key;
            ev.key = e;
            enqueueInputEvent(ev);
        }
        return false;
    }

    bool CanvasView::OnTouchBegin(TouchEvent& e) {
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) {
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Touch;
            ev.touch = e;
            enqueueInputEvent(ev);
        }
        return false;
    }

    bool CanvasView::OnTouchUpdate(TouchEvent& e) {
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) {
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Touch;
            ev.touch = e;
            enqueueInputEvent(ev);
        }
        return false;
    }

    bool CanvasView::OnTouchEnd(TouchEvent& e) {
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) {
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Touch;
            ev.touch = e;
            enqueueInputEvent(ev);
        }
        return false;
    }

    bool CanvasView::OnTouchCancel(TouchEvent& e) {
        if (rt_ && rt_->enabled.load(std::memory_order_acquire)) {
            CanvasInputEvent ev;
            ev.kind = CanvasInputKind::Touch;
            ev.touch = e;
            enqueueInputEvent(ev);
        }
        return false;
    }

    // =====================================================================
    // Dedicated render thread
    // =====================================================================

    void CanvasView::SetRenderThread(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (!rt_) return;
        const bool prev = rt_->enabled.exchange(on, std::memory_order_acq_rel);
        if (prev == on) return;
        if (on) {
            ensureInputHook();
            if (renderMode_ == CanvasRenderMode::TextureFbo) {
                ZEKIT_LOGD("render",
                    "CanvasView: dedicated render thread is not used in texture mode");
            } else if (gl_ && gl_->IsValid() && win_ && !win_->IsClosed()) {
                StartRenderThread();
            }
        } else {
            StopRenderThread();
        }
    }

    bool CanvasView::isRenderThreadEnabled() const {
        return rt_ && rt_->enabled.load(std::memory_order_acquire);
    }

    bool CanvasView::StartRenderThread() {
        if (!rt_) return false;
        if (renderMode_ == CanvasRenderMode::TextureFbo) return false;
        RenderThreadState& st = *rt_;
        std::lock_guard<std::mutex> life(st.lifeMutex);

        if (!gl_ || !gl_->IsValid() || !win_ || win_->IsClosed()) return false;
        if (st.thread.joinable()) {
            if (st.loopRunning.load(std::memory_order_acquire)) return true;
            // Previous loop exited on its own (context lost / exception): reclaim it.
            st.thread.join();
            st.alive.store(false, std::memory_order_release);
            st.loopRunning.store(false, std::memory_order_release);
        }

        // Context handoff, forward direction: unbind on the calling (UI) thread
        // before the render thread binds it with MakeCurrent(). WGL unbind point:
        // wglMakeCurrent(nullptr, nullptr) inside GLContext::DoneCurrent().
        gl_->DoneCurrent();

        {
            std::lock_guard<std::mutex> lk(st.loopMutex);
            st.pauseRequested = false;
            st.pausedAck = false;
            st.threadFinished = false;
            st.destroyOnExit = false;
            st.haveNextDue = false;
            st.pauseDepth = 0;
            st.tasksAccepting = true;
            st.stopRequested.store(false, std::memory_order_release);
        }
        st.stopped.store(false, std::memory_order_release);
        st.contextLost.store(false, std::memory_order_release);
        st.alive.store(true, std::memory_order_release);
        st.loopRunning.store(true, std::memory_order_release);
        ensureInputHook();

        try {
            st.thread = std::thread([this] { renderThreadMain(); });
        } catch (const std::exception& e) {
            st.alive.store(false, std::memory_order_release);
            st.loopRunning.store(false, std::memory_order_release);
            st.stopped.store(true, std::memory_order_release);
            {
                std::lock_guard<std::mutex> lk(st.loopMutex);
                st.tasksAccepting = false;
            }
            // Restore the context on the caller so the UI path still works.
            if (gl_ && gl_->IsValid()) gl_->MakeCurrent();
            ZEKIT_LOGE("render", "CanvasView: failed to start render thread: %s", e.what());
            return false;
        }
        return true;
    }

    void CanvasView::StopRenderThread() {
        stopRenderThreadImpl(false);
    }

    bool CanvasView::isRenderThreadRunning() const {
        return rt_ && rt_->loopRunning.load(std::memory_order_acquire);
    }

    void CanvasView::stopRenderThreadImpl(bool destroyContext) {
        if (!rt_) {
            if (destroyContext && gl_) { releaseFboResources(); gl_->Release(); gl_.reset(); }
            return;
        }
        RenderThreadState& st = *rt_;
        if (t_canvasRenderThreadState == &st) {
            // Called from inside the render thread: cannot join self; request stop.
            ZEKIT_LOGW("render",
                "CanvasView: StopRenderThread called from the render thread; requested stop without join");
            {
                std::lock_guard<std::mutex> lk(st.loopMutex);
                if (destroyContext) st.destroyOnExit = true;
                st.stopRequested.store(true, std::memory_order_release);
            }
            st.loopCv.notify_all();
            return;
        }

        std::lock_guard<std::mutex> life(st.lifeMutex);
        if (st.thread.joinable()) {
            {
                std::lock_guard<std::mutex> lk(st.loopMutex);
                st.tasksAccepting = false;
                if (destroyContext) st.destroyOnExit = true;
                st.pauseRequested = false;
                st.haveNextDue = false;
                st.stopRequested.store(true, std::memory_order_release);
            }
            st.loopCv.notify_all();
            st.thread.join();
            st.stopped.store(true, std::memory_order_release);
            {
                std::lock_guard<std::mutex> lk(st.loopMutex);
                st.pauseRequested = false;
                st.pausedAck = false;
                st.threadFinished = false;
                st.destroyOnExit = false;
                st.haveNextDue = false;
                st.pauseDepth = 0;
                st.stopRequested.store(false, std::memory_order_release);
                st.alive.store(false, std::memory_order_release);
                st.loopRunning.store(false, std::memory_order_release);
            }
            st.loopCv.notify_all();
        }

        if (destroyContext) {
            // Normal case: the render thread already released and cleared gl_.
            // Fallback for a context that never had a render thread (UI path).
            if (gl_) {
                releaseFboResources();
                gl_->Release();
                gl_.reset();
            }
            if (!rt_ || t_canvasRenderThreadState != rt_.get()) {
                if (Window* host = window(); host && !host->IsClosed())
                    WindowAccess::MakeRenderContextCurrent(*host);
            }
        } else if (gl_ && gl_->IsValid()) {
            // Reverse handoff: the render thread DoneCurrent()ed on exit; bind back on
            // the calling (UI) thread.
            gl_->MakeCurrent();
        }
    }

    void CanvasView::Release() {
        stopRenderThreadImpl(true);
        if (gl_) {
            releaseFboResources();
            gl_->Release();
            gl_.reset();
        }
        releaseFboResources();
        if (!rt_ || t_canvasRenderThreadState != rt_.get()) {
            if (Window* host = window(); host && !host->IsClosed())
                WindowAccess::MakeRenderContextCurrent(*host);
        }
#  if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
        if (glDisplay_) {
            XCloseDisplay(static_cast<_XDisplay*>(glDisplay_));
            glDisplay_ = nullptr;
        }
#  endif
        detachInputHook();
        if (escHook_) escHook_->detach();
        if (win_) {
            if (!win_->IsClosed()) WindowAccess::ClearBuiltinCanvasSource(*win_);
            win_.reset();
        }
        winHidden_ = false;
        lastX_ = lastY_ = lastW_ = lastH_ = 0;
        if (rt_) {
            rt_->cachedWidth.store(0, std::memory_order_release);
            rt_->cachedHeight.store(0, std::memory_order_release);
        }
    }

    void CanvasView::pauseRenderThread() {
        if (!rt_) return;
        RenderThreadState& st = *rt_;
        if (t_canvasRenderThreadState == &st) return; // already on the render thread
        if (!st.loopRunning.load(std::memory_order_acquire)) return;
        if (st.pauseDepth > 0) {
            ++st.pauseDepth;
            return;
        }
        std::unique_lock<std::mutex> lk(st.loopMutex);
        if (!st.loopRunning.load(std::memory_order_acquire) ||
            st.stopRequested.load(std::memory_order_acquire) || st.threadFinished) {
            return;
        }
        st.pauseRequested = true;
        st.loopCv.notify_all();
        st.loopCv.wait(lk, [&] {
            return st.pausedAck || st.stopRequested.load(std::memory_order_acquire)
                || st.threadFinished;
        });
        if (st.pausedAck) st.pauseDepth = 1;
        else st.pauseRequested = false;
    }

    void CanvasView::resumeRenderThread() {
        if (!rt_) return;
        RenderThreadState& st = *rt_;
        if (st.pauseDepth <= 0) return;
        --st.pauseDepth;
        if (st.pauseDepth > 0) return;
        {
            std::lock_guard<std::mutex> lk(st.loopMutex);
            st.pauseRequested = false;
            st.haveNextDue = false;
        }
        st.loopCv.notify_all();
    }

    void CanvasView::SetTargetFps(int fps) {
        if (rejectIfMovedFrom(__func__)) return;
        if (!rt_) return;
        if (fps < 0) fps = 0;
        {
            std::lock_guard<std::mutex> lk(rt_->loopMutex);
            rt_->targetFps.store(fps, std::memory_order_relaxed);
        }
        rt_->loopCv.notify_all();
    }

    int CanvasView::targetFps() const {
        return rt_ ? rt_->targetFps.load(std::memory_order_relaxed) : 0;
    }

    void CanvasView::RunOnRenderThread(std::function<void()> fn) {
        if (!fn) return;
        if (!rt_) {
            ZEKIT_LOGD("render", "CanvasView: render thread not started; RunOnRenderThread executes on caller thread");
            try { fn(); } catch (const std::exception& e) {
                ZEKIT_LOGE("render", "CanvasView: render task exception: %s", e.what());
            } catch (...) {
                ZEKIT_LOGE("render", "CanvasView: render task unknown exception");
            }
            return;
        }
        RenderThreadState& st = *rt_;
        if (t_canvasRenderThreadState == &st) {
            // Already on the render thread: run inline.
            fn();
            return;
        }

        auto task = std::make_shared<RenderThreadState::Task>();
        task->fn = std::move(fn);
        bool queued = false;
        {
            std::lock_guard<std::mutex> lk(st.loopMutex);
            if (st.tasksAccepting && st.loopRunning.load(std::memory_order_acquire)) {
                st.tasks.push_back(task);
                queued = true;
            }
        }
        if (queued) {
            st.loopCv.notify_all();
            return;
        }
        if (st.loopRunning.load(std::memory_order_acquire)) {
            // Loop is shutting down; wait for it to finish then run on the caller.
            std::unique_lock<std::mutex> lk(st.loopMutex);
            st.loopCv.wait(lk, [&] { return !st.loopRunning.load(std::memory_order_acquire); });
        }
        ZEKIT_LOGD("render", "CanvasView: render thread not running; RunOnRenderThread executes on caller thread");
        try {
            task->fn();
        } catch (const std::exception& e) {
            ZEKIT_LOGE("render", "CanvasView: render task exception: %s", e.what());
        } catch (...) {
            ZEKIT_LOGE("render", "CanvasView: render task unknown exception");
        }
    }

    bool CanvasView::InvokeOnRenderThread(std::function<void()> fn) {
        if (!fn) return true;
        if (!rt_) {
            try { fn(); } catch (const std::exception& e) {
                ZEKIT_LOGE("render", "CanvasView: render task exception: %s", e.what());
                return false;
            } catch (...) {
                ZEKIT_LOGE("render", "CanvasView: render task unknown exception");
                return false;
            }
            return true;
        }
        RenderThreadState& st = *rt_;
        if (t_canvasRenderThreadState == &st) {
            ZEKIT_LOGW("render",
                "CanvasView: InvokeOnRenderThread called from the render thread itself; rejected");
            return false;
        }

        auto task = std::make_shared<RenderThreadState::Task>();
        task->fn = std::move(fn);
        bool queued = false;
        {
            std::lock_guard<std::mutex> lk(st.loopMutex);
            if (st.tasksAccepting && st.loopRunning.load(std::memory_order_acquire)) {
                st.tasks.push_back(task);
                queued = true;
            }
        }
        if (queued) {
            st.loopCv.notify_all();
            std::unique_lock<std::mutex> lk(task->m);
            task->cv.wait(lk, [&] { return task->done; });
            return task->ok;
        }
        if (st.loopRunning.load(std::memory_order_acquire)) {
            std::unique_lock<std::mutex> lk(st.loopMutex);
            st.loopCv.wait(lk, [&] { return !st.loopRunning.load(std::memory_order_acquire); });
        }
        ZEKIT_LOGD("render", "CanvasView: render thread not started; InvokeOnRenderThread executes on caller thread");
        try {
            task->fn();
        } catch (const std::exception& e) {
            ZEKIT_LOGE("render", "CanvasView: render task exception: %s", e.what());
            return false;
        } catch (...) {
            ZEKIT_LOGE("render", "CanvasView: render task unknown exception");
            return false;
        }
        return true;
    }

    void CanvasView::SetOnRenderThreadRelease(SelfAction cb) {
        if (rejectIfMovedFrom(__func__)) return;
        if (!rt_) return;
        std::lock_guard<std::mutex> lk(rt_->cbMutex);
        onRenderRelease_ = std::move(cb);
    }

    double CanvasView::renderFps() const {
        return rt_ ? rt_->fps.load(std::memory_order_relaxed) : 0.0;
    }

    double CanvasView::lastFrameMs() const {
        return rt_ ? rt_->lastFrameMs.load(std::memory_order_relaxed) : 0.0;
    }

    uint64_t CanvasView::framesRendered() const {
        return rt_ ? rt_->frames.load(std::memory_order_relaxed) : 0;
    }

    void CanvasView::renderThreadMain() {
        RenderThreadState& st = *rt_;
        t_canvasRenderThreadState = &st;
        st.stopped.store(false, std::memory_order_release);

        // Context handoff, render-thread side: bind on this thread.
        if (gl_ && gl_->IsValid()) gl_->MakeCurrent();

        try {
            auto lastTick = std::chrono::steady_clock::now();
            bool haveTick = false;
            auto fpsT0 = std::chrono::steady_clock::now();
            uint64_t fpsCount = 0;

            for (;;) {
                bool runFrame = false;
                {
                    std::unique_lock<std::mutex> lk(st.loopMutex);
                    for (;;) {
                        if (st.stopRequested.load(std::memory_order_acquire)) break;

                        if (st.pauseRequested) {
                            st.pausedAck = true;
                            st.loopCv.notify_all();
                            while (st.pauseRequested &&
                                   !st.stopRequested.load(std::memory_order_acquire)) {
                                if (!st.tasks.empty()) {
                                    auto task = st.tasks.front();
                                    st.tasks.pop_front();
                                    lk.unlock();
                                    st.executeTask(task);
                                    lk.lock();
                                    continue;
                                }
                                st.loopCv.wait(lk, [&] {
                                    return st.stopRequested.load(std::memory_order_acquire) ||
                                        !st.pauseRequested || !st.tasks.empty();
                                });
                            }
                            st.pausedAck = false;
                            st.loopCv.notify_all();
                            if (st.stopRequested.load(std::memory_order_acquire)) break;
                            st.haveNextDue = false;
                            continue;
                        }

                        if (!st.tasks.empty()) {
                            auto task = st.tasks.front();
                            st.tasks.pop_front();
                            lk.unlock();
                            st.executeTask(task);
                            lk.lock();
                            continue;
                        }

                        const int fps = st.targetFps.load(std::memory_order_relaxed);
                        if (fps > 0) {
                            const auto now = std::chrono::steady_clock::now();
                            if (!st.haveNextDue) {
                                st.nextDue = now;
                                st.haveNextDue = true;
                            }
                            if (now < st.nextDue) {
                                // Absolute-deadline pacing with condition_variable::wait_until
                                // (no sleep_for drift); stop/pause/task/fps change wakes at once.
                                // libstdc++ maps steady_clock wait_until to
                                // pthread_cond_clockwait, whose TSan interceptor loses
                                // mutex ownership state in this toolchain. Keep absolute
                                // steady-clock deadlines (no drift) and express only the
                                // wait target as a system_clock time_point.
                                const auto waitTarget = std::chrono::system_clock::now()
                                    + std::chrono::duration_cast<std::chrono::system_clock::duration>(
                                        st.nextDue - now);
                                st.loopCv.wait_until(lk, waitTarget, [&] {
                                    return st.stopRequested.load(std::memory_order_acquire) ||
                                        st.pauseRequested ||
                                        st.targetFps.load(std::memory_order_relaxed) != fps ||
                                        !st.tasks.empty();
                                });
                                continue;
                            }
                        }

                        if (fps > 0) {
                            const auto now = std::chrono::steady_clock::now();
                            const auto period = std::chrono::nanoseconds(
                                1000000000LL / fps);
                            st.nextDue += period;
                            if (st.nextDue <= now) st.nextDue = now + period;
                        }

                        runFrame = true;
                        break;
                    }
                }
                if (st.stopRequested.load(std::memory_order_acquire)) break;
                if (!runFrame) continue;

                const auto frameStart = std::chrono::steady_clock::now();

                // Consume queued input at frame start (render thread).
                consumeInputQueueOnRenderThread();
                if (st.stopRequested.load(std::memory_order_acquire)) break;

                // Run queued render-thread tasks before the frame.
                st.drainAllTasks(true);
                if (st.stopRequested.load(std::memory_order_acquire)) break;

                if (!gl_ || !gl_->IsValid()) {
                    ZEKIT_LOGE("gl",
                        "CanvasView: render thread has no valid GL context; stopping loop");
                    st.requestStop();
                    break;
                }

                gl_->MakeCurrent();

                double dt = 1.0 / 60.0;
                if (haveTick) {
                    dt = std::chrono::duration<double>(frameStart - lastTick).count();
                    if (dt < 0.0) dt = 0.0;
                    if (dt > 0.25) dt = 0.25;
                }
                lastTick = frameStart;
                haveTick = true;

                SelfAction1<double> cb;
                {
                    std::lock_guard<std::mutex> lk(st.cbMutex);
                    cb = onFrame_;
                }
                if (cb) cb(*this, dt);

                if (st.stopRequested.load(std::memory_order_acquire)) break;
                const bool swapOk = gl_->SwapBuffersChecked();
                const auto frameEnd = std::chrono::steady_clock::now();
                const double ms =
                    std::chrono::duration<double, std::milli>(frameEnd - frameStart).count();
                st.frames.fetch_add(1, std::memory_order_relaxed);
                st.lastFrameMs.store(ms, std::memory_order_relaxed);
                ++fpsCount;
                const double fpsElapsed =
                    std::chrono::duration<double>(frameEnd - fpsT0).count();
                if (fpsElapsed > 1e-6) {
                    // Publish early estimates too, so renderFps() is non-zero
                    // right after the first frames; the window rolls every 0.25s.
                    st.fps.store(static_cast<double>(fpsCount) / fpsElapsed,
                                 std::memory_order_relaxed);
                    if (fpsElapsed >= 0.25) {
                        fpsT0 = frameEnd;
                        fpsCount = 0;
                    }
                }

                if (!swapOk) {
                    ZEKIT_LOGE("gl",
                        "CanvasView: render thread context lost (SwapBuffers failed); stopping loop");
                    st.contextLost.store(true, std::memory_order_release);
                    st.requestStop();
                    break;
                }
            }
        } catch (const std::exception& e) {
            ZEKIT_LOGE("render",
                "CanvasView: render thread exception: %s; stopping loop", e.what());
            st.requestStop();
        } catch (...) {
            ZEKIT_LOGE("render",
                "CanvasView: render thread unknown exception; stopping loop");
            st.requestStop();
        }

        // Cleanup on the render thread: drain queued tasks, invoke the user release
        // callback, unbind the context and (when Release/destructor requested it)
        // destroy the GL context on this thread.
        bool destroyCtx = false;
        try {
            {
                std::lock_guard<std::mutex> lk(st.loopMutex);
                destroyCtx = st.destroyOnExit;
            }
            {
                std::lock_guard<std::mutex> lk(st.loopMutex);
                st.tasksAccepting = false;
            }
            st.drainAllTasks(false);
            if (destroyCtx) {
                releaseFboResources();
                SelfAction releaseCb;
                {
                    std::lock_guard<std::mutex> lk(st.cbMutex);
                    releaseCb = onRenderRelease_;
                }
                if (releaseCb) {
                    try {
                        releaseCb(*this);
                    } catch (const std::exception& e) {
                        ZEKIT_LOGE("render",
                            "CanvasView: onRenderRelease exception: %s", e.what());
                    } catch (...) {
                        ZEKIT_LOGE("render", "CanvasView: onRenderRelease unknown exception");
                    }
                }
            }
            if (gl_ && gl_->IsValid()) gl_->DoneCurrent();
            if (destroyCtx && gl_) {
                gl_->Release();
                gl_.reset();
            }
        } catch (const std::exception& e) {
            ZEKIT_LOGE("render", "CanvasView: render thread cleanup exception: %s", e.what());
        } catch (...) {
            ZEKIT_LOGE("render", "CanvasView: render thread cleanup unknown exception");
        }

        t_canvasRenderThreadState = nullptr;
        st.stopped.store(true, std::memory_order_release);
        {
            std::lock_guard<std::mutex> lk(st.loopMutex);
            st.threadFinished = true;
            st.pausedAck = false;
            st.pauseRequested = false;
            st.alive.store(false, std::memory_order_release);
            st.loopRunning.store(false, std::memory_order_release);
        }
        st.loopCv.notify_all();
    }

}
