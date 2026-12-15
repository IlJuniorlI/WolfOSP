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

// vk_core.c -- the Vulkan 1.2 device under the OpenGL layer: instance,
// device, swapchain, memory, command buffers and the frame's submit

#include "vk_local.h"

vkstate_t vk;

#define VK_DEFINE_FUNC( name ) PFN_##name q##name;
VK_GLOBAL_FUNCS( VK_DEFINE_FUNC )
VK_INSTANCE_FUNCS( VK_DEFINE_FUNC )
VK_DEVICE_FUNCS( VK_DEFINE_FUNC )
#undef VK_DEFINE_FUNC

static PFN_vkGetInstanceProcAddr qvkGetInstanceProcAddr;

#define VK_STREAM_CHUNK		( 4 * 1024 * 1024 )
#define VK_STAGING_CHUNK	( 16 * 1024 * 1024 )
#define VK_STAGING_CAP		( 64 * 1024 * 1024 )	// soft: waits for the GPU past it
#define VK_IDLE_FRAMES		100		// mapped buffers unused this long go back
#define VK_BLOCK_SIZE		( 64 * 1024 * 1024 )
#define VK_DEDICATED_SIZE	( 16 * 1024 * 1024 )
#define VK_MAX_BLOCKS		256

/*
==============================================================================

MEMORY

Device-local memory for images comes in blocks, handed out first fit;
large images get a memory of their own.

==============================================================================
*/

typedef struct {
	VkDeviceSize	offset, size;
} vkRange_t;

typedef struct {
	VkDeviceMemory	memory;
	uint32_t		typeIndex;
	VkDeviceSize	size;
	vkRange_t		*free;
	int				numFree, maxFree;
} vkBlock_t;

static vkBlock_t	vkBlocks[VK_MAX_BLOCKS];
static int			vkNumBlocks;

static cvar_t		*r_vkStats;

void VK_Check( VkResult result, const char *what ) {
	if ( result == VK_SUCCESS ) {
		return;
	}
	if ( result == VK_ERROR_DEVICE_LOST ) {
		ri.Error( ERR_FATAL, "Vulkan: the device was lost (%s)", what );
	}
	ri.Error( ERR_FATAL, "Vulkan: %s failed (%d)", what, (int)result );
}

static uint32_t VK_FindMemoryType( uint32_t typeBits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid ) {
	uint32_t i;

	// first without the flags to avoid, then with them
	for ( i = 0; i < vk.memProps.memoryTypeCount; i++ ) {
		VkMemoryPropertyFlags f = vk.memProps.memoryTypes[i].propertyFlags;
		if ( ( typeBits & ( 1u << i ) ) && ( f & want ) == want && !( f & avoid ) ) {
			return i;
		}
	}
	for ( i = 0; i < vk.memProps.memoryTypeCount; i++ ) {
		VkMemoryPropertyFlags f = vk.memProps.memoryTypes[i].propertyFlags;
		if ( ( typeBits & ( 1u << i ) ) && ( f & want ) == want ) {
			return i;
		}
	}
	return UINT32_MAX;
}

static void VK_BlockAddFree( vkBlock_t *b, VkDeviceSize offset, VkDeviceSize size ) {
	int i;

	if ( !size ) {
		return;
	}
	// keep the ranges sorted and merged
	for ( i = 0; i < b->numFree && b->free[i].offset < offset; i++ ) {
	}
	if ( i > 0 && b->free[i - 1].offset + b->free[i - 1].size == offset ) {
		b->free[i - 1].size += size;
		if ( i < b->numFree && b->free[i - 1].offset + b->free[i - 1].size == b->free[i].offset ) {
			b->free[i - 1].size += b->free[i].size;
			memmove( &b->free[i], &b->free[i + 1], ( b->numFree - i - 1 ) * sizeof( vkRange_t ) );
			b->numFree--;
		}
		return;
	}
	if ( i < b->numFree && offset + size == b->free[i].offset ) {
		b->free[i].offset = offset;
		b->free[i].size += size;
		return;
	}
	if ( b->numFree == b->maxFree ) {
		vkRange_t *n;
		b->maxFree = b->maxFree ? b->maxFree * 2 : 64;
		n = realloc( b->free, b->maxFree * sizeof( vkRange_t ) );
		if ( !n ) {
			ri.Error( ERR_FATAL, "Vulkan: out of memory for the free list" );
		}
		b->free = n;
	}
	memmove( &b->free[i + 1], &b->free[i], ( b->numFree - i ) * sizeof( vkRange_t ) );
	b->free[i].offset = offset;
	b->free[i].size = size;
	b->numFree++;
}

static qboolean VK_BlockAlloc( vkBlock_t *b, VkDeviceSize size, VkDeviceSize align, VkDeviceSize *out ) {
	int i;

	for ( i = 0; i < b->numFree; i++ ) {
		vkRange_t r = b->free[i];
		VkDeviceSize start = ( r.offset + align - 1 ) & ~( align - 1 );
		if ( start + size > r.offset + r.size ) {
			continue;
		}
		// take it out, give back what's before and after
		memmove( &b->free[i], &b->free[i + 1], ( b->numFree - i - 1 ) * sizeof( vkRange_t ) );
		b->numFree--;
		VK_BlockAddFree( b, r.offset, start - r.offset );
		VK_BlockAddFree( b, start + size, r.offset + r.size - start - size );
		*out = start;
		return qtrue;
	}
	return qfalse;
}

static void VK_CollectRetired( qboolean all );
static void VK_WaitValue( uint64_t value );

// retired memory given back, after the GPU's last use of it: qfalse if none was retired
static qboolean VK_GiveBackRetiredMemory( void ) {
	uint64_t last = 0;
	qboolean any = qfalse;
	int i;

	for ( i = 0; i < vk.numRetired; i++ ) {
		const vkRetire_t *r = &vk.retired[i];
		// (0: still in the commands being recorded, so not before the frame's submit)
		if ( r->mem.memory && r->value ) {
			any = qtrue;
			if ( r->value > last ) {
				last = r->value;
			}
		}
	}
	if ( !any ) {
		return qfalse;
	}
	VK_UpdateCompleted();
	if ( last > vk.completed ) {
		VK_WaitValue( last );
	}
	VK_CollectRetired( qfalse );
	return qtrue;
}

// room in a block of memory type TYPE, or (OWN, or a big one, or no new block to be
// had) a memory of its own; BLOCKS_ONLY: no new memory from the driver
static qboolean VK_AllocOfType( const VkMemoryRequirements *req, uint32_t type, qboolean own, qboolean blocksOnly,
	vkMem_t *mem ) {
	VkMemoryAllocateInfo info;
	VkDeviceMemory memory;		// (a failed vkAllocateMemory leaves its output undefined)
	int i;

	Com_Memset( mem, 0, sizeof( *mem ) );

	if ( !own && req->size < VK_DEDICATED_SIZE ) {
		for ( i = 0; i < vkNumBlocks; i++ ) {
			if ( vkBlocks[i].memory && vkBlocks[i].typeIndex == type &&
				VK_BlockAlloc( &vkBlocks[i], req->size, req->alignment, &mem->offset ) ) {
				mem->memory = vkBlocks[i].memory;
				mem->size = req->size;
				mem->block = i;
				return qtrue;
			}
		}
		for ( i = 0; i < VK_MAX_BLOCKS; i++ ) {
			if ( !vkBlocks[i].memory ) {
				break;
			}
		}
		// a block that couldn't be had isn't asked for again for a while (each failed
		// vkAllocateMemory is a call into the driver, and a card with less room left than a
		// block would fail it for each texture), until memory goes back
		if ( i < VK_MAX_BLOCKS && !blocksOnly && vk.frameCount - vk.blockFailUntil[type] >= 0 ) {
			vkBlock_t *b = &vkBlocks[i];

			Com_Memset( &info, 0, sizeof( info ) );
			info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			info.allocationSize = VK_BLOCK_SIZE;
			info.memoryTypeIndex = type;
			if ( qvkAllocateMemory( vk.device, &info, NULL, &memory ) == VK_SUCCESS ) {
				b->memory = memory;
				vk.deviceBytes += VK_BLOCK_SIZE;
				b->typeIndex = type;
				b->size = VK_BLOCK_SIZE;
				b->numFree = 0;
				VK_BlockAddFree( b, 0, VK_BLOCK_SIZE );
				if ( i >= vkNumBlocks ) {
					vkNumBlocks = i + 1;
				}
				if ( VK_BlockAlloc( b, req->size, req->alignment, &mem->offset ) ) {
					mem->memory = b->memory;
					mem->size = req->size;
					mem->block = i;
					return qtrue;
				}
			} else {
				vk.blockFailUntil[type] = vk.frameCount + 100;
			}
		}
	}

	// a memory of its own
	if ( blocksOnly ) {
		return qfalse;
	}
	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	info.allocationSize = req->size;
	info.memoryTypeIndex = type;
	if ( qvkAllocateMemory( vk.device, &info, NULL, &memory ) != VK_SUCCESS ) {
		return qfalse;
	}
	mem->memory = memory;
	vk.deviceBytes += req->size;
	mem->offset = 0;
	mem->size = req->size;
	mem->block = -1;
	return qtrue;
}

// OWN: not in a block; a buffer there could share a bufferImageGranularity
// page with an image
static qboolean VK_AllocDeviceMemory( const VkMemoryRequirements *req, qboolean own, vkMem_t *mem ) {
	uint32_t card, other;

	card = VK_FindMemoryType( req->memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT );
	if ( card == UINT32_MAX ) {
		card = VK_FindMemoryType( req->memoryTypeBits, 0, 0 );
	}
	if ( card != UINT32_MAX ) {
		// a card found full gets only room in its blocks for a while (each failed
		// vkAllocateMemory is a call into the driver), until memory goes back
		if ( VK_AllocOfType( req, card, own, vk.frameCount - vk.cardFullUntil < 0, mem ) ) {
			return qtrue;
		}
		// full: retired textures go back first, once the GPU is done with them
		if ( VK_GiveBackRetiredMemory() &&
			VK_AllocOfType( req, card, own, vk.frameCount - vk.cardFullUntil < 0, mem ) ) {
			return qtrue;
		}
		vk.cardFullUntil = vk.frameCount + 100;
	}
	// still full: memory the card reaches over the bus, slower but no end to the
	// game (a card whose memory is all its own has none)
	other = VK_FindMemoryType( req->memoryTypeBits, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT );
	if ( other == UINT32_MAX || other == card || !VK_AllocOfType( req, other, own, qfalse, mem ) ) {
		return qfalse;
	}
	if ( !vk.saidCardFull ) {
		vk.saidCardFull = qtrue;
		ri.Printf( PRINT_WARNING, "Vulkan: the card's memory is full: textures go on in slower memory over the bus\n" );
	}
	return qtrue;
}

qboolean VK_AllocImageMemory( VkImage image, vkMem_t *mem ) {
	VkMemoryRequirements req;

	qvkGetImageMemoryRequirements( vk.device, image, &req );
	if ( !VK_AllocDeviceMemory( &req, qfalse, mem ) ) {
		return qfalse;
	}
	VK_Check( qvkBindImageMemory( vk.device, image, mem->memory, mem->offset ), "vkBindImageMemory" );
	return qtrue;
}

static void VK_FreeMemory( vkMem_t *mem ) {
	if ( !mem->memory ) {
		return;
	}
	if ( mem->block < 0 ) {
		qvkFreeMemory( vk.device, mem->memory, NULL );
		vk.deviceBytes -= mem->size;
	} else {
		vkBlock_t *b = &vkBlocks[mem->block];
		VK_BlockAddFree( b, mem->offset, mem->size );
		// give an empty block back; block 0 stays for the next map's textures
		if ( b->numFree == 1 && b->free[0].size == b->size && mem->block > 0 ) {
			qvkFreeMemory( vk.device, b->memory, NULL );
			vk.deviceBytes -= b->size;
			free( b->free );
			Com_Memset( b, 0, sizeof( *b ) );
		}
	}
	Com_Memset( mem, 0, sizeof( *mem ) );
	// memory went back: a full card, and a new block, are worth asking for again
	vk.cardFullUntil = 0;
	Com_Memset( vk.blockFailUntil, 0, sizeof( vk.blockFailUntil ) );
}

static void VK_FreeAllBlocks( void ) {
	int i;

	for ( i = 0; i < vkNumBlocks; i++ ) {
		if ( vkBlocks[i].memory ) {
			qvkFreeMemory( vk.device, vkBlocks[i].memory, NULL );
		}
		free( vkBlocks[i].free );
	}
	Com_Memset( vkBlocks, 0, sizeof( vkBlocks ) );
	vkNumBlocks = 0;
	vk.deviceBytes = 0;
}

/*
==============================================================================

MAPPED BUFFERS

==============================================================================
*/

static void VK_TrimChunks( int idle );
static void VK_SubmitInternal( qboolean frame, VkSemaphore wait, VkSemaphore signal, int presentCmd );

static qboolean VK_TryMappedBuffer( VkDeviceSize size, VkBufferUsageFlags usage, qboolean readback,
	VkBuffer *buffer, VkDeviceMemory *memory, byte **mapped, qboolean *coherent ) {
	VkBufferCreateInfo binfo;
	VkMemoryRequirements req;
	VkMemoryAllocateInfo minfo;
	VkBuffer b;
	VkDeviceMemory m;
	uint32_t type;
	void *p;

	Com_Memset( &binfo, 0, sizeof( binfo ) );
	binfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	binfo.size = size;
	binfo.usage = usage;
	binfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	if ( qvkCreateBuffer( vk.device, &binfo, NULL, &b ) != VK_SUCCESS ) {
		return qfalse;
	}
	qvkGetBufferMemoryRequirements( vk.device, b, &req );

	if ( readback ) {
		type = VK_FindMemoryType( req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 0 );
		if ( type == UINT32_MAX ) {
			type = VK_FindMemoryType( req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, 0 );
		}
	} else {
		type = VK_FindMemoryType( req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0 );
	}
	if ( type == UINT32_MAX ) {
		qvkDestroyBuffer( vk.device, b, NULL );
		return qfalse;
	}

	Com_Memset( &minfo, 0, sizeof( minfo ) );
	minfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	minfo.allocationSize = req.size;
	minfo.memoryTypeIndex = type;
	if ( qvkAllocateMemory( vk.device, &minfo, NULL, &m ) != VK_SUCCESS ) {
		qvkDestroyBuffer( vk.device, b, NULL );
		return qfalse;
	}
	if ( qvkBindBufferMemory( vk.device, b, m, 0 ) != VK_SUCCESS ||
		qvkMapMemory( vk.device, m, 0, VK_WHOLE_SIZE, 0, &p ) != VK_SUCCESS ) {
		// the 32-bit client can be short of address space for the map
		qvkDestroyBuffer( vk.device, b, NULL );
		qvkFreeMemory( vk.device, m, NULL );
		return qfalse;
	}
	*buffer = b;
	*memory = m;
	*mapped = p;
	vk.hostBytes += size;
	if ( coherent ) {
		*coherent = ( vk.memProps.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT ) != 0;
	}
	return qtrue;
}

// a buffer the CPU writes or reads; qfalse (BUFFER and MEMORY null) when
// there's no room for one (the 32-bit client short of address space) after
// the texture copies waiting for the card were sent (but the one being
// uploaded's) and the staging and stream chunks the card is done with (but
// the stream being filled) and the read buffer went back: so not between a
// read's copy and its wait, nor from VK_SubmitInternal
qboolean VK_CreateMappedBuffer( VkDeviceSize size, VkBufferUsageFlags usage, qboolean readback,
	VkBuffer *buffer, VkDeviceMemory *memory, byte **mapped, qboolean *coherent ) {
	*buffer = VK_NULL_HANDLE;
	*memory = VK_NULL_HANDLE;
	if ( VK_TryMappedBuffer( size, usage, readback, buffer, memory, mapped, coherent ) ) {
		return qtrue;
	}
	// staging holding copies not yet sent goes back only once they are
	VKGL_FinalizeOtherPending();
	VK_SubmitInternal( qfalse, VK_NULL_HANDLE, VK_NULL_HANDLE, -1 );
	VK_WaitSubmitted();
	VK_TrimChunks( -1 );
	return VK_TryMappedBuffer( size, usage, readback, buffer, memory, mapped, coherent );
}

// the GPU must be done with it
void VK_DestroyMappedBuffer( VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize size ) {
	qvkDestroyBuffer( vk.device, buffer, NULL );
	qvkFreeMemory( vk.device, memory, NULL );
	vk.hostBytes -= size;
}

// takes C out of LIST and gives its memory back; the GPU must be done with it
static void VK_DestroyChunk( vkChunk_t **list, vkChunk_t *c ) {
	vkChunk_t **p;

	for ( p = list; *p; p = &( *p )->next ) {
		if ( *p == c ) {
			*p = c->next;
			break;
		}
	}
	if ( c->uboSet ) {
		qvkFreeDescriptorSets( vk.device, vk.uboPool, 1, &c->uboSet );
	}
	qvkDestroyBuffer( vk.device, c->buffer, NULL );
	qvkFreeMemory( vk.device, c->memory, NULL );
	vk.hostBytes -= c->size;
	free( c );
}

static void VK_DestroyChunks( vkChunk_t **list ) {
	while ( *list ) {
		VK_DestroyChunk( list, *list );
	}
}

static qboolean VK_ChunkFree( const vkChunk_t *c ) {
	return !c->toStamp && !c->pendingRefs && c->busyUntil <= vk.completed;
}

// a mapped chunk of SIZE in LIST; NULL when there's no room for one
static vkChunk_t *VK_TryNewChunk( vkChunk_t **list, VkDeviceSize size, VkBufferUsageFlags usage ) {
	vkChunk_t *c = calloc( 1, sizeof( *c ) );

	if ( !c ) {
		ri.Error( ERR_FATAL, "Vulkan: out of memory for a buffer" );
	}
	if ( !VK_CreateMappedBuffer( size, usage, qfalse, &c->buffer, &c->memory, &c->mapped, NULL ) ) {
		free( c );
		return NULL;
	}
	c->size = size;
	c->next = *list;
	*list = c;
	return c;
}

static vkChunk_t *VK_NewChunk( vkChunk_t **list, VkDeviceSize size, VkBufferUsageFlags usage ) {
	vkChunk_t *c = VK_TryNewChunk( list, size, usage );

	if ( !c ) {
		ri.Error( ERR_FATAL, "Vulkan: couldn't make a mapped buffer of %u KB", (unsigned)( size / 1024 ) );
	}
	return c;
}

// vertex data, indexes and uniforms for the frame's commands
void *VK_StreamAlloc( VkDeviceSize size, VkDeviceSize align, vkChunk_t **chunk, VkDeviceSize *offset ) {
	vkChunk_t *c = vk.stream;
	VkDeviceSize start;

	if ( c ) {
		start = ( c->used + align - 1 ) & ~( align - 1 );
		if ( start + size <= c->size ) {
			goto found;
		}
	}

	VK_UpdateCompleted();
	for ( c = vk.streamChunks; c; c = c->next ) {
		// (the chunk in use too: it is free once the card is done with it)
		if ( c->size >= size && VK_ChunkFree( c ) ) {
			break;
		}
	}
	if ( !c ) {
		VkDeviceSize s = VK_STREAM_CHUNK;
		VkDescriptorSetAllocateInfo ainfo;
		VkDescriptorBufferInfo binfo;
		VkWriteDescriptorSet w;

		while ( s < size ) {
			s *= 2;
		}
		c = VK_NewChunk( &vk.streamChunks, s, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
			VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT );

		// its uniforms, set 0
		Com_Memset( &ainfo, 0, sizeof( ainfo ) );
		ainfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		ainfo.descriptorPool = vk.uboPool;
		ainfo.descriptorSetCount = 1;
		ainfo.pSetLayouts = &vk.uboSetLayout;
		VK_CheckMade( qvkAllocateDescriptorSets( vk.device, &ainfo, &c->uboSet ), &c->uboSet, "vkAllocateDescriptorSets (uniforms)" );

		binfo.buffer = c->buffer;
		binfo.offset = 0;
		binfo.range = sizeof( vkUniforms_t );
		Com_Memset( &w, 0, sizeof( w ) );
		w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
		w.dstSet = c->uboSet;
		w.dstBinding = 0;
		w.descriptorCount = 1;
		w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
		w.pBufferInfo = &binfo;
		qvkUpdateDescriptorSets( vk.device, 1, &w, 0, NULL );
	}
	c->used = 0;
	vk.stream = c;
	start = 0;

found:
	c->used = start + size;
	c->toStamp = qtrue;
	c->lastFrame = vk.frameCount;
	vk.stats.streamBytes += size;
	*chunk = c;
	*offset = start;
	return c->mapped + start;
}

static void VK_FreeStagingChunk( vkChunk_t *c ) {
	if ( c == vk.staging ) {
		vk.staging = NULL;
	}
	vk.stagingTotal -= c->size;
	VK_DestroyChunk( &vk.stagingChunks, c );
}

// texture data on its way to the GPU; the copies go in vk.uploadCmd
void *VK_StagingAlloc( VkDeviceSize size, vkChunk_t **chunk, VkDeviceSize *offset ) {
	vkChunk_t *c = vk.staging;
	VkDeviceSize start, align = 16, s = VK_STAGING_CHUNK;
	qboolean finalized = qfalse, noRoom = qfalse;

	while ( s < size ) {	// (a guard: vk_gl.c asks for VKGL_BAND_BYTES at most)
		s *= 2;
	}

	if ( c ) {
		start = ( c->used + align - 1 ) & ~( align - 1 );
		if ( start + size <= c->size ) {
			goto found;
		}
	}

	VK_UpdateCompleted();
	for ( ;; ) {
		uint64_t oldest = 0;

		for ( c = vk.stagingChunks; c; c = c->next ) {
			if ( c->size >= size && VK_ChunkFree( c ) ) {
				break;
			}
		}
		if ( c ) {
			break;
		}
		if ( !noRoom && vk.stagingTotal + s <= VK_STAGING_CAP ) {
			if ( ( c = VK_TryNewChunk( &vk.stagingChunks, s, VK_BUFFER_USAGE_TRANSFER_SRC_BIT ) ) != NULL ) {
				vk.stagingTotal += s;
				break;
			}
			noRoom = qtrue;		// the 32-bit client short of address space
		}
		// past the cap, or no room for another chunk: the copies of every
		// other texture waiting for them (not the one being uploaded, its
		// levels may not all be here yet), sent, and a wait for the oldest
		// busy chunk, to use it
		if ( !finalized ) {
			VKGL_FinalizeOtherPending();
			finalized = qtrue;
		}
		VK_SubmitInternal( qfalse, VK_NULL_HANDLE, VK_NULL_HANDLE, -1 );
		for ( c = vk.stagingChunks; c; c = c->next ) {
			if ( !c->toStamp && !c->pendingRefs && c->busyUntil > vk.completed && ( !oldest || c->busyUntil < oldest ) ) {
				oldest = c->busyUntil;
			}
		}
		if ( !oldest ) {
			// nothing to wait for: past the cap, with a smaller chunk where
			// a whole one has no room
			c = NULL;
			break;
		}
		VK_WaitValue( oldest );
	}
	if ( !c ) {
		if ( noRoom || !( c = VK_TryNewChunk( &vk.stagingChunks, s, VK_BUFFER_USAGE_TRANSFER_SRC_BIT ) ) ) {
			c = VK_NewChunk( &vk.stagingChunks, size <= s / 4 ? s / 4 : size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT );
		}
		vk.stagingTotal += c->size;
	}
	c->used = 0;
	vk.staging = c;
	start = 0;

found:
	c->used = start + size;
	c->lastFrame = vk.frameCount;
	vk.stats.uploadBytes += size;
	*chunk = c;
	*offset = start;
	return c->mapped + start;
}

// the last read waited for the GPU
static void VK_FreeReadBuffer( void ) {
	if ( vk.readBuffer ) {
		VK_DestroyMappedBuffer( vk.readBuffer, vk.readMemory, vk.readSize );
		vk.readBuffer = VK_NULL_HANDLE;
		vk.readMemory = VK_NULL_HANDLE;
		vk.readSize = 0;
	}
}

// qfalse when there's no room for it (a screenshot at a big size in the 32-bit client)
qboolean VK_EnsureReadBuffer( VkDeviceSize size ) {
	vk.readLastFrame = vk.frameCount;
	if ( vk.readBuffer && vk.readSize >= size ) {
		return qtrue;
	}
	size = ( size + 0xFFFF ) & ~(VkDeviceSize)0xFFFF;
	// no room for this size lately: not tried again for 100 frames (cl_avi
	// reads every frame), and the buffer there is kept for smaller reads
	if ( vk.frameCount - vk.readRetry < 0 && size >= vk.readNoRoomSize ) {
		return qfalse;
	}
	VK_FreeReadBuffer();
	if ( !VK_CreateMappedBuffer( size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, qtrue,
		&vk.readBuffer, &vk.readMemory, &vk.readMapped, &vk.readCoherent ) ) {
		vk.readRetry = vk.frameCount + 100;
		// said once for a size
		if ( vk.readNoRoomSize != size ) {
			vk.readNoRoomSize = size;
			ri.Printf( PRINT_WARNING, "Vulkan: no room for a read-back buffer of %u KB\n", (unsigned)( size / 1024 ) );
		}
		return qfalse;
	}
	vk.readSize = size;
	return qtrue;
}

/*
==============================================================================

COMMAND BUFFERS AND SUBMITS

==============================================================================
*/

void VK_UpdateCompleted( void ) {
	uint64_t value;

	if ( qvkGetSemaphoreCounterValue( vk.device, vk.timeline, &value ) == VK_SUCCESS && value > vk.completed ) {
		vk.completed = value;
	}
}

// milliseconds since a performance counter value
static double VK_Msec( uint64_t since ) {
	return ( SDL_GetPerformanceCounter() - since ) * 1000.0 / (double)SDL_GetPerformanceFrequency();
}

static void VK_WaitValue( uint64_t value ) {
	VkSemaphoreWaitInfo wait;
	uint64_t start;

	if ( value <= vk.completed ) {
		return;
	}
	start = SDL_GetPerformanceCounter();
	Com_Memset( &wait, 0, sizeof( wait ) );
	wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
	wait.semaphoreCount = 1;
	wait.pSemaphores = &vk.timeline;
	wait.pValues = &value;
	VK_Check( qvkWaitSemaphores( vk.device, &wait, UINT64_MAX ), "vkWaitSemaphores" );
	VK_UpdateCompleted();
	vk.stats.waitMsec += VK_Msec( start );
}

// glFinish: what was sent is done
void VK_WaitSubmitted( void ) {
	VK_WaitValue( vk.submitted );
}

static int VK_GetCmdBuf( void ) {
	VkCommandBufferAllocateInfo info;
	VkCommandBufferBeginInfo begin;
	vkCmdBuf_t *n;
	int i;

	VK_UpdateCompleted();
	for ( i = 0; i < vk.numCmdBufs; i++ ) {
		if ( vk.cmdBufs[i].busyUntil != UINT64_MAX && vk.cmdBufs[i].busyUntil <= vk.completed ) {
			break;
		}
	}
	if ( i == vk.numCmdBufs ) {
		n = realloc( vk.cmdBufs, ( vk.numCmdBufs + 1 ) * sizeof( *n ) );
		if ( !n ) {
			ri.Error( ERR_FATAL, "Vulkan: out of memory for command buffers" );
		}
		vk.cmdBufs = n;
		Com_Memset( &info, 0, sizeof( info ) );
		info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		info.commandPool = vk.commandPool;
		info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		info.commandBufferCount = 1;
		VK_CheckMade( qvkAllocateCommandBuffers( vk.device, &info, &vk.cmdBufs[i].cb ), &vk.cmdBufs[i].cb, "vkAllocateCommandBuffers" );
		vk.numCmdBufs++;
	}
	vk.cmdBufs[i].busyUntil = UINT64_MAX;	// recording

	Com_Memset( &begin, 0, sizeof( begin ) );
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	VK_Check( qvkBeginCommandBuffer( vk.cmdBufs[i].cb, &begin ), "vkBeginCommandBuffer" );
	return i;
}

VkCommandBuffer VK_Cmd( void ) {
	if ( !vk.cmd ) {
		vk.cmdIndex = VK_GetCmdBuf();
		vk.cmd = vk.cmdBufs[vk.cmdIndex].cb;
		vk.cmdSerial++;
		VKGL_NewCommandBuffer();

		// r_vkStats: the GPU's time for the frame starts with its first commands
		// (its texture copies, in the upload commands that go before, aren't in it)
		if ( !vk.frameTimed && vk.queryPool && r_vkStats && r_vkStats->integer ) {
			int slot = VK_FRAME_SLOT( vk.frameCount );
			qvkCmdResetQueryPool( vk.cmd, vk.queryPool, slot * 2, 2 );
			qvkCmdWriteTimestamp( vk.cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, vk.queryPool, slot * 2 );
			vk.frameTimed = qtrue;
		}
	}
	return vk.cmd;
}

VkCommandBuffer VK_UploadCmd( void ) {
	if ( !vk.uploadCmd ) {
		vk.uploadCmdIndex = VK_GetCmdBuf();
		vk.uploadCmd = vk.cmdBufs[vk.uploadCmdIndex].cb;
	}
	return vk.uploadCmd;
}

void VK_ImageBarrier( VkCommandBuffer cb, VkImage image, VkImageAspectFlags aspect, int baseLevel, int levels,
	VkImageLayout from, VkImageLayout to, VkPipelineStageFlags srcStage, VkAccessFlags srcAccess,
	VkPipelineStageFlags dstStage, VkAccessFlags dstAccess ) {
	VkImageMemoryBarrier b;

	Com_Memset( &b, 0, sizeof( b ) );
	b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	b.srcAccessMask = srcAccess;
	b.dstAccessMask = dstAccess;
	b.oldLayout = from;
	b.newLayout = to;
	b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.image = image;
	b.subresourceRange.aspectMask = aspect;
	b.subresourceRange.baseMipLevel = baseLevel;
	b.subresourceRange.levelCount = levels;
	b.subresourceRange.baseArrayLayer = 0;
	b.subresourceRange.layerCount = 1;
	qvkCmdPipelineBarrier( cb, srcStage, dstStage, 0, 0, NULL, 0, NULL, 1, &b );
}

void VK_BeginRenderPass( void ) {
	VkRenderPassBeginInfo info;
	VkCommandBuffer cb;

	if ( vk.inRenderPass ) {
		return;
	}
	// depth tests queued since the last draw read the depth as it is now
	VKGL_CopyDepthTests();
	cb = VK_Cmd();
	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	info.renderPass = vk.renderPass;
	info.framebuffer = vk.framebuffer;
	info.renderArea.extent.width = vk.width;
	info.renderArea.extent.height = vk.height;
	qvkCmdBeginRenderPass( cb, &info, VK_SUBPASS_CONTENTS_INLINE );
	vk.inRenderPass = qtrue;
}

void VK_EndRenderPass( void ) {
	if ( !vk.inRenderPass ) {
		return;
	}
	qvkCmdEndRenderPass( vk.cmd );
	vk.inRenderPass = qfalse;
}

void VK_Retire( const vkRetire_t *r ) {
	if ( vk.numRetired == vk.maxRetired ) {
		vkRetire_t *n;
		vk.maxRetired = vk.maxRetired ? vk.maxRetired * 2 : 256;
		n = realloc( vk.retired, vk.maxRetired * sizeof( *n ) );
		if ( !n ) {
			ri.Error( ERR_FATAL, "Vulkan: out of memory for the retire list" );
		}
		vk.retired = n;
	}
	// with commands recording, the next frame submit stamps it (they may
	// still use it); with none, what was sent is all that can
	vk.retired[vk.numRetired] = *r;
	vk.retired[vk.numRetired].value = ( vk.cmd || vk.uploadCmd ) ? 0 : vk.submitted;
	vk.numRetired++;
}

static void VK_DestroyRetired( vkRetire_t *r ) {
	if ( r->set ) {
		qvkFreeDescriptorSets( vk.device, r->setPool, 1, &r->set );
	}
	if ( r->view ) {
		qvkDestroyImageView( vk.device, r->view, NULL );
	}
	if ( r->image ) {
		qvkDestroyImage( vk.device, r->image, NULL );
	}
	VK_FreeMemory( &r->mem );
}

static void VK_CollectRetired( qboolean all ) {
	int i, j;

	VK_UpdateCompleted();
	for ( i = j = 0; i < vk.numRetired; i++ ) {
		vkRetire_t *r = &vk.retired[i];
		if ( all || ( r->value && r->value <= vk.completed ) ) {
			VK_DestroyRetired( r );
		} else {
			vk.retired[j++] = *r;
		}
	}
	vk.numRetired = j;
}

// send what's recorded: the texture copies, and with FRAME every texture's
// waiting copies and the frame's commands too (ending its render pass); the
// next draw begins new ones.
// PRESENTCMD (a recorded and ended command buffer, or -1) goes last; all of
// the submit waits for WAIT (the window image), so VK_EndFrame sends the rest
// first and only the present copy waits
static void VK_SubmitInternal( qboolean frame, VkSemaphore wait, VkSemaphore signal, int presentCmd ) {
	VkCommandBuffer cbs[3];
	int indexes[3];
	uint32_t numCbs = 0;
	VkSubmitInfo info;
	VkTimelineSemaphoreSubmitInfo tinfo;
	VkSemaphore signals[2];
	uint64_t signalValues[2], waitValue = 0, value;
	VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
	vkChunk_t *c;
	qboolean frameCmd = qfalse;
	int i;

	// every texture with data waiting gets its copies now
	if ( frame ) {
		VKGL_FinalizePendingTextures();
	}

	if ( vk.uploadCmd ) {
		VK_Check( qvkEndCommandBuffer( vk.uploadCmd ), "vkEndCommandBuffer (uploads)" );
		indexes[numCbs] = vk.uploadCmdIndex;
		cbs[numCbs++] = vk.uploadCmd;
		vk.uploadCmd = VK_NULL_HANDLE;
	}
	if ( frame && vk.cmd ) {
		VKGL_CopyDepthTests();
		VK_EndRenderPass();
		VK_Check( qvkEndCommandBuffer( vk.cmd ), "vkEndCommandBuffer" );
		frameCmd = qtrue;
		indexes[numCbs] = vk.cmdIndex;
		cbs[numCbs++] = vk.cmd;
		vk.cmd = VK_NULL_HANDLE;
	}
	if ( presentCmd >= 0 ) {
		indexes[numCbs] = presentCmd;
		cbs[numCbs++] = vk.cmdBufs[presentCmd].cb;
	}
	if ( !numCbs && !wait && !signal ) {
		return;
	}

	value = vk.submitted + 1;
	signals[0] = vk.timeline;
	signalValues[0] = value;
	signals[1] = signal;
	signalValues[1] = 0;

	Com_Memset( &tinfo, 0, sizeof( tinfo ) );
	tinfo.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
	tinfo.waitSemaphoreValueCount = wait ? 1 : 0;
	tinfo.pWaitSemaphoreValues = &waitValue;
	tinfo.signalSemaphoreValueCount = signal ? 2 : 1;
	tinfo.pSignalSemaphoreValues = signalValues;

	// WAIT: the window image's acquire, for the present copy alone (VK_EndFrame
	// sends the frame before it); the signals come after everything before
	// them on the queue
	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	info.pNext = &tinfo;
	info.waitSemaphoreCount = wait ? 1 : 0;
	info.pWaitSemaphores = &wait;
	info.pWaitDstStageMask = &waitStage;
	info.commandBufferCount = numCbs;
	info.pCommandBuffers = cbs;
	info.signalSemaphoreCount = signal ? 2 : 1;
	info.pSignalSemaphores = signals;
	VK_Check( qvkQueueSubmit( vk.queue, 1, &info, VK_NULL_HANDLE ), "vkQueueSubmit" );
	vk.submitted = value;
	vk.stats.submits++;

	for ( i = 0; i < (int)numCbs; i++ ) {
		vk.cmdBufs[indexes[i]].busyUntil = value;
	}
	if ( frameCmd ) {
		VKGL_StampDepthTests( value );
	}
	for ( c = vk.stagingChunks; c; c = c->next ) {
		if ( c->toStamp ) {
			c->busyUntil = value;
			c->toStamp = qfalse;
		}
	}
	if ( frame ) {
		for ( c = vk.streamChunks; c; c = c->next ) {
			if ( c->toStamp ) {
				c->busyUntil = value;
				c->toStamp = qfalse;
			}
		}
		for ( i = 0; i < vk.numRetired; i++ ) {
			if ( !vk.retired[i].value ) {
				vk.retired[i].value = value;
			}
		}
	}
}

// for glReadPixels: everything recorded is done when this returns
void VK_SubmitAndWait( void ) {
	vk.frameSplit |= vk.frameTimed;
	VK_SubmitInternal( qtrue, VK_NULL_HANDLE, VK_NULL_HANDLE, -1 );
	VK_WaitValue( vk.submitted );
}

/*
==============================================================================

INSTANCE AND DEVICE

==============================================================================
*/

// the loader's entry points: SDL has the library loaded, for VK_Probe or for
// the window made with SDL_WINDOW_VULKAN, which unloads it with itself
static qboolean VK_LoadGlobals( char *reason, int reasonSize ) {
	qvkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr();
	if ( !qvkGetInstanceProcAddr ) {
		Com_sprintf( reason, reasonSize, "no vkGetInstanceProcAddr (%s)", SDL_GetError() );
		return qfalse;
	}
#define VK_LOAD_GLOBAL( name ) q##name = (PFN_##name)qvkGetInstanceProcAddr( VK_NULL_HANDLE, #name );
	VK_GLOBAL_FUNCS( VK_LOAD_GLOBAL )
#undef VK_LOAD_GLOBAL
	if ( !qvkCreateInstance ) {
		Com_sprintf( reason, reasonSize, "the Vulkan loader has no vkCreateInstance" );
		return qfalse;
	}
	return qtrue;
}

static qboolean VK_CreateInstance( SDL_Window *window, char *reason, int reasonSize ) {
	VkApplicationInfo app;
	VkInstanceCreateInfo info;
	const char *exts[16];
	unsigned int numExts = ARRAY_LEN( exts );
	uint32_t version = VK_API_VERSION_1_0;
	VkResult res;

	if ( qvkEnumerateInstanceVersion ) {
		qvkEnumerateInstanceVersion( &version );
	}
	if ( version < VK_API_VERSION_1_2 ) {
		Com_sprintf( reason, reasonSize, "the Vulkan loader has Vulkan %d.%d, 1.2 is needed",
			VK_VERSION_MAJOR( version ), VK_VERSION_MINOR( version ) );
		return qfalse;
	}

	if ( !SDL_Vulkan_GetInstanceExtensions( window, &numExts, exts ) ) {
		Com_sprintf( reason, reasonSize, "SDL_Vulkan_GetInstanceExtensions: %s", SDL_GetError() );
		return qfalse;
	}

	Com_Memset( &app, 0, sizeof( app ) );
	app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	app.pApplicationName = CLIENT_WINDOW_TITLE;
	app.applicationVersion = 1;
	app.pEngineName = "WolfOSP";
	app.engineVersion = 1;
	app.apiVersion = VK_API_VERSION_1_2;

	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	info.pApplicationInfo = &app;
	info.enabledExtensionCount = numExts;
	info.ppEnabledExtensionNames = exts;

	res = qvkCreateInstance( &info, NULL, &vk.instance );
	if ( res != VK_SUCCESS ) {
		vk.instance = VK_NULL_HANDLE;		// (not defined after a failure)
		Com_sprintf( reason, reasonSize, "vkCreateInstance failed (%d)", (int)res );
		return qfalse;
	}

#define VK_LOAD_INSTANCE( name ) q##name = (PFN_##name)qvkGetInstanceProcAddr( vk.instance, #name );
	VK_INSTANCE_FUNCS( VK_LOAD_INSTANCE )
#undef VK_LOAD_INSTANCE
	if ( !qvkEnumeratePhysicalDevices || !qvkGetPhysicalDeviceFeatures2 || !qvkCreateDevice || !qvkDestroyInstance ) {
		Com_sprintf( reason, reasonSize, "the Vulkan instance lacks core functions" );
		if ( qvkDestroyInstance ) {
			qvkDestroyInstance( vk.instance, NULL );
		}
		vk.instance = VK_NULL_HANDLE;
		return qfalse;
	}
	return qtrue;
}

static qboolean VK_HasDeviceExtension( VkPhysicalDevice pd, const char *name ) {
	VkExtensionProperties *props;
	uint32_t n = 0, i;
	qboolean found = qfalse;

	if ( qvkEnumerateDeviceExtensionProperties( pd, NULL, &n, NULL ) != VK_SUCCESS || !n ) {
		return qfalse;
	}
	props = malloc( n * sizeof( *props ) );
	if ( !props ) {
		return qfalse;
	}
	if ( qvkEnumerateDeviceExtensionProperties( pd, NULL, &n, props ) == VK_SUCCESS ) {
		for ( i = 0; i < n; i++ ) {
			if ( !strcmp( props[i].extensionName, name ) ) {
				found = qtrue;
				break;
			}
		}
	}
	free( props );
	return found;
}

// can this device run the renderer? with a surface, it must present to it
static qboolean VK_DeviceUsable( VkPhysicalDevice pd, VkSurfaceKHR surface, uint32_t *family, char *why, int whySize ) {
	VkPhysicalDeviceProperties props;
	VkPhysicalDeviceFeatures2 f2;
	VkPhysicalDeviceVulkan12Features f12;
	VkQueueFamilyProperties qprops[32];
	VkSurfaceCapabilitiesKHR caps;
	uint32_t n = ARRAY_LEN( qprops ), i;

	qvkGetPhysicalDeviceProperties( pd, &props );
	if ( props.apiVersion < VK_API_VERSION_1_2 ) {
		Com_sprintf( why, whySize, "%s has Vulkan %d.%d, 1.2 is needed", props.deviceName,
			VK_VERSION_MAJOR( props.apiVersion ), VK_VERSION_MINOR( props.apiVersion ) );
		return qfalse;
	}

	Com_Memset( &f12, 0, sizeof( f12 ) );
	f12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
	Com_Memset( &f2, 0, sizeof( f2 ) );
	f2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
	f2.pNext = &f12;
	qvkGetPhysicalDeviceFeatures2( pd, &f2 );
	if ( !f12.timelineSemaphore || !f2.features.shaderClipDistance ) {
		Com_sprintf( why, whySize, "%s lacks timeline semaphores or clip distances", props.deviceName );
		return qfalse;
	}
	if ( !VK_HasDeviceExtension( pd, VK_KHR_SWAPCHAIN_EXTENSION_NAME ) ) {
		Com_sprintf( why, whySize, "%s can't present (no %s)", props.deviceName, VK_KHR_SWAPCHAIN_EXTENSION_NAME );
		return qfalse;
	}

	qvkGetPhysicalDeviceQueueFamilyProperties( pd, &n, qprops );
	for ( i = 0; i < n; i++ ) {
		VkBool32 present = VK_FALSE;
		if ( ( qprops[i].queueFlags & VK_QUEUE_GRAPHICS_BIT ) &&
			qvkGetPhysicalDeviceSurfaceSupportKHR( pd, i, surface, &present ) == VK_SUCCESS && present ) {
			break;
		}
	}
	if ( i == n ) {
		Com_sprintf( why, whySize, "%s has no queue that draws and shows it in the window", props.deviceName );
		return qfalse;
	}

	// (the window's capabilities may be asked only of a device that can show it)
	if ( qvkGetPhysicalDeviceSurfaceCapabilitiesKHR( pd, surface, &caps ) != VK_SUCCESS ||
		!( caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT ) ) {
		Com_sprintf( why, whySize, "%s can't copy a picture to the window", props.deviceName );
		return qfalse;
	}
	*family = i;
	return qtrue;
}

static int VK_DeviceRank( VkPhysicalDevice pd ) {
	VkPhysicalDeviceProperties props;

	qvkGetPhysicalDeviceProperties( pd, &props );
	switch ( props.deviceType ) {
		case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:		return 4;
		case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:	return 3;
		case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:		return 2;
		case VK_PHYSICAL_DEVICE_TYPE_CPU:				return 1;
		default:										return 0;
	}
}

// pick a device; r_vkDevice > 0 chooses the n-th usable one. LIST: the console
// lists them (VK_Init, not VK_Probe)
static qboolean VK_PickDevice( VkSurfaceKHR surface, qboolean list, VkPhysicalDevice *out, uint32_t *family,
	char *reason, int reasonSize ) {
	VkPhysicalDevice devices[16];
	VkPhysicalDeviceProperties props;
	uint32_t n = ARRAY_LEN( devices ), i, f;
	int best = -1, bestRank = -1, chosen = -1, usable = 0, cpuIndex = 0, want;
	uint32_t bestFamily = 0, chosenFamily = 0;
	char why[256], cpu[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE] = "";
	cvar_t *r_vkDevice = ri.Cvar_Get( "r_vkDevice", "0", CVAR_ARCHIVE | CVAR_LATCH );
	// as for OpenGL: not the CPU's drawing (lavapipe), unless asked for
	cvar_t *r_allowSoftwareGL = ri.Cvar_Get( "r_allowSoftwareGL", "0", CVAR_LATCH );

	if ( qvkEnumeratePhysicalDevices( vk.instance, &n, devices ) < 0 || !n ) {
		Com_sprintf( reason, reasonSize, "no Vulkan device" );
		return qfalse;
	}
	want = r_vkDevice->integer;
	reason[0] = '\0';

	for ( i = 0; i < n; i++ ) {
		if ( !VK_DeviceUsable( devices[i], surface, &f, why, sizeof( why ) ) ) {
			if ( !reason[0] ) {
				Q_strncpyz( reason, why, reasonSize );
			}
			continue;
		}
		usable++;
		if ( list ) {
			qvkGetPhysicalDeviceProperties( devices[i], &props );
			ri.Printf( PRINT_ALL, "r_vkDevice %d: %s\n", usable, props.deviceName );
		}
		if ( usable == want ) {
			chosen = i;
			chosenFamily = f;
		}
		if ( VK_DeviceRank( devices[i] ) == 1 && !r_allowSoftwareGL->integer ) {
			qvkGetPhysicalDeviceProperties( devices[i], &props );
			Q_strncpyz( cpu, props.deviceName, sizeof( cpu ) );
			cpuIndex = usable;		// its r_vkDevice: the probe lists no devices
			continue;
		}
		if ( VK_DeviceRank( devices[i] ) > bestRank ) {
			bestRank = VK_DeviceRank( devices[i] );
			best = i;
			bestFamily = f;
		}
	}
	if ( best < 0 && chosen < 0 ) {
		if ( cpu[0] ) {
			// and why another device can't be used, if there is one
			Q_strncpyz( why, reason, sizeof( why ) );
			Com_sprintf( reason, reasonSize, "the only usable Vulkan device draws on the CPU (%s): "
				"r_allowSoftwareGL 1 or r_vkDevice %d uses it%s%s", cpu, cpuIndex, why[0] ? "; " : "", why );
		} else if ( !reason[0] ) {
			Com_sprintf( reason, reasonSize, "no usable Vulkan device" );
		}
		return qfalse;
	}
	if ( want > 0 && chosen < 0 && list ) {
		ri.Printf( PRINT_WARNING, "r_vkDevice %d: no such device (usable: %d), using the best one\n", want, usable );
	}
	if ( chosen >= 0 ) {
		*out = devices[chosen];
		*family = chosenFamily;
	} else {
		*out = devices[best];
		*family = bestFamily;
	}
	return qtrue;
}

static qboolean VK_CreateDevice( char *reason, int reasonSize ) {
	VkPhysicalDeviceFeatures2 have2, want2;
	VkPhysicalDeviceVulkan12Features want12;
	VkDeviceQueueCreateInfo qinfo;
	VkDeviceCreateInfo info;
	const char *exts[2];
	uint32_t numExts = 0;
	float priority = 1.0f;
	VkResult res;

	Com_Memset( &have2, 0, sizeof( have2 ) );
	have2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
	qvkGetPhysicalDeviceFeatures2( vk.physicalDevice, &have2 );

	Com_Memset( &want12, 0, sizeof( want12 ) );
	want12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
	want12.timelineSemaphore = VK_TRUE;
	Com_Memset( &want2, 0, sizeof( want2 ) );
	want2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
	want2.pNext = &want12;
	want2.features.shaderClipDistance = VK_TRUE;
	want2.features.wideLines = have2.features.wideLines;
	want2.features.fillModeNonSolid = have2.features.fillModeNonSolid;
	want2.features.samplerAnisotropy = have2.features.samplerAnisotropy;
	vk.wideLines = have2.features.wideLines;
	vk.lineMode = have2.features.fillModeNonSolid;
	vk.samplerAnisotropy = have2.features.samplerAnisotropy;

	Com_Memset( &qinfo, 0, sizeof( qinfo ) );
	qinfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	qinfo.queueFamilyIndex = vk.queueFamily;
	qinfo.queueCount = 1;
	qinfo.pQueuePriorities = &priority;

	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	info.pNext = &want2;
	info.queueCreateInfoCount = 1;
	info.pQueueCreateInfos = &qinfo;
	exts[numExts++] = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
	// r_vkStats: the driver's count of the card memory in use
	vk.memoryBudget = VK_HasDeviceExtension( vk.physicalDevice, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME );
	if ( vk.memoryBudget ) {
		exts[numExts++] = VK_EXT_MEMORY_BUDGET_EXTENSION_NAME;
	}
	info.enabledExtensionCount = numExts;
	info.ppEnabledExtensionNames = exts;

	res = qvkCreateDevice( vk.physicalDevice, &info, NULL, &vk.device );
	if ( res != VK_SUCCESS ) {
		vk.device = VK_NULL_HANDLE;
		Com_sprintf( reason, reasonSize, "vkCreateDevice failed (%d)", (int)res );
		return qfalse;
	}

	// a device without every function goes again: VK_Shutdown would call them
	// (vkDestroyDevice is the first loaded)
#define VK_LOAD_DEVICE( name ) q##name = (PFN_##name)qvkGetDeviceProcAddr( vk.device, #name ); \
	if ( !q##name ) { Com_sprintf( reason, reasonSize, "the device lacks %s", #name ); goto lacking; }
	VK_DEVICE_FUNCS( VK_LOAD_DEVICE )
#undef VK_LOAD_DEVICE

	qvkGetDeviceQueue( vk.device, vk.queueFamily, 0, &vk.queue );
	return qtrue;

lacking:
	if ( qvkDestroyDevice ) {
		qvkDestroyDevice( vk.device, NULL );
	}
	vk.device = VK_NULL_HANDLE;
	return qfalse;
}

/*
==============================================================================

SWAPCHAIN AND RENDER TARGET

==============================================================================
*/

static void VK_DestroySwapchain( void ) {
	uint32_t i;

	for ( i = 0; i < VK_MAX_SWAPCHAIN_IMAGES; i++ ) {
		if ( vk.presentSemaphores[i] ) {
			qvkDestroySemaphore( vk.device, vk.presentSemaphores[i], NULL );
			vk.presentSemaphores[i] = VK_NULL_HANDLE;
		}
	}
	if ( vk.swapchain ) {
		qvkDestroySwapchainKHR( vk.device, vk.swapchain, NULL );
		vk.swapchain = VK_NULL_HANDLE;
	}
	vk.swapchainImageCount = 0;
}

static VkPresentModeKHR VK_ChoosePresentMode( int swapInterval ) {
	VkPresentModeKHR modes[16];
	uint32_t n = ARRAY_LEN( modes ), i;
	qboolean immediate = qfalse, mailbox = qfalse, relaxed = qfalse;

	if ( swapInterval > 0 ) {
		return VK_PRESENT_MODE_FIFO_KHR;
	}
	if ( qvkGetPhysicalDeviceSurfacePresentModesKHR( vk.physicalDevice, vk.surface, &n, modes ) < 0 ) {
		return VK_PRESENT_MODE_FIFO_KHR;
	}
	for ( i = 0; i < n; i++ ) {
		if ( modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR ) {
			immediate = qtrue;
		} else if ( modes[i] == VK_PRESENT_MODE_MAILBOX_KHR ) {
			mailbox = qtrue;
		} else if ( modes[i] == VK_PRESENT_MODE_FIFO_RELAXED_KHR ) {
			relaxed = qtrue;
		}
	}
	// -1, OpenGL's adaptive vsync: a late frame goes at once
	if ( swapInterval < 0 ) {
		return relaxed ? VK_PRESENT_MODE_FIFO_RELAXED_KHR : VK_PRESENT_MODE_FIFO_KHR;
	}
	// like OpenGL's swap interval 0: don't wait for the display
	if ( immediate ) {
		return VK_PRESENT_MODE_IMMEDIATE_KHR;
	}
	if ( mailbox ) {
		return VK_PRESENT_MODE_MAILBOX_KHR;
	}
	return VK_PRESENT_MODE_FIFO_KHR;
}

// qfalse when there's nothing to present to, as when minimised
static qboolean VK_CreateSwapchain( void ) {
	VkSurfaceCapabilitiesKHR caps;
	VkSurfaceFormatKHR formats[64];
	uint32_t n = ARRAY_LEN( formats ), i, count;
	VkSwapchainCreateInfoKHR info;
	VkSwapchainKHR old = vk.swapchain, made = VK_NULL_HANDLE;
	VkSemaphoreCreateInfo sinfo;
	VkResult result;
	int w, h;

	VK_Check( qvkGetPhysicalDeviceSurfaceCapabilitiesKHR( vk.physicalDevice, vk.surface, &caps ), "vkGetPhysicalDeviceSurfaceCapabilitiesKHR" );

	if ( caps.currentExtent.width != UINT32_MAX ) {
		w = caps.currentExtent.width;
		h = caps.currentExtent.height;
	} else {
		SDL_Vulkan_GetDrawableSize( vk.window, &w, &h );
		w = Com_Clamp( caps.minImageExtent.width, caps.maxImageExtent.width, w );
		h = Com_Clamp( caps.minImageExtent.height, caps.maxImageExtent.height, h );
	}
	if ( w <= 0 || h <= 0 ) {
		return qfalse;
	}
	if ( !( caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT ) ) {
		ri.Error( ERR_FATAL, "Vulkan: the window's images can't be copied to" );
	}

	if ( !vk.swapchainFormat ) {
		int pick = -1;

		if ( qvkGetPhysicalDeviceSurfaceFormatsKHR( vk.physicalDevice, vk.surface, &n, formats ) < 0 || !n ) {
			ri.Error( ERR_FATAL, "Vulkan: the window has no surface formats" );
		}
		// not sRGB: OpenGL writes the colours as they are
		for ( i = 0; i < n && pick < 0; i++ ) {
			if ( ( formats[i].format == VK_FORMAT_B8G8R8A8_UNORM || formats[i].format == VK_FORMAT_R8G8B8A8_UNORM ) &&
				formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR ) {
				pick = i;
			}
		}
		// else any other the copy can go to, not sRGB either
		for ( i = 0; i < n && pick < 0; i++ ) {
			VkFormatProperties fp;
			if ( formats[i].format == VK_FORMAT_B8G8R8A8_SRGB || formats[i].format == VK_FORMAT_R8G8B8A8_SRGB ||
				formats[i].format == VK_FORMAT_A8B8G8R8_SRGB_PACK32 || formats[i].format == VK_FORMAT_UNDEFINED ) {
				continue;
			}
			qvkGetPhysicalDeviceFormatProperties( vk.physicalDevice, formats[i].format, &fp );
			if ( fp.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT ) {
				pick = i;
			}
		}
		if ( pick < 0 ) {
			// older drivers' one undefined entry: any format will do
			if ( formats[0].format != VK_FORMAT_UNDEFINED ) {
				ri.Error( ERR_FATAL, "Vulkan: the window has no format the picture can be copied to unchanged (not sRGB)" );
			}
			pick = 0;
		}
		vk.swapchainFormat = formats[pick].format;
		vk.swapchainColorSpace = formats[pick].colorSpace;
		if ( vk.swapchainFormat == VK_FORMAT_UNDEFINED ) {
			vk.swapchainFormat = VK_FORMAT_B8G8R8A8_UNORM;	// any: the window takes this one
		}
	}

	count = caps.minImageCount + 1;
	if ( caps.maxImageCount && count > caps.maxImageCount ) {
		count = caps.maxImageCount;
	}

	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
	info.surface = vk.surface;
	info.minImageCount = count;
	info.imageFormat = vk.swapchainFormat;
	info.imageColorSpace = vk.swapchainColorSpace;
	info.imageExtent.width = w;
	info.imageExtent.height = h;
	info.imageArrayLayers = 1;
	info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	info.preTransform = ( caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR ) ?
		VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
	info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	if ( !( caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR ) ) {
		VkCompositeAlphaFlagBitsKHR a;
		for ( a = VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR; a <= VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR; a <<= 1 ) {
			if ( caps.supportedCompositeAlpha & a ) {
				info.compositeAlpha = a;
				break;
			}
		}
	}
	info.presentMode = VK_ChoosePresentMode( r_swapInterval->integer );
	info.clipped = VK_TRUE;
	info.oldSwapchain = old;

	// the old one is retired even when this fails, and the new handle isn't
	// defined then
	result = qvkCreateSwapchainKHR( vk.device, &info, NULL, &made );
	if ( old ) {
		qvkDestroySwapchainKHR( vk.device, old, NULL );
	}
	vk.swapchain = result == VK_SUCCESS ? made : VK_NULL_HANDLE;
	VK_Check( result, "vkCreateSwapchainKHR" );
	vk.swapchainExtent = info.imageExtent;

	// the driver may make more than asked for
	VK_Check( qvkGetSwapchainImagesKHR( vk.device, vk.swapchain, &count, NULL ), "vkGetSwapchainImagesKHR" );
	if ( count > VK_MAX_SWAPCHAIN_IMAGES ) {
		ri.Error( ERR_FATAL, "Vulkan: the window has %u images, %d at most are taken", count, VK_MAX_SWAPCHAIN_IMAGES );
	}
	vk.swapchainImageCount = count;
	VK_Check( qvkGetSwapchainImagesKHR( vk.device, vk.swapchain, &vk.swapchainImageCount, vk.swapchainImages ), "vkGetSwapchainImagesKHR" );

	// one a window image, kept when the swapchain is made again: the queue
	// waited on each before the image came back to us
	Com_Memset( &sinfo, 0, sizeof( sinfo ) );
	sinfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
	for ( i = 0; i < vk.swapchainImageCount; i++ ) {
		if ( !vk.presentSemaphores[i] ) {
			VK_CheckMade( qvkCreateSemaphore( vk.device, &sinfo, NULL, &vk.presentSemaphores[i] ), &vk.presentSemaphores[i], "vkCreateSemaphore" );
		}
	}
	vk.swapchainStale = qfalse;
	return qtrue;
}

static VkFormat VK_PickDepthFormat( void ) {
	static const VkFormat formats[] = { VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT_S8_UINT };
	VkFormatProperties props;
	int i;

	for ( i = 0; i < ARRAY_LEN( formats ); i++ ) {
		qvkGetPhysicalDeviceFormatProperties( vk.physicalDevice, formats[i], &props );
		if ( ( props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT ) &&
			( props.optimalTilingFeatures & VK_FORMAT_FEATURE_TRANSFER_SRC_BIT ) ) {
			return formats[i];
		}
	}
	return VK_FORMAT_UNDEFINED;
}

static VkImageView VK_CreateView( VkImage image, VkFormat format, VkImageAspectFlags aspect ) {
	VkImageViewCreateInfo info;
	VkImageView view;

	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	info.image = image;
	info.viewType = VK_IMAGE_VIEW_TYPE_2D;
	info.format = format;
	info.subresourceRange.aspectMask = aspect;
	info.subresourceRange.levelCount = 1;
	info.subresourceRange.layerCount = 1;
	VK_Check( qvkCreateImageView( vk.device, &info, NULL, &view ), "vkCreateImageView" );
	return view;
}

static void VK_CreateTargetImage( VkFormat format, VkImageUsageFlags usage, VkImage *image, vkMem_t *mem ) {
	VkImageCreateInfo info;

	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	info.imageType = VK_IMAGE_TYPE_2D;
	info.format = format;
	info.extent.width = vk.width;
	info.extent.height = vk.height;
	info.extent.depth = 1;
	info.mipLevels = 1;
	info.arrayLayers = 1;
	info.samples = VK_SAMPLE_COUNT_1_BIT;
	info.tiling = VK_IMAGE_TILING_OPTIMAL;
	info.usage = usage;
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	VK_CheckMade( qvkCreateImage( vk.device, &info, NULL, image ), image, "vkCreateImage (render target)" );
	if ( !VK_AllocImageMemory( *image, mem ) ) {
		ri.Error( ERR_FATAL, "Vulkan: no memory for the %dx%d render target", vk.width, vk.height );
	}
}

static void VK_CreateRenderTarget( void ) {
	VkAttachmentDescription att[2];
	VkAttachmentReference colorRef, depthRef;
	VkSubpassDescription sub;
	VkSubpassDependency dep[2];
	VkRenderPassCreateInfo rinfo;
	VkFramebufferCreateInfo finfo;
	VkImageView views[2];
	VkCommandBuffer cb;

	vk.colorFormat = VK_FORMAT_R8G8B8A8_UNORM;
	vk.depthFormat = VK_PickDepthFormat();
	if ( vk.depthFormat == VK_FORMAT_UNDEFINED ) {
		ri.Error( ERR_FATAL, "Vulkan: the device has no depth and stencil format" );
	}

	VK_CreateTargetImage( vk.colorFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
		VK_IMAGE_USAGE_TRANSFER_DST_BIT, &vk.colorImage, &vk.colorMem );
	VK_CreateTargetImage( vk.depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
		&vk.depthImage, &vk.depthMem );
	vk.colorView = VK_CreateView( vk.colorImage, vk.colorFormat, VK_IMAGE_ASPECT_COLOR_BIT );
	vk.depthView = VK_CreateView( vk.depthImage, vk.depthFormat, VK_IMAGE_ASPECT_DEPTH_BIT );

	// in the layouts the render pass keeps: the colour target cleared to
	// black, the depth target as it comes (each view clears it)
	cb = VK_Cmd();
	VK_ImageBarrier( cb, vk.colorImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_UNDEFINED,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
		VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT );
	{
		VkClearColorValue black;
		VkImageSubresourceRange range;
		Com_Memset( &black, 0, sizeof( black ) );
		black.float32[3] = 1.0f;
		Com_Memset( &range, 0, sizeof( range ) );
		range.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		range.levelCount = 1;
		range.layerCount = 1;
		qvkCmdClearColorImage( cb, vk.colorImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range );
	}
	VK_ImageBarrier( cb, vk.colorImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT );
	VK_ImageBarrier( cb, vk.depthImage, VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, 0, 1,
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
		VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
		VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT );

	// the attachments keep what's in them, as OpenGL's buffers do
	Com_Memset( att, 0, sizeof( att ) );
	att[0].format = vk.colorFormat;
	att[0].samples = VK_SAMPLE_COUNT_1_BIT;
	att[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
	att[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	att[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	att[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	att[0].initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	att[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	att[1].format = vk.depthFormat;
	att[1].samples = VK_SAMPLE_COUNT_1_BIT;
	att[1].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
	att[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	att[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
	att[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
	att[1].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	att[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

	colorRef.attachment = 0;
	colorRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	depthRef.attachment = 1;
	depthRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

	Com_Memset( &sub, 0, sizeof( sub ) );
	sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	sub.colorAttachmentCount = 1;
	sub.pColorAttachments = &colorRef;
	sub.pDepthStencilAttachment = &depthRef;

	// with what came before (another pass, copies) and what comes after
	Com_Memset( dep, 0, sizeof( dep ) );
	dep[0].srcSubpass = VK_SUBPASS_EXTERNAL;
	dep[0].dstSubpass = 0;
	dep[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT |
		VK_PIPELINE_STAGE_TRANSFER_BIT;
	dep[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
		VK_ACCESS_TRANSFER_WRITE_BIT;
	dep[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
		VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
	dep[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
		VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
	dep[1].srcSubpass = 0;
	dep[1].dstSubpass = VK_SUBPASS_EXTERNAL;
	dep[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	dep[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	dep[1].dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
		VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
	dep[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
		VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;

	Com_Memset( &rinfo, 0, sizeof( rinfo ) );
	rinfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	rinfo.attachmentCount = 2;
	rinfo.pAttachments = att;
	rinfo.subpassCount = 1;
	rinfo.pSubpasses = &sub;
	rinfo.dependencyCount = 2;
	rinfo.pDependencies = dep;
	VK_CheckMade( qvkCreateRenderPass( vk.device, &rinfo, NULL, &vk.renderPass ), &vk.renderPass, "vkCreateRenderPass" );

	views[0] = vk.colorView;
	views[1] = vk.depthView;
	Com_Memset( &finfo, 0, sizeof( finfo ) );
	finfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
	finfo.renderPass = vk.renderPass;
	finfo.attachmentCount = 2;
	finfo.pAttachments = views;
	finfo.width = vk.width;
	finfo.height = vk.height;
	finfo.layers = 1;
	VK_CheckMade( qvkCreateFramebuffer( vk.device, &finfo, NULL, &vk.framebuffer ), &vk.framebuffer, "vkCreateFramebuffer" );
}

static void VK_CreatePipelineObjects( void ) {
	VkDescriptorSetLayoutBinding binding;
	VkDescriptorSetLayoutCreateInfo linfo;
	VkDescriptorSetLayout layouts[3];
	VkPushConstantRange push;
	VkPipelineLayoutCreateInfo pinfo;
	VkShaderModuleCreateInfo sinfo;
	VkPipelineCacheCreateInfo cinfo;
	VkDescriptorPoolSize psize;
	VkDescriptorPoolCreateInfo dinfo;

	// set 0: the uniforms, at an offset in a stream chunk
	Com_Memset( &binding, 0, sizeof( binding ) );
	binding.binding = 0;
	binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
	binding.descriptorCount = 1;
	binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	Com_Memset( &linfo, 0, sizeof( linfo ) );
	linfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	linfo.bindingCount = 1;
	linfo.pBindings = &binding;
	VK_CheckMade( qvkCreateDescriptorSetLayout( vk.device, &linfo, NULL, &vk.uboSetLayout ), &vk.uboSetLayout, "vkCreateDescriptorSetLayout" );

	// sets 1 and 2: a texture each
	binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	VK_CheckMade( qvkCreateDescriptorSetLayout( vk.device, &linfo, NULL, &vk.texSetLayout ), &vk.texSetLayout, "vkCreateDescriptorSetLayout" );

	layouts[0] = vk.uboSetLayout;
	layouts[1] = vk.texSetLayout;
	layouts[2] = vk.texSetLayout;
	push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	push.offset = 0;
	push.size = sizeof( vkPush_t );
	Com_Memset( &pinfo, 0, sizeof( pinfo ) );
	pinfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	pinfo.setLayoutCount = 3;
	pinfo.pSetLayouts = layouts;
	pinfo.pushConstantRangeCount = 1;
	pinfo.pPushConstantRanges = &push;
	VK_CheckMade( qvkCreatePipelineLayout( vk.device, &pinfo, NULL, &vk.pipelineLayout ), &vk.pipelineLayout, "vkCreatePipelineLayout" );

	Com_Memset( &sinfo, 0, sizeof( sinfo ) );
	sinfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	sinfo.codeSize = vk_spirv_gl1_vert_size;
	sinfo.pCode = vk_spirv_gl1_vert;
	VK_CheckMade( qvkCreateShaderModule( vk.device, &sinfo, NULL, &vk.vertModule ), &vk.vertModule, "vkCreateShaderModule" );
	sinfo.codeSize = vk_spirv_gl1_frag_size;
	sinfo.pCode = vk_spirv_gl1_frag;
	VK_CheckMade( qvkCreateShaderModule( vk.device, &sinfo, NULL, &vk.fragModule ), &vk.fragModule, "vkCreateShaderModule" );

	Com_Memset( &cinfo, 0, sizeof( cinfo ) );
	cinfo.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
	VK_CheckMade( qvkCreatePipelineCache( vk.device, &cinfo, NULL, &vk.pipelineCache ), &vk.pipelineCache, "vkCreatePipelineCache" );

	// a uniform set per stream chunk
	psize.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
	psize.descriptorCount = 256;
	Com_Memset( &dinfo, 0, sizeof( dinfo ) );
	dinfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	dinfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
	dinfo.maxSets = 256;
	dinfo.poolSizeCount = 1;
	dinfo.pPoolSizes = &psize;
	VK_CheckMade( qvkCreateDescriptorPool( vk.device, &dinfo, NULL, &vk.uboPool ), &vk.uboPool, "vkCreateDescriptorPool" );
}

static void VK_CreateZeroBuffer( void ) {
	VkBufferCreateInfo info;
	VkMemoryRequirements req;
	VkBufferMemoryBarrier b;
	VkCommandBuffer cb;

	// unused colour and texture coordinate streams read from here (64K
	// vertexes and more); a bigger draw gets zeros in its stream
	vk.zeroSize = 1024 * 1024;
	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	info.size = vk.zeroSize;
	info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	VK_CheckMade( qvkCreateBuffer( vk.device, &info, NULL, &vk.zeroBuffer ), &vk.zeroBuffer, "vkCreateBuffer" );
	qvkGetBufferMemoryRequirements( vk.device, vk.zeroBuffer, &req );
	if ( !VK_AllocDeviceMemory( &req, qtrue, &vk.zeroMem ) ) {
		ri.Error( ERR_FATAL, "Vulkan: no memory for a vertex buffer" );
	}
	VK_Check( qvkBindBufferMemory( vk.device, vk.zeroBuffer, vk.zeroMem.memory, vk.zeroMem.offset ), "vkBindBufferMemory" );

	cb = VK_UploadCmd();
	qvkCmdFillBuffer( cb, vk.zeroBuffer, 0, VK_WHOLE_SIZE, 0 );
	Com_Memset( &b, 0, sizeof( b ) );
	b.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
	b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	b.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
	b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.buffer = vk.zeroBuffer;
	b.size = VK_WHOLE_SIZE;
	qvkCmdPipelineBarrier( cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 0, NULL, 1, &b, 0, NULL );
}

/*
==============================================================================

INIT AND SHUTDOWN

==============================================================================
*/

static const char *VK_VendorName( uint32_t id ) {
	switch ( id ) {
		case 0x1002:	return "AMD";
		case 0x10DE:	return "NVIDIA";
		case 0x8086:	return "Intel";
		case 0x13B5:	return "ARM";
		case 0x5143:	return "Qualcomm";
		case 0x1010:	return "ImgTec";
		case 0x10005:	return "Mesa";
		default:		return "unknown";
	}
}

const char *VK_DeviceVendor( void ) {
	return VK_VendorName( vk.props.vendorID );
}

// SDL_FilterEvents: drops the window events of the window whose id USERDATA points to
static int SDLCALL VK_DropWindowEvents( void *userdata, SDL_Event *e ) {
	return !( e->type == SDL_WINDOWEVENT && e->window.windowID == *(Uint32 *)userdata );
}

/*
===============
VK_Probe

Is there a device that can run the renderer? GetRefAPI asks before the
client commits to this renderer, so that it can go back to opengl1.
===============
*/
qboolean VK_Probe( char *reason, int reasonSize ) {
	SDL_Window *window;
	VkSurfaceKHR surface = VK_NULL_HANDLE;
	VkPhysicalDevice pd;
	uint32_t family;
	qboolean ok = qfalse, startedVideo = qfalse;

	// leave SDL as it was: GLimp_Init starts the video subsystem
	if ( !SDL_WasInit( SDL_INIT_VIDEO ) ) {
		if ( SDL_InitSubSystem( SDL_INIT_VIDEO ) != 0 ) {
			Com_sprintf( reason, reasonSize, "SDL_Init( SDL_INIT_VIDEO ) failed (%s)", SDL_GetError() );
			return qfalse;
		}
		startedVideo = qtrue;
	}
	if ( SDL_Vulkan_LoadLibrary( NULL ) != 0 ) {
		// SDL also refuses a loader with no driver that draws in windows: the game's own 32 or 64 bits count
		Com_sprintf( reason, reasonSize, "no %d-bit Vulkan driver or library (%s)", (int)sizeof( void * ) * 8,
			SDL_GetError() );
	} else {
		if ( VK_LoadGlobals( reason, reasonSize ) ) {
			// a small hidden window, to know that a device can show what it draws
			window = SDL_CreateWindow( "", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 64, 64,
				SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN );
			if ( !window ) {
				// GLimp_SetMode would fail the same way
				Com_sprintf( reason, reasonSize, "no window for Vulkan (%s)", SDL_GetError() );
			} else {
				Uint32 id = SDL_GetWindowID( window );

				if ( VK_CreateInstance( window, reason, reasonSize ) ) {
					if ( !SDL_Vulkan_CreateSurface( window, vk.instance, &surface ) ) {
						// VK_Init would fail the same way
						Com_sprintf( reason, reasonSize, "SDL_Vulkan_CreateSurface: %s", SDL_GetError() );
						surface = VK_NULL_HANDLE;
					} else {
						ok = VK_PickDevice( surface, qfalse, &pd, &family, reason, reasonSize );
					}
					if ( surface ) {
						qvkDestroySurfaceKHR( vk.instance, surface, NULL );
					}
					qvkDestroyInstance( vk.instance, NULL );
					vk.instance = VK_NULL_HANDLE;
				}
				SDL_DestroyWindow( window );
				// its events stay queued, and the game's window would take them as its own: Windows
				// makes a new window at least its smallest size, which SDL posts as a resize
				SDL_FilterEvents( VK_DropWindowEvents, &id );
			}
		}
		SDL_Vulkan_UnloadLibrary();
	}
	if ( startedVideo ) {
		SDL_QuitSubSystem( SDL_INIT_VIDEO );
	}
	return ok;
}

// r_vkStats: timestamps for the GPU's time a frame, where the queue has them
static void VK_CreateQueryPool( void ) {
	VkQueueFamilyProperties *families;
	VkQueryPoolCreateInfo info;
	uint32_t n = 0, bits = 0;

	qvkGetPhysicalDeviceQueueFamilyProperties( vk.physicalDevice, &n, NULL );
	families = calloc( n ? n : 1, sizeof( *families ) );
	if ( !families ) {
		return;
	}
	qvkGetPhysicalDeviceQueueFamilyProperties( vk.physicalDevice, &n, families );
	if ( vk.queueFamily < n ) {
		bits = families[vk.queueFamily].timestampValidBits;
	}
	free( families );
	if ( !bits || vk.props.limits.timestampPeriod <= 0.0f ) {
		return;
	}
	vk.timestampMask = ( bits >= 64 ) ? ~(uint64_t)0 : ( ( (uint64_t)1 << bits ) - 1 );

	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
	info.queryType = VK_QUERY_TYPE_TIMESTAMP;
	info.queryCount = 2 * VK_FRAMES_IN_FLIGHT;
	if ( qvkCreateQueryPool( vk.device, &info, NULL, &vk.queryPool ) != VK_SUCCESS ) {
		vk.queryPool = VK_NULL_HANDLE;
	}
}

// r_vkStats: the card memory in use and the budget, in MB, from the driver
static qboolean VK_MemoryBudget( int *used, int *budget ) {
	VkPhysicalDeviceMemoryBudgetPropertiesEXT b;
	VkPhysicalDeviceMemoryProperties2 p;
	VkDeviceSize best = 0;
	uint32_t i;

	if ( !vk.memoryBudget ) {
		return qfalse;
	}
	Com_Memset( &b, 0, sizeof( b ) );
	b.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
	Com_Memset( &p, 0, sizeof( p ) );
	p.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2;
	p.pNext = &b;
	qvkGetPhysicalDeviceMemoryProperties2( vk.physicalDevice, &p );
	// the largest heap on the card
	for ( i = 0; i < p.memoryProperties.memoryHeapCount; i++ ) {
		const VkMemoryHeap *h = &p.memoryProperties.memoryHeaps[i];
		if ( ( h->flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ) && h->size > best ) {
			best = h->size;
			*used = (int)( b.heapUsage[i] >> 20 );
			*budget = (int)( b.heapBudget[i] >> 20 );
		}
	}
	return best != 0;
}

// r_vkStats 1: once a second, what the frames cost
static void VK_FrameStats( void ) {
	uint64_t now = SDL_GetPerformanceCounter();
	double secs, f;
	char gpu[32], mem[64];
	int used, budget;

	if ( !r_vkStats->integer ) {
		Com_Memset( &vk.stats, 0, sizeof( vk.stats ) );		// (its counters don't run on)
		return;
	}
	if ( !vk.stats.start ) {
		Com_Memset( &vk.stats, 0, sizeof( vk.stats ) );
		vk.stats.start = now;
		return;
	}
	vk.stats.frames++;
	secs = ( now - vk.stats.start ) / (double)SDL_GetPerformanceFrequency();
	if ( secs < 1.0 ) {
		return;
	}

	f = vk.stats.frames;
	if ( vk.stats.gpuFrames ) {
		Com_sprintf( gpu, sizeof( gpu ), "%.1f ms", vk.stats.gpuMsec / vk.stats.gpuFrames );
	} else {
		Q_strncpyz( gpu, "unknown", sizeof( gpu ) );
	}
	if ( VK_MemoryBudget( &used, &budget ) ) {
		Com_sprintf( mem, sizeof( mem ), "%d MB used of %d MB", used, budget );
	} else {
		Q_strncpyz( mem, "no budget", sizeof( mem ) );
	}
	// what the scene holds (draws, data streamed, new pipelines, uploads)
	// only with cheats, as r_speeds: an enemy behind a wall but in view
	// adds draws
	if ( ri.Cvar_VariableIntegerValue( "sv_cheats" ) ) {
		ri.Printf( PRINT_ALL, "vk: %.0f fps, a frame %.1f ms: GPU %s, waited %.1f ms, presenting %.1f ms, "
			"%.0f draws, %.1f submits, %.1f MB streamed; in %.1f s %d new pipelines, %.1f MB uploaded, %d reads; "
			"card %s (ours %d MB), mapped %d MB\n",
			f / secs, secs * 1000.0 / f, gpu, vk.stats.waitMsec / f, vk.stats.presentMsec / f,
			vk.stats.draws / f, vk.stats.submits / f, vk.stats.streamBytes / f / ( 1024.0 * 1024.0 ),
			secs, vk.stats.pipelines, vk.stats.uploadBytes / ( 1024.0 * 1024.0 ), vk.stats.reads,
			mem, (int)( vk.deviceBytes >> 20 ), (int)( vk.hostBytes >> 20 ) );
	} else {
		ri.Printf( PRINT_ALL, "vk: %.0f fps, a frame %.1f ms: GPU %s, waited %.1f ms, presenting %.1f ms; "
			"card %s (ours %d MB), mapped %d MB\n",
			f / secs, secs * 1000.0 / f, gpu, vk.stats.waitMsec / f, vk.stats.presentMsec / f,
			mem, (int)( vk.deviceBytes >> 20 ), (int)( vk.hostBytes >> 20 ) );
	}

	Com_Memset( &vk.stats, 0, sizeof( vk.stats ) );
	vk.stats.start = now;
}

qboolean VK_Init( SDL_Window *window, char *reason, int reasonSize ) {
	VkSemaphoreTypeCreateInfo tinfo;
	VkSemaphoreCreateInfo sinfo;
	VkCommandPoolCreateInfo cinfo;
	int i;

	Com_Memset( &vk, 0, sizeof( vk ) );
	vk.window = window;
	r_vkStats = ri.Cvar_Get( "r_vkStats", "0", 0 );

	if ( !VK_LoadGlobals( reason, reasonSize ) || !VK_CreateInstance( window, reason, reasonSize ) ) {
		goto fail;
	}
	if ( !SDL_Vulkan_CreateSurface( window, vk.instance, &vk.surface ) ) {
		Com_sprintf( reason, reasonSize, "SDL_Vulkan_CreateSurface: %s", SDL_GetError() );
		vk.surface = VK_NULL_HANDLE;
		goto fail;
	}
	if ( !VK_PickDevice( vk.surface, qtrue, &vk.physicalDevice, &vk.queueFamily, reason, reasonSize ) ) {
		goto fail;
	}
	qvkGetPhysicalDeviceProperties( vk.physicalDevice, &vk.props );
	qvkGetPhysicalDeviceMemoryProperties( vk.physicalDevice, &vk.memProps );
	if ( !VK_CreateDevice( reason, reasonSize ) ) {
		goto fail;
	}

	ri.Printf( PRINT_ALL, "Vulkan device: %s (%s, Vulkan %d.%d.%d, driver %u)\n", vk.props.deviceName,
		VK_VendorName( vk.props.vendorID ), VK_VERSION_MAJOR( vk.props.apiVersion ),
		VK_VERSION_MINOR( vk.props.apiVersion ), VK_VERSION_PATCH( vk.props.apiVersion ), vk.props.driverVersion );

	Com_Memset( &tinfo, 0, sizeof( tinfo ) );
	tinfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
	tinfo.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
	tinfo.initialValue = 0;
	Com_Memset( &sinfo, 0, sizeof( sinfo ) );
	sinfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
	sinfo.pNext = &tinfo;
	VK_CheckMade( qvkCreateSemaphore( vk.device, &sinfo, NULL, &vk.timeline ), &vk.timeline, "vkCreateSemaphore (timeline)" );
	sinfo.pNext = NULL;
	for ( i = 0; i < VK_FRAMES_IN_FLIGHT; i++ ) {
		VK_CheckMade( qvkCreateSemaphore( vk.device, &sinfo, NULL, &vk.acquireSemaphores[i] ), &vk.acquireSemaphores[i], "vkCreateSemaphore" );
	}

	Com_Memset( &cinfo, 0, sizeof( cinfo ) );
	cinfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	cinfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	cinfo.queueFamilyIndex = vk.queueFamily;
	VK_CheckMade( qvkCreateCommandPool( vk.device, &cinfo, NULL, &vk.commandPool ), &vk.commandPool, "vkCreateCommandPool" );
	VK_CreateQueryPool();

	vk.width = glConfig.vidWidth;
	vk.height = glConfig.vidHeight;
	glConfig.colorBits = 24;
	glConfig.depthBits = 24;
	glConfig.stencilBits = 8;

	VK_CreatePipelineObjects();
	VKGL_Init();
	vk.glReady = qtrue;
	VK_CreateRenderTarget();
	if ( vk.depthFormat == VK_FORMAT_D32_SFLOAT_S8_UINT ) {
		glConfig.depthBits = 32;
	}
	VK_CreateZeroBuffer();
	if ( !VK_CreateSwapchain() ) {
		vk.swapchainStale = qtrue;		// minimised already: made at the first present that can
	}

	vk.initialized = qtrue;
	return qtrue;

fail:
	VK_Shutdown();
	return qfalse;
}

void VK_Shutdown( void ) {
	int i;

	if ( vk.device ) {
		qvkDeviceWaitIdle( vk.device );
		vk.completed = vk.submitted;

		// what's recorded is dropped
		vk.cmd = VK_NULL_HANDLE;
		vk.uploadCmd = VK_NULL_HANDLE;
		vk.inRenderPass = qfalse;

		if ( vk.glReady ) {
			VKGL_Shutdown();
		}
		if ( vk.timeline ) {
			VK_CollectRetired( qtrue );
		}
		free( vk.retired );
		VKGL_DestroySetPools();

		VK_DestroyChunks( &vk.streamChunks );
		VK_DestroyChunks( &vk.stagingChunks );
		VK_FreeReadBuffer();
		if ( vk.zeroBuffer ) {
			qvkDestroyBuffer( vk.device, vk.zeroBuffer, NULL );
		}
		VK_FreeMemory( &vk.zeroMem );

		VK_DestroySwapchain();
		if ( vk.framebuffer ) {
			qvkDestroyFramebuffer( vk.device, vk.framebuffer, NULL );
		}
		if ( vk.renderPass ) {
			qvkDestroyRenderPass( vk.device, vk.renderPass, NULL );
		}
		if ( vk.colorView ) {
			qvkDestroyImageView( vk.device, vk.colorView, NULL );
		}
		if ( vk.depthView ) {
			qvkDestroyImageView( vk.device, vk.depthView, NULL );
		}
		if ( vk.colorImage ) {
			qvkDestroyImage( vk.device, vk.colorImage, NULL );
		}
		if ( vk.depthImage ) {
			qvkDestroyImage( vk.device, vk.depthImage, NULL );
		}
		VK_FreeMemory( &vk.colorMem );
		VK_FreeMemory( &vk.depthMem );

		if ( vk.uboPool ) {
			qvkDestroyDescriptorPool( vk.device, vk.uboPool, NULL );
		}
		if ( vk.queryPool ) {
			qvkDestroyQueryPool( vk.device, vk.queryPool, NULL );
		}
		if ( vk.pipelineCache ) {
			qvkDestroyPipelineCache( vk.device, vk.pipelineCache, NULL );
		}
		if ( vk.vertModule ) {
			qvkDestroyShaderModule( vk.device, vk.vertModule, NULL );
		}
		if ( vk.fragModule ) {
			qvkDestroyShaderModule( vk.device, vk.fragModule, NULL );
		}
		if ( vk.pipelineLayout ) {
			qvkDestroyPipelineLayout( vk.device, vk.pipelineLayout, NULL );
		}
		if ( vk.uboSetLayout ) {
			qvkDestroyDescriptorSetLayout( vk.device, vk.uboSetLayout, NULL );
		}
		if ( vk.texSetLayout ) {
			qvkDestroyDescriptorSetLayout( vk.device, vk.texSetLayout, NULL );
		}

		if ( vk.commandPool ) {
			qvkDestroyCommandPool( vk.device, vk.commandPool, NULL );
		}
		free( vk.cmdBufs );
		for ( i = 0; i < VK_FRAMES_IN_FLIGHT; i++ ) {
			if ( vk.acquireSemaphores[i] ) {
				qvkDestroySemaphore( vk.device, vk.acquireSemaphores[i], NULL );
			}
		}
		if ( vk.timeline ) {
			qvkDestroySemaphore( vk.device, vk.timeline, NULL );
		}

		VK_FreeAllBlocks();
		qvkDestroyDevice( vk.device, NULL );
	}
	if ( vk.surface ) {
		qvkDestroySurfaceKHR( vk.instance, vk.surface, NULL );
	}
	if ( vk.instance ) {
		qvkDestroyInstance( vk.instance, NULL );
	}
	// the loader goes with the window (SDL_WINDOW_VULKAN), at SDL_DestroyWindow
	Com_Memset( &vk, 0, sizeof( vk ) );
}

/*
==============================================================================

PRESENT

==============================================================================
*/

// mapped buffers the card is done with and unused for more than IDLE frames
// go back (-1: all of them): the 32-bit client is short of address space
static void VK_TrimChunks( int idle ) {
	vkChunk_t *c, *next;

	for ( c = vk.stagingChunks; c; c = next ) {
		next = c->next;
		if ( VK_ChunkFree( c ) && vk.frameCount - c->lastFrame > idle ) {
			VK_FreeStagingChunk( c );
		}
	}
	for ( c = vk.streamChunks; c; c = next ) {
		next = c->next;
		if ( c != vk.stream && VK_ChunkFree( c ) && vk.frameCount - c->lastFrame > idle ) {
			VK_DestroyChunk( &vk.streamChunks, c );
		}
	}
	// a screenshot's: kept while reads come each frame (cl_avi); a read
	// waits for the card, so it is idle here
	if ( vk.readBuffer && vk.frameCount - vk.readLastFrame > idle ) {
		VK_FreeReadBuffer();
	}
}

// r_vkStats: the frame's last timestamp, if it has a first and is in one piece
// (between the pieces of a frame a read-back split, the card waits for the CPU)
static void VK_EndFrameTimestamp( VkCommandBuffer cb, int slot ) {
	vk.slotTimed[slot] = vk.frameTimed && !vk.frameSplit;
	if ( vk.slotTimed[slot] ) {
		qvkCmdWriteTimestamp( cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, vk.queryPool, slot * 2 + 1 );
	}
	vk.frameTimed = qfalse;
	vk.frameSplit = qfalse;
}

void VK_EndFrame( void ) {
	VkCommandBuffer cb;
	uint32_t imageIndex = 0;
	VkSemaphore acquire = vk.acquireSemaphores[VK_FRAME_SLOT( vk.frameCount )];
	qboolean present = qfalse;
	VkResult res;
	int slot = VK_FRAME_SLOT( vk.frameCount );
	uint64_t start;

	if ( !vk.initialized ) {
		return;
	}

	// (r_swapInterval is latched: a change comes with a new swapchain at vid_restart)
	if ( vk.swapchainStale ) {
		qvkDeviceWaitIdle( vk.device );
		VK_UpdateCompleted();
		VK_CreateSwapchain();
	}

	cb = VK_Cmd();
	VK_EndRenderPass();
	// the corona depth copies now, inside the frame's time (the submit would
	// record them after its end)
	VKGL_CopyDepthTests();
	// r_vkStats: the frame's time ends before the copy that waits for the window
	VK_EndFrameTimestamp( cb, slot );
	// the frame goes to the card before the wait for a window image (FIFO:
	// up to a refresh), so the card draws it meanwhile, as with OpenGL
	VK_SubmitInternal( qtrue, VK_NULL_HANDLE, VK_NULL_HANDLE, -1 );

	start = SDL_GetPerformanceCounter();
	if ( vk.swapchain && !vk.swapchainStale ) {
		res = qvkAcquireNextImageKHR( vk.device, vk.swapchain, UINT64_MAX, acquire, VK_NULL_HANDLE, &imageIndex );
		if ( res == VK_SUCCESS || res == VK_SUBOPTIMAL_KHR ) {
			present = qtrue;
			if ( res == VK_SUBOPTIMAL_KHR ) {
				vk.swapchainStale = qtrue;
			}
		} else if ( res == VK_ERROR_OUT_OF_DATE_KHR ) {
			vk.swapchainStale = qtrue;
		} else {
			VK_Check( res, "vkAcquireNextImageKHR" );
		}
	}
	vk.stats.presentMsec += VK_Msec( start );

	if ( present ) {
		VkImageBlit blit;
		VkImage image = vk.swapchainImages[imageIndex];
		int presentCmd = VK_GetCmdBuf();

		cb = vk.cmdBufs[presentCmd].cb;

		VK_ImageBarrier( cb, vk.colorImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT );
		VK_ImageBarrier( cb, image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_UNDEFINED,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
			VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT );

		Com_Memset( &blit, 0, sizeof( blit ) );
		blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		blit.srcSubresource.layerCount = 1;
		blit.srcOffsets[1].x = vk.width;
		blit.srcOffsets[1].y = vk.height;
		blit.srcOffsets[1].z = 1;
		blit.dstSubresource = blit.srcSubresource;
		blit.dstOffsets[1].x = vk.swapchainExtent.width;
		blit.dstOffsets[1].y = vk.swapchainExtent.height;
		blit.dstOffsets[1].z = 1;
		qvkCmdBlitImage( cb, vk.colorImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			1, &blit, ( vk.swapchainExtent.width == (uint32_t)vk.width && vk.swapchainExtent.height == (uint32_t)vk.height ) ?
			VK_FILTER_NEAREST : VK_FILTER_LINEAR );

		VK_ImageBarrier( cb, image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
			VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0 );
		VK_ImageBarrier( cb, vk.colorImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT );

		VK_Check( qvkEndCommandBuffer( cb ), "vkEndCommandBuffer (present)" );
		VK_SubmitInternal( qfalse, acquire, vk.presentSemaphores[imageIndex], presentCmd );

		{
			VkPresentInfoKHR pinfo;
			Com_Memset( &pinfo, 0, sizeof( pinfo ) );
			pinfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
			pinfo.waitSemaphoreCount = 1;
			pinfo.pWaitSemaphores = &vk.presentSemaphores[imageIndex];
			pinfo.swapchainCount = 1;
			pinfo.pSwapchains = &vk.swapchain;
			pinfo.pImageIndices = &imageIndex;
			start = SDL_GetPerformanceCounter();
			res = qvkQueuePresentKHR( vk.queue, &pinfo );
			vk.stats.presentMsec += VK_Msec( start );
			if ( res == VK_ERROR_OUT_OF_DATE_KHR || res == VK_SUBOPTIMAL_KHR ) {
				vk.swapchainStale = qtrue;
			} else if ( res != VK_SUCCESS ) {
				VK_Check( res, "vkQueuePresentKHR" );
			}
		}
	}

	// no more than VK_FRAMES_IN_FLIGHT frames ahead of the GPU
	vk.frameValues[slot] = vk.submitted;
	if ( !vk.frameCount ) {
		// the first frame waits for the card: a fault in its commands ends the
		// start inside the client's start watch, which ends with this frame
		VK_WaitValue( vk.frameValues[slot] );
	}
	vk.frameCount++;
	slot = VK_FRAME_SLOT( vk.frameCount );
	VK_WaitValue( vk.frameValues[slot] );

	// that frame is done: its time on the GPU
	if ( vk.slotTimed[slot] ) {
		uint64_t t[2];

		if ( qvkGetQueryPoolResults( vk.device, vk.queryPool, slot * 2, 2, sizeof( t ), t, sizeof( t[0] ),
			VK_QUERY_RESULT_64_BIT ) == VK_SUCCESS ) {
			vk.stats.gpuMsec += ( ( t[1] - t[0] ) & vk.timestampMask ) * (double)vk.props.limits.timestampPeriod / 1.0e6;
			vk.stats.gpuFrames++;
		}
		vk.slotTimed[slot] = qfalse;
	}

	VK_CollectRetired( qfalse );
	VK_TrimChunks( VK_IDLE_FRAMES );
	VK_FrameStats();
}
