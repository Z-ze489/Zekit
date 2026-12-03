#pragma once
// Android platform adapter factory for the shared ZeMobileWindow layer.
// Must not include <android/*.h>; platform headers belong only in .cpp files.
// Included by ZeWindow.cpp.

#include "ZeMobileWindow.h"

namespace Plat {

 /// @brief Creates an Android mobile adapter
 /// @return Never returns nullptr; ownership goes to `MobileWindow` (which will delete it)
 /// @note Call `SetAndroidHost()` first;
 /// without it `QuerySurface()` keeps returning false until the system delivers the window.
	IMobileBackend* CreateAndroidMobileBackend();

 /// @brief Hands the `android_app*` to the Android adapter (process-level)
 /// @param androidApp The pointer received by `android_main()`
 /// @note Forwarded by `Plat::AttachPlatformHost()`; the host does not need to call it directly.
	void SetAndroidHost(void* androidApp);

 /// @brief Android system dark preference (reads `AConfiguration_getUiModeNight`)
 /// @note Plays the same role as reading the registry on Win32 and XSETTINGS on X11.
	bool SystemPrefersDark();

} // namespace Plat
