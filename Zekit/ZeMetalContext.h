#pragma once
/// @brief Metal context for Apple (macOS / iOS), counterpart of `Vk::VulkanContext`.
/// Each frame `drawFrame()` creates a new command buffer; `nextDrawable` returning nil skips the frame (no retry).
/// UI renderer shutdown must happen before `cleanup()`.

#if defined(__APPLE__)

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include "include/ZeRenderBackend.h"   // Rhi::Gpu / Rhi::DeviceInfo (pure header, no platform types)

#include <cstdint>
#include <functional>

namespace Kit { class FrameCollector; }

namespace Mtl {

    /// @brief Metal render context -- owns device / queue, claims a CAMetalLayer
    class MetalContext {
    public:
        MetalContext() = default;
        ~MetalContext();

        MetalContext(const MetalContext&) = delete;
        MetalContext& operator=(const MetalContext&) = delete;

        /// @brief Information for this frame -- passed to the UI renderer callback (corresponds to VulkanContext::FrameInfo)
        /// @note The `encoder` the callback receives is an already created render command encoder;
        /// the drawable is acquired before the encoder is created.
        struct FrameInfo {
            id<MTLRenderCommandEncoder> encoder = nil;   /// < render encoder (already startEncoding)
            id<CAMetalDrawable>         drawable = nil;  /// < drawable for this frame
            uint32_t                    width = 0;       /// < **physical** pixel width
            uint32_t                    height = 0;      /// < **physical** pixel height
            uint32_t                    slot = 0;        /// < frame slot index (0..kMaxFramesInFlight-1)
            /// @brief Scale ratio for UI projection (the logical -> NDC matrix is computed by the UI renderer itself)
            /// @note Same as the Vulkan version: the projection matrix lives in the UI renderer, here only the size is given.
        };

        /// @brief Frame callback type (corresponds to VulkanContext::FrameRecorder)
        using FrameRecorder = std::function<void(const FrameInfo&)>;

        // Init / cleanup

        /// @brief Creates device / queue and claims this CAMetalLayer.
        /// @param layer CAMetalLayer from the Plat layer (nil = failure).
        /// @return false = failure (layer is nil / device creation failed / claim failed);
        /// on failure it cleans up after itself.
        bool init(id<CAMetalLayer> layer, Rhi::Gpu gpu = Rhi::Gpu::Auto);

        /// @brief Creates only device / queue, does not claim the layer (corresponds to VulkanContext::preheat)
        /// @return true = preheat succeeded; afterwards `init()` only needs to claim the layer, much faster
        /// @note Call before the window goes on screen to move device creation cost off the display path.
        bool preheat(Rhi::Gpu gpu = Rhi::Gpu::Auto);

        /// @brief Releases everything. Must be idempotent.
        void cleanup();

        // Queries

        /// @brief Whether render resources are ready (drawFrame can be called safely)
        /// @note Returns false after preheat() until the layer is claimed; use hasAnyResource() to decide whether to clean up.
        bool isReady() const { return m_layer != nil && m_psoFormatReady; }

        /// @brief Whether any resource requiring cleanup is held; the preheated intermediate state counts too.
        bool hasAnyResource() const { return m_device != nil || m_layer != nil; }

        // Sizes

        /// @brief Sets the physical pixel size of the swapchain (drawable)
        /// @return Whether it changed compared to last time; returns false directly if same as last time (no change)
        bool setClientSize(int widthPx, int heightPx);

        /// @brief Sets the **logical** pixel size for UI projection (same scale as Kit coordinates)
        /// The UI renderer computes the orthographic projection from it.
        void setUiSize(int widthVp, int heightVp) { m_uiW = widthVp; m_uiH = heightVp; }

        /// @brief Returns the pixel format of the current drawable (needed by the UI renderer to create pipelines)
        /// @note Fixed to `MTLPixelFormatBGRA8Unorm`, the CAMetalLayer default;
        /// Metal has no surface format choice, so no pickSurfaceFormat() exists.
        MTLPixelFormat drawablePixelFormat() const { return MTLPixelFormatBGRA8Unorm; }

        /// @brief Number of frame slots (in-flight frame limit); the UI renderer uses it to size the vertex buffer ring.
        static constexpr uint32_t kMaxFramesInFlight = 3;

        // Draw one frame.

        /// @brief Acquire drawable -> create encoder -> call frame callback -> present -> commit
        /// @param r,g,b Clear color (linear 0~1)
        /// @return false = no image this frame (no drawable / not ready / size is 0)
        /// @note present is attached via [cmdBuffer presentDrawable:] and takes effect only at commit.
        bool drawFrame(float r, float g, float b);

        /// @brief Sets the frame callback (the UI renderer is invoked here)
        /// @note Pass nullptr to clear. The callback must not throw; drawFrame catches it and skips this frame.
        void setFrameRecorder(FrameRecorder rec) { m_recorder = std::move(rec); }

        // Device info

        /// @brief Description of the render device actually used by this context (valid after init succeeds)
        Rhi::DeviceInfo deviceInfo() const;

        // Raw handles for the UI renderer (they need device / queue to create pipelines)
        // Valid only after init succeeds.
        id<MTLDevice>       device() const { return m_device; }
        id<MTLCommandQueue> queue()  const { return m_queue; }

    private:
        bool pickDevice(Rhi::Gpu gpu);

        // ---- Device and queue (created by init / preheat) ----
        id<MTLDevice>        m_device = nil;
        id<MTLCommandQueue>  m_queue  = nil;

        // ---- Surface (claimed by init) ----
        id<CAMetalLayer>     m_layer  = nil;
        bool                 m_psoFormatReady = false;   /// < layer claimed and format fixed

        // ---- Sizes ----
        int m_pxW = 0, m_pxH = 0;    /// < drawable physical pixels
        int m_uiW = 0, m_uiH = 0;    /// < UI projection logical pixels

        // ---- Frame slot synchronization (corresponds to Vulkan's per-frame fence + semaphore) ----
        // @brief Semaphore limiting frames in flight: guarantees at most kMaxFramesInFlight command buffers are not yet finished,
        // so the CPU does not write frame N+3 vertex data into a buffer still being read.
        dispatch_semaphore_t m_inFlight = nil;

        /// @brief Drawn frame counter; rotates the frame slot index (see the fi.slot note in drawFrame).
        uint32_t m_frameCounter = 0;

        // ---- Frame callback ----
        FrameRecorder m_recorder;
    };

} // namespace Mtl

#endif // __APPLE__
