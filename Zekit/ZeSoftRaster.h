#pragma once
/// @file ZeSoftRaster.h
/// @brief CPU software rasterizer consuming Kit::FrameCollector; no graphics API, render-thread only, no locking.
/// Must match GPU backend shader semantics exactly (SDF params, 1px edge, premultiplied alpha, .r coverage, linear+clamp, ONE/ONE_MINUS_SRC_ALPHA).
/// No MSAA; full redraw each frame; Resize is immediate.

#include "ZeTextureSink.h"        // Kit::ITextureSink (glyph / image redirection)
#include "include/color4f.h"      // Kit::Color4f

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Kit { class FrameCollector; }

namespace Rhi {

    // CPU textures

    /// @brief In-memory texture: glyph coverage bitmap (gray) or image RGBA, distinguished by `gray`.
    /// Gray stores 1 byte per pixel; RGBA is straight alpha, premultiplied later at shading time.
    /// Sampling paths differ per form (`SampleGray` / `SampleBilinearRGBA`), matching the shader branches.
    struct SoftTexture {
        int    w = 0;
        int    h = 0;
        bool   gray = true;          /// < true = single-channel coverage; false = RGBA8 straight alpha
        std::vector<std::uint8_t> px;   /// < gray: w*h; RGBA: w*h*4 (tightly packed rows, no padding)
    };

    /// @brief CPU implementation of `Kit::ITextureSink`, the destination for glyph / image resources.
    /// Handles start at 1 (0 means no texture) and are never recycled; `Destroy` only removes the entry.
    /// Release all textures with this sink before switching backends, then unhook.
    class SoftTextureStore final : public Kit::ITextureSink {
    public:
        std::uint32_t CreateGray(int w, int h, const std::uint8_t* pixels, int pitch) override;
        std::uint32_t CreateRGBA(int w, int h, const std::uint8_t* pixels,
                                 int pitch, bool bgra) override;
        void Destroy(std::uint32_t tex) override;

        /// @brief Looks up a texture (returns nullptr if the handle is invalid / destroyed)
        const SoftTexture* Get(std::uint32_t tex) const;

        /// @brief Releases all textures; call before switching backends or destruction, all handles become invalid.
        void Clear();

        /// @brief Number of currently live textures (for diagnostics / leak checks)
        std::size_t Count() const { return m_tex.size(); }

        /// @brief Bytes currently occupied by textures (for diagnostics: the bulk of software backend memory is here)
        std::size_t Bytes() const;

    private:
        std::unordered_map<std::uint32_t, SoftTexture> m_tex;
        std::uint32_t m_next = 1;   /// < next handle (0 is the "no texture" sentinel, never allocated)
    };

    // Rasterizer

    /// @brief Paints one frame's display list into a CPU pixel buffer
    /// Call order: Resize, then Draw each frame; Pixels() stays valid until the next Resize or destruction.
    /// Pixel format is premultiplied BGRA, row stride 4*Width() with no padding; no clipping is done here.
    class SoftRasterizer {
    public:
        /// @brief Prepares a width x height pixel buffer
        /// @return true = size is valid (> 0) and the buffer is ready
        /// Calling repeatedly with the same size is idempotent (no reallocation), so it can be called unconditionally once per frame.
        bool Resize(int width, int height);

        /// @brief Paints one frame: clear -> rasterize batch by batch
        /// @param clearAlpha clear alpha (1 for normal windows; 0 for overlay hosts = transparent background);
        /// clear color is written premultiplied (rgb *= clearAlpha)
        /// @return false = degenerate size (<= 0), nothing was painted
        bool Draw(const Kit::FrameCollector& fc,
                  int width, int height,
                  float r, float g, float b, float clearAlpha,
                  const SoftTextureStore& textures);

        int Width() const { return m_w; }
        int Height() const { return m_h; }
        std::size_t Pitch() const { return static_cast<std::size_t>(m_w) * 4; }

        /// @brief Base address of the pixel buffer (`B,G,R,A` premultiplied; invalid after `Resize`)
        const std::uint8_t* Pixels() const { return m_px.data(); }

    private:
        /// @brief Shading mode of a triangle -- decides which sampling path each pixel takes
        enum class Mode {
            Solid,   /// < solid color (possibly with SDF)
            Gray,    /// < gray texture (glyph coverage)
            Color,   /// < color texture (emoji / image)
        };

        /// @brief This layer's own vertex copy -- fields correspond one-to-one with `Kit::UIVertex`
        /// Conversion to/from `Kit::UIVertex` happens only in this class's .cpp, in one place.
        struct Vertex {
            float x, y;            /// < position (client-area pixels, top-left origin)
            float r, g, b, a;      /// < color (not premultiplied)
            float u, v;            /// < texture coordinate (0~1)
            float cx, cy;          /// < rounded-rect center
            float hw, hh;          /// < rounded-rect half width / half height
            float rad;             /// < corner radius
        };

        /// @brief Rasterizes one triangle (vertices already converted to pixel coordinates)
        void RasterizeTriangle(const Vertex& a, const Vertex& b, const Vertex& c,
                               Mode mode, const SoftTexture* tex);

        /// @brief Paints one pixel (interpolated attributes -> coverage -> premultiply -> blend)
        /// @note Position is not a parameter: the interpolated vertex position always equals the pixel center under the orthographic 1:1 mapping.
        void ShadeAndBlend(int px, int py, float cr, float cg, float cb, float ca,
                           float u, float v,
                           float cx, float cy, float hw, float hh, float rad,
                           Mode mode, const SoftTexture* tex);

        int m_w = 0;
        int m_h = 0;
        std::vector<std::uint8_t> m_px;   /// < `B,G,R,A` premultiplied, tightly packed rows
    };

} // namespace Rhi
