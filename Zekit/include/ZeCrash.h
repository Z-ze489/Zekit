#pragma once

// ZeCrash.h: crash reporting (signal handlers + std::terminate + minidump).
//
// Design goals:
//   - A crash leaves an analyzable artifact on disk: signal/exception,
//     fault address, thread name, symbolized stack, the last 64 Kit::Log
//     lines, and a window/render-backend summary.
//   - The signal handler performs no heap allocation, no std::string / printf,
//     and takes no locks: it writes into preallocated static buffers and uses
//     write()/open() (Win32: CreateFile/WriteFile). It runs on a dedicated
//     alternate signal stack (SA_ONSTACK + sigaltstack), so stack overflows
//     are reported too, and uses SA_RESETHAND to break nested-crash loops.
//   - On Linux the report is <dir>/zekit-crash-<pid>-<ts>.txt.
//   - On Windows SetUnhandledExceptionFilter writes a .dmp via dynamically
//     loaded dbghelp (MiniDumpWriteDump) plus a same-named .txt. If dbghelp
//     is unavailable the .txt is still written with a text backtrace.
//   - Environment switches: ZEKIT_CRASH_DIR overrides the output directory;
//     ZEKIT_CRASH=0 disables crash handling entirely.

#include <cstddef>
#include <string>

namespace Kit {

    struct CrashOptions {
        std::string dir = ".";
        bool dumpMemory = false;
        bool installTerminateHandler = true;
    };

    // Installs the crash handlers. Idempotent: later calls are ignored.
    void InstallCrashHandler(const CrashOptions& options);

    // Path of the report written during this run, or an empty string if none
    // was written. Intended for diagnostics/tests; empty after a clean run.
    std::string LastCrashReportPath();

    // Internal hooks used by the library itself. Not part of the public API.
    namespace CrashDetail {
        // Updates the preallocated window/render-backend summary shown in
        // crash reports. Lock-free for readers (seqlock), no allocation in
        // the crash reader path.
        void SetRuntimeSummary(const char* text) noexcept;
        // Copies the latest summary into dst (NUL-terminated). Returns dst.
        void CopyRuntimeSummary(char* dst, std::size_t cap) noexcept;
    }

} // namespace Kit

// Convenience aliases so the API can also be used without the Kit:: prefix.
using Kit::CrashOptions;
using Kit::InstallCrashHandler;
using Kit::LastCrashReportPath;
