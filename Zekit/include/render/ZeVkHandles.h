#pragma once
// Minimal Vulkan handle typedefs for the public render context headers.
//
// The public headers must not require a Vulkan SDK to compile, so only the
// opaque handle types are declared here. They match the official
// <vulkan/vulkan.h> definitions (dispatchable handles are pointers;
// non-dispatchable handles are pointers on 64-bit targets and uint64_t on
// 32-bit targets, following VK_USE_64_BIT_PTR_DEFINES).
//
// Including this header before or after <vulkan/vulkan.h> is valid: identical
// typedefs may be repeated in C++. When the official header is already
// visible, no typedefs are emitted here.

#include <cstdint>

#if !defined(VULKAN_H_) && !defined(VULKAN_CORE_H_)

// Mirror the official pointer-size test used by vulkan_core.h.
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
#undef ZEKIT_VK_USE_64_BIT_PTR_DEFINES

#endif // !VULKAN_H_ && !VULKAN_CORE_H_
