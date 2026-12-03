// Runtime loading of Vulkan via dlopen/LoadLibrary;
// avoids a link-time dependency so callers can fall back to OpenGL when Vulkan is absent.
// Declares vkXxx as global function pointers, so VK_NO_PROTOTYPES must be defined in every translation unit of the library.
// Call order: Vk::LoadLibrary() before vkCreateInstance, then Vk::LoadInstanceFunctions(instance) to fill the remaining entry points.
#pragma once

// Platform macros must be set before the first include of <vulkan/vulkan.h>.
// This header may race ZeVulkanContext.h for "first", so it carries its own #ifndef guard;
// the real guarantee comes from the -D in the build script, this is only a fallback.
#ifndef VK_NO_PROTOTYPES
#  define VK_NO_PROTOTYPES 1
#endif

// VK_USE_PLATFORM_* is deliberately not defined here: those macros pull in platform headers (Xlib None/Status/Bool, windows.h min/max) that pollute every translation unit including this one.
// Platform-specific surface creation functions are therefore not declared here;
// the single unit that uses them fetches them itself (see ZeVulkanContext::createSurface).
#include <vulkan/vulkan.h>

namespace Vk {

 /// @brief Loads the Vulkan loader (Linux: `libvulkan.so.1`;
 /// Windows: `vulkan-1.dll`) and fills in the global functions.
 /// @return false = no usable Vulkan loader; not an error, treat as "Vulkan unavailable" and take the fallback.
 /// @note Idempotent: repeated calls after success return true directly, no repeated dlopen.
	bool LoadLibrary();

 /// @brief Fills in instance / device level functions (physical device queries, command buffers, WSI...)
 /// @param instance `VkInstance` (passed as void* so this header does not drag vulkan.h into callers)
 /// @return false = a key entry point is missing; callers should treat it as "Vulkan unavailable"
 /// @note Must be called after `vkCreateInstance` succeeds; before that these entry points do not exist yet.
	bool LoadInstanceFunctions(void* instance);

 /// @brief Whether the library has loaded successfully (the sole basis for "can Vulkan be used")
	bool IsLoaded();

 /// @brief Reason for the last failure (plain text, with install suggestion); empty string if none
 /// @note The returned pointer is valid until the next `LoadLibrary()`; do not store it.
	const char* LastError();

} // namespace Vk

// Global function pointers with the same names as the functions (83 cross-platform entry points).
// Declared and defined from one list macro, so adding a function touches only this one place.
#define ZEKIT_VK_FUNCTION_LIST(X) \
	X(vkAcquireNextImageKHR)                     \
	X(vkAllocateCommandBuffers)                  \
	X(vkAllocateDescriptorSets)                  \
	X(vkAllocateMemory)                          \
	X(vkBeginCommandBuffer)                      \
	X(vkBindBufferMemory)                        \
	X(vkBindImageMemory)                         \
	X(vkCmdBeginRenderPass)                      \
	X(vkCmdBindDescriptorSets)                   \
	X(vkCmdBindIndexBuffer)                      \
	X(vkCmdBindPipeline)                         \
	X(vkCmdBindVertexBuffers)                    \
	X(vkCmdCopyBufferToImage)                    \
	X(vkCmdDrawIndexed)                          \
	X(vkCmdEndRenderPass)                        \
	X(vkCmdPipelineBarrier)                      \
	X(vkCmdPushConstants)                        \
	X(vkCmdSetScissor)                           \
	X(vkCmdSetViewport)                          \
	X(vkCreateBuffer)                            \
	X(vkCreateCommandPool)                       \
	X(vkCreateDescriptorPool)                    \
	X(vkCreateDescriptorSetLayout)               \
	X(vkCreateDevice)                            \
	X(vkCreateFence)                             \
	X(vkCreateFramebuffer)                       \
	X(vkCreateGraphicsPipelines)                 \
	X(vkCreateImage)                             \
	X(vkCreateImageView)                         \
	X(vkCreateInstance)                          \
	X(vkCreatePipelineLayout)                    \
	X(vkCreateRenderPass)                        \
	X(vkCreateSampler)                           \
	X(vkCreateSemaphore)                         \
	X(vkCreateShaderModule)                      \
	X(vkCreateSwapchainKHR)                      \
	X(vkDestroyBuffer)                           \
	X(vkDestroyCommandPool)                      \
	X(vkDestroyDescriptorPool)                   \
	X(vkDestroyDescriptorSetLayout)              \
	X(vkDestroyDevice)                           \
	X(vkDestroyFence)                            \
	X(vkDestroyFramebuffer)                      \
	X(vkDestroyImage)                            \
	X(vkDestroyImageView)                        \
	X(vkDestroyInstance)                         \
	X(vkDestroyPipeline)                         \
	X(vkDestroyPipelineLayout)                   \
	X(vkDestroyRenderPass)                       \
	X(vkDestroySampler)                          \
	X(vkDestroySemaphore)                        \
	X(vkDestroyShaderModule)                     \
	X(vkDestroySurfaceKHR)                       \
	X(vkDestroySwapchainKHR)                     \
	X(vkDeviceWaitIdle)                          \
	X(vkEndCommandBuffer)                        \
	X(vkEnumerateDeviceExtensionProperties)      \
	X(vkEnumerateInstanceLayerProperties)        \
	X(vkEnumeratePhysicalDevices)                \
	X(vkFreeCommandBuffers)                      \
	X(vkFreeDescriptorSets)                      \
	X(vkFreeMemory)                              \
	X(vkGetBufferMemoryRequirements)             \
	X(vkGetDeviceQueue)                          \
	X(vkGetImageMemoryRequirements)              \
	X(vkGetInstanceProcAddr)                     \
	X(vkGetPhysicalDeviceImageFormatProperties)  \
	X(vkGetPhysicalDeviceMemoryProperties)       \
	X(vkGetPhysicalDeviceProperties)             \
	X(vkGetPhysicalDeviceProperties2)            \
	X(vkGetPhysicalDeviceQueueFamilyProperties)  \
	X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
	X(vkGetPhysicalDeviceSurfaceFormatsKHR)      \
	X(vkGetPhysicalDeviceSurfacePresentModesKHR) \
	X(vkGetPhysicalDeviceSurfaceSupportKHR)      \
	X(vkGetSwapchainImagesKHR)                   \
	X(vkMapMemory)                               \
	X(vkQueuePresentKHR)                         \
	X(vkQueueSubmit)                             \
	X(vkResetCommandBuffer)                      \
	X(vkResetFences)                             \
	X(vkUnmapMemory)                             \
	X(vkUpdateDescriptorSets)                    \
	X(vkWaitForFences)

#define ZEKIT_VK_DECLARE(name) extern PFN_##name name;
ZEKIT_VK_FUNCTION_LIST(ZEKIT_VK_DECLARE)
#undef ZEKIT_VK_DECLARE
