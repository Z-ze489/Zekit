#include "include/ZeCrash.h"
#include "include/ZeLog.h"

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <mutex>
#include <new>
#include <typeinfo>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <dbghelp.h>
#  include <tlhelp32.h>
#  include <signal.h>
#elif defined(__linux__) && !defined(__ANDROID__)
#  include <dlfcn.h>
#  include <execinfo.h>
#  include <fcntl.h>
#  include <signal.h>
#  include <sys/prctl.h>
#  include <sys/syscall.h>
#  include <time.h>
#  include <ucontext.h>
#  include <unistd.h>
#else
#  include <csignal>
#endif

namespace Kit {
namespace {

    // ------------------------------------------------------------------
    //  Shared state (all fixed-size, preallocated: crash paths never touch
    //  the heap and never take a lock).
    // ------------------------------------------------------------------
    constexpr std::size_t kOutCapacity = 128 * 1024;
    constexpr std::size_t kDirCapacity = 384;
    constexpr std::size_t kPathCapacity = 600;
    constexpr std::size_t kSummaryCapacity = 512;

    char g_out[kOutCapacity];
    char g_dir[kDirCapacity] = ".";
    char g_reportPath[kPathCapacity] = "";
    std::atomic<bool> g_hasReportPath{ false };
    std::atomic<bool> g_installed{ false };
    std::atomic<bool> g_disabled{ false };
    std::atomic<bool> g_inHandler{ false };
    [[maybe_unused]] bool g_dumpMemory = false;

    // Runtime summary published by Zekit.cpp (window count / backend API /
    // client size). Readers in the crash handler are lock-free via seqlock.
    std::mutex g_summaryMutex;
    std::atomic<uint32_t> g_summarySeq{ 0 };
    char g_summary[kSummaryCapacity] = "";

    // ------------------------------------------------------------------
    //  Bounded string builder for the report text.
    // ------------------------------------------------------------------
    struct OutBuf {
        char* p = g_out;
        char* end = g_out + kOutCapacity;
        bool truncated = false;
    };

    void AppendBytes(OutBuf& b, const char* s, std::size_t n) noexcept {
        if (!s || n == 0) return;
        const std::size_t room = static_cast<std::size_t>(b.end - b.p);
        if (n >= room) {
            if (room > 0) std::memcpy(b.p, s, room - 1);
            b.p = b.end - 1;
            b.truncated = true;
            return;
        }
        std::memcpy(b.p, s, n);
        b.p += n;
    }

    void AppendStr(OutBuf& b, const char* s) noexcept {
        if (!s) return;
        std::size_t n = 0;
        while (s[n] != '\0') ++n;
        AppendBytes(b, s, n);
    }

    void AppendChar(OutBuf& b, char c) noexcept {
        if (b.p + 1 >= b.end) { b.truncated = true; return; }
        *b.p++ = c;
    }

    void AppendUnsigned(OutBuf& b, unsigned long long v) noexcept {
        char tmp[24];
        std::size_t n = 0;
        if (v == 0) {
            tmp[n++] = '0';
        } else {
            while (v > 0) {
                tmp[n++] = static_cast<char>('0' + (v % 10ull));
                v /= 10ull;
            }
        }
        char rev[24];
        for (std::size_t i = 0; i < n; ++i) rev[i] = tmp[n - 1 - i];
        AppendBytes(b, rev, n);
    }

    void AppendHexDigits(OutBuf& b, unsigned long long v, int minDigits) noexcept {
        static const char kHex[] = "0123456789abcdef";
        char tmp[24];
        int n = 0;
        if (v == 0) {
            tmp[n++] = '0';
        } else {
            while (v > 0) {
                tmp[n++] = kHex[v & 0xfull];
                v >>= 4;
            }
        }
        while (n < minDigits && n < 16) tmp[n++] = '0';
        char rev[24];
        for (int i = 0; i < n; ++i) rev[i] = tmp[n - 1 - i];
        AppendBytes(b, rev, static_cast<std::size_t>(n));
    }

    void AppendHex(OutBuf& b, unsigned long long v, int minDigits = 1) noexcept {
        AppendStr(b, "0x");
        AppendHexDigits(b, v, minDigits);
    }

    void AppendKeyStr(OutBuf& b, const char* key, const char* value) noexcept {
        AppendStr(b, key);
        AppendStr(b, ": ");
        AppendStr(b, value ? value : "");
        AppendChar(b, '\n');
    }

    void AppendKeyUnsigned(OutBuf& b, const char* key, unsigned long long v) noexcept {
        AppendStr(b, key);
        AppendStr(b, ": ");
        AppendUnsigned(b, v);
        AppendChar(b, '\n');
    }

    void CopyBounded(char* dst, std::size_t cap, const char* src) noexcept {
        if (!dst || cap == 0) return;
        std::size_t i = 0;
        if (src) {
            while (i + 1 < cap && src[i] != '\0') {
                dst[i] = src[i];
                ++i;
            }
        }
        dst[i] = '\0';
    }

    // Minimal Itanium C++ ABI demangler for type names (e.g.
    // "St13runtime_error" -> "std::runtime_error"). Fixed buffer, no heap:
    // safe in the terminate handler as well. Falls back to the raw name when
    // it meets a construct it does not understand.
    void DemangleTypeName(const char* mangled, char* out, std::size_t cap) noexcept {
        if (!out || cap == 0) return;
        out[0] = '\0';
        if (!mangled) return;
        auto rawCopy = [&] {
            CopyBounded(out, cap, mangled);
        };
        if (mangled[0] != 'S' && mangled[0] != '_' && !(mangled[0] >= '0' && mangled[0] <= '9') &&
            !(mangled[0] >= 'A' && mangled[0] <= 'Z')) {
            rawCopy();
            return;
        }
        const char* p = mangled;
        if (p[0] == '_' && p[1] == 'Z') p += 2;
        std::size_t len = 0;
        auto emit = [&](const char* str, std::size_t n) -> bool {
            if (len + n + 1 >= cap) return false;
            std::memcpy(out + len, str, n);
            len += n;
            out[len] = '\0';
            return true;
        };
        auto emitName = [&]() -> bool {
            // source-name: <positive length><identifier>
            if (!(*p >= '1' && *p <= '9')) return false;
            unsigned long n = 0;
            while (*p >= '0' && *p <= '9') { n = n * 10 + (*p - '0'); ++p; }
            if (n == 0) return false;
            if (!emit(p, static_cast<std::size_t>(n))) return false;
            p += n;
            return true;
        };
        bool ok = true;
        bool first = true;
        while (*p && ok) {
            if (p[0] == 'S' && p[1] == 't' && first) {
                ok = emit("std::", 5);
                p += 2;
                if (!*p || !emitName()) { ok = false; break; }
                first = false;
            } else if (p[0] == 'N') {
                ++p;
                bool innerFirst = true;
                while (*p && *p != 'E' && ok) {
                    if (!innerFirst) ok = emit("::", 2);
                    innerFirst = false;
                    if (!ok || !emitName()) { ok = false; break; }
                }
                if (*p == 'E') ++p; else ok = false;
                first = false;
            } else if (p[0] == 'K') {
                ok = emit("const ", 6);
                ++p;
            } else if (p[0] == 'P') {
                ok = emit("*", 1);
                ++p;
            } else {
                if (!first) ok = emit("::", 2);
                first = false;
                if (!ok || !emitName()) { ok = false; break; }
            }
            if (!ok) break;
            // Type names are fully consumed after one source-name at top
            // level; unsupported suffixes (templates, qualifiers) fall back.
            if (*p != '\0') {
                ok = false;
            }
        }
        if (!ok || out[0] == '\0') rawCopy();
    }

    void CopyDir(const char* src) noexcept {
        if (!src || !*src) src = ".";
        CopyBounded(g_dir, sizeof(g_dir), src);
        // Strip trailing separators, but keep a bare "/" or "\\".
        std::size_t n = 0;
        while (g_dir[n] != '\0') ++n;
        while (n > 1 && (g_dir[n - 1] == '/' || g_dir[n - 1] == '\\')) {
            g_dir[--n] = '\0';
        }
    }

    unsigned long long CurrentPid() noexcept {
#if defined(_WIN32)
        return static_cast<unsigned long long>(::GetCurrentProcessId());
#elif defined(__linux__)
        return static_cast<unsigned long long>(::getpid());
#else
        return 0;
#endif
    }

    unsigned long long NowEpochSeconds() noexcept {
#if defined(_WIN32)
        FILETIME ft{};
        ::GetSystemTimeAsFileTime(&ft);
        ULARGE_INTEGER u{};
        u.LowPart = ft.dwLowDateTime;
        u.HighPart = ft.dwHighDateTime;
        // 100-ns intervals since 1601-01-01 -> seconds since 1970-01-01.
        const unsigned long long secs = u.QuadPart / 10000000ull;
        return secs > 11644473600ull ? secs - 11644473600ull : 0ull;
#elif defined(__linux__)
        struct timespec ts{};
        if (::clock_gettime(CLOCK_REALTIME, &ts) == 0)
            return static_cast<unsigned long long>(ts.tv_sec);
        return static_cast<unsigned long long>(::time(nullptr));
#else
        return 0;
#endif
    }

    // ------------------------------------------------------------------
    //  Runtime summary (lock-free for the crash reader).
    // ------------------------------------------------------------------
    void ReadRuntimeSummary(char* dst, std::size_t cap) noexcept {
        if (!dst || cap == 0) return;
        if (cap > kSummaryCapacity) cap = kSummaryCapacity;
        dst[0] = '\0';
        for (int attempt = 0; attempt < 16; ++attempt) {
            const uint32_t before = g_summarySeq.load(std::memory_order_acquire);
            if (before & 1u) continue;
            std::memcpy(dst, g_summary, cap);
            dst[cap - 1] = '\0';
            std::atomic_thread_fence(std::memory_order_acquire);
            if (g_summarySeq.load(std::memory_order_acquire) == before) return;
        }
        // The writer was interrupted mid-update (possibly by this very
        // signal on the same thread). Emit a safe placeholder rather than a
        // torn string.
        dst[0] = '\0';
    }

    // ------------------------------------------------------------------
    //  LastCrashReportPath
    // ------------------------------------------------------------------
    void PublishReportPath(const char* path) noexcept {
        CopyBounded(g_reportPath, sizeof(g_reportPath), path);
        g_hasReportPath.store(true, std::memory_order_release);
    }

#if defined(_WIN32)
    // ==================================================================
    //  Windows implementation
    //  NOTE: untested on this machine (Linux); reviewed by code inspection
    //  only. See report notes.
    // ==================================================================
    wchar_t g_dirW[kDirCapacity] = L".";
    wchar_t g_reportPathW[kPathCapacity] = L"";
    wchar_t g_dumpPathW[kPathCapacity] = L"";
    char g_reportPathNarrow[kPathCapacity] = "";

    using MiniDumpWriteDumpFn = BOOL (WINAPI*)(
        HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
        PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION,
        PMINIDUMP_CALLBACK_INFORMATION);
    using SymInitializeFn = BOOL (WINAPI*)(HANDLE, PCSTR, BOOL);
    using SymSetOptionsFn = DWORD (WINAPI*)(DWORD);
    using SymFromAddrFn = BOOL (WINAPI*)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO);

    HMODULE g_dbghelp = nullptr;
    MiniDumpWriteDumpFn g_miniDumpWriteDump = nullptr;
    SymInitializeFn g_symInitialize = nullptr;
    SymSetOptionsFn g_symSetOptions = nullptr;
    SymFromAddrFn g_symFromAddr = nullptr;

    void AppendWCharStr(wchar_t* dst, std::size_t cap, std::size_t& len,
                        const wchar_t* src) noexcept {
        if (!src) return;
        while (*src && len + 1 < cap) dst[len++] = *src++;
        dst[len] = L'\0';
    }

    void AppendWUnsigned(wchar_t* dst, std::size_t cap, std::size_t& len,
                         unsigned long long v) noexcept {
        wchar_t tmp[24];
        int n = 0;
        if (v == 0) tmp[n++] = L'0';
        else { while (v) { tmp[n++] = static_cast<wchar_t>(L'0' + (v % 10)); v /= 10; } }
        for (int i = n - 1; i >= 0 && len + 1 < cap; --i) dst[len++] = tmp[i];
        dst[len] = L'\0';
    }

    void BuildWindowsPaths() noexcept {
        wchar_t base[kPathCapacity];
        std::size_t len = 0;
        base[0] = L'\0';
        AppendWCharStr(base, kPathCapacity, len, g_dirW);
        if (len > 0 && base[len - 1] != L'/' && base[len - 1] != L'\\' &&
            !(len == 1 && base[0] == L'/'))
            AppendWCharStr(base, kPathCapacity, len, L"\\");
        AppendWCharStr(base, kPathCapacity, len, L"zekit-crash-");
        AppendWUnsigned(base, kPathCapacity, len, CurrentPid());
        AppendWCharStr(base, kPathCapacity, len, L"-");
        AppendWUnsigned(base, kPathCapacity, len, NowEpochSeconds());

        std::size_t tlen = 0;
        g_reportPathW[0] = L'\0';
        AppendWCharStr(g_reportPathW, kPathCapacity, tlen, base);
        AppendWCharStr(g_reportPathW, kPathCapacity, tlen, L".txt");

        std::size_t dlen = 0;
        g_dumpPathW[0] = L'\0';
        AppendWCharStr(g_dumpPathW, kPathCapacity, dlen, base);
        AppendWCharStr(g_dumpPathW, kPathCapacity, dlen, L".dmp");

        ::WideCharToMultiByte(CP_UTF8, 0, g_reportPathW, -1,
            g_reportPathNarrow, static_cast<int>(sizeof(g_reportPathNarrow)),
            nullptr, nullptr);
        g_reportPathNarrow[sizeof(g_reportPathNarrow) - 1] = '\0';
        PublishReportPath(g_reportPathNarrow);
    }

    void WriteReportWindows(const wchar_t* path, const char* data, std::size_t len) noexcept {
        HANDLE h = ::CreateFileW(path, GENERIC_WRITE, 0, nullptr,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        std::size_t off = 0;
        while (off < len) {
            DWORD chunk = static_cast<DWORD>(
                (len - off) > 0x40000000u ? 0x40000000u : (len - off));
            DWORD written = 0;
            if (!::WriteFile(h, data + off, chunk, &written, nullptr) || written == 0)
                break;
            off += written;
        }
        ::CloseHandle(h);
    }

    void AppendWindowsModuleList(OutBuf& b) noexcept {
        HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, ::GetCurrentProcessId());
        if (snap == INVALID_HANDLE_VALUE) {
            AppendStr(b, "  (module list unavailable)\n");
            return;
        }
        MODULEENTRY32W me{};
        me.dwSize = sizeof(me);
        if (::Module32FirstW(snap, &me)) {
            do {
                char nameUtf8[260];
                const int cn = ::WideCharToMultiByte(CP_UTF8, 0, me.szModule, -1,
                    nameUtf8, static_cast<int>(sizeof(nameUtf8)), nullptr, nullptr);
                if (cn <= 0) nameUtf8[0] = '\0';
                nameUtf8[sizeof(nameUtf8) - 1] = '\0';
                AppendStr(b, "  ");
                AppendHex(b, reinterpret_cast<unsigned long long>(me.modBaseAddr), 16);
                AppendStr(b, " size=");
                AppendHex(b, static_cast<unsigned long long>(me.modBaseSize), 1);
                AppendStr(b, " ");
                AppendStr(b, nameUtf8);
                AppendChar(b, '\n');
            } while (::Module32NextW(snap, &me));
        }
        ::CloseHandle(snap);
    }

    void AppendWindowsStack(OutBuf& b) noexcept {
        void* frames[64];
        const USHORT n = ::CaptureStackBackTrace(0, 64, frames, nullptr);
        const HANDLE proc = ::GetCurrentProcess();
        if (g_symInitialize && g_symSetOptions) {
            g_symSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
            // The process handle is not being debugged; Initialize is
            // best-effort and a repeated failure simply leaves raw addresses.
            g_symInitialize(proc, nullptr, TRUE);
        }
        alignas(8) unsigned char symStorage[sizeof(SYMBOL_INFO) + 256];
        for (USHORT i = 0; i < n; ++i) {
            const unsigned long long addr =
                reinterpret_cast<unsigned long long>(frames[i]);
            AppendStr(b, "  #");
            AppendUnsigned(b, i);
            AppendChar(b, ' ');
            AppendHex(b, addr, 16);
            bool resolved = false;
            if (g_symFromAddr) {
                std::memset(symStorage, 0, sizeof(symStorage));
                SYMBOL_INFO* si = reinterpret_cast<SYMBOL_INFO*>(symStorage);
                si->SizeOfStruct = sizeof(SYMBOL_INFO);
                si->MaxNameLen = 255;
                DWORD64 disp = 0;
                if (g_symFromAddr(proc, addr, &disp, si)) {
                    AppendStr(b, " in ");
                    AppendStr(b, si->Name);
                    AppendStr(b, "+");
                    AppendHex(b, static_cast<unsigned long long>(disp), 1);
                    resolved = true;
                }
            }
            if (!resolved) AppendStr(b, " in ?");
            AppendChar(b, '\n');
        }
        if (n == 0) AppendStr(b, "  (no frames)\n");
    }

    void AppendWindowsLogAndSummary(OutBuf& b) noexcept {
        static char lines[Log::Detail::kCrashRingLines][Log::Detail::kCrashRingLineBytes];
        const std::size_t count = Log::Detail::CopyCrashRingLog(lines,
            Log::Detail::kCrashRingLines);
        AppendStr(b, "logTail (last 64 lines):\n");
        for (std::size_t i = 0; i < count; ++i) {
            AppendStr(b, "  ");
            AppendStr(b, lines[i]);
            AppendChar(b, '\n');
        }
        if (count == 0) AppendStr(b, "  (empty)\n");

        char summary[kSummaryCapacity];
        ReadRuntimeSummary(summary, sizeof(summary));
        AppendStr(b, "runtimeSummary: ");
        if (summary[0] == '\0')
            AppendStr(b, "windows=0 backend=none");
        else
            AppendStr(b, summary);
        AppendChar(b, '\n');
    }

    LONG WINAPI CrashUnhandledExceptionFilter(EXCEPTION_POINTERS* ep) {
        if (g_inHandler.exchange(true, std::memory_order_acq_rel)) {
            ::TerminateProcess(::GetCurrentProcess(), 1);
            return EXCEPTION_EXECUTE_HANDLER;
        }
        // Reset the filter so a second fault inside this handler terminates
        // immediately instead of re-entering us.
        ::SetUnhandledExceptionFilter(nullptr);

        BuildWindowsPaths();

        const DWORD code = (ep && ep->ExceptionRecord)
            ? ep->ExceptionRecord->ExceptionCode : 0;
        const unsigned long long fault =
            (ep && ep->ExceptionRecord)
            ? reinterpret_cast<unsigned long long>(ep->ExceptionRecord->ExceptionAddress)
            : 0ull;

        // Dump first: MiniDumpWriteDump is the only reliable way to capture
        // native registers/memory; the text report below is written even if
        // dbghelp.dll (or the dump call) is unavailable.
        bool dumpWritten = false;
        if (g_miniDumpWriteDump) {
            HANDLE hDump = ::CreateFileW(g_dumpPathW, GENERIC_WRITE, 0, nullptr,
                CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hDump != INVALID_HANDLE_VALUE) {
                MINIDUMP_EXCEPTION_INFORMATION mei{};
                mei.ThreadId = ::GetCurrentThreadId();
                mei.ExceptionPointers = ep;
                mei.ClientPointers = FALSE;
                MINIDUMP_TYPE type = MiniDumpNormal;
                if (g_dumpMemory) {
                    type = static_cast<MINIDUMP_TYPE>(
                        MiniDumpWithFullMemory | MiniDumpWithDataSegs |
                        MiniDumpWithHandleData);
                }
                dumpWritten = g_miniDumpWriteDump(::GetCurrentProcess(),
                    ::GetCurrentProcessId(), hDump, type,
                    ep ? &mei : nullptr, nullptr, nullptr) != FALSE;
                ::CloseHandle(hDump);
            }
        }

        OutBuf b;
        AppendStr(b, "=== Zekit Crash Report ===\n");
        AppendKeyStr(b, "kind", "unhandled-exception");
        AppendKeyStr(b, "signal", "none");
        AppendKeyUnsigned(b, "terminate", 0);
        AppendStr(b, "exceptionCode: ");
        AppendHex(b, static_cast<unsigned long long>(code), 8);
        AppendChar(b, '\n');
        AppendStr(b, "exceptionAddress: ");
        AppendHex(b, fault, 16);
        AppendChar(b, '\n');
        AppendKeyUnsigned(b, "pid", CurrentPid());
        AppendKeyUnsigned(b, "threadId",
            static_cast<unsigned long long>(::GetCurrentThreadId()));
        char threadName[64] = "unknown";
        // No portable per-thread name installed by default on Windows; keep
        // the field present so the format matches the Linux report.
        AppendKeyStr(b, "threadName", threadName);
        AppendKeyUnsigned(b, "timestamp", NowEpochSeconds());
        AppendKeyUnsigned(b, "minidumpWritten", dumpWritten ? 1 : 0);
        AppendStr(b, "modules:\n");
        AppendWindowsModuleList(b);
        AppendStr(b, "stack:\n");
        AppendWindowsStack(b);
        AppendWindowsLogAndSummary(b);

        WriteReportWindows(g_reportPathW, g_out, static_cast<std::size_t>(b.p - g_out));
        // Returning EXCEPTION_EXECUTE_HANDLER lets the OS terminate the
        // process with the original exception code.
        return EXCEPTION_EXECUTE_HANDLER;
    }

    void CrashTerminateHandlerWin() {
        if (g_inHandler.exchange(true, std::memory_order_acq_rel)) {
            ::TerminateProcess(::GetCurrentProcess(), 134);
            return;
        }
        BuildWindowsPaths();

        char typeName[256] = "none";
        char typeNameRaw[256] = "";
        char what[512] = "";
        if (std::exception_ptr ep = std::current_exception()) {
            try {
                std::rethrow_exception(ep);
            } catch (const std::exception& e) {
                CopyBounded(typeNameRaw, sizeof(typeNameRaw), typeid(e).name());
                DemangleTypeName(typeNameRaw, typeName, sizeof(typeName));
                CopyBounded(what, sizeof(what), e.what());
            } catch (...) {
                CopyBounded(typeName, sizeof(typeName), "(non-std exception)");
            }
        }

        OutBuf b;
        AppendStr(b, "=== Zekit Crash Report ===\n");
        AppendKeyStr(b, "kind", "terminate");
        AppendKeyStr(b, "signal", "none");
        AppendKeyUnsigned(b, "terminate", 1);
        AppendKeyStr(b, "exceptionType", typeName);
        if (typeNameRaw[0] != '\0')
            AppendKeyStr(b, "exceptionTypeRaw", typeNameRaw);
        AppendKeyStr(b, "what", what);
        AppendKeyUnsigned(b, "pid", CurrentPid());
        AppendKeyUnsigned(b, "threadId",
            static_cast<unsigned long long>(::GetCurrentThreadId()));
        AppendKeyStr(b, "threadName", "unknown");
        AppendKeyUnsigned(b, "timestamp", NowEpochSeconds());
        AppendStr(b, "modules:\n");
        AppendWindowsModuleList(b);
        AppendStr(b, "stack:\n");
        AppendWindowsStack(b);
        AppendWindowsLogAndSummary(b);

        WriteReportWindows(g_reportPathW, g_out, static_cast<std::size_t>(b.p - g_out));
        ::TerminateProcess(::GetCurrentProcess(), 134);
    }

    void InstallPlatformHandlers() noexcept {
        // Wide copy of the output directory (UTF-8 -> UTF-16).
        const int n = ::MultiByteToWideChar(CP_UTF8, 0, g_dir, -1,
            g_dirW, static_cast<int>(kDirCapacity));
        if (n <= 0) {
            g_dirW[0] = L'.';
            g_dirW[1] = L'\0';
        }

        // Preload dbghelp once at install time (not inside the crash path,
        // where LoadLibrary may allocate or block). If it is missing, the
        // exception filter degrades to a text-only stack report.
        g_dbghelp = ::LoadLibraryW(L"dbghelp.dll");
        if (g_dbghelp) {
            g_miniDumpWriteDump = reinterpret_cast<MiniDumpWriteDumpFn>(
                reinterpret_cast<void*>(
                    ::GetProcAddress(g_dbghelp, "MiniDumpWriteDump")));
            g_symInitialize = reinterpret_cast<SymInitializeFn>(
                reinterpret_cast<void*>(
                    ::GetProcAddress(g_dbghelp, "SymInitialize")));
            g_symSetOptions = reinterpret_cast<SymSetOptionsFn>(
                reinterpret_cast<void*>(
                    ::GetProcAddress(g_dbghelp, "SymSetOptions")));
            g_symFromAddr = reinterpret_cast<SymFromAddrFn>(
                reinterpret_cast<void*>(
                    ::GetProcAddress(g_dbghelp, "SymFromAddr")));
        }

        ::SetUnhandledExceptionFilter(CrashUnhandledExceptionFilter);
    }
#elif defined(__linux__) && !defined(__ANDROID__)
    // ==================================================================
    //  Linux implementation (signal handler + terminate handler)
    // ==================================================================
    constexpr int kMaxFrames = 128;

    alignas(16) unsigned char g_altStack[64 * 1024];
    void* g_frames[kMaxFrames];
    char g_logLines[Log::Detail::kCrashRingLines][Log::Detail::kCrashRingLineBytes];
    char g_summaryCopy[kSummaryCapacity];

    const char* SignalName(int sig) noexcept {
        switch (sig) {
        case SIGSEGV: return "SIGSEGV";
        case SIGABRT: return "SIGABRT";
        case SIGBUS:  return "SIGBUS";
        case SIGFPE:  return "SIGFPE";
        case SIGILL:  return "SIGILL";
        default:      return "UNKNOWN";
        }
    }

    void GetThreadName(char* dst, std::size_t cap, bool& isMain) noexcept {
        if (!dst || cap == 0) return;
        dst[0] = '\0';
        char name[32];
        name[0] = '\0';
        if (::prctl(PR_GET_NAME, reinterpret_cast<unsigned long>(name), 0, 0, 0) != 0)
            name[0] = '\0';
        name[31] = '\0';
        const long tid = static_cast<long>(::syscall(SYS_gettid));
        isMain = (tid == static_cast<long>(::getpid()));
        if (name[0] == '\0') {
            CopyBounded(dst, cap, isMain ? "main" : "unknown");
        } else {
            CopyBounded(dst, cap, name);
        }
    }

    unsigned long GetThreadId() noexcept {
        return static_cast<unsigned long>(::syscall(SYS_gettid));
    }

    void BuildReportPath(const char* ext) noexcept {
        char path[kPathCapacity];
        std::size_t len = 0;
        auto append = [&](const char* s) {
            if (!s) return;
            while (*s && len + 1 < kPathCapacity) path[len++] = *s++;
        };
        append(g_dir);
        if (len > 0 && g_dir[0] != '\0' && g_dir[std::strlen(g_dir) - 1] != '/')
            append("/");
        append("zekit-crash-");
        char num[24];
        auto appendU = [&](unsigned long long v) {
            int n = 0;
            if (v == 0) num[n++] = '0';
            else { while (v) { num[n++] = static_cast<char>('0' + (v % 10)); v /= 10; } }
            for (int i = n - 1; i >= 0; --i) {
                if (len + 1 < kPathCapacity) path[len++] = num[i];
            }
        };
        appendU(CurrentPid());
        append("-");
        appendU(NowEpochSeconds());
        append(ext);
        path[len] = '\0';
        PublishReportPath(path);
    }

    void WriteAllFd(int fd, const char* data, std::size_t len) noexcept {
        std::size_t off = 0;
        while (off < len) {
            const ssize_t n = ::write(fd, data + off, len - off);
            if (n > 0) {
                off += static_cast<std::size_t>(n);
            } else if (n < 0 && errno == EINTR) {
                continue;
            } else {
                break;
            }
        }
    }

    void WriteReportFile(const char* path, const char* data, std::size_t len) noexcept {
        const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (fd < 0) return;
        WriteAllFd(fd, data, len);
        ::close(fd);
    }

    void AppendFramesLinux(OutBuf& b) noexcept {
        const int n = ::backtrace(g_frames, kMaxFrames);
        for (int i = 0; i < n; ++i) {
            const void* addr = g_frames[i];
            const unsigned long long au =
                reinterpret_cast<unsigned long long>(addr);
            AppendStr(b, "  #");
            AppendUnsigned(b, static_cast<unsigned long long>(i));
            AppendChar(b, ' ');
            AppendHex(b, au, 16);

            Dl_info info{};
            if (::dladdr(addr, &info)) {
                if (info.dli_sname && info.dli_sname[0] != '\0') {
                    const unsigned long long off =
                        au - reinterpret_cast<unsigned long long>(info.dli_saddr);
                    AppendStr(b, " in ");
                    AppendStr(b, info.dli_sname);
                    AppendChar(b, '+');
                    AppendHex(b, off, 1);
                    if (info.dli_fname && info.dli_fname[0] != '\0') {
                        AppendStr(b, " [");
                        AppendStr(b, info.dli_fname);
                        AppendChar(b, ']');
                    }
                } else if (info.dli_fname && info.dli_fname[0] != '\0') {
                    const unsigned long long off =
                        au - reinterpret_cast<unsigned long long>(info.dli_fbase);
                    AppendStr(b, " in ?+");
                    AppendHex(b, off, 1);
                    AppendStr(b, " [");
                    AppendStr(b, info.dli_fname);
                    AppendChar(b, ']');
                } else {
                    AppendStr(b, " in ? [unknown]");
                }
            } else {
                AppendStr(b, " in ? [unknown]");
            }
            AppendChar(b, '\n');
        }
        if (n == 0) AppendStr(b, "  (no frames)\n");
    }

    void AppendLogTailLinux(OutBuf& b) noexcept {
        const std::size_t count = Log::Detail::CopyCrashRingLog(
            g_logLines, Log::Detail::kCrashRingLines);
        AppendStr(b, "logTail (last 64 lines):\n");
        for (std::size_t i = 0; i < count; ++i) {
            AppendStr(b, "  ");
            AppendStr(b, g_logLines[i]);
            AppendChar(b, '\n');
        }
        if (count == 0) AppendStr(b, "  (empty)\n");
    }

    void AppendRuntimeSummaryLinux(OutBuf& b) noexcept {
        ReadRuntimeSummary(g_summaryCopy, sizeof(g_summaryCopy));
        AppendStr(b, "runtimeSummary: ");
        if (g_summaryCopy[0] == '\0')
            AppendStr(b, "windows=0 backend=none");
        else
            AppendStr(b, g_summaryCopy);
        AppendChar(b, '\n');
    }

    // The POSIX signal handler. Async-signal-safe subset: fixed static
    // buffers, manual formatting, open/write/close, backtrace()+dladdr()
    // (warmed up at install time), no malloc, no std::string, no locks.
    void CrashSignalHandler(int sig, siginfo_t* info, void* uctxRaw) {
        if (g_inHandler.exchange(true, std::memory_order_acq_rel)) {
            // Already handling a crash (nested fault): reset to default and
            // leave immediately; SA_RESETHAND is a second line of defence.
            struct sigaction dfl{};
            dfl.sa_handler = SIG_DFL;
            sigemptyset(&dfl.sa_mask);
            ::sigaction(sig, &dfl, nullptr);
            ::_exit(128 + sig);
        }

        // SA_RESETHAND already restored the default disposition on entry;
        // do it explicitly as well so no nested signal can re-enter us.
        struct sigaction dfl{};
        dfl.sa_handler = SIG_DFL;
        sigemptyset(&dfl.sa_mask);
        ::sigaction(sig, &dfl, nullptr);

        BuildReportPath(".txt");

        char threadName[64];
        bool isMain = false;
        GetThreadName(threadName, sizeof(threadName), isMain);
        const unsigned long tid = GetThreadId();

        const bool addrSignal =
            (sig == SIGSEGV || sig == SIGBUS || sig == SIGFPE || sig == SIGILL);
        unsigned long long faultAddr = 0;
        if (addrSignal && info) {
            faultAddr = reinterpret_cast<unsigned long long>(info->si_addr);
        }

        // Faulting program counter from the signal context: always available
        // even when the overflowed stack makes unwinding unsafe.
        unsigned long long faultPc = 0;
        if (uctxRaw) {
            const ucontext_t* uc = static_cast<const ucontext_t*>(uctxRaw);
#if defined(__x86_64__)
            faultPc = static_cast<unsigned long long>(uc->uc_mcontext.gregs[REG_RIP]);
#elif defined(__i386__)
            faultPc = static_cast<unsigned long long>(uc->uc_mcontext.gregs[REG_EIP]);
#elif defined(__aarch64__)
            faultPc = static_cast<unsigned long long>(uc->uc_mcontext.pc);
#endif
        }

        OutBuf b;
        AppendStr(b, "=== Zekit Crash Report ===\n");
        AppendKeyStr(b, "kind", "signal");
        AppendKeyStr(b, "signal", SignalName(sig));
        AppendKeyUnsigned(b, "signalNumber", static_cast<unsigned long long>(sig));
        AppendStr(b, "faultAddress: ");
        AppendHex(b, faultAddr, 16);
        AppendChar(b, '\n');
        AppendKeyUnsigned(b, "terminate", 0);
        AppendKeyUnsigned(b, "pid", CurrentPid());
        AppendKeyStr(b, "threadName", threadName);
        AppendKeyUnsigned(b, "isMainThread", isMain ? 1 : 0);
        AppendKeyUnsigned(b, "threadId", static_cast<unsigned long long>(tid));
        AppendKeyUnsigned(b, "timestamp", NowEpochSeconds());
        AppendKeyStr(b, "reportPath", g_reportPath);
        if (faultPc != 0) {
            AppendStr(b, "faultPc: ");
            AppendHex(b, faultPc, 16);
            Dl_info di{};
            if (::dladdr(reinterpret_cast<void*>(faultPc), &di) && di.dli_sname) {
                AppendStr(b, " in ");
                AppendStr(b, di.dli_sname);
                AppendChar(b, '+');
                AppendHex(b,
                    faultPc - reinterpret_cast<unsigned long long>(di.dli_saddr), 1);
            }
            AppendChar(b, '\n');
        }
        AppendStr(b, "stack:\n");
        AppendFramesLinux(b);
        AppendLogTailLinux(b);
        AppendRuntimeSummaryLinux(b);
        if (b.truncated) AppendStr(b, "\n[report truncated]\n");

        WriteReportFile(g_reportPath, g_out, static_cast<std::size_t>(b.p - g_out));
        ::_exit(128 + sig);
    }

    void CrashTerminateHandlerLinux() {
        if (g_inHandler.exchange(true, std::memory_order_acq_rel)) {
            ::_exit(134);
        }

        BuildReportPath(".txt");

        char typeName[256] = "none";
        char typeNameRaw[256] = "";
        char what[512] = "";
        if (std::exception_ptr ep = std::current_exception()) {
            try {
                std::rethrow_exception(ep);
            } catch (const std::exception& e) {
                CopyBounded(typeNameRaw, sizeof(typeNameRaw), typeid(e).name());
                DemangleTypeName(typeNameRaw, typeName, sizeof(typeName));
                CopyBounded(what, sizeof(what), e.what());
            } catch (...) {
                CopyBounded(typeName, sizeof(typeName), "(non-std exception)");
            }
        }

        char threadName[64];
        bool isMain = false;
        GetThreadName(threadName, sizeof(threadName), isMain);
        const unsigned long tid = GetThreadId();

        OutBuf b;
        AppendStr(b, "=== Zekit Crash Report ===\n");
        AppendKeyStr(b, "kind", "terminate");
        AppendKeyStr(b, "signal", "none");
        AppendKeyUnsigned(b, "terminate", 1);
        AppendKeyStr(b, "exceptionType", typeName);
        if (typeNameRaw[0] != '\0')
            AppendKeyStr(b, "exceptionTypeRaw", typeNameRaw);
        AppendKeyStr(b, "what", what);
        AppendKeyUnsigned(b, "pid", CurrentPid());
        AppendKeyStr(b, "threadName", threadName);
        AppendKeyUnsigned(b, "isMainThread", isMain ? 1 : 0);
        AppendKeyUnsigned(b, "threadId", static_cast<unsigned long long>(tid));
        AppendKeyUnsigned(b, "timestamp", NowEpochSeconds());
        AppendKeyStr(b, "reportPath", g_reportPath);
        AppendStr(b, "stack:\n");
        AppendFramesLinux(b);
        AppendLogTailLinux(b);
        AppendRuntimeSummaryLinux(b);
        if (b.truncated) AppendStr(b, "\n[report truncated]\n");

        WriteReportFile(g_reportPath, g_out, static_cast<std::size_t>(b.p - g_out));

        // Mirror normal std::terminate behavior: die from SIGABRT, but with
        // the disposition reset to default so the signal handler does not
        // write a second report.
        struct sigaction dfl{};
        dfl.sa_handler = SIG_DFL;
        sigemptyset(&dfl.sa_mask);
        ::sigaction(SIGABRT, &dfl, nullptr);
        ::raise(SIGABRT);
        ::_exit(134);
    }

    void InstallPlatformHandlers() noexcept {
        // Alternate signal stack: a stack-overflow SIGSEGV still has a valid
        // stack on which the handler can run.
        stack_t ss{};
        ss.ss_sp = g_altStack;
        ss.ss_size = sizeof(g_altStack);
        ss.ss_flags = 0;
        ::sigaltstack(&ss, nullptr);

        // Warm up backtrace() and dladdr() outside the crash path: glibc's
        // first backtrace() may lazily load libgcc with the dynamic loader,
        // which allocates. After warm-up the handler stays allocation-free.
        {
            void* warm[8];
            const int n = ::backtrace(warm, 8);
            Dl_info di{};
            if (n > 0) ::dladdr(warm[0], &di);
        }

        struct sigaction sa{};
        sa.sa_sigaction = CrashSignalHandler;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
        ::sigemptyset(&sa.sa_mask);
        const int signals[] = { SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL };
        for (int sig : signals) {
            ::sigaction(sig, &sa, nullptr);
        }
    }
#else
    // Other platforms (Android, ...): minimal fallback, no POSIX backtrace.
    void InstallPlatformHandlers() noexcept {}
#endif

} // namespace

// ------------------------------------------------------------------
//  Public API
// ------------------------------------------------------------------
void InstallCrashHandler(const CrashOptions& options) {
    bool expected = false;
    if (!g_installed.compare_exchange_strong(expected, true,
            std::memory_order_acq_rel)) {
        return;   // idempotent
    }

    const char* off = std::getenv("ZEKIT_CRASH");
    if (off && off[0] == '0' && off[1] == '\0') {
        g_disabled.store(true, std::memory_order_release);
        return;
    }

    const char* envDir = std::getenv("ZEKIT_CRASH_DIR");
    const char* dir = (envDir && envDir[0] != '\0') ? envDir : options.dir.c_str();
    CopyDir(dir);
    g_dumpMemory = options.dumpMemory;
    g_hasReportPath.store(false, std::memory_order_release);

#if defined(_WIN32)
    InstallPlatformHandlers();
    if (options.installTerminateHandler)
        std::set_terminate(CrashTerminateHandlerWin);
#elif defined(__linux__) && !defined(__ANDROID__)
    InstallPlatformHandlers();
    if (options.installTerminateHandler)
        std::set_terminate(CrashTerminateHandlerLinux);
#else
    InstallPlatformHandlers();
    if (options.installTerminateHandler) {
        std::set_terminate([] {
            if (g_inHandler.exchange(true, std::memory_order_acq_rel)) std::_Exit(134);
            // No signal stack/backtrace on this platform; just exit.
            std::_Exit(134);
        });
    }
#endif
}

std::string LastCrashReportPath() {
    if (!g_hasReportPath.load(std::memory_order_acquire)) return {};
    return std::string(g_reportPath);
}

namespace CrashDetail {

    void SetRuntimeSummary(const char* text) noexcept {
        std::lock_guard<std::mutex> lock(g_summaryMutex);
        uint32_t seq = g_summarySeq.load(std::memory_order_relaxed);
        if (seq & 1u) ++seq;
        g_summarySeq.store(seq + 1u, std::memory_order_release); // odd: writing
        CopyBounded(g_summary, sizeof(g_summary), text);
        g_summarySeq.store(seq + 2u, std::memory_order_release); // even: ready
    }

    void CopyRuntimeSummary(char* dst, std::size_t cap) noexcept {
        ReadRuntimeSummary(dst, cap);
    }

} // namespace CrashDetail

} // namespace Kit
