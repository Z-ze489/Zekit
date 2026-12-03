#pragma once
// ZEKIT_APP_ENTRY(name) defines the platform entry function;
// write `return` inside its braces. On mobile it calls Kit::AttachPlatformHost() first.
// ZEKIT_APP_ENTRY is a windowed program (no console on Windows);
// ZEKIT_APP_ENTRY_CONSOLE keeps a console. Define ZEKIT_APP_CONSOLE to force console.

#include "Zekit.h"

#if defined(__ANDROID__)
#  include <android_native_app_glue.h>
#endif

namespace Kit {

 // AttachPlatformHost(void*) is declared in Zekit.h, which this header already includes.
 // No-op on desktop; on mobile it takes the system window handle and must be called before constructing Kit::Window.
 // HarmonyOS is the exception: the library attaches the host itself and calls the entry on a separate thread.

} // namespace Kit

// Link-time entry shape: the macros below emit MSVC linker directives selecting the subsystem and keeping `main` as entry point.
// `__pragma` is required because the directives appear inside macro expansions;
// emitted only for MSVC / clang-cl (`_MSC_VER`).
// Elsewhere `Kit::SetupEntryConsole()` provides the runtime fallback.
#if defined(_MSC_VER)
#  define ZEKIT_DETAIL_LINK_GUI_ENTRY                                  \
		__pragma(comment(linker, "/SUBSYSTEM:WINDOWS"))                \
		__pragma(comment(linker, "/ENTRY:mainCRTStartup"))
#  define ZEKIT_DETAIL_LINK_CUI_ENTRY                                  \
		__pragma(comment(linker, "/SUBSYSTEM:CONSOLE"))                \
		__pragma(comment(linker, "/ENTRY:mainCRTStartup"))
#else
#  define ZEKIT_DETAIL_LINK_GUI_ENTRY
#  define ZEKIT_DETAIL_LINK_CUI_ENTRY
#endif

// Runtime actions before the entry function body on Windows only; not called on non-Windows.
// Windowed shape: SetupEntryConsole() provides a console with ZEKIT_CONSOLE=1, otherwise hides the process-owned one.
// Console shape: ShowConsole() ensures output has a destination; no-op if one exists.
#if defined(_WIN32)
#  define ZEKIT_DETAIL_ENTRY_PRELUDE_GUI()  ::Kit::SetupEntryConsole()
#  define ZEKIT_DETAIL_ENTRY_PRELUDE_CUI()  ::Kit::ShowConsole()
#else
#  define ZEKIT_DETAIL_ENTRY_PRELUDE_GUI()
#  define ZEKIT_DETAIL_ENTRY_PRELUDE_CUI()
#endif

// Assembles link directives, entry shell and business function body into one entry;
// the business body is a separate function so it can return normally.
// Pre-actions go in the shell; the first line of the business body stays the line the user wrote.
#define ZEKIT_DETAIL_APP_ENTRY(name, linkDirectives, prelude)          \
	linkDirectives                                                     \
	static int name();                                                 \
	int main() { prelude; return name(); }                             \
	static int name()

// ZEKIT_APP_ENTRY: default windowed program entry point.
#if defined(__ANDROID__)
 /// @brief Defines the application entry (on Android expands to `android_main` + one internal int function)
 /// The business function is declared first and defined later, so it can `return` an int normally.
 /// Do not expand the business body directly into `android_main`, which is void.
#  define ZEKIT_APP_ENTRY(name)                                        \
	 static int name();                                                \
	 extern "C" void android_main(::android_app* zekitHostApp) {       \
	     ::Kit::AttachPlatformHost(zekitHostApp);                      \
	     (void)name();                                                 \
	 }                                                                 \
	 static int name()
 /// @brief There is no such thing as a "console program" on Android: same entry as @ref ZEKIT_APP_ENTRY
 /// Logs go to logcat (`__android_log_print`), not stdout, so the two macros expand to the same thing.
#  define ZEKIT_APP_ENTRY_CONSOLE(name)  ZEKIT_APP_ENTRY(name)
#elif defined(__OHOS__)
 /// @brief Defines the application entry (on HarmonyOS expands to `ZekitHarmonyAppMain` + one internal int function)
 /// The library calls it on a separate render thread after OnSurfaceCreated attaches the host;
 /// do not run the app loop on ArkUI's UI thread.
 /// Returning means the application has ended, and the library lets the ArkTS side finish the Ability.
#  define ZEKIT_APP_ENTRY(name)                                        \
	 static int name();                                                \
	 extern "C" int ZekitHarmonyAppMain() {                            \
	     return name();                                                \
	 }                                                                 \
	 static int name()
 /// @brief There is no such thing as a "console program" on HarmonyOS: same entry as @ref ZEKIT_APP_ENTRY
 /// @note Logs go to HiLog, not stdout; the two macros expand to the same thing.
#  define ZEKIT_APP_ENTRY_CONSOLE(name)  ZEKIT_APP_ENTRY(name)
#elif defined(_WIN32) && defined(ZEKIT_APP_CONSOLE)
 // Project-level switch: define ZEKIT_APP_CONSOLE to build a console program (e.g. Debug config only).
 // @brief Defines the application entry (console program when ZEKIT_APP_CONSOLE is in effect)
#  define ZEKIT_APP_ENTRY(name)                                        \
	 ZEKIT_DETAIL_APP_ENTRY(name, ZEKIT_DETAIL_LINK_CUI_ENTRY,         \
	                        ZEKIT_DETAIL_ENTRY_PRELUDE_CUI())
 /// @brief Defines the application entry as an explicit console program.
#  define ZEKIT_APP_ENTRY_CONSOLE(name)                                \
	 ZEKIT_DETAIL_APP_ENTRY(name, ZEKIT_DETAIL_LINK_CUI_ENTRY,         \
	                        ZEKIT_DETAIL_ENTRY_PRELUDE_CUI())
#elif defined(_WIN32)
 /// @brief Defines the application entry (on Windows expands to a windowed program by default: no console)
 /// @note For a console, use ZEKIT_APP_ENTRY_CONSOLE, define ZEKIT_APP_CONSOLE, or launch with ZEKIT_CONSOLE=1.
#  define ZEKIT_APP_ENTRY(name)                                        \
	 ZEKIT_DETAIL_APP_ENTRY(name, ZEKIT_DETAIL_LINK_GUI_ENTRY,         \
	                        ZEKIT_DETAIL_ENTRY_PRELUDE_GUI())
 /// @brief Defines the application entry (console program: stdout / stderr attached to the console).
 /// @note If the link directives do not take effect (MinGW etc.), a console is opened at runtime to make up for it.
 /// @note `ZEKIT_APP_CONSOLE` does not conflict with it: both want a console, so the result is the same.
#  define ZEKIT_APP_ENTRY_CONSOLE(name)                                \
	 ZEKIT_DETAIL_APP_ENTRY(name, ZEKIT_DETAIL_LINK_CUI_ENTRY,         \
	                        ZEKIT_DETAIL_ENTRY_PRELUDE_CUI())
#else
 /// @brief Defines the application entry (on Linux / macOS expands to `int main()`)
 /// @note Already console-shaped (terminal, .desktop or service with output to journald / a log file);
 /// there is no console to hide.
#  define ZEKIT_APP_ENTRY(name)  int main()
 /// @brief Defines the application entry (identical to @ref ZEKIT_APP_ENTRY on non-Windows)
 /// Kept so "I want a console" can be written in cross-platform code: on Windows it means something, elsewhere it is the default shape.
#  define ZEKIT_APP_ENTRY_CONSOLE(name)  int main()
#endif
