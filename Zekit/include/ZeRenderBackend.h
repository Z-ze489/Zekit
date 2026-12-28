/// @file ZeRenderBackend.h
/// @brief Render backend selection (public part of the `Rhi` namespace)
/// Defines `Rhi::Api`, the parameter of `Kit::Window::UseRenderer()`;
/// unsupported values are absent from the enum per platform, so they fail to compile.

#pragma once

namespace Rhi {

    // Selectable renderer APIs (limited per platform at compile time)

    /// @brief Render backend API
    /// Members are defined by conditional compilation;
    /// values absent on this platform do not exist in the enum, so writing them is a compile error.
    enum class Api {
#if defined(_WIN32)
        OpenGL,     /// < WGL 4.6 Core. Present on all Windows machines, usable as a fallback.
        Vulkan,     /// < Requires driver support for vulkan-1.dll; on initialization failure falls back to OpenGL automatically.
        D3D12,      /// < Default backend. Requires Windows 10 1903+ and d3d12.dll; on failure falls back to OpenGL automatically.
#elif defined(__APPLE__)
        // Apple platforms: placeholder only;
        // the __APPLE__ block #errors in ZePlatformGate.h, so compilation never reaches here.
        // The Metal render layer is fully implemented but never compiled or verified on device;
        // the window layer is a skeleton.
        Metal,      /// < Apple native graphics API. First choice on macOS / iOS (the only path with a future).
        OpenGL,     /// < Compatibility layer (stops at 4.1 on macOS, and already marked deprecated by Apple).
#elif defined(__ANDROID__)
        OpenGL,     /// < GLES (actually EGL + GLES 3.x).
        Vulkan,     /// < Supported on some devices with Android 7.0+.
#elif defined(__OHOS__)
        // WARNING: This check must come before `__linux__`: OHOS's clang defines both `__linux__` and `__OHOS__`,
        // so `#elif defined(__linux__)` would make the HarmonyOS branch unreachable. Value order matches Android/Linux;
        // "default to Vulkan" is expressed by `DefaultApi()`, not by enum order.
        OpenGL,     /// < Fallback: EGL + GLES 3 (`libEGL.so` / `libGLESv3.so` are both in the NDK sysroot).
        Vulkan,     /// < **Default backend**. `VK_OHOS_surface` is provided uniformly by the system loader,
                    /// < making it the most stable render path on HarmonyOS.
#elif defined(__linux__)
        OpenGL,     ///< GLX / EGL。
        Vulkan,     /// < Requires driver support.
#else
        OpenGL,     /// < Unknown platform: keep only one as a minimum so the library compiles.
#endif
        // `External` is last and outside every `#if` so all platforms have it and existing numeric values stay unchanged.
        // It is not handled by `Rhi::CreateBackend` (returns nullptr); use `Window::UseExternalRenderer` instead.
        External,   /// < External renderer (adapted by the developer; `UseRenderer` does not accept it)

        // Software is outside any #if branch: it needs no graphics API, so every platform has it.
        // Unlike External, it enters the factory (Rhi::CreateSoftwareBackend) and UseRenderer(Api::Software) is legal.
        // It is the end of the Kit fallback chain (last path when all GPU backends fail); see ensureBackend in Zekit.cpp.
        Software,   /// < Software rasterization (CPU drawing, needs no graphics driver; slowest but always present)
    };

    /// @brief Whether this platform supports a given renderer API
    /// @param api the API to query
    /// @return always true within the current platform's value range (enum members are already trimmed per platform)
    [[maybe_unused]] constexpr bool IsApiSupported(Api api) {
        switch (api) {
        case Api::External: return true;   // Platform-independent: whether it works depends on whether you implement it correctly
        // Platform-independent, and **always true**: its only precondition is "the window can receive a
        // block of pixels", and every platform in the table above has a presentation path (platforms
        // without an implementation fail honestly in Init, see the third branch of ZeSoftSurface.cpp).
        case Api::Software: return true;
#if defined(_WIN32)
        case Api::OpenGL:
        case Api::Vulkan:
        case Api::D3D12:  return true;
#elif defined(__APPLE__)
        case Api::Metal:
        case Api::OpenGL: return true;
#elif defined(__ANDROID__) || defined(__linux__) || defined(__OHOS__)
        case Api::OpenGL:
        case Api::Vulkan: return true;
#else
        case Api::OpenGL: return true;
#endif
        }
        return false;
    }

    /// @brief Readable name of the API (for logs / error messages)
    /// @param api the API to query
    /// @return static string literal, no lifetime management needed; unknown values return "Unknown"
    inline const char* ApiName(Api api) {
        switch (api) {
        case Api::External: return "External";
        case Api::Software: return "Software";
        case Api::OpenGL: return "OpenGL";
#if defined(_WIN32) || defined(__linux__) || defined(__ANDROID__) || defined(__OHOS__)
        case Api::Vulkan: return "Vulkan";
#endif
#if defined(_WIN32)
        case Api::D3D12:  return "D3D12";
#endif
#if defined(__APPLE__)
        case Api::Metal:  return "Metal";
#endif
        }
        return "Unknown";
    }

    /// @brief Recommended default render backend for this platform (compile-time constant)
    /// @return the most suitable `Api` value on the current platform, guaranteed to be a member that really exists in this platform's enum
    /// Never returns `Api::Software`; to force software rendering, call `UseRenderer(Api::Software)` explicitly.
    constexpr Api DefaultApi() {
#if defined(_WIN32)
        return Api::D3D12;    /// < Windows: first choice. Requires Win10 1903+, falls back to OpenGL automatically on initialization failure
#elif defined(__APPLE__)
        // Apple defaults to Metal; __APPLE__ is currently blocked at compile time (see ZePlatformGate.h).
        // The Metal render layer is a complete implementation (not compile-verified); this value takes effect once unblocked.
        return Api::Metal;    /// < macOS / iOS: Apple native graphics API
#else
        return Api::Vulkan;   /// < Linux / Android / HarmonyOS: prefer Vulkan when the driver supports it
#endif
    }

    // Render device (GPU) selection

    /// @brief Which GPU to render with
    /// Only meaningful on multi-GPU machines; on single-GPU machines all values give the same result.
    /// Discrete/integrated is determined from each API's reported device type, not from device names.
    enum class Gpu {
        /// @brief Default: discrete GPU preferred, falls back to integrated only without one
        /// Priority: discrete -> integrated -> other (virtual / CPU software rendering).
        /// On dual-GPU laptops this always uses the discrete GPU; integrated-only laptops also work.
        Auto,

        /// @brief Discrete GPU only; initialization fails if unavailable, no silent fallback to integrated.
        /// On failure Kit's fallback chain still tries OpenGL, so in strict mode also point UseRenderer at the desired API.
        Discrete,

        /// @brief Prefer the integrated GPU (power saving)
        /// Priority: integrated -> discrete -> other. Suitable for background windows and low-load utility programs.
        Integrated,
    };

    /// @brief Default GPU policy for this platform
    /// @return always `Gpu::Auto` (discrete GPU preferred)
    /// @note To save power, call `UseGpu(Gpu::Integrated)` explicitly.
    constexpr Gpu DefaultGpu() { return Gpu::Auto; }

    /// @brief Readable name of the GPU policy (for logs / error messages)
    /// @param gpu the policy to query
    /// @return static string literal, no lifetime management needed
    inline const char* GpuName(Gpu gpu) {
        switch (gpu) {
        case Gpu::Auto:       return "Auto";
        case Gpu::Discrete:   return "Discrete";
        case Gpu::Integrated: return "Integrated";
        }
        return "Unknown";
    }

    /// @brief Render device the backend actually landed on; meaningful only after successful initialization.
    /// @note Strings use fixed-length char arrays, not std::string: no heap allocation and no ABI issues across the library boundary.
    struct DeviceInfo {
        char   name[160] = {};   /// < Device name, e.g. "NVIDIA GeForce RTX 4060 Laptop GPU"
        char   driver[96] = {};  /// < Driver name + version, e.g. "NVIDIA 595.91.07" / "Intel open-source Mesa driver 25.2.8"
        char   api[24] = {};     /// < Name of the API actually running ("Vulkan" / "OpenGL")
        bool   isDiscrete = false;  /// < Whether it is judged to be a discrete GPU
        bool   valid = false;       /// < false = backend not ready / query unsupported, remaining fields meaningless
    };

} // namespace Rhi
