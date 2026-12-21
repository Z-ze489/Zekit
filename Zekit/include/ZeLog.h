// ZeLog.h: unified diagnostic logging layer for the library.
//
// Design:
//   - Namespace Kit::Log; no third-party dependency and no reliance on the
//     global iostream state.
//   - Compile-time level limit ZEKIT_LOG_LEVEL (default Debug, so opt-in
//     ZEKIT_TRACE_* diagnostics remain usable; the runtime level defaults to
//     Info). Calls above the limit are compiled out completely: arguments are
//     not evaluated and their format/message strings do not enter the binary.
//   - printf-style macros (ZEKIT_LOGE / W / I / D / T) and stream helpers
//     (Kit::Log::Warn(cat) << ...). Messages use a fixed stack buffer
//     (1024 bytes); oversized messages are truncated and end with '…'.
//   - Runtime level and pluggable sink (SetLevel / Level() / SetSink /
//     ResetSink). All entry points are thread-safe; the normal path performs
//     no heap allocation.
//
// Migration note: legacy std::cerr call sites are being migrated to this layer
// gradually (逐步迁移), one diagnostic path at a time.

#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

// 0 = Off, 1 = Error, 2 = Warn, 3 = Info, 4 = Debug, 5 = Trace
#ifndef ZEKIT_LOG_LEVEL
#define ZEKIT_LOG_LEVEL 4
#endif

namespace Kit {
namespace Log {

    inline constexpr std::size_t kMessageCapacity = 1024;

    // Returns the runtime threshold as an integer (used by Level's default
    // constructor so that Level() yields the current level).
    int CurrentLevelValue() noexcept;

    // Numeric level. Level::Warn and friends are enumerators of Raw, while
    // Level() constructs a value holding the current runtime threshold; this
    // keeps both `Level::Warn` and `Level()` usable as levels.
    struct Level {
        enum Raw : int {
            Off = 0,
            Error = 1,
            Warn = 2,
            Info = 3,
            Debug = 4,
            Trace = 5
        };

        int value;

        constexpr Level(Raw r) noexcept : value(static_cast<int>(r)) {}
        constexpr Level(int v) noexcept : value(v) {}
        Level() noexcept : value(CurrentLevelValue()) {}

        constexpr operator int() const noexcept { return value; }
        constexpr Raw raw() const noexcept { return static_cast<Raw>(value); }

        friend constexpr bool operator==(Level a, Level b) noexcept { return a.value == b.value; }
        friend constexpr bool operator!=(Level a, Level b) noexcept { return a.value != b.value; }
        friend constexpr bool operator<(Level a, Level b) noexcept { return a.value < b.value; }
        friend constexpr bool operator<=(Level a, Level b) noexcept { return a.value <= b.value; }
        friend constexpr bool operator>(Level a, Level b) noexcept { return a.value > b.value; }
        friend constexpr bool operator>=(Level a, Level b) noexcept { return a.value >= b.value; }

        friend constexpr bool operator==(Level a, Raw b) noexcept { return a.value == static_cast<int>(b); }
        friend constexpr bool operator!=(Level a, Raw b) noexcept { return a.value != static_cast<int>(b); }
        friend constexpr bool operator<(Level a, Raw b) noexcept { return a.value < static_cast<int>(b); }
        friend constexpr bool operator<=(Level a, Raw b) noexcept { return a.value <= static_cast<int>(b); }
        friend constexpr bool operator>(Level a, Raw b) noexcept { return a.value > static_cast<int>(b); }
        friend constexpr bool operator>=(Level a, Raw b) noexcept { return a.value >= static_cast<int>(b); }

        friend constexpr bool operator==(Raw a, Level b) noexcept { return static_cast<int>(a) == b.value; }
        friend constexpr bool operator!=(Raw a, Level b) noexcept { return static_cast<int>(a) != b.value; }
        friend constexpr bool operator<(Raw a, Level b) noexcept { return static_cast<int>(a) < b.value; }
        friend constexpr bool operator<=(Raw a, Level b) noexcept { return static_cast<int>(a) <= b.value; }
        friend constexpr bool operator>(Raw a, Level b) noexcept { return static_cast<int>(a) > b.value; }
        friend constexpr bool operator>=(Raw a, Level b) noexcept { return static_cast<int>(a) >= b.value; }
    };

    struct LogRecord {
        Level level;
        const char* category;
        const char* message;
        uint64_t timestampMs;
        uint32_t threadId;
    };

    using Sink = std::function<void(const LogRecord&)>;

    // Runtime controls.
    void SetLevel(Level level) noexcept;
    bool IsEnabled(Level level) noexcept;
    void SetSink(Sink sink);
    void ResetSink();

    // Legacy-style helper for callers that want the current threshold as a
    // named function in addition to `Level()`.
    inline Level GetLevel() noexcept { return Level(); }

    const char* LevelName(Level level) noexcept;

    namespace Detail {
        // Fixed-size crash ring buffer: the most recent 64 emitted records,
        // each truncated to 255 bytes + NUL. The log path copies every enabled
        // record into it without allocating or taking a lock (a per-slot
        // seqlock lets a crash handler read it safely without blocking).
        inline constexpr std::size_t kCrashRingLines = 64;
        inline constexpr std::size_t kCrashRingLineBytes = 256;

        // Copies retained ring lines oldest-first into dst (each row is
        // kCrashRingLineBytes, NUL-terminated). Returns the number copied.
        // Safe to call from a signal handler: no heap, no locks.
        std::size_t CopyCrashRingLog(char (*dst)[kCrashRingLineBytes],
                                     std::size_t maxLines) noexcept;

        void Logf(Level level, const char* category, const char* fmt, ...) noexcept
#if defined(__GNUC__) || defined(__clang__)
            __attribute__((format(printf, 3, 4)))
#endif
            ;
        void AssertFail(const char* file, int line, const char* fmt, ...) noexcept
#if defined(__GNUC__) || defined(__clang__)
            __attribute__((format(printf, 3, 4)))
#endif
            ;
    }

    // Streaming convenience object: writes into a fixed stack buffer and emits
    // in its destructor. Copy/move are disabled; returning a prvalue relies on
    // guaranteed copy elision.
    class StreamLine {
    public:
        StreamLine(Level level, const char* category) noexcept;
        ~StreamLine();
        StreamLine(const StreamLine&) = delete;
        StreamLine& operator=(const StreamLine&) = delete;
        StreamLine(StreamLine&&) = delete;
        StreamLine& operator=(StreamLine&&) = delete;

        StreamLine& operator<<(const char* s) {
            if (s) Append(s, std::strlen(s));
            else Append("(null)", 6);
            return *this;
        }
        StreamLine& operator<<(char* s) {
            return *this << static_cast<const char*>(s);
        }
        StreamLine& operator<<(char c) {
            Append(&c, 1);
            return *this;
        }
        StreamLine& operator<<(const std::string& s) {
            Append(s.data(), s.size());
            return *this;
        }
        StreamLine& operator<<(std::string_view s) {
            Append(s.data(), s.size());
            return *this;
        }
        StreamLine& operator<<(bool v) {
            if (v) Append("true", 4);
            else Append("false", 5);
            return *this;
        }
        StreamLine& operator<<(std::nullptr_t) {
            Append("(null)", 6);
            return *this;
        }
        StreamLine& operator<<(const void* p) {
            char tmp[32];
            const int n = std::snprintf(tmp, sizeof tmp, "%p", p);
            if (n > 0) Append(tmp, static_cast<std::size_t>(n < static_cast<int>(sizeof tmp) ? n : static_cast<int>(sizeof tmp) - 1));
            return *this;
        }

        template <class T>
        requires(std::is_integral_v<T> && !std::is_same_v<std::remove_cv_t<T>, bool>)
        StreamLine& operator<<(T v) {
            char tmp[32];
            auto res = std::to_chars(tmp, tmp + sizeof tmp, v);
            if (res.ec == std::errc()) Append(tmp, static_cast<std::size_t>(res.ptr - tmp));
            return *this;
        }

        template <class T>
        requires std::is_floating_point_v<T>
        StreamLine& operator<<(T v) {
            char tmp[64];
            const int n = std::snprintf(tmp, sizeof tmp, "%.9g", static_cast<double>(v));
            if (n > 0) Append(tmp, static_cast<std::size_t>(n < static_cast<int>(sizeof tmp) ? n : static_cast<int>(sizeof tmp) - 1));
            return *this;
        }

        template <class T>
        requires std::is_enum_v<T>
        StreamLine& operator<<(T v) {
            return *this << static_cast<std::underlying_type_t<T>>(v);
        }

    private:
        void Append(const char* p, std::size_t n) noexcept;

        Level level_;
        const char* category_;
        char buffer_[kMessageCapacity + 1];
        std::size_t length_ = 0;
        bool enabled_ = false;
        bool truncated_ = false;
    };

    inline StreamLine Error(const char* category) { return StreamLine(Level::Error, category); }
    inline StreamLine Warn(const char* category) { return StreamLine(Level::Warn, category); }
    inline StreamLine Info(const char* category) { return StreamLine(Level::Info, category); }
    inline StreamLine Debug(const char* category) { return StreamLine(Level::Debug, category); }
    inline StreamLine Trace(const char* category) { return StreamLine(Level::Trace, category); }

} // namespace Log
} // namespace Kit

// ---------------------------------------------------------------------
//  printf-style macros. Above the compile-time limit they expand to a no-op
//  so arguments are not evaluated and literals are not emitted.
// ---------------------------------------------------------------------

#if ZEKIT_LOG_LEVEL >= 1
#define ZEKIT_LOGE(cat, fmt, ...) \
    do { \
        if (::Kit::Log::IsEnabled(::Kit::Log::Level::Error)) \
            ::Kit::Log::Detail::Logf(::Kit::Log::Level::Error, (cat), (fmt) __VA_OPT__(, ) __VA_ARGS__); \
    } while (0)
#else
#define ZEKIT_LOGE(cat, fmt, ...) ((void)0)
#endif

#if ZEKIT_LOG_LEVEL >= 2
#define ZEKIT_LOGW(cat, fmt, ...) \
    do { \
        if (::Kit::Log::IsEnabled(::Kit::Log::Level::Warn)) \
            ::Kit::Log::Detail::Logf(::Kit::Log::Level::Warn, (cat), (fmt) __VA_OPT__(, ) __VA_ARGS__); \
    } while (0)
#else
#define ZEKIT_LOGW(cat, fmt, ...) ((void)0)
#endif

#if ZEKIT_LOG_LEVEL >= 3
#define ZEKIT_LOGI(cat, fmt, ...) \
    do { \
        if (::Kit::Log::IsEnabled(::Kit::Log::Level::Info)) \
            ::Kit::Log::Detail::Logf(::Kit::Log::Level::Info, (cat), (fmt) __VA_OPT__(, ) __VA_ARGS__); \
    } while (0)
#else
#define ZEKIT_LOGI(cat, fmt, ...) ((void)0)
#endif

#if ZEKIT_LOG_LEVEL >= 4
#define ZEKIT_LOGD(cat, fmt, ...) \
    do { \
        if (::Kit::Log::IsEnabled(::Kit::Log::Level::Debug)) \
            ::Kit::Log::Detail::Logf(::Kit::Log::Level::Debug, (cat), (fmt) __VA_OPT__(, ) __VA_ARGS__); \
    } while (0)
#else
#define ZEKIT_LOGD(cat, fmt, ...) ((void)0)
#endif

#if ZEKIT_LOG_LEVEL >= 5
#define ZEKIT_LOGT(cat, fmt, ...) \
    do { \
        if (::Kit::Log::IsEnabled(::Kit::Log::Level::Trace)) \
            ::Kit::Log::Detail::Logf(::Kit::Log::Level::Trace, (cat), (fmt) __VA_OPT__(, ) __VA_ARGS__); \
    } while (0)
#else
#define ZEKIT_LOGT(cat, fmt, ...) ((void)0)
#endif

// Assertion bridge: on failure emit an Error record containing file:line.
// Debug builds abort(); release builds only log and continue unless the
// environment variable ZEKIT_ASSERT_ABORT is set to a non-zero value.
#define ZEKIT_ASSERT_MSG(cond, fmt, ...) \
    do { \
        if (!(cond)) \
            ::Kit::Log::Detail::AssertFail(__FILE__, __LINE__, (fmt) __VA_OPT__(, ) __VA_ARGS__); \
    } while (0)
