#pragma once
// Platform availability gate: the only place in the library that decides which platforms may be used.
// HarmonyOS / Apple are hard-blocked with a compile-time #error;
// unblock by defining ZEKIT_ENABLE_HARMONY_PLATFORM or ZEKIT_ENABLE_APPLE_PLATFORM.
// Must not include any platform header or use platform types, since it is included by many .cpp / .h files.

// Platform block switches, all off by default: HarmonyOS / Apple hit #error as soon as they are compiled.
// To open them later, swap the `/*` and `*/` on the two lines below (or turn them on with a build-time -D);
// no other file needs to change.

// Apple platform gate: blocks Apple builds unless ZEKIT_ENABLE_APPLE_PLATFORM is defined.
#if defined(__APPLE__) && !defined(ZEKIT_ENABLE_APPLE_PLATFORM)
// WARNING: the #error message must be on a single line; MSVC rejects `\` continuation in #error (C2001).
#  error "Zekit 暂不支持苹果平台（macOS / iOS）：Metal 渲染层已写成完整实现（ZeMetalContext / ZeMetalUIRenderer / ZeRenderBackendApple.mm / ZeUIShader.metal），但从未编译过、零实机验证，且窗口层（ZeWindowApple.cpp）仍是骨架，故编译期拒绝。解封：在 ZePlatformGate.h 打开 ZEKIT_ENABLE_APPLE_PLATFORM。"
#endif

// HarmonyOS platform gate.
// The condition must use `__OHOS__`, not `__linux__`: OHOS clang defines both, so `__linux__` would also match Linux desktop.
#if defined(__OHOS__) && !defined(ZEKIT_ENABLE_HARMONY_PLATFORM)
// WARNING: same as Apple: single-line message, do not use a continuation character.
#  error "Zekit 暂不支持鸿蒙平台（HarmonyOS）：实现已完整（曾在手机模拟器跑通渲染/触摸/软键盘），但 PC(2in1) 鼠标输入未解决、模拟器不稳定，故编译期拒绝。解封：在 ZePlatformGate.h 打开 ZEKIT_ENABLE_HARMONY_PLATFORM。"
#endif

// ---------------------------------------------------------------------
// 4. Self-check of supported platforms
// ---------------------------------------------------------------------
// Exposes the supported-platform set as a compile-time constant so upper layers can query it instead of hardcoding #if guesses.
namespace ZekitPlatform {

 /// @brief Whether the current compile target platform belongs to the "delivered, safe to use" group
 /// @return true on Windows / Linux (desktop) / Android;
 /// always false on HarmonyOS / Apple (those two do not compile at all, see the #error above)
	constexpr bool IsSupportedTarget() {
#if defined(_WIN32)
		return true;      /// < Windows: Win32 + D3D12 / Vulkan / OpenGL, primary platform
#elif defined(__ANDROID__)
		return true;      /// < Android: mobile shared layer + Vulkan / GLES, verified end to end on real devices
#elif defined(__linux__) && !defined(__OHOS__)
		return true;      /// < Linux desktop: X11 + Vulkan / OpenGL-EGL
#else
		return false;     /// < HarmonyOS / Apple / unknown platform: slot reserved, but not usable
#endif
	}

 /// @brief Readable name of the delivered platform (for logs / diagnostics)
	inline const char* SupportedTargetName() {
#if defined(_WIN32)
		return "Windows";
#elif defined(__ANDROID__)
		return "Android";
#elif defined(__linux__) && !defined(__OHOS__)
		return "Linux";
#else
		return "Unsupported";
#endif
	}

} // namespace ZekitPlatform

// Defines ZEKIT_UNVERIFIED_PLATFORM_NOTE(), a non-fatal compile-time reminder for HarmonyOS/Apple sources.
// Implementation files of those platforms reference it to flag the code as unverified.
#define ZEKIT_UNVERIFIED_PLATFORM_NOTE()                                  \
	static_assert(true,                                                    \
		"此平台的实现未经真机验证（见 Zekit/include/ZePlatformGate.h）")
