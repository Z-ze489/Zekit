#pragma once
// ===========================================================================
//  ZeApp.h — application entry helpers
// ===========================================================================
//
//  What this header gives you:
//    - ZEKIT_GUI_APP(AppType)      GUI program entry.
//          Windows : wWinMain + WINDOWS subsystem (no console window, so no
//                    console flash on startup). The command line is decoded
//                    with GetCommandLineW + CommandLineToArgvW into UTF-8
//                    argc/argv, and per-monitor-v2 DPI awareness is enabled
//                    before any window is created (falling back to
//                    SetProcessDPIAware()).
//          Linux/macOS: ordinary main().
//    - ZEKIT_CONSOLE_APP(AppType)  Console program entry (useful for debugging).
//          Windows : main + CONSOLE subsystem, so printf/stdout work.
//          Linux/macOS: identical to ZEKIT_GUI_APP.
//    - Kit::RunApp<AppType>(argc, argv)
//          Constructs AppType, calls its Run(argc, argv), and turns any
//          escaping exception into an error log plus exit code 1. On the
//          Windows GUI entry it also shows a native error dialog.
//
//  AppType only needs one method:
//      class MyApp {
//      public:
//          int Run(int argc, char** argv);
//      };
//
//  Windows notes
//  -------------
//  A WINDOWS-subsystem executable has no stdout/stderr attached to a console.
//  Anything written with printf / std::cout is silently lost. Diagnostics go
//  through the ZEKIT_LOG* macros (see ZeLog.h): on Windows the default sink
//  writes to the debugger output channel when a debugger is attached
//  (OutputDebugStringW), and otherwise to stderr. When launched from a
//  console the stderr stream is still inherited, so redirecting it to a file
//  also captures the log.
//
//  Because there is no terminal, debugging a GUI build works best in one of
//  these ways:
//    1. Build with -DZEKIT_CONSOLE=ON (the gallery example produces a
//       companion console-subsystem executable), or build a target that uses
//       ZEKIT_CONSOLE_APP so logs are visible directly in the terminal.
//    2. Run under a debugger: the log sink writes to the debugger output
//       window automatically.
//    3. Redirect stderr from a console (the hidden process still inherits the
//       parent's standard handles): app.exe 2> log.txt.
//    4. At run time, setting the environment variable ZEKIT_CONSOLE=1 makes
//       the legacy ZEKIT_APP_ENTRY path allocate/show a console when it is
//       available.
//
//  This header only provides the entry shell; it does not alter Kit::Window
//  initialization in any way.
// ===========================================================================

#include "Zekit.h"

#include <exception>
#include <string>
#include <vector>

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <shellapi.h>      // CommandLineToArgvW
#endif

namespace Kit {

namespace Detail {

#if defined(_WIN32)
    // Shows a fatal-error dialog for the Windows GUI entry. The message is
    // UTF-8 and converted to UTF-16 for MessageBoxW.
    inline void ShowFatalErrorDialog(const char* text) noexcept {
        if (!text) text = "";
        const int n = ::MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
        if (n <= 0) return;
        std::wstring w(static_cast<std::size_t>(n), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, text, -1, w.data(), n);
        ::MessageBoxW(nullptr, w.c_str(), L"Application Error", MB_OK | MB_ICONERROR);
    }

    // Per-monitor-v2 DPI awareness, with a fallback for older Windows / SDKs.
    // Resolved dynamically so binaries still start on systems whose user32
    // does not export SetProcessDpiAwarenessContext.
#  if !defined(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)
#    define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 \
        (reinterpret_cast<void*>(static_cast<intptr_t>(-4)))
#  endif
    inline void EnableDpiAwareness() noexcept {
        using SetDpiAwarenessContextFn = BOOL(WINAPI*)(void*);
        const HMODULE user32 = ::GetModuleHandleW(L"user32.dll");
        if (user32 != nullptr) {
            const auto fn = reinterpret_cast<SetDpiAwarenessContextFn>(
                ::GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
            if (fn != nullptr &&
                fn(static_cast<void*>(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)))
                return;
        }
        ::SetProcessDPIAware();
    }
#else
    inline void ShowFatalErrorDialog(const char* /*text*/) noexcept {}
#endif

    template <class App>
    int RunAppImpl(int argc, char** argv, bool showErrorDialog) {
        try {
            App app;
            return app.Run(argc, argv);
        } catch (const std::exception& e) {
            const char* what = e.what() ? e.what() : "(no message)";
            ZEKIT_LOGE("app", "uncaught std::exception: %s", what);
            if (showErrorDialog) {
                const std::string text = std::string("Uncaught exception:\n") + what;
                ShowFatalErrorDialog(text.c_str());
            }
            return 1;
        } catch (...) {
            ZEKIT_LOGE("app", "uncaught unknown exception");
            if (showErrorDialog)
                ShowFatalErrorDialog("Uncaught unknown exception");
            return 1;
        }
    }

#if defined(_WIN32)
    // Decodes the Unicode command line into UTF-8 argv (LocalFree frees the
    // wide array) and hands it to the user's App.
    template <class App>
    int GuiEntry() {
        EnableDpiAwareness();

        int argc = 0;
        LPWSTR* wargv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
        std::vector<std::string> storage;
        std::vector<char*> argv;
        if (wargv != nullptr) {
            storage.reserve(argc > 0 ? static_cast<std::size_t>(argc) : 0);
            argv.reserve((argc > 0 ? static_cast<std::size_t>(argc) : 0) + 1);
            for (int i = 0; i < argc; ++i) {
                const wchar_t* w = wargv[i] ? wargv[i] : L"";
                const int bytes = ::WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
                std::string s;
                if (bytes > 1) {
                    s.resize(static_cast<std::size_t>(bytes));
                    ::WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), bytes, nullptr, nullptr);
                    if (!s.empty() && s.back() == '\0') s.pop_back();
                }
                storage.push_back(std::move(s));
            }
            ::LocalFree(wargv);
        }
        argv.reserve(argv.size() + storage.size() + 1);
        for (auto& s : storage) argv.push_back(s.data());
        argv.push_back(nullptr);

        return RunAppImpl<App>(argc, argv.data(), true);
    }
#endif

} // namespace Detail

// Constructs App, runs it, and catches every escaping exception.
template <class App>
int RunApp(int argc, char** argv) {
#if defined(_WIN32)
    constexpr bool showErrorDialog = true;
#else
    constexpr bool showErrorDialog = false;
#endif
    return Detail::RunAppImpl<App>(argc, argv, showErrorDialog);
}

} // namespace Kit

// ---------------------------------------------------------------------------
//  Entry macros.
//  On Windows the MSVC linker directives make the subsystem independent of
//  the build files (CMake's WIN32_EXECUTABLE property sets the same thing).
// ---------------------------------------------------------------------------
#if defined(_WIN32)
#  if defined(_MSC_VER)
#    define ZEKIT_DETAIL_SUBSYSTEM_GUI __pragma(comment(linker, "/SUBSYSTEM:WINDOWS"))
#    define ZEKIT_DETAIL_SUBSYSTEM_CUI __pragma(comment(linker, "/SUBSYSTEM:CONSOLE"))
#  else
#    define ZEKIT_DETAIL_SUBSYSTEM_GUI
#    define ZEKIT_DETAIL_SUBSYSTEM_CUI
#  endif

// GUI program entry: wWinMain + WINDOWS subsystem.
#  define ZEKIT_GUI_APP(AppType)                                      \
    ZEKIT_DETAIL_SUBSYSTEM_GUI                                        \
    int WINAPI wWinMain(::HINSTANCE, ::HINSTANCE, ::PWSTR, int) {     \
        return ::Kit::Detail::GuiEntry<AppType>();                    \
    }

// Console program entry: main + CONSOLE subsystem.
#  define ZEKIT_CONSOLE_APP(AppType)                                  \
    ZEKIT_DETAIL_SUBSYSTEM_CUI                                        \
    int main(int argc, char** argv) {                                 \
        return ::Kit::Detail::RunAppImpl<AppType>(argc, argv, false); \
    }
#else
#  define ZEKIT_GUI_APP(AppType)                                      \
    int main(int argc, char** argv) {                                 \
        return ::Kit::RunApp<AppType>(argc, argv);                    \
    }
#  define ZEKIT_CONSOLE_APP(AppType)                                  \
    int main(int argc, char** argv) {                                 \
        return ::Kit::RunApp<AppType>(argc, argv);                    \
    }
#endif
