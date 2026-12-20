#pragma once
// Minimal Vulkan handle and value typedefs for the public render context
// headers.
//
// The public headers must not require a Vulkan SDK to compile, so only the
// opaque handle types, VkFormat and VkExtent2D are declared here. Handle
// definitions match the official <vulkan/vulkan.h> definitions (dispatchable
// handles are pointers; non-dispatchable handles are pointers on 64-bit
// targets and uint64_t on 32-bit targets, following VK_USE_64_BIT_PTR_DEFINES).
//
// When the official header is already visible (included before this one), no
// global typedefs are emitted here and a set of static_assert checks verifies
// that the minimal mirror below stays ABI-compatible with the official types
// (sizes, pointer-ness and enum values). Without the official header the
// header still compiles standalone.

#include <cstdint>
#include <cstddef>

// Platform-independent mirror used for compile-time ABI checks.
namespace zekit_vk_handles_abi {

struct DispatchTag;
using DispatchHandle = DispatchTag*;

// Mirror of the official VK_USE_64_BIT_PTR_DEFINES selection.
#if !defined(VK_USE_64_BIT_PTR_DEFINES)
#  if defined(__LP64__) || defined(_WIN64) || (defined(__x86_64__) && !defined(__ILP32__)) || \
      defined(_M_X64) || defined(__ia64) || defined(_M_IA64) || defined(__aarch64__) || \
      defined(__powerpc64__) || (defined(__riscv) && __riscv_xlen == 64)
#    define ZEKIT_VK_USE_64_BIT_PTR_DEFINES 1
#  else
#    define ZEKIT_VK_USE_64_BIT_PTR_DEFINES 0
#  endif
#else
#  define ZEKIT_VK_USE_64_BIT_PTR_DEFINES VK_USE_64_BIT_PTR_DEFINES
#endif

#if ZEKIT_VK_USE_64_BIT_PTR_DEFINES
struct NonDispatchTag;
using NonDispatchHandle = NonDispatchTag*;
#else
using NonDispatchHandle = uint64_t;
#endif

struct Extent2DMirror {
    uint32_t width;
    uint32_t height;
};

} // namespace zekit_vk_handles_abi

#if !defined(VULKAN_H_) && !defined(VULKAN_CORE_H_)

#define ZEKIT_VK_DEFINE_DISPATCHABLE_HANDLE(object) typedef struct object##_T* object;
#if ZEKIT_VK_USE_64_BIT_PTR_DEFINES
#  define ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(object) typedef struct object##_T* object;
#else
#  define ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(object) typedef uint64_t object;
#endif

// Dispatchable handles
ZEKIT_VK_DEFINE_DISPATCHABLE_HANDLE(VkInstance)
ZEKIT_VK_DEFINE_DISPATCHABLE_HANDLE(VkPhysicalDevice)
ZEKIT_VK_DEFINE_DISPATCHABLE_HANDLE(VkDevice)
ZEKIT_VK_DEFINE_DISPATCHABLE_HANDLE(VkQueue)
ZEKIT_VK_DEFINE_DISPATCHABLE_HANDLE(VkCommandBuffer)

// Non-dispatchable handles
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkSemaphore)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkFence)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkDeviceMemory)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkBuffer)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkBufferView)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkImage)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkImageView)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkQueryPool)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkCommandPool)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkRenderPass)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkFramebuffer)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkEvent)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkShaderModule)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkPipelineCache)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkPipeline)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkPipelineLayout)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkDescriptorSetLayout)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkSampler)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkDescriptorSet)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkDescriptorPool)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkSurfaceKHR)
ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE(VkSwapchainKHR)

#undef ZEKIT_VK_DEFINE_DISPATCHABLE_HANDLE
#undef ZEKIT_VK_DEFINE_NON_DISPATCHABLE_HANDLE

// Minimal value types used by the public context API.
// VkFormat mirrors the official 32-bit enum (the enumerators are defined by
// <vulkan/vulkan.h> when a consumer includes the official header).
using VkFormat = int32_t;
struct VkExtent2D {
    uint32_t width;
    uint32_t height;
};

#else // Official Vulkan header already included: verify ABI compatibility.

static_assert(sizeof(zekit_vk_handles_abi::DispatchHandle) == sizeof(::VkInstance),
              "VkInstance handle size mismatch");
static_assert(sizeof(zekit_vk_handles_abi::DispatchHandle) == sizeof(::VkPhysicalDevice),
              "VkPhysicalDevice handle size mismatch");
static_assert(sizeof(zekit_vk_handles_abi::DispatchHandle) == sizeof(::VkDevice),
              "VkDevice handle size mismatch");
static_assert(sizeof(zekit_vk_handles_abi::DispatchHandle) == sizeof(::VkQueue),
              "VkQueue handle size mismatch");
static_assert(sizeof(zekit_vk_handles_abi::DispatchHandle) == sizeof(::VkCommandBuffer),
              "VkCommandBuffer handle size mismatch");
static_assert(sizeof(::VkInstance) == sizeof(void*) &&
              alignof(::VkInstance) == alignof(void*),
              "dispatchable Vulkan handles must be pointers");

static_assert(sizeof(zekit_vk_handles_abi::NonDispatchHandle) == sizeof(::VkImage),
              "VkImage handle size mismatch");
static_assert(sizeof(zekit_vk_handles_abi::NonDispatchHandle) == sizeof(::VkImageView),
              "VkImageView handle size mismatch");
static_assert(sizeof(zekit_vk_handles_abi::NonDispatchHandle) == sizeof(::VkSurfaceKHR),
              "VkSurfaceKHR handle size mismatch");
static_assert(sizeof(zekit_vk_handles_abi::NonDispatchHandle) == sizeof(::VkSwapchainKHR),
              "VkSwapchainKHR handle size mismatch");
static_assert(sizeof(zekit_vk_handles_abi::NonDispatchHandle) == sizeof(::VkSemaphore),
              "VkSemaphore handle size mismatch");
static_assert(sizeof(zekit_vk_handles_abi::NonDispatchHandle) == sizeof(::VkFence),
              "VkFence handle size mismatch");
static_assert(sizeof(zekit_vk_handles_abi::NonDispatchHandle) == sizeof(::VkBuffer),
              "VkBuffer handle size mismatch");

static_assert(sizeof(zekit_vk_handles_abi::Extent2DMirror) == sizeof(::VkExtent2D),
              "VkExtent2D size mismatch");
static_assert(offsetof(zekit_vk_handles_abi::Extent2DMirror, width) ==
              offsetof(::VkExtent2D, width), "VkExtent2D::width offset mismatch");
static_assert(offsetof(zekit_vk_handles_abi::Extent2DMirror, height) ==
              offsetof(::VkExtent2D, height), "VkExtent2D::height offset mismatch");

static_assert(sizeof(::VkFormat) == sizeof(int32_t), "VkFormat width mismatch");
static_assert(static_cast<int32_t>(::VK_FORMAT_UNDEFINED) == 0,
              "VK_FORMAT_UNDEFINED value mismatch");
static_assert(static_cast<int32_t>(::VK_FORMAT_R8G8B8A8_UNORM) == 37,
              "VK_FORMAT_R8G8B8A8_UNORM value mismatch");
static_assert(static_cast<int32_t>(::VK_FORMAT_B8G8R8A8_UNORM) == 44,
              "VK_FORMAT_B8G8R8A8_UNORM value mismatch");
static_assert(sizeof(::VkResult) == sizeof(int32_t), "VkResult width mismatch");
static_assert(static_cast<int32_t>(::VK_SUCCESS) == 0, "VK_SUCCESS value mismatch");
static_assert(static_cast<int32_t>(::VK_ERROR_OUT_OF_DATE_KHR) == -1000001004,
              "VK_ERROR_OUT_OF_DATE_KHR value mismatch");

#endif // !VULKAN_H_ && !VULKAN_CORE_H_

#undef ZEKIT_VK_USE_64_BIT_PTR_DEFINES
