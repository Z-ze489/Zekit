/// @file ZeAnimation.h
/// @brief Property animation, easing curves and animation groups.
/// Self-contained public header: only standard library headers are included here.
/// Animations are advanced on the UI thread by the owning Window's frame loop using
/// real elapsed time; an idle window with no active animations does no extra work.

#pragma once

#include <functional>
#include <memory>
#include <utility>

namespace Kit {

    /// @brief Easing curve selector for Animation and Widget convenience animators
    enum class Easing {
        Linear,
        InQuad,
        OutQuad,
        InOutQuad,
        InCubic,
        OutCubic,
        InOutCubic,
        InOutSine,
        OutBack,
        OutElastic,
        OutBounce
    };

    /// @brief Evaluates an easing curve at normalized progress t (clamped to [0, 1]).
    /// Every curve returns exactly 0 at t=0 and exactly 1 at t=1.
    /// OutBack / OutElastic / OutBounce intentionally overshoot or oscillate; the other
    /// curves are monotonically non-decreasing.
    float Ease(Easing easing, float t);

    /// @brief Playback direction of an Animation
    enum class AnimationDirection {
        Normal,     /// < 0 -> 1 (forward)
        Reverse,    /// < 1 -> 0 (backward)
        Alternate   /// < forward on even iterations, backward on odd iterations
    };

    /// @brief Internal shared animation node (definition lives in ZeAnimation.cpp)
    struct AnimationState;

    /// @brief Time-driven animation producing eased progress values in [0, 1]
    /// via OnUpdate, optional looping / direction / delay, and pause / cancel / finish.
    /// Copying an Animation shares the underlying playback state.
    class Animation {
    public:
        using Direction = AnimationDirection;
        static constexpr int Infinite = -1;
        static constexpr int LoopForever = -1;
        static constexpr AnimationDirection Normal = AnimationDirection::Normal;
        static constexpr AnimationDirection Reverse = AnimationDirection::Reverse;
        static constexpr AnimationDirection Alternate = AnimationDirection::Alternate;

        Animation();
        explicit Animation(float durationMs, Easing easing = Easing::Linear);
        Animation(float durationMs, float delayMs);
        Animation(float durationMs, Easing easing, float delayMs);
        Animation(float durationMs, float delayMs, Easing easing);
        ~Animation();

        Animation(const Animation&) = default;
        Animation& operator=(const Animation&) = default;
        Animation(Animation&&) noexcept = default;
        Animation& operator=(Animation&&) noexcept = default;

        // ---- Configuration (fluent; callable before or while idle) ----

        /// @brief Total duration of one iteration in milliseconds (clamped to >= 0)
        Animation& SetDuration(float durationMs);
        /// @brief Delay before the first iteration starts, in milliseconds (clamped to >= 0)
        Animation& SetDelay(float delayMs);
        /// @brief Easing curve applied to each iteration's progress
        Animation& SetEasing(Easing easing);
        /// @brief Playback direction
        Animation& SetDirection(AnimationDirection direction);
        /// @brief Number of iterations (3 = play three times; < 0 = infinite)
        Animation& SetLoopCount(int count);
        Animation& SetLoops(int count) { return SetLoopCount(count); }
        Animation& SetLoop(int count) { return SetLoopCount(count); }
        /// @brief Enables / disables infinite repetition
        Animation& SetInfinite(bool infinite = true);
        Animation& SetLoopForever(bool forever = true) { return SetInfinite(forever); }
        Animation& SetLoopInfinite(bool infinite = true) { return SetInfinite(infinite); }

        /// @brief Callback receiving the eased progress value each tick (and at start/end)
        Animation& OnUpdate(std::function<void(float)> callback);
        Animation& SetOnUpdate(std::function<void(float)> callback) { return OnUpdate(std::move(callback)); }
        /// @brief Callback fired once when the animation reaches its end (or Finish / reduce-motion jump)
        Animation& OnDone(std::function<void()> callback);
        Animation& SetOnDone(std::function<void()> callback) { return OnDone(std::move(callback)); }
        /// @brief Callback fired on Cancel (not on natural completion or Finish)
        Animation& OnCancel(std::function<void()> callback);
        Animation& SetOnCancel(std::function<void()> callback) { return OnCancel(std::move(callback)); }

        // ---- Playback control ----

        /// @brief Starts (or restarts) the animation. When reduce motion is enabled,
        /// immediately jumps to the final value, invokes OnUpdate(final) and OnDone.
        void Start();
        /// @brief Freezes playback at the current time; progress() and value stay unchanged.
        void Pause();
        /// @brief Resumes a paused animation from where it stopped.
        void Resume();
        /// @brief Stops the animation without OnDone; invokes OnCancel if set.
        void Cancel();
        /// @brief Jumps to the final value immediately, invokes OnUpdate and OnDone.
        void Finish();

        /// @brief Advances this animation directly by deltaMs milliseconds (manual driving).
        /// Normally the owning Window's frame loop drives it automatically.
        void Advance(float deltaMs);
        void Update(float deltaMs) { Advance(deltaMs); }

        bool isRunning() const;
        bool isPaused() const;
        bool isFinished() const;
        bool isCancelled() const;
        bool isActive() const;
        /// @brief Current linear progress (0..1) of the active iteration.
        float progress() const;

        // ---- Readback ----
        float duration() const;
        float delay() const;
        Easing easing() const;
        AnimationDirection direction() const;
        int loopCount() const;

    private:
        std::shared_ptr<AnimationState> state_;
        friend class AnimationGroup;
        friend struct AnimationInternalAccess;
    };

    /// @brief Composes multiple animations / groups into a Parallel or Sequence group.
    /// Groups may be nested and cancelled as a unit.
    class AnimationGroup {
    public:
        enum class Mode {
            Parallel,   /// < all children run at the same time
            Sequence    /// < children run one after another
        };
        using GroupMode = Mode;

        // Tag type supporting both `AnimationGroup::Parallel` as a Mode value and
        // `AnimationGroup::Parallel()` as a factory shorthand.
        struct ModeTag {
            Mode value;
            constexpr operator Mode() const { return value; }
            AnimationGroup operator()() const;
        };
        static constexpr ModeTag Parallel{ Mode::Parallel };
        static constexpr ModeTag Sequence{ Mode::Sequence };

        AnimationGroup();
        explicit AnimationGroup(Mode mode);
        explicit AnimationGroup(bool parallel);
        ~AnimationGroup();

        AnimationGroup(const AnimationGroup&) = default;
        AnimationGroup& operator=(const AnimationGroup&) = default;
        AnimationGroup(AnimationGroup&&) noexcept = default;
        AnimationGroup& operator=(AnimationGroup&&) noexcept = default;

        AnimationGroup& SetMode(Mode mode);
        Mode mode() const;

        /// @brief Adds a child animation (shared playback state)
        AnimationGroup& Add(Animation& animation);
        AnimationGroup& Add(Animation&& animation);
        AnimationGroup& Add(const std::shared_ptr<Animation>& animation);
        /// @brief Adds a nested group (share relationship / nesting supported)
        AnimationGroup& Add(AnimationGroup& group);
        AnimationGroup& Add(AnimationGroup&& group);
        AnimationGroup& Add(const std::shared_ptr<AnimationGroup>& group);

        AnimationGroup& OnUpdate(std::function<void(float)> callback);
        AnimationGroup& OnDone(std::function<void()> callback);
        AnimationGroup& OnCancel(std::function<void()> callback);

        void Start();
        void Pause();
        void Resume();
        void Cancel();
        void Finish();
        /// @brief Advances the group directly by deltaMs milliseconds (manual driving).
        void Advance(float deltaMs);
        void Update(float deltaMs) { Advance(deltaMs); }

        bool isRunning() const;
        bool isPaused() const;
        bool isFinished() const;
        bool isCancelled() const;
        bool isActive() const;
        float progress() const;
        int childCount() const;
        bool empty() const;

    private:
        std::shared_ptr<AnimationState> state_;
        friend class Animation;
        friend struct AnimationInternalAccess;
    };

    inline AnimationGroup AnimationGroup::ModeTag::operator()() const {
        return AnimationGroup(value);
    }

    // ---- Global reduce-motion switch ----

    /// @brief Sets the global reduce-motion switch. Thread-safe (atomic); may be called
    /// from any thread. When enabled, all animations jump directly to their final value
    /// and fire OnDone without scheduling any frame. Currently active animations are
    /// finished on the next UI-thread advance (or immediately when set from the UI thread).
    void SetReduceMotion(bool on);

    /// @brief Current value of the global reduce-motion switch.
    bool ReduceMotion();
    bool IsReduceMotion();
    bool GetReduceMotion();

    /// @brief Reads the system / desktop preference for reduced motion.
    /// Returns false when the preference cannot be read or is not supported.
    bool SystemPrefersReducedMotion();

} // namespace Kit
