// pch.h: This is a precompiled header file.
// The files listed below are compiled only once, improving build performance for future builds.
// This also affects IntelliSense performance, including code completion and many code browsing features.
// However, if any of the files listed here are updated between builds, they will all be recompiled.
// Do not add files that are frequently updated here, as this will negate the performance benefit.

#ifndef PCH_H
#define PCH_H

// ---- Platform availability gate (MUST be first) ----
// Every .cpp includes this header, so the gate here makes any .cpp #error immediately on HarmonyOS / Apple.
// See include/ZePlatformGate.h.
#include "include/ZePlatformGate.h"

// Add headers to precompile here
#include "framework.h"

// Link requirements live in pch.h so every .obj carries the /DEFAULTLIB: directives;
// in pch.cpp they would be dead letters.
// Third-party libs are merged into Zekit.lib by the build script, so consumers link only Zekit.lib.
// Do not use absolute paths in #pragma comment(lib, ...) here;

#if defined(_MSC_VER)
// Windows SDK libraries: file name only is enough, the SDK library directory is always on the linker search path
#pragma comment(lib, "advapi32.lib")   // Registry: RegGetValueW (reads system dark mode)
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "d3d12.lib")   // D3D12 device / command queue / fence
#pragma comment(lib, "dxgi.lib")    // DXGI factory / swap chain (CreateDXGIFactory2 is in dxgi)
#pragma comment(lib, "d3dcompiler.lib") // Runtime HLSL compilation (D3DCompile)
#pragma comment(lib, "ole32.lib")   // OleInitialize / CoCreateInstance / drag and drop (OLE)
#pragma comment(lib, "shell32.lib") // DragAcceptFiles / DragQueryFileW / SHCreateItemFromParsingName
#pragma comment(lib, "uuid.lib")    // CLSID_FileOpenDialog / CLSID_FileSaveDialog / IID_IDropTarget
#pragma comment(lib, "winhttp.lib") // Kit::Net HTTP client (WinHTTP)
#endif // _MSC_VER

#endif //PCH_H
