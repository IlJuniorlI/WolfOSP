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

// tr_texcache.h -- WolfOSP: the parts of the texture cache (see tr_image.c)
// that are the same in opengl1 and rend2; tr_texcache.c is linked into both

#ifndef __TR_TEXCACHE_H
#define __TR_TEXCACHE_H

typedef struct
{
	char *ext;
	void (*ImageLoader)( const char *, unsigned char **, int *, int * );
} imageExtToLoaderMap_t;

// the renderer's own (tr_image.c)
extern const imageExtToLoaderMap_t imageLoaders[];
extern const int numImageLoaders;

int R_ImageLoader( const char *name );

// the file an image is made from, as its pk3 gives it
typedef struct {
	char file[MAX_QPATH];
	int len;
	unsigned crc;
	int pak;						// the pk3's checksum
} imageSource_t;

int R_ImageSource( const char *name, imageSource_t *source );
qboolean R_LoadImageSource( const imageSource_t *source, byte **pic, int *width, int *height );

// the levels of a compressed image
typedef struct {
	int num;
	int widths[TEXENC_MAX_LEVELS], heights[TEXENC_MAX_LEVELS];
	int sizes[TEXENC_MAX_LEVELS];	// of their blocks, in bytes
	int total;						// the sum of the sizes
} texLevels_t;

qboolean R_TexLevels( texLevels_t *levels, int format, int width, int height, qboolean mipmap );

// what an image is kept under: everything that makes its blocks what they are
typedef struct {
	byte data[TEXCACHE_MAX_KEY];
	int len;
	qboolean full;					// not all of it fit
} texCacheKey_t;

void TCK_Begin( texCacheKey_t *key, const char *renderer, int version, const char *name,
		const imageSource_t *source, int type, int flags );
void TCK_Add( texCacheKey_t *key, const void *data, int len );
void TCK_String( texCacheKey_t *key, const char *s );
void TCK_Int( texCacheKey_t *key, int i );

// what is kept: this, then the blocks of every level (R_TexLevels)
typedef struct {
	int version;
	int width, height;				// the image file's
	int uploadWidth, uploadHeight;	// level 0's
	int internalFormat;
	int mipmap;
} texCacheData_t;

texCacheData_t *R_TexCacheNew( texLevels_t *levels, int width, int height, int uploadWidth, int uploadHeight,
		int internalFormat, qboolean mipmap );
texCacheData_t *R_TexCacheLoad( const texCacheKey_t *key );

#endif
