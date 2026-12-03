#pragma once
/// @file ZeMetalUIRenderer.h
/// @brief Metal UI renderer for Zekit, counterpart of `Vk::VkUIRenderer`;
/// implements `Kit::ITextureSink` and paints in MetalContext's frame callback.
/// Lifetime: `Init(ctx)` must come after `ctx` is ready, `Shutdown()` before `ctx.cleanup()`;

#if defined(__APPLE__)

#import <Metal/Metal.h>

#include "ZeTextureSink.h"
#include "ZeMetalContext.h"

#include <cstdint>
#include <vector>

namespace Kit { class FrameCollector; }

namespace Mtl {

    class MetalUIRenderer : public Kit::ITextureSink {
    public:
        MetalUIRenderer() = default;
        ~MetalUIRenderer() override;

        MetalUIRenderer(const MetalUIRenderer&) = delete;
        MetalUIRenderer& operator=(const MetalUIRenderer&) = delete;

        /// @brief Creates pipelines / samplers / per-frame vertex buffers
        /// @return false = creation failed (caller should fall back, not keep drawing with an empty pipeline)
        /// Loads shaders from default.metallib; falls back to online compilation if the library is missing from the bundle.
        bool Init(MetalContext& ctx);

        /// @brief Destroys all resources (must be called before ctx.cleanup())
        void Shutdown();

        bool isReady() const { return m_pipeline != nil; }

        /// @brief Paints one UI frame. Called by MetalContext's frame callback (encoder is already encoding).
        /// @param fc This frame's display list (widgets already filled during frame collection)
        /// @return Number of draw calls actually submitted (0 = nothing to draw this frame)
        int Draw(const Kit::FrameCollector& fc, const MetalContext::FrameInfo& frame);

        // Kit::ITextureSink: font atlas and image cache textures are created through these overrides.
        uint32_t CreateGray(int w, int h, const uint8_t* pixels, int pitch) override;
        uint32_t CreateRGBA(int w, int h, const uint8_t* pixels, int pitch, bool bgra) override;
        void     Destroy(uint32_t tex) override;

        /// @brief Number of currently cached textures (including free slots)
        size_t textureCount() const { return m_textures.size(); }

    private:
        // Resources

        /// @brief An uploaded texture
        /// Metal merges allocation, views and descriptor binding into one id<MTLTexture>, so no descriptor pool or set layout is needed.
        /// Release the texture only after all command buffers referencing it have completed.
        struct Texture {
            id<MTLTexture> tex = nil;
            bool           occupied = false;   /// < false = destroyed, slot reusable
        };

        /// @brief Vertex/index buffers for one frame slot
        /// Per-frame slots prevent the CPU from overwriting vertices the GPU is still reading (tearing/flicker).
        /// Metal buffers use MTLResourceStorageModeShared (Apple Silicon) or Managed (Intel Mac); see the .mm.
        struct FrameBuffers {
            id<MTLBuffer> vbo = nil;
            uint32_t      vboCap = 0;    /// < capacity (bytes)
            id<MTLBuffer> ibo = nil;
            uint32_t      iboCap = 0;    /// < capacity (bytes)
        };

        // Create/Destroy
        bool createPipeline();
        bool createSampler();
        void destroyFrameBuffers(FrameBuffers& fb);

        /// @brief Loads the shader library (default.metallib first, online compilation on failure)
        id<MTLLibrary> loadLibrary();

        /// @brief Uploads one texture (shared implementation: grayscale / RGBA differ only in format and repacking)
        /// @param format MTLPixelFormatR8Unorm or MTLPixelFormatRGBA8Unorm
        /// @param bytesPerPixel 1 or 4
        /// @return Texture handle (0 = failure)
        uint32_t uploadTexture(int w, int h, const uint8_t* pixels, int pitch,
                               MTLPixelFormat format, int bytesPerPixel, bool swapRedBlue);

        /// @brief Handle -> texture; returns a dummy texture (1x1 white) if invalid or out of range
        id<MTLTexture> textureFor(uint32_t handle) const;

        /// @brief Acquires/releases a texture slot
        uint32_t allocSlot();
        void     releaseSlot(uint32_t handle);

        /// @brief Ensures frame slot's vertex/index buffers can hold at least n bytes
        bool ensureCapacity(FrameBuffers& fb, uint32_t vertexBytes, uint32_t indexBytes);

        /// @brief Computes the orthographic projection matrix (logical pixels -> NDC; Y up, same as D3D12)
        void buildProjection(float* out16, int uiW, int uiH) const;

    private:
        MetalContext* m_ctx = nullptr;

        // ---- Pipelines ----
        id<MTLLibrary>            m_lib = nil;
        id<MTLRenderPipelineState> m_pipeline = nil;
        id<MTLSamplerState>       m_sampler = nil;

        // ---- Vertex/index buffers (per frame slot) ----
        std::vector<FrameBuffers> m_frames;

        // ---- Texture table ----
        std::vector<Texture>  m_textures;
        std::vector<uint32_t> m_freeSlots;
        uint32_t              m_dummyTex = 0;   /// < 1x1 white: solid-color batches must also have a valid texture
        bool                  m_overflowWarned = false;

        /// @brief Texture slot limit; fixed large array instead of dynamic growth.
        static constexpr uint32_t kMaxTextures = 8192;
    };

} // namespace Mtl

#endif // __APPLE__
