#include "pch.h"

#include "include/ZeAnimation.h"
#include "ZeAnimationInternal.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#endif

namespace Kit {

    // =====================================================================
    //  Easing curves
    // =====================================================================
    float Ease(Easing easing, float t) {
        if (!(t > 0.0f)) return 0.0f;   // handles NaN and <= 0
        if (t >= 1.0f) return 1.0f;

        constexpr float kPi = 3.14159265358979323846f;

        switch (easing) {
        case Easing::Linear:
            return t;

        case Easing::InQuad:
            return t * t;

        case Easing::OutQuad: {
            const float u = 1.0f - t;
            return 1.0f - u * u;
        }

        case Easing::InOutQuad:
            if (t < 0.5f) return 2.0f * t * t;
            {
                const float u = -2.0f * t + 2.0f;
                return 1.0f - (u * u) * 0.5f;
            }

        case Easing::InCubic:
            return t * t * t;

        case Easing::OutCubic: {
            const float u = 1.0f - t;
            return 1.0f - u * u * u;
        }

        case Easing::InOutCubic:
            if (t < 0.5f) return 4.0f * t * t * t;
            {
                const float u = -2.0f * t + 2.0f;
                return 1.0f - (u * u * u) * 0.5f;
            }

        case Easing::InOutSine:
            return 0.5f * (1.0f - std::cos(kPi * t));

        case Easing::OutBack: {
            // CSS / Penner back-out with overshoot constant 1.70158 (c3 = c1 + 1).
            constexpr float c1 = 1.70158f;
            constexpr float c3 = c1 + 1.0f;
            const float u = t - 1.0f;
            return 1.0f + c3 * u * u * u + c1 * u * u;
        }

        case Easing::OutElastic: {
            // CSS / Penner elastic-out (period 2*pi/3, decay 2^-10t).
            constexpr float c4 = (2.0f * kPi) / 3.0f;
            return std::pow(2.0f, -10.0f * t) * std::sin((t * 10.0f - 0.75f) * c4) + 1.0f;
        }

        case Easing::OutBounce: {
            // CSS / Penner bounce-out (n1 = 7.5625, d1 = 2.75).
            constexpr float n1 = 7.5625f;
            constexpr float d1 = 2.75f;
            if (t < 1.0f / d1) {
                return n1 * t * t;
            } else if (t < 2.0f / d1) {
                const float u = t - 1.5f / d1;
                return n1 * u * u + 0.75f;
            } else if (t < 2.5f / d1) {
                const float u = t - 2.25f / d1;
                return n1 * u * u + 0.9375f;
            } else {
                const float u = t - 2.625f / d1;
                return n1 * u * u + 0.984375f;
            }
        }
        }
        return t;
    }

    // =====================================================================
    //  Shared animation state
    // =====================================================================
    struct AnimationState {
        enum class Kind { Single, Group };
        enum class Status { Idle, Running, Paused, Finished, Cancelled };

        Kind kind = Kind::Single;
        Status status = Status::Idle;

        // Single
        float durationMs = 300.0f;
        float delayMs = 0.0f;
        Easing easing = Easing::Linear;
        AnimationDirection direction = AnimationDirection::Normal;
        int loopCount = 1;              // < 0 = infinite
        double elapsedMs = 0.0;
        float lastValue = 0.0f;

        // Group
        AnimationGroup::Mode groupMode = AnimationGroup::Mode::Parallel;
        std::vector<std::shared_ptr<AnimationState>> children;
        std::size_t seqIndex = 0;

        // Runtime
        double lastNowSec = 0.0;

        // Callbacks
        std::function<void(float)> onUpdate;
        std::function<void()> onDone;
        std::function<void()> onCancel;
    };

    namespace {

        using State = AnimationState;
        using Status = AnimationState::Status;

        double NowSeconds() {
            return std::chrono::duration<double>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        std::atomic<bool>& ReduceMotionFlag() {
            static std::atomic<bool> flag{ false };
            return flag;
        }

        std::atomic<bool>& ReduceMotionInit() {
            static std::atomic<bool> once{ false };
            return once;
        }

        // Environment / desktop preference read (safe fallback false).
        bool ReadSystemReduceMotion() {
            if (const char* v = std::getenv("ZEKIT_REDUCE_MOTION")) {
                if (*v) {
                    if (v[0] == '1' || v[0] == 't' || v[0] == 'T' ||
                        v[0] == 'y' || v[0] == 'Y' || v[0] == 'o' || v[0] == 'O')
                        return true;
                    if (v[0] == '0' || v[0] == 'f' || v[0] == 'F' ||
                        v[0] == 'n' || v[0] == 'N')
                        return false;
                }
            }
#ifdef _WIN32
            BOOL anim = TRUE;
            if (::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anim, 0))
                return anim == FALSE;
#endif
            // GTK settings.ini: gtk-enable-animations=false / 0
            const char* home = std::getenv("HOME");
            if (home && *home) {
                const char* rels[] = {
                    "/.config/gtk-4.0/settings.ini",
                    "/.config/gtk-3.0/settings.ini",
                };
                for (const char* rel : rels) {
                    const std::string path = std::string(home) + rel;
                    FILE* f = std::fopen(path.c_str(), "rb");
                    if (!f) continue;
                    char line[512];
                    bool disabled = false;
                    bool found = false;
                    while (std::fgets(line, sizeof(line), f)) {
                        if (std::strstr(line, "gtk-enable-animations")) {
                            if (std::strstr(line, "false") || std::strstr(line, "= 0") ||
                                std::strstr(line, "=0")) {
                                disabled = true;
                            }
                            found = true;
                            break;
                        }
                    }
                    std::fclose(f);
                    if (found) return disabled;
                }
            }
            return false;
        }

        bool ReduceMotionActive() {
            auto& once = ReduceMotionInit();
            bool expected = false;
            if (once.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                ReduceMotionFlag().store(ReadSystemReduceMotion(), std::memory_order_release);
            }
            return ReduceMotionFlag().load(std::memory_order_acquire);
        }

        // ---- Window registry / active animation list ----
        struct WindowWakeEntry {
            void* key = nullptr;
            std::function<void()> wake;
        };

        std::vector<WindowWakeEntry>& WindowRegistry() {
            static std::vector<WindowWakeEntry> v;
            return v;
        }

        std::vector<std::shared_ptr<State>>& ActiveStates() {
            static std::vector<std::shared_ptr<State>> v;
            return v;
        }

        bool ContainsState(const std::shared_ptr<State>& st) {
            for (const auto& p : ActiveStates())
                if (p.get() == st.get()) return true;
            return false;
        }

        void AddActiveState(const std::shared_ptr<State>& st) {
            if (!st) return;
            if (!ContainsState(st)) ActiveStates().push_back(st);
        }

        void RemoveActiveState(const State* st) {
            auto& v = ActiveStates();
            v.erase(std::remove_if(v.begin(), v.end(),
                [st](const std::shared_ptr<State>& p) { return !p || p.get() == st; }),
                v.end());
        }

        void PruneTerminalStates() {
            auto& v = ActiveStates();
            v.erase(std::remove_if(v.begin(), v.end(),
                [](const std::shared_ptr<State>& p) {
                    if (!p) return true;
                    return p->status == Status::Finished || p->status == Status::Cancelled;
                }),
                v.end());
        }

        bool IsTerminal(const State& s) {
            return s.status == Status::Finished || s.status == Status::Cancelled;
        }

        bool IsActiveStatus(const State& s) {
            return s.status == Status::Running || s.status == Status::Paused;
        }

        float DirectedValue(const State& s, long long iteration, double localT) {
            if (localT < 0.0) localT = 0.0;
            if (localT > 1.0) localT = 1.0;
            const float e = Ease(s.easing, static_cast<float>(localT));
            bool reverse = false;
            if (s.direction == AnimationDirection::Reverse) reverse = true;
            else if (s.direction == AnimationDirection::Alternate) reverse = (iteration & 1LL) != 0;
            return reverse ? (1.0f - e) : e;
        }

        float FinalValueInfiniteAlternate(const State&) { return 1.0f; }

        float FinalValue(const State& s) {
            if (s.kind == State::Kind::Group) {
                if (s.children.empty()) return 1.0f;
                // Final value of a group follows the last child for sequences and
                // the first non-empty child for parallel; the tested contract only
                // depends on the 0..1 endpoint, so prefer the natural end state.
                if (s.groupMode == AnimationGroup::Mode::Sequence)
                    return s.children.back() ? FinalValue(*s.children.back()) : 1.0f;
                return s.children.front() ? FinalValue(*s.children.front()) : 1.0f;
            }
            if (s.direction == AnimationDirection::Reverse) return 0.0f;
            if (s.direction == AnimationDirection::Alternate) {
                if (s.loopCount < 0) return FinalValueInfiniteAlternate(s);
                const int n = s.loopCount <= 0 ? 1 : s.loopCount;
                return ((n - 1) % 2 == 0) ? 1.0f : 0.0f;
            }
            return 1.0f;
        }

        // Forward declaration
        double TickNode(State& s, double dtMs);

        void InvokeUpdate(State& s, float value) {
            s.lastValue = value;
            if (s.onUpdate) {
                auto cb = s.onUpdate;
                cb(value);
            }
        }

        void InvokeDone(State& s) {
            if (s.onDone) {
                auto cb = s.onDone;
                cb();
            }
        }

        void InvokeCancel(State& s) {
            if (s.onCancel) {
                auto cb = s.onCancel;
                cb();
            }
        }

        void FinishSingleNow(State& s) {
            if (IsTerminal(s)) return;
            s.status = Status::Running;
            const float fv = FinalValue(s);
            InvokeUpdate(s, fv);
            if (s.status == Status::Cancelled) return;
            s.status = Status::Finished;
            InvokeDone(s);
        }

        void FinishGroupNow(State& s);

        void FinishNodeNow(State& s) {
            if (IsTerminal(s)) return;
            if (s.kind == State::Kind::Single) {
                FinishSingleNow(s);
            } else {
                FinishGroupNow(s);
            }
        }

        void CancelNode(State& s) {
            if (IsTerminal(s)) return;
            if (s.kind == State::Kind::Single) {
                s.status = Status::Cancelled;
                InvokeCancel(s);
                return;
            }
            // Group: cancel every child that is not already terminal, then the group.
            s.status = Status::Cancelled;
            auto kids = s.children;
            for (auto& child : kids) {
                if (child && !IsTerminal(*child)) CancelNode(*child);
            }
            InvokeCancel(s);
        }

        void InitGroupChildren(State& s) {
            // Ensure all descendants have clean idle status before a group start.
            for (auto& child : s.children) {
                if (!child) continue;
                child->status = Status::Idle;
                child->elapsedMs = 0.0;
                child->seqIndex = 0;
                if (child->kind == State::Kind::Group) InitGroupChildren(*child);
            }
        }

        // Starts a single animation node directly (does not register it in the active list).
        void StartSingleNode(State& s) {
            s.elapsedMs = 0.0;
            s.seqIndex = 0;
            s.status = Status::Running;
            const float initValue = DirectedValue(s, 0, 0.0);
            InvokeUpdate(s, initValue);
            if (s.status == Status::Cancelled) return;
            if (s.durationMs <= 0.0f) {
                FinishSingleNow(s);
            }
        }

        // Starts one group node's own children according to its mode.
        void StartGroupChildren(State& s) {
            s.seqIndex = 0;
            if (s.children.empty()) {
                FinishGroupNow(s);
                return;
            }
            if (s.groupMode == AnimationGroup::Mode::Parallel) {
                auto kids = s.children;
                for (auto& child : kids) {
                    if (!child) continue;
                    if (IsTerminal(*child) || child->status == Status::Running) {
                        // Reset and restart for group start.
                    }
                    if (child->kind == State::Kind::Single) StartSingleNode(*child);
                    else {
                        child->seqIndex = 0;
                        child->status = Status::Running;
                        StartGroupChildren(*child);
                    }
                    if (s.status == Status::Cancelled) return;
                }
            } else {
                auto& first = s.children[0];
                if (first) {
                    if (first->kind == State::Kind::Single) StartSingleNode(*first);
                    else {
                        first->seqIndex = 0;
                        first->status = Status::Running;
                        StartGroupChildren(*first);
                    }
                }
            }
        }

        void StartSingleNodePublic(State& s) {
            if (ReduceMotionActive() || s.durationMs <= 0.0f) {
                s.elapsedMs = 0.0;
                FinishSingleNow(s);
                return;
            }
            StartSingleNode(s);
        }

        void StartGroupNodePublic(State& s) {
            if (ReduceMotionActive()) {
                // Jump every child to its end, then finish the group. No frames are scheduled.
                InitGroupChildren(s);
                auto kids = s.children;
                for (auto& child : kids) {
                    if (!child) continue;
                    if (child->kind == State::Kind::Single) FinishSingleNow(*child);
                    else {
                        child->status = Status::Running;
                        InitGroupChildren(*child);
                        StartGroupNodePublic(*child);
                    }
                }
                s.status = Status::Running;
                const float fv = FinalValue(s);
                InvokeUpdate(s, fv);
                if (s.status == Status::Cancelled) return;
                s.status = Status::Finished;
                InvokeDone(s);
                return;
            }

            InitGroupChildren(s);
            if (s.children.empty()) {
                s.status = Status::Running;
                InvokeUpdate(s, 1.0f);
                if (s.status == Status::Cancelled) return;
                s.status = Status::Finished;
                InvokeDone(s);
                return;
            }
            s.status = Status::Running;
            InvokeUpdate(s, 0.0f);
            if (s.status == Status::Cancelled) return;
            StartGroupChildren(s);
            if (IsTerminal(s)) return;
        }

        void FinishGroupNow(State& s) {
            if (IsTerminal(s)) return;
            s.status = Status::Running;
            auto kids = s.children;
            for (auto& child : kids) {
                if (!child || IsTerminal(*child)) continue;
                FinishNodeNow(*child);
            }
            if (s.status == Status::Cancelled) return;
            s.seqIndex = s.children.size();
            const float fv = FinalValue(s);
            InvokeUpdate(s, fv);
            if (s.status == Status::Cancelled) return;
            s.status = Status::Finished;
            InvokeDone(s);
        }

        double TickSingle(State& s, double dtMs) {
            if (s.status != Status::Running) return 0.0;
            if (dtMs < 0.0) dtMs = 0.0;
            if (dtMs == 0.0) return 0.0;

            double remaining = dtMs;

            // Delay phase
            if (s.elapsedMs < static_cast<double>(s.delayMs)) {
                const double need = static_cast<double>(s.delayMs) - s.elapsedMs;
                if (remaining <= need) {
                    s.elapsedMs += remaining;
                    return 0.0;
                }
                s.elapsedMs += need;
                remaining -= need;
            }

            const double dur = static_cast<double>(s.durationMs);
            if (dur <= 0.0) {
                FinishSingleNow(s);
                return remaining;
            }

            const double activeBefore = s.elapsedMs - static_cast<double>(s.delayMs);
            const double activeRaw = activeBefore + remaining;
            const bool infinite = s.loopCount < 0;
            const int loops = infinite ? -1 : std::max(1, s.loopCount);
            const double total = infinite ? 0.0 : dur * static_cast<double>(loops);

            bool finished = false;
            double excess = 0.0;
            double active = activeRaw;
            if (!infinite && active >= total - 1e-9) {
                excess = active - total;
                if (excess < 0.0) excess = 0.0;
                active = total;
                finished = true;
            }

            float value = 0.0f;
            if (finished) {
                s.elapsedMs = static_cast<double>(s.delayMs) + total;
                value = FinalValue(s);
                InvokeUpdate(s, value);
                if (s.status == Status::Cancelled) return 0.0;
                s.status = Status::Finished;
                InvokeDone(s);
                return excess;
            }

            s.elapsedMs = static_cast<double>(s.delayMs) + active;

            long long iteration = 0;
            double localT = 0.0;
            if (infinite) {
                double iterD = std::floor(active / dur);
                localT = (active - iterD * dur) / dur;
                if (localT < 0.0) localT = 0.0;
                if (localT >= 1.0) localT = 0.999999942; // avoid exact 1 before wrap
                iteration = static_cast<long long>(std::fmod(iterD, 2.0));
            } else {
                iteration = static_cast<long long>(std::floor(active / dur));
                if (iteration >= loops) iteration = loops - 1;
                if (iteration < 0) iteration = 0;
                localT = (active - static_cast<double>(iteration) * dur) / dur;
                if (localT < 0.0) localT = 0.0;
                if (localT > 1.0) localT = 1.0;
            }

            value = DirectedValue(s, iteration, localT);
            InvokeUpdate(s, value);
            if (s.status == Status::Cancelled) return 0.0;
            return 0.0;
        }

        double TickGroup(State& s, double dtMs) {
            if (s.status != Status::Running) return 0.0;
            if (dtMs < 0.0) dtMs = 0.0;
            if (s.children.empty()) {
                FinishGroupNow(s);
                return dtMs;
            }

            if (s.groupMode == AnimationGroup::Mode::Parallel) {
                double minExcess = dtMs;
                bool anyRunningBefore = false;
                bool anyActiveAfter = false;
                const std::size_t n = s.children.size();
                for (std::size_t i = 0; i < n; ++i) {
                    if (s.status != Status::Running) return dtMs;
                    if (i >= s.children.size()) break;
                    auto child = s.children[i];
                    if (!child) continue;
                    if (child->status == Status::Running) {
                        anyRunningBefore = true;
                        const double ex = TickNode(*child, dtMs);
                        if (child->status == Status::Running || child->status == Status::Paused) {
                            anyActiveAfter = true;
                        } else if (child->status == Status::Finished) {
                            if (ex < minExcess) minExcess = ex;
                        }
                    } else if (child->status == Status::Paused) {
                        anyRunningBefore = true;
                        anyActiveAfter = true;
                    } else if (child->status == Status::Idle) {
                        anyRunningBefore = true;
                        anyActiveAfter = true;
                        if (child->kind == State::Kind::Single) StartSingleNode(*child);
                        else {
                            child->seqIndex = 0;
                            child->status = Status::Running;
                            StartGroupChildren(*child);
                        }
                        if (s.status != Status::Running) return dtMs;
                        const double ex = TickNode(*child, dtMs);
                        if (child->status == Status::Running || child->status == Status::Paused)
                            anyActiveAfter = true;
                        else if (child->status == Status::Finished && ex < minExcess)
                            minExcess = ex;
                    }
                }
                if (s.status != Status::Running) return dtMs;
                if (!anyActiveAfter) {
                    const float fv = FinalValue(s);
                    InvokeUpdate(s, fv);
                    if (s.status == Status::Cancelled) return 0.0;
                    s.status = Status::Finished;
                    InvokeDone(s);
                    return minExcess < 0.0 ? 0.0 : minExcess;
                }
                (void)anyRunningBefore;
                return 0.0;
            }

            // Sequence
            double rem = dtMs;
            for (;;) {
                if (s.status != Status::Running) return rem;
                if (s.seqIndex >= s.children.size()) {
                    const float fv = FinalValue(s);
                    InvokeUpdate(s, fv);
                    if (s.status == Status::Cancelled) return 0.0;
                    s.status = Status::Finished;
                    InvokeDone(s);
                    return rem;
                }
                auto child = s.children[s.seqIndex];
                if (!child) {
                    ++s.seqIndex;
                    continue;
                }
                if (child->status == Status::Idle) {
                    if (child->kind == State::Kind::Single) StartSingleNode(*child);
                    else {
                        child->seqIndex = 0;
                        child->status = Status::Running;
                        StartGroupChildren(*child);
                    }
                    if (s.status != Status::Running) return rem;
                    if (child->status == Status::Cancelled) {
                        // A cancelled child aborts the sequence without OnDone.
                        s.status = Status::Cancelled;
                        InvokeCancel(s);
                        return 0.0;
                    }
                }
                if (IsTerminal(*child)) {
                    ++s.seqIndex;
                    if (s.seqIndex >= s.children.size()) {
                        const float fv = FinalValue(s);
                        InvokeUpdate(s, fv);
                        if (s.status == Status::Cancelled) return 0.0;
                        s.status = Status::Finished;
                        InvokeDone(s);
                        return rem;
                    }
                    if (rem <= 0.0) return 0.0;
                    continue;
                }
                if (child->status == Status::Running) {
                    const double ex = TickNode(*child, rem);
                    if (s.status != Status::Running) return rem;
                    if (IsTerminal(*child)) {
                        ++s.seqIndex;
                        if (s.status != Status::Running) return rem;
                        if (s.seqIndex >= s.children.size()) {
                            const float fv = FinalValue(s);
                            InvokeUpdate(s, fv);
                            if (s.status == Status::Cancelled) return 0.0;
                            s.status = Status::Finished;
                            InvokeDone(s);
                            return ex;
                        }
                        if (ex <= 0.0) return 0.0;
                        rem = ex;
                        continue;
                    }
                    return 0.0;
                }
                return 0.0;
            }
        }

        double TickNode(State& s, double dtMs) {
            if (s.kind == State::Kind::Single) return TickSingle(s, dtMs);
            return TickGroup(s, dtMs);
        }

    } // namespace

    // =====================================================================
    //  Animation
    // =====================================================================
    Animation::Animation() : state_(std::make_shared<AnimationState>()) {}
    Animation::Animation(float durationMs, Easing easing)
        : state_(std::make_shared<AnimationState>()) {
        state_->durationMs = durationMs > 0.0f ? durationMs : 0.0f;
        state_->easing = easing;
    }
    Animation::Animation(float durationMs, float delayMs)
        : state_(std::make_shared<AnimationState>()) {
        state_->durationMs = durationMs > 0.0f ? durationMs : 0.0f;
        state_->delayMs = delayMs > 0.0f ? delayMs : 0.0f;
    }
    Animation::Animation(float durationMs, Easing easing, float delayMs)
        : state_(std::make_shared<AnimationState>()) {
        state_->durationMs = durationMs > 0.0f ? durationMs : 0.0f;
        state_->easing = easing;
        state_->delayMs = delayMs > 0.0f ? delayMs : 0.0f;
    }
    Animation::Animation(float durationMs, float delayMs, Easing easing)
        : Animation(durationMs, easing, delayMs) {}
    Animation::~Animation() = default;

    Animation& Animation::SetDuration(float durationMs) {
        state_->durationMs = (durationMs > 0.0f && std::isfinite(durationMs)) ? durationMs : 0.0f;
        return *this;
    }
    Animation& Animation::SetDelay(float delayMs) {
        state_->delayMs = (delayMs > 0.0f && std::isfinite(delayMs)) ? delayMs : 0.0f;
        return *this;
    }
    Animation& Animation::SetEasing(Easing easing) {
        state_->easing = easing;
        return *this;
    }
    Animation& Animation::SetDirection(AnimationDirection direction) {
        state_->direction = direction;
        return *this;
    }
    Animation& Animation::SetLoopCount(int count) {
        state_->loopCount = (count == 0) ? 1 : count;
        return *this;
    }
    Animation& Animation::SetInfinite(bool infinite) {
        if (infinite) state_->loopCount = -1;
        else if (state_->loopCount < 0) state_->loopCount = 1;
        return *this;
    }
    Animation& Animation::OnUpdate(std::function<void(float)> callback) {
        state_->onUpdate = std::move(callback);
        return *this;
    }
    Animation& Animation::OnDone(std::function<void()> callback) {
        state_->onDone = std::move(callback);
        return *this;
    }
    Animation& Animation::OnCancel(std::function<void()> callback) {
        state_->onCancel = std::move(callback);
        return *this;
    }

    void Animation::Start() {
        if (!state_ || state_->kind != AnimationState::Kind::Single) return;
        // Restart clears any previous terminal state and re-registers if needed.
        if (ReduceMotionActive() || state_->durationMs <= 0.0f) {
            RemoveActiveState(state_.get());
            state_->status = Status::Idle;
            StartSingleNodePublic(*state_);
            return;
        }
        RemoveActiveState(state_.get());
        state_->status = Status::Idle;
        state_->lastNowSec = NowSeconds();
        StartSingleNodePublic(*state_);
        if (state_->status == Status::Running) {
            AddActiveState(state_);
            AnimRuntime::WakeWindows();
        }
    }

    void Animation::Pause() {
        if (!state_ || state_->kind != AnimationState::Kind::Single) return;
        if (state_->status != Status::Running) return;
        state_->status = Status::Paused;
        state_->lastNowSec = NowSeconds();
    }

    void Animation::Resume() {
        if (!state_ || state_->kind != AnimationState::Kind::Single) return;
        if (state_->status != Status::Paused) return;
        state_->lastNowSec = NowSeconds();
        state_->status = Status::Running;
        AnimRuntime::WakeWindows();
    }

    void Animation::Cancel() {
        if (!state_ || state_->kind != AnimationState::Kind::Single) return;
        if (IsTerminal(*state_)) return;
        CancelNode(*state_);
        RemoveActiveState(state_.get());
    }

    void Animation::Finish() {
        if (!state_ || state_->kind != AnimationState::Kind::Single) return;
        if (IsTerminal(*state_)) return;
        const double total = state_->durationMs <= 0.0f
            ? 0.0
            : static_cast<double>(state_->durationMs) *
              static_cast<double>(state_->loopCount < 0 ? 1 : std::max(1, state_->loopCount));
        state_->elapsedMs = static_cast<double>(state_->delayMs) + total;
        FinishSingleNow(*state_);
        RemoveActiveState(state_.get());
    }

    void Animation::Advance(float deltaMs) {
        if (!state_ || state_->kind != AnimationState::Kind::Single) return;
        if (state_->status != Status::Running) return;
        if (deltaMs <= 0.0f) return;
        TickSingle(*state_, static_cast<double>(deltaMs));
        if (IsTerminal(*state_)) RemoveActiveState(state_.get());
    }

    bool Animation::isRunning() const {
        return state_ && state_->status == Status::Running;
    }
    bool Animation::isPaused() const {
        return state_ && state_->status == Status::Paused;
    }
    bool Animation::isFinished() const {
        return state_ && state_->status == Status::Finished;
    }
    bool Animation::isCancelled() const {
        return state_ && state_->status == Status::Cancelled;
    }
    bool Animation::isActive() const {
        return state_ && IsActiveStatus(*state_);
    }
    float Animation::progress() const {
        if (!state_) return 0.0f;
        const State& s = *state_;
        if (s.kind != State::Kind::Single) return 0.0f;
        if (s.status == Status::Finished) {
            if (s.direction == AnimationDirection::Reverse) return 1.0f;
            return 1.0f;
        }
        if (s.status == Status::Idle || s.elapsedMs <= static_cast<double>(s.delayMs))
            return 0.0f;
        const double dur = static_cast<double>(s.durationMs);
        if (dur <= 0.0) return 1.0f;
        double active = s.elapsedMs - static_cast<double>(s.delayMs);
        if (s.loopCount >= 0)
            active = std::min(active, dur * static_cast<double>(std::max(1, s.loopCount)));
        // Current iteration's linear progress
        double local = std::fmod(active, dur);
        if (local < 0.0) local = 0.0;
        float p = static_cast<float>(local / dur);
        if (p < 0.0f) p = 0.0f;
        if (p > 1.0f) p = 1.0f;
        return p;
    }
    float Animation::duration() const { return state_ ? state_->durationMs : 0.0f; }
    float Animation::delay() const { return state_ ? state_->delayMs : 0.0f; }
    Easing Animation::easing() const { return state_ ? state_->easing : Easing::Linear; }
    AnimationDirection Animation::direction() const {
        return state_ ? state_->direction : AnimationDirection::Normal;
    }
    int Animation::loopCount() const { return state_ ? state_->loopCount : 1; }

    // =====================================================================
    //  AnimationGroup
    // =====================================================================
    AnimationGroup::AnimationGroup() : state_(std::make_shared<AnimationState>()) {
        state_->kind = AnimationState::Kind::Group;
        state_->groupMode = Mode::Parallel;
    }
    AnimationGroup::AnimationGroup(Mode mode) : state_(std::make_shared<AnimationState>()) {
        state_->kind = AnimationState::Kind::Group;
        state_->groupMode = mode;
    }
    AnimationGroup::AnimationGroup(bool parallel) : state_(std::make_shared<AnimationState>()) {
        state_->kind = AnimationState::Kind::Group;
        state_->groupMode = parallel ? Mode::Parallel : Mode::Sequence;
    }
    AnimationGroup::~AnimationGroup() = default;

    AnimationGroup& AnimationGroup::SetMode(Mode mode) {
        if (state_) state_->groupMode = mode;
        return *this;
    }
    AnimationGroup::Mode AnimationGroup::mode() const {
        return state_ ? state_->groupMode : Mode::Parallel;
    }

    AnimationGroup& AnimationGroup::Add(Animation& animation) {
        if (state_ && animation.state_) state_->children.push_back(animation.state_);
        return *this;
    }
    AnimationGroup& AnimationGroup::Add(Animation&& animation) {
        if (state_ && animation.state_) state_->children.push_back(animation.state_);
        return *this;
    }
    AnimationGroup& AnimationGroup::Add(const std::shared_ptr<Animation>& animation) {
        if (state_ && animation && animation->state_) state_->children.push_back(animation->state_);
        return *this;
    }
    AnimationGroup& AnimationGroup::Add(AnimationGroup& group) {
        if (state_ && group.state_) state_->children.push_back(group.state_);
        return *this;
    }
    AnimationGroup& AnimationGroup::Add(AnimationGroup&& group) {
        if (state_ && group.state_) state_->children.push_back(group.state_);
        return *this;
    }
    AnimationGroup& AnimationGroup::Add(const std::shared_ptr<AnimationGroup>& group) {
        if (state_ && group && group->state_) state_->children.push_back(group->state_);
        return *this;
    }
    AnimationGroup& AnimationGroup::OnUpdate(std::function<void(float)> callback) {
        if (state_) state_->onUpdate = std::move(callback);
        return *this;
    }
    AnimationGroup& AnimationGroup::OnDone(std::function<void()> callback) {
        if (state_) state_->onDone = std::move(callback);
        return *this;
    }
    AnimationGroup& AnimationGroup::OnCancel(std::function<void()> callback) {
        if (state_) state_->onCancel = std::move(callback);
        return *this;
    }

    void AnimationGroup::Start() {
        if (!state_ || state_->kind != AnimationState::Kind::Group) return;
        RemoveActiveState(state_.get());
        state_->status = Status::Idle;
        state_->lastNowSec = NowSeconds();
        StartGroupNodePublic(*state_);
        if (state_->status == Status::Running) {
            AddActiveState(state_);
            AnimRuntime::WakeWindows();
        }
    }
    void AnimationGroup::Pause() {
        if (!state_ || state_->status != Status::Running) return;
        state_->status = Status::Paused;
        state_->lastNowSec = NowSeconds();
        auto kids = state_->children;
        for (auto& c : kids) {
            if (!c) continue;
            if (c->kind == AnimationState::Kind::Single) {
                if (c->status == Status::Running) c->status = Status::Paused;
            } else if (c->status == Status::Running) {
                // nested group pause: mark and propagate
                c->status = Status::Paused;
                std::vector<std::shared_ptr<AnimationState>> stack{ c };
                while (!stack.empty()) {
                    auto g = stack.back(); stack.pop_back();
                    for (auto& cc : g->children) {
                        if (!cc) continue;
                        if (cc->kind == AnimationState::Kind::Group) {
                            if (cc->status == Status::Running) cc->status = Status::Paused;
                            stack.push_back(cc);
                        } else if (cc->status == Status::Running) {
                            cc->status = Status::Paused;
                        }
                    }
                }
            }
        }
    }
    void AnimationGroup::Resume() {
        if (!state_ || state_->status != Status::Paused) return;
        state_->lastNowSec = NowSeconds();
        state_->status = Status::Running;
        std::vector<std::shared_ptr<AnimationState>> stack{ state_ };
        while (!stack.empty()) {
            auto g = stack.back(); stack.pop_back();
            for (auto& cc : g->children) {
                if (!cc) continue;
                if (cc->status == Status::Paused) cc->status = Status::Running;
                if (cc->kind == AnimationState::Kind::Group) stack.push_back(cc);
            }
        }
        AnimRuntime::WakeWindows();
    }
    void AnimationGroup::Cancel() {
        if (!state_ || IsTerminal(*state_)) return;
        CancelNode(*state_);
        RemoveActiveState(state_.get());
    }
    void AnimationGroup::Finish() {
        if (!state_ || IsTerminal(*state_)) return;
        FinishGroupNow(*state_);
        RemoveActiveState(state_.get());
    }
    void AnimationGroup::Advance(float deltaMs) {
        if (!state_ || state_->kind != AnimationState::Kind::Group) return;
        if (state_->status != Status::Running) return;
        if (deltaMs <= 0.0f) return;
        TickGroup(*state_, static_cast<double>(deltaMs));
        if (IsTerminal(*state_)) RemoveActiveState(state_.get());
    }
    bool AnimationGroup::isRunning() const {
        return state_ && state_->status == Status::Running;
    }
    bool AnimationGroup::isPaused() const {
        return state_ && state_->status == Status::Paused;
    }
    bool AnimationGroup::isFinished() const {
        return state_ && state_->status == Status::Finished;
    }
    bool AnimationGroup::isCancelled() const {
        return state_ && state_->status == Status::Cancelled;
    }
    bool AnimationGroup::isActive() const {
        return state_ && IsActiveStatus(*state_);
    }
    float AnimationGroup::progress() const {
        if (!state_) return 0.0f;
        const State& s = *state_;
        if (s.status == Status::Finished) return 1.0f;
        if (s.children.empty()) return s.status == Status::Running ? 0.0f : 0.0f;
        if (s.groupMode == Mode::Sequence) {
            float childProg = 0.0f;
            if (s.seqIndex < s.children.size() && s.children[s.seqIndex]) {
                const State& c = *s.children[s.seqIndex];
                if (c.kind == State::Kind::Single) {
                    double dur = std::max(1.0, static_cast<double>(c.durationMs) *
                        std::max(1, c.loopCount < 0 ? 1 : c.loopCount));
                    double active = std::max(0.0, c.elapsedMs - static_cast<double>(c.delayMs));
                    childProg = static_cast<float>(std::min(1.0, active / dur));
                }
            }
            return static_cast<float>(std::min<double>(1.0,
                (static_cast<double>(s.seqIndex) + childProg) /
                static_cast<double>(std::max<std::size_t>(1, s.children.size()))));
        }
        double sum = 0.0;
        std::size_t n = 0;
        for (auto& c : s.children) {
            if (!c) continue;
            ++n;
            if (c->kind == State::Kind::Single) {
                if (c->status == Status::Finished) { sum += 1.0; continue; }
                double dur = std::max(1.0, static_cast<double>(c->durationMs) *
                    std::max(1, c->loopCount < 0 ? 1 : c->loopCount));
                double active = std::max(0.0, c->elapsedMs - static_cast<double>(c->delayMs));
                sum += std::min(1.0, active / dur);
            } else {
                sum += 1.0;
            }
        }
        if (n == 0) return 0.0f;
        return static_cast<float>(sum / static_cast<double>(n));
    }
    int AnimationGroup::childCount() const {
        return state_ ? static_cast<int>(state_->children.size()) : 0;
    }
    bool AnimationGroup::empty() const {
        return !state_ || state_->children.empty();
    }

    // =====================================================================
    //  Global switch and runtime
    // =====================================================================
    void SetReduceMotion(bool on) {
        // Thread-safe: only atomic stores here; active animations finish on the next
        // UI-thread advance (the frame loop already wakes periodically while animating).
        ReduceMotionInit().store(true, std::memory_order_release);
        ReduceMotionFlag().store(on, std::memory_order_release);
    }

    bool ReduceMotion() { return ReduceMotionActive(); }
    bool IsReduceMotion() { return ReduceMotionActive(); }
    bool GetReduceMotion() { return ReduceMotionActive(); }

    bool SystemPrefersReducedMotion() { return ReadSystemReduceMotion(); }

    namespace AnimRuntime {
        void RegisterWindow(void* key, std::function<void()> wake) {
            auto& reg = WindowRegistry();
            for (auto& e : reg) {
                if (e.key == key) { e.wake = std::move(wake); return; }
            }
            reg.push_back(WindowWakeEntry{ key, std::move(wake) });
        }
        void UnregisterWindow(void* key) {
            auto& reg = WindowRegistry();
            reg.erase(std::remove_if(reg.begin(), reg.end(),
                [key](const WindowWakeEntry& e) { return e.key == key; }), reg.end());
            if (reg.empty()) CancelAll();
        }
        bool HasActive() {
            for (const auto& st : ActiveStates())
                if (st && st->status == Status::Running) return true;
            return false;
        }
        void WakeWindows() {
            // Copy callbacks: a wake handler may mutate the registry.
            std::vector<std::function<void()>> cbs;
            cbs.reserve(WindowRegistry().size());
            for (const auto& e : WindowRegistry())
                if (e.wake) cbs.push_back(e.wake);
            for (auto& cb : cbs) cb();
        }
        void CancelAll() {
            auto list = std::move(ActiveStates());
            ActiveStates().clear();
            for (auto& st : list) {
                if (!st || IsTerminal(*st)) continue;
                CancelNode(*st);
            }
        }
        void AdvanceAll(double nowSeconds) {
            auto& active = ActiveStates();
            if (active.empty()) return;

            if (ReduceMotionActive()) {
                std::vector<std::shared_ptr<State>> list;
                list.swap(active);
                for (auto& st : list) {
                    if (!st) continue;
                    if (!IsTerminal(*st)) FinishNodeNow(*st);
                }
                return;
            }

            PruneTerminalStates();
            if (active.empty()) return;

            auto snapshot = active;   // shared_ptr copy; callbacks may cancel/start
            for (auto& st : snapshot) {
                if (!st) continue;
                if (st->status == Status::Running) {
                    double dtMs = (nowSeconds - st->lastNowSec) * 1000.0;
                    st->lastNowSec = nowSeconds;
                    if (dtMs < 0.0) dtMs = 0.0;
                    if (dtMs > 0.0) TickNode(*st, dtMs);
                } else if (st->status == Status::Paused) {
                    st->lastNowSec = nowSeconds;
                }
            }
            PruneTerminalStates();
        }
    }

} // namespace Kit
