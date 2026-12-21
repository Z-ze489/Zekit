#include "include/ZeLog.h"

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#elif defined(__linux__)
#  include <sys/syscall.h>
#  include <unistd.h>
#else
#  include <thread>
#endif

namespace Kit {
namespace Log {

    namespace {

        std::atomic<int> g_level{ 3 };   // Info by default
        std::mutex g_sinkMutex;
        Sink g_sink;
        std::atomic<bool> g_hasSink{ false };
        std::recursive_mutex g_writeMutex;

        // Crash ring buffer. Every emitted record is copied here with a
        // seqlock per slot: writers store an odd sequence number while
        // formatting, then an even one when the line is complete. The crash
        // handler reads without locks and simply skips any slot that is being
        // written (or has already been overwritten) at the moment of crash.
        struct CrashRingSlot {
            std::atomic<uint32_t> seq{ 0 };
            char text[Detail::kCrashRingLineBytes]{};
        };
        CrashRingSlot g_crashRing[Detail::kCrashRingLines];
        std::atomic<uint64_t> g_crashRingSeq{ 0 };

        struct FileSinkState {
            FILE* file = nullptr;
            bool initialized = false;
        };
        FileSinkState g_file;   // accessed under g_writeMutex

        uint64_t NowMs() noexcept {
            using namespace std::chrono;
            return static_cast<uint64_t>(
                duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
        }

        uint32_t CurrentThreadId() noexcept {
#if defined(_WIN32)
            return static_cast<uint32_t>(::GetCurrentThreadId());
#elif defined(__linux__)
            return static_cast<uint32_t>(::syscall(SYS_gettid));
#else
            return static_cast<uint32_t>(
                std::hash<std::thread::id>{}(std::this_thread::get_id()));
#endif
        }

        char LevelChar(Level level) noexcept {
            switch (level.value) {
            case Level::Error: return 'E';
            case Level::Warn:  return 'W';
            case Level::Info:  return 'I';
            case Level::Debug: return 'D';
            case Level::Trace: return 'T';
            default:           return '?';
            }
        }

        void CaptureCrashRing(const LogRecord& rec) noexcept {
            const uint64_t ordinal =
                g_crashRingSeq.fetch_add(1, std::memory_order_relaxed);
            CrashRingSlot& slot = g_crashRing[ordinal % Detail::kCrashRingLines];
            const uint32_t base = static_cast<uint32_t>(ordinal) * 2u;
            slot.seq.store(base + 1u, std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_release);
            std::snprintf(slot.text, Detail::kCrashRingLineBytes,
                "[%c][%.32s] t=%llu th=%u %s",
                LevelChar(rec.level),
                rec.category ? rec.category : "",
                static_cast<unsigned long long>(rec.timestampMs),
                static_cast<unsigned>(rec.threadId),
                rec.message ? rec.message : "");
            slot.text[Detail::kCrashRingLineBytes - 1] = '\0';
            slot.seq.store(base + 2u, std::memory_order_release);
        }

        void WriteStderr(const char* line, std::size_t len) noexcept {
            if (!line || len == 0) return;
            std::fwrite(line, 1, len, stderr);
            std::fflush(stderr);
        }

        // -1 = platform default, 0 = forced off, 1 = forced on.
        int StderrEnvOverride() noexcept {
            const char* env = std::getenv("ZEKIT_LOG_STDERR");
            if (!env || !*env) return -1;
            if (env[0] == '1' && env[1] == '\0') return 1;
            if (env[0] == '0' && env[1] == '\0') return 0;
            return -1;
        }

        bool StderrMirrorEnabled() noexcept {
            const int override = StderrEnvOverride();
            if (override >= 0) return override == 1;
#if defined(_WIN32)
            const HANDLE h = ::GetStdHandle(STD_ERROR_HANDLE);
            if (!h || h == INVALID_HANDLE_VALUE) return false;
            return ::GetFileType(h) != FILE_TYPE_UNKNOWN;
#else
            return true;
#endif
        }

        void CloseLogFile() noexcept {
            if (g_file.file) {
                std::fflush(g_file.file);
                std::fclose(g_file.file);
                g_file.file = nullptr;
            }
        }

        void WriteLineToOutputs(const char* line, std::size_t len, FILE* file) noexcept {
            if (!line || len == 0) return;
#if defined(_WIN32)
            {
                // One line per output call; the reusable wide buffer avoids a
                // heap allocation on every log line.
                thread_local wchar_t wline[kMessageCapacity + 512];
                const int wn = ::MultiByteToWideChar(CP_UTF8, 0, line,
                    static_cast<int>(len), wline,
                    static_cast<int>(sizeof wline / sizeof wline[0]) - 1);
                if (wn > 0) wline[wn] = L'\0';
                else wline[0] = L'\0';
                ::OutputDebugStringW(wline);
            }
#endif
            if (StderrMirrorEnabled()) WriteStderr(line, len);
            if (file) {
                std::fwrite(line, 1, len, file);
                std::fflush(file);
            }
        }

        void FormatAndWrite(const LogRecord& rec, FILE* file) noexcept {
            const time_t sec = static_cast<time_t>(rec.timestampMs / 1000u);
            const int ms = static_cast<int>(rec.timestampMs % 1000u);
            std::tm tmv{};
#if defined(_WIN32)
            localtime_s(&tmv, &sec);
#else
            localtime_r(&sec, &tmv);
#endif

            const char* cat = rec.category ? rec.category : "";
            const char* msg = rec.message ? rec.message : "";

            char line[kMessageCapacity + 256];
            int n = std::snprintf(line, sizeof line,
                "[Zekit][%c][%.64s] %02d:%02d:%02d.%03d t=%u ",
                LevelChar(rec.level), cat,
                tmv.tm_hour, tmv.tm_min, tmv.tm_sec, ms,
                static_cast<unsigned>(rec.threadId));
            if (n < 0) n = 0;
            if (static_cast<std::size_t>(n) >= sizeof line) n = static_cast<int>(sizeof line) - 1;

            std::size_t mlen = std::strlen(msg);
            const std::size_t space = sizeof line - 1 - static_cast<std::size_t>(n);
            if (mlen > space) mlen = space;
            std::memcpy(line + n, msg, mlen);
            n += static_cast<int>(mlen);
            line[n++] = '\n';

            WriteLineToOutputs(line, static_cast<std::size_t>(n), file);
        }

        void EnsureFileInitialized() noexcept {
            if (g_file.initialized) return;
            g_file.initialized = true;

            FILE* opened = nullptr;
            char pathDisplay[kMessageCapacity + 1];
            pathDisplay[0] = '\0';
#if defined(_WIN32)
            const wchar_t* wpath = ::_wgetenv(L"ZEKIT_LOG_FILE");
            if (!wpath || !*wpath) return;
            const int pn = ::WideCharToMultiByte(CP_UTF8, 0, wpath, -1, pathDisplay,
                static_cast<int>(sizeof pathDisplay), nullptr, nullptr);
            if (pn <= 0) {
                pathDisplay[0] = '\0';
            } else {
                pathDisplay[sizeof pathDisplay - 1] = '\0';
            }
            opened = ::_wfopen(wpath, L"ab");
#else
            const char* path = std::getenv("ZEKIT_LOG_FILE");
            if (!path || !*path) return;
            std::snprintf(pathDisplay, sizeof pathDisplay, "%s", path);
            opened = std::fopen(path, "ab");
#endif
            if (!opened) {
                char msg[kMessageCapacity + 1];
                std::snprintf(msg, sizeof msg, "cannot open log file (ZEKIT_LOG_FILE): %s", pathDisplay);
                const LogRecord warn{
                    Level::Warn,
                    "log",
                    msg,
                    NowMs(),
                    CurrentThreadId()
                };
                FormatAndWrite(warn, nullptr);
                return;
            }

            g_file.file = opened;
            std::atexit(CloseLogFile);
        }

        void WriteDefault(const LogRecord& rec) noexcept {
            EnsureFileInitialized();
            FormatAndWrite(rec, g_file.file);
        }

        void EmitMessage(Level level, const char* category, const char* message) noexcept {
            const LogRecord rec{
                level,
                category ? category : "",
                message ? message : "",
                NowMs(),
                CurrentThreadId()
            };

            CaptureCrashRing(rec);

            if (g_hasSink.load(std::memory_order_acquire)) {
                Sink sink;
                bool has = false;
                {
                    std::lock_guard<std::mutex> lk(g_sinkMutex);
                    if (g_sink) {
                        sink = g_sink;
                        has = true;
                    }
                }
                if (has) {
                    std::lock_guard<std::recursive_mutex> lk(g_writeMutex);
                    try {
                        sink(rec);
                    } catch (...) {
                    }
                    return;
                }
            }

            std::lock_guard<std::recursive_mutex> lk(g_writeMutex);
            WriteDefault(rec);
        }

        bool AssertShouldAbort() noexcept {
#if defined(NDEBUG) && !defined(_DEBUG)
            const char* env = std::getenv("ZEKIT_ASSERT_ABORT");
            if (!env || !*env) return false;
            return !(env[0] == '0' && env[1] == '\0');
#else
            return true;
#endif
        }

    } // namespace

    int CurrentLevelValue() noexcept {
        return g_level.load(std::memory_order_relaxed);
    }

    void SetLevel(Level level) noexcept {
        int v = level.value;
        if (v < static_cast<int>(Level::Off)) v = static_cast<int>(Level::Off);
        if (v > static_cast<int>(Level::Trace)) v = static_cast<int>(Level::Trace);
        g_level.store(v, std::memory_order_relaxed);
    }

    bool IsEnabled(Level level) noexcept {
        const int current = g_level.load(std::memory_order_relaxed);
        return level.value > static_cast<int>(Level::Off) && level.value <= current;
    }

    void SetSink(Sink sink) {
        {
            std::lock_guard<std::mutex> lk(g_sinkMutex);
            g_sink = std::move(sink);
            g_hasSink.store(static_cast<bool>(g_sink), std::memory_order_release);
        }
    }

    void ResetSink() {
        {
            std::lock_guard<std::mutex> lk(g_sinkMutex);
            g_sink = nullptr;
            g_hasSink.store(false, std::memory_order_release);
        }
    }

    const char* LevelName(Level level) noexcept {
        switch (level.value) {
        case Level::Off:   return "Off";
        case Level::Error: return "Error";
        case Level::Warn:  return "Warn";
        case Level::Info:  return "Info";
        case Level::Debug: return "Debug";
        case Level::Trace: return "Trace";
        default:           return "Unknown";
        }
    }

    namespace Detail {

        std::size_t CopyCrashRingLog(char (*dst)[kCrashRingLineBytes],
                                     std::size_t maxLines) noexcept {
            if (!dst || maxLines == 0) return 0;

            const uint64_t total = g_crashRingSeq.load(std::memory_order_acquire);
            std::size_t count = total < kCrashRingLines
                ? static_cast<std::size_t>(total)
                : kCrashRingLines;
            if (count > maxLines) count = maxLines;

            const uint64_t start = total - count;
            std::size_t out = 0;
            for (uint64_t i = 0; i < count; ++i) {
                const uint64_t ordinal = start + i;
                CrashRingSlot& slot = g_crashRing[ordinal % kCrashRingLines];
                const uint32_t expected =
                    static_cast<uint32_t>(ordinal) * 2u + 2u;
                bool ok = false;
                for (int attempt = 0; attempt < 2; ++attempt) {
                    const uint32_t before = slot.seq.load(std::memory_order_acquire);
                    if (before != expected) continue;  // writing or overwritten
                    std::memcpy(dst[out], slot.text, kCrashRingLineBytes);
                    dst[out][kCrashRingLineBytes - 1] = '\0';
                    std::atomic_thread_fence(std::memory_order_acquire);
                    if (slot.seq.load(std::memory_order_acquire) == expected) {
                        ok = true;
                        break;
                    }
                }
                if (ok) ++out;
            }
            return out;
        }

        void Logf(Level level, const char* category, const char* fmt, ...) noexcept {
            if (!IsEnabled(level)) return;

            char msg[kMessageCapacity + 1];
            msg[0] = '\0';

            va_list args;
            va_start(args, fmt);
            const int needed = std::vsnprintf(msg, sizeof msg, fmt ? fmt : "", args);
            va_end(args);

            if (needed < 0) {
                msg[0] = '\0';
            } else if (static_cast<std::size_t>(needed) > kMessageCapacity) {
                const std::size_t keep = kMessageCapacity - 3;
                msg[keep] = '\0';
                std::memcpy(msg + keep, "\xE2\x80\xA6", 3);
                msg[kMessageCapacity] = '\0';
            }

            EmitMessage(level, category, msg);
        }

        void AssertFail(const char* file, int line, const char* fmt, ...) noexcept {
            char msg[kMessageCapacity + 1];
            const char* f = file ? file : "?";
            int pos = std::snprintf(msg, sizeof msg, "%s:%d: ", f, line);
            if (pos < 0) pos = 0;
            if (static_cast<std::size_t>(pos) >= sizeof msg) pos = static_cast<int>(sizeof msg) - 1;

            va_list args;
            va_start(args, fmt);
            const int needed = std::vsnprintf(msg + pos, sizeof msg - static_cast<std::size_t>(pos),
                fmt ? fmt : "", args);
            va_end(args);

            if (needed < 0) {
                msg[pos] = '\0';
            } else if (static_cast<std::size_t>(pos + needed) > kMessageCapacity) {
                const std::size_t keep = kMessageCapacity - 3;
                if (static_cast<std::size_t>(pos) > keep) pos = static_cast<int>(keep);
                msg[keep] = '\0';
                std::memcpy(msg + keep, "\xE2\x80\xA6", 3);
                msg[kMessageCapacity] = '\0';
            }

            EmitMessage(Level(Level::Error), "assert", msg);
            if (AssertShouldAbort()) std::abort();
        }

    } // namespace Detail

    StreamLine::StreamLine(Level level, const char* category) noexcept
        : level_(level),
          category_(category ? category : ""),
          enabled_(IsEnabled(level)),
          truncated_(false) {
        buffer_[0] = '\0';
    }

    StreamLine::~StreamLine() {
        if (!enabled_ || !IsEnabled(level_)) return;
        buffer_[length_] = '\0';
        EmitMessage(level_, category_, buffer_);
    }

    void StreamLine::Append(const char* p, std::size_t n) noexcept {
        if (!enabled_ || truncated_ || !p || n == 0) return;
        if (length_ + n <= kMessageCapacity) {
            std::memcpy(buffer_ + length_, p, n);
            length_ += n;
            buffer_[length_] = '\0';
            return;
        }
        const std::size_t limit = kMessageCapacity >= 3 ? kMessageCapacity - 3 : 0;
        if (length_ > limit) length_ = limit;
        std::size_t keep = limit - length_;
        if (keep > n) keep = n;
        if (keep > 0) std::memcpy(buffer_ + length_, p, keep);
        length_ += keep;
        std::memcpy(buffer_ + length_, "\xE2\x80\xA6", 3);
        length_ += 3;
        buffer_[length_] = '\0';
        truncated_ = true;
    }

} // namespace Log
} // namespace Kit
