/// @file ZeLiveText.h
/// @brief Data-driven text: the library refreshes content on a tick, the app writes no loop.
/// SetPull pulls once immediately, then follows the interval;
/// the tick starts on first Paint, so no tick runs before the widget is attached.

#pragma once
#include "ZeLabel.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace Kit {

    /// @brief Data-driven text widget (periodic pull / cross-thread push)
    /// Inherits Label: font, alignment, overflow, multi-line unchanged; adds only content source and update frequency.
    /// Paint code is zero lines; after receiving new text it is still the familiar label.
    class LiveText : public Label {
    public:
        /// @brief Pull function: called on the UI thread, returns the text to display
        /// Do not do blocking IO here (network requests, reading large files); it runs on the UI thread and blocks the UI.
        /// Put slow work on a background thread and send the result back with `Post`.
        using PullFn = std::function<std::string()>;

        /// @brief Constructs (empty text)
        LiveText();
        /// @brief Constructs with an initial text, shown before the first tick arrives.
        explicit LiveText(std::string initial);

        /// @brief Destructor: unregisters the timer task and disconnects the cross-thread push landing point.
        /// Must be explicit (not `= default`): the window's task table holds a callback capturing `this`, so not clearing it leaves a dangling call.
        ~LiveText() override;

        // Declaring a destructor suppresses the implicit move constructor and the Widget layer deletes copy, so `win.AddWidget(live)` fails to compile.
        // The move constructor must be added back manually (`= default` member-wise move is enough, same as the Label path).
        // This is the fixed cost of a custom destructor in a value-semantics widget.
        LiveText(LiveText&&) noexcept = default;
        /// Assignment stays disabled: once a widget's address is attached it cannot change (consistent with the Widget convention).
        LiveText& operator=(LiveText&&) = delete;

        // Data source: pull
        // Sets the pull function and polling interval; pulls once immediately.

        /// @brief Sets the pull function and polling interval; pulls once immediately.
        /// @param fn Called on the UI thread; empty stops pulling (does not affect `Post`).
        /// @param intervalMs >=1; 0 keeps only manual `Refresh`.
        /// @note Calling again unregisters the old task first, then registers the new one.
        void SetPull(PullFn fn, int intervalMs = 200);

        /// @brief Stops periodic pulling (keeps the `pull` function, can `Refresh` manually at any time)
        void Stop();

        /// @brief Changes only the polling interval, does not touch the pull function
        /// @param intervalMs New interval in ms; <=0 stops polling like `Stop()` but keeps the function
        /// @note Restarts timing immediately with the new tick; before first paint it only records the value.
        void SetInterval(int intervalMs);

        /// @brief Current polling interval (0 = not polling)
        int interval() const { return intervalMs_; }
        /// @brief Whether periodic pulling is active
        bool isLive() const { return intervalMs_ > 0 && pull_ != nullptr; }

        /// @brief Pulls once immediately (without waiting for the next tick)
        /// @note No-op when `pull` has never been set.
        void Refresh();

        /// @brief Whether to skip repaint when the content is unchanged (default true)
        /// @param on false = repaint every tick (for cases where the content looks the same but must refresh, such as a timestamp)
        void SetRedrawOnlyOnChange(bool on) {
            if (rejectIfMovedFrom(__func__)) return;
                redrawOnlyOnChange_ = on; }        bool redrawOnlyOnChange() const { return redrawOnlyOnChange_; }

        // Data source: push (thread-safe)

        /// @brief Pushes a piece of text up from any thread
        /// @param text The content to display
        /// Only the latest text is kept; intermediate pushes are overwritten. Safe no-op if not attached or destroyed.
        /// Caller must ensure `this` outlives the UI thread's processing; background threads should stop before the window.
        void Post(std::string text);

        // Paint

        /// @brief Inherits Label's paint; also starts the timer on first on-screen.
        void paintContent(FrameCollector& fc) const override;

    private:
        /// @brief Shared slot for cross-thread pushes (shared by the widget and the posting lambda, released when the widget is destroyed)
        struct Shared;

        /// @brief If not yet registered and already attached to a window, registers the periodic task (idempotent)
        void ensureAttached();
        /// @brief Registers the periodic task according to the current `pull_` / `intervalMs_` (clears the old one first)
        void startTimer();
        /// @brief One tick: pull once, set the text if it changed
        void tick();
        /// @brief Unregisters the timer task (shared by destructor / interval change / Stop)
        void detachTimer();

        std::shared_ptr<Shared> shared_;   /// < Cross-thread push slot (the only thing that needs to cross threads)

        PullFn pull_;               /// < Pull function
        int    intervalMs_ = 0;     /// < Polling interval (0 = no polling)
        uint64_t timerId_ = 0;      /// < Window::TimerId (stored as uint64 to avoid this header depending on Zekit.h)
        bool   redrawOnlyOnChange_ = true;  /// < Whether to skip repaint when the content is unchanged
        bool   attached_ = false;   /// < Whether registration has been attempted (prevents retrying every frame)
    };

} // namespace Kit
