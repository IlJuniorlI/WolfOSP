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
tr_texcache.c -- WolfOSP: the parts of the texture cache that are the same in
opengl1 and rend2, linked into both. So nothing of either's tr_local.h is used
here, but for what both have: ri, glConfig and the imageLoaders. The settings
that go into a key, and the OpenGL calls, are in each one's tr_image.c, beside
what they are about.
*/

#include "../qcommon/q_shared.h"
#include "tr_public.h"
#include "qgl.h"
#include "tr_texcache.h"

// what is kept for an image, texCacheData_t and the blocks: raise it when
// that changes (the data of another version is not used, and replaced)
#define TEXCACHE_DATA_VERSION	2

extern refimport_t ri;
extern glconfig_t glConfig;

/*
=================
R_ImageLoader

The place in imageLoaders of the loader for NAME's extension, or -1
=================
*/
int R_ImageLoader( const char *name ) {
	const char *ext = COM_GetExtension( name );
	int i;

	for ( i = 0; i < numImageLoaders; i++ ) {
		if ( !Q_stricmp( ext, imageLoaders[i].ext ) ) {
			return i;
		}
	}
	return -1;
}

/*
================
R_ImageSource

The file R_LoadImage loads for NAME, found the same way (but for rend2's DDS
files). 1 for a file in a pk3, which gives SOURCE its size and CRC-32; 0 for
one in a folder, whose contents are only known by reading it; -1 for none.
================
*/
int R_ImageSource( const char *name, imageSource_t *source ) {
	char localName[MAX_QPATH];
	int i, orgLoader, found;

	// names cut to MAX_QPATH could name another file than R_LoadImage reads
	// (the file system takes longer ones): such an image isn't kept
	if ( strlen( name ) >= MAX_QPATH ) {
		return 0;
	}
	Q_strncpyz( localName, name, MAX_QPATH );

	orgLoader = R_ImageLoader( name );
	if ( orgLoader >= 0 ) {
		Q_strncpyz( source->file, name, MAX_QPATH );
		found = ri.FS_FileSource( source->file, &source->len, &source->crc, &source->pak );
		if ( found >= 0 ) {
			return found;
		}
		COM_StripExtension( name, localName, MAX_QPATH );
	}

	for ( i = 0; i < numImageLoaders; i++ ) {
		if ( i == orgLoader ) {
			continue;
		}
		if ( strlen( localName ) + 1 + strlen( imageLoaders[i].ext ) >= MAX_QPATH ) {
			return 0;
		}
		Com_sprintf( source->file, MAX_QPATH, "%s.%s", localName, imageLoaders[i].ext );
		found = ri.FS_FileSource( source->file, &source->len, &source->crc, &source->pak );
		if ( found >= 0 ) {
			return found;
		}
	}
	return -1;
}

/*
================
R_LoadImageSource

Loads the file SOURCE names, and no other, and says whether its image may be
kept. Where it doesn't load (a damaged file, or one too large for the zone)
R_LoadImage may take another, and where reading it found it damaged, the same
key would be that of the whole file, once the player has replaced the pk3.
================
*/
qboolean R_LoadImageSource( const imageSource_t *source, byte **pic, int *width, int *height ) {
	imageSource_t read = *source;

	imageLoaders[R_ImageLoader( source->file )].ImageLoader( source->file, pic, width, height );
	return *pic && ri.FS_FileSource( source->file, &read.len, &read.crc, &read.pak ) == 1;
}

/*
================
R_TexLevels

The levels of an image of WIDTH x HEIGHT pixels compressed into FORMAT, with
MIPMAP down to 1x1. qfalse when the renderers don't compress into FORMAT.
================
*/
qboolean R_TexLevels( texLevels_t *levels, int format, int width, int height, qboolean mipmap ) {
	int blockSize, i;

	switch ( format ) {
#ifndef USE_OPENGLES
	case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:		// opengl1's opaque images
	case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:		// rend2's
		blockSize = 8;
		break;
	case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
	case GL_COMPRESSED_RGBA_BPTC_UNORM_ARB:
	case GL_COMPRESSED_RG_RGTC2:				// rend2's normal maps
		blockSize = 16;
		break;
#endif
	default:
		return qfalse;
	}

	levels->num = levels->total = 0;
	for ( ;; ) {
		i = levels->num++;
		levels->widths[i] = width;
		levels->heights[i] = height;
		levels->sizes[i] = ( ( width + 3 ) / 4 ) * ( ( height + 3 ) / 4 ) * blockSize;
		levels->total += levels->sizes[i];
		if ( !mipmap || ( width == 1 && height == 1 ) ) {
			return qtrue;
		}
		width = MAX( 1, width >> 1 );
		height = MAX( 1, height >> 1 );
	}
}

void TCK_Add( texCacheKey_t *key, const void *data, int len ) {
	if ( key->len + len > sizeof( key->data ) ) {
		key->full = qtrue;
		return;
	}
	Com_Memcpy( key->data + key->len, data, len );
	key->len += len;
}

void TCK_String( texCacheKey_t *key, const char *s ) {
	TCK_Add( key, s, strlen( s ) + 1 );
}

void TCK_Int( texCacheKey_t *key, int i ) {
	i = LittleLong( i );
	TCK_Add( key, &i, sizeof( i ) );
}

/*
================
TCK_Begin

Begins KEY with what is in both renderers' keys: who makes the blocks, and
from what. RENDERER and VERSION are the renderer's own.
================
*/
void TCK_Begin( texCacheKey_t *key, const char *renderer, int version, const char *name,
		const imageSource_t *source, int type, int flags ) {
	const char *encoder = ri.TexEncoder();

	key->len = 0;
	key->full = qfalse;
	TCK_String( key, renderer );
	TCK_Int( key, version );
	// the card and driver (GL_VERSION holds the driver's version)
	TCK_String( key, glConfig.vendor_string );
	TCK_String( key, glConfig.renderer_string );
	TCK_String( key, glConfig.version_string );
	// who compresses it: the engine's encoder, or the driver
	TCK_String( key, encoder ? encoder : "driver" );
	// the image and its file
	TCK_String( key, name );
	TCK_String( key, source->file );
	TCK_Int( key, source->len );
	TCK_Int( key, (int)source->crc );
	TCK_Int( key, source->pak );
	TCK_Int( key, type );
	TCK_Int( key, flags );
}

/*
================
R_TexCacheNew

Memory from the zone for what the cache keeps for an image (see
texCacheData_t), the blocks of LEVELS to be filled in; NULL when FORMAT isn't
one that is kept, or there is no room for it.
================
*/
texCacheData_t *R_TexCacheNew( texLevels_t *levels, int width, int height, int uploadWidth, int uploadHeight,
		int internalFormat, qboolean mipmap ) {
	texCacheData_t *data;

	if ( !R_TexLevels( levels, internalFormat, uploadWidth, uploadHeight, mipmap ) ) {
		return NULL;
	}
	data = ri.Z_TryMalloc( sizeof( *data ) + levels->total );
	if ( data ) {
		data->version = TEXCACHE_DATA_VERSION;
		data->width = width;
		data->height = height;
		data->uploadWidth = uploadWidth;
		data->uploadHeight = uploadHeight;
		data->internalFormat = internalFormat;
		data->mipmap = mipmap;
	}
	return data;
}

/*
================
R_TexCacheLoad

What the cache keeps under KEY, to ri.Free, or NULL when it has nothing. It
holds the blocks of all its levels exactly, so an upload reads no more.
================
*/
texCacheData_t *R_TexCacheLoad( const texCacheKey_t *key ) {
	texCacheData_t *data;
	texLevels_t levels;
	int len;

	data = ri.TexCache_Read( key->data, key->len, &len );
	if ( !data ) {
		return NULL;
	}
	if ( len > sizeof( *data ) && data->version == TEXCACHE_DATA_VERSION &&
		 data->width > 0 && data->height > 0 &&
		 data->uploadWidth > 0 && data->uploadWidth <= 32768 &&		// (the sizes' sum fits an int)
		 data->uploadHeight > 0 && data->uploadHeight <= 32768 &&
		 R_TexLevels( &levels, data->internalFormat, data->uploadWidth, data->uploadHeight, data->mipmap ) &&
		 len == sizeof( *data ) + levels.total ) {
		return data;
	}
	ri.Free( data );
	return NULL;
}
