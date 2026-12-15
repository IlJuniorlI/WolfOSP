/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

#include "tr_local.h"

typedef struct
{
	char id[2];
	unsigned fileSize;
	unsigned reserved0;
	unsigned bitmapDataOffset;
	unsigned bitmapHeaderSize;
	unsigned width;
	unsigned height;
	unsigned short planes;
	unsigned short bitsPerPixel;
	unsigned compression;
	unsigned bitmapDataSize;
	unsigned hRes;
	unsigned vRes;
	unsigned colors;
	unsigned importantColors;
	unsigned char palette[256][4];
} BMPHeader_t;

// WolfOSP: a file it can't read is left out, with a warning (see LoadTGA_Fail)
#define LoadBMP_Fail( fmt, ... ) do { ri.Printf( PRINT_WARNING, "WARNING: LoadBMP: " fmt "\n", __VA_ARGS__ ); \
	ri.FS_FreeFile( buffer.v ); return; } while ( 0 )

void R_LoadBMP( const char *name, byte **pic, int *width, int *height )
{
	int		columns, rows;
	int		rowPad = 0;	// WolfOSP: the bytes after each row
	byte	alphas = 0;	// WolfOSP: a 32-bit BMP's alpha bytes, or'd
	qboolean	topDown;	// WolfOSP: rows from the top, a negative height
	unsigned	numPixels;
	byte	*pixbuf;
	int		row, column;
	byte	*buf_p;
	byte	*end;
	union {
		byte *b;
		void *v;
	} buffer;
	int		length;
	BMPHeader_t bmpHeader;
	byte		*bmpRGBA;

	*pic = NULL;

	if(width)
		*width = 0;

	if(height)
		*height = 0;

	//
	// load the file
	//
	length = ri.FS_ReadFile( ( char * ) name, &buffer.v);
	if (!buffer.b || length < 0) {
		return;
	}

	if (length < 54)
	{
		LoadBMP_Fail( "header too short (%s)", name );
	}

	buf_p = buffer.b;
	end = buffer.b + length;

	bmpHeader.id[0] = *buf_p++;
	bmpHeader.id[1] = *buf_p++;
	bmpHeader.fileSize = LittleLong( * ( int * ) buf_p );
	buf_p += 4;
	bmpHeader.reserved0 = LittleLong( * ( int * ) buf_p );
	buf_p += 4;
	bmpHeader.bitmapDataOffset = LittleLong( * ( int * ) buf_p );
	buf_p += 4;
	bmpHeader.bitmapHeaderSize = LittleLong( * ( int * ) buf_p );
	buf_p += 4;
	bmpHeader.width = LittleLong( * ( int * ) buf_p );
	buf_p += 4;
	bmpHeader.height = LittleLong( * ( int * ) buf_p );
	buf_p += 4;
	bmpHeader.planes = LittleShort( * ( short * ) buf_p );
	buf_p += 2;
	bmpHeader.bitsPerPixel = LittleShort( * ( short * ) buf_p );
	buf_p += 2;
	bmpHeader.compression = LittleLong( * ( int * ) buf_p );
	buf_p += 4;
	bmpHeader.bitmapDataSize = LittleLong( * ( int * ) buf_p );
	buf_p += 4;
	bmpHeader.hRes = LittleLong( * ( int * ) buf_p );
	buf_p += 4;
	bmpHeader.vRes = LittleLong( * ( int * ) buf_p );
	buf_p += 4;
	bmpHeader.colors = LittleLong( * ( int * ) buf_p );
	buf_p += 4;
	bmpHeader.importantColors = LittleLong( * ( int * ) buf_p );
	buf_p += 4;

	// WolfOSP: the palette follows the header, whose length the file gives
	// (a V4 or V5 one's is longer than 40), and holds as many colours as it
	// says, 256 for 0. It was read at 54, 1024 bytes of it: colours from
	// the wrong place, or "header too short" for a small file.
	if ( bmpHeader.bitsPerPixel == 8 )
	{
		int64_t start = 14 + (int64_t)MAX( bmpHeader.bitmapHeaderSize, 40 );
		int64_t colors = ( bmpHeader.colors && bmpHeader.colors < 256 ) ? bmpHeader.colors : 256;

		if (start + colors * 4 > length)
			LoadBMP_Fail( "header too short (%s)", name );

		Com_Memset( bmpHeader.palette, 0, sizeof( bmpHeader.palette ) );
		Com_Memcpy( bmpHeader.palette, buffer.b + start, colors * 4 );
	}

	// WolfOSP: as a number, not as buffer.b + the offset, which a large
	// one wrapped round in a 32-bit game, and the pixels were read from
	// outside the file
	if (bmpHeader.bitmapDataOffset > (unsigned)length)
	{
		LoadBMP_Fail( "invalid offset value in header (%s)", name );
	}

	buf_p = buffer.b + bmpHeader.bitmapDataOffset;

	if ( bmpHeader.id[0] != 'B' || bmpHeader.id[1] != 'M' )	// WolfOSP: not &&, which let "BX" in
	{
		LoadBMP_Fail( "only Windows-style BMP files supported (%s)", name );
	}
	if ( bmpHeader.fileSize != length )
	{
		LoadBMP_Fail( "header size does not match file size (%u vs. %u) (%s)", bmpHeader.fileSize, length, name );
	}
	if ( bmpHeader.compression != 0 )
	{
		LoadBMP_Fail( "only uncompressed BMP files supported (%s)", name );
	}
	if ( bmpHeader.bitsPerPixel < 8 )
	{
		LoadBMP_Fail( "monochrome and 4-bit BMP files not supported (%s)", name );
	}

	switch ( bmpHeader.bitsPerPixel )
	{
		case 8:
		case 16:
		case 24:
		case 32:
			break;
		default:
			LoadBMP_Fail( "illegal pixel_size '%hu' in file '%s'", bmpHeader.bitsPerPixel, name );
			break;
	}

	// WolfOSP: in 64 bits: -rows of a height of -0x80000000, and columns *
	// rows, overflowed an int (the size check still refused them)
	{
		int64_t w = (int)bmpHeader.width;
		int64_t h = (int)bmpHeader.height;

		topDown = h < 0;
		if ( h < 0 )
			h = -h;

		if ( w <= 0 || !h || w * h > 0x1FFFFFFF )	// 4*1FFFFFFF == 0x7FFFFFFC < 0x7FFFFFFF
		{
		  LoadBMP_Fail( "%s has an invalid image size", name);
		}

		columns = w;
		rows = h;
		numPixels = w * h;
	}
	// WolfOSP: against what is left of the file, in 64 bits: buf_p + the
	// size could wrap round, and numPixels * 32 overflow
	if((int64_t)numPixels * bmpHeader.bitsPerPixel / 8 > end - buf_p)
	{
	  LoadBMP_Fail( "file truncated (%s)", name);
	}

	// WolfOSP: a BMP's rows are padded to a multiple of 4 bytes, which the
	// loop didn't skip, and one whose rows aren't came out sheared. A file
	// too short for them, as no BMP should be, is read without, as before.
	{
		int64_t rowBytes = (int64_t)columns * bmpHeader.bitsPerPixel / 8;
		int64_t pad = ( ( rowBytes + 3 ) & ~3 ) - rowBytes;

		if ( ( rowBytes + pad ) * ( rows - 1 ) + rowBytes <= end - buf_p )
			rowPad = pad;
	}

	bmpRGBA = R_ImageMalloc( name, numPixels * 4 );	// WolfOSP: not Z_Malloc (see R_ImageMalloc)
	if ( !bmpRGBA ) {
		ri.FS_FreeFile( buffer.v );
		return;
	}

	if ( width ) 
		*width = columns;
	if ( height )
		*height = rows;

	*pic = bmpRGBA;


	for ( row = rows-1; row >= 0; row-- )
	{
		// WolfOSP: a top-down BMP's first row is the image's first too, and
		// it came out upside down
		pixbuf = bmpRGBA + ( topDown ? rows - 1 - row : row ) * columns * 4;

		for ( column = 0; column < columns; column++ )
		{
			unsigned char red, green, blue, alpha;
			int palIndex;
			unsigned short shortPixel;

			switch ( bmpHeader.bitsPerPixel )
			{
			case 8:
				palIndex = *buf_p++;
				*pixbuf++ = bmpHeader.palette[palIndex][2];
				*pixbuf++ = bmpHeader.palette[palIndex][1];
				*pixbuf++ = bmpHeader.palette[palIndex][0];
				*pixbuf++ = 0xff;
				break;
			case 16:
				// WolfOSP: from the file, not from the image it makes, which
				// it stepped 2 bytes on per pixel, and wrote past the end of
				shortPixel = buf_p[0] | ( buf_p[1] << 8 );
				buf_p += 2;
				*pixbuf++ = ( shortPixel & ( 31 << 10 ) ) >> 7;
				*pixbuf++ = ( shortPixel & ( 31 << 5 ) ) >> 2;
				*pixbuf++ = ( shortPixel & ( 31 ) ) << 3;
				*pixbuf++ = 0xff;
				break;

			case 24:
				blue = *buf_p++;
				green = *buf_p++;
				red = *buf_p++;
				*pixbuf++ = red;
				*pixbuf++ = green;
				*pixbuf++ = blue;
				*pixbuf++ = 255;
				break;
			case 32:
				blue = *buf_p++;
				green = *buf_p++;
				red = *buf_p++;
				alpha = *buf_p++;
				alphas |= alpha;
				*pixbuf++ = red;
				*pixbuf++ = green;
				*pixbuf++ = blue;
				*pixbuf++ = alpha;
				break;
			}
		}

		if ( row > 0 )
			buf_p += rowPad;	// WolfOSP
	}

	// WolfOSP: an uncompressed 32-bit BMP's fourth byte is unused, and most
	// programs write 0: with all 0 the image is opaque, not invisible
	// wherever it is blended (menus). One with alpha keeps it.
	if ( bmpHeader.bitsPerPixel == 32 && !alphas )
	{
		unsigned i;

		for ( i = 0; i < numPixels; i++ )
			bmpRGBA[i * 4 + 3] = 255;
	}

	ri.FS_FreeFile( buffer.v );

}
