#pragma once
// Apple (macOS / iOS) platform adapter factory declarations; no platform types or platform headers here.
// Compiling for __APPLE__ currently fails: ZePlatformGate.h emits #error, so this is not usable yet.
// iOS uses the mobile shared layer; macOS uses an independent IWindow.

#include "ZeMobileWindow.h"

namespace Plat {

 // iOS (mobile) adapter, isomorphic to Android / Harmony.

 /// @brief Creates an Apple mobile (iOS) mobile adapter
 /// @return Never returns nullptr; ownership goes to `MobileWindow` (which deletes it)
 /// @note Call `SetAppleHost()` first;
 /// without it `QuerySurface()` keeps returning false. Not implemented yet (skeleton, gated at compile time).
	IMobileBackend* CreateAppleMobileBackend();

 /// @brief Hands the Apple mobile host handle to the adapter
 /// @param host Opaque `UIWindow*` (converted with `__bridge void*`);
 /// the adapter extracts the `CAMetalLayer` internally.
 /// @note Process-level: an iOS application process usually has only one key window.
	void SetAppleHost(void* host);

 /// @brief Current session handle (for library-internal bootstrap code; not visible to the application)
	void* AppleHostHandle();

 // macOS (desktop) -- same side as Win32 / X11

 /// @brief Creates a macOS desktop window (NSWindow + NSView + CAMetalLayer)
 /// @return Never returns nullptr
 /// @warning Not implemented yet: skeleton only. See `ZeWindowApple.cpp`.
	IWindow* CreateAppleDesktopWindow();

 // 3. Shared: system dark/light preference

 /// @brief Apple's system dark/light preference (reads `NSApp.effectiveAppearance` / iOS's `UITraitCollection.userInterfaceStyle`)
 /// @note On macOS, `SetDarkTitleBar` should also adapt semantically to this appearance.
	bool SystemPrefersDark();

 // Physical pixel size of the current surface.

 /// @brief Physical pixel size of the current drawable (CAMetalLayer / NSView)
 /// @param widthPx,heightPx Output: physical pixels (what Metal's drawableSize wants)
 /// @return false = no usable surface at this moment
 /// drawableSize = bounds.size x contentsScale, where contentsScale = NSScreen.backingScaleFactor.
	bool AppleSurfaceSize(int& widthPx, int& heightPx);

} // namespace Plat
