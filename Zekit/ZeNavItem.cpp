
#include "pch.h"

#include <algorithm>
#include <string>
#include <utility>

#include "include/ZeNavItem.h"
#include "include/Zekit.h"

#include "ZeDrawUtil.h"
#include "ZeFrameCollector.h"

namespace Kit {

    NavItem::NavItem(std::string text)
        : Button(std::move(text)) {
        ApplyTheme(Themes::Light());
        SetDefaultSize(180.0f, 34.0f);
    }

    void NavItem::SetSelected(bool selected) {
        if (rejectIfMovedFrom(__func__)) return;
        if (selected_ == selected) return;
        selected_ = selected;
        RequestWindowRedraw();
    }

    void NavItem::SetIndicatorWidth(float w) {
        if (rejectIfMovedFrom(__func__)) return;
        indicatorWidthCustom_ = true;
        indicatorWidth_ = std::max(0.0f, w);
        RequestWindowRedraw();
    }

    void NavItem::SetIndicatorColor(const Color4f& c) {
        if (rejectIfMovedFrom(__func__)) return;
        indicatorColorCustom_ = true;
        indicatorColor_ = c;
        RequestWindowRedraw();
    }

    void NavItem::ApplyTheme(const Theme& t) {
        Button::ApplyTheme(t);

        if (!indicatorWidthCustom_)
            indicatorWidth_ = std::max(0.0f, t.navItem.indicatorWidth);
        if (!indicatorColorCustom_)
            indicatorColor_ = t.navItem.indicatorColor;
        indicatorHeight_ = t.navItem.indicatorHeight;
    }

    WidgetState NavItem::currentState() const {
        if (!isEnabled()) return WidgetState::Disabled;
        if (pressed_)     return WidgetState::Pressed;
        if (selected_)    return WidgetState::Focused;
        if (hovered_)     return WidgetState::Hover;
        return WidgetState::Normal;
    }

    const BoxStyle& NavItem::themeBox(const Theme& t) const {
        return t.navItem.box;
    }

    const TextStyle& NavItem::themeText(const Theme& t) const {
        return t.navItem.text;
    }

    void NavItem::paintContent(FrameCollector& fc) const {
        if (selected_ && isEnabled() && indicatorWidth_ > 0.0f && indicatorColor_.a > 0.0f) {
            const float ratio = std::clamp(indicatorHeight_, 0.0f, 1.0f);
            const float barH = height() * ratio;
            drawutil::PaintRoundedRect(fc, x(), y() + (height() - barH) * 0.5f,
                indicatorWidth_, barH, indicatorWidth_ * 0.5f, indicatorColor_);
        }

        Button::paintContent(fc);
    }

}
