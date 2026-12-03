/// @brief Library internal: shared measurement and click rhythm for checkbox / radio button.
/// Press records pressed_; release on the same point counts as one click.
/// Painting lives in ZeIndicatorPaint.h; both classes still derive from TextWidget.

#pragma once

#include "include/ZeBoxStyle.h"      // BoxStyle (in-box padding)
#include "include/ZeInputEvents.h"   // MouseEvent
#include "include/FontDesc.h"        // TextMetrics
#include "include/ZeWidget.h"        // Widget（HitTest / isEnabled）

#include "ZeDrawUtil.h"              // drawutil::BoxInsets

namespace Kit {
    namespace detail {

        /// @brief Natural size of the three-piece set (return value of the measurement protocol)
        struct IndicatorHint {
            float width = 0.0f;    /// < natural width (indicator + spacing + text + in-box padding)
            float height = 0.0f;   /// < natural height (max(indicator, one line of text height) + in-box padding)
        };

        /// @brief Fallback indicator side length when text metrics are unavailable
        constexpr float kFallbackIndicator = 18.0f;

        /// @brief Resolves the indicator side length
        /// @param explicitSize user-set value (<= 0 = automatic)
        /// @param textHeight height of one line of text (pass 0 when metrics are unavailable)
        /// @return explicit value > text height > `kFallbackIndicator`
        inline float ResolveIndicatorSize(float explicitSize, float textHeight) {
            if (explicitSize > 0.0f) return explicitSize;
            if (textHeight > 0.0f) return textHeight;
            return kFallbackIndicator;
        }

        /// @brief Natural size (both classes share the same arithmetic)
        /// @param tm text metrics (width / height; all 0 when not ready)
        /// Caller must handle user-set size first (prefWidth()/prefHeight() > 0 returns directly).
        inline IndicatorHint IndicatorHints(const BoxStyle& box, float indicatorSize,
            float spacing, const TextMetrics& tm) {
            float dx = 0.0f, dy = 0.0f;
            drawutil::BoxInsets(box, dx, dy);

            const float textW = (tm.width > 0.0f) ? tm.width : 0.0f;
            const float textH = (tm.height > 0.0f) ? tm.height : 0.0f;

            IndicatorHint out;
            out.width = indicatorSize + (textW > 0.0f ? spacing + textW : 0.0f) + dx;
            out.height = std::max(indicatorSize, textH) + dy;
            return out;
        }

        /// @brief Press: hit + left button -> record `pressed_` and consume the event
        /// @param pressed the widget's own `pressed_` (set to true)
        /// @return true = consumed
        inline bool IndicatorPress(const Widget& self, MouseEvent& e,
            bool enabled, bool& pressed) {
            if (!enabled) return false;
            if (e.button != MouseButton::Left) return false;
            if (!self.HitTest(e.x, e.y)) return false;

            pressed = true;
            e.accept();
            return true;
        }

        /// @brief Release: counts as one click only if this press is finishing and the pointer is still on the widget.
        /// @param hit output: true = caller should call `Activate()`; caller toggles state and fires callbacks itself.
        /// @return true = event consumed (`hit` false means this widget's release, but cancelled).
        /// Leaving the widget clears `pressed_` via `OnMouseLeave`; here only "was pressed" and "still on it now" are checked.
        inline bool IndicatorRelease(const Widget& self, MouseEvent& e,
            bool enabled, bool& pressed, bool& hit) {
            hit = false;
            if (!enabled) return false;
            if (e.button != MouseButton::Left) return false;

            const bool wasPressed = pressed;
            pressed = false;
            if (!wasPressed) return false;
            if (!self.HitTest(e.x, e.y)) return false;

            hit = true;
            e.accept();
            return true;
        }

    } // namespace detail
} // namespace Kit
