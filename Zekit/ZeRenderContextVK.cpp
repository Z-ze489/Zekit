#include "pch.h"

#include "include/ZeLog.h"

// The official header (private include path) is included before the public
// header so ZeVkHandles.h validates the minimal public typedefs against the
// official ABI with static_asserts. Consumers never include this header.
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
#  ifndef VK_NO_PROTOTYPES
#    define VK_NO_PROTOTYPES 1
#  endif
#  include <vulkan/vulkan.h>
#endif

#include "include/render/ZeVKContext.h"

#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN

#include "ZeVulkanContext.h"    // internal Vk::VulkanContext (reused)
#include "ZeVulkanLoader.h"     // global Vulkan entry points (dlopen'ed)

#if defined(_WIN32)
#  include <Windows.h>
#elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
#  include "ZeWindowX11.h"
#  if defined(ZEKIT_HAS_WAYLAND)
#    include "ZeWindowwayland.h"
#  endif
#endif

#include <cstdint>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>

#endif // ZEKIT_RENDER_VULKAN

namespace Kit {
namespace {

Rhi::Gpu MapGpu(int gpu) {
    switch (gpu) {
    case 1:  return Rhi::Gpu::Discrete;
    case 2:  return Rhi::Gpu::Integrated;
    default: return Rhi::Gpu::Auto;
    }
}

#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
// Wayland is selected when the native window is a registered Kit surface or
// when it is a host pointer rather than a 32-bit XID.
bool LooksLikeWayland(void* display, void* window) {
#if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__) && defined(ZEKIT_HAS_WAYLAND)
    if (Plat::IsWaylandSurface(window)) return true;
    const uintptr_t w = reinterpret_cast<uintptr_t>(window);
    if (display && w > 0xFFFFFFFFull) {
        void* x11 = Plat::X11DisplayHandle();
        if (!x11 || display != x11) return true;
    }
#else
    (void)display;
    (void)window;
#endif
    return false;
}
#endif

} // namespace

struct VulkanContext::Impl {
    // Serializes queue submission / command buffer recording / swapchain
    // (re)creation when the context is driven from a CanvasView render thread.
    mutable std::recursive_mutex mutex;
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    Vk::VulkanContext vk;      // internal context provides instance..swapchain
    static constexpr uint32_t kMaxSlots = 8;
    bool slotAcquired[kMaxSlots]{};
    bool slotSubmitted[kMaxSlots]{};
    uint32_t slotImage[kMaxSlots]{};
    uint32_t imageSlot[kMaxSlots]{};
    bool imageSlotValid[kMaxSlots]{};
    bool frameActive = false;
    FrameInfo activeFrame{};
    bool forceRebuild = false;
    uint64_t submitFence[kMaxSlots]{};
    void* lastDisplay = nullptr;
    void* lastWindow = nullptr;
    Options lastOptions{};

    void ResetFrameState() {
        for (uint32_t i = 0; i < kMaxSlots; ++i) {
            slotAcquired[i] = false;
            slotSubmitted[i] = false;
            slotImage[i] = 0;
            imageSlot[i] = 0;
            imageSlotValid[i] = false;
            submitFence[i] = 0;
        }
        frameActive = false;
        activeFrame = FrameInfo{};
        forceRebuild = false;
    }
#endif
    Status status = kSupported ? Status::Failed : Status::Unsupported;
};

VulkanContext::VulkanContext() : m_impl(std::make_unique<Impl>()) {}
VulkanContext::~VulkanContext() { Release(); }

bool VulkanContext::Create(void* nativeDisplay, void* nativeWindow,
                           const Options& options) {
    if (!m_impl) m_impl = std::make_unique<Impl>();
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
#if !(defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN)
    (void)nativeDisplay;
    (void)nativeWindow;
    (void)options;
    ZEKIT_LOGW("render", "Vulkan context is not supported on this platform");
    m_impl->status = Status::Unsupported;
    return false;
#else
    Impl& im = *m_impl;
    im.lastDisplay = nativeDisplay;
    im.lastWindow = nativeWindow;
    im.lastOptions = options;
    if (im.vk.isReady()) {
        im.status = Status::Ok;
        return true;
    }

    void* display = nativeDisplay;
    const bool wayland = LooksLikeWayland(display, nativeWindow);

#if defined(_WIN32)
    (void)wayland;
    if (!nativeWindow) {
        ZEKIT_LOGE("render", "VulkanContext::Create failed: native window is null");
        im.status = Status::Failed;
        return false;
    }
    Vk::VulkanContext::NativeWindow native{};
    native.instance = nativeDisplay ? nativeDisplay
                                    : reinterpret_cast<void*>(::GetModuleHandleW(nullptr));
    native.window = static_cast<unsigned long long>(
        reinterpret_cast<uintptr_t>(nativeWindow));
#elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
    if (!nativeWindow) {
        ZEKIT_LOGE("render", "VulkanContext::Create failed: native window is null");
        im.status = Status::Failed;
        return false;
    }
    if (wayland) {
        if (!display || options.width == 0 || options.height == 0) {
            ZEKIT_LOGE("render",
                       "VulkanContext::Create failed: Wayland requires wl_display and initial width/height");
            im.status = Status::Failed;
            return false;
        }
    } else {
        if (!display) display = Plat::X11DisplayHandle();
        if (!display) {
            ZEKIT_LOGE("render", "VulkanContext::Create failed: no X11 display connection");
            im.status = Status::Failed;
            return false;
        }
    }
    Vk::VulkanContext::NativeWindow native{};
    native.display = display;
    native.window = static_cast<unsigned long long>(
        reinterpret_cast<uintptr_t>(nativeWindow));
    native.surface = wayland ? nativeWindow : nullptr;
#else
    (void)display;
    if (!nativeWindow) {
        ZEKIT_LOGE("render", "VulkanContext::Create failed: native window is null");
        im.status = Status::Failed;
        return false;
    }
    Vk::VulkanContext::NativeWindow native{};
    native.display = display;
    native.window = static_cast<unsigned long long>(
        reinterpret_cast<uintptr_t>(nativeWindow));
#endif

    im.ResetFrameState();
    im.vk.setVsync(options.vsync);
    im.vk.setClearAlpha(options.transparent ? 0.0f : 1.0f);
    if (options.width > 0 && options.height > 0) {
        im.vk.setClientSize(static_cast<int>(options.width),
                            static_cast<int>(options.height));
    }

    try {
        im.vk.init(native, MapGpu(options.gpu));
    } catch (const std::exception& e) {
        im.vk.cleanup();
        im.ResetFrameState();
        ZEKIT_LOGE("render", "VulkanContext::Create failed: %s", e.what());
        im.status = Status::Failed;
        return false;
    } catch (...) {
        im.vk.cleanup();
        im.ResetFrameState();
        ZEKIT_LOGE("render", "VulkanContext::Create failed: unknown error");
        im.status = Status::Failed;
        return false;
    }

    if (!im.vk.isReady()) {
        im.vk.cleanup();
        im.ResetFrameState();
        ZEKIT_LOGE("render", "VulkanContext::Create failed: swapchain is not ready");
        im.status = Status::Failed;
        return false;
    }

    im.status = Status::Ok;
    return true;
#endif
}

void VulkanContext::Resize(uint32_t pxWidth, uint32_t pxHeight) {
    if (!m_impl) return;
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    if (!m_impl->vk.isReady()) {
        m_impl->vk.setClientSize(static_cast<int>(pxWidth),
                                 static_cast<int>(pxHeight));
        return;
    }
    // Lazy: the swapchain is rebuilt on the next BeginFrame/AcquireNextImage.
    m_impl->vk.setClientSize(static_cast<int>(pxWidth),
                             static_cast<int>(pxHeight));
#else
    (void)pxWidth;
    (void)pxHeight;
#endif
}

void VulkanContext::Release() {
    if (!m_impl) return;
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    m_impl->vk.cleanup();
    m_impl->ResetFrameState();
#endif
}

bool VulkanContext::Recover() {
    if (!m_impl) return false;
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
#if !(defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN)
    return false;
#else
    Impl& im = *m_impl;
    if (im.status == Status::Unsupported) return false;
    if (im.vk.isReady()) {
        im.status = Status::Ok;
        return true;
    }
    if (!im.lastWindow) return false;
    void* display = im.lastDisplay;
    void* window = im.lastWindow;
    Options options = im.lastOptions;
    im.vk.cleanup();
    im.ResetFrameState();
    return Create(display, window, options);
#endif
}

VkInstance VulkanContext::instance() const {
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    return m_impl ? m_impl->vk.instance() : VK_NULL_HANDLE;
#else
    return 0;
#endif
}

VkPhysicalDevice VulkanContext::physicalDevice() const {
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    return m_impl ? m_impl->vk.physicalDevice() : VK_NULL_HANDLE;
#else
    return 0;
#endif
}

VkDevice VulkanContext::device() const {
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    return m_impl ? m_impl->vk.device() : VK_NULL_HANDLE;
#else
    return 0;
#endif
}

VkQueue VulkanContext::graphicsQueue() const {
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    return m_impl ? m_impl->vk.graphicsQueue() : VK_NULL_HANDLE;
#else
    return 0;
#endif
}

VkQueue VulkanContext::presentQueue() const {
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    return m_impl ? m_impl->vk.presentQueue() : VK_NULL_HANDLE;
#else
    return 0;
#endif
}

VkSwapchainKHR VulkanContext::swapchain() const {
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    return m_impl ? m_impl->vk.swapchain() : VK_NULL_HANDLE;
#else
    return 0;
#endif
}

uint32_t VulkanContext::imageCount() const {
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    return m_impl ? m_impl->vk.swapchainImageCount() : 0u;
#else
    return 0u;
#endif
}

VkExtent2D VulkanContext::extent() const {
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    if (!m_impl) return VkExtent2D{0, 0};
    const VkExtent2D e = m_impl->vk.swapchainExtent();
    return VkExtent2D{e.width, e.height};
#else
    return VkExtent2D{0, 0};
#endif
}

VkFormat VulkanContext::format() const {
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    if (!m_impl) return static_cast<VkFormat>(0);
    return static_cast<VkFormat>(m_impl->vk.swapchainFormat());
#else
    return static_cast<VkFormat>(0);
#endif
}

VkCommandBuffer VulkanContext::commandBuffer(uint32_t slot) const {
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    return m_impl ? m_impl->vk.slotCommandBuffer(slot) : VK_NULL_HANDLE;
#else
    (void)slot;
    return 0;
#endif
}

Status VulkanContext::status() const {
    return m_impl ? m_impl->status : Status::Failed;
}

Rhi::DeviceInfo VulkanContext::deviceInfo() const {
#if defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN
    return m_impl ? m_impl->vk.deviceInfo() : Rhi::DeviceInfo{};
#else
    return Rhi::DeviceInfo{};
#endif
}

bool VulkanContext::BeginFrame(FrameInfo& out) {
#if !(defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN)
    (void)out;
    return false;
#else
    if (!m_impl || !m_impl->vk.isReady() || m_impl->frameActive) return false;
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
    uint32_t imageIndex = 0;
    uint32_t slot = 0;
    if (!AcquireNextImage(imageIndex, slot)) return false;
    Impl& im = *m_impl;
    FrameInfo fi;
    fi.imageIndex = imageIndex;
    fi.frameSlot = slot;
    fi.format = static_cast<VkFormat>(im.vk.swapchainFormat());
    const VkExtent2D ext = im.vk.swapchainExtent();
    fi.extent = VkExtent2D{ext.width, ext.height};
    fi.image = im.vk.swapchainImage(imageIndex);
    fi.view = im.vk.swapchainImageView(imageIndex);
    fi.cmd = im.vk.slotCommandBuffer(slot);
    im.activeFrame = fi;
    im.frameActive = true;
    out = fi;
    im.status = Status::Ok;
    return true;
#endif
}

bool VulkanContext::EndFrame(const FrameInfo& frame) {
#if !(defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN)
    (void)frame;
    return false;
#else
    if (!m_impl || !m_impl->frameActive) return false;
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
    Impl& im = *m_impl;
    const uint32_t slot = frame.frameSlot;
    const uint32_t imageIndex = frame.imageIndex;
    if (!SubmitFrame(slot)) {
        im.frameActive = false;
        return false;
    }
    const bool presented = Present(imageIndex);
    im.frameActive = false;
    return presented;
#endif
}

bool VulkanContext::AcquireNextImage(uint32_t& imageIndex, uint32_t& frameSlot) {
#if !(defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN)
    (void)imageIndex;
    (void)frameSlot;
    return false;
#else
    if (!m_impl || !m_impl->vk.isReady()) return false;
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
    Impl& im = *m_impl;
    if (!im.vk.device() || !im.vk.swapchain() || !im.vk.graphicsQueue()) {
        im.status = Status::Failed;
        return false;
    }
    try {
        const uint32_t slot = im.vk.currentFrameSlot();
        if (slot >= Impl::kMaxSlots || im.slotAcquired[slot]) {
            im.status = Status::Failed;
            return false;
        }

        if (im.forceRebuild) {
            if (!im.vk.rebuildSwapchain()) {
                im.status = Status::Failed;
                return false;
            }
            im.ResetFrameState();
        } else if (!im.vk.refreshSwapchainForSize()) {
            im.status = Status::Failed;
            return false;
        }
        im.vk.collectRetiredFrames();

        VkFence fence = im.vk.slotFence(slot);
        VkSemaphore available = im.vk.slotImageAvailable(slot);
        if (!fence || !available) {
            im.status = Status::Failed;
            return false;
        }
        vkWaitForFences(im.vk.device(), 1, &fence, VK_TRUE, UINT64_MAX);

        uint32_t index = 0;
        VkResult acquired = vkAcquireNextImageKHR(
            im.vk.device(), im.vk.swapchain(), UINT64_MAX,
            available, VK_NULL_HANDLE, &index);
        if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
            // Rebuild once and retry.
            if (!im.vk.rebuildSwapchain()) {
                im.status = Status::Failed;
                return false;
            }
            im.ResetFrameState();
            im.vk.collectRetiredFrames();
            const uint32_t retrySlot = im.vk.currentFrameSlot();
            VkFence retryFence = im.vk.slotFence(retrySlot);
            VkSemaphore retryAvailable = im.vk.slotImageAvailable(retrySlot);
            if (!retryFence || !retryAvailable) {
                im.status = Status::Failed;
                return false;
            }
            vkWaitForFences(im.vk.device(), 1, &retryFence, VK_TRUE, UINT64_MAX);
            acquired = vkAcquireNextImageKHR(
                im.vk.device(), im.vk.swapchain(), UINT64_MAX,
                retryAvailable, VK_NULL_HANDLE, &index);
        }
        if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) {
            im.status = Status::Failed;
            return false;
        }

        const uint32_t useSlot = im.vk.currentFrameSlot();
        VkCommandBuffer cmd = im.vk.slotCommandBuffer(useSlot);
        if (!cmd) {
            im.status = Status::Failed;
            return false;
        }
        if (vkResetCommandBuffer(cmd, 0) != VK_SUCCESS) {
            im.status = Status::Failed;
            return false;
        }
        VkCommandBufferBeginInfo bi{};
        bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS) {
            im.status = Status::Failed;
            return false;
        }

        im.slotAcquired[useSlot] = true;
        im.slotSubmitted[useSlot] = false;
        im.slotImage[useSlot] = index;
        if (index < Impl::kMaxSlots) {
            im.imageSlot[index] = useSlot;
            im.imageSlotValid[index] = true;
        }
        imageIndex = index;
        frameSlot = useSlot;
        im.status = Status::Ok;
        return true;
    } catch (const std::exception& e) {
        im.status = Status::Failed;
        ZEKIT_LOGE("render", "VulkanContext::AcquireNextImage failed: %s", e.what());
        return false;
    }
#endif
}

bool VulkanContext::SubmitFrame(uint32_t slot) {
#if !(defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN)
    (void)slot;
    return false;
#else
    if (!m_impl || !m_impl->vk.isReady()) return false;
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
    Impl& im = *m_impl;
    if (slot >= Impl::kMaxSlots || !im.slotAcquired[slot] || im.slotSubmitted[slot])
        return false;
    try {
        const uint32_t imageIndex = im.slotImage[slot];
        VkCommandBuffer cmd = im.vk.slotCommandBuffer(slot);
        VkFence fence = im.vk.slotFence(slot);
        VkSemaphore available = im.vk.slotImageAvailable(slot);
        VkSemaphore finished = im.vk.imageRenderFinished(imageIndex);
        if (!cmd || !fence || !available || !finished) {
            im.status = Status::Failed;
            return false;
        }
        const VkResult endRes = vkEndCommandBuffer(cmd);
        if (endRes != VK_SUCCESS) {
            im.status = Status::Failed;
            return false;
        }
        if (vkResetFences(im.vk.device(), 1, &fence) != VK_SUCCESS) {
            im.status = Status::Failed;
            return false;
        }

        VkSubmitInfo si{};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        const VkPipelineStageFlags waitStage =
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &available;
        si.pWaitDstStageMask = &waitStage;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &finished;
        if (vkQueueSubmit(im.vk.graphicsQueue(), 1, &si, fence) != VK_SUCCESS) {
            im.status = Status::Failed;
            return false;
        }
        im.slotSubmitted[slot] = true;
        im.status = Status::Ok;
        return true;
    } catch (const std::exception& e) {
        im.status = Status::Failed;
        ZEKIT_LOGE("render", "VulkanContext::SubmitFrame failed: %s", e.what());
        return false;
    }
#endif
}

bool VulkanContext::Present(uint32_t index) {
#if !(defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN)
    (void)index;
    return false;
#else
    if (!m_impl || !m_impl->vk.isReady()) return false;
    std::lock_guard<std::recursive_mutex> lock(m_impl->mutex);
    Impl& im = *m_impl;
    try {
        if (index >= im.vk.swapchainImageCount()) {
            im.status = Status::Failed;
            return false;
        }
        VkSemaphore finished = im.vk.imageRenderFinished(index);
        if (!finished) {
            im.status = Status::Failed;
            return false;
        }
        VkPresentInfoKHR pi{};
        pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &finished;
        pi.swapchainCount = 1;
        VkSwapchainKHR swap = im.vk.swapchain();
        pi.pSwapchains = &swap;
        pi.pImageIndices = &index;

        const VkResult presented = vkQueuePresentKHR(im.vk.presentQueue(), &pi);

        if (index < Impl::kMaxSlots && im.imageSlotValid[index]) {
            const uint32_t slot = im.imageSlot[index];
            if (slot < Impl::kMaxSlots) {
                im.slotAcquired[slot] = false;
                im.slotSubmitted[slot] = false;
            }
            im.imageSlotValid[index] = false;
        }
        if (presented == VK_ERROR_OUT_OF_DATE_KHR) {
            im.forceRebuild = true;
            im.status = Status::Failed;
            return false;
        }
        if (presented != VK_SUCCESS && presented != VK_SUBOPTIMAL_KHR) {
            im.status = Status::Failed;
            return false;
        }
        im.vk.advanceFrameSlot();
        im.status = Status::Ok;
        return true;
    } catch (const std::exception& e) {
        im.status = Status::Failed;
        ZEKIT_LOGE("render", "VulkanContext::Present failed: %s", e.what());
        return false;
    }
#endif
}

} // namespace Kit
