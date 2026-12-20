#pragma once
// Public Vulkan context. Stage 1 provides the complete public interface and
// minimal handle typedefs (no Vulkan SDK required). The implementation is
// scheduled for stage 2.

#include "ZeRenderConfig.h"
#include "ZeRenderBackend.h"   // Rhi::DeviceInfo
#include "ZeVkHandles.h"

#include <cstdint>
#include <memory>

namespace Kit {

class VulkanContext {
public:
    static constexpr bool kSupported = (ZEKIT_RENDER_VULKAN != 0);

    struct Options {
        int  gpu;         // -1 = auto, otherwise Rhi::Gpu value
        bool vsync;
        bool transparent;
        Options() noexcept : gpu(-1), vsync(true), transparent(false) {}
    };

    struct Extent {
        uint32_t width  = 0;
        uint32_t height = 0;
    };

    struct FrameInfo {
        uint32_t        imageIndex = 0;
        uint32_t        frameSlot  = 0;
        uint32_t        format     = 0;   // VkFormat
        Extent          extent{};
        VkImage         image      = 0;
        VkImageView     view       = 0;
        VkCommandBuffer cmd        = 0;   // already begun, outside any render pass
    };

    VulkanContext();
    ~VulkanContext();
    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    // Native window binding (instance / display / window / surface opaque handles).
    bool Create(void* nativeDisplay, void* nativeWindow, const Options& options = Options{});
    void Resize(uint32_t pxWidth, uint32_t pxHeight);
    void Release();
    bool Recover();

    VkInstance       instance() const;
    VkPhysicalDevice physicalDevice() const;
    VkDevice         device() const;
    VkQueue          graphicsQueue() const;
    VkQueue          presentQueue() const;
    VkSwapchainKHR   swapchain() const;
    uint32_t         imageCount() const;
    Extent           extent() const;
    uint32_t         format() const;
    Status           status() const;
    Rhi::DeviceInfo  deviceInfo() const;

    // Frame loop: wait slot fence -> acquire -> reset+begin command buffer.
    bool BeginFrame(FrameInfo& out);
    bool EndFrame(const FrameInfo& frame);

    // Low-level path (not mixable with BeginFrame/EndFrame).
    bool AcquireNextImage(uint32_t& imageIndex, uint32_t& frameSlot);
    bool SubmitFrame(uint32_t slot);
    bool Present(uint32_t index);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace Kit
