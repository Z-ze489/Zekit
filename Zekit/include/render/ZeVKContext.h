#pragma once
// Public Vulkan context. Usable without a Vulkan SDK: only minimal handle
// typedefs are included (see ZeVkHandles.h). The implementation composes the
// internal Vulkan context and exposes the minimal device/swapchain/frame set.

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
        int      gpu;         // -1 = auto, otherwise Rhi::Gpu value
        bool     vsync;       // Present-mode / swap-interval semantics: true = FIFO (vsync, blocks on
                              // vblank); false = uncapped: MAILBOX when supported, otherwise IMMEDIATE
                              // (no tearing wait), falling back to FIFO if neither is available.
                              // Equivalent to SetSwapInterval(1) / SetSwapInterval(0) and
                              // SetPresentMode(vsync / uncapped). Changing present mode recreates
                              // the swap chain; queue, command buffers and swapchain operations on
                              // this context are serialized by an internal mutex so it can be driven
                              // from a CanvasView render thread.
        bool     transparent;
        uint32_t width;       // physical pixels; required on Wayland
        uint32_t height;      // physical pixels; required on Wayland
        Options() noexcept
            : gpu(-1), vsync(true), transparent(false), width(0), height(0) {}
    };

    using Extent = VkExtent2D;

    struct FrameInfo {
        uint32_t        imageIndex = 0;
        uint32_t        frameSlot  = 0;
        VkFormat        format     = static_cast<VkFormat>(0);
        VkExtent2D      extent{};
        VkImage         image      = 0;
        VkImageView     view       = 0;
        VkCommandBuffer cmd        = 0;   // already begun, outside any render pass
    };

    VulkanContext();
    ~VulkanContext();
    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    // Native window binding: X11 = Display* + (void*)(uintptr_t)XID,
    // Wayland = wl_display* + wl_surface*, Windows = HINSTANCE + HWND.
    // Never throws; on failure returns false, sets status() = Failed and logs
    // one error line (category "render"). Unsupported platforms return false
    // with status() = Unsupported.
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
    VkExtent2D       extent() const;
    VkFormat         format() const;
    // Command buffer owned by frame slot (0 .. framesInFlight()-1), reset and
    // begun by AcquireNextImage/BeginFrame.
    VkCommandBuffer  commandBuffer(uint32_t slot) const;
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
