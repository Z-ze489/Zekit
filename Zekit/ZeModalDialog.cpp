
#include "pch.h"

#include <algorithm>
#include <string>
#include <utility>

#include "include/ZeModalDialog.h"
#include "include/ZeButton.h"
#include "include/Zekit.h"

#include "ZeFrameCollector.h"
#include "ZeDrawUtil.h"

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#if defined(_WIN32)
#  include <windows.h>
#endif

namespace Kit {

    namespace {
        constexpr const char* kSessionName = "\xC2\xA7""ModalSession";
    }

    // 友元访问器：查询按钮是否挂了 OnClick（不改变公开 API，仅新增私有友元声明）。
    struct ModalButtonAccess {
        static bool hasClickHandler(const Button& b) {
            return static_cast<bool>(b.onClick_) || static_cast<bool>(b.selfOnClick_);
        }
    };

    namespace {
        // 按“用户关闭请求”路径关闭对话框：先问对话框窗口上的 OnCloseRequest 钩子
        //（其中会调用用户注册的 onRequestClose 否决回调），放行后再关闭。
        bool RequestDialogClose(Window& dialog, const std::shared_ptr<detail::ModalState>& s) {
            if (!s || s->closed) return false;
            if (dialog.IsClosed()) return false;
            if (const std::function<bool(Window&)> ask = dialog.OnCloseRequest()) {
                if (!ask(dialog)) return false;
            }
            s->forceClose = true;
            dialog.Close();
            return true;
        }
    }

    class ModalSessionWidget : public Widget {
    public:
        class KeyFilter : public EventFilter {
        public:
            KeyFilter(ModalSessionWidget* owner,
                      const std::shared_ptr<detail::ModalState>& state)
                : owner_(owner), state_(state) {}

            bool onKey(Window& win, KeyEvent& e) override {
                if (e.type != EventType::KeyPress) return false;
                if (!owner_ || !owner_->isActive()) return false;

                std::shared_ptr<detail::ModalState> s = state_.lock();
                if (!s || !s->active) return false;

                switch (e.key) {
                case Key::Escape: {
                    e.accept();
                    // 优先触发 cancelButtonName 指定的取消按钮。
                    if (!s->cancelButtonName.empty() && s->content) {
                        if (Button* btn = s->content->FindWidgetDeep<Button>(s->cancelButtonName)) {
                            if (ModalButtonAccess::hasClickHandler(*btn)) {
                                btn->Activate();
                            } else {
                                // 按钮没有点击回调：等价于 Reject()（仍经过 onRequestClose 否决）。
                                RequestDialogClose(win, s);
                            }
                            return true;
                        }
                    }
                    // 未设置取消按钮（或找不到）：走用户关闭请求路径，必须经过 onRequestClose 否决。
                    RequestDialogClose(win, s);
                    return true;
                }

                case Key::Enter: {
                    if (s->defaultButtonName.empty()) return false;
                    e.accept();
                    Button* btn = s->content
                        ? s->content->FindWidgetDeep<Button>(s->defaultButtonName)
                        : nullptr;
                    if (btn) {
                        // 找到默认按钮：触发按钮本身（而不是直接跳过它调用 onAccepted）。
                        btn->Activate();
                    } else {
                        // 找不到：保持现有 onAccepted 行为。
                        if (s->onAccepted && s->content) s->onAccepted(*s->content);
                        s->forceClose = true;
                        win.Close();
                    }
                    return true;
                }

                default:
                    return false;
                }
            }

        private:
            ModalSessionWidget* owner_ = nullptr;
            std::weak_ptr<detail::ModalState> state_;
        };

        ModalSessionWidget() { SetVisible(false); }

        // 压入一层模态会话：宿主保持禁用/按钮禁用，宿主关闭钩子由会话统一拦截。
        void push(Window& host, Window& dialog, std::shared_ptr<detail::ModalState> state) {
            const bool first = stack_.empty();
            host_ = &host;
            if (first) {
                savedHostAsk_ = host.OnCloseRequest();
                savedMin_   = host.MinimizeButtonEnabled();
                savedMax_   = host.MaximizeButtonEnabled();
                savedClose_ = host.CloseButtonEnabled();
                sessionAsk_ = [this](Window& w) -> bool {
                    if (active_) {
#if defined(_WIN32)
                        ::MessageBeep(MB_ICONEXCLAMATION);
#else
                        (void)w;
#endif
                        return false;
                    }
                    return savedHostAsk_ ? savedHostAsk_(w) : true;
                };
            }

            if (state) {
                state->active = true;
                state->closed = false;
            }

            Layer layer;
            layer.dialog = &dialog;
            layer.state = std::move(state);
            layer.filter = std::make_unique<KeyFilter>(this, layer.state);
            dialog.InstallEventFilter(*layer.filter);
            stack_.push_back(std::move(layer));

            active_ = true;
            SetVisible(true);

            host.SetOnCloseRequest(sessionAsk_);
            host.SetMinimizeButtonEnabled(false);
            host.SetMaximizeButtonEnabled(false);
            host.SetCloseButtonEnabled(false);
        }

        // 弹出指定 state 所在的层（幂等；宿主已关闭时也不触碰宿主）。
        bool dismiss(const detail::ModalState* state) {
            std::size_t idx = stack_.size();
            if (state) {
                for (std::size_t i = stack_.size(); i-- > 0; ) {
                    if (stack_[i].state.get() == state) { idx = i; break; }
                }
            } else if (!stack_.empty()) {
                idx = stack_.size() - 1;
            }
            if (idx >= stack_.size()) {
                if (stack_.empty()) {
                    active_ = false;
                    SetVisible(false);
                }
                return false;
            }

            std::shared_ptr<detail::ModalState> removed = stack_[idx].state;
            std::unique_ptr<KeyFilter> filter = std::move(stack_[idx].filter);
            stack_.erase(stack_.begin() + static_cast<std::ptrdiff_t>(idx));
            if (removed) removed->active = false;
            filter.reset();

            const bool hostUsable = host_ != nullptr && !host_->IsClosed();
            if (stack_.empty()) {
                active_ = false;
                SetVisible(false);
                // 最后一层出栈：恢复宿主原始状态（关闭钩子 / 三个按钮 / 可用性）。
                if (hostUsable) {
                    host_->SetOnCloseRequest(savedHostAsk_);
                    host_->SetMinimizeButtonEnabled(savedMin_);
                    host_->SetMaximizeButtonEnabled(savedMax_);
                    host_->SetCloseButtonEnabled(savedClose_);
                    host_->SetEnabled(true);
                }
                savedHostAsk_ = nullptr;
                sessionAsk_ = nullptr;
                host_ = nullptr;
            } else if (hostUsable) {
                // 仍有外层模态：宿主保持禁用，并恢复当前栈顶的关闭拦截钩子。
                host_->SetOnCloseRequest(sessionAsk_);
            }
            return true;
        }

        bool isActive() const { return active_; }

        bool paintsOnTop() const override { return active_; }
        bool HitTest(float x, float y) const override {
            if (!active_) return false;
            if (const Window* w = window()) {
                return x >= 0.0f && y >= 0.0f
                    && x < static_cast<float>(const_cast<Window*>(w)->width())
                    && y < static_cast<float>(const_cast<Window*>(w)->height());
            }
            return false;
        }

        void Paint(FrameCollector& fc) const override {
            if (!active_) return;

            const Window* w = window();
            if (!w) return;
            const float winW = static_cast<float>(const_cast<Window*>(w)->width());
            const float winH = static_cast<float>(const_cast<Window*>(w)->height());
            if (winW <= 0.0f || winH <= 0.0f) return;

            bool draw = true;
            Color4f color{ 0.0f, 0.0f, 0.0f, 0.0f };
            if (!stack_.empty() && stack_.back().state) {
                const detail::ModalState& s = *stack_.back().state;
                draw = s.scrimEnabled;
                color = s.scrimColor;
            }
            if (!draw) return;

            if (color.a <= 0.0f) color = fc.GetTheme().modalDialog.scrimColor;
            if (color.a <= 0.0f) return;

            fc.ResetClip();
            drawutil::PaintRoundedRect(fc, 0.0f, 0.0f, winW, winH, 0.0f, color);
        }

    private:
        struct Layer {
            Window* dialog = nullptr;
            std::shared_ptr<detail::ModalState> state;
            std::unique_ptr<KeyFilter> filter;
        };

        Window* host_ = nullptr;
        std::vector<Layer> stack_;
        bool    active_ = false;
        std::function<bool(Window&)> savedHostAsk_;
        std::function<bool(Window&)> sessionAsk_;
        bool savedMin_ = true, savedMax_ = true, savedClose_ = true;
    };

    namespace {
        ModalSessionWidget* findSession(Window& host) {
            Widget* w = host.FindWidget<Widget>(kSessionName);
            return static_cast<ModalSessionWidget*>(w);
        }

        ModalSessionWidget* ensureSession(Window& host) {
            if (ModalSessionWidget* s = findSession(host)) return s;
            ModalSessionWidget sess;
            sess.SetObjectName(kSessionName);
            ModalSessionWidget& ref = host.AddWidget(std::move(sess));
            return &ref;
        }

        void EmitSound(const std::shared_ptr<detail::ModalState>& st) {
            if (!st || !st->soundEnabled) return;
            if (st->soundProfile == SoundProfile::None) return;

            if (st->onSoundRequest && st->onSoundRequest(st->soundProfile)) return;

#if defined(_WIN32)
            UINT type = MB_OK;
            switch (st->soundProfile) {
            case SoundProfile::Info:     type = MB_ICONASTERISK; break;
            case SoundProfile::Question: type = MB_ICONQUESTION; break;
            case SoundProfile::Warning:  type = MB_ICONWARNING;  break;
            case SoundProfile::Error:    type = MB_ICONHAND;     break;
            case SoundProfile::Success:  type = MB_ICONASTERISK; break;
            case SoundProfile::None:     return;
            }
            if (!st->soundFile.empty()) type = MB_OK;
            ::MessageBeep(type);
#endif
        }
    }

    ModalDialog ModalDialog::Show(Window& host) {
        return Show(host, Options());
    }

    ModalDialog ModalDialog::Show(Window& host, Options opt) {
        ModalDialog dlg;
        dlg.m_state = std::make_shared<detail::ModalState>();

        auto& st = *dlg.m_state;
        st.host = &host;
        st.title = opt.title;
        st.scrimEnabled = opt.scrim;
        st.soundEnabled = opt.sound;
        st.soundProfile = opt.soundProfile;

        const int w = static_cast<int>(std::max(opt.width, 120.0f));
        const int h = static_cast<int>(std::max(opt.height, 60.0f));
        Window& win = host.CreateChildWindow(0, 0, w, h, ChildKind::Owned);
        if (win.IsClosed()) {
            st.win = nullptr;
            return dlg;
        }
        st.win = &win;

        win.SetTitle(opt.title);
        win.SetResizable(opt.resizable);

        Panel content;
        content.SetPadding(16.0f, 14.0f);
        content.SetGap(10.0f, 10.0f);
        Panel& c = win.AddWidget(std::move(content));
        st.content = &c;

        win.CenterInHost();

        ModalSessionWidget* sess = ensureSession(host);
        sess->push(host, win, dlg.m_state);

        Window* hostPtr = &host;
        std::weak_ptr<detail::ModalState> wst = dlg.m_state;
        win.SetOnClosed([hostPtr, wst](Window&) {
            auto s = wst.lock();
            if (s) s->active = false;

            // 宿主析构/已关闭时不触碰宿主对象（IsClosed 在析构期也返回 true），
            // 避免子窗口销毁回调访问半销毁的宿主；ModalState 自身仍完成幂等清理。
            if (hostPtr && !hostPtr->IsClosed()) {
                if (ModalSessionWidget* sess = findSession(*hostPtr))
                    sess->dismiss(s ? s.get() : nullptr);
            }

            if (!s || s->closed) return;
            s->closed = true;
            if (s->onClosed && s->content) s->onClosed(*s->content);
        });

        win.SetOnCloseRequest([wst](Window&) -> bool {
            auto s = wst.lock();
            if (!s) return true;
            if (s->forceClose) return true;
            if (!s->onRequestClose) return true;
            if (s->content) return s->onRequestClose(*s->content);
            return true;
        });

        host.SetEnabled(false);

        EmitSound(dlg.m_state);

        return dlg;
    }

    void ModalDialog::SetTitle(std::string title) {
        if (!m_state || !m_state->win) return;
        m_state->title = std::move(title);
        m_state->win->SetTitle(m_state->title);
    }

    const std::string& ModalDialog::title() const {
        static const std::string kEmpty;
        return m_state ? m_state->title : kEmpty;
    }

    void ModalDialog::SetWindowSize(float w, float h) {
        if (!m_state || !m_state->win) return;
        m_state->win->SetSize(static_cast<int>(std::max(w, 120.0f)),
                              static_cast<int>(std::max(h, 60.0f)));
    }

    float ModalDialog::windowWidth() const {
        if (!m_state || !m_state->win) return 0.0f;
        int w = 0, h = 0;
        m_state->win->GetClientSize(w, h);
        return static_cast<float>(w);
    }

    float ModalDialog::windowHeight() const {
        if (!m_state || !m_state->win) return 0.0f;
        int w = 0, h = 0;
        m_state->win->GetClientSize(w, h);
        return static_cast<float>(h);
    }

    void ModalDialog::CenterInHost() {
        if (!m_state || !m_state->win) return;
        m_state->win->CenterInHost();
    }

    void ModalDialog::SetResizable(bool on) {
        if (!m_state || !m_state->win) return;
        m_state->win->SetResizable(on);
    }

    bool ModalDialog::isOpen() const {
        return m_state && m_state->win && !m_state->win->IsClosed();
    }

    void ModalDialog::Close() {
        if (!m_state || !m_state->win) return;
        m_state->win->Close();
    }

    void ModalDialog::Accept() {
        if (!m_state) return;
        if (m_state->onAccepted && m_state->content) m_state->onAccepted(*m_state->content);
        m_state->forceClose = true;
        Close();
    }

    void ModalDialog::Reject() {
        if (!m_state || !m_state->win) return;
        // Reject 走 OnRequestClose 钩子（可被否决），而不是程序化强制 Close()。
        RequestDialogClose(*m_state->win, m_state);
    }

    void ModalDialog::SetClosable(bool on) {
        if (!m_state || !m_state->win) return;
        m_state->closable = on;
        m_state->win->SetCloseButtonEnabled(on);
    }

    bool ModalDialog::isClosable() const {
        return m_state ? m_state->closable : false;
    }

    void ModalDialog::SetScrimEnabled(bool on) {
        if (!m_state) return;
        m_state->scrimEnabled = on;
        if (m_state->host) m_state->host->RequestRedraw();
    }

    void ModalDialog::SetScrimColor(const Color4f& c) {
        if (!m_state) return;
        m_state->scrimColor = c;
        if (m_state->host) m_state->host->RequestRedraw();
    }

    bool ModalDialog::scrimEnabled() const {
        return m_state ? m_state->scrimEnabled : false;
    }

    void ModalDialog::SetSoundEnabled(bool on) { if (m_state) m_state->soundEnabled = on; }

    bool ModalDialog::soundEnabled() const { return m_state ? m_state->soundEnabled : false; }

    void ModalDialog::SetSoundProfile(SoundProfile p) { if (m_state) m_state->soundProfile = p; }

    SoundProfile ModalDialog::soundProfile() const {
        return m_state ? m_state->soundProfile : SoundProfile::Warning;
    }

    void ModalDialog::PlaySound() { EmitSound(m_state); }

    void ModalDialog::SetOnSoundRequest(std::function<bool(SoundProfile)> cb) {
        if (m_state) m_state->onSoundRequest = std::move(cb);
    }

    void ModalDialog::SetOnSoundFile(std::string path) {
        if (m_state) m_state->soundFile = std::move(path);
    }

    void ModalDialog::SetDefaultButtonName(std::string name) {
        if (m_state) m_state->defaultButtonName = std::move(name);
    }

    void ModalDialog::SetCancelButtonName(std::string name) {
        if (m_state) m_state->cancelButtonName = std::move(name);
    }

    void ModalDialog::SetOnClosed(SelfAction cb) {
        if (m_state) m_state->onClosed = std::move(cb);
    }

    void ModalDialog::SetOnAccepted(SelfAction cb) {
        if (m_state) m_state->onAccepted = std::move(cb);
    }

    void ModalDialog::SetOnRequestClose(std::function<bool(Widget&)> cb) {
        if (m_state) m_state->onRequestClose = std::move(cb);
    }

    Window* ModalDialog::nativeWindow() const {
        return m_state ? m_state->win : nullptr;
    }

    Widget* ModalDialog::sender() const {
        return m_state ? static_cast<Widget*>(m_state->content) : nullptr;
    }

}
