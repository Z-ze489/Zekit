#pragma once
/// @file ZeTextureSink.h
/// @brief Backend hook for texture creation, keeping the font atlas and image cache from hardcoding GL.
/// @note Handle 0 always means invalid/no texture;
/// a handle belongs only to the sink that created it, so destroy all old textures before switching backends.

#include <cstdint>

namespace Kit {

    /// @brief Backend interface for texture creation/destruction
    /// Implementations must return a handle for given pixels and release handles on request.
    class ITextureSink {
    public:
        virtual ~ITextureSink() = default;

        ITextureSink(const ITextureSink&) = delete;
        ITextureSink& operator=(const ITextureSink&) = delete;

        /// @brief Uploads a single-channel 8-bit texture (glyph coverage bitmap)
        /// @param w,h Pixel dimensions (must be > 0); pitch is bytes per row and may exceed w due to FreeType row padding
        /// @return Texture handle (> 0); returns 0 on failure
        virtual uint32_t CreateGray(int w, int h, const uint8_t* pixels, int pitch) = 0;

        /// @brief Uploads an RGBA8 texture (image resource / color emoji glyph)
        /// @param w,h Pixel dimensions (must be > 0); @param bgra true = source is BGRA, implementation must convert to RGBA
        /// @return Texture handle (> 0); returns 0 on failure
        virtual uint32_t CreateRGBA(int w, int h, const uint8_t* pixels, int pitch, bool bgra) = 0;

        /// @brief Whether UpdateRGBA is implemented by this sink.
        virtual bool SupportsUpdateRGBA() const { return false; }

        /// @brief Updates a sub-rectangle of an existing RGBA8 texture in place.
        /// Optional: default returns false (backend cannot update), callers fall back to
        /// recreating their texture. Implemented by the GL sink; used by text atlases.
        /// @param bgra true = source pixels are BGRA, false = RGBA.
        /// @return true when the update was applied.
        virtual bool UpdateRGBA(uint32_t /*tex*/, int /*x*/, int /*y*/, int /*w*/, int /*h*/,
            const uint8_t* /*pixels*/, int /*pitch*/, bool /*bgra*/) {
            return false;
        }

        /// @brief Switches a texture to nearest-neighbor sampling when supported.
        /// Optional: returns false by default. Used by runtime text atlases that
        /// sample texel centers 1:1 to reduce software-rasterizer filtering cost.
        virtual bool SetNearestFilter(uint32_t /*tex*/) { return false; }

        /// @brief Releases a handle; invalid handles are safely ignored.
        virtual void Destroy(uint32_t tex) = 0;

    protected:
        ITextureSink() = default;
    };

} // namespace Kit
