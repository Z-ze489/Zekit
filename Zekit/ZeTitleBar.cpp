
#include "pch.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

#include "include/ZeTitleBar.h"
#include "include/ZeLabel.h"
#include "include/Zekit.h"

#include "ZeDrawUtil.h"
#include "ZeFrameCollector.h"
#include "ZeValueAnim.h"

namespace Kit {

    namespace {
        constexpr float kFallbackBarHeight = 40.0f;
        constexpr long long kDoubleClickMs = 400LL;
        constexpr float kDoubleClickSlop = 4.0f;
        constexpr float kDragStartDistance = 4.0f;   // 超过该位移才把手势升级为窗口拖动
        const Color4f kTransparent{ 0.0f, 0.0f, 0.0f, 0.0f };

        // Rebuilds `parent`'s direct child paint/layout order without destroying
        // anything: every child keeps its heap address, only children_ is reordered.
        // Children not listed in `order` are appended afterwards in their old order.
        void ReorderChildren(Widget& parent, const std::vector<Widget*>& order) {
            const std::vector<Widget*> current = parent.children();
            if (current.empty()) return;

            std::vector<std::unique_ptr<Widget>> held;
            held.reserve(current.size());
            for (Widget* c : current) {
                if (!c) continue;
                if (auto p = parent.releaseChild(*c)) held.push_back(std::move(p));
            }
            for (Widget* want : order) {
                for (auto it = held.begin(); it != held.end(); ++it) {
                    if (it->get() == want) {
                        parent.adoptChild(std::move(*it));
                        held.erase(it);
                        break;
                    }
                }
            }
            for (auto& p : held) {
                if (p) parent.adoptChild(std::move(p));
            }
        }
    }

    // =====================================================================
    // TitleBar::Button
    // =====================================================================

    TitleBar::Button::Button(IconGlyph glyph, bool danger)
        : Panel(FlexDirection::Row), danger_(danger) {
        SetAlign(AlignItems::Center);
        SetJustify(JustifyContent::Center);
        SetAlignSelf(AlignItems::Stretch);
        SetDefaultSize(44.0f, 0.0f);
        icon_ = &AddChild(Icon(glyph));
    }

    void TitleBar::Button::SetGlyph(IconGlyph glyph) {
        if (icon_) icon_->SetGlyph(glyph);
        RequestWindowRedraw();
    }

    void TitleBar::Button::SetOnClick(Action cb) {
        onClick_ = std::move(cb);
    }

    void TitleBar::Button::ApplyTheme(const Theme& t) {
        style_ = t.titleBar;
        // A Panel's hintWidth() is the sum of its children (the 14px icon), so
        // SetDefaultSize alone would leave the clickable button only icon-sized
        // and flush against the window edge. Pin the themed width explicitly;
        // the height is filled by Stretch in the TitleBar row.
        const float buttonW = (style_.buttonWidth > 0.0f) ? style_.buttonWidth : 44.0f;
        SetSize(buttonW, 0.0f);
        if (icon_) icon_->SetIconSize(style_.iconSize);
        refreshVisual();
        RequestWindowRedraw();
    }

    bool TitleBar::Button::inside(float px, float py) const {
        return px >= x() && px <= x() + width() &&
               py >= y() && py <= y() + height();
    }

    void TitleBar::Button::refreshVisual() {
        const Color4f bg = hovered_
            ? (danger_ ? style_.closeHoverBg : style_.hoverBg)
            : kTransparent;
        const Color4f ink = hovered_
            ? (danger_ ? Color4f::White() : style_.glyphHover)
            : style_.glyph;
        SetBackground(bg);
        if (icon_) icon_->SetColor(ink);
    }

    void TitleBar::Button::OnMouseEnter() {
        hovered_ = true;
        refreshVisual();
        RequestWindowRedraw();
    }

    void TitleBar::Button::OnMouseLeave() {
        hovered_ = false;
        pressed_ = false;
        refreshVisual();
        RequestWindowRedraw();
    }

    bool TitleBar::Button::OnMousePress(MouseEvent& e) {
        if (e.button != MouseButton::Left || !isEnabled()) return false;
        pressed_ = true;
        refreshVisual();
        return true;
    }

    bool TitleBar::Button::OnMouseRelease(MouseEvent& e) {
        if (e.button != MouseButton::Left) return false;
        const bool wasPressed = pressed_;
        pressed_ = false;
        if (wasPressed && inside(e.x, e.y) && onClick_) onClick_();
        refreshVisual();
        return true;
    }

    // =====================================================================
    // TitleBar
    // =====================================================================

    TitleBar::TitleBar() : Panel(FlexDirection::Row) {
        SetAlign(AlignItems::Center);
        SetPadding(8.0f, 0.0f, 0.0f, 0.0f);

        leading_ = &AddChild(Panel(FlexDirection::Row));
        leading_->SetAlign(AlignItems::Center);

        body_ = &AddChild(Panel(FlexDirection::Row));
        body_->SetFlexGrow(1.0f);
        body_->SetAlign(AlignItems::Center);

        title_ = &AddChild(Label(std::string()));
        // 标题过长时统一走 Label 的 Ellipsis 路径（内部调用 drawutil::Ellipsize + 裁剪），不会压到按钮或越出标题栏。
        title_->SetOverflow(TextOverflow::Ellipsis);
        title_->SetVisible(false);

        buttons_ = &AddChild(Panel(FlexDirection::Row));
        buttons_->SetAlign(AlignItems::Center);
        // Fill the bar's height so the buttons stay reachable at the very top
        // edge of a maximized window (the row centers non-stretched children).
        buttons_->SetAlignSelf(AlignItems::Stretch);

        minBtn_ = &buttons_->AddChild(Button(IconGlyph::Minus, false));
        maxBtn_ = &buttons_->AddChild(Button(IconGlyph::Maximize, false));
        closeBtn_ = &buttons_->AddChild(Button(IconGlyph::Close, true));

        // Resolve the owning TitleBar through the stable buttons container: the TitleBar
        // value itself is moved into the widget tree after construction, so capturing
        // `this` here would leave the button actions pointing at the moved-from shell.
        auto barOf = [btns = buttons_]() -> TitleBar* {
            return btns ? dynamic_cast<TitleBar*>(btns->parent()) : nullptr;
        };
        minBtn_->SetOnClick([barOf] { if (TitleBar* b = barOf()) b->fireMinimize(); });
        maxBtn_->SetOnClick([barOf] { if (TitleBar* b = barOf()) b->fireToggleMaximize(); });
        closeBtn_->SetOnClick([barOf] { if (TitleBar* b = barOf()) b->fireClose(); });

        ApplyTheme(Themes::Light());
    }

    void TitleBar::syncWindowResize() {
        if (Window* w = window()) w->SetBorderlessResizable(windowResizeEnabled_);
    }

    void TitleBar::SetWindowResizeEnabled(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        windowResizeEnabled_ = on;
        syncWindowResize();
    }

    void TitleBar::syncWindowChrome() {
        Window* w = window();
        if (!w) return;
        // Only push choices the application actually made: attaching a TitleBar
        // must not reset a window whose shadow / corner state was configured
        // before or independently of the bar.
        if (windowShadowSet_) w->SetShadow(windowShadowEnabled_);
        if (windowRoundedSet_) w->SetRoundedCorners(windowRoundedCornersEnabled_);
    }

    void TitleBar::SetWindowShadowEnabled(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        windowShadowSet_ = true;
        windowShadowEnabled_ = on;
        syncWindowChrome();
    }

    void TitleBar::SetWindowRoundedCornersEnabled(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        windowRoundedSet_ = true;
        windowRoundedCornersEnabled_ = on;
        syncWindowChrome();
    }

    void TitleBar::bindStateObserver() {
        if (stateSlotId_ != 0) return;  // already subscribed
        Window* w = window();
        if (!w) return;                // not attached yet; retried on the next ApplyTheme
        stateSlotId_ = w->AddStateObserver(*this, [this](bool maximized) {
            SetMaximized(maximized);
        });
        // Pull the native state now so the glyph matches the window before the first event.
        SetMaximized(w->IsMaximized());
    }

    void TitleBar::fireMinimize() {
        if (onMinimize_) { onMinimize_(); return; }
        if (Window* w = window()) w->Minimize();
    }

    void TitleBar::fireToggleMaximize() {
        if (onMaximize_) { onMaximize_(); return; }
        Window* w = window();
        if (!w) return;
        maximized_ = !maximized_;
        if (maximized_) w->Maximize(); else w->Restore();
        maxBtn_->SetGlyph(maximized_ ? IconGlyph::Restore : IconGlyph::Maximize);
    }

    void TitleBar::fireClose() {
        if (onClose_) { onClose_(); return; }
        Window* w = window();
        if (!w) return;
        // 绘制型标题栏的关闭按钮属于“用户关闭请求”：仍受关闭按钮开关与 OnCloseRequest 否决约束；
        // Window::Close() 本身是程序化强制关闭路径，必须先生效这两道用户闸门后再调用。
        if (!w->CloseButtonEnabled()) return;
        if (const std::function<bool(Window&)> ask = w->OnCloseRequest()) {
            if (!ask(*w)) return;
        }
        w->Close();
    }

    void TitleBar::RequestMinimize()        { fireMinimize(); }
    void TitleBar::RequestToggleMaximize()  { fireToggleMaximize(); }
    void TitleBar::RequestClose()          { fireClose(); }

    void TitleBar::SetTitle(std::string text) {
        if (rejectIfMovedFrom(__func__)) return;
        if (text.empty()) {
            title_->SetVisible(false);
            return;
        }
        title_->SetText(std::move(text));
        title_->SetVisible(true);
        Invalidate();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void TitleBar::SetTitleAtLeading(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (titleAtLeading_ == on) return;
        titleAtLeading_ = on;

        if (on) {
            // Move the label out of TitleBar and make it the first child of leading_.
            std::unique_ptr<Widget> title = releaseChild(*title_);
            if (!title) { titleAtLeading_ = false; return; }

            std::vector<std::unique_ptr<Widget>> existing;
            const std::vector<Widget*> old = leading_->children();
            existing.reserve(old.size());
            for (Widget* c : old) {
                if (!c) continue;
                if (auto p = leading_->releaseChild(*c)) existing.push_back(std::move(p));
            }
            leading_->adoptChild(std::move(title));
            for (auto& p : existing) {
                if (p) leading_->adoptChild(std::move(p));
            }
        } else {
            // Move the label back between the body and the window buttons.
            std::unique_ptr<Widget> title = leading_->releaseChild(*title_);
            if (!title) { titleAtLeading_ = true; return; }
            adoptChild(std::move(title));
            const std::vector<Widget*> order{
                static_cast<Widget*>(leading_),
                static_cast<Widget*>(body_),
                static_cast<Widget*>(title_),
                static_cast<Widget*>(buttons_)
            };
            ReorderChildren(*this, order);
        }

        Invalidate();
        notifyLayoutInputChanged();
        RequestWindowRedraw();
    }

    void TitleBar::SetMinimizeEnabled(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
            minBtn_->SetVisible(on); }    void TitleBar::SetMaximizeEnabled(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
            maxBtn_->SetVisible(on); }    void TitleBar::SetCloseEnabled(bool on)    {
        if (rejectIfMovedFrom(__func__)) return;
            closeBtn_->SetVisible(on); }
    void TitleBar::SetMaximized(bool maximized) {
        if (rejectIfMovedFrom(__func__)) return;
        maximized_ = maximized;
        maxBtn_->SetGlyph(maximized ? IconGlyph::Restore : IconGlyph::Maximize);
    }

    void TitleBar::SetOnMinimize(Action cb) {
        if (rejectIfMovedFrom(__func__)) return;
            onMinimize_ = std::move(cb); }    void TitleBar::SetOnMaximize(Action cb) {
        if (rejectIfMovedFrom(__func__)) return;
            onMaximize_ = std::move(cb); }    void TitleBar::SetOnClose(Action cb)     {
        if (rejectIfMovedFrom(__func__)) return;
            onClose_ = std::move(cb); }
    void TitleBar::SetOnBarPress(BarPressHandler cb) {
        if (rejectIfMovedFrom(__func__)) return;
            onBarPress_ = std::move(cb); }    void TitleBar::SetOnBarMove(BarPointerHandler cb) {
        if (rejectIfMovedFrom(__func__)) return;
            onBarMove_ = std::move(cb); }    void TitleBar::SetOnBarRelease(BarPointerHandler cb) {
        if (rejectIfMovedFrom(__func__)) return;
            onBarRelease_ = std::move(cb); }
    void TitleBar::ApplyTheme(const Theme& t) {
        style_ = t.titleBar;
        SetDefaultSize(0.0f, style_.barHeight > 0.0f ? style_.barHeight : kFallbackBarHeight);

        leading_->ApplyTheme(t);
        body_->ApplyTheme(t);
        buttons_->ApplyTheme(t);
        minBtn_->ApplyTheme(t);
        maxBtn_->ApplyTheme(t);
        closeBtn_->ApplyTheme(t);

        title_->ApplyTheme(t);
        title_->SetTextColor(style_.titleText);
        // 构造期 ApplyTheme(Light) 里的 SetTextColor 会触发 snapColors()，把 hover 色
        // 快照成 Light 的深色并置 colorsCustom_=true；之后 dark 主题注入时 ApplyTheme 的
        // "恢复用户设置"分支把 hover 色原样恢复成那个深色，导致悬停时标题文字变黑、
        // 在深色标题栏上"消失"。这里显式把 hover 也钉到标题色，杜绝该现象。
        title_->SetHoverTextColor(style_.titleText);
        title_->SetFontSize(static_cast<unsigned int>(style_.titleSize));

        bindStateObserver();
        syncWindowResize();
        syncWindowChrome();

        Invalidate();
        RequestWindowRedraw();
    }

    void TitleBar::DoLayout() {
        // Clamp the title label to the width left over after the leading/buttons
        // zones. Label renders with an ellipsis and clips, so a long title or a
        // narrow/maximized bar can never push the window buttons off the right edge.
        if (title_ && width() > 0.0f) {
            // Clear a cap applied by the previous round so hintWidth() measures the
            // full title again; uncapped titles keep their auto sizing untouched.
            if (titleWidthClamped_) {
                title_->SetSize(0.0f, 0.0f);
                titleWidthClamped_ = false;
            }
            const float natural = title_->hintWidth();

            const float avail = std::max(0.0f,
                width() - padding().left - padding().right);
            float buttonsW = 0.0f;
            if (buttons_ && buttons_->isVisible())
                buttonsW = std::max(0.0f, buttons_->hintWidth());

            float cap = 0.0f;
            if (titleAtLeading_) {
                float used = buttonsW;
                if (leading_ && leading_->isVisible()) {
                    for (Widget* c : leading_->children()) {
                        if (!c || c == title_ || !c->isVisible()) continue;
                        used += c->prefWidth() > 0.0f ? c->prefWidth()
                                                      : std::max(c->hintWidth(), 0.0f);
                    }
                }
                cap = std::max(0.0f, std::min(natural, avail - used));
            } else {
                // 居中模式：标题的最大宽度必须同时满足
                //  1) 不挤出容器内容区（宽 - padding - 按钮 - 前置区）；
                //  2) 居中摆放后不压到尾部按钮（由下方区域居中逻辑保证）。
                // 空前置区不占位；左内边距仍属于布局起点，必须在可用宽度里扣除，
                // 否则“区域宽 388 + 按钮 132”会超过 520 的标题栏。
                float used = buttonsW;
                float leadUsed = 0.0f;
                if (leading_ && leading_->isVisible())
                    leadUsed = std::max(0.0f, leading_->hintWidth());
                used += leadUsed;
                cap = std::max(0.0f, std::min(natural, avail - used));
            }
            if (cap + 0.5f < natural) {
                // SetSize(0) means "auto" for Widget, so keep a tiny non-zero width
                // when the title is squeezed out entirely.
                title_->SetSize(std::max(cap, 0.01f), 0.0f);
                titleWidthClamped_ = true;
            }
        }
        Panel::DoLayout();

        // 居中模式：常规行布局把标题紧贴在尾部按钮左侧（body 被 flexGrow 撑开），
        // 这里在布局后把标题实际位置搬到“去掉前置区与尾部按钮后的剩余区域”的水平中心。
        // 前置模式（titleAtLeading_）保持 leading 区内的自然流式位置不动。
        if (!titleAtLeading_ && title_ && title_->isVisible() && width() > 0.0f) {
            const bool hasLeading = leading_ && leading_->isVisible() &&
                leading_->hintWidth() > 0.5f;
            const float regionLeft = hasLeading
                ? leading_->x() + leading_->width() : 0.0f;
            const float regionRight = (buttons_ && buttons_->isVisible())
                ? buttons_->x() : width() - padding().right;
            const float regionW = std::max(0.0f, regionRight - regionLeft);
            const float titleW = std::min(std::max(title_->width(), 0.0f), regionW);
            if (title_->width() > regionW + 0.01f)
                LayoutAccess::SetActual(*title_, std::max(regionW, 0.01f), title_->height());
            const float titleX = regionLeft + (regionW - titleW) * 0.5f;
            LayoutAccess::SetActualPosition(*title_, titleX, title_->y());
        }
    }

    float TitleBar::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();
        return style_.barHeight > 0.0f ? style_.barHeight : kFallbackBarHeight;
    }

    bool TitleBar::OnMousePress(MouseEvent& e) {
        if (e.button != MouseButton::Left) return false;

        // A host-provided press handler takes over the empty bar area (e.g. dock pane drag).
        if (onBarPress_ && onBarPress_(e.x, e.y)) {
            barPressed_ = true;
            return true;
        }

        const long long now = detail::NowMs();
        const bool isDouble = maxBtn_->isVisible() &&
            (now - lastPressMs_) <= kDoubleClickMs &&
            std::fabs(e.x - lastPressX_) < kDoubleClickSlop &&
            std::fabs(e.y - lastPressY_) < kDoubleClickSlop;
        lastPressMs_ = now;
        lastPressX_ = e.x;
        lastPressY_ = e.y;

        // Double-click on the empty bar toggles maximize/restore; disabled-maximize bars ignore it.
        if (isDouble) {
            dragPending_ = false;
            lastPressMs_ = 0;   // 吞掉三击，避免连续触发两次切换
            fireToggleMaximize();
            return true;
        }

        // 不在按下瞬间就把拖动交给 WM：_NET_WM_MOVERESIZE 会让 WM 立刻抓取指针，
        // 第二次按下/抬起被 WM 吃掉，客户端永远看不到双击。
        // 改为先挂起，等指针真正移动超过阈值再调用 StartWindowDrag；
        // 未移动就抬起则是一次普通点击，双击检测得以正常累积。
        if (window()) {
            dragPending_ = true;
            dragPendingX_ = e.x;
            dragPendingY_ = e.y;
            return true;
        }
        return false;
    }

    bool TitleBar::OnMouseMove(MouseEvent& e) {
        if (barPressed_) {
            if (onBarMove_) onBarMove_(e.x, e.y);
            e.accept();
            return true;
        }
        if (dragPending_ &&
            (std::fabs(e.x - dragPendingX_) >= kDragStartDistance ||
             std::fabs(e.y - dragPendingY_) >= kDragStartDistance)) {
            dragPending_ = false;
            if (Window* w = window()) w->StartWindowDrag();
            e.accept();
            return true;
        }
        return false;
    }

    bool TitleBar::OnMouseRelease(MouseEvent& e) {
        if (e.button != MouseButton::Left) return false;
        if (barPressed_) {
            barPressed_ = false;
            if (onBarRelease_) onBarRelease_(e.x, e.y);
            e.accept();
            return true;
        }
        if (dragPending_) {
            // 还没越过拖动阈值就抬起：保留 lastPressMs_ 供同一位置的第二次点击判定双击。
            dragPending_ = false;
            e.accept();
            return true;
        }
        return false;
    }

    void TitleBar::Paint(FrameCollector& fc) const {
        const float w = width();
        const float h = height();
        if (w <= 0.0f || h <= 0.0f) return;

        drawutil::PaintBox(fc, x(), y(), w, h, 0.0f, 0.0f, kTransparent, style_.barBackground);
        if (style_.barBorder.a > 0.0f) {
            drawutil::PaintHLine(fc, x(), y() + h - 1.0f, w, 1.0f, style_.barBorder);
        }
    }

} // namespace Kit
