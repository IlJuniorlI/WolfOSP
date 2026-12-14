The Vulkan headers the Vulkan renderer (renderer_vk/) is built with:
vulkan.h, vk_platform.h and vulkan_core.h, unchanged from Vulkan-Headers
1.3.236, https://github.com/KhronosGroup/Vulkan-Headers, at commit
2826791bed6a793f164bf534cd859968f13df8a9. By The Khronos Group Inc.,
under the Apache License 2.0 (LICENSE.txt).

The renderer loads Vulkan through SDL at run time (VK_NO_PROTOTYPES):
nothing links against a Vulkan library.
