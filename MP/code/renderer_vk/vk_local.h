/*
===========================================================================

Return to Castle Wolfenstein multiplayer GPL Source Code
Copyright (C) 1999-2010 id Software LLC, a ZeniMax Media company.

This file is part of the Return to Castle Wolfenstein multiplayer GPL Source Code (RTCW MP Source Code).

RTCW MP Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

RTCW MP Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with RTCW MP Source Code.  If not, see <http://www.gnu.org/licenses/>.

In addition, the RTCW MP Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the RTCW MP Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

// vk_local.h -- the Vulkan renderer's own declarations.
//
// renderer_mp_vulkan is the opengl1 renderer built a second time with
// USE_VULKAN: its qgl* pointers lead to vkgl_* (vk_gl.c), a small OpenGL 1.x
// written on Vulkan 1.2 (vk_core.c), in place of the system's OpenGL.

#ifndef VK_LOCAL_H
#define VK_LOCAL_H

#define VK_NO_PROTOTYPES
#include "vulkan/vulkan.h"

#include "../renderer/tr_local.h"

#ifdef USE_LOCAL_HEADERS
#	include "SDL.h"
#	include "SDL_vulkan.h"
#else
#	include <SDL.h>
#	include <SDL_vulkan.h>
#endif

#include "vk_public.h"

#define VK_FRAMES_IN_FLIGHT		2
// vk.frameCount's slot
#define VK_FRAME_SLOT( n )		( (int)( ( n ) % VK_FRAMES_IN_FLIGHT ) )
#define VK_MAX_SWAPCHAIN_IMAGES	16
#define VK_RETRY_FRAMES			100		// how long memory that couldn't be had isn't asked for again

// what the shaders get from the vertex streams; the copies are tight
#define VK_POS_STRIDE		16		// vec4 rows, as tess.xyz has them
#define VK_COLOR_STRIDE		4
#define VK_TC_STRIDE		8

// the most VK_StagingAlloc is asked for: a bigger texture level goes in bands of rows
#define VK_STAGING_BAND		( 4 * 1024 * 1024 )

//
// functions, loaded through SDL's vkGetInstanceProcAddr
//
#define VK_GLOBAL_FUNCS( X ) \
	X( vkCreateInstance ) \
	X( vkEnumerateInstanceVersion )

#define VK_INSTANCE_FUNCS( X ) \
	X( vkDestroyInstance ) \
	X( vkEnumeratePhysicalDevices ) \
	X( vkGetPhysicalDeviceProperties ) \
	X( vkGetPhysicalDeviceFeatures2 ) \
	X( vkGetPhysicalDeviceMemoryProperties ) \
	X( vkGetPhysicalDeviceMemoryProperties2 ) \
	X( vkGetPhysicalDeviceQueueFamilyProperties ) \
	X( vkGetPhysicalDeviceFormatProperties ) \
	X( vkEnumerateDeviceExtensionProperties ) \
	X( vkCreateDevice ) \
	X( vkGetDeviceProcAddr ) \
	X( vkDestroySurfaceKHR ) \
	X( vkGetPhysicalDeviceSurfaceSupportKHR ) \
	X( vkGetPhysicalDeviceSurfaceCapabilitiesKHR ) \
	X( vkGetPhysicalDeviceSurfaceFormatsKHR ) \
	X( vkGetPhysicalDeviceSurfacePresentModesKHR )

#define VK_DEVICE_FUNCS( X ) \
	X( vkDestroyDevice ) \
	X( vkGetDeviceQueue ) \
	X( vkDeviceWaitIdle ) \
	X( vkQueueSubmit ) \
	X( vkCreateSwapchainKHR ) \
	X( vkDestroySwapchainKHR ) \
	X( vkGetSwapchainImagesKHR ) \
	X( vkAcquireNextImageKHR ) \
	X( vkQueuePresentKHR ) \
	X( vkCreateSemaphore ) \
	X( vkDestroySemaphore ) \
	X( vkWaitSemaphores ) \
	X( vkGetSemaphoreCounterValue ) \
	X( vkAllocateMemory ) \
	X( vkFreeMemory ) \
	X( vkMapMemory ) \
	X( vkInvalidateMappedMemoryRanges ) \
	X( vkCreateBuffer ) \
	X( vkDestroyBuffer ) \
	X( vkGetBufferMemoryRequirements ) \
	X( vkBindBufferMemory ) \
	X( vkCreateImage ) \
	X( vkDestroyImage ) \
	X( vkGetImageMemoryRequirements ) \
	X( vkBindImageMemory ) \
	X( vkCreateImageView ) \
	X( vkDestroyImageView ) \
	X( vkCreateSampler ) \
	X( vkDestroySampler ) \
	X( vkCreateRenderPass ) \
	X( vkDestroyRenderPass ) \
	X( vkCreateFramebuffer ) \
	X( vkDestroyFramebuffer ) \
	X( vkCreateShaderModule ) \
	X( vkDestroyShaderModule ) \
	X( vkCreatePipelineCache ) \
	X( vkDestroyPipelineCache ) \
	X( vkCreateGraphicsPipelines ) \
	X( vkDestroyPipeline ) \
	X( vkCreatePipelineLayout ) \
	X( vkDestroyPipelineLayout ) \
	X( vkCreateDescriptorSetLayout ) \
	X( vkDestroyDescriptorSetLayout ) \
	X( vkCreateDescriptorPool ) \
	X( vkDestroyDescriptorPool ) \
	X( vkAllocateDescriptorSets ) \
	X( vkFreeDescriptorSets ) \
	X( vkUpdateDescriptorSets ) \
	X( vkCreateCommandPool ) \
	X( vkDestroyCommandPool ) \
	X( vkAllocateCommandBuffers ) \
	X( vkBeginCommandBuffer ) \
	X( vkEndCommandBuffer ) \
	X( vkCmdBeginRenderPass ) \
	X( vkCmdEndRenderPass ) \
	X( vkCmdBindPipeline ) \
	X( vkCmdBindDescriptorSets ) \
	X( vkCmdBindVertexBuffers ) \
	X( vkCmdBindIndexBuffer ) \
	X( vkCmdDrawIndexed ) \
	X( vkCmdSetViewport ) \
	X( vkCmdSetScissor ) \
	X( vkCmdSetDepthBias ) \
	X( vkCmdSetLineWidth ) \
	X( vkCmdSetStencilCompareMask ) \
	X( vkCmdSetStencilWriteMask ) \
	X( vkCmdSetStencilReference ) \
	X( vkCmdPushConstants ) \
	X( vkCmdClearAttachments ) \
	X( vkCmdClearColorImage ) \
	X( vkCmdPipelineBarrier ) \
	X( vkCmdCopyBufferToImage ) \
	X( vkCmdCopyImageToBuffer ) \
	X( vkCmdBlitImage ) \
	X( vkCreateQueryPool ) \
	X( vkDestroyQueryPool ) \
	X( vkCmdResetQueryPool ) \
	X( vkCmdWriteTimestamp ) \
	X( vkGetQueryPoolResults )

#define VK_DECLARE_FUNC( name ) extern PFN_##name q##name;
VK_GLOBAL_FUNCS( VK_DECLARE_FUNC )
VK_INSTANCE_FUNCS( VK_DECLARE_FUNC )
VK_DEVICE_FUNCS( VK_DECLARE_FUNC )
#undef VK_DECLARE_FUNC

//
// memory
//
typedef struct {
	VkDeviceMemory	memory;
	VkDeviceSize	offset;
	VkDeviceSize	size;
	int				block;		// index in vkBlocks (vk_core.c), -1 for a memory of its own
} vkMem_t;

// a buffer in memory the CPU writes or reads
typedef struct {
	VkBuffer		buffer;		// null: none
	VkDeviceMemory	memory;
	byte			*mapped;
	VkDeviceSize	size;
	qboolean		coherent;	// else VK_InvalidateMapped before the CPU reads
} vkMapped_t;

// one the CPU writes into: vertex streams, uniforms, staging
typedef struct vkChunk_s {
	vkMapped_t		b;
	VkDeviceSize	used;
	uint64_t		busyUntil;	// timeline value the GPU is done with it at
	qboolean		toStamp;	// stream: written, staging: copied from, by commands not yet submitted
	int				pendingRefs;	// staging: texture uploads (levels, bands) not yet recorded
	int64_t			lastFrame;		// vk.frameCount when last handed out
	VkDescriptorSet	uboSet;		// stream: set 0, the uniforms in this buffer
	struct vkChunk_s *next;
} vkChunk_t;

// what waits for the GPU before it can be destroyed
typedef struct {
	uint64_t		value;		// 0: until the next submit with the frame's commands
	VkImage			image;
	VkImageView		view;
	vkMem_t			mem;
	VkDescriptorSet	set;
	VkDescriptorPool setPool;
} vkRetire_t;

typedef struct {
	VkCommandBuffer	cb;
	uint64_t		busyUntil;
} vkCmdBuf_t;

// uniforms, set 0 (std140)
typedef struct {
	float	mvp[16];
	float	modelView[16];
	float	clipPlane[4];	// eye space
	float	fogColor[4];
	float	fogParams[4];	// density, start, end, 1 / ( end - start )
} vkUniforms_t;

// push constants
typedef struct {
	float		color[4];	// the current colour, for draws without a colour array
	uint32_t	flags;
	float		alphaRef;
	float		pad[2];
} vkPush_t;

// vkPush_t.flags (glsl/gl1.vert and gl1.frag have these numbers too)
#define VKF_COLOR_ARRAY		0x0001
#define VKF_TEX0			0x0002
#define VKF_TEX1			0x0004
#define VKF_ENV0_SHIFT		4		// 2 bits: modulate, replace, decal, add
#define VKF_ENV1_SHIFT		6
#define VKF_ALPHA_SHIFT		8		// 3 bits: 0 off (GL_ALWAYS too), else GL_NEVER .. GL_GEQUAL as 1 .. 7
#define VKF_CLIP			0x0800
#define VKF_FOG				0x1000
#define VKF_FOGMODE_SHIFT	13		// 2 bits: linear, exp, exp2
#define VKF_TEX0_NOALPHA	0x10000	// the texture has no alpha: 1, whatever the image holds
#define VKF_TEX1_NOALPHA	0x20000

typedef struct {
	qboolean		glReady;		// VKGL_Init ran
	SDL_Window		*window;

	VkInstance		instance;
	VkSurfaceKHR	surface;
	VkPhysicalDevice physicalDevice;
	VkPhysicalDeviceProperties props;
	VkPhysicalDeviceMemoryProperties memProps;
	struct {
		VkDeviceSize	size;		// the driver had no room for this much
		int64_t			until;		// vk.frameCount until which that isn't asked again
	} refused[VK_MAX_MEMORY_TYPES];
	qboolean		saidCardFull;	// that textures went on in memory over the bus
	VkDevice		device;
	VkQueue			queue;
	uint32_t		queueFamily;
	qboolean		wideLines;
	qboolean		lineMode;		// polygons drawn as their edges
	qboolean		samplerAnisotropy;

	// the GPU's progress
	VkSemaphore		timeline;
	uint64_t		submitted;
	uint64_t		completed;

	// swapchain
	VkSwapchainKHR	swapchain;
	VkFormat		swapchainFormat;
	VkColorSpaceKHR	swapchainColorSpace;
	VkExtent2D		swapchainExtent;
	uint32_t		swapchainImageCount;
	VkImage			swapchainImages[VK_MAX_SWAPCHAIN_IMAGES];
	VkSemaphore		presentSemaphores[VK_MAX_SWAPCHAIN_IMAGES];
	VkSemaphore		acquireSemaphores[VK_FRAMES_IN_FLIGHT];
	qboolean		swapchainStale;

	// what the renderer draws into; presenting copies it to the swapchain
	int				width, height;
	VkFormat		colorFormat;
	VkFormat		depthFormat;
	VkImage			colorImage, depthImage;
	vkMem_t			colorMem, depthMem;
	VkImageView		colorView, depthView;
	VkRenderPass	renderPass;
	VkFramebuffer	framebuffer;

	// command buffers
	VkCommandPool	commandPool;
	vkCmdBuf_t		*cmdBufs;
	int				numCmdBufs;
	VkCommandBuffer	cmd;			// the frame's commands, recording, or NULL
	int				cmdIndex;
	VkCommandBuffer	uploadCmd;		// copies into textures, run before cmd
	int				uploadCmdIndex;
	qboolean		inRenderPass;

	uint64_t		frameValues[VK_FRAMES_IN_FLIGHT];
	int64_t			frameCount;		// frames ended (64 bits: never wraps, so frame differences hold)

	// shared pipeline objects
	VkDescriptorSetLayout uboSetLayout;
	VkDescriptorSetLayout texSetLayout;
	VkPipelineLayout pipelineLayout;
	VkShaderModule	vertModule, fragModule;
	VkPipelineCache	pipelineCache;
	VkDescriptorPool uboPool;

	// mapped buffers
	vkChunk_t		*streamChunks, *stream;
	vkChunk_t		*stagingChunks, *staging;
	VkDeviceSize	stagingTotal;
	vkMapped_t		read;			// glReadPixels
	int64_t			readLastFrame;	// vk.frameCount at the last read
	VkDeviceSize	readNoRoomSize;	// the last size there was no room for (said once)
	int64_t			readRetry;		// and vk.frameCount to try it again

	vkRetire_t		*retired;
	int				numRetired, maxRetired;

	// r_vkStats: what the line it prints each second counts
	qboolean		memoryBudget;	// VK_EXT_memory_budget: the driver's own count
	VkDeviceSize	deviceBytes;	// for images: on the card, or over the bus when it's full
	VkDeviceSize	hostBytes;		// mapped buffers
	VkQueryPool		queryPool;		// timestamps at both ends of each frame in flight
	uint64_t		timestampMask;
	qboolean		frameTimed;		// this frame's first timestamp is recorded
	qboolean		frameSplit;		// and a read-back sent its first commands early: not timed
	qboolean		slotTimed[VK_FRAMES_IN_FLIGHT];
	struct {
		uint64_t		start;		// SDL_GetPerformanceCounter, 0: not counting
		int				frames, gpuFrames, draws, submits, pipelines, reads;
		VkDeviceSize	streamBytes, uploadBytes;
		double			waitMsec, presentMsec, gpuMsec;
	} stats;
} vkstate_t;

extern vkstate_t vk;

//
// vk_core.c
//
void		VK_Check( VkResult result, const char *what );
// VK_Check for a call that makes *OUT, which a failure leaves undefined (the
// spec): cleared first, so the shutdown after the error doesn't destroy it
#define VK_CheckMade( call, out, what ) do { \
		VkResult vkCheckResult_ = ( call ); \
		if ( vkCheckResult_ != VK_SUCCESS ) { \
			Com_Memset( ( out ), 0, sizeof( *( out ) ) ); \
		} \
		VK_Check( vkCheckResult_, ( what ) ); \
	} while ( 0 )
void		VK_CreateImage( int width, int height, int levels, VkFormat format, VkImageUsageFlags usage, VkImage *image, vkMem_t *mem );
void		VK_CreateView( VkImage image, int levels, VkFormat format, VkImageAspectFlags aspect, const VkComponentMapping *swizzle,
				VkImageView *view );
VkDescriptorPool	VK_CreateSetPool( VkDescriptorType type, int sets );
void		*VK_Grow( void *list, int count, int *max, size_t size );

VkCommandBuffer VK_Cmd( void );			// the frame's command buffer, begun
VkCommandBuffer VK_UploadCmd( void );
void		VK_BeginRenderPass( void );
void		VK_EndRenderPass( void );
void		*VK_StreamAlloc( VkDeviceSize size, VkDeviceSize align, vkChunk_t **chunk, VkDeviceSize *offset );
void		*VK_StagingAlloc( VkDeviceSize size, vkChunk_t **chunk, VkDeviceSize *offset );
void		VK_SubmitAndWait( void );
void		VK_WaitSubmitted( void );
void		VK_UpdateCompleted( void );
void		VK_Retire( const vkRetire_t *r );
void		VK_ImageBarrier( VkCommandBuffer cb, VkImage image, VkImageAspectFlags aspect, int baseLevel, int levels,
				VkImageLayout from, VkImageLayout to, VkPipelineStageFlags srcStage, VkAccessFlags srcAccess,
				VkPipelineStageFlags dstStage, VkAccessFlags dstAccess );
void		VK_TargetBarrier( VkCommandBuffer cb, VkImage image, qboolean toCopy );
void		VK_HostReadBarrier( VkCommandBuffer cb, VkBuffer buffer );
qboolean	VK_EnsureReadBuffer( VkDeviceSize size );
qboolean	VK_CreateMappedBuffer( VkDeviceSize size, VkBufferUsageFlags usage, qboolean readback, vkMapped_t *m );
void		VK_DestroyMappedBuffer( vkMapped_t *m );
void		VK_InvalidateMapped( const vkMapped_t *m );
const char	*VK_DeviceVendor( void );

//
// vk_gl.c
//
void		VKGL_Init( void );
void		VKGL_Shutdown( void );
void		VKGL_DestroySetPools( void );
void		VKGL_FinalizePending( void );
void		VKGL_NewCommandBuffer( void );
void		VKGL_CopyDepthTests( void );
void		VKGL_StampDepthTests( uint64_t value );

//
// vk_spirv.c
//
extern const uint32_t vk_spirv_gl1_vert[];
extern const size_t vk_spirv_gl1_vert_size;
extern const uint32_t vk_spirv_gl1_frag[];
extern const size_t vk_spirv_gl1_frag_size;

#endif // VK_LOCAL_H
