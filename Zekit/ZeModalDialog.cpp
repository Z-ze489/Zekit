
#include "pch.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "include/ZeModalDialog.h"
#include "include/ZeButton.h"
#include "include/ZeHBoxLayout.h"
#include "include/ZeTextEditBase.h"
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
        // 控件是否仍挂载在某窗口的控件树中（避免恢复焦点时解引用已销毁指针）。
        bool WidgetAliveInWindow(Window& win, Widget* target) {
            if (!target) return false;
            bool alive = false;
            win.VisitTree([&](Widget& w, int) {
                if (&w == target) alive = true;
            });
            return alive;
        }

        bool ContainsCI(const std::string& s, const char* needle) {
            if (!needle || !*needle) return false;
            std::string hay = s;
            for (char& c : hay)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            std::string nd = needle;
            for (char& c : nd)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            return hay.find(nd) != std::string::npos;
        }

        // “primary/default”按钮标记：显式样式标签名或 objectName 含 primary/default（大小写不敏感）。
        bool LooksPrimaryButton(const Button& b) {
            if (b.hasStyleTag()) {
                const std::string tn = b.styleTag().name();
                if (ContainsCI(tn, "primary") || ContainsCI(tn, "default")) return true;
            }
            const std::string& on = b.ObjectName();
            if (ContainsCI(on, "primary") || ContainsCI(on, "default")) return true;
            return false;
        }

        // 在内容子树内按“有效可见”（自身及所有祖先都可见）前序遍历可聚焦控件。
        void VisitVisibleFocusables(Widget& root,
            const std::function<void(Widget&)>& fn) {
            for (Widget* c : root.children()) {
                if (!c || !c->isVisible()) continue;
                fn(*c);
                VisitVisibleFocusables(*c, fn);
            }
        }

        // 优先 defaultButtonName；其次 primary 标记按钮；否则第一个可聚焦按钮/输入框；
        // 再否则第一个可聚焦控件；都没有返回 nullptr（由调用方把内容根作为可聚焦兜底）。
        Widget* FindInitialFocus(Panel& content, const detail::ModalState& st) {
            if (!st.defaultButtonName.empty()) {
                if (Button* b = content.FindWidgetDeep<Button>(st.defaultButtonName)) {
                    if (b->isVisible() && b->isFocusTarget()) return b;
                }
            }

            Button* firstBtn = nullptr;
            Button* primaryBtn = nullptr;
            Widget* firstControl = nullptr;   // 按钮或输入框 (TextEditBase)
            Widget* firstAny = nullptr;
            VisitVisibleFocusables(content, [&](Widget& w) {
                if (!w.isFocusTarget()) return;
                if (!firstAny) firstAny = &w;
                if (auto* b = dynamic_cast<Button*>(&w)) {
                    if (!firstBtn) firstBtn = b;
                    if (!primaryBtn && LooksPrimaryButton(*b)) primaryBtn = b;
                }
                if (!firstControl &&
                    (dynamic_cast<Button*>(&w) || dynamic_cast<TextEditBase*>(&w))) {
                    firstControl = &w;
                }
            });
            if (primaryBtn) return primaryBtn;
            if (firstControl) return firstControl;
            if (firstBtn) return firstBtn;
            return firstAny;
        }

        // 无 default 名时，Enter 可触发的 primary 默认动作按钮。
        Button* FindPrimaryActionButton(Panel& content, const detail::ModalState& st) {
            if (!st.defaultButtonName.empty()) {
                if (Button* b = content.FindWidgetDeep<Button>(st.defaultButtonName)) {
                    if (b->isVisible() && b->isFocusTarget()) return b;
                }
            }
            Button* primaryBtn = nullptr;
            VisitVisibleFocusables(content, [&](Widget& w) {
                if (!primaryBtn && w.isFocusTarget()) {
                    if (auto* b = dynamic_cast<Button*>(&w)) {
                        if (LooksPrimaryButton(*b)) primaryBtn = b;
                    }
                }
            });
            return primaryBtn;
        }

        // 当前焦点链上是否有文本编辑控件：Enter 应走字段语义（InputBox 提交等），不误触默认按钮。
        bool FocusInTextEditor(Window& win) {
            for (Widget* w = win.focusedWidget(); w; w = w->parent()) {
                if (dynamic_cast<TextEditBase*>(w)) return true;
            }
            return false;
        }

        // 让对话框获得其初始焦点（无可用控件时退到内容容器自身）。
        void FocusDialogInitial(Window& dialog, const std::shared_ptr<detail::ModalState>& st) {
            if (!st || !st->content) return;
            if (dialog.IsClosed()) return;
            Widget* target = FindInitialFocus(*st->content, *st);
            if (target) {
                st->content->SetFocusable(false);
                if (dialog.focusedWidget() != target) dialog.setFocusedWidget(target);
            } else {
                st->content->SetFocusable(true);
                if (dialog.focusedWidget() != st->content) dialog.setFocusedWidget(st->content);
            }
        }
    }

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

        // 收集内容子树内全部 Button（含按钮行内按钮）。
        void CollectContentButtons(Widget& root, std::vector<Button*>& out) {
            for (Widget* c : root.children()) {
                if (!c) continue;
                if (auto* b = dynamic_cast<Button*>(c)) out.push_back(b);
                CollectContentButtons(*c, out);
            }
        }

        // 模态按钮层级：默认按钮（defaultButtonName / 首个 primary 标记；否则首个按钮）保持 primary 实心，
        // 其余按钮改 ghost（主题浅底 + 1px 边框 + 正文色，hover 叠加 6% 前景）。
        void ConfigureModalButtons(detail::ModalState& st, Panel& content, const Theme& th) {
            std::vector<Button*> buttons;
            CollectContentButtons(content, buttons);
            if (buttons.empty()) return;

            Button* primary = nullptr;
            if (!st.defaultButtonName.empty()) {
                for (Button* b : buttons) {
                    if (b->ObjectName() == st.defaultButtonName) { primary = b; break; }
                }
            }
            if (!primary) {
                for (Button* b : buttons) {
                    if (LooksPrimaryButton(*b)) { primary = b; break; }
                }
            }
            if (!primary) primary = buttons.front();

            const auto& md = th.modalDialog;
            const Color4f ghostBg = (md.ghostBackground.a > 0.0f) ? md.ghostBackground : th.bg;
            const Color4f ghostBd = (md.ghostBorder.a > 0.0f) ? md.ghostBorder : th.border;
            const Color4f ghostFg = (md.ghostText.a > 0.0f) ? md.ghostText : th.text;
            const float hoverMix = (md.ghostHoverOverlay > 0.0f) ? md.ghostHoverOverlay : 0.06f;
            const Color4f hoverBg = drawutil::LerpColor(ghostBg, ghostFg, hoverMix);
            const Color4f pressBg = drawutil::LerpColor(ghostBg, ghostFg, hoverMix * 2.0f);

            for (Button* b : buttons) {
                b->ApplyTheme(th);
                BoxStyle& box = b->box();
                // 内容区左右各 15px + 1px 边框 = 外沿到文字 16px；宽度公式 text + 32 不会截断。
                box.padding.left = 15.0f;
                box.padding.right = 15.0f;
                for (int i = 0; i < 4; ++i) box.border.width[i] = 1.0f;
                box.shadow.enabled = false;
                box.outline.enabled = false;

                if (b != primary) {
                    auto setState = [&](WidgetState s, const Color4f& bg,
                                        const Color4f& bd, const Color4f& fg) {
                        ColorSet& c = box.colors.get(s);
                        c.background = bg;
                        c.border = bd;
                        c.text = fg;
                        c.decoration = fg;
                        ColorSet& tc = b->textStyle().colors.get(s);
                        tc.text = fg;
                        tc.decoration = fg;
                    };
                    setState(WidgetState::Normal, ghostBg, ghostBd, ghostFg);
                    setState(WidgetState::Hover, hoverBg, ghostBd, ghostFg);
                    setState(WidgetState::Pressed, pressBg, ghostBd, ghostFg);
                    setState(WidgetState::Focused, ghostBg, ghostBd, ghostFg);
                    setState(WidgetState::Disabled, ghostBg, th.border, th.muted);
                    setState(WidgetState::Loading, ghostBg, th.border, th.muted);
                }
                b->RequestWindowRedraw();
            }
        }

        // 按内容自然高度自适应模态窗；所有纯按钮行统一自然宽/右对齐/折行（窄卡片折两行）。
        void FitModalContent(detail::ModalState& st) {
            if (!st.win || !st.content) return;
            Window& win = *st.win;
            if (win.IsClosed()) return;
            Panel& content = *st.content;

            const Theme& th = win.theme();
            const auto& md = th.modalDialog;
            const float btnGap = (md.buttonGap > 0.0f) ? md.buttonGap : 20.0f;
            const float bodyGap = 12.0f;
            const float rowExtraTop = std::max(0.0f, btnGap - bodyGap);

            ConfigureModalButtons(st, content, th);

            // 找出内容内的纯按钮行，并判断按钮行之外是否还有正文内容（决定正文→按钮行间距）。
            bool hasBody = false;
            for (Widget* child : content.children()) {
                if (!child || !child->isVisible()) continue;
                bool isButtonRow = false;
                if (auto* row = dynamic_cast<HBoxLayout*>(child)) {
                    int buttons = 0;
                    bool onlyButtons = true;
                    for (Widget* c : row->children()) {
                        if (!c || !c->isVisible()) continue;
                        if (dynamic_cast<Button*>(c)) ++buttons;
                        else { onlyButtons = false; break; }
                    }
                    isButtonRow = onlyButtons && buttons >= 1;
                }
                if (!isButtonRow) hasBody = true;
            }

            content.Invalidate();
            for (Widget* child : content.children()) {
                auto* row = dynamic_cast<HBoxLayout*>(child);
                if (!row || !row->isVisible()) continue;
                int buttons = 0;
                bool onlyButtons = true;
                for (Widget* c : row->children()) {
                    if (!c || !c->isVisible()) continue;
                    if (dynamic_cast<Button*>(c)) ++buttons;
                    else { onlyButtons = false; break; }
                }
                if (onlyButtons && buttons >= 1) {
                    row->SetGap(8.0f, 8.0f);
                    row->SetJustify(JustifyContent::End);
                    row->SetAlign(AlignItems::Center);
                    row->SetButtonRowWrap(160.0f, 8.0f, 360.0f);
                    row->SetMargin(0.0f, hasBody ? rowExtraTop : 0.0f, 0.0f, 0.0f);
                    row->Invalidate();
                }
            }

            int cw = 0, ch = 0;
            win.GetClientSize(cw, ch);
            if (cw <= 0) cw = static_cast<int>(win.width());
            if (ch <= 0) ch = static_cast<int>(win.height());

            if (cw > 0) {
                const float needH = content.hintHeightFor(static_cast<float>(cw));
                int targetH = std::max(120, static_cast<int>(std::ceil(needH)));
                if (st.host && !st.host->IsClosed()) {
                    int hw = 0, hh = 0;
                    st.host->GetClientSize(hw, hh);
                    if (hh > 80) targetH = std::min(targetH, hh - 20);
                }
                if (targetH != ch && targetH != st.fittedHeight) {
                    st.fittedHeight = targetH;
                    win.SetSize(cw, targetH);
                } else if (targetH == ch) {
                    st.fittedHeight = targetH;
                }
            }
        }
    }

    // 自绘卡片 + 标题栏：ModalDialog 的无边框窗口内第一层。
    // 使用主题 modalDialog 令牌（background / borderColor / titleBarBackground / title / close*），
    // 标题按 "可用宽度 = 宽 - 左内边距 - 关闭按钮 - 间距" 省略，保证不会压到关闭按钮。
    class ModalChrome : public Widget {
    public:
        explicit ModalChrome(std::weak_ptr<detail::ModalState> state)
            : state_(std::move(state)) {}
        ModalChrome(ModalChrome&&) noexcept = default;

        float titleHeight() const {
            const Window* w = window();
            const float h = w ? w->theme().modalDialog.titleBarHeight : 0.0f;
            return h > 0.0f ? h : 50.0f;
        }

        bool HitTest(float px, float py) const override {
            if (px < x() || px >= x() + width() || py < y()) return false;
            return py < y() + titleHeight();
        }

        void Paint(FrameCollector& fc) const override {
            std::shared_ptr<detail::ModalState> st = state_.lock();
            if (!st || !window()) return;
            const float ox = x(), oy = y(), w = width(), h = height();
            if (w <= 0.0f || h <= 0.0f) return;

            const Theme& theme = fc.GetTheme();
            const auto& s = theme.modalDialog;
            const float th = titleHeight();
            float radius = (s.radius > 0.0f) ? s.radius : 0.0f;
            radius = std::min(radius, std::min(w, h) * 0.5f);

            const Color4f bg = (s.background.a > 0.0f) ? s.background : theme.surface;
            const Color4f bd = (s.borderColor.a > 0.0f) ? s.borderColor : theme.border;
            const Color4f tbg = (s.titleBarBackground.a > 0.0f) ? s.titleBarBackground : theme.bg;

            drawutil::PaintBox(fc, ox, oy, w, h, radius, 1.0f, bd, bg);

            // 标题栏背景：顶部圆角，下沿与内容区平直衔接
            const float rr = std::min(radius, th);
            drawutil::PaintRoundedRect(fc, ox, oy, w, th, rr, tbg);
            if (th > rr)
                drawutil::PaintRoundedRect(fc, ox, oy + rr, w, th - rr, 0.0f, tbg);

            const float titlePadL = (s.paddingLeft > 0.0f) ? s.paddingLeft : 20.0f;
            const float titlePadT = (s.paddingTop > 0.0f) ? s.paddingTop : 16.0f;
            const float closeSize = (s.closeSize > 0.0f) ? s.closeSize : 26.0f;
            const float closeInset = (s.closeInset >= 0.0f) ? s.closeInset : 12.0f;
            const float titleGap = 8.0f;
            const float avail = std::max(0.0f,
                w - titlePadL - closeSize - closeInset - titleGap);
            if (avail > 0.0f && !st->title.empty()) {
                const TextStyle& ts = s.title;
                const std::string shown =
                    drawutil::EllipsizeToWidth(fc, st->title, ts.font, avail);
                if (!shown.empty()) {
                    const TextMetrics tm = fc.MeasureText(shown, ts.font);
                    Color4f tc = ts.colors.get(WidgetState::Normal).text;
                    const float tx = ox + titlePadL;
                    // 标题文字块顶部距卡片顶 16px（与 token 一致）；标题栏 50px 内垂直居中感一致。
                    float ty = oy + titlePadT;
                    if (ty + tm.height > oy + th)
                        ty = oy + std::max(0.0f, (th - tm.height) * 0.5f);
                    fc.AddText(shown, ts.font, tx, ty + tm.ascent, tc);
                }
            }

            if (st->closable) {
                const float bx = ox + w - closeInset - closeSize;
                const float by = oy + closeInset;
                if (hoverClose_) {
                    Color4f hb = s.closeHoverBackground;
                    if (hb.a <= 0.0f) hb = theme.text.withAlpha(0.08f);
                    drawutil::PaintRoundedRect(fc, bx, by, closeSize, closeSize, 6.0f, hb);
                }
                Color4f cc = hoverClose_ ? s.closeHoverColor : s.closeColor;
                if (cc.a <= 0.0f) cc = hoverClose_ ? theme.text : theme.muted;
                const float cx = bx + closeSize * 0.5f;
                const float cy = by + closeSize * 0.5f;
                const float half = 6.0f;   // 12px diagonal strokes, 26x26 hit box at 12,12
                const float thick = 1.6f;
                drawutil::PaintThickSegment(fc, cx - half, cy - half, cx + half, cy + half, thick, cc);
                drawutil::PaintThickSegment(fc, cx - half, cy + half, cx + half, cy - half, thick, cc);
            }
        }

        bool OnMousePress(MouseEvent& e) override {
            if (e.button != MouseButton::Left) return false;
            std::shared_ptr<detail::ModalState> st = state_.lock();
            if (!st || !window()) return false;
            if (st->closable && inClose(e.x, e.y)) {
                pressedClose_ = true;
                return true;
            }
            pressedClose_ = false;
            window()->StartWindowDrag();
            return true;
        }

        bool OnMouseMove(MouseEvent& e) override {
            std::shared_ptr<detail::ModalState> st = state_.lock();
            const bool hot = st && st->closable && inClose(e.x, e.y);
            if (hot != hoverClose_) {
                hoverClose_ = hot;
                if (Window* w = window()) w->RequestRedraw();
            }
            return hoverClose_;
        }

        bool OnMouseRelease(MouseEvent& e) override {
            if (e.button != MouseButton::Left) return false;
            if (!pressedClose_) return false;
            pressedClose_ = false;
            std::shared_ptr<detail::ModalState> st = state_.lock();
            if (st && st->closable && inClose(e.x, e.y) && window())
                RequestDialogClose(*window(), st);
            return true;
        }

        void OnMouseLeave() override {
            if (!hoverClose_ && !pressedClose_) return;
            hoverClose_ = false;
            pressedClose_ = false;
            if (Window* w = window()) w->RequestRedraw();
        }

    private:
        bool inClose(float px, float py) const {
            float closeSize = 26.0f;
            float closeInset = 12.0f;
            if (const Window* w = window()) {
                const auto& s = w->theme().modalDialog;
                if (s.closeSize > 0.0f) closeSize = s.closeSize;
                if (s.closeInset >= 0.0f) closeInset = s.closeInset;
            }
            const float bx = x() + width() - closeInset - closeSize;
            const float by = y() + closeInset;
            return px >= bx && px < bx + closeSize
                && py >= by && py < by + closeSize;
        }

        std::weak_ptr<detail::ModalState> state_;
        bool hoverClose_ = false;
        bool pressedClose_ = false;
    };

    // 内容根：铺满窗口但把标题栏区域让给 ModalChrome（点击标题栏不被内容根截走）。
    class ModalContentPanel : public Panel {
    public:
        ModalContentPanel() = default;
        ModalContentPanel(ModalContentPanel&&) noexcept = default;
        explicit ModalContentPanel(float titleH) : titleH_(titleH) {}

        bool HitTest(float px, float py) const override {
            if (py < y() + titleH_) return false;
            return px >= x() && px < x() + width() && py >= y() && py < y() + height();
        }

    private:
        float titleH_ = 50.0f;
    };

    class ModalSessionWidget : public Widget {
    public:
        class KeyFilter : public EventFilter {
        public:
            KeyFilter(ModalSessionWidget* owner,
                      const std::shared_ptr<detail::ModalState>& state)
                : owner_(owner), state_(state) {}

            bool onKey(Window& win, KeyEvent& e) override {
                if (!owner_ || !owner_->isActive()) return false;

                std::shared_ptr<detail::ModalState> s = state_.lock();
                if (!s || !s->active) return false;

                // 嵌套模态：只有最顶层对话框响应键盘；下层对话框即便收到注入事件也吞掉。
                if (!owner_->isTopDialog(&win)) {
                    e.accept();
                    return true;
                }

                if (e.type != EventType::KeyPress) return false;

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
                    // 文本编辑控件内 Enter 保持字段语义（InputBox 提交 / TextArea 换行等），
                    // 不误触默认按钮。
                    if (FocusInTextEditor(win)) return false;

                    if (!s->defaultButtonName.empty()) {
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

                    // 未显式设置 defaultButtonName：焦点在按钮上时让按钮自身处理 Enter；
                    // 否则若有 primary 标记按钮则触发它。
                    Widget* focused = win.focusedWidget();
                    if (focused && dynamic_cast<Button*>(focused)) return false;
                    if (s->content) {
                        if (Button* primary = FindPrimaryActionButton(*s->content, *s)) {
                            if (primary->isEnabled()) {
                                e.accept();
                                primary->Activate();
                                return true;
                            }
                        }
                    }
                    return false;
                }

                default:
                    return false;
                }
            }

        private:
            ModalSessionWidget* owner_ = nullptr;
            std::weak_ptr<detail::ModalState> state_;
        };

        // 宿主的模态键盘门禁：模态期间背景窗口的按键（含注入的 Tab）一律吞掉，
        // 防止背景焦点链被重新激活。
        class HostBlockFilter : public EventFilter {
        public:
            explicit HostBlockFilter(ModalSessionWidget* owner) : owner_(owner) {}
            bool onKey(Window&, KeyEvent& e) override {
                if (owner_ && owner_->isActive()) {
                    e.accept();
                    return true;
                }
                return false;
            }
        private:
            ModalSessionWidget* owner_ = nullptr;
        };

        ModalSessionWidget() { SetVisible(false); }

        // 压入一层模态会话：宿主保持禁用/按钮禁用，宿主关闭钩子由会话统一拦截。
        // 焦点：第一层保存宿主焦点并清空宿主焦点；嵌套层挂起当前顶层对话框焦点。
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
                // 保存打开前的背景焦点并清除，模态期间背景不装焦点（不画光标/焦点环）。
                hostPrevFocus_ = host.focusedWidget();
                host.setFocusedWidget(nullptr);

                if (!hostFilter_) {
                    hostFilter_ = std::make_unique<HostBlockFilter>(this);
                    hostFilterId_ = host.InstallEventFilter(*hostFilter_);
                }
            } else {
                // 嵌套模态：挂起当前顶层对话框的焦点，关闭顶层后归还。
                Layer& top = stack_.back();
                if (top.dialog && !top.dialog->IsClosed()) {
                    top.suspendedFocus = top.dialog->focusedWidget();
                    top.hasSuspendedFocus = top.suspendedFocus != nullptr;
                    top.dialog->setFocusedWidget(nullptr);
                }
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
            BumpHitIndexEpoch();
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
                BumpHitIndexEpoch();
                    BumpHitIndexEpoch();
                    SetVisible(false);
                }
                return false;
            }

            const bool wasTop = (idx + 1 == stack_.size());
            std::shared_ptr<detail::ModalState> removed = stack_[idx].state;
            Window* removedDialog = stack_[idx].dialog;
            std::unique_ptr<KeyFilter> filter = std::move(stack_[idx].filter);
            stack_.erase(stack_.begin() + static_cast<std::ptrdiff_t>(idx));
            if (removed) removed->active = false;
            filter.reset();

            // 被关闭的对话框不保留焦点状态。
            if (removedDialog) removedDialog->setFocusedWidget(nullptr);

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
                    // 焦点归还给打开前的背景控件（若仍存活）。
                    Widget* restore = hostPrevFocus_;
                    if (restore && WidgetAliveInWindow(*host_, restore))
                        host_->setFocusedWidget(restore);
                    else
                        host_->setFocusedWidget(nullptr);
                    // 同时把 OS 键盘焦点还给宿主窗口（否则关闭模态后键落在桌面）。
                    host_->Activate();
                }
                if (hostFilter_) {
                    if (hostUsable && hostFilterId_ != 0)
                        host_->RemoveEventFilter(hostFilterId_);
                    hostFilter_.reset();
                    hostFilterId_ = 0;
                }
                hostPrevFocus_ = nullptr;
                savedHostAsk_ = nullptr;
                sessionAsk_ = nullptr;
                host_ = nullptr;
            } else {
                if (hostUsable) {
                    // 仍有外层模态：宿主保持禁用，并恢复当前栈顶的关闭拦截钩子。
                    host_->SetOnCloseRequest(sessionAsk_);
                }
                if (wasTop) {
                    // 焦点回到新的顶层对话框（恢复被挂起的焦点控件，失效则回退到初始焦点）。
                    Layer& nt = stack_.back();
                    Window* nd = nt.dialog;
                    if (nd && !nd->IsClosed() && nt.state && nt.state->content) {
                        Widget* restore = nt.suspendedFocus;
                        bool alive = nt.hasSuspendedFocus && restore
                            && WidgetAliveInWindow(*nd, restore);
                        nt.suspendedFocus = nullptr;
                        nt.hasSuspendedFocus = false;
                        if (alive) {
                            if (nd->focusedWidget() != restore)
                                nd->setFocusedWidget(restore);
                        } else {
                            FocusDialogInitial(*nd, nt.state);
                        }
                        // 关闭顶层后把 OS 键盘焦点还给新的顶层对话框。
                        nd->Activate();
                    }
                }
            }
            return true;
        }

        bool isActive() const { return active_; }
        bool isTopDialog(const Window* w) const {
            return active_ && !stack_.empty() && stack_.back().dialog == w;
        }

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

        // 遮罩点击：默认吞掉（不关闭，也不透传给宿主）；仅当顶层对话框 SetCloseOnScrim(true) 时走关闭请求。
        bool OnMousePress(MouseEvent& e) override {
            if (!active_) return false;
            if (e.button == MouseButton::Left && !stack_.empty()) {
                Layer& top = stack_.back();
                if (top.state && top.state->closeOnScrim && top.dialog &&
                    !top.dialog->IsClosed()) {
                    RequestDialogClose(*top.dialog, top.state);
                }
            }
            return true;
        }

        bool OnMouseRelease(MouseEvent&) override { return active_; }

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
            Widget* suspendedFocus = nullptr;   // 被上层模态遮挡前该对话框的焦点控件
            bool hasSuspendedFocus = false;
        };

        Window* host_ = nullptr;
        std::vector<Layer> stack_;
        bool    active_ = false;
        std::function<bool(Window&)> savedHostAsk_;
        std::function<bool(Window&)> sessionAsk_;
        bool savedMin_ = true, savedMax_ = true, savedClose_ = true;
        Widget* hostPrevFocus_ = nullptr;
        std::unique_ptr<HostBlockFilter> hostFilter_;
        Window::FilterId hostFilterId_ = 0;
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
        st.defaultButtonName = opt.defaultButton;
        st.closeOnScrim = opt.closeOnScrim;

        const int w = static_cast<int>(std::max(opt.width, 120.0f));
        const int h = static_cast<int>(std::max(opt.height, 60.0f));
        // 无边框窗口：卡片与标题栏由 ModalChrome 按 modalDialog 主题令牌自绘（dark 下也跟随主题，
        // 标题与关闭按钮的几何由库自己控制，长标题按可用宽度省略，不会与关闭按钮重叠）。
        Window& win = host.CreateChildWindow(0, 0, w, h, ChildKind::Owned, true);
        if (win.IsClosed()) {
            st.win = nullptr;
            return dlg;
        }
        st.win = &win;

        win.SetTitle(opt.title);
        win.SetResizable(opt.resizable);
        if (opt.resizable) win.SetBorderlessResizable(true);
        // Cut the native window corners to the card radius so the scrim shows through outside the rounded card.
        win.SetRoundedCorners(true);

        const auto& md = win.theme().modalDialog;
        const float titleH = (md.titleBarHeight > 0.0f) ? md.titleBarHeight : 50.0f;
        const float padTop = (md.paddingTop > 0.0f) ? md.paddingTop : 16.0f;
        const float padBottom = (md.paddingBottom > 0.0f) ? md.paddingBottom : 16.0f;
        const float padLeft = (md.paddingLeft > 0.0f) ? md.paddingLeft : 20.0f;
        const float padRight = (md.paddingRight > 0.0f) ? md.paddingRight : 20.0f;
        const float titleGap = (md.titleGap >= 0.0f) ? md.titleGap : 12.0f;
        (void)padTop;   // title text top inset lives in ModalChrome; the content starts below the title bar.

        ModalChrome chrome(std::weak_ptr<detail::ModalState>(dlg.m_state));
        chrome.SetObjectName("\xC2\xA7ModalChrome");
        chrome.SetFillWindow(true);
        Widget& chromeRef = win.AddWidget(std::move(chrome));
        st.chrome = &chromeRef;

        ModalContentPanel content(titleH);
        content.SetPadding(padLeft, titleH + titleGap, padRight, padBottom);
        content.SetGap(12.0f, 12.0f);
        Panel& c = win.AddWidget(std::move(content));
        st.content = &c;

        // 内容子控件尺寸/布局变化后重新按自然高度适配（例如 AddWidget 后再 SetSize）。
        std::weak_ptr<detail::ModalState> wfit = dlg.m_state;
        c.SetOnLayoutChanged([wfit]() {
            std::shared_ptr<detail::ModalState> s = wfit.lock();
            if (!s || s->fitting || !s->win || s->win->IsClosed()) return;
            s->fitting = true;
            FitModalContent(*s);
            s->fitting = false;
        });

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

        // 打开即移焦：对话框内部容器先成为焦点兜底；内容加入后由 onContentChanged 落到
        // defaultButton / primary / 第一个可聚焦控件。
        c.SetFocusable(true);
        win.setFocusedWidget(&c);
        // 让对话框窗口取得 OS 键盘焦点（嵌套时新对话框位于最顶层）。
        win.Activate();

        EmitSound(dlg.m_state);

        return dlg;
    }

    void ModalDialog::SetTitle(std::string title) {
        if (!m_state || !m_state->win) return;
        m_state->title = std::move(title);
        m_state->win->SetTitle(m_state->title);
        if (!m_state->win->IsClosed()) m_state->win->RequestRedraw();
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
        if (!m_state->win->IsClosed()) m_state->win->RequestRedraw();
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

    void ModalDialog::SetCloseOnScrim(bool on) {
        if (!m_state) return;
        m_state->closeOnScrim = on;
    }

    bool ModalDialog::closeOnScrim() const {
        return m_state ? m_state->closeOnScrim : false;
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
        if (!m_state) return;
        m_state->defaultButtonName = std::move(name);
        onContentChanged();
        // 显式设置默认按钮时把初始焦点优先落到它（若存在且可聚焦）。
        if (m_state->win && m_state->content && !m_state->win->IsClosed()
            && !m_state->defaultButtonName.empty()) {
            if (Button* def = m_state->content->FindWidgetDeep<Button>(m_state->defaultButtonName)) {
                if (def->isVisible() && def->isFocusTarget()
                    && m_state->win->focusedWidget() != def) {
                    m_state->win->setFocusedWidget(def);
                }
            }
        }
    }

    void ModalDialog::SetCancelButtonName(std::string name) {
        if (!m_state) return;
        m_state->cancelButtonName = std::move(name);
        onContentChanged();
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

    void ModalDialog::onContentChanged() {
        if (!m_state || !m_state->win || !m_state->content) return;
        Window& win = *m_state->win;
        if (win.IsClosed()) return;
        Panel& content = *m_state->content;

        FitModalContent(*m_state);

        // 初始焦点：优先 defaultButton / primary 按钮，其次第一个可聚焦按钮或输入框，
        // 都没有时内容容器自身可聚焦（不把容器加入正常 Tab 链）。
        Widget* current = win.focusedWidget();
        Widget* initial = FindInitialFocus(content, *m_state);
        if (initial)
            content.SetFocusable(false);
        else
            content.SetFocusable(true);

        Button* defBtn = nullptr;
        if (!m_state->defaultButtonName.empty()) {
            if (Button* b = content.FindWidgetDeep<Button>(m_state->defaultButtonName)) {
                if (b->isVisible() && b->isFocusTarget()) defBtn = b;
            }
        }
        if (defBtn) {
            if (current != defBtn) win.setFocusedWidget(defBtn);
        } else if (!initial) {
            if (current != &content) win.setFocusedWidget(&content);
        } else if (!current || current == &content) {
            if (current != initial) win.setFocusedWidget(initial);
        }
    }

}
