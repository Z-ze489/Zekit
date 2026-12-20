#pragma once
// Render context availability macros and shared enums.
// This header is installed verbatim and must stay self-contained: no platform
// or third-party headers may be included here.
//
// ZEKIT_RENDER_GL / ZEKIT_RENDER_VULKAN / ZEKIT_RENDER_D3D12 are defined by
// CMake on the zekit target as PUBLIC compile definitions. The fallbacks
// below keep installed headers usable when a consumer compiles without the
// CMake target definitions (for example a plain -I include check).

#ifndef ZEKIT_RENDER_GL
#  if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__))
#    define ZEKIT_RENDER_GL 1
#  else
#    define ZEKIT_RENDER_GL 0
#  endif
#endif

#ifndef ZEKIT_RENDER_VULKAN
#  if defined(_WIN32) || defined(__ANDROID__) || defined(__OHOS__) || \
      (defined(__linux__) && !defined(__OHOS__))
#    define ZEKIT_RENDER_VULKAN 1
#  else
#    define ZEKIT_RENDER_VULKAN 0
#  endif
#endif

#ifndef ZEKIT_RENDER_D3D12
#  if defined(_WIN32)
#    define ZEKIT_RENDER_D3D12 1
#  else
#    define ZEKIT_RENDER_D3D12 0
#  endif
#endif

namespace Kit {

// Public render-backend selector. Auto and FollowWindow both mean "use the
// window's current backend" when a Kit::Window is supplied.
enum class RenderApi {
    Auto,
    FollowWindow,
    OpenGL,
    Vulkan,
    D3D12,
};

// Result of the last context operation. Unsupported is returned on platforms
// where the requested API is not compiled in.
enum class Status {
    Ok,
    Unsupported,
    AlreadyInUse,
    Failed,
};

// Compile-time capability query for the selected backend.
constexpr bool IsRenderApiSupported(RenderApi api) {
    switch (api) {
    case RenderApi::Auto:
    case RenderApi::FollowWindow:
        return true;
    case RenderApi::OpenGL:
        return ZEKIT_RENDER_GL != 0;
    case RenderApi::Vulkan:
        return ZEKIT_RENDER_VULKAN != 0;
    case RenderApi::D3D12:
        return ZEKIT_RENDER_D3D12 != 0;
    }
    return false;
}

// Readable API name for logs and diagnostics.
constexpr const char* RenderApiName(RenderApi api) {
    switch (api) {
    case RenderApi::Auto:        return "Auto";
    case RenderApi::FollowWindow:return "FollowWindow";
    case RenderApi::OpenGL:      return "OpenGL";
    case RenderApi::Vulkan:      return "Vulkan";
    case RenderApi::D3D12:       return "D3D12";
    }
    return "Unknown";
}

// Readable status name for logs and diagnostics.
constexpr const char* StatusName(Status status) {
    switch (status) {
    case Status::Ok:           return "Ok";
    case Status::Unsupported: return "Unsupported";
    case Status::AlreadyInUse: return "AlreadyInUse";
    case Status::Failed:       return "Failed";
    }
    return "Unknown";
}

} // namespace Kit
