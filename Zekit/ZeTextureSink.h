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

        /// @brief Releases a handle; invalid handles are safely ignored.
        virtual void Destroy(uint32_t tex) = 0;

    protected:
        ITextureSink() = default;
    };

} // namespace Kit
