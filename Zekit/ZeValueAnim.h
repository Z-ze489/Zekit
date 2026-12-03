/// @file ZeValueAnim.h
/// @brief Library-internal: single implementation of value animation (easing + frame pacing) and "current milliseconds"
/// Caller must drive frame continuation (Window::RequestFrameWake); this header has no window/paint dependency.

#pragma once

#include <chrono>
#include <cmath>

namespace Kit {
    namespace detail {

        /// @brief Monotonic millisecond counter (`steady_clock`)
        /// Independent of system time; used only for "how much elapsed between two samples".
        inline long long NowMs() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        /// @brief Result of advancing a value animation by one frame
        struct ValueAnimStep {
            float value = 0.0f;   /// < Value to display for this frame
            int   remainMs = 0;   /// < Milliseconds remaining until the end (meaningless when `done == true`)
            bool  done = false;   /// < true = this frame reached the endpoint (the caller should clear `animating_`)
        };

        /// @brief Advances a value animation by one frame
        /// @param durMs Total duration (<= 0 means no animation, land the value directly)
        /// @return This frame's value + remaining time;
        /// on reaching the endpoint, return `target` exactly, not via interpolation
        inline ValueAnimStep StepValueAnim(float from, float target,
            long long startMs, int durMs) {
            ValueAnimStep out;

            const float dur = static_cast<float>(durMs);
            const long long now = NowMs();
            const long long elapsed = now - startMs;

            float t = (dur <= 0.0f) ? 1.0f : static_cast<float>(elapsed) / dur;
            if (t < 0.0f) t = 0.0f;

            if (t >= 1.0f) {
                out.value = target;
                out.done = true;
                return out;
            }

            const float e = 1.0f - std::pow(1.0f - t, 3.0f);   // ease-out cubic
            out.value = from + (target - from) * e;
            out.remainMs = static_cast<int>(dur - static_cast<float>(elapsed));
            if (out.remainMs <= 0) out.remainMs = 1;
            return out;
        }

    } // namespace detail
} // namespace Kit
