#include "pch.h"

#include "include/render/ZeVKContext.h"
#include "include/ZeLog.h"

// Official Vulkan header is available inside the library build (private
// include path). Including it after ZeVkHandles.h checks that the minimal
// public typedefs stay ABI-compatible; consumers never see this header.
#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>
#include <type_traits>

namespace {
// Mirror of the minimal handle shape declared in ZeVkHandles.h. Comparing
// sizes and pointer-ness against the official types above catches ABI drift.
struct ZkDispatchHandleTag;
using ZkDispatchHandle = ZkDispatchHandleTag*;
#if defined(__LP64__) || defined(_WIN64) || (defined(__x86_64__) && !defined(__ILP32__)) || \
    defined(_M_X64) || defined(__ia64) || defined(_M_IA64) || defined(__aarch64__) || \
    defined(__powerpc64__) || (defined(__riscv) && __riscv_xlen == 64)
struct ZkNonDispatchHandleTag;
using ZkNonDispatchHandle = ZkNonDispatchHandleTag*;
#else
using ZkNonDispatchHandle = uint64_t;
#endif

static_assert(sizeof(ZkDispatchHandle) == sizeof(::VkInstance), "VkInstance size mismatch");
static_assert(std::is_pointer_v<::VkInstance>, "VkInstance must be a pointer");
static_assert(sizeof(ZkDispatchHandle) == sizeof(::VkPhysicalDevice), "VkPhysicalDevice size mismatch");
static_assert(sizeof(ZkDispatchHandle) == sizeof(::VkDevice), "VkDevice size mismatch");
static_assert(sizeof(ZkDispatchHandle) == sizeof(::VkQueue), "VkQueue size mismatch");
static_assert(sizeof(ZkDispatchHandle) == sizeof(::VkCommandBuffer), "VkCommandBuffer size mismatch");
static_assert(sizeof(ZkNonDispatchHandle) == sizeof(::VkImage), "VkImage size mismatch");
static_assert(sizeof(ZkNonDispatchHandle) == sizeof(::VkImageView), "VkImageView size mismatch");
static_assert(sizeof(ZkNonDispatchHandle) == sizeof(::VkSwapchainKHR), "VkSwapchainKHR size mismatch");
static_assert(sizeof(ZkNonDispatchHandle) == sizeof(::VkSurfaceKHR), "VkSurfaceKHR size mismatch");
static_assert(sizeof(::VkFormat) == 4, "VkFormat width mismatch");
} // namespace

namespace Kit {

struct VulkanContext::Impl {
    Status status = kSupported ? Status::Failed : Status::Unsupported;
    VkInstance instance = 0;
    VkPhysicalDevice physicalDevice = 0;
    VkDevice device = 0;
    VkQueue graphicsQueue = 0;
    VkQueue presentQueue = 0;
    VkSwapchainKHR swapchain = 0;
    uint32_t imageCount = 0;
    Extent extent{};
    uint32_t format = 0;
    Rhi::DeviceInfo info{};
};

VulkanContext::VulkanContext() : m_impl(std::make_unique<Impl>()) {}
VulkanContext::~VulkanContext() { Release(); }

bool VulkanContext::Create(void* nativeDisplay, void* nativeWindow,
                           const Options& options) {
    (void)nativeDisplay;
    (void)nativeWindow;
    (void)options;
    if (!m_impl) m_impl = std::make_unique<Impl>();
#if !(defined(ZEKIT_RENDER_VULKAN) && ZEKIT_RENDER_VULKAN)
    ZEKIT_LOGW("render", "Vulkan context is not supported on this platform");
    m_impl->status = Status::Unsupported;
#else
    ZEKIT_LOGW("render",
               "Vulkan context creation is not implemented in this stage");
    m_impl->status = Status::Failed;
#endif
    return false;
}

void VulkanContext::Resize(uint32_t pxWidth, uint32_t pxHeight) {
    if (!m_impl) return;
    m_impl->extent.width = pxWidth;
    m_impl->extent.height = pxHeight;
}

void VulkanContext::Release() {
    if (!m_impl) return;
    m_impl->instance = 0;
    m_impl->physicalDevice = 0;
    m_impl->device = 0;
    m_impl->graphicsQueue = 0;
    m_impl->presentQueue = 0;
    m_impl->swapchain = 0;
    m_impl->imageCount = 0;
    m_impl->extent = {};
    m_impl->format = 0;
    m_impl->info = {};
}

bool VulkanContext::Recover() { return false; }

VkInstance VulkanContext::instance() const {
    return m_impl ? m_impl->instance : 0;
}

VkPhysicalDevice VulkanContext::physicalDevice() const {
    return m_impl ? m_impl->physicalDevice : 0;
}

VkDevice VulkanContext::device() const {
    return m_impl ? m_impl->device : 0;
}

VkQueue VulkanContext::graphicsQueue() const {
    return m_impl ? m_impl->graphicsQueue : 0;
}

VkQueue VulkanContext::presentQueue() const {
    return m_impl ? m_impl->presentQueue : 0;
}

VkSwapchainKHR VulkanContext::swapchain() const {
    return m_impl ? m_impl->swapchain : 0;
}

uint32_t VulkanContext::imageCount() const {
    return m_impl ? m_impl->imageCount : 0;
}

VulkanContext::Extent VulkanContext::extent() const {
    return m_impl ? m_impl->extent : Extent{};
}

uint32_t VulkanContext::format() const {
    return m_impl ? m_impl->format : 0;
}

Status VulkanContext::status() const {
    return m_impl ? m_impl->status : Status::Failed;
}

Rhi::DeviceInfo VulkanContext::deviceInfo() const {
    return m_impl ? m_impl->info : Rhi::DeviceInfo{};
}

bool VulkanContext::BeginFrame(FrameInfo& out) {
    (void)out;
    return false;
}

bool VulkanContext::EndFrame(const FrameInfo& frame) {
    (void)frame;
    return false;
}

bool VulkanContext::AcquireNextImage(uint32_t& imageIndex, uint32_t& frameSlot) {
    (void)imageIndex;
    (void)frameSlot;
    return false;
}

bool VulkanContext::SubmitFrame(uint32_t slot) {
    (void)slot;
    return false;
}

bool VulkanContext::Present(uint32_t index) {
    (void)index;
    return false;
}

} // namespace Kit
