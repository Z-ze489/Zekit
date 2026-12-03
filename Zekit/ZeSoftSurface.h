#pragma once
/// @file ZeSoftSurface.h
/// @brief Software rasterization presentation surface: puts a block of CPU pixels into a native window.
/// Pixel format is fixed to memory order B,G,R,A with premultiplied alpha;
/// platform headers must stay out of this header.

#include <cstddef>
#include <cstdint>
#include <memory>

namespace Rhi {

    /// @brief A pixel target that a native window can consume
    /// Call order: Attach, then per-frame Present (may trigger an internal Resize), then Detach;
    /// Present/Resize/Detach must be idempotent.
    /// A failed Attach must clean up after itself.
    class ISoftSurface {
    public:
        virtual ~ISoftSurface() = default;

        ISoftSurface(const ISoftSurface&) = delete;
        ISoftSurface& operator=(const ISoftSurface&) = delete;

        /// @brief Binds a native window and prepares a width x height pixel target
        /// @param nativeHandle The return value of `Plat::IWindow::NativeHandle()` (on X11 it is restored to an XID via `Plat::X11WindowId`)
        virtual bool Attach(void* nativeHandle, int width, int height) = 0;

        /// @brief Sends one full frame of pixels to the window
        /// @param pixels First address (`B,G,R,A` premultiplied)
        /// @param pitch  Bytes per row (= 4 * width)
        /// @return false = this frame did not make it (degenerate size / platform resources gone)
        virtual bool Present(const std::uint8_t* pixels,
                             std::size_t pitch, int width, int height) = 0;

        /// @brief Rebuilds the pixel target (resize)
        virtual bool Resize(int width, int height) = 0;

        /// @brief Whether this target really carries an alpha channel the system can composite
        /// @return true = alpha written into the buffer is read by the compositor (X11 32-bit ARGB window);
        /// false = presentation is opaque (Win32 GDI / 24-bit window).
        /// @note Runtime fact, not a capability declaration;
        virtual bool HasAlphaChannel() const { return false; }

        /// @brief Releases platform resources (idempotent)
        virtual void Detach() = 0;

        /// @brief Short name of this implementation (for logs, e.g. "X11/XPutImage")
        virtual const char* Name() const { return "none"; }

    protected:
        ISoftSurface() = default;
    };

    /// @brief Creates a presentation surface for this platform
    /// @return The platform implementation; returns nullptr when this platform has no implementation
    /// (the caller treats it as "software backend unavailable")
    std::unique_ptr<ISoftSurface> CreateSoftSurface();

} // namespace Rhi
