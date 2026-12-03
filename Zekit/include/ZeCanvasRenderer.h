/// @file ZeCanvasRenderer.h
/// @brief Kit::ICanvasRenderer -- external renderer interface for the canvas;
/// Kit lays out and collects the display list, you submit triangles to the GPU.
/// All methods are called on the UI thread;

#pragma once

#include "color4f.h"

#include <cstddef>
#include <cstdint>

namespace Kit {

    // Vertices / batches / frames

    /// @brief One UI vertex (position + color + UV + rounded-rect SDF)
    /// Layout matches Kit::UIVertex (13 tightly packed floats) for zero-copy handover;
    /// do not change field order or CanvasFrame misaligns.
    struct CanvasVertex {
        float x = 0.f, y = 0.f;      /// < position (top-left origin, pixels)
        float r = 0.f, g = 0.f, b = 0.f, a = 1.f;   /// < color (NOT premultiplied)
        float u = 0.f, v = 0.f;      /// < texture coordinates (meaningless for solid-color batches)
        float cx = 0.f, cy = 0.f;    /// < rounded-rect center (SDF)
        float hw = 0.f, hh = 0.f;    /// < half width / half height (SDF; both 0 = no SDF)
        float rad = 0.f;             /// < corner radius (0 = right angle)
    };

    /// @brief A batch of triangles sharing one texture (the range of one draw)
    struct CanvasBatch {
        std::uint32_t texture = 0;      /// < 0 = solid color (no sampling); otherwise a texture handle
        std::uint32_t indexOffset = 0;  /// < offset relative to `CanvasFrame::indices`
        std::uint32_t indexCount = 0;   /// < index count (triangle list)
        bool          isColor = false;  /// < true = color texture; false = coverage (take .r)
    };

    /// @brief Complete draw data for one frame (borrowed, valid only during the `DrawFrame` call)
    /// Do not store the pointers; the same buffers are reused next frame.
    /// Empty frames (`indexCount == 0`) are also handed in: then just clear + Present.
    struct CanvasFrame {
        const CanvasVertex* vertices = nullptr;   /// < vertex array
        std::size_t         vertexCount = 0;      /// < vertex count
        const std::uint32_t* indices = nullptr;   /// < index array (triangle list)
        std::size_t         indexCount = 0;       /// < index count
        const CanvasBatch*  batches = nullptr;    /// < batch table (draw in order)
        std::size_t         batchCount = 0;       /// < batch count
        int                 width = 0;            /// < client area width in pixels (= your viewport)
        int                 height = 0;           /// < client area height in pixels
        Color4f             clear{ 0.f, 0.f, 0.f, 1.f };   /// < clear color (theme background, already premultiplied)
    };

    // Renderer interface

    /// @brief External renderer for the canvas (you implement it, the library calls you)
    /// Call order: Attach, CreateGray/CreateRGBA, Resize, DrawFrame, DestroyTexture, Detach; violating it crashes.
    /// After Detach an Attach may come again, so the implementation must support repeated cycles.
    class ICanvasRenderer {
    public:
        virtual ~ICanvasRenderer() = default;

        ICanvasRenderer() = default;
        ICanvasRenderer(const ICanvasRenderer&) = delete;
        ICanvasRenderer& operator=(const ICanvasRenderer&) = delete;

        // Lifecycle

        /// @brief Window ready: create context / swap chain / pipeline here
        /// @param nativeHandle native window handle (Windows = `HWND`, X11 = `Window`)
        /// @param width,height client area size in pixels (your initial viewport)
        /// @return false = cannot create; next frame retries, so make it idempotent / self-healing.
        virtual bool Attach(void* nativeHandle, int width, int height) = 0;

        /// @brief Window is going away: release context / swap chain / pipeline (must be idempotent)
        /// Textures need not be released individually here, but you must destroy the ones the library created before switching backends (`DestroyTexture`).
        virtual void Detach() = 0;

        /// @brief Client area size changed
        /// @return false = recreation failed (skip this frame, retry next frame)
        /// Dragging the window fires this many times in a row; do not do heavy work here.
        virtual bool Resize(int width, int height) = 0;

        // Textures: glyph/image resource lifetime is managed by the library; here only create/release.

        /// @brief Upload a single-channel 8-bit texture (glyph coverage bitmap)
        /// @param w,h pixel size (> 0); pixels valid range = pitch * h bytes; pitch may exceed w (FreeType row padding)
        /// @return texture handle (> 0); 0 on failure
        /// Sample with linear filtering + ClampToEdge; use as coverage in the shader: color.a * tex.r.
        virtual std::uint32_t CreateGray(int w, int h, const std::uint8_t* pixels, int pitch) = 0;

        /// @brief Upload an RGBA8 texture (image resources / color emoji glyphs)
        /// @param bgra true = source byte order is BGRA (FreeType color bitmaps are), the implementation swaps it
        /// @return texture handle (> 0); 0 on failure
        virtual std::uint32_t CreateRGBA(int w, int h, const std::uint8_t* pixels,
                                         int pitch, bool bgra) = 0;

        /// @brief Releases a texture handle (invalid handles should be safely ignored)
        virtual void DestroyTexture(std::uint32_t tex) = 0;

        // One frame

        /// @brief Draw one frame: clear, draw, then Present.
        /// @param frame Display list for this frame; borrowed and invalid immediately after return.
        /// Always clear and Present even if nothing was drawn, or the window shows the previous frame's leftovers.
        virtual void DrawFrame(const CanvasFrame& frame) = 0;
    };

} // namespace Kit
