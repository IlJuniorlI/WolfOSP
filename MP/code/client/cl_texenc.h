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
cl_texenc.h -- WolfOSP: what cl_texenc.c and cl_texenc_blocks.cpp share
*/

#ifndef CL_TEXENC_H
#define CL_TEXENC_H

// rgbcx's levels go from 0 (as fast as stb_dxt) to 18; 10 left 13 % of dark
// blocks with a visible tint, where stb_dxt's best left 32 % and NVIDIA's
// driver 54 %
#define DXT_LEVEL			10

// the encoders and what they are, for the texture cache's keys: raise the
// number when a change here, in cl_texenc_blocks.cpp or in code/bc7enc_rdo
// changes the blocks
#define TEXENC_STR( x )		#x
#define TEXENC_XSTR( x )	TEXENC_STR( x )
#define TEXENC_NAME			"WolfOSP texenc 1: bc7enc_rdo b9438627, bc7enc linear modes 5 6 7, rgbcx " TEXENC_XSTR( DXT_LEVEL )

#ifdef __cplusplus
extern "C" {
#endif

// the encoders' tables; before any other call
void TexEnc_InitBlocks( void );

// a row of BLOCKROW's 4x4 blocks of an image of WIDTH x HEIGHT RGBA pixels into
// OUT, which holds the image's blocks row by row
typedef void ( *texEncRow_t )( const unsigned char *rgba, int width, int height, int blockRow, unsigned char *out );
void TexEnc_RowBC7( const unsigned char *rgba, int width, int height, int blockRow, unsigned char *out );
void TexEnc_RowDXT1( const unsigned char *rgba, int width, int height, int blockRow, unsigned char *out );
void TexEnc_RowDXT5( const unsigned char *rgba, int width, int height, int blockRow, unsigned char *out );

#ifdef __cplusplus
}
#endif

#endif
