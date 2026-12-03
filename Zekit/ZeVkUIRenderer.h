#pragma once
/// @brief Vulkan UI renderer for Zekit, counterpart of the GL `Kit::UIRenderer`.
/// Implements `Kit::ITextureSink` and paints in-frame between `vkCmdBeginRenderPass` and `vkCmdEndRenderPass`.
/// Lifetime: `Init(ctx)` after ctx is ready, `Shutdown()` before `ctx.cleanup()`;
/// pipeline binds to `VulkanContext::renderPass()`.

#include "ZeTextureSink.h"
#include "ZeVulkanContext.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace Kit { class FrameCollector; }

namespace Vk {

    class VkUIRenderer : public Kit::ITextureSink {
    public:
        VkUIRenderer() = default;
        ~VkUIRenderer() override;

        VkUIRenderer(const VkUIRenderer&) = delete;
        VkUIRenderer& operator=(const VkUIRenderer&) = delete;

        /// @brief Creates pipeline / descriptors / sampler / per-frame vertex buffers
        /// @return false = creation failed (the caller should fall back to GL rather than keep drawing with an empty pipeline)
        bool Init(VulkanContext& ctx);

        /// @brief Destroys all resources (must be called before ctx.cleanup())
        void Shutdown();

        bool isReady() const { return m_pipeline != VK_NULL_HANDLE; }

        /// @brief Draws one frame of UI. Called by the VulkanContext frame callback; must be inside a render pass.
        /// @param fc Display list for this frame (widgets already filled in during frame collection)
        /// @param frame Current frame info (command buffer / frame slot / size)
        /// @return Number of draw calls actually submitted (0 = nothing to draw this frame)
        int Draw(const Kit::FrameCollector& fc, const VulkanContext::FrameInfo& frame);

        // Kit::ITextureSink: font atlas and image cache textures are created through these overrides.
        uint32_t CreateGray(int w, int h, const uint8_t* pixels, int pitch) override;
        uint32_t CreateRGBA(int w, int h, const uint8_t* pixels, int pitch, bool bgra) override;
        void     Destroy(uint32_t tex) override;

        /// @brief Number of currently cached textures (including free slots)
        size_t textureCount() const { return m_textures.size(); }

    private:
        // Resources

        /// @brief An uploaded texture and its descriptor
        /// The descriptor is written once at creation and stays valid across frames;
        /// the batch loop binds it per draw call when the texture changes.
        struct Texture {
            VkImage         image = VK_NULL_HANDLE;
            VkDeviceMemory  memory = VK_NULL_HANDLE;
            VkImageView     view = VK_NULL_HANDLE;
            VkDescriptorSet set = VK_NULL_HANDLE;
            bool            occupied = false;   /// < false = destroyed, slot reusable
        };

        /// @brief Vertex/index buffers for one frame slot
        /// Each frame slot has its own buffers so the CPU can prepare frame N+1 while the GPU still reads frame N.
        /// Sharing one buffer would overwrite data being read, causing tearing or flicker.
        struct FrameBuffers {
            VkBuffer       vbo = VK_NULL_HANDLE;
            VkDeviceMemory vboMem = VK_NULL_HANDLE;
            uint8_t*       vboMapped = nullptr;
            VkDeviceSize   vboCap = 0;

            VkBuffer       ibo = VK_NULL_HANDLE;
            VkDeviceMemory iboMem = VK_NULL_HANDLE;
            uint8_t*       iboMapped = nullptr;
            VkDeviceSize   iboCap = 0;
        };

        // Create/Destroy
        bool createDescriptorSetLayout();
        bool createDescriptorPool();
        bool createPipelineLayout();
        bool createPipeline();
        bool createSampler();
        void destroyFrameBuffers(FrameBuffers& fb);

        /// @brief Uploads one texture (grayscale / RGBA differ only in format and repacking)
        /// @param format VK_FORMAT_R8_UNORM or VK_FORMAT_R8G8B8A8_UNORM
        /// @param bytesPerPixel 1 or 4
        /// @return Texture handle (0 = failure)
        uint32_t uploadTexture(int w, int h, const uint8_t* pixels, int pitch,
                               VkFormat format, int bytesPerPixel, bool swapRedBlue);

        /// @brief Handle -> descriptor set; returns the dummy texture's set when invalid or out of range
        VkDescriptorSet descriptorFor(uint32_t handle) const;

        /// @brief Acquires/releases a texture slot
        uint32_t allocSlot();
        void     releaseSlot(uint32_t handle);

        // Utilities
        uint32_t findMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags props) const;

        /// @brief Executes a command segment immediately on the graphics queue and waits for it to finish (used for texture upload)
        void runOneShot(const std::function<void(VkCommandBuffer)>& fn);

        /// @brief Ensures the vertex/index buffers of frame slot at least fit n bytes
        bool ensureCapacity(FrameBuffers& fb, VkDeviceSize vertexBytes, VkDeviceSize indexBytes);

    private:
        VulkanContext* m_ctx = nullptr;

        // ---- Pipeline ----
        VkDescriptorSetLayout m_setLayout = VK_NULL_HANDLE;
        VkDescriptorPool      m_pool = VK_NULL_HANDLE;
        VkPipelineLayout      m_pipelineLayout = VK_NULL_HANDLE;
        VkPipeline            m_pipeline = VK_NULL_HANDLE;
        VkSampleCountFlagBits m_pipelineSamples = VK_SAMPLE_COUNT_1_BIT;
        VkSampler             m_sampler = VK_NULL_HANDLE;

        // ---- Vertex/index buffers (per frame slot) ----
        std::vector<FrameBuffers> m_frames;
        uint32_t m_frameSlotCount = 0;

        // ---- Texture table ----
        std::vector<Texture>  m_textures;
        std::vector<uint32_t> m_freeSlots;
        uint32_t              m_dummyTex = 0;   /// < 1x1 white image: solid-color batches must also have a valid descriptor
        bool                  m_overflowWarned = false;

        /// @brief Descriptor pool limit; a fixed large pool replaces dynamic growth.
        static constexpr uint32_t kMaxTextures = 8192;
    };

} // namespace Vk
