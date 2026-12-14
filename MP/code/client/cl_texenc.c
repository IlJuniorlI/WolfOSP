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

/*
cl_texenc.c -- WolfOSP: compressing textures on the CPU

With texture compression on (r_ext_compressed_textures), the GL driver
compressed each texture inside glTexImage2D, on one thread: 8 to 19 s of a
first load with the HD texture packs. The renderers now give an image's
levels here and upload the blocks that come back. The encoders are
bc7enc_rdo's (code/bc7enc_rdo, MIT licence or public domain), called from
cl_texenc_blocks.cpp:

BC7: bc7enc with linear weights and no partitioned modes. A 4x4 block
	without alpha gets mode 6 (the same blocks as bc7enc16's mode 6), one
	with alpha modes 5 or 6. Closer to the image than NVIDIA's driver, whose
	BC7 tinted dark walls green and purple.
DXT1 (opaque images) and DXT5: rgbcx at level 10, 4-colour blocks only.
	A quarter of the tinted dark blocks of NVIDIA's DXT.

A pool of threads, started when first needed and kept until the game ends,
takes rows of blocks one at a time, those of all of an image's levels in
one job, the calling thread with them. An image of fewer than
TEXENC_ALONE_PIXELS pixels in all is done by the calling thread alone,
where waking the others would cost more than they save.

On 32-bit x86 the encoders are built with SSE2 maths (Makefile), about
2.3 times faster than with x87's; a CPU without SSE2 (from before about
2003) leaves the compression to the driver, as r_textureEncoder 0 does.
r_textureEncoderThreads caps the threads, the calling one counted (0: one
less than the CPU has, at most TEXENC_MAX_THREADS).

Called from the main thread only (the renderers load images there).
*/

#include "client.h"

#ifdef USE_LOCAL_HEADERS
#	include "SDL.h"
#else
#	include <SDL.h>
#endif

// the encoders and what they are, for the texture cache's keys: raise the
// number when a change here, in cl_texenc_blocks.cpp or in code/bc7enc_rdo
// changes the blocks
#define TEXENC_NAME			"WolfOSP texenc 1: bc7enc_rdo b9438627, bc7enc linear modes 5 6, rgbcx 10"
// at most this many threads: 16 took 2.7 s of encoding where 8 took 4.0 (an
// opengl1 load with the HD packs in BC7, a 16-core CPU); more weren't measured
#define TEXENC_MAX_THREADS	16
// the encoders' stack frames take up to about 1 KB, a few deep
#define TEXENC_STACK		( 256 * 1024 )
#define TEXENC_ALONE_PIXELS	( 128 * 128 )

// cl_texenc_blocks.cpp: a row of BLOCKROW's 4x4 blocks of an image of WIDTH x
// HEIGHT RGBA pixels into OUT, which holds the image's blocks row by row
typedef void ( *texEncRow_t )( const byte *rgba, int width, int height, int blockRow, byte *out );
void TexEnc_InitBlocks( void );
void TexEnc_RowBC7( const byte *rgba, int width, int height, int blockRow, byte *out );
void TexEnc_RowDXT1( const byte *rgba, int width, int height, int blockRow, byte *out );
void TexEnc_RowDXT5( const byte *rgba, int width, int height, int blockRow, byte *out );

static cvar_t *r_textureEncoder;
static cvar_t *r_textureEncoderThreads;

static int texEncCPU = -1;			// whether the CPU runs the encoders (-1: not asked yet)
static qboolean texEncReady;		// TexEnc_InitBlocks done

// the pool: TexEncodeThread waits on texEncStart, posts texEncDone
static SDL_Thread *texEncThreads[TEXENC_MAX_THREADS - 1];
static int texEncNumThreads;
static SDL_sem *texEncStart, *texEncDone;
static SDL_atomic_t texEncQuit;

// the job: its rows numbered across the levels, taken from nextRow
static struct {
	texEncRow_t row;
	int numLevels;
	const byte *pixels[TEXENC_MAX_LEVELS];
	byte *blocks[TEXENC_MAX_LEVELS];
	int widths[TEXENC_MAX_LEVELS], heights[TEXENC_MAX_LEVELS];
	int firstRow[TEXENC_MAX_LEVELS + 1];	// each level's first row, then the number of rows
	SDL_atomic_t nextRow;
} texEncJob;

/*
=================
CL_TexEncodeRows

Encodes the job's rows until none is left. A thread takes its rows in order,
so its level only goes up.
=================
*/
static void CL_TexEncodeRows( void ) {
	int row, level = 0;

	while ( ( row = SDL_AtomicAdd( &texEncJob.nextRow, 1 ) ) < texEncJob.firstRow[texEncJob.numLevels] ) {
		while ( row >= texEncJob.firstRow[level + 1] ) {
			level++;
		}
		texEncJob.row( texEncJob.pixels[level], texEncJob.widths[level], texEncJob.heights[level],
			row - texEncJob.firstRow[level], texEncJob.blocks[level] );
	}
}

/*
=================
CL_TexEncodeThread
=================
*/
static int CL_TexEncodeThread( void *unused ) {
	for ( ;; ) {
		SDL_SemWait( texEncStart );
		if ( SDL_AtomicGet( &texEncQuit ) ) {
			return 0;
		}
		CL_TexEncodeRows();
		SDL_SemPost( texEncDone );
	}
}

/*
=================
CL_TexEncodeStartThreads

Starts pool threads until there are WANTED, or one doesn't start.
=================
*/
static void CL_TexEncodeStartThreads( int wanted ) {
	SDL_Thread *thread;

	if ( !texEncStart ) {
		texEncStart = SDL_CreateSemaphore( 0 );
		texEncDone = SDL_CreateSemaphore( 0 );
	}
	if ( !texEncStart || !texEncDone ) {
		return;
	}
	while ( texEncNumThreads < wanted ) {
		thread = SDL_CreateThreadWithStackSize( CL_TexEncodeThread, "texenc", TEXENC_STACK, NULL );
		if ( !thread ) {
			return;
		}
		texEncThreads[texEncNumThreads++] = thread;
	}
}

/*
=================
CL_TexEncoder

The encoder's name, or NULL when the driver compresses.
=================
*/
const char *CL_TexEncoder( void ) {
	if ( texEncCPU < 0 ) {
		// (the compiler's own test, not id386: a C_ONLY build has these
		// files built for SSE2 as well)
#if defined( __i386__ ) || defined( _M_IX86 )
		texEncCPU = SDL_HasSSE2();
#else
		texEncCPU = 1;
#endif
	}
	if ( !texEncCPU || !r_textureEncoder || !r_textureEncoder->integer ) {
		return NULL;
	}
	return TEXENC_NAME;
}

/*
=================
CL_TexEncode

Compresses NUMLEVELS images (PIXELS, WIDTHS x HEIGHTS RGBA) into FORMAT's
blocks in BLOCKS; qfalse when it didn't (no encoder, or a bad call).
=================
*/
qboolean CL_TexEncode( texEncFormat_t format, int numLevels, const byte * const *pixels,
		const int *widths, const int *heights, byte * const *blocks ) {
	int i, pixelCount = 0, threads, wake;

	if ( !CL_TexEncoder() || numLevels < 1 || numLevels > TEXENC_MAX_LEVELS ) {
		return qfalse;
	}
	switch ( format ) {
	case TEXENC_BC7:
		texEncJob.row = TexEnc_RowBC7;
		break;
	case TEXENC_DXT1:
		texEncJob.row = TexEnc_RowDXT1;
		break;
	case TEXENC_DXT5:
		texEncJob.row = TexEnc_RowDXT5;
		break;
	default:
		return qfalse;
	}
	for ( i = 0; i < numLevels; i++ ) {
		if ( widths[i] < 1 || heights[i] < 1 || widths[i] > 32768 || heights[i] > 32768 ) {
			return qfalse;
		}
	}
	if ( !texEncReady ) {
		TexEnc_InitBlocks();
		texEncReady = qtrue;
	}

	texEncJob.numLevels = numLevels;
	texEncJob.firstRow[0] = 0;
	for ( i = 0; i < numLevels; i++ ) {
		texEncJob.pixels[i] = pixels[i];
		texEncJob.blocks[i] = blocks[i];
		texEncJob.widths[i] = widths[i];
		texEncJob.heights[i] = heights[i];
		texEncJob.firstRow[i + 1] = texEncJob.firstRow[i] + ( heights[i] + 3 ) / 4;
		// (up to TEXENC_ALONE_PIXELS a level, all it is compared with)
		pixelCount += MIN( widths[i] * heights[i], TEXENC_ALONE_PIXELS );
	}
	SDL_AtomicSet( &texEncJob.nextRow, 0 );

	threads = r_textureEncoderThreads->integer;
	if ( threads <= 0 ) {
		threads = SDL_GetCPUCount() - 1;
	}
	threads = MIN( threads, TEXENC_MAX_THREADS );
	threads = MIN( threads, texEncJob.firstRow[numLevels] );
	if ( pixelCount < TEXENC_ALONE_PIXELS ) {
		threads = 1;
	}
	wake = 0;
	if ( threads > 1 ) {
		CL_TexEncodeStartThreads( threads - 1 );
		wake = MIN( threads - 1, texEncNumThreads );
	}

	for ( i = 0; i < wake; i++ ) {
		SDL_SemPost( texEncStart );
	}
	CL_TexEncodeRows();
	for ( i = 0; i < wake; i++ ) {
		SDL_SemWait( texEncDone );
	}
	return qtrue;
}

/*
=================
CL_TexEncodeInit
=================
*/
void CL_TexEncodeInit( void ) {
	r_textureEncoder = Cvar_Get( "r_textureEncoder", "1", CVAR_ARCHIVE );
	Cvar_CheckRange( r_textureEncoder, 0, 1, qtrue );
	r_textureEncoderThreads = Cvar_Get( "r_textureEncoderThreads", "0", CVAR_ARCHIVE );
	Cvar_CheckRange( r_textureEncoderThreads, 0, TEXENC_MAX_THREADS, qtrue );
}

/*
=================
CL_TexEncodeShutdown

Stops the pool's threads.
=================
*/
void CL_TexEncodeShutdown( void ) {
	int i;

	SDL_AtomicSet( &texEncQuit, 1 );
	for ( i = 0; i < texEncNumThreads; i++ ) {
		SDL_SemPost( texEncStart );
	}
	for ( i = 0; i < texEncNumThreads; i++ ) {
		SDL_WaitThread( texEncThreads[i], NULL );
	}
	texEncNumThreads = 0;
	SDL_AtomicSet( &texEncQuit, 0 );

	if ( texEncStart ) {
		SDL_DestroySemaphore( texEncStart );
	}
	if ( texEncDone ) {
		SDL_DestroySemaphore( texEncDone );
	}
	texEncStart = texEncDone = NULL;
}
