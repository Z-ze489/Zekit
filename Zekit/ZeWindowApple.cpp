
#include "pch.h"

#if defined(__APPLE__)

#include "ZeWindowApple.h"
#include "ZePlatformWindow.h"
#include "ZeMobileWindow.h"

#include <CoreFoundation/CoreFoundation.h>

#include <cstdio>
#include <cstring>

namespace Plat {

	namespace {

		[[maybe_unused]] void* g_appleSession = nullptr;

		CFPropertyListRef CopyGlobalPref(CFStringRef key) {
			return CFPreferencesCopyValue(key, kCFPreferencesAnyApplication,
				kCFPreferencesCurrentUser, kCFPreferencesAnyHost);
		}

		bool AppleInterfaceDark() {
			bool dark = false;
			if (CFPropertyListRef v = CopyGlobalPref(CFSTR("AppleInterfaceStyle"))) {
				if (CFGetTypeID(v) == CFStringGetTypeID()) {
					char buf[64] = {};
					if (CFStringGetCString(static_cast<CFStringRef>(v), buf, sizeof buf,
						kCFStringEncodingUTF8))
						dark = std::strcmp(buf, "Dark") == 0;
				}
				CFRelease(v);
			}
			return dark;
		}

		uint32_t AppleAccentRgb(bool dark) {
			// AppleAccentColor: -1/absent = multicolor (blue); 0 red, 1 orange,
			// 2 yellow, 3 green, 4 blue, 5 purple, 6 pink, 7 graphite.
			long idx = -1;
			if (CFPropertyListRef v = CopyGlobalPref(CFSTR("AppleAccentColor"))) {
				if (CFGetTypeID(v) == CFNumberGetTypeID())
					CFNumberGetValue(static_cast<CFNumberRef>(v), kCFNumberLongType, &idx);
				CFRelease(v);
			}
			switch (idx) {
			case 0:  return dark ? 0xFF453Au : 0xFF3B30u;   // red
			case 1:  return dark ? 0xFF9F0Au : 0xFF9500u;   // orange
			case 2:  return dark ? 0xFFD60Au : 0xFFCC00u;   // yellow
			case 3:  return dark ? 0x30D158u : 0x34C759u;   // green
			case 5:  return dark ? 0xBF5AF2u : 0xAF52DEu;   // purple
			case 6:  return dark ? 0xFF375Fu : 0xFF2D55u;   // pink
			case 7:  return dark ? 0x98989Du : 0x8E8E93u;   // graphite
			default: return dark ? 0x0A84FFu : 0x007AFFu;   // blue
			}
		}

	}

	bool SystemPrefersDark() {
		return AppleInterfaceDark();
	}

	bool ReadSystemTheme(SystemThemeInfo& out) {
		SystemThemeInfo info;
		info.dark = AppleInterfaceDark();
		info.source = "apple";
		info.valid = true;

		info.hasPalette = true;
		if (info.dark) {
			info.backgroundRgb = 0x1E1E1E;
			info.surfaceRgb    = 0x2C2C2E;
			info.borderRgb     = 0x3D3D40;
			info.textRgb       = 0xF5F5F7;
			info.mutedRgb      = 0xA1A1A6;
			info.disabledRgb   = 0x6E6E73;
			info.dangerRgb     = 0xFF453A;
			info.successRgb    = 0x30D158;
			info.warningRgb    = 0xFF9F0A;
		} else {
			info.backgroundRgb = 0xECECEC;
			info.surfaceRgb    = 0xFFFFFF;
			info.borderRgb     = 0xD1D1D1;
			info.textRgb       = 0x1D1D1F;
			info.mutedRgb      = 0x6E6E73;
			info.disabledRgb   = 0x999999;
			info.dangerRgb     = 0xFF3B30;
			info.successRgb    = 0x34C759;
			info.warningRgb    = 0xFF9500;
		}
		info.hasSemantic = true;
		info.hasAccent = true;
		info.accentRgb = AppleAccentRgb(info.dark);

		out = info;
		return true;
	}

	bool ReadSystemFont(SystemFontInfo& out) {
		static const struct { const char* path; const char* family; } kCandidates[] = {
			{ "/System/Library/Fonts/PingFang.ttc",        "PingFang SC" },
			{ "/System/Library/Fonts/SFNS.ttf",            "SF Pro" },
			{ "/System/Library/Fonts/Helvetica.ttc",       "Helvetica" },
		};
		for (const auto& c : kCandidates) {
			std::FILE* f = std::fopen(c.path, "rb");
			if (!f) continue;
			std::fclose(f);
			SystemFontInfo info;
			info.valid = true;
			info.family = c.family;
			info.file = c.path;
			info.source = "apple";
			out = info;
			return true;
		}
		return false;
	}

	IMobileBackend* CreateAppleMobileBackend() {
		return nullptr;
	}

	void SetAppleHost(void* host) {
		g_appleSession = host;
	}

	void* AppleHostHandle() { return g_appleSession; }

	IWindow* CreateAppleDesktopWindow() {
		return nullptr;
	}

	bool AppleSurfaceSize(int& widthPx, int& heightPx) {
		widthPx = heightPx = 0;
		return false;
	}

}

#endif
