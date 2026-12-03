#pragma once
// Adapter factory declarations for the HarmonyOS platform; no platform types are exposed here.
// Included by ZeWindow.cpp, so it must not pull in <ace/xcomponent/native_interface_xcomponent.h> or <napi/native_api.h>.
// Under __OHOS__, ZEKIT_APP_ENTRY expands to ZekitHarmonyAppMain(), which the library calls on a separate thread once the surface is ready.

#include "ZeMobileWindow.h"

namespace Plat {

 /// @brief Creates a HarmonyOS mobile adapter
 /// @return Never returns nullptr; ownership goes to `MobileWindow` (which deletes it)
 /// @note Call `SetHarmonyHost()` first;
 /// without it `QuerySurface()` keeps returning false until the XComponent surface arrives.
	IMobileBackend* CreateHarmonyMobileBackend();

 /// @brief Hands the HarmonyOS-side session handle to the adapter
 /// @param host Created and owned by the NAPI bootstrap code in `ZeWindowHarmony.cpp`; opaque to upper layers.
 /// Called by the library's own NAPI bootstrap code; one application process has only one XComponent host.
	void SetHarmonyHost(void* host);

 /// @brief Current session handle (for the library's internal NAPI bootstrap code; not visible to the application)
	void* HarmonyHostHandle();

 /// @brief HarmonyOS system dark/light preference (reads the ColorMode pushed up from ArkTS)
 /// @note Plays the same role as Plat::SystemPrefersDark in ZePlatformWindow.h.
	bool SystemPrefersDark();

 /// @brief Physical pixel size of the current XComponent surface (the render layer's unit)
 /// @param widthPx,heightPx Output: physical pixels (what the swap chain / viewport needs)
 /// @return false = no usable surface at this moment (OnSurfaceCreated has not arrived yet, or OnSurfaceDestroyed has already happened)
 /// @note Density comes from ArkTS, so this must be called on the Plat layer, not the render layer.
	bool HarmonySurfaceSize(int& widthPx, int& heightPx);

} // namespace Plat
