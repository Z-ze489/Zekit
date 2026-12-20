/// @file ZeAnimationInternal.h
/// @brief Internal bridge between the public animation runtime and Window's frame loop.
#pragma once

#include <functional>

namespace Kit {
    namespace AnimRuntime {
        /// @brief Registers a live window's wake callback; key is the Window address.
        void RegisterWindow(void* key, std::function<void()> wake);
        void UnregisterWindow(void* key);

        /// @brief True when at least one top-level animation is in the Running state.
        bool HasActive();

        /// @brief Advances all active animations to nowSeconds (steady-clock seconds, UI thread).
        void AdvanceAll(double nowSeconds);

        /// @brief Wakes all live windows (requests a frame / loop wakeup).
        void WakeWindows();

        /// @brief Cancels every active top-level animation (window close / destruction).
        void CancelAll();
    }
}
