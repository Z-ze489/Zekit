
#include "pch.h"

#include <cmath>
#include <utility>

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
        const Color4f kTransparent{ 0.0f, 0.0f, 0.0f, 0.0f };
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
        SetDefaultSize(style_.buttonWidth, 0.0f);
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
        title_->SetVisible(false);

        buttons_ = &AddChild(Panel(FlexDirection::Row));
        buttons_->SetAlign(AlignItems::Center);

        minBtn_ = &buttons_->AddChild(Button(IconGlyph::Minus, false));
        maxBtn_ = &buttons_->AddChild(Button(IconGlyph::Maximize, false));
        closeBtn_ = &buttons_->AddChild(Button(IconGlyph::Close, true));

        minBtn_->SetOnClick([this] { fireMinimize(); });
        maxBtn_->SetOnClick([this] { fireToggleMaximize(); });
        closeBtn_->SetOnClick([this] { fireClose(); });

        ApplyTheme(Themes::Light());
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
        if (Window* w = window()) w->Close();
    }

    void TitleBar::RequestMinimize()        { fireMinimize(); }
    void TitleBar::RequestToggleMaximize()  { fireToggleMaximize(); }
    void TitleBar::RequestClose()          { fireClose(); }

    void TitleBar::SetTitle(std::string text) {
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

    void TitleBar::SetMinimizeEnabled(bool on) { minBtn_->SetVisible(on); }
    void TitleBar::SetMaximizeEnabled(bool on) { maxBtn_->SetVisible(on); }
    void TitleBar::SetCloseEnabled(bool on)    { closeBtn_->SetVisible(on); }

    void TitleBar::SetMaximized(bool maximized) {
        maximized_ = maximized;
        maxBtn_->SetGlyph(maximized ? IconGlyph::Restore : IconGlyph::Maximize);
    }

    void TitleBar::SetOnMinimize(Action cb) { onMinimize_ = std::move(cb); }
    void TitleBar::SetOnMaximize(Action cb) { onMaximize_ = std::move(cb); }
    void TitleBar::SetOnClose(Action cb)     { onClose_ = std::move(cb); }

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
        title_->SetFontSize(static_cast<unsigned int>(style_.titleSize));

        bindStateObserver();

        Invalidate();
        RequestWindowRedraw();
    }

    float TitleBar::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();
        return style_.barHeight > 0.0f ? style_.barHeight : kFallbackBarHeight;
    }

    bool TitleBar::OnMousePress(MouseEvent& e) {
        if (e.button != MouseButton::Left) return false;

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
            fireToggleMaximize();
            return true;
        }

        if (Window* w = window()) {
            w->StartWindowDrag();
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
