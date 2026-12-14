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
cl_texenc_blocks.cpp -- WolfOSP: the texture encoders' calls, for cl_texenc.c

A row of 4x4 blocks of an image at a time, by code/bc7enc_rdo's encoders.
The blocks on the right and bottom edges of an image whose sides aren't a
multiple of 4 repeat its last column and row. Built, with code/bc7enc_rdo,
with SSE2 maths on 32-bit x86 (Makefile): cl_texenc.c calls it only on a
CPU with SSE2. Uses nothing of the engine's, nor the C++ library.
*/

#include <string.h>
#include "../bc7enc_rdo/bc7enc.h"
#include "../bc7enc_rdo/rgbcx.h"

extern "C" {
void TexEnc_InitBlocks( void );
void TexEnc_RowBC7( const unsigned char *rgba, int width, int height, int blockRow, unsigned char *out );
void TexEnc_RowDXT1( const unsigned char *rgba, int width, int height, int blockRow, unsigned char *out );
void TexEnc_RowDXT5( const unsigned char *rgba, int width, int height, int blockRow, unsigned char *out );
}

// rgbcx's levels go from 0 (as fast as stb_dxt) to 18; 10 left 13 % of dark
// blocks with a visible tint, where stb_dxt's best left 32 % and NVIDIA's
// driver 54 %
#define DXT_LEVEL	10

static bc7enc_compress_block_params bc7Params;

/*
=================
TexEnc_InitBlocks

The encoders' tables; before any other call.
=================
*/
void TexEnc_InitBlocks( void ) {
	bc7enc_compress_block_init();
	bc7enc_compress_block_params_init( &bc7Params );
	// the error in each channel as it is, as the driver and the texture packs
	// mean it (the default weighs it by how the eye sees it); no partitioned
	// modes (mode 1): 2 to 14 times slower for a small gain
	bc7enc_compress_block_params_init_linear_weights( &bc7Params );
	bc7Params.m_max_partitions = 0;
	rgbcx::init();
}

// the 4x4 block (BX, BY) of an image, RGBA pixels row by row
static void TexEnc_GetBlock( unsigned char *px, const unsigned char *rgba, int width, int height, int bx, int by ) {
	int r, c, x, y;
	const unsigned char *row;

	for ( r = 0; r < 4; r++ ) {
		y = by * 4 + r < height ? by * 4 + r : height - 1;
		row = rgba + (size_t)y * width * 4;
		if ( bx * 4 + 4 <= width ) {
			memcpy( px + r * 16, row + bx * 16, 16 );
			continue;
		}
		for ( c = 0; c < 4; c++ ) {
			x = bx * 4 + c < width ? bx * 4 + c : width - 1;
			memcpy( px + r * 16 + c * 4, row + x * 4, 4 );
		}
	}
}

void TexEnc_RowBC7( const unsigned char *rgba, int width, int height, int blockRow, unsigned char *out ) {
	unsigned char px[64];
	int bx, bw = ( width + 3 ) / 4;

	out += (size_t)blockRow * bw * 16;
	for ( bx = 0; bx < bw; bx++, out += 16 ) {
		TexEnc_GetBlock( px, rgba, width, height, bx, blockRow );
		bc7enc_compress_block( out, px, &bc7Params );
	}
}

// opaque images only: alpha is left out, and no block is a 3-colour one
// (which would decode differently in DXT5 and show black or holes in DXT1)
void TexEnc_RowDXT1( const unsigned char *rgba, int width, int height, int blockRow, unsigned char *out ) {
	unsigned char px[64];
	int bx, bw = ( width + 3 ) / 4;

	out += (size_t)blockRow * bw * 8;
	for ( bx = 0; bx < bw; bx++, out += 8 ) {
		TexEnc_GetBlock( px, rgba, width, height, bx, blockRow );
		rgbcx::encode_bc1( DXT_LEVEL, out, px, false, false );
	}
}

void TexEnc_RowDXT5( const unsigned char *rgba, int width, int height, int blockRow, unsigned char *out ) {
	unsigned char px[64];
	int bx, bw = ( width + 3 ) / 4;

	out += (size_t)blockRow * bw * 16;
	for ( bx = 0; bx < bw; bx++, out += 16 ) {
		TexEnc_GetBlock( px, rgba, width, height, bx, blockRow );
		rgbcx::encode_bc3( DXT_LEVEL, out, px );
	}
}
