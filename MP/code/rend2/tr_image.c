/*
===========================================================================

Return to Castle Wolfenstein multiplayer GPL Source Code
Copyright (C) 1999-2010 id Software LLC, a ZeniMax Media company. 

This file is part of the Return to Castle Wolfenstein multiplayer GPL Source Code (RTCW MP Source Code).  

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
// tr_image.c
#include "tr_local.h"

#include "tr_dsa.h"

// WolfOSP: threads and the CPU's SSE2 for the normal maps (R_MakeNormalMapFast)
#ifdef USE_LOCAL_HEADERS
#	include "SDL.h"
#else
#	include <SDL.h>
#endif

static byte			 s_intensitytable[256];
static unsigned char s_gammatable[256];

int		gl_filter_min = GL_LINEAR_MIPMAP_NEAREST;
int		gl_filter_max = GL_LINEAR;

#define FILE_HASH_SIZE		4096
static	image_t*		hashTable[FILE_HASH_SIZE];

/*
** R_GammaCorrect
*/
void R_GammaCorrect( byte *buffer, int bufSize ) {
	int i;

	for ( i = 0; i < bufSize; i++ ) {
		buffer[i] = s_gammatable[buffer[i]];
	}
}

typedef struct {
	char *name;
	int	minimize, maximize;
} textureMode_t;

textureMode_t modes[] = {
	{"GL_NEAREST", GL_NEAREST, GL_NEAREST},
	{"GL_LINEAR", GL_LINEAR, GL_LINEAR},
	{"GL_NEAREST_MIPMAP_NEAREST", GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST},
	{"GL_LINEAR_MIPMAP_NEAREST", GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR},
	{"GL_NEAREST_MIPMAP_LINEAR", GL_NEAREST_MIPMAP_LINEAR, GL_NEAREST},
	{"GL_LINEAR_MIPMAP_LINEAR", GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR}
};

/*
================
return a hash value for the filename
================
*/
static long generateHashValue( const char *fname ) {
	int		i;
	long	hash;
	char	letter;

	hash = 0;
	i = 0;
	while (fname[i] != '\0') {
		letter = tolower(fname[i]);
		if (letter =='.') break;				// don't include extension
		if (letter =='\\') letter = '/';		// damn path names
		hash+=(long)(letter)*(i+119);
		i++;
	}
	hash &= (FILE_HASH_SIZE-1);
	return hash;
}

/*
===============
GL_TextureMode
===============
*/
void GL_TextureMode( const char *string ) {
	int		i;
	image_t	*glt;

	for ( i=0 ; i< 6 ; i++ ) {
		if ( !Q_stricmp( modes[i].name, string ) ) {
			break;
		}
	}

	// hack to prevent trilinear from being set on voodoo,
	// because their driver freaks...
	if ( i == 5 && glConfig.hardwareType == GLHW_3DFX_2D3D ) {
		ri.Printf( PRINT_ALL, "Refusing to set trilinear on a voodoo.\n" );
		i = 3;
	}


	if ( i == 6 ) {
		ri.Printf (PRINT_ALL, "bad filter name\n");
		return;
	}

	gl_filter_min = modes[i].minimize;
	gl_filter_max = modes[i].maximize;

	// change all the existing mipmap texture objects
	for ( i = 0 ; i < tr.numImages ; i++ ) {
		glt = tr.images[ i ];
		if ( glt->flags & IMGFLAG_MIPMAP && !(glt->flags & IMGFLAG_CUBEMAP)) {
			qglTextureParameterfEXT(glt->texnum, GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, gl_filter_min);
			qglTextureParameterfEXT(glt->texnum, GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, gl_filter_max);
		}
	}
}

/*
===============
R_SumOfUsedImages
===============
*/
int R_SumOfUsedImages( void ) {
	int	total;
	int i, fc = ( tr.frameCount - 1 );

	total = 0;
	for ( i = 0; i < tr.numImages; i++ ) {
		if ( tr.images[i]->frameUsed == fc ) {
			total += tr.images[i]->uploadWidth * tr.images[i]->uploadHeight;
		}
	}

	return total;
}

/*
===============
R_ImageList_f
===============
*/
void R_ImageList_f( void ) {
	int i;
	int estTotalSize = 0;

	ri.Printf(PRINT_ALL, "\n      -w-- -h-- -type-- -size- --name-------\n");

	for ( i = 0 ; i < tr.numImages ; i++ )
	{
		image_t *image = tr.images[i];
		char *format = "????   ";
		char *sizeSuffix;
		int estSize;
		int displaySize;

		estSize = image->uploadHeight * image->uploadWidth;

		switch(image->internalFormat)
		{
			case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT:
				format = "sDXT1  ";
				// 64 bits per 16 pixels, so 4 bits per pixel
				estSize /= 2;
				break;
			case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT:
				format = "sDXT5  ";
				// 128 bits per 16 pixels, so 1 byte per pixel
				break;
			case GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_ARB:
				format = "sBPTC  ";
				// 128 bits per 16 pixels, so 1 byte per pixel
				break;
			case GL_COMPRESSED_RG_RGTC2:
				format = "RGTC2  ";
				// 128 bits per 16 pixels, so 1 byte per pixel
				break;
			case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
				format = "DXT1   ";
				// 64 bits per 16 pixels, so 4 bits per pixel
				estSize /= 2;
				break;
			case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
				format = "DXT1a  ";
				// 64 bits per 16 pixels, so 4 bits per pixel
				estSize /= 2;
				break;
			case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
				format = "DXT5   ";
				// 128 bits per 16 pixels, so 1 byte per pixel
				break;
			case GL_COMPRESSED_RGBA_BPTC_UNORM_ARB:
				format = "BPTC   ";
				// 128 bits per 16 pixels, so 1 byte per pixel
				break;
			case GL_RGB4_S3TC:
				format = "S3TC   ";
				// same as DXT1?
				estSize /= 2;
				break;
			case GL_RGBA16F:
				format = "RGBA16F";
				// 8 bytes per pixel
				estSize *= 8;
				break;
			case GL_RGBA16:
				format = "RGBA16 ";
				// 8 bytes per pixel
				estSize *= 8;
				break;
			case GL_RGBA4:
			case GL_RGBA8:
			case GL_RGBA:
				format = "RGBA   ";
				// 4 bytes per pixel
				estSize *= 4;
				break;
			case GL_LUMINANCE8:
			case GL_LUMINANCE:
				format = "L      ";
				// 1 byte per pixel?
				break;
			case GL_RGB5:
			case GL_RGB8:
			case GL_RGB:
				format = "RGB    ";
				// 3 bytes per pixel?
				estSize *= 3;
				break;
			case GL_LUMINANCE8_ALPHA8:
			case GL_LUMINANCE_ALPHA:
				format = "LA     ";
				// 2 bytes per pixel?
				estSize *= 2;
				break;
			case GL_SRGB_EXT:
			case GL_SRGB8_EXT:
				format = "sRGB   ";
				// 3 bytes per pixel?
				estSize *= 3;
				break;
			case GL_SRGB_ALPHA_EXT:
			case GL_SRGB8_ALPHA8_EXT:
				format = "sRGBA  ";
				// 4 bytes per pixel?
				estSize *= 4;
				break;
			case GL_SLUMINANCE_EXT:
			case GL_SLUMINANCE8_EXT:
				format = "sL     ";
				// 1 byte per pixel?
				break;
			case GL_SLUMINANCE_ALPHA_EXT:
			case GL_SLUMINANCE8_ALPHA8_EXT:
				format = "sLA    ";
				// 2 byte per pixel?
				estSize *= 2;
				break;
			case GL_DEPTH_COMPONENT16:
				format = "Depth16";
				// 2 bytes per pixel
				estSize *= 2;
				break;
			case GL_DEPTH_COMPONENT24:
				format = "Depth24";
				// 3 bytes per pixel
				estSize *= 3;
				break;
			case GL_DEPTH_COMPONENT:
			case GL_DEPTH_COMPONENT32:
				format = "Depth32";
				// 4 bytes per pixel
				estSize *= 4;
				break;
		}

		// mipmap adds about 50%
		if (image->flags & IMGFLAG_MIPMAP)
			estSize += estSize / 2;

		sizeSuffix = "b ";
		displaySize = estSize;

		if (displaySize > 1024)
		{
			displaySize /= 1024;
			sizeSuffix = "kb";
		}

		if (displaySize > 1024)
		{
			displaySize /= 1024;
			sizeSuffix = "Mb";
		}

		if (displaySize > 1024)
		{
			displaySize /= 1024;
			sizeSuffix = "Gb";
		}

		ri.Printf(PRINT_ALL, "%4i: %4ix%4i %s %4i%s %s\n", i, image->uploadWidth, image->uploadHeight, format, displaySize, sizeSuffix, image->imgName);
		estTotalSize += estSize;
	}

	ri.Printf (PRINT_ALL, " ---------\n");
	ri.Printf (PRINT_ALL, " approx %i bytes\n", estTotalSize);
	ri.Printf (PRINT_ALL, " %i total images\n\n", tr.numImages );
}

//=======================================================================

/*
================
ResampleTexture

Used to resample images in a more general than quartering fashion.

This will only be filtered properly if the resampled size
is greater than half the original size.

If a larger shrinking is needed, use the mipmap function 
before or after.
================
*/
static void ResampleTexture( byte *in, int inwidth, int inheight, byte *out,  
							int outwidth, int outheight ) {
	int		i, j;
	byte	*inrow, *inrow2;
	uint64_t	frac, fracstep;
	unsigned	*p1, *p2;
	byte	*pix1, *pix2, *pix3, *pix4;

	// WolfOSP: for any width (over 2048 it ended the load with
	// "ResampleTexture: max width"); in 32 bits the steps overflow from an
	// image 32768 wide on
	p1 = ri.Hunk_AllocateTempMemory(2*outwidth*sizeof(*p1));
	p2 = p1 + outwidth;

	fracstep = (uint64_t)inwidth*0x10000/outwidth;

	frac = fracstep>>2;
	for ( i=0 ; i<outwidth ; i++ ) {
		p1[i] = 4*(frac>>16);
		frac += fracstep;
	}
	frac = 3*(fracstep>>2);
	for ( i=0 ; i<outwidth ; i++ ) {
		p2[i] = 4*(frac>>16);
		frac += fracstep;
	}

	for (i=0 ; i<outheight ; i++) {
		inrow = in + 4*inwidth*(int)((i+0.25)*inheight/outheight);
		inrow2 = in + 4*inwidth*(int)((i+0.75)*inheight/outheight);
		for (j=0 ; j<outwidth ; j++) {
			pix1 = inrow + p1[j];
			pix2 = inrow + p2[j];
			pix3 = inrow2 + p1[j];
			pix4 = inrow2 + p2[j];
			*out++ = (pix1[0] + pix2[0] + pix3[0] + pix4[0])>>2;
			*out++ = (pix1[1] + pix2[1] + pix3[1] + pix4[1])>>2;
			*out++ = (pix1[2] + pix2[2] + pix3[2] + pix4[2])>>2;
			*out++ = (pix1[3] + pix2[3] + pix3[3] + pix4[3])>>2;
		}
	}
	ri.Hunk_FreeTempMemory(p1);
}

static void RGBAtoYCoCgA(const byte *in, byte *out, int width, int height)
{
	int x, y;

	for (y = 0; y < height; y++)
	{
		const byte *inbyte  = in  + y * width * 4;
		byte       *outbyte = out + y * width * 4;

		for (x = 0; x < width; x++)
		{
			byte r, g, b, a, rb2;

			r = *inbyte++;
			g = *inbyte++;
			b = *inbyte++;
			a = *inbyte++;
			rb2 = (r + b) >> 1;

			*outbyte++ = (g + rb2) >> 1;       // Y  =  R/4 + G/2 + B/4
			*outbyte++ = (r - b + 256) >> 1;   // Co =  R/2       - B/2
			*outbyte++ = (g - rb2 + 256) >> 1; // Cg = -R/4 + G/2 - B/4
			*outbyte++ = a;
		}
	}
}

static void YCoCgAtoRGBA(const byte *in, byte *out, int width, int height)
{
	int x, y;

	for (y = 0; y < height; y++)
	{
		const byte *inbyte  = in  + y * width * 4;
		byte       *outbyte = out + y * width * 4;

		for (x = 0; x < width; x++)
		{
			byte _Y, Co, Cg, a;

			_Y = *inbyte++;
			Co = *inbyte++;
			Cg = *inbyte++;
			a  = *inbyte++;

			*outbyte++ = CLAMP(_Y + Co - Cg,       0, 255); // R = Y + Co - Cg
			*outbyte++ = CLAMP(_Y      + Cg - 128, 0, 255); // G = Y + Cg
			*outbyte++ = CLAMP(_Y - Co - Cg + 256, 0, 255); // B = Y - Co - Cg
			*outbyte++ = a;
		}
	}
}


// uses a sobel filter to change a texture to a normal map
static void RGBAtoNormal(const byte *in, byte *out, int width, int height, qboolean clampToEdge)
{
	int x, y, max;

	// convert to heightmap, storing in alpha
	// same as converting to Y in YCoCg
	max = 1;
	for (y = 0; y < height; y++)
	{
		const byte *inbyte  = in  + y * width * 4;
		byte       *outbyte = out + y * width * 4 + 3;

		for (x = 0; x < width; x++)
		{
			byte result = (inbyte[0] >> 2) + (inbyte[1] >> 1) + (inbyte[2] >> 2);
			result = result * result / 255; // Make linear
			*outbyte = result;
			max = MAX(max, *outbyte);
			outbyte += 4;
			inbyte  += 4;
		}
	}

	// level out heights
	if (max < 255)
	{
		for (y = 0; y < height; y++)
		{
			byte *outbyte = out + y * width * 4 + 3;

			for (x = 0; x < width; x++)
			{
				*outbyte = *outbyte + (255 - max);
				outbyte += 4;
			}
		}
	}


	// now run sobel filter over height values to generate X and Y
	// then normalize
	for (y = 0; y < height; y++)
	{
		byte *outbyte = out + y * width * 4;

		for (x = 0; x < width; x++)
		{
			// 0 1 2
			// 3 4 5
			// 6 7 8

			byte s[9];
			int x2, y2, i;
			vec3_t normal;

			i = 0;
			for (y2 = -1; y2 <= 1; y2++)
			{
				int src_y = y + y2;

				if (clampToEdge)
				{
					src_y = CLAMP(src_y, 0, height - 1);
				}
				else
				{
					src_y = (src_y + height) % height;
				}


				for (x2 = -1; x2 <= 1; x2++)
				{
					int src_x = x + x2;

					if (clampToEdge)
					{
						src_x = CLAMP(src_x, 0, width - 1);
					}
					else
					{
						src_x = (src_x + width) % width;
					}

					s[i++] = *(out + (src_y * width + src_x) * 4 + 3);
				}
			}

			normal[0] =        s[0]            -     s[2]
						 + 2 * s[3]            - 2 * s[5]
						 +     s[6]            -     s[8];

			normal[1] =        s[0] + 2 * s[1] +     s[2]

						 -     s[6] - 2 * s[7] -     s[8];

			normal[2] = s[4] * 4;

			if (!VectorNormalize2(normal, normal))
			{
				VectorSet(normal, 0, 0, 1);
			}

			*outbyte++ = FloatToOffsetByte(normal[0]);
			*outbyte++ = FloatToOffsetByte(normal[1]);
			*outbyte++ = FloatToOffsetByte(normal[2]);
			outbyte++;
		}
	}
}

#define COPYSAMPLE(a,b) *(unsigned int *)(a) = *(unsigned int *)(b)

// based on Fast Curve Based Interpolation
// from Fast Artifacts-Free Image Interpolation (http://www.andreagiachetti.it/icbi/)
// assumes data has a 2 pixel thick border of clamped or wrapped data
// expects data to be a grid with even (0, 0), (2, 0), (0, 2), (2, 2) etc pixels filled
// only performs FCBI on specified component
static void DoFCBI(byte *in, byte *out, int width, int height, int component)
{
	int x, y;
	byte *outbyte, *inbyte;

	// copy in to out
	for (y = 2; y < height - 2; y += 2)
	{
		inbyte  = in  + (y * width + 2) * 4 + component;
		outbyte = out + (y * width + 2) * 4 + component;

		for (x = 2; x < width - 2; x += 2)
		{
			*outbyte = *inbyte;
			outbyte += 8;
			inbyte += 8;
		}
	}
	
	for (y = 3; y < height - 3; y += 2)
	{
		// diagonals
		//
		// NWp  - northwest interpolated pixel
		// NEp  - northeast interpolated pixel
		// NWd  - northwest first derivative
		// NEd  - northeast first derivative
		// NWdd - northwest second derivative
		// NEdd - northeast second derivative
		//
		// Uses these samples:
		//
		//         0
		//   - - a - b - -
		//   - - - - - - -
		//   c - d - e - f
		// 0 - - - - - - -
		//   g - h - i - j
		//   - - - - - - -
		//   - - k - l - -
		//
		// x+2 uses these samples:
		//
		//         0
		//   - - - - a - b - -
		//   - - - - - - - - -
		//   - - c - d - e - f
		// 0 - - - - - - - - -
		//   - - g - h - i - j
		//   - - - - - - - - -
		//   - - - - k - l - -
		//
		// so we can reuse 8 of them on next iteration
		//
		// a=b, c=d, d=e, e=f, g=h, h=i, i=j, k=l
		//
		// only b, f, j, and l need to be sampled on next iteration

		byte sa, sb, sc, sd, se, sf, sg, sh, si, sj, sk, sl;
		byte *line1, *line2, *line3, *line4;

		x = 3;

		// optimization one
		//                       SAMPLE2(sa, x-1, y-3);
		//SAMPLE2(sc, x-3, y-1); SAMPLE2(sd, x-1, y-1); SAMPLE2(se, x+1, y-1);
		//SAMPLE2(sg, x-3, y+1); SAMPLE2(sh, x-1, y+1); SAMPLE2(si, x+1, y+1);
		//                       SAMPLE2(sk, x-1, y+3);

		// optimization two
		line1 = in + ((y - 3) * width + (x - 1)) * 4 + component;
		line2 = in + ((y - 1) * width + (x - 3)) * 4 + component;
		line3 = in + ((y + 1) * width + (x - 3)) * 4 + component;
		line4 = in + ((y + 3) * width + (x - 1)) * 4 + component;

		//                                   COPYSAMPLE(sa, line1); line1 += 8;
		//COPYSAMPLE(sc, line2); line2 += 8; COPYSAMPLE(sd, line2); line2 += 8; COPYSAMPLE(se, line2); line2 += 8;
		//COPYSAMPLE(sg, line3); line3 += 8; COPYSAMPLE(sh, line3); line3 += 8; COPYSAMPLE(si, line3); line3 += 8;
		//                                   COPYSAMPLE(sk, line4); line4 += 8;

		                         sa = *line1; line1 += 8;
		sc = *line2; line2 += 8; sd = *line2; line2 += 8; se = *line2; line2 += 8;
		sg = *line3; line3 += 8; sh = *line3; line3 += 8; si = *line3; line3 += 8;
		                         sk = *line4; line4 += 8;

		outbyte = out + (y * width + x) * 4 + component;

		for ( ; x < width - 3; x += 2)
		{
			int NWd, NEd, NWp, NEp;

			// original
			//                       SAMPLE2(sa, x-1, y-3); SAMPLE2(sb, x+1, y-3);
			//SAMPLE2(sc, x-3, y-1); SAMPLE2(sd, x-1, y-1); SAMPLE2(se, x+1, y-1); SAMPLE2(sf, x+3, y-1);
			//SAMPLE2(sg, x-3, y+1); SAMPLE2(sh, x-1, y+1); SAMPLE2(si, x+1, y+1); SAMPLE2(sj, x+3, y+1);
			//                       SAMPLE2(sk, x-1, y+3); SAMPLE2(sl, x+1, y+3);

			// optimization one
			//SAMPLE2(sb, x+1, y-3);
			//SAMPLE2(sf, x+3, y-1);
			//SAMPLE2(sj, x+3, y+1);
			//SAMPLE2(sl, x+1, y+3);

			// optimization two
			//COPYSAMPLE(sb, line1); line1 += 8;
			//COPYSAMPLE(sf, line2); line2 += 8;
			//COPYSAMPLE(sj, line3); line3 += 8;
			//COPYSAMPLE(sl, line4); line4 += 8;

			sb = *line1; line1 += 8;
			sf = *line2; line2 += 8;
			sj = *line3; line3 += 8;
			sl = *line4; line4 += 8;

			NWp = sd + si;
			NEp = se + sh;
			NWd = abs(sd - si);
			NEd = abs(se - sh);

			if (NWd > 100 || NEd > 100 || abs(NWp-NEp) > 200)
			{
				if (NWd < NEd)
					*outbyte = NWp >> 1;
				else
					*outbyte = NEp >> 1;
			}
			else
			{
				int NWdd, NEdd;

				//NEdd = abs(sg + sd + sb - 3 * (se + sh) + sk + si + sf);
				//NWdd = abs(sa + se + sj - 3 * (sd + si) + sc + sh + sl);
				NEdd = abs(sg + sb - 3 * NEp + sk + sf + NWp);
				NWdd = abs(sa + sj - 3 * NWp + sc + sl + NEp);

				if (NWdd > NEdd)
					*outbyte = NWp >> 1;
				else
					*outbyte = NEp >> 1;
			}

			outbyte += 8;

			//                    COPYSAMPLE(sa, sb);
			//COPYSAMPLE(sc, sd); COPYSAMPLE(sd, se); COPYSAMPLE(se, sf);
			//COPYSAMPLE(sg, sh); COPYSAMPLE(sh, si); COPYSAMPLE(si, sj);
			//                    COPYSAMPLE(sk, sl);

			         sa = sb;
			sc = sd; sd = se; se = sf;
			sg = sh; sh = si; si = sj;
			         sk = sl;
		}
	}

	// hack: copy out to in again
	for (y = 3; y < height - 3; y += 2)
	{
		inbyte = out + (y * width + 3) * 4 + component;
		outbyte = in + (y * width + 3) * 4 + component;

		for (x = 3; x < width - 3; x += 2)
		{
			*outbyte = *inbyte;
			outbyte += 8;
			inbyte += 8;
		}
	}
	
	for (y = 2; y < height - 3; y++)
	{
		// horizontal & vertical
		//
		// hp  - horizontally interpolated pixel
		// vp  - vertically interpolated pixel
		// hd  - horizontal first derivative
		// vd  - vertical first derivative
		// hdd - horizontal second derivative
		// vdd - vertical second derivative
		// Uses these samples:
		//
		//       0
		//   - a - b -
		//   c - d - e
		// 0 - f - g -
		//   h - i - j
		//   - k - l -
		//
		// x+2 uses these samples:
		//
		//       0
		//   - - - a - b -
		//   - - c - d - e
		// 0 - - - f - g -
		//   - - h - i - j
		//   - - - k - l -
		//
		// so we can reuse 7 of them on next iteration
		//
		// a=b, c=d, d=e, f=g, h=i, i=j, k=l
		//
		// only b, e, g, j, and l need to be sampled on next iteration

		byte sa, sb, sc, sd, se, sf, sg, sh, si, sj, sk, sl;
		byte *line1, *line2, *line3, *line4, *line5;

		//x = (y + 1) % 2;
		x = (y + 1) % 2 + 2;
		
		// optimization one
		//            SAMPLE2(sa, x-1, y-2);
		//SAMPLE2(sc, x-2, y-1); SAMPLE2(sd, x,   y-1);
		//            SAMPLE2(sf, x-1, y  );
		//SAMPLE2(sh, x-2, y+1); SAMPLE2(si, x,   y+1);
		//            SAMPLE2(sk, x-1, y+2);

		line1 = in + ((y - 2) * width + (x - 1)) * 4 + component;
		line2 = in + ((y - 1) * width + (x - 2)) * 4 + component;
		line3 = in + ((y    ) * width + (x - 1)) * 4 + component;
		line4 = in + ((y + 1) * width + (x - 2)) * 4 + component;
		line5 = in + ((y + 2) * width + (x - 1)) * 4 + component;

		//                 COPYSAMPLE(sa, line1); line1 += 8;
		//COPYSAMPLE(sc, line2); line2 += 8; COPYSAMPLE(sd, line2); line2 += 8;
		//                 COPYSAMPLE(sf, line3); line3 += 8;
		//COPYSAMPLE(sh, line4); line4 += 8; COPYSAMPLE(si, line4); line4 += 8;
        //                 COPYSAMPLE(sk, line5); line5 += 8;

		             sa = *line1; line1 += 8;
		sc = *line2; line2 += 8; sd = *line2; line2 += 8;
		             sf = *line3; line3 += 8;
		sh = *line4; line4 += 8; si = *line4; line4 += 8;
		             sk = *line5; line5 += 8;

		outbyte = out + (y * width + x) * 4 + component;

		for ( ; x < width - 3; x+=2)
		{
			int hd, vd, hp, vp;

			//            SAMPLE2(sa, x-1, y-2); SAMPLE2(sb, x+1, y-2);
			//SAMPLE2(sc, x-2, y-1); SAMPLE2(sd, x,   y-1); SAMPLE2(se, x+2, y-1);
			//            SAMPLE2(sf, x-1, y  ); SAMPLE2(sg, x+1, y  );
			//SAMPLE2(sh, x-2, y+1); SAMPLE2(si, x,   y+1); SAMPLE2(sj, x+2, y+1);
			//            SAMPLE2(sk, x-1, y+2); SAMPLE2(sl, x+1, y+2);

			// optimization one
			//SAMPLE2(sb, x+1, y-2);
			//SAMPLE2(se, x+2, y-1);
			//SAMPLE2(sg, x+1, y  );
			//SAMPLE2(sj, x+2, y+1);
			//SAMPLE2(sl, x+1, y+2);

			//COPYSAMPLE(sb, line1); line1 += 8;
			//COPYSAMPLE(se, line2); line2 += 8;
			//COPYSAMPLE(sg, line3); line3 += 8;
			//COPYSAMPLE(sj, line4); line4 += 8;
			//COPYSAMPLE(sl, line5); line5 += 8;

			sb = *line1; line1 += 8;
			se = *line2; line2 += 8;
			sg = *line3; line3 += 8;
			sj = *line4; line4 += 8;
			sl = *line5; line5 += 8;

			hp = sf + sg; 
			vp = sd + si;
			hd = abs(sf - sg);
			vd = abs(sd - si);

			if (hd > 100 || vd > 100 || abs(hp-vp) > 200)
			{
				if (hd < vd)
					*outbyte = hp >> 1;
				else
					*outbyte = vp >> 1;
			}
			else
			{
				int hdd, vdd;

				//hdd = abs(sc[i] + sd[i] + se[i] - 3 * (sf[i] + sg[i]) + sh[i] + si[i] + sj[i]);
				//vdd = abs(sa[i] + sf[i] + sk[i] - 3 * (sd[i] + si[i]) + sb[i] + sg[i] + sl[i]);

				hdd = abs(sc + se - 3 * hp + sh + sj + vp);
				vdd = abs(sa + sk - 3 * vp + sb + sl + hp);

				if (hdd > vdd)
					*outbyte = hp >> 1;
				else 
					*outbyte = vp >> 1;
			}

			outbyte += 8;

			//          COPYSAMPLE(sa, sb);
			//COPYSAMPLE(sc, sd); COPYSAMPLE(sd, se);
			//          COPYSAMPLE(sf, sg);
			//COPYSAMPLE(sh, si); COPYSAMPLE(si, sj);
			//          COPYSAMPLE(sk, sl);
			    sa = sb;
			sc = sd; sd = se;
			    sf = sg;
			sh = si; si = sj;
			    sk = sl;
		}
	}
}

// Similar to FCBI, but throws out the second order derivatives for speed
static void DoFCBIQuick(byte *in, byte *out, int width, int height, int component)
{
	int x, y;
	byte *outbyte, *inbyte;

	// copy in to out
	for (y = 2; y < height - 2; y += 2)
	{
		inbyte  = in  + (y * width + 2) * 4 + component;
		outbyte = out + (y * width + 2) * 4 + component;

		for (x = 2; x < width - 2; x += 2)
		{
			*outbyte = *inbyte;
			outbyte += 8;
			inbyte += 8;
		}
	}

	for (y = 3; y < height - 4; y += 2)
	{
		byte sd, se, sh, si;
		byte *line2, *line3;

		x = 3;

		line2 = in + ((y - 1) * width + (x - 1)) * 4 + component;
		line3 = in + ((y + 1) * width + (x - 1)) * 4 + component;

		sd = *line2; line2 += 8;
		sh = *line3; line3 += 8;

		outbyte = out + (y * width + x) * 4 + component;

		for ( ; x < width - 4; x += 2)
		{
			int NWd, NEd, NWp, NEp;

			se = *line2; line2 += 8;
			si = *line3; line3 += 8;

			NWp = sd + si;
			NEp = se + sh;
			NWd = abs(sd - si);
			NEd = abs(se - sh);

			if (NWd < NEd)
				*outbyte = NWp >> 1;
			else
				*outbyte = NEp >> 1;

			outbyte += 8;

			sd = se;
			sh = si;
		}
	}

	// hack: copy out to in again
	for (y = 3; y < height - 3; y += 2)
	{
		inbyte  = out + (y * width + 3) * 4 + component;
		outbyte = in  + (y * width + 3) * 4 + component;

		for (x = 3; x < width - 3; x += 2)
		{
			*outbyte = *inbyte;
			outbyte += 8;
			inbyte += 8;
		}
	}
	
	for (y = 2; y < height - 3; y++)
	{
		byte sd, sf, sg, si;
		byte *line2, *line3, *line4;

		x = (y + 1) % 2 + 2;

		line2 = in + ((y - 1) * width + (x    )) * 4 + component;
		line3 = in + ((y    ) * width + (x - 1)) * 4 + component;
		line4 = in + ((y + 1) * width + (x    )) * 4 + component;

		outbyte = out + (y * width + x) * 4 + component;

		sf = *line3; line3 += 8;

		for ( ; x < width - 3; x+=2)
		{
			int hd, vd, hp, vp;

			sd = *line2; line2 += 8;
			sg = *line3; line3 += 8;
			si = *line4; line4 += 8;
			
			hp = sf + sg; 
			vp = sd + si;
			hd = abs(sf - sg);
			vd = abs(sd - si);

			if (hd < vd)
				*outbyte = hp >> 1;
			else
				*outbyte = vp >> 1;

			outbyte += 8;

			sf = sg;
		}
	}
}

// Similar to DoFCBIQuick, but just takes the average instead of checking derivatives
// as well, this operates on all four components
static void DoLinear(byte *in, byte *out, int width, int height)
{
	int x, y, i;
	byte *outbyte, *inbyte;

	// copy in to out
	for (y = 2; y < height - 2; y += 2)
	{
		x = 2;

		inbyte  = in  + (y * width + x) * 4;
		outbyte = out + (y * width + x) * 4;

		for ( ; x < width - 2; x += 2)
		{
			COPYSAMPLE(outbyte, inbyte);
			outbyte += 8;
			inbyte += 8;
		}
	}

	for (y = 1; y < height - 1; y += 2)
	{
		byte sd[4] = {0}, se[4] = {0}, sh[4] = {0}, si[4] = {0};
		byte *line2, *line3;

		x = 1;

		line2 = in + ((y - 1) * width + (x - 1)) * 4;
		line3 = in + ((y + 1) * width + (x - 1)) * 4;

		COPYSAMPLE(sd, line2); line2 += 8;
		COPYSAMPLE(sh, line3); line3 += 8;

		outbyte = out + (y * width + x) * 4;

		for ( ; x < width - 1; x += 2)
		{
			COPYSAMPLE(se, line2); line2 += 8;
			COPYSAMPLE(si, line3); line3 += 8;

			for (i = 0; i < 4; i++)
			{	
				*outbyte++ = (sd[i] + si[i] + se[i] + sh[i]) >> 2;
			}

			outbyte += 4;

			COPYSAMPLE(sd, se);
			COPYSAMPLE(sh, si);
		}
	}

	// hack: copy out to in again
	for (y = 1; y < height - 1; y += 2)
	{
		x = 1;

		inbyte  = out + (y * width + x) * 4;
		outbyte = in  + (y * width + x) * 4;

		for ( ; x < width - 1; x += 2)
		{
			COPYSAMPLE(outbyte, inbyte);
			outbyte += 8;
			inbyte += 8;
		}
	}
	
	for (y = 1; y < height - 1; y++)
	{
		byte sd[4], sf[4], sg[4], si[4];
		byte *line2, *line3, *line4;

		x = y % 2 + 1;

		line2 = in + ((y - 1) * width + (x    )) * 4;
		line3 = in + ((y    ) * width + (x - 1)) * 4;
		line4 = in + ((y + 1) * width + (x    )) * 4;

		COPYSAMPLE(sf, line3); line3 += 8;

		outbyte = out + (y * width + x) * 4;

		for ( ; x < width - 1; x += 2)
		{
			COPYSAMPLE(sd, line2); line2 += 8;
			COPYSAMPLE(sg, line3); line3 += 8;
			COPYSAMPLE(si, line4); line4 += 8;

			for (i = 0; i < 4; i++)
			{
				*outbyte++ = (sf[i] + sg[i] + sd[i] + si[i]) >> 2;
			}

			outbyte += 4;

			COPYSAMPLE(sf, sg);
		}
	}
}


static void ExpandHalfTextureToGrid( byte *data, int width, int height)
{
	int x, y;

	for (y = height / 2; y > 0; y--)
	{
		byte *outbyte = data + ((y * 2 - 1) * (width)     - 2) * 4;
		byte *inbyte  = data + (y           * (width / 2) - 1) * 4;

		for (x = width / 2; x > 0; x--)
		{
			COPYSAMPLE(outbyte, inbyte);

			outbyte -= 8;
			inbyte -= 4;
		}
	}
}

static void FillInNormalizedZ(const byte *in, byte *out, int width, int height)
{
	int x, y;

	for (y = 0; y < height; y++)
	{
		const byte *inbyte  = in  + y * width * 4;
		byte       *outbyte = out + y * width * 4;

		for (x = 0; x < width; x++)
		{
			byte nx, ny, nz, h;
			float fnx, fny, fll, fnz;

			nx = *inbyte++;
			ny = *inbyte++;
			inbyte++;
			h  = *inbyte++;

			fnx = OffsetByteToFloat(nx);
			fny = OffsetByteToFloat(ny);
			fll = 1.0f - fnx * fnx - fny * fny;
			if (fll >= 0.0f)
				fnz = (float)sqrt(fll);
			else
				fnz = 0.0f;

			nz = FloatToOffsetByte(fnz);

			*outbyte++ = nx;
			*outbyte++ = ny;
			*outbyte++ = nz;
			*outbyte++ = h;
		}
	}
}


// size must be even
#define WORKBLOCK_SIZE     128
#define WORKBLOCK_BORDER   4
#define WORKBLOCK_REALSIZE (WORKBLOCK_SIZE + WORKBLOCK_BORDER * 2)

// assumes that data has already been expanded into a 2x2 grid
static void FCBIByBlock(byte *data, int width, int height, qboolean clampToEdge, qboolean normalized)
{
	byte workdata[WORKBLOCK_REALSIZE * WORKBLOCK_REALSIZE * 4];
	byte outdata[WORKBLOCK_REALSIZE * WORKBLOCK_REALSIZE * 4];
	byte *inbyte, *outbyte;
	int x, y;
	int srcx, srcy;

	ExpandHalfTextureToGrid(data, width, height);

	for (y = 0; y < height; y += WORKBLOCK_SIZE)
	{
		for (x = 0; x < width; x += WORKBLOCK_SIZE)
		{
			int x2, y2;
			int workwidth, workheight, fullworkwidth, fullworkheight;

			workwidth =  MIN(WORKBLOCK_SIZE, width  - x);
			workheight = MIN(WORKBLOCK_SIZE, height - y);

			fullworkwidth =  workwidth  + WORKBLOCK_BORDER * 2;
			fullworkheight = workheight + WORKBLOCK_BORDER * 2;

			//memset(workdata, 0, WORKBLOCK_REALSIZE * WORKBLOCK_REALSIZE * 4);

			// fill in work block
			for (y2 = 0; y2 < fullworkheight; y2 += 2)
			{
				srcy = y + y2 - WORKBLOCK_BORDER;

				if (clampToEdge)
				{
					srcy = CLAMP(srcy, 0, height - 2);
				}
				else
				{
					srcy = (srcy + height) % height;
				}

				outbyte = workdata + y2   * fullworkwidth * 4;
				inbyte  = data     + srcy * width         * 4;		

				for (x2 = 0; x2 < fullworkwidth; x2 += 2)
				{
					srcx = x + x2 - WORKBLOCK_BORDER;

					if (clampToEdge)
					{
						srcx = CLAMP(srcx, 0, width - 2);
					}
					else
					{
						srcx = (srcx + width) % width;
					}

					COPYSAMPLE(outbyte, inbyte + srcx * 4);
					outbyte += 8;
				}
			}

			// submit work block
			DoLinear(workdata, outdata, fullworkwidth, fullworkheight);

			if (!normalized)
			{
				switch (r_imageUpsampleType->integer)
				{
					case 0:
						break;
					case 1:
						DoFCBIQuick(workdata, outdata, fullworkwidth, fullworkheight, 0);
						break;
					case 2:
					default:
						DoFCBI(workdata, outdata, fullworkwidth, fullworkheight, 0);
						break;
				}
			}
			else
			{
				switch (r_imageUpsampleType->integer)
				{
					case 0:
						break;
					case 1:
						DoFCBIQuick(workdata, outdata, fullworkwidth, fullworkheight, 0);
						DoFCBIQuick(workdata, outdata, fullworkwidth, fullworkheight, 1);
						break;
					case 2:
					default:
						DoFCBI(workdata, outdata, fullworkwidth, fullworkheight, 0);
						DoFCBI(workdata, outdata, fullworkwidth, fullworkheight, 1);
						break;
				}
			}

			// copy back work block
			for (y2 = 0; y2 < workheight; y2++)
			{
				inbyte = outdata + ((y2 + WORKBLOCK_BORDER) * fullworkwidth + WORKBLOCK_BORDER) * 4;
				outbyte = data +   ((y + y2)                * width         + x)                * 4;
				for (x2 = 0; x2 < workwidth; x2++)
				{
					COPYSAMPLE(outbyte, inbyte);
					outbyte += 4;
					inbyte += 4;
				}
			}
		}
	}
}
#undef COPYSAMPLE

/*
================
R_LightScaleTexture

Scale up the pixel values in a texture to increase the
lighting range
================
*/
void R_LightScaleTexture (byte *in, int inwidth, int inheight, qboolean only_gamma )
{
	if ( only_gamma )
	{
		if ( !glConfig.deviceSupportsGamma )
		{
			int		i, c;
			byte	*p;

			p = (byte *)in;

			c = inwidth*inheight;
			for (i=0 ; i<c ; i++, p+=4)
			{
				p[0] = s_gammatable[p[0]];
				p[1] = s_gammatable[p[1]];
				p[2] = s_gammatable[p[2]];
			}
		}
	}
	else
	{
		int		i, c;
		byte	*p;

		p = (byte *)in;

		c = inwidth*inheight;

		if ( glConfig.deviceSupportsGamma )
		{
			for (i=0 ; i<c ; i++, p+=4)
			{
				p[0] = s_intensitytable[p[0]];
				p[1] = s_intensitytable[p[1]];
				p[2] = s_intensitytable[p[2]];
			}
		}
		else
		{
			for (i=0 ; i<c ; i++, p+=4)
			{
				p[0] = s_gammatable[s_intensitytable[p[0]]];
				p[1] = s_gammatable[s_intensitytable[p[1]]];
				p[2] = s_gammatable[s_intensitytable[p[2]]];
			}
		}
	}
}


/*
================
R_RunImageJobs

WolfOSP: runs FN on each of NUMJOBS jobs of SIZE bytes, the first here and
the others in threads, and waits for them; a job whose thread didn't start
is done here too. For the normal maps, the RGTC2 packing and the gamma-correct
mipmaps, each split by rows; R_ImageJobs says how many jobs to make.
================
*/
// at most this many threads: a 1024x1024 normal map took 17 ms in one and
// 6 ms in 8 (SSE2, a 16-core CPU); more weren't measured, and this leaves
// CPUs to the driver and the sound
#define IMAGE_MAX_JOBS 8
// at least this many pixels a thread: about 1 ms of work, where starting a
// thread and waiting for it took some 0.035 ms
#define IMAGE_JOB_PIXELS ( 256 * 256 )

static int R_ImageJobs( int pixels, int rows )
{
	int numJobs = pixels / IMAGE_JOB_PIXELS;

	numJobs = MIN( numJobs, SDL_GetCPUCount() );
	numJobs = MIN( numJobs, rows );
	return CLAMP( numJobs, 1, IMAGE_MAX_JOBS );
}

static void R_RunImageJobs( SDL_ThreadFunction fn, void *jobs, int size, int numJobs )
{
	SDL_Thread *threads[IMAGE_MAX_JOBS];
	byte *job = jobs;
	int i;

	for ( i = 1; i < numJobs; i++ ) {
		threads[i] = SDL_CreateThread( fn, "image", job + i * size );
	}
	fn( job );
	for ( i = 1; i < numJobs; i++ ) {
		if ( threads[i] ) {
			SDL_WaitThread( threads[i], NULL );
		} else {
			fn( job + i * size );
		}
	}
}

// WolfOSP: one thread's rows of R_MipMapsRGB, from IN into OUT: a new buffer
// for more than one (a thread's rows would overwrite what another still
// reads), else IN itself
typedef struct {
	const byte *in;
	byte *out;
	int inWidth;			// over 1
	int y0, y1;				// the rows of OUT
	const float *lookup;
} mipMapsRGBJob_t;

static int SDLCALL R_MipMapsRGBRows( void *data )
{
	mipMapsRGBJob_t *job = data;
	int stride = job->inWidth * 4;
	int x, y, c;
	const byte *in, *in2;
	byte *out = job->out + job->y0 * ( job->inWidth >> 1 ) * 4;
	float total;

	for ( y = job->y0; y < job->y1; y++ ) {
		in = job->in + y * 2 * stride;
		in2 = in + stride;
		for ( x = job->inWidth >> 1; x; x-- ) {
			for ( c = 3; c; c--, in++, in2++ ) {
				total = job->lookup[*(in)]  + job->lookup[*(in + 4)]
				      + job->lookup[*(in2)] + job->lookup[*(in2 + 4)];

				*out++ = (byte)(powf(total, 1.0f / 2.2f) * 255.0f);
			}

			*out++ = (*(in) + *(in + 4) + *(in2) + *(in2 + 4)) >> 2; in += 5, in2 += 5;
		}
	}
	return 0;
}

/*
================
R_MipMapsRGB

Operates in place, quartering the size of the texture
Colors are gamma correct 
================
*/
static void R_MipMapsRGB( byte *in, int inWidth, int inHeight)
{
	int x, y, c;
	float total;
	static float downmipSrgbLookup[256];
	static int downmipSrgbLookupSet = 0;
	byte *out = in;

	if (!downmipSrgbLookupSet) {
		for (x = 0; x < 256; x++)
			downmipSrgbLookup[x] = powf(x / 255.0f, 2.2f) * 0.25f;
		downmipSrgbLookupSet = 1;
	}

	if (inWidth == 1 && inHeight == 1)
		return;

	if (inWidth == 1 || inHeight == 1) {
		for (x = (inWidth * inHeight) >> 1; x; x--) {
			for (c = 3; c; c--, in++) {
				total  = (downmipSrgbLookup[*(in)] + downmipSrgbLookup[*(in + 4)]) * 2.0f;

				*out++ = (byte)(powf(total, 1.0f / 2.2f) * 255.0f);
			}
			*out++ = (*(in) + *(in + 4)) >> 1; in += 5;
		}
		
		return;
	}

	// WolfOSP: split by rows over threads, into a new buffer, when it's big
	// enough to be worth it: 2 s of a rend2 load with the HD packs at
	// r_picmip 1. One thread does it in place, as before; the same sums, so
	// the same bytes. (An odd width, which only images without mipmaps and
	// over the largest size have here, slanted the picture.)
	{
		mipMapsRGBJob_t jobs[IMAGE_MAX_JOBS];
		int numJobs = R_ImageJobs( inWidth * inHeight / 4, inHeight / 2 );
		byte *half = numJobs > 1 ? ri.Z_TryMalloc( inWidth * inHeight ) : NULL;

		if ( !half ) {
			numJobs = 1;
		}
		for ( y = 0; y < numJobs; y++ ) {
			jobs[y].in = in;
			jobs[y].out = half ? half : in;
			jobs[y].inWidth = inWidth;
			jobs[y].y0 = inHeight / 2 * y / numJobs;
			jobs[y].y1 = inHeight / 2 * ( y + 1 ) / numJobs;
			jobs[y].lookup = downmipSrgbLookup;
		}
		R_RunImageJobs( R_MipMapsRGBRows, jobs, sizeof( jobs[0] ), numJobs );
		if ( half ) {
			Com_Memcpy( in, half, ( inWidth >> 1 ) * ( inHeight >> 1 ) * 4 );
			ri.Free( half );
		}
	}
}


// WolfOSP: one thread's rows of R_MipMapBox
typedef struct {
	const byte *in;
	byte *out;
	int inWidth, inHeight;
	int y0, y1;				// the rows of OUT
} mipMapBoxJob_t;

static int SDLCALL R_MipMapBoxRows( void *data )
{
	mipMapBoxJob_t *job = data;
	int outWidth = MAX( 1, job->inWidth >> 1 );
	int x, y, c, x0, x1;
	const byte *row0, *row1;
	byte *out = job->out + (size_t)job->y0 * outWidth * 4;

	for ( y = job->y0; y < job->y1; y++ ) {
		row0 = job->in + (size_t)MIN( y * 2, job->inHeight - 1 ) * job->inWidth * 4;
		row1 = job->in + (size_t)MIN( y * 2 + 1, job->inHeight - 1 ) * job->inWidth * 4;
		for ( x = 0; x < outWidth; x++ ) {
			x0 = MIN( x * 2, job->inWidth - 1 ) * 4;
			x1 = MIN( x * 2 + 1, job->inWidth - 1 ) * 4;
			for ( c = 0; c < 4; c++ ) {
				*out++ = ( row0[x0 + c] + row0[x1 + c] + row1[x0 + c] + row1[x1 + c] + 2 ) >> 2;
			}
		}
	}
	return 0;
}

/*
================
R_MipMapBox

WolfOSP: the next level of IN (INWIDTH x INHEIGHT RGBA) into OUT, half the
size: each pixel the mean of the 2x2 it comes from (2x1 where IN is a pixel
wide or high), as glGenerateMipmap makes it. Split by rows over threads when
it's big enough.
================
*/
static void R_MipMapBox( const byte *in, int inWidth, int inHeight, byte *out )
{
	mipMapBoxJob_t jobs[IMAGE_MAX_JOBS];
	int outWidth = MAX( 1, inWidth >> 1 ), outHeight = MAX( 1, inHeight >> 1 );
	int numJobs = R_ImageJobs( outWidth * outHeight, outHeight ), i;

	for ( i = 0; i < numJobs; i++ ) {
		jobs[i].in = in;
		jobs[i].out = out;
		jobs[i].inWidth = inWidth;
		jobs[i].inHeight = inHeight;
		jobs[i].y0 = outHeight * i / numJobs;
		jobs[i].y1 = outHeight * ( i + 1 ) / numJobs;
	}
	R_RunImageJobs( R_MipMapBoxRows, jobs, sizeof( jobs[0] ), numJobs );
}

static void R_MipMapNormalHeight (const byte *in, byte *out, int width, int height, qboolean swizzle)
{
	int		i, j;
	int		row, skip;
	int sx = swizzle ? 3 : 0;
	int sa = swizzle ? 0 : 3;

	if ( width == 1 && height == 1 ) {
		return;
	}

	row = width * 4;
	// WolfOSP: an odd width's last pixel isn't read: each row began one pixel
	// before its own
	skip = row + (width & 1) * 4;
	width >>= 1;
	height >>= 1;
	
	for (i=0 ; i<height ; i++, in+=skip) {
		for (j=0 ; j<width ; j++, out+=4, in+=8) {
			vec3_t v;

			v[0] =  OffsetByteToFloat(in[sx      ]);
			v[1] =  OffsetByteToFloat(in[       1]);
			v[2] =  OffsetByteToFloat(in[       2]);

			v[0] += OffsetByteToFloat(in[sx    +4]);
			v[1] += OffsetByteToFloat(in[       5]);
			v[2] += OffsetByteToFloat(in[       6]);

			v[0] += OffsetByteToFloat(in[sx+row  ]);
			v[1] += OffsetByteToFloat(in[   row+1]);
			v[2] += OffsetByteToFloat(in[   row+2]);

			v[0] += OffsetByteToFloat(in[sx+row+4]);
			v[1] += OffsetByteToFloat(in[   row+5]);
			v[2] += OffsetByteToFloat(in[   row+6]);

			VectorNormalizeFast(v);

			//v[0] *= 0.25f;
			//v[1] *= 0.25f;
			//v[2] = 1.0f - v[0] * v[0] - v[1] * v[1];
			//v[2] = sqrt(MAX(v[2], 0.0f));

			out[sx] = FloatToOffsetByte(v[0]);
			out[1 ] = FloatToOffsetByte(v[1]);
			out[2 ] = FloatToOffsetByte(v[2]);
			out[sa] = MAX(MAX(in[sa], in[sa+4]), MAX(in[sa+row], in[sa+row+4]));
		}
	}
}

/*
================
R_RMSE
================
*/
#if 0 // FIXME
static float R_RMSE( byte *in, int width, int height ) {
	int i, j;
	float out, rmse, rtemp;
	int row;

	rmse = 0.0f;

	if ( width <= 32 || height <= 32 ) {
		return 9999.0f;
	}

	row = width * 4;

	width >>= 1;
	height >>= 1;

	for ( i = 0 ; i < height ; i++, in += row ) {
		for ( j = 0 ; j < width ; j++, out += 4, in += 8 ) {
			out = ( in[0] + in[4] + in[row + 0] + in[row + 4] ) >> 2;
			rtemp = ( ( fabs( out - in[0] ) + fabs( out - in[4] ) + fabs( out - in[row + 0] ) + fabs( out - in[row + 4] ) ) );
			rtemp = rtemp * rtemp;
			rmse += rtemp;
			out = ( in[1] + in[5] + in[row + 1] + in[row + 5] ) >> 2;
			rtemp = ( ( fabs( out - in[1] ) + fabs( out - in[5] ) + fabs( out - in[row + 1] ) + fabs( out - in[row + 5] ) ) );
			rtemp = rtemp * rtemp;
			rmse += rtemp;
			out = ( in[2] + in[6] + in[row + 2] + in[row + 6] ) >> 2;
			rtemp = ( ( fabs( out - in[2] ) + fabs( out - in[6] ) + fabs( out - in[row + 2] ) + fabs( out - in[row + 6] ) ) );
			rtemp = rtemp * rtemp;
			rmse += rtemp;
			out = ( in[3] + in[7] + in[row + 3] + in[row + 7] ) >> 2;
			rtemp = ( ( fabs( out - in[3] ) + fabs( out - in[7] ) + fabs( out - in[row + 3] ) + fabs( out - in[row + 7] ) ) );
			rtemp = rtemp * rtemp;
			rmse += rtemp;
		}
	}
	rmse = sqrt( rmse / ( height * width * 4 ) );
	return rmse;
}
#endif


/*
==================
R_BlendOverTexture

Apply a color blend over a set of pixels
==================
*/
static void R_BlendOverTexture( byte *data, int pixelCount, byte blend[4] ) {
	int		i;
	int		inverseAlpha;
	int		premult[3];

	inverseAlpha = 255 - blend[3];
	premult[0] = blend[0] * blend[3];
	premult[1] = blend[1] * blend[3];
	premult[2] = blend[2] * blend[3];

	for ( i = 0 ; i < pixelCount ; i++, data+=4 ) {
		data[0] = ( data[0] * inverseAlpha + premult[0] ) >> 9;
		data[1] = ( data[1] * inverseAlpha + premult[1] ) >> 9;
		data[2] = ( data[2] * inverseAlpha + premult[2] ) >> 9;
	}
}

byte	mipBlendColors[16][4] = {
	{0,0,0,0},
	{255,0,0,128},
	{0,255,0,128},
	{0,0,255,128},
	{255,0,0,128},
	{0,255,0,128},
	{0,0,255,128},
	{255,0,0,128},
	{0,255,0,128},
	{0,0,255,128},
	{255,0,0,128},
	{0,255,0,128},
	{0,0,255,128},
	{255,0,0,128},
	{0,255,0,128},
	{0,0,255,128},
};

static void RawImage_SwizzleRA( byte *data, int width, int height )
{
	int i;
	byte *ptr = data, swap;

	for (i=0; i<width*height; i++, ptr+=4)
	{
		// swap red and alpha
		swap = ptr[0];
		ptr[0] = ptr[3];
		ptr[3] = swap;
	}
}


/*
===============
RawImage_ScaleToPower2

===============
*/
static qboolean RawImage_ScaleToPower2( byte **data, int *inout_width, int *inout_height, imgType_t type, imgFlags_t flags, byte **resampledBuffer)
{
	int width =         *inout_width;
	int height =        *inout_height;
	int scaled_width;
	int scaled_height;
	qboolean picmip = flags & IMGFLAG_PICMIP;
	qboolean mipmap = flags & IMGFLAG_MIPMAP;
	qboolean clampToEdge = flags & IMGFLAG_CLAMPTOEDGE;
	qboolean scaled;
#if 0
	static int rmse_saved = 0;

	// do the root mean square error stuff first
	if ( r_rmse->value ) {
		while ( R_RMSE( *data, width, height ) < r_rmse->value ) {
			rmse_saved += ( height * width * 4 ) - ( ( width >> 1 ) * ( height >> 1 ) * 4 );
			*resampledBuffer = ri.Hunk_AllocateTempMemory( ( width >> 1 ) * ( height >> 1 ) * 4 );
			ResampleTexture( *data, width, height, *resampledBuffer, width >> 1, height >> 1 );
			*data = *resampledBuffer;
			width = width >> 1;
			height = height >> 1;
			ri.Printf( PRINT_ALL, "r_rmse of %f has saved %dkb\n", r_rmse->value, ( rmse_saved / 1024 ) );
		}
	}
#endif

	//
	// convert to exact power of 2 sizes
	//
	if (!mipmap)
	{
		scaled_width = width;
		scaled_height = height;
	}
	else
	{
		scaled_width = NextPowerOfTwo(width);
		scaled_height = NextPowerOfTwo(height);
	}

	if ( r_roundImagesDown->integer && scaled_width > width )
		scaled_width >>= 1;
	if ( r_roundImagesDown->integer && scaled_height > height )
		scaled_height >>= 1;

	// WolfOSP: not an image over the GL limit: its final size, halved to
	// the limit, came out smaller than the image copied into its buffer
	// (with r_imageUpsampleMaxSize over the limit)
	if ( picmip && data && resampledBuffer && r_imageUpsample->integer && 
	     scaled_width < r_imageUpsampleMaxSize->integer && scaled_height < r_imageUpsampleMaxSize->integer &&
	     scaled_width <= glConfig.maxTextureSize && scaled_height <= glConfig.maxTextureSize)
	{
		int finalwidth, finalheight;
		//int startTime, endTime;

		//startTime = ri.Milliseconds();

		finalwidth = scaled_width << r_imageUpsample->integer;
		finalheight = scaled_height << r_imageUpsample->integer;

		while ( finalwidth > r_imageUpsampleMaxSize->integer
			|| finalheight > r_imageUpsampleMaxSize->integer ) {
			finalwidth >>= 1;
			finalheight >>= 1;
		}

		while ( finalwidth > glConfig.maxTextureSize
			|| finalheight > glConfig.maxTextureSize ) {
			finalwidth >>= 1;
			finalheight >>= 1;
		}

		*resampledBuffer = ri.Hunk_AllocateTempMemory( finalwidth * finalheight * 4 );

		if (scaled_width != width || scaled_height != height)
			ResampleTexture (*data, width, height, *resampledBuffer, scaled_width, scaled_height);
		else
			Com_Memcpy(*resampledBuffer, *data, width * height * 4);

		if (type == IMGTYPE_COLORALPHA)
			RGBAtoYCoCgA(*resampledBuffer, *resampledBuffer, scaled_width, scaled_height);

		while (scaled_width < finalwidth || scaled_height < finalheight)
		{
			scaled_width <<= 1;
			scaled_height <<= 1;

			FCBIByBlock(*resampledBuffer, scaled_width, scaled_height, clampToEdge, (type == IMGTYPE_NORMAL || type == IMGTYPE_NORMALHEIGHT));
		}

		if (type == IMGTYPE_COLORALPHA)
			YCoCgAtoRGBA(*resampledBuffer, *resampledBuffer, scaled_width, scaled_height);
		else if (type == IMGTYPE_NORMAL || type == IMGTYPE_NORMALHEIGHT)
			FillInNormalizedZ(*resampledBuffer, *resampledBuffer, scaled_width, scaled_height);

		//endTime = ri.Milliseconds();

		//ri.Printf(PRINT_ALL, "upsampled %dx%d to %dx%d in %dms\n", width, height, scaled_width, scaled_height, endTime - startTime);

		*data = *resampledBuffer;
	}
	else if ( scaled_width != width || scaled_height != height )
	{
		if (data && resampledBuffer)
		{
			*resampledBuffer = ri.Hunk_AllocateTempMemory( scaled_width * scaled_height * 4 );
			ResampleTexture (*data, width, height, *resampledBuffer, scaled_width, scaled_height);
			*data = *resampledBuffer;
		}
	}

	width  = scaled_width;
	height = scaled_height;

	//
	// perform optional picmip operation
	//
	if ( picmip ) {
		scaled_width >>= r_picmip->integer;
		scaled_height >>= r_picmip->integer;
	}

	//
	// clamp to the current upper OpenGL limit
	// scale both axis down equally so we don't have to
	// deal with a half mip resampling
	//
	while ( scaled_width > glConfig.maxTextureSize
		|| scaled_height > glConfig.maxTextureSize ) {
		scaled_width >>= 1;
		scaled_height >>= 1;
	}

	//
	// clamp to minimum size
	//
	scaled_width  = MAX(1, scaled_width);
	scaled_height = MAX(1, scaled_height);

	scaled = (width != scaled_width) || (height != scaled_height);

	//
	// rescale texture to new size using existing mipmap functions
	//
	if (data)
	{
		while (width > scaled_width || height > scaled_height)
		{
			if (type == IMGTYPE_NORMAL || type == IMGTYPE_NORMALHEIGHT)
				R_MipMapNormalHeight(*data, *data, width, height, qfalse);
			else
				R_MipMapsRGB(*data, width, height);

			width  = MAX(1, width >> 1);
			height = MAX(1, height >> 1);
		}
	}

	*inout_width  = width;
	*inout_height = height;

	return scaled;
}


static qboolean RawImage_HasAlpha(const byte *scan, int numPixels)
{
	int i;

	if (!scan)
		return qtrue;

	for ( i = 0; i < numPixels; i++ )
	{
		if ( scan[i*4 + 3] != 255 ) 
		{
			return qtrue;
		}
	}

	return qfalse;
}

static GLenum RawImage_GetFormat(const byte *data, int numPixels, GLenum picFormat, qboolean lightMap, imgType_t type, imgFlags_t flags)
{
	int samples = 3;
	GLenum internalFormat = GL_RGB;
	qboolean forceNoCompression = (flags & IMGFLAG_NO_COMPRESSION);
	qboolean normalmap = (type == IMGTYPE_NORMAL || type == IMGTYPE_NORMALHEIGHT);

	if (picFormat != GL_RGBA8)
		return picFormat;

	if(normalmap)
	{
		if ((type == IMGTYPE_NORMALHEIGHT) && RawImage_HasAlpha(data, numPixels) && r_parallaxMapping->integer)
		{
			if (!forceNoCompression && glRefConfig.textureCompression & TCR_BPTC)
			{
				internalFormat = GL_COMPRESSED_RGBA_BPTC_UNORM_ARB;
			}
			else if (!forceNoCompression && glConfig.textureCompression == TC_S3TC_ARB)
			{
				internalFormat = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
			}
			else if ( r_texturebits->integer == 16 )
			{
				internalFormat = GL_RGBA4;
			}
			else if ( r_texturebits->integer == 32 )
			{
				internalFormat = GL_RGBA8;
			}
			else
			{
				internalFormat = GL_RGBA;
			}
		}
		else
		{
			if (!forceNoCompression && glRefConfig.textureCompression & TCR_RGTC)
			{
				internalFormat = GL_COMPRESSED_RG_RGTC2;
			}
			else if (!forceNoCompression && glRefConfig.textureCompression & TCR_BPTC)
			{
				internalFormat = GL_COMPRESSED_RGBA_BPTC_UNORM_ARB;
			}
			else if (!forceNoCompression && glConfig.textureCompression == TC_S3TC_ARB)
			{
				internalFormat = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
			}
			else if (r_texturebits->integer == 16)
			{
				internalFormat = GL_RGB5;
			}
			else if (r_texturebits->integer == 32)
			{
				internalFormat = GL_RGB8;
			}
			else
			{
				internalFormat = GL_RGB;
			}
		}
	}
	else if(lightMap)
	{
		// GL_LUMINANCE is not valid for OpenGL 3.2 Core context and
		// everything becomes solid black
		if(0 && r_greyscale->integer)
			internalFormat = GL_LUMINANCE;
		else
			internalFormat = GL_RGBA;
	}
	else
	{
		if (RawImage_HasAlpha(data, numPixels))
		{
			samples = 4;
		}

		// select proper internal format
		if ( samples == 3 )
		{
			if(0 && r_greyscale->integer)
			{
				if(r_texturebits->integer == 16 || r_texturebits->integer == 32)
					internalFormat = GL_LUMINANCE8;
				else
					internalFormat = GL_LUMINANCE;
			}
			else
			{
				if ( !forceNoCompression && (glRefConfig.textureCompression & TCR_BPTC) )
				{
					internalFormat = GL_COMPRESSED_RGBA_BPTC_UNORM_ARB;
				}
				else if ( !forceNoCompression && glConfig.textureCompression == TC_S3TC_ARB )
				{
					internalFormat = GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
				}
				else if ( !forceNoCompression && glConfig.textureCompression == TC_S3TC )
				{
					internalFormat = GL_RGB4_S3TC;
				}
				else if ( r_texturebits->integer == 16 )
				{
					internalFormat = GL_RGB5;
				}
				else if ( r_texturebits->integer == 32 )
				{
					internalFormat = GL_RGB8;
				}
				else
				{
					internalFormat = GL_RGB;
				}
			}
		}
		else if ( samples == 4 )
		{
			if(0 && r_greyscale->integer)
			{
				if(r_texturebits->integer == 16 || r_texturebits->integer == 32)
					internalFormat = GL_LUMINANCE8_ALPHA8;
				else
					internalFormat = GL_LUMINANCE_ALPHA;
			}
			else
			{
				if ( !forceNoCompression && (glRefConfig.textureCompression & TCR_BPTC) )
				{
					internalFormat = GL_COMPRESSED_RGBA_BPTC_UNORM_ARB;
				}
				else if ( !forceNoCompression && glConfig.textureCompression == TC_S3TC_ARB )
				{
					internalFormat = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
				}
				else if ( r_texturebits->integer == 16 )
				{
					internalFormat = GL_RGBA4;
				}
				else if ( r_texturebits->integer == 32 )
				{
					internalFormat = GL_RGBA8;
				}
				else
				{
					internalFormat = GL_RGBA;
				}
			}
		}
	}

	return internalFormat;
}

static void CompressMonoBlock(byte outdata[8], const byte indata[16])
{
	int hi, lo, diff, bias, outbyte, shift, i;
	byte *p = outdata;

	hi = lo = indata[0];
	for (i = 1; i < 16; i++)
	{
		hi = MAX(indata[i], hi);
		lo = MIN(indata[i], lo);
	}

	*p++ = hi;
	*p++ = lo;

	diff = hi - lo;

	if (diff == 0)
	{
		outbyte = (hi == 255) ? 255 : 0;

		for (i = 0; i < 6; i++)
			*p++ = outbyte;

		return;
	}

	bias = diff / 2 - lo * 7;
	outbyte = shift = 0;
	for (i = 0; i < 16; i++)
	{
		const byte fixIndex[8] = { 1, 7, 6, 5, 4, 3, 2, 0 };
		byte index = fixIndex[(indata[i] * 7 + bias) / diff];

		outbyte |= index << shift;
		shift += 3;
		if (shift >= 8)
		{
			*p++ = outbyte & 0xff;
			shift -= 8;
			outbyte >>= 8;
		}
	}
}

// WolfOSP: one thread's block rows of RawImage_UploadToRgtc2Texture
typedef struct {
	const byte *data;
	byte *out;
	int width, height;
	int by0, by1;			// block rows
} rgtc2Job_t;

static int SDLCALL R_Rgtc2Rows( void *arg )
{
	rgtc2Job_t *job = arg;
	int width = job->width, height = job->height;
	int wBlocks = (width + 3) / 4;
	int iy, ix;
	const byte *data = job->data;
	byte *p = job->out + job->by0 * wBlocks * 16;

	for (iy = job->by0 * 4; iy < job->by1 * 4; iy += 4)
	{
		int oh = MIN(4, height - iy);

		for (ix = 0; ix < width; ix += 4)
		{
			byte workingData[16];
			int component;

			int ow = MIN(4, width - ix);

			for (component = 0; component < 2; component++)
			{
				int ox, oy;

				for (oy = 0; oy < oh; oy++)
					for (ox = 0; ox < ow; ox++)
						workingData[oy * 4 + ox] = data[((iy + oy) * width + ix + ox) * 4 + component];

				// dupe data to fill
				for (oy = 0; oy < 4; oy++)
					for (ox = (oy < oh) ? ow : 0; ox < 4; ox++)
						workingData[oy * 4 + ox] = workingData[(oy % oh) * 4 + ox % ow];

				CompressMonoBlock(p, workingData);
				p += 8;
			}
		}
	}
	return 0;
}

// WolfOSP: packs DATA into OUT, RGTC2SIZE( width, height ) bytes
#define RGTC2SIZE( w, h ) ( ( ( w ) + 3 ) / 4 * ( ( ( h ) + 3 ) / 4 ) * 16 )
static void RawImage_PackRgtc2(const byte *data, int width, int height, byte *out)
{
	int hBlocks, numJobs, i;
	rgtc2Job_t jobs[IMAGE_MAX_JOBS];

	hBlocks = (height + 3) / 4;

	// WolfOSP: split by block rows over threads, 1.2 s of a rend2 load with
	// the HD packs in one; the same blocks
	numJobs = R_ImageJobs(width * height, hBlocks);
	for (i = 0; i < numJobs; i++)
	{
		jobs[i].data = data;
		jobs[i].out = out;
		jobs[i].width = width;
		jobs[i].height = height;
		jobs[i].by0 = hBlocks * i / numJobs;
		jobs[i].by1 = hBlocks * (i + 1) / numJobs;
	}
	R_RunImageJobs(R_Rgtc2Rows, jobs, sizeof(jobs[0]), numJobs);
}

static void RawImage_UploadToRgtc2Texture(GLuint texture, int miplevel, int x, int y, int width, int height, byte *data)
{
	int size;
	byte *compressedData;

	size = RGTC2SIZE(width, height);

	compressedData = ri.Hunk_AllocateTempMemory(size);

	RawImage_PackRgtc2(data, width, height, compressedData);

	// FIXME: Won't work for x/y that aren't multiples of 4.
	qglCompressedTextureSubImage2DEXT(texture, GL_TEXTURE_2D, miplevel, x, y, width, height, GL_COMPRESSED_RG_RGTC2, size, compressedData);

	ri.Hunk_FreeTempMemory(compressedData);
}

static int CalculateMipSize(int width, int height, GLenum picFormat)
{
	int numBlocks = ((width + 3) / 4) * ((height + 3) / 4);
	int numPixels = width * height;

	switch (picFormat)
	{
		case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
		case GL_COMPRESSED_SRGB_S3TC_DXT1_EXT:
		case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
		case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT:
		case GL_COMPRESSED_RED_RGTC1:
		case GL_COMPRESSED_SIGNED_RED_RGTC1:
			return numBlocks * 8;

		case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
		case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT:
		case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
		case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT:
		case GL_COMPRESSED_RG_RGTC2:
		case GL_COMPRESSED_SIGNED_RG_RGTC2:
		case GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_ARB:
		case GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT_ARB:
		case GL_COMPRESSED_RGBA_BPTC_UNORM_ARB:
		case GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_ARB:
			return numBlocks * 16;

		case GL_RGBA8:
		case GL_SRGB8_ALPHA8_EXT:
			return numPixels * 4;

		case GL_RGBA16:
			return numPixels * 8;

		default:
			ri.Printf(PRINT_ALL, "Unsupported texture format %08x\n", picFormat);
			return 0;
	}

	return 0;
}


static GLenum PixelDataFormatFromInternalFormat(GLenum internalFormat)
{
	switch (internalFormat)
	{
		case GL_DEPTH_COMPONENT:
		case GL_DEPTH_COMPONENT16_ARB:
		case GL_DEPTH_COMPONENT24_ARB:
		case GL_DEPTH_COMPONENT32_ARB:
			return GL_DEPTH_COMPONENT;
		default:
			return GL_RGBA;
			break;
	}
}

// WolfOSP: the engine's encoder was to compress the image Upload32 just
// uploaded, but couldn't (no memory), so the driver did
static qboolean encodeFellBack;

/*
================
RawImage_EncodeUpload

WolfOSP: uploads DATA (WIDTH x HEIGHT RGBA8) to level 0 of TEXTURE, and with
MIPMAP the levels made from it, compressed into INTERNALFORMAT (BC7, DXT1 for
an opaque image, or DXT5) by the engine's encoder (client/cl_texenc.c), all
levels in one job. Before, the driver compressed level 0 inside
glTexSubImage2D and the others inside glGenerateMipmap, on one thread. The
mipmaps are made as glGenerateMipmap made them (R_MipMapBox). DATA is kept.
qfalse when nothing was done (no encoder, another format, no memory).
================
*/
static qboolean RawImage_EncodeUpload( GLuint texture, const byte *data, int width, int height, GLenum target, GLenum internalFormat, qboolean mipmap )
{
	const byte *pixels[TEXENC_MAX_LEVELS];
	byte *blocks[TEXENC_MAX_LEVELS];
	int widths[TEXENC_MAX_LEVELS], heights[TEXENC_MAX_LEVELS], sizes[TEXENC_MAX_LEVELS];
	int numLevels, blockSize, mipBytes = 0, blockBytes = 0, i;
	texEncFormat_t format;
	byte *buf, *p;

	switch ( internalFormat ) {
	case GL_COMPRESSED_RGBA_BPTC_UNORM_ARB:
		format = TEXENC_BC7;
		blockSize = 16;
		break;
	case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
	case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:		// an opaque image's
		format = TEXENC_DXT1;
		blockSize = 8;
		break;
	case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
		format = TEXENC_DXT5;
		blockSize = 16;
		break;
	default:
		return qfalse;
	}
	if ( !ri.TexEncoder() ) {
		return qfalse;
	}
	// from here on a failure leaves the driver to compress it, which the
	// texture cache's key doesn't name (R_CreateImage2Cached)
	encodeFellBack = qtrue;

	// the levels, as R_CreateImage2 made their storage
	for ( numLevels = 0; numLevels < TEXENC_MAX_LEVELS; ) {
		widths[numLevels] = width;
		heights[numLevels] = height;
		sizes[numLevels] = ( ( width + 3 ) / 4 ) * ( ( height + 3 ) / 4 ) * blockSize;
		blockBytes += sizes[numLevels];
		if ( numLevels ) {
			mipBytes += width * height * 4;
		}
		numLevels++;
		if ( !mipmap || ( width == 1 && height == 1 ) ) {
			break;
		}
		width = MAX( 1, width >> 1 );
		height = MAX( 1, height >> 1 );
	}

	// the mipmaps and every level's blocks; from the system, not the engine:
	// the zone is too small for an HD image's, and a full temp hunk would
	// end the game
	buf = malloc( mipBytes + blockBytes );
	if ( !buf ) {
		return qfalse;
	}
	pixels[0] = data;
	for ( i = 1, p = buf; i < numLevels; p += widths[i] * heights[i] * 4, i++ ) {
		R_MipMapBox( pixels[i - 1], widths[i - 1], heights[i - 1], p );
		if ( r_colorMipLevels->integer && i < ARRAY_LEN( mipBlendColors ) ) {
			R_BlendOverTexture( p, widths[i] * heights[i], mipBlendColors[i] );
		}
		pixels[i] = p;
	}
	for ( i = 0, p = buf + mipBytes; i < numLevels; p += sizes[i], i++ ) {
		blocks[i] = p;
	}

	if ( !ri.TexEncode( format, numLevels, pixels, widths, heights, blocks ) ) {
		free( buf );
		return qfalse;
	}
	for ( i = 0; i < numLevels; i++ ) {
		qglCompressedTextureSubImage2DEXT( texture, target, i, 0, 0, widths[i], heights[i], internalFormat, sizes[i], blocks[i] );
	}
	free( buf );
	encodeFellBack = qfalse;
	return qtrue;
}

/*
================
RawImage_UploadRgtc2Levels

WolfOSP: uploads the normal map DATA (WIDTH x HEIGHT RGBA8) to TEXTURE in
RGTC2, every level packed here (RawImage_UploadToRgtc2Texture) from a
mipmap made as glGenerateMipmap makes it (R_MipMapBox). Before, level 0
was packed here and glGenerateMipmap had the driver decode its blocks,
halve them and pack the levels again, on one thread. With the engine's
encoder only (r_textureEncoder 0 goes as before). DATA is kept. qfalse
when nothing was done. The blocks go in BUF too, not the temp hunk: a full
one would end the load with BUF lost.
================
*/
static qboolean RawImage_UploadRgtc2Levels( GLuint texture, byte *data, int width, int height )
{
	byte *levels[TEXENC_MAX_LEVELS];
	int widths[TEXENC_MAX_LEVELS], heights[TEXENC_MAX_LEVELS];
	int numLevels, mipBytes = 0, blockBytes, i;
	byte *buf, *p;

	if ( !ri.TexEncoder() ) {
		return qfalse;
	}
	encodeFellBack = qtrue;		// as in RawImage_EncodeUpload

	for ( numLevels = 0; numLevels < TEXENC_MAX_LEVELS; ) {
		widths[numLevels] = width;
		heights[numLevels] = height;
		if ( numLevels ) {
			mipBytes += width * height * 4;
		}
		numLevels++;
		if ( width == 1 && height == 1 ) {
			break;
		}
		width = MAX( 1, width >> 1 );
		height = MAX( 1, height >> 1 );
	}

	// from the system, as RawImage_EncodeUpload's; the mipmaps, then room
	// for the biggest level's blocks
	blockBytes = RGTC2SIZE( widths[0], heights[0] );
	buf = malloc( mipBytes + blockBytes );
	if ( !buf ) {
		return qfalse;
	}
	levels[0] = data;
	for ( i = 1, p = buf; i < numLevels; p += widths[i] * heights[i] * 4, i++ ) {
		R_MipMapBox( levels[i - 1], widths[i - 1], heights[i - 1], p );
		if ( r_colorMipLevels->integer && i < ARRAY_LEN( mipBlendColors ) ) {
			R_BlendOverTexture( p, widths[i] * heights[i], mipBlendColors[i] );
		}
		levels[i] = p;
	}
	for ( i = 0, p = buf + mipBytes; i < numLevels; i++ ) {
		RawImage_PackRgtc2( levels[i], widths[i], heights[i], p );
		qglCompressedTextureSubImage2DEXT( texture, GL_TEXTURE_2D, i, 0, 0, widths[i], heights[i], GL_COMPRESSED_RG_RGTC2,
			RGTC2SIZE( widths[i], heights[i] ), p );
	}
	free( buf );
	encodeFellBack = qfalse;
	return qtrue;
}

// WolfOSP: SUBTEXTURE when DATA is a part of the image, not all of it
static void RawImage_UploadTexture(GLuint texture, byte *data, int x, int y, int width, int height, GLenum target, GLenum picFormat, int numMips, GLenum internalFormat, imgType_t type, imgFlags_t flags, qboolean subtexture )
{
	GLenum dataFormat, dataType;
	qboolean rgtc = internalFormat == GL_COMPRESSED_RG_RGTC2;
	qboolean rgba8 = picFormat == GL_RGBA8 || picFormat == GL_SRGB8_ALPHA8_EXT;
	qboolean rgba = rgba8 || picFormat == GL_RGBA16;
	qboolean mipmap = !!(flags & IMGFLAG_MIPMAP);
	int size, miplevel;
	qboolean lastMip = qfalse;

	dataFormat = PixelDataFormatFromInternalFormat(internalFormat);
	dataType = picFormat == GL_RGBA16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE;

	// WolfOSP: compressed by the engine's encoder, every level, where the
	// driver would compress level 0 and glGenerateMipmap make the others (no
	// FBOs: CPU mipmaps, as before)
	if (rgba8 && !subtexture && numMips < 2 && target == GL_TEXTURE_2D && (!mipmap || glRefConfig.framebufferObject) &&
		RawImage_EncodeUpload(texture, data, width, height, target, internalFormat, mipmap))
		return;
	if (rgba8 && rgtc && mipmap && !subtexture && numMips < 2 && target == GL_TEXTURE_2D && glRefConfig.framebufferObject &&
		RawImage_UploadRgtc2Levels(texture, data, width, height))
		return;

	miplevel = 0;
	do
	{
		lastMip = (width == 1 && height == 1) || !mipmap;
		size = CalculateMipSize(width, height, picFormat);

		if (!rgba)
		{
			qglCompressedTextureSubImage2DEXT(texture, target, miplevel, x, y, width, height, picFormat, size, data);
		}
		else
		{
			if (rgba8 && miplevel != 0 && r_colorMipLevels->integer)
				R_BlendOverTexture((byte *)data, width * height, mipBlendColors[miplevel]);

			if (rgba8 && rgtc)
				RawImage_UploadToRgtc2Texture(texture, miplevel, x, y, width, height, data);
			else
				qglTextureSubImage2DEXT(texture, target, miplevel, x, y, width, height, dataFormat, dataType, data);
		}

		if (!lastMip && numMips < 2)
		{
			if (glRefConfig.framebufferObject)
			{
				qglGenerateTextureMipmapEXT(texture, target);
				break;
			}
			else if (rgba8)
			{
				if (type == IMGTYPE_NORMAL || type == IMGTYPE_NORMALHEIGHT)
					R_MipMapNormalHeight(data, data, width, height, glRefConfig.swizzleNormalmap);
				else
					R_MipMapsRGB(data, width, height);
			}
		}

		x >>= 1;
		y >>= 1;
		width = MAX(1, width >> 1);
		height = MAX(1, height >> 1);
		miplevel++;

		if (numMips > 1)
		{
			data += size;
			numMips--;
		}
	}
	while (!lastMip);
}


/*
===============
Upload32

===============
*/
static void Upload32(byte *data, int x, int y, int width, int height, GLenum picFormat, int numMips, image_t *image, qboolean scaled)
{
	int			i, c;
	byte		*scan;

	imgType_t type = image->type;
	imgFlags_t flags = image->flags;
	GLenum internalFormat = image->internalFormat;
	qboolean rgba8 = picFormat == GL_RGBA8 || picFormat == GL_SRGB8_ALPHA8_EXT;
	qboolean mipmap = !!(flags & IMGFLAG_MIPMAP) && (rgba8 || numMips > 1);
	qboolean cubemap = !!(flags & IMGFLAG_CUBEMAP);

	// These operations cannot be performed on non-rgba8 images.
	if (rgba8 && !cubemap)
	{
		c = width*height;
		scan = data;

		if (type == IMGTYPE_COLORALPHA)
		{
			if( r_greyscale->integer )
			{
				for ( i = 0; i < c; i++ )
				{
					byte luma = LUMA(scan[i*4], scan[i*4 + 1], scan[i*4 + 2]);
					scan[i*4] = luma;
					scan[i*4 + 1] = luma;
					scan[i*4 + 2] = luma;
				}
			}
			else if( r_greyscale->value )
			{
				for ( i = 0; i < c; i++ )
				{
					float luma = LUMA(scan[i*4], scan[i*4 + 1], scan[i*4 + 2]);
					scan[i*4] = LERP(scan[i*4], luma, r_greyscale->value);
					scan[i*4 + 1] = LERP(scan[i*4 + 1], luma, r_greyscale->value);
					scan[i*4 + 2] = LERP(scan[i*4 + 2], luma, r_greyscale->value);
				}
			}

			// This corresponds to what the OpenGL1 renderer does.
			if (!(flags & IMGFLAG_NOLIGHTSCALE) && (scaled || mipmap))
				R_LightScaleTexture(data, width, height, !mipmap);
		}

		if (glRefConfig.swizzleNormalmap && (type == IMGTYPE_NORMAL || type == IMGTYPE_NORMALHEIGHT))
			RawImage_SwizzleRA(data, width, height);
	}

	if (cubemap)
	{
		for (i = 0; i < 6; i++)
		{
			int w2 = width, h2 = height;
			RawImage_UploadTexture(image->texnum, data, x, y, width, height, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, picFormat, numMips, internalFormat, type, flags, qfalse);
			for (c = numMips; c; c--)
			{
				data += CalculateMipSize(w2, h2, picFormat);
				w2 = MAX(1, w2 >> 1);
				h2 = MAX(1, h2 >> 1);
			}
		}
	}
	else
	{
		qboolean part = x || y || width != image->uploadWidth || height != image->uploadHeight;

		RawImage_UploadTexture(image->texnum, data, x, y, width, height, GL_TEXTURE_2D, picFormat, numMips, internalFormat, type, flags, part);
	}

	GL_CheckErrors();
}


typedef struct texCacheKey_s texCacheKey_t;
typedef struct texCacheData_s texCacheData_t;
static void R_TexCacheStore( const texCacheKey_t *key, image_t *image );
static void R_TexCacheUpload( const texCacheData_t *cached, image_t *image );

/*
================
R_CreateImage2Cached

R_CreateImage2, uploading CACHED (texture cache data) in place of PIC when
it is set, and storing the upload in the cache under STOREKEY when it is
set. WolfOSP: R_CreateImage2 was this with both NULL.
================
*/
static image_t *R_CreateImage2Cached( const char *name, byte *pic, int width, int height, GLenum picFormat, int numMips, imgType_t type, imgFlags_t flags, int internalFormat, const texCacheData_t *cached, const texCacheKey_t *storeKey ) {
	byte       *resampledBuffer = NULL;
	image_t    *image;
	qboolean    isLightmap = qfalse, scaled = qfalse;
	long        hash;
	int         glWrapClampMode, mipWidth, mipHeight, miplevel;
	qboolean    rgba8 = picFormat == GL_RGBA8 || picFormat == GL_SRGB8_ALPHA8_EXT;
	qboolean    mipmap = !!(flags & IMGFLAG_MIPMAP);
	qboolean    cubemap = !!(flags & IMGFLAG_CUBEMAP);
	qboolean    picmip = !!(flags & IMGFLAG_PICMIP);
	qboolean    lastMip;
	GLenum textureTarget = cubemap ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
	GLenum dataFormat;

	if (strlen(name) >= MAX_QPATH ) {
		ri.Error (ERR_DROP, "R_CreateImage: \"%s\" is too long", name);
	}
	if ( !strncmp( name, "*lightmap", 9 ) ) {
		isLightmap = qtrue;
	}

	if ( tr.numImages == MAX_DRAWIMAGES ) {
		ri.Error( ERR_DROP, "R_CreateImage: MAX_DRAWIMAGES hit");
	}

	image = tr.images[tr.numImages] = ri.Hunk_Alloc( sizeof( image_t ), h_low );
	qglGenTextures(1, &image->texnum);
	tr.numImages++;

	image->type = type;
	image->flags = flags;

	strcpy (image->imgName, name);

	image->width = width;
	image->height = height;
	if (flags & IMGFLAG_CLAMPTOEDGE)
		glWrapClampMode = GL_CLAMP_TO_EDGE;
	else
		glWrapClampMode = GL_REPEAT;

	// WolfOSP: from the texture cache, its levels in place of all that makes
	// and uploads them
	if (cached)
	{
		R_TexCacheUpload(cached, image);
		internalFormat = image->internalFormat;
		goto parameters;
	}

	if (!internalFormat)
		internalFormat = RawImage_GetFormat(pic, width * height, picFormat, isLightmap, image->type, image->flags);

	image->internalFormat = internalFormat;

	// Possibly scale image before uploading.
	// if not rgba8 and uploading an image, skip picmips.
	if (!cubemap)
	{
		if (rgba8)
		{
			byte *unscaled = pic;
			int unscaledWidth = width, unscaledHeight = height;

			scaled = RawImage_ScaleToPower2(&pic, &width, &height, type, flags, &resampledBuffer);

			// WolfOSP: resampled into a new buffer, or shrunk in place
			// (picmip), it holds one level of its new size: a DDS's other
			// mipmaps are made again, not read past the buffer, or from the
			// wrong place in it
			if (pic != unscaled || width != unscaledWidth || height != unscaledHeight)
				numMips = 1;
		}
		else if (pic && picmip)
		{
			for (miplevel = r_picmip->integer; miplevel > 0 && numMips > 1; miplevel--, numMips--)
			{
				int size = CalculateMipSize(width, height, picFormat);
				width = MAX(1, width >> 1);
				height = MAX(1, height >> 1);
				pic += size;
			}
		}
	}

	image->uploadWidth = width;
	image->uploadHeight = height;

	// Allocate texture storage so we don't have to worry about it later.
	dataFormat = PixelDataFormatFromInternalFormat(internalFormat);
	mipWidth = width;
	mipHeight = height;
	miplevel = 0;
	do
	{
		lastMip = !mipmap || (mipWidth == 1 && mipHeight == 1);
		if (cubemap)
		{
			int i;

			for (i = 0; i < 6; i++)
				qglTextureImage2DEXT(image->texnum, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, miplevel, internalFormat, mipWidth, mipHeight, 0, dataFormat, GL_UNSIGNED_BYTE, NULL);
		}
		else
		{
			qglTextureImage2DEXT(image->texnum, GL_TEXTURE_2D, miplevel, internalFormat, mipWidth, mipHeight, 0, dataFormat, GL_UNSIGNED_BYTE, NULL);
		}

		mipWidth  = MAX(1, mipWidth >> 1);
		mipHeight = MAX(1, mipHeight >> 1);
		miplevel++;
	}
	while (!lastMip);

	// Upload data.
	encodeFellBack = qfalse;
	if (pic)
		Upload32(pic, 0, 0, width, height, picFormat, numMips, image, scaled);

	// WolfOSP: the blocks made, for the next load, when what made them is
	// what the key names
	if (storeKey && pic && !cubemap && !encodeFellBack)
		R_TexCacheStore(storeKey, image);

	if (resampledBuffer != NULL)
		ri.Hunk_FreeTempMemory(resampledBuffer);

parameters:
	// Set all necessary texture parameters.
	qglTextureParameterfEXT(image->texnum, textureTarget, GL_TEXTURE_WRAP_S, glWrapClampMode);
	qglTextureParameterfEXT(image->texnum, textureTarget, GL_TEXTURE_WRAP_T, glWrapClampMode);

	if (cubemap)
		qglTextureParameteriEXT(image->texnum, textureTarget, GL_TEXTURE_WRAP_R, glWrapClampMode);

	if (textureFilterAnisotropic && !cubemap)
		qglTextureParameteriEXT(image->texnum, textureTarget, GL_TEXTURE_MAX_ANISOTROPY_EXT,
			mipmap ? (GLint)Com_Clamp(1, maxAnisotropy, r_ext_max_anisotropy->integer) : 1);

	switch(internalFormat)
	{
		case GL_DEPTH_COMPONENT:
		case GL_DEPTH_COMPONENT16_ARB:
		case GL_DEPTH_COMPONENT24_ARB:
		case GL_DEPTH_COMPONENT32_ARB:
			// Fix for sampling depth buffer on old nVidia cards.
			// from http://www.idevgames.com/forums/thread-4141-post-34844.html#pid34844
			if ( !QGL_VERSION_ATLEAST( 3, 0 ) ) {
				qglTextureParameterfEXT(image->texnum, textureTarget, GL_DEPTH_TEXTURE_MODE, GL_LUMINANCE);
			}
			qglTextureParameterfEXT(image->texnum, textureTarget, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			qglTextureParameterfEXT(image->texnum, textureTarget, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			break;
		default:
			qglTextureParameterfEXT(image->texnum, textureTarget, GL_TEXTURE_MIN_FILTER, mipmap ? gl_filter_min : GL_LINEAR);
			qglTextureParameterfEXT(image->texnum, textureTarget, GL_TEXTURE_MAG_FILTER, mipmap ? gl_filter_max : GL_LINEAR);
			break;
	}

	GL_CheckErrors();

	hash = generateHashValue(name);
	image->next = hashTable[hash];
	hashTable[hash] = image;

	// Ridah
	image->hash = hash;

	return image;
}


/*
================
R_CreateImage2

Makes an image_t from PIC
================
*/
image_t *R_CreateImage2( const char *name, byte *pic, int width, int height, GLenum picFormat, int numMips, imgType_t type, imgFlags_t flags, int internalFormat ) {
	return R_CreateImage2Cached( name, pic, width, height, picFormat, numMips, type, flags, internalFormat, NULL, NULL );
}


/*
================
R_CreateImage

Wrapper for R_CreateImage2(), for the old parameters.
================
*/
image_t *R_CreateImage(const char *name, byte *pic, int width, int height, imgType_t type, imgFlags_t flags, int internalFormat)
{
	return R_CreateImage2(name, pic, width, height, GL_RGBA8, 0, type, flags, internalFormat);
}


void R_UpdateSubImage( image_t *image, byte *pic, int x, int y, int width, int height, GLenum picFormat )
{
	Upload32(pic, x, y, width, height, picFormat, 0, image, qfalse);
}

//===================================================================

// Prototype for dds loader function which isn't common to both renderers
void R_LoadDDS(const char *filename, byte **pic, int *width, int *height, GLenum *picFormat, int *numMips, int faces);

typedef struct
{
	char *ext;
	void (*ImageLoader)( const char *, unsigned char **, int *, int * );
} imageExtToLoaderMap_t;

// Note that the ordering indicates the order of preference used
// when there are multiple images of different formats available
static imageExtToLoaderMap_t imageLoaders[ ] =
{
	{ "png",  R_LoadPNG },
	{ "tga",  R_LoadTGA },
	{ "jpg",  R_LoadJPG },
	{ "jpeg", R_LoadJPG },
	{ "pcx",  R_LoadPCX },
	{ "bmp",  R_LoadBMP }
};

static int numImageLoaders = ARRAY_LEN( imageLoaders );

/*
=================
R_ImageMalloc

WolfOSP: memory for an image of the size its file gives, or NULL, with a
warning, when the zone has no room for it: the image is then left out, as
one that fails to load, where Z_Malloc ended the game. A pk3 from a server
can carry such a file: a JPEG or TGA of a few bytes can claim any size.
=================
*/
void *R_ImageMalloc( const char *name, int size ) {
	void *buf = ri.Z_TryMalloc( size );

	if ( !buf ) {
		ri.Printf( PRINT_WARNING, "WARNING: no room in the zone for the %i bytes of %s (com_zoneMegs): it is left out\n", size, name );
	}
	return buf;
}

/*
=================
R_ImageChangedOnUpload

WolfOSP: whether Upload32 changes the pixels of an RGBA image of TYPE and
FLAGS: r_greyscale, and R_LightScaleTexture's r_intensity and the gamma it
applies when the card's gamma can't be set. A DDS's blocks get none of that,
so for such an image R_LoadImage takes the DDS only when the image has no
other file: a DDS beside an image's TGA or JPEG (a map made for RtCW has
those, which 1.41 needs) looked darker or brighter than the rest of the map.
=================
*/
static qboolean R_ImageChangedOnUpload( imgType_t type, imgFlags_t flags ) {
	int i;

	if ( type != IMGTYPE_COLORALPHA || ( flags & IMGFLAG_CUBEMAP ) ) {
		return qfalse;
	}
	if ( r_greyscale->value ) {
		return qtrue;
	}
	if ( flags & IMGFLAG_NOLIGHTSCALE ) {
		return qfalse;
	}
	// r_intensity only on mipmapped images; the gamma on the others too,
	// when Upload32 resamples them, which isn't known before loading
	for ( i = 0; i < 256; i++ ) {
		if ( ( ( flags & IMGFLAG_MIPMAP ) && s_intensitytable[i] != i ) ||
			 ( !glConfig.deviceSupportsGamma && s_gammatable[i] != i ) ) {
			return qtrue;
		}
	}
	return qfalse;
}

/*
=================
R_DDSName

WolfOSP: the name of the image NAME's DDS: its image extension (a loader's,
or .dds) replaced by .dds, or .dds added. COM_StripExtension took any
extension off, so the normal map "light_m5.blend_n" of a light's
"light_m5.blend.tga" looked for "light_m5.dds", the light's own DDS, and
took it as a normal map.
=================
*/
static void R_DDSName( const char *name, char *ddsName, int size )
{
	const char *ext = COM_GetExtension( name );
	qboolean image = !Q_stricmp( ext, "dds" );
	int i;

	for ( i = 0; i < numImageLoaders && !image; i++ ) {
		image = !Q_stricmp( ext, imageLoaders[i].ext );
	}
	if ( image ) {
		COM_StripExtension( name, ddsName, size );
	} else {
		Q_strncpyz( ddsName, name, size );
	}
	Q_strcat( ddsName, size, ".dds" );
}

/*
=================
R_LoadImageDDS

The DDS of the image NAME, as R_LoadImage takes it.
=================
*/
static void R_LoadImageDDS( const char *name, byte **pic, int *width, int *height, GLenum *picFormat, int *numMips, int faces )
{
	char ddsName[MAX_QPATH];

	R_DDSName(name, ddsName, MAX_QPATH);

	if (!Q_stricmp(COM_GetExtension(name), "dds") || ri.FS_FileIsInPAK(ddsName, NULL) == 1)
		R_LoadDDS(ddsName, pic, width, height, picFormat, numMips, faces);

	// If loaded, we're done.
	if (*pic)
		return;

	// WolfOSP: else none of what it left: the size, format and mipmaps of
	// a DDS it refused (one the zone has no room for, see R_ImageMalloc,
	// or of a format it doesn't take) went with the next loader's image,
	// as those set only the image and its size
	*width = 0;
	*height = 0;
	*picFormat = GL_RGBA8;
	*numMips = 0;
}

/*
=================
R_LoadImage

Loads any of the supported image types into a canonical
32 bit format.

WolfOSP: FACES 6 for a cube map, which only a DDS made as one holds;
DDSLAST to take a DDS only when the image has no other file (see
R_ImageChangedOnUpload). The file it read, unless a DDS, in r_imageLoadedFrom.
=================
*/
static char r_imageLoadedFrom[MAX_QPATH];

void R_LoadImage( const char *name, byte **pic, int *width, int *height, GLenum *picFormat, int *numMips, int faces, qboolean ddsLast )
{
	qboolean orgNameFailed = qfalse;
	int orgLoader = -1;
	int i;
	char localName[ MAX_QPATH ];
	const char *ext;
	char *altName;

	*pic = NULL;
	*width = 0;
	*height = 0;
	*picFormat = GL_RGBA8;
	*numMips = 0;
	r_imageLoadedFrom[0] = '\0';

	Q_strncpyz( localName, name, MAX_QPATH );

	ext = COM_GetExtension( localName );

	// a name that asks for a .dds has no other file
	if ( !Q_stricmp( ext, "dds" ) || faces != 1 ) {
		ddsLast = qfalse;
	}

	// If compressed textures are enabled, try loading a DDS first, it'll load fastest
	// WolfOSP: for another image, only one a pk3 holds: a look in the pk3s'
	// indexes, where trying to open it searched the folders too, some 12,700
	// times a load with the HD packs, for none. A name that asks for a .dds
	// (the cube maps exportCubemaps writes) is still looked for everywhere.
	if (r_ext_compressed_textures->integer && !ddsLast)
	{
		R_LoadImageDDS(name, pic, width, height, picFormat, numMips, faces);
		if (*pic)
			return;
	}

	// WolfOSP: the other files hold one face, and a cube map's upload
	// (Upload32) read six, past the end of the image
	if (faces != 1)
		return;

	if( *ext )
	{
		// Look for the correct loader and use it
		for( i = 0; i < numImageLoaders; i++ )
		{
			if( !Q_stricmp( ext, imageLoaders[ i ].ext ) )
			{
				// Load
				imageLoaders[ i ].ImageLoader( localName, pic, width, height );
				break;
			}
		}

		// A loader was found
		if( i < numImageLoaders )
		{
			if( *pic == NULL )
			{
				// Loader failed, most likely because the file isn't there;
				// try again without the extension
				orgNameFailed = qtrue;
				orgLoader = i;
				COM_StripExtension( name, localName, MAX_QPATH );
			}
			else
			{
				// Something loaded
				Q_strncpyz( r_imageLoadedFrom, localName, sizeof( r_imageLoadedFrom ) );
				return;
			}
		}
	}

	// Try and find a suitable match using all
	// the image formats supported
	for( i = 0; i < numImageLoaders; i++ )
	{
		if (i == orgLoader)
			continue;

		altName = va( "%s.%s", localName, imageLoaders[ i ].ext );

		// Load
		imageLoaders[ i ].ImageLoader( altName, pic, width, height );

		if( *pic )
		{
			if( orgNameFailed )
			{
				ri.Printf( PRINT_DEVELOPER, "WARNING: %s not present, using %s instead\n",
						name, altName );
			}

			Q_strncpyz( r_imageLoadedFrom, altName, sizeof( r_imageLoadedFrom ) );
			break;
		}
	}

	// WolfOSP: the DDS, for an image with no other file
	if ( !*pic && ddsLast && r_ext_compressed_textures->integer )
	{
		R_LoadImageDDS( name, pic, width, height, picFormat, numMips, faces );
	}
}


/*
===============
R_MakeNormalMapStock

WolfOSP: rend2's own code for r_genNormalMaps, moved here from
R_FindImageFile: makes PIC's normal map in NORMALPIC and brightens PIC to
suit it. Used where R_MakeNormalMapFast can't be.
===============
*/
static void R_MakeNormalMapStock( byte *pic, byte *normalPic, int width, int height, qboolean clampToEdge )
{
	int x, y;

	RGBAtoNormal(pic, normalPic, width, height, clampToEdge);

#if 1
	// Brighten up the original image to work with the normal map
	RGBAtoYCoCgA(pic, pic, width, height);
	for (y = 0; y < height; y++)
	{
		byte *picbyte  = pic       + y * width * 4;
		byte *normbyte = normalPic + y * width * 4;
		for (x = 0; x < width; x++)
		{
			int div = MAX(normbyte[2] - 127, 16);
			picbyte[0] = CLAMP(picbyte[0] * 128 / div, 0, 255);
			picbyte  += 4;
			normbyte += 4;
		}
	}
	YCoCgAtoRGBA(pic, pic, width, height);
#else
	// Blur original image's luma to work with the normal map
	{
		byte *blurPic;

		RGBAtoYCoCgA(pic, pic, width, height);
		blurPic = ri.Malloc(width * height);

		for (y = 1; y < height - 1; y++)
		{
			byte *picbyte  = pic     + y * width * 4;
			byte *blurbyte = blurPic + y * width;

			picbyte += 4;
			blurbyte += 1;

			for (x = 1; x < width - 1; x++)
			{
				int result;

				result = *(picbyte - (width + 1) * 4) + *(picbyte - width * 4) + *(picbyte - (width - 1) * 4) +
				         *(picbyte -          1  * 4) + *(picbyte            ) + *(picbyte +          1  * 4) +
				         *(picbyte + (width - 1) * 4) + *(picbyte + width * 4) + *(picbyte + (width + 1) * 4);

				result /= 9;

				*blurbyte = result;
				picbyte += 4;
				blurbyte += 1;
			}
		}

		// FIXME: do borders

		for (y = 1; y < height - 1; y++)
		{
			byte *picbyte  = pic     + y * width * 4;
			byte *blurbyte = blurPic + y * width;

			picbyte += 4;
			blurbyte += 1;

			for (x = 1; x < width - 1; x++)
			{
				picbyte[0] = *blurbyte;
				picbyte += 4;
				blurbyte += 1;
			}
		}

		ri.Free(blurPic);

		YCoCgAtoRGBA(pic, pic, width, height);
	}
#endif
}

// WolfOSP: R_MakeNormalMapFast's threads (see there)
#if defined( __GNUC__ ) && defined( __i386__ )
// SSE2 for R_NormalMapPixels only, where the 32-bit build has x87 maths; the
// stack aligned for it, as a thread's stack on 32-bit Windows needn't be
#define NORMALMAP_SSE2 __attribute__(( target( "sse2,fpmath=sse" ), force_align_arg_pointer ))
#define NORMALMAP_NEEDS_SSE2 qtrue
#else
#define NORMALMAP_SSE2
#define NORMALMAP_NEEDS_SSE2 qfalse
#endif
#define NORMALMAP_FAST ( !NORMALMAP_NEEDS_SSE2 || SDL_HasSSE2() )

typedef struct {
	byte *pic;				// the texture: heights read from it, then brightened
	byte *heights;			// one byte a pixel, not yet levelled out
	byte *normalPic;
	int width, height;
	qboolean clampToEdge;
	int y0, y1;				// this part's rows
	int max;				// the highest height in these rows
	int add;				// levels the heights out, as RGBAtoNormal does
} normalMapJob_t;

// the first pass: a job's rows of heights, as RGBAtoNormal makes them, and
// their maximum
static int SDLCALL R_NormalMapHeights( void *data )
{
	normalMapJob_t *job = data;
	const byte *in = job->pic + job->y0 * job->width * 4;
	byte *heights = job->heights + job->y0 * job->width;
	int i, n = ( job->y1 - job->y0 ) * job->width;
	int max = 1;

	// as RGBAtoNormal: Y of YCoCg, made linear
	for ( i = 0; i < n; i++, in += 4 ) {
		byte result = ( in[0] >> 2 ) + ( in[1] >> 1 ) + ( in[2] >> 2 );

		result = result * result / 255;
		heights[i] = result;
		max = MAX( max, result );
	}
	job->max = max;
	return 0;
}

// the second pass: a job's rows of the normal map, from the heights of these
// rows and the next ones, and of the texture, brightened to suit
NORMALMAP_SSE2 static int SDLCALL R_NormalMapPixels( void *data )
{
	normalMapJob_t *job = data;
	int width = job->width, height = job->height;
	int x, y;

	for ( y = job->y0; y < job->y1; y++ ) {
		int up = y - 1, down = y + 1;
		const byte *hu, *hc, *hd;
		byte *out = job->normalPic + y * width * 4;
		byte *pic = job->pic + y * width * 4;

		if ( job->clampToEdge ) {
			up = MAX( up, 0 );
			down = MIN( down, height - 1 );
		} else {
			if ( up < 0 ) {
				up += height;
			}
			if ( down >= height ) {
				down -= height;
			}
		}
		hu = job->heights + up * width;
		hc = job->heights + y * width;
		hd = job->heights + down * width;

		for ( x = 0; x < width; x++, out += 4, pic += 4 ) {
			int left = x - 1, right = x + 1;
			int level, div, r, g, b, rb2, Y, Co, Cg;
			float nx, ny, nz, length;

			if ( left < 0 ) {
				left = job->clampToEdge ? 0 : width - 1;
			}
			if ( right >= width ) {
				right = job->clampToEdge ? width - 1 : 0;
			}

			// RGBAtoNormal's Sobel filter: levelling out adds the same to
			// every height, which only the middle one's (nz) keeps
			level = hc[x] + job->add;
			nx = hu[left] - hu[right] + 2 * hc[left] - 2 * hc[right] + hd[left] - hd[right];
			ny = hu[left] + 2 * hu[x] + hu[right] - hd[left] - 2 * hd[x] - hd[right];
			nz = level * 4;

			// VectorNormalize2, here so that it is SSE2 too
			length = nx * nx + ny * ny + nz * nz;
			if ( length ) {
				float ilength = 1 / sqrtf( length );

				nx *= ilength;
				ny *= ilength;
				nz *= ilength;
			} else {
				nx = 0;
				ny = 0;
				nz = 1;
			}
			out[0] = FloatToOffsetByte( nx );
			out[1] = FloatToOffsetByte( ny );
			out[2] = FloatToOffsetByte( nz );
			out[3] = level;

			// R_MakeNormalMapStock's brightening: RGBAtoYCoCgA, Y scaled,
			// YCoCgAtoRGBA, each value a byte as there
			r = pic[0];
			g = pic[1];
			b = pic[2];
			rb2 = ( r + b ) >> 1;
			Y = ( g + rb2 ) >> 1;
			Co = ( r - b + 256 ) >> 1;
			Cg = ( g - rb2 + 256 ) >> 1;
			div = MAX( out[2] - 127, 16 );
			Y = CLAMP( Y * 128 / div, 0, 255 );
			pic[0] = CLAMP( Y + Co - Cg, 0, 255 );
			pic[1] = CLAMP( Y + Cg - 128, 0, 255 );
			pic[2] = CLAMP( Y - Co - Cg + 256, 0, 255 );
		}
	}
	return 0;
}

/*
===============
R_MakeNormalMapFast

WolfOSP: what R_MakeNormalMapStock does, split by rows over up to
IMAGE_MAX_JOBS threads (R_ImageJobs), with the floating-point maths in SSE2 rather
than the x87 unit the 32-bit build (-march=i586) uses. rend2 took about
26 ms for each 1024x1024 texture of the HD packs, some 22 s of a map's load;
this takes about 6 ms. The normal map comes out the same but for a rare byte
1 apart (SSE2 rounds in single precision); the brightened texture is the
same for the same normal map.

Two passes, each split by rows over the threads: the heights and their
maximum, then the normal map and the brightened texture, which need the
heights of the rows next to their own and the maximum. Returns qfalse,
having done nothing, on a CPU without SSE2 or when the zone has no room
for the heights: R_MakeNormalMapStock then does it.
===============
*/
static qboolean R_MakeNormalMapFast( byte *pic, byte *normalPic, int width, int height, qboolean clampToEdge )
{
	normalMapJob_t jobs[IMAGE_MAX_JOBS];
	byte *heights;
	int numJobs, max, i;

	if ( !NORMALMAP_FAST ) {
		return qfalse;
	}
	// the image is in the zone already, 4 bytes a pixel, so this can't wrap
	heights = ri.Z_TryMalloc( width * height );
	if ( !heights ) {
		return qfalse;
	}

	numJobs = R_ImageJobs( width * height, height );
	for ( i = 0; i < numJobs; i++ ) {
		jobs[i].pic = pic;
		jobs[i].heights = heights;
		jobs[i].normalPic = normalPic;
		jobs[i].width = width;
		jobs[i].height = height;
		jobs[i].clampToEdge = clampToEdge;
		jobs[i].y0 = height * i / numJobs;
		jobs[i].y1 = height * ( i + 1 ) / numJobs;
	}

	R_RunImageJobs( R_NormalMapHeights, jobs, sizeof( jobs[0] ), numJobs );
	max = 1;
	for ( i = 0; i < numJobs; i++ ) {
		max = MAX( max, jobs[i].max );
	}
	for ( i = 0; i < numJobs; i++ ) {
		jobs[i].add = 255 - max;
	}
	R_RunImageJobs( R_NormalMapPixels, jobs, sizeof( jobs[0] ), numJobs );

	ri.Free( heights );
	return qtrue;
}

/*
=============================================================================

WolfOSP: THE TEXTURE CACHE

A compressed image's blocks, all its levels as the engine's encoder or the
driver made them (and the RGTC2 blocks of the normal maps, see
RawImage_UploadToRgtc2Texture), kept by the engine (client/cl_texcache.c)
under a key of everything that made them: a later load uploads them as they
are, without reading the image file, making its normal map or mipmaps, or
compressing it (the driver takes 115 to 127 ms a megapixel in BC7). Only
images from pk3s are kept: the key holds the file's size and CRC-32 from the
pk3's index, and the pk3's checksum, so the file needn't be read to make it.

=============================================================================
*/

// what this renderer stores; raise it when a change here, in R_CreateImage2
// or in what it calls changes the blocks an image gets with the same key
#define TEXCACHE_KEY_VERSION	3		// 2: the pk3's checksum (and the RGTC2 levels of 901bfb64); 3: a texture brightened by its normal map says so
#define TEXCACHE_DATA_VERSION	1
#define TEXCACHE_MAX_LEVELS		16

struct texCacheKey_s {
	byte data[4096];				// the engine takes keys of up to 4 KiB
	int len;
	qboolean full;
};

typedef struct {
	int width, height, size;
} texCacheLevel_t;

// the data stored under a key, in this layout, the levels' blocks after it
struct texCacheData_s {
	int version;
	int width, height;					// the image file's
	int uploadWidth, uploadHeight;
	int internalFormat;
	int numLevels;
	texCacheLevel_t levels[TEXCACHE_MAX_LEVELS];
};

static void TCK_Add( texCacheKey_t *key, const void *data, int len ) {
	if ( key->len + len > sizeof( key->data ) ) {
		key->full = qtrue;
		return;
	}
	Com_Memcpy( key->data + key->len, data, len );
	key->len += len;
}

static void TCK_String( texCacheKey_t *key, const char *s ) {
	TCK_Add( key, s, strlen( s ) + 1 );
}

static void TCK_Int( texCacheKey_t *key, int i ) {
	i = LittleLong( i );
	TCK_Add( key, &i, sizeof( i ) );
}

/*
================
R_TexCacheSource

The file R_LoadImage loads for NAME (with DDSLAST as it gets it), found the
same way: its name in FILE, and the size and CRC-32 the pk3 gives for it. 1
for a file in a pk3; 0 for a DDS (they are compressed already) or a file in a
folder, whose contents are only known by reading it; -1 when there is none,
and R_LoadImage would find none either.
================
*/
static int R_TexCacheSource( const char *name, char *file, int *len, unsigned *crc, int *pak, qboolean ddsLast ) {
	char localName[MAX_QPATH], ddsName[MAX_QPATH];
	const char *ext;
	int i, orgLoader = -1, source;
	qboolean dds;

	// names cut to MAX_QPATH could name another file than R_LoadImage reads
	// (the file system takes longer ones): such an image isn't kept
	if ( strlen( name ) >= MAX_QPATH ) {
		return 0;
	}
	Q_strncpyz( localName, name, MAX_QPATH );
	ext = COM_GetExtension( localName );

	// as R_LoadImage: a DDS first (compression is on, or nothing is kept),
	// or with DDSLAST after the other files
	if ( !Q_stricmp( ext, "dds" ) ) {
		return 0;
	}
	R_DDSName( name, ddsName, MAX_QPATH );
	dds = ri.FS_FileIsInPAK( ddsName, NULL ) == 1;
	if ( dds && !ddsLast ) {
		return 0;
	}

	if ( *ext ) {
		for ( i = 0; i < numImageLoaders; i++ ) {
			if ( !Q_stricmp( ext, imageLoaders[i].ext ) ) {
				break;
			}
		}
		if ( i < numImageLoaders ) {
			source = ri.FS_FileSource( localName, len, crc, pak );
			if ( source >= 0 ) {
				Q_strncpyz( file, localName, MAX_QPATH );
				return source;
			}
			orgLoader = i;
			COM_StripExtension( name, localName, MAX_QPATH );
		}
	}

	for ( i = 0; i < numImageLoaders; i++ ) {
		const char *altName;

		if ( i == orgLoader ) {
			continue;
		}
		altName = va( "%s.%s", localName, imageLoaders[i].ext );
		if ( strlen( altName ) >= MAX_QPATH ) {
			return 0;
		}
		source = ri.FS_FileSource( altName, len, crc, pak );
		if ( source >= 0 ) {
			Q_strncpyz( file, altName, MAX_QPATH );
			return source;
		}
	}
	return dds ? 0 : -1;
}

/*
================
R_TexCacheKey

The key the image NAME, of TYPE and FLAGS, made from the file FILE (LEN
bytes, CRC-32 CRC), is kept under; GENERATED for a normal map made from
that file's image, or for the image brightened by that normal map
(R_FindImageFile). qfalse when the key doesn't fit.
================
*/
static qboolean R_TexCacheKey( texCacheKey_t *key, const char *name, const char *file, int len, unsigned crc,
		int pak, imgType_t type, imgFlags_t flags, qboolean generated ) {
	const char *encoder = ri.TexEncoder();

	key->len = 0;
	key->full = qfalse;
	TCK_String( key, "WolfOSP rend2 image" );
	TCK_Int( key, TEXCACHE_KEY_VERSION );
	// the card and driver (GL_VERSION holds the driver's version)
	TCK_String( key, glConfig.vendor_string );
	TCK_String( key, glConfig.renderer_string );
	TCK_String( key, glConfig.version_string );
	// who compresses it: the engine's encoder, or the driver
	TCK_String( key, encoder ? encoder : "driver" );
	// the image and its file
	TCK_String( key, name );
	TCK_String( key, file );
	TCK_Int( key, len );
	TCK_Int( key, (int)crc );
	TCK_Int( key, pak );
	TCK_Int( key, type );
	TCK_Int( key, flags );
	// the normal map R_MakeNormalMapFast makes (SSE2 maths) or the stock one,
	// or the image brightened by it
	TCK_Int( key, generated ? 1 + !!NORMALMAP_FAST : 0 );
	// what R_CreateImage2 does with it
	TCK_Int( key, glConfig.textureCompression );
	TCK_Int( key, glRefConfig.textureCompression );
	TCK_Int( key, glRefConfig.swizzleNormalmap );
	TCK_Int( key, glRefConfig.framebufferObject );
	TCK_Int( key, glConfig.maxTextureSize );
	TCK_String( key, r_ext_compressed_textures->string );
	TCK_String( key, r_texturebits->string );
	TCK_String( key, r_picmip->string );
	TCK_String( key, r_roundImagesDown->string );
	TCK_String( key, r_imageUpsample->string );
	TCK_String( key, r_imageUpsampleMaxSize->string );
	TCK_String( key, r_imageUpsampleType->string );
	TCK_String( key, r_greyscale->string );
	TCK_String( key, r_rmse->string );
	TCK_String( key, r_simpleMipMaps->string );
	TCK_String( key, r_colorMipLevels->string );
	TCK_String( key, r_parallaxMapping->string );
	TCK_Int( key, glConfig.deviceSupportsGamma );
	TCK_Add( key, s_intensitytable, sizeof( s_intensitytable ) );
	// (as R_LightScaleTexture: with the card's gamma r_gamma leaves the
	// pixels alone, and each new value had stored every image again)
	if ( !glConfig.deviceSupportsGamma ) {
		TCK_Add( key, s_gammatable, sizeof( s_gammatable ) );
	}
	return !key->full;
}

/*
================
R_TexCacheStore

Stores IMAGE's levels, as they were compressed, under KEY.
================
*/
static void R_TexCacheStore( const texCacheKey_t *key, image_t *image ) {
	texCacheData_t header;
	GLint compressed = 0, format = 0, w, h, size;
	int i, total;
	byte *data, *p;

	qglGetTextureLevelParameterivEXT( image->texnum, GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED, &compressed );
	// and in the format the upload from the cache names
	qglGetTextureLevelParameterivEXT( image->texnum, GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format );
	if ( !compressed || format != image->internalFormat ) {
		return;
	}

	Com_Memset( &header, 0, sizeof( header ) );
	header.version = TEXCACHE_DATA_VERSION;
	header.width = image->width;
	header.height = image->height;
	header.uploadWidth = image->uploadWidth;
	header.uploadHeight = image->uploadHeight;
	header.internalFormat = image->internalFormat;

	total = sizeof( header );
	for ( i = 0; i < TEXCACHE_MAX_LEVELS; i++ ) {
		w = h = size = 0;
		qglGetTextureLevelParameterivEXT( image->texnum, GL_TEXTURE_2D, i, GL_TEXTURE_WIDTH, &w );
		qglGetTextureLevelParameterivEXT( image->texnum, GL_TEXTURE_2D, i, GL_TEXTURE_HEIGHT, &h );
		if ( w <= 0 || h <= 0 ) {
			break;
		}
		qglGetTextureLevelParameterivEXT( image->texnum, GL_TEXTURE_2D, i, GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &size );
		if ( size <= 0 ) {
			return;
		}
		header.levels[i].width = w;
		header.levels[i].height = h;
		header.levels[i].size = size;
		total += size;
		if ( w == 1 && h == 1 ) {
			i++;
			break;		// the last (one more is a GL error at the largest size)
		}
	}
	header.numLevels = i;
	if ( !header.numLevels ) {
		return;
	}

	data = ri.Z_TryMalloc( total );
	if ( !data ) {
		return;
	}
	Com_Memcpy( data, &header, sizeof( header ) );
	for ( i = 0, p = data + sizeof( header ); i < header.numLevels; p += header.levels[i].size, i++ ) {
		qglGetCompressedTextureImageEXT( image->texnum, GL_TEXTURE_2D, i, p );
	}
	ri.TexCache_Write( key->data, key->len, data, total );
	ri.Free( data );
}

// the bytes of a 4x4 block of FORMAT, one of those this renderer stores;
// 0 for any other
static int R_TexCacheBlockSize( int format ) {
	switch ( format ) {
	case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
	case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
	case GL_COMPRESSED_SRGB_S3TC_DXT1_EXT:
	case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT:
	case GL_COMPRESSED_RED_RGTC1:
	case GL_COMPRESSED_SIGNED_RED_RGTC1:
		return 8;
	case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
	case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT:
	case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
	case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT:
	case GL_COMPRESSED_RGBA_BPTC_UNORM_ARB:
	case GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_ARB:
	case GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT_ARB:
	case GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_ARB:
	case GL_COMPRESSED_RG_RGTC2:
	case GL_COMPRESSED_SIGNED_RG_RGTC2:
		return 16;
	default:
		return 0;
	}
}

/*
================
R_TexCacheCheck

Whether DATA, LEN bytes from the cache, holds what R_TexCacheStore stored.
================
*/
static qboolean R_TexCacheCheck( const texCacheData_t *data, int len ) {
	int i, w, h, block, total = sizeof( *data );

	if ( len < sizeof( *data ) || data->version != TEXCACHE_DATA_VERSION ||
		 data->numLevels < 1 || data->numLevels > TEXCACHE_MAX_LEVELS ||
		 data->width < 1 || data->height < 1 ||
		 data->uploadWidth < 1 || data->uploadHeight < 1 ||
		 ( block = R_TexCacheBlockSize( data->internalFormat ) ) == 0 ) {
		return qfalse;
	}
	w = data->uploadWidth;
	h = data->uploadHeight;
	for ( i = 0; i < data->numLevels; i++ ) {
		// each level holds its blocks exactly, so the upload reads no more
		if ( data->levels[i].width != w || data->levels[i].height != h ||
			 data->levels[i].size != ( ( w + 3 ) / 4 ) * ( ( h + 3 ) / 4 ) * block ||
			 data->levels[i].size > len - total ) {
			return qfalse;
		}
		total += data->levels[i].size;
		w = MAX( 1, w >> 1 );
		h = MAX( 1, h >> 1 );
	}
	return total == len;
}

/*
================
R_TexCacheUpload

Uploads CACHED to IMAGE: its storage and levels, as R_CreateImage2 would
have made them.
================
*/
static void R_TexCacheUpload( const texCacheData_t *cached, image_t *image ) {
	const byte *p = (const byte *)( cached + 1 );
	int i;

	for ( i = 0; i < cached->numLevels; p += cached->levels[i].size, i++ ) {
		qglCompressedTextureImage2DEXT( image->texnum, GL_TEXTURE_2D, i, cached->internalFormat,
			cached->levels[i].width, cached->levels[i].height, 0, cached->levels[i].size, p );
	}
	image->internalFormat = cached->internalFormat;
	image->uploadWidth = cached->uploadWidth;
	image->uploadHeight = cached->uploadHeight;
}

/*
================
R_TexCacheLoad

What the cache keeps under KEY, checked, or NULL when it has none: for
R_TexCacheMake, which frees it.
================
*/
static texCacheData_t *R_TexCacheLoad( const texCacheKey_t *key ) {
	texCacheData_t *cached;
	int len;

	cached = ri.TexCache_Read( key->data, key->len, &len );
	if ( cached && !R_TexCacheCheck( cached, len ) ) {
		ri.Free( cached );
		cached = NULL;
	}
	return cached;
}

/*
================
R_TexCacheMake

The image NAME made from CACHED (R_TexCacheLoad), which it frees.
================
*/
static image_t *R_TexCacheMake( texCacheData_t *cached, const char *name, imgType_t type, imgFlags_t flags ) {
	image_t *image = R_CreateImage2Cached( name, NULL, cached->width, cached->height, GL_RGBA8, 0, type, flags, 0, cached, NULL );

	ri.Free( cached );
	return image;
}

/*
================
R_TexCacheCreate

The image NAME from the cache, or NULL when it has none.
================
*/
static image_t *R_TexCacheCreate( const texCacheKey_t *key, const char *name, imgType_t type, imgFlags_t flags ) {
	texCacheData_t *cached = R_TexCacheLoad( key );

	return cached ? R_TexCacheMake( cached, name, type, flags ) : NULL;
}

/*
===============
R_FindImageFile

Finds or loads the given image.
Returns NULL if it fails, not a default image.
==============
*/
image_t	*R_FindImageFile( const char *name, imgType_t type, imgFlags_t flags )
{
	image_t	*image;
	int		width, height;
	byte	*pic;
	GLenum  picFormat;
	int picNumMips;
	long	hash;
	imgFlags_t checkFlagsTrue, checkFlagsFalse;
	// WolfOSP: the normal map, and the texture cache
	char normalName[MAX_QPATH], file[MAX_QPATH];
	image_t *normalImage = NULL;
	imgFlags_t normalFlags;
	qboolean genNormal, normalLooked = qfalse, cacheable, brighten = qfalse, brightened = qfalse, normalCached = qfalse;
	texCacheData_t *cached = NULL;
	texCacheKey_t key, normalKey;
	int fileLen, filePak;
	unsigned fileCrc;
	qboolean ddsLast;

	if (!name) {
		return NULL;
	}

	hash = generateHashValue(name);

	//
	// see if the image is already loaded
	//
	for (image=hashTable[hash]; image; image=image->next) {
		if ( !strcmp( name, image->imgName ) ) {
			// the white image can be used with any set of parms, but other mismatches are errors
			if ( strcmp( name, "*white" ) ) {
				if ( image->flags != flags ) {
					ri.Printf( PRINT_DEVELOPER, "WARNING: reused image %s with mixed flags (%i vs %i)\n", name, image->flags, flags );
				}
			}
			return image;
		}
	}

	// WolfOSP: a DDS only when it has no other file, when the upload would
	// change the pixels of that file's image (r_intensity, for one)
	ddsLast = R_ImageChangedOnUpload(type, flags);

	// a normal map made from it, when it has none (and loads as GL_RGBA8)
	checkFlagsTrue = IMGFLAG_PICMIP | IMGFLAG_MIPMAP | IMGFLAG_GENNORMALMAP;
	checkFlagsFalse = IMGFLAG_CUBEMAP;
	genNormal = r_normalMapping->integer && (type == IMGTYPE_COLORALPHA) &&
		((flags & checkFlagsTrue) == checkFlagsTrue) && !(flags & checkFlagsFalse);
	normalFlags = (flags & ~IMGFLAG_GENNORMALMAP) | IMGFLAG_NOLIGHTSCALE;
	COM_StripExtension(name, normalName, MAX_QPATH);
	Q_strcat(normalName, MAX_QPATH, "_n");

	// WolfOSP: from the texture cache, or kept in it after the upload: only
	// compressed images of one face, from a pk3, and not DDS (so GL_RGBA8);
	// the normal map made from it too, kept under the same file. Making it
	// brightens the image (stock rend2): its key says so, and the image is
	// kept only brightened as it says (it was kept without saying: with
	// r_normalMapping 0 the cache's brightened one was shown, and an image
	// loaded with its normal map from the cache was not brightened)
	cacheable = qfalse;
	if (r_ext_compressed_textures->integer && ri.Cvar_VariableIntegerValue( "r_textureCache" ) &&
		!(flags & IMGFLAG_CUBEMAP) && qglGetCompressedTexImage)
	{
		int source = R_TexCacheSource(name, file, &fileLen, &fileCrc, &filePak, ddsLast);

		// none R_LoadImage would find either (the normal maps looked for,
		// mostly): not looked for twice
		if (source < 0)
		{
			return NULL;
		}
		cacheable = source == 1;
	}
	if (cacheable && genNormal)
	{
		// its own normal map (a _n file), or else one made from it
		normalImage = R_FindImageFile(normalName, IMGTYPE_NORMAL, normalFlags);
		normalLooked = qtrue;
		brighten = normalImage == NULL;
		if (brighten && !R_TexCacheKey(&normalKey, normalName, file, fileLen, fileCrc, filePak, IMGTYPE_NORMAL, normalFlags, qtrue))
			cacheable = qfalse;
	}
	cacheable = cacheable && R_TexCacheKey(&key, name, file, fileLen, fileCrc, filePak, type, flags, brighten);
	if (cacheable)
	{
		// the normal map first, as when both are made from the file
		if (brighten)
			normalCached = R_TexCacheCreate(&normalKey, normalName, IMGTYPE_NORMAL, normalFlags) != NULL;
		cached = R_TexCacheLoad(&key);
		if (cached && (!brighten || normalCached))
			return R_TexCacheMake(cached, name, type, flags);
		// what the cache didn't have is made below, from the file: an image
		// is brightened by its normal map's values, which the cache doesn't
		// keep, so they are made again for it. A cached image waits for its
		// normal map, made from the file, to keep the images' order
	}

	//
	// load the pic from disk
	//
	R_LoadImage( name, &pic, &width, &height, &picFormat, &picNumMips, ( flags & IMGFLAG_CUBEMAP ) ? 6 : 1, ddsLast );
	if ( pic == NULL ) {
		return cached ? R_TexCacheMake( cached, name, type, flags ) : NULL;
	}
	// WolfOSP: kept only when read from the file its key names: R_LoadImage
	// takes another one when that one's loader fails (a damaged file, or
	// one too large for the zone), whose image was kept as that file's
	if ( cacheable && strcmp( r_imageLoadedFrom, file ) ) {
		cacheable = qfalse;
	}

	if (genNormal && (picFormat == GL_RGBA8))
	{
		int normalWidth, normalHeight;
		byte *normalPic;

		// find normalmap in case it's there
		if (!normalLooked)
			normalImage = R_FindImageFile(normalName, IMGTYPE_NORMAL, normalFlags);

		// if not, generate it (WolfOSP: if the zone has room for it, see
		// R_ImageMalloc; one from the cache is made again only to brighten
		// the image by)
		if (normalImage == NULL && (normalPic = R_ImageMalloc(normalName, width * height * 4)) != NULL)
		{
			qboolean fast;

			normalWidth = width;
			normalHeight = height;
			// WolfOSP: with SSE2 maths and threads where it can (see
			// R_MakeNormalMapFast), else as rend2 did; kept in the cache
			// only when made the way its key names (not the stock way when
			// the fast one had no memory), and so is the image it brightened
			fast = R_MakeNormalMapFast( pic, normalPic, width, height, flags & IMGFLAG_CLAMPTOEDGE );
			if ( !fast ) {
				R_MakeNormalMapStock( pic, normalPic, width, height, flags & IMGFLAG_CLAMPTOEDGE );
			}
			brightened = fast == !!NORMALMAP_FAST;
			if ( !normalCached ) {
				R_CreateImage2Cached( normalName, normalPic, normalWidth, normalHeight, GL_RGBA8, 0, IMGTYPE_NORMAL, normalFlags, 0, NULL,
					cacheable && brightened ? &normalKey : NULL );
			}
			ri.Free( normalPic );	
		}
	}

	// WolfOSP: the image comes from the cache, only its normal map was made
	if ( cached ) {
		ri.Free( pic );
		return R_TexCacheMake( cached, name, type, flags );
	}
	// and it is kept brightened as its key says, or not at all
	if ( brighten != brightened ) {
		cacheable = qfalse;
	}

	// force mipmaps off if image is compressed but doesn't have enough mips
	if ((flags & IMGFLAG_MIPMAP) && picFormat != GL_RGBA8 && picFormat != GL_SRGB8_ALPHA8_EXT)
	{
		int wh = MAX(width, height);
		int neededMips = 0;
		while (wh)
		{
			neededMips++;
			wh >>= 1;
		}
		if (neededMips > picNumMips)
			flags &= ~IMGFLAG_MIPMAP;
	}

	image = R_CreateImage2Cached( name, pic, width, height, picFormat, picNumMips, type, flags, 0, NULL, cacheable ? &key : NULL );
	ri.Free( pic );
	return image;
}


/*
================
R_CreateDlightImage
================
*/
#define	DLIGHT_SIZE	16
static void R_CreateDlightImage( void ) {
	int		x,y;
	byte	data[DLIGHT_SIZE][DLIGHT_SIZE][4];
	int		b;

	// make a centered inverse-square falloff blob for dynamic lighting
	for (x=0 ; x<DLIGHT_SIZE ; x++) {
		for (y=0 ; y<DLIGHT_SIZE ; y++) {
			float	d;

			d = ( DLIGHT_SIZE/2 - 0.5f - x ) * ( DLIGHT_SIZE/2 - 0.5f - x ) +
				( DLIGHT_SIZE/2 - 0.5f - y ) * ( DLIGHT_SIZE/2 - 0.5f - y );
			b = 4000 / d;
			if (b > 255) {
				b = 255;
			} else if ( b < 75 ) {
				b = 0;
			}
			data[y][x][0] = 
			data[y][x][1] = 
			data[y][x][2] = b;
			data[y][x][3] = 255;			
		}
	}
	tr.dlightImage = R_CreateImage("*dlight", (byte *)data, DLIGHT_SIZE, DLIGHT_SIZE, IMGTYPE_COLORALPHA, IMGFLAG_CLAMPTOEDGE, 0 );
}


/*
=================
R_InitFogTable
=================
*/
void R_InitFogTable( void ) {
	int		i;
	float	d;
	float	exp;
	
	exp = 0.5;

	for ( i = 0 ; i < FOG_TABLE_SIZE ; i++ ) {
		d = pow ( (float)i/(FOG_TABLE_SIZE-1), exp );

		tr.fogTable[i] = d;
	}
}

/*
================
R_FogFactor

Returns a 0.0 to 1.0 fog density value
This is called for each texel of the fog texture on startup
and for each vertex of transparent shaders in fog dynamically
================
*/
float	R_FogFactor( float s, float t ) {
	float	d;

	s -= 1.0/512;
	if ( s < 0 ) {
		return 0;
	}
	if ( t < 1.0/32 ) {
		return 0;
	}
	if ( t < 31.0/32 ) {
		s *= (t - 1.0f/32.0f) / (30.0f/32.0f);
	}

	// we need to leave a lot of clamp range
	s *= 8;

	if ( s > 1.0 ) {
		s = 1.0;
	}

	d = tr.fogTable[ (int)(s * (FOG_TABLE_SIZE-1)) ];

	return d;
}

/*
================
R_CreateFogImage
================
*/
#define	FOG_S	256
#define	FOG_T	32
static void R_CreateFogImage( void ) {
	int		x,y;
	byte	*data;
	float	d;

	data = ri.Hunk_AllocateTempMemory( FOG_S * FOG_T * 4 );

	// S is distance, T is depth
	for (x=0 ; x<FOG_S ; x++) {
		for (y=0 ; y<FOG_T ; y++) {
			d = R_FogFactor( ( x + 0.5f ) / FOG_S, ( y + 0.5f ) / FOG_T );

			data[(y*FOG_S+x)*4+0] = 
			data[(y*FOG_S+x)*4+1] = 
			data[(y*FOG_S+x)*4+2] = 255;
			data[(y*FOG_S+x)*4+3] = 255*d;
		}
	}
	tr.fogImage = R_CreateImage("*fog", (byte *)data, FOG_S, FOG_T, IMGTYPE_COLORALPHA, IMGFLAG_CLAMPTOEDGE, 0 );
	ri.Hunk_FreeTempMemory( data );
}

/*
==================
R_CreateDefaultImage
==================
*/
#define	DEFAULT_SIZE	16
static void R_CreateDefaultImage( void ) {
	int		x;
	byte	data[DEFAULT_SIZE][DEFAULT_SIZE][4];

	// the default image will be a box, to allow you to see the mapping coordinates
	Com_Memset( data, 32, sizeof( data ) );
	for ( x = 0 ; x < DEFAULT_SIZE ; x++ ) {
		data[0][x][0] =
		data[0][x][1] =
		data[0][x][2] = 0;	//----(SA) to make the default grid noticable but not blinding
		data[0][x][3] = 255;

		data[x][0][0] =
		data[x][0][1] =
		data[x][0][2] = 0;	//----(SA) to make the default grid noticable but not blinding
		data[x][0][3] = 255;

		data[DEFAULT_SIZE-1][x][0] =
		data[DEFAULT_SIZE-1][x][1] =
		data[DEFAULT_SIZE-1][x][2] = 0;	//----(SA) to make the default grid noticable but not blinding
		data[DEFAULT_SIZE-1][x][3] = 255;

		data[x][DEFAULT_SIZE-1][0] =
		data[x][DEFAULT_SIZE-1][1] =
		data[x][DEFAULT_SIZE-1][2] = 0;	//----(SA) to make the default grid noticable but not blinding
		data[x][DEFAULT_SIZE-1][3] = 255;
	}
	tr.defaultImage = R_CreateImage("*default", (byte *)data, DEFAULT_SIZE, DEFAULT_SIZE, IMGTYPE_COLORALPHA, IMGFLAG_MIPMAP, 0);
}

/*
==================
R_CreateBuiltinImages
==================
*/
void R_CreateBuiltinImages( void ) {
	int		x,y;
	byte	data[DEFAULT_SIZE][DEFAULT_SIZE][4];

	R_CreateDefaultImage();

	// we use a solid white image instead of disabling texturing
	Com_Memset( data, 255, sizeof( data ) );
	tr.whiteImage = R_CreateImage("*white", (byte *)data, 8, 8, IMGTYPE_COLORALPHA, IMGFLAG_NONE, 0);

	if (r_dlightMode->integer >= 2)
	{
		for( x = 0; x < MAX_DLIGHTS; x++)
		{
			tr.shadowCubemaps[x] = R_CreateImage(va("*shadowcubemap%i", x), NULL, PSHADOW_MAP_SIZE, PSHADOW_MAP_SIZE, IMGTYPE_COLORALPHA, IMGFLAG_CLAMPTOEDGE | IMGFLAG_CUBEMAP, 0);
		}
	}

	// with overbright bits active, we need an image which is some fraction of full color,
	// for default lightmaps, etc
	for (x=0 ; x<DEFAULT_SIZE ; x++) {
		for (y=0 ; y<DEFAULT_SIZE ; y++) {
			data[y][x][0] = 
			data[y][x][1] = 
			data[y][x][2] = tr.identityLightByte;
			data[y][x][3] = 255;			
		}
	}

	tr.identityLightImage = R_CreateImage("*identityLight", (byte *)data, 8, 8, IMGTYPE_COLORALPHA, IMGFLAG_NONE, 0);


	for(x=0;x<32;x++) {
		// scratchimage is usually used for cinematic drawing
		tr.scratchImage[x] = R_CreateImage("*scratch", (byte *)data, DEFAULT_SIZE, DEFAULT_SIZE, IMGTYPE_COLORALPHA, IMGFLAG_PICMIP | IMGFLAG_CLAMPTOEDGE, 0);
	}

	R_CreateDlightImage();
	R_CreateFogImage();

	if (glRefConfig.framebufferObject)
	{
		int width, height, hdrFormat, rgbFormat;

		width = glConfig.vidWidth;
		height = glConfig.vidHeight;

		hdrFormat = GL_RGBA8;
		if (r_hdr->integer && glRefConfig.textureFloat)
			hdrFormat = GL_RGBA16F_ARB;

		rgbFormat = GL_RGBA8;

		tr.renderImage = R_CreateImage("_render", NULL, width, height, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, hdrFormat);

		if (r_shadowBlur->integer || r_hdr->integer)
			tr.screenScratchImage = R_CreateImage("screenScratch", NULL, width, height, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, rgbFormat);

		if (r_shadowBlur->integer || r_ssao->integer)
			tr.hdrDepthImage = R_CreateImage("*hdrDepth", NULL, width, height, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, GL_R32F);

		if (r_drawSunRays->integer)
			tr.sunRaysImage = R_CreateImage("*sunRays", NULL, width, height, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, rgbFormat);

		tr.renderDepthImage  = R_CreateImage("*renderdepth",  NULL, width, height, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, GL_DEPTH_COMPONENT24);
		tr.textureDepthImage = R_CreateImage("*texturedepth", NULL, PSHADOW_MAP_SIZE, PSHADOW_MAP_SIZE, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, GL_DEPTH_COMPONENT24);

		{
			void *p;

			data[0][0][0] = 0;
			data[0][0][1] = 0.45f * 255;
			data[0][0][2] = 255;
			data[0][0][3] = 255;
			p = data;

			tr.calcLevelsImage =   R_CreateImage("*calcLevels",    p, 1, 1, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, hdrFormat);
			tr.targetLevelsImage = R_CreateImage("*targetLevels",  p, 1, 1, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, hdrFormat);
			tr.fixedLevelsImage =  R_CreateImage("*fixedLevels",   p, 1, 1, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, hdrFormat);
		}

		for (x = 0; x < 2; x++)
		{
			tr.textureScratchImage[x] = R_CreateImage(va("*textureScratch%d", x), NULL, 256, 256, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, GL_RGBA8);
		}
		for (x = 0; x < 2; x++)
		{
			tr.quarterImage[x] = R_CreateImage(va("*quarter%d", x), NULL, width / 2, height / 2, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, GL_RGBA8);
		}

		if (r_ssao->integer)
		{
			tr.screenSsaoImage = R_CreateImage("*screenSsao", NULL, width / 2, height / 2, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, GL_RGBA8);
		}

		for( x = 0; x < MAX_DRAWN_PSHADOWS; x++)
		{
			tr.pshadowMaps[x] = R_CreateImage(va("*shadowmap%i", x), NULL, PSHADOW_MAP_SIZE, PSHADOW_MAP_SIZE, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, GL_DEPTH_COMPONENT24);
			//qglTextureParameterfEXT(tr.pshadowMaps[x]->texnum, GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE);
			//qglTextureParameterfEXT(tr.pshadowMaps[x]->texnum, GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
		}

		if (r_sunlightMode->integer)
		{
			for ( x = 0; x < 4; x++)
			{
				tr.sunShadowDepthImage[x] = R_CreateImage(va("*sunshadowdepth%i", x), NULL, r_shadowMapSize->integer, r_shadowMapSize->integer, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, GL_DEPTH_COMPONENT24);
				qglTextureParameterfEXT(tr.sunShadowDepthImage[x]->texnum, GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE);
				qglTextureParameterfEXT(tr.sunShadowDepthImage[x]->texnum, GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
			}

			tr.screenShadowImage = R_CreateImage("*screenShadow", NULL, width, height, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE, GL_RGBA8);
		}

		if (r_cubeMapping->integer)
		{
			tr.renderCubeImage = R_CreateImage("*renderCube", NULL, r_cubemapSize->integer, r_cubemapSize->integer, IMGTYPE_COLORALPHA, IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE | IMGFLAG_MIPMAP | IMGFLAG_CUBEMAP, rgbFormat);
		}
	}
}


/*
===============
R_SetColorMappings
===============
*/
void R_SetColorMappings( void ) {
	int		i, j;
	float	g;
	int		inf;

	// setup the overbright lighting
	tr.overbrightBits = r_overBrightBits->integer;

	// allow 2 overbright bits
	if ( tr.overbrightBits > 2 ) {
		tr.overbrightBits = 2;
	} else if ( tr.overbrightBits < 0 ) {
		tr.overbrightBits = 0;
	}

	// don't allow more overbright bits than map overbright bits
	if ( tr.overbrightBits > r_mapOverBrightBits->integer ) {
		tr.overbrightBits = r_mapOverBrightBits->integer;
	}

	tr.identityLight = 1.0f / ( 1 << tr.overbrightBits );
	tr.identityLightByte = 255 * tr.identityLight;


	if ( r_intensity->value <= 1 ) {
		ri.Cvar_Set( "r_intensity", "1" );
	}

	if ( r_gamma->value < 0.5f ) {
		ri.Cvar_Set( "r_gamma", "0.5" );
	} else if ( r_gamma->value > 3.0f ) {
		ri.Cvar_Set( "r_gamma", "3.0" );
	}

	g = r_gamma->value;

	for ( i = 0; i < 256; i++ ) {
		if ( g == 1 ) {
			inf = i;
		} else {
			inf = 255 * pow ( i/255.0f, 1.0f / g ) + 0.5f;
		}

		if (inf < 0) {
			inf = 0;
		}
		if (inf > 255) {
			inf = 255;
		}
		s_gammatable[i] = inf;
	}

	for (i=0 ; i<256 ; i++) {
		j = i * r_intensity->value;
		if (j > 255) {
			j = 255;
		}
		s_intensitytable[i] = j;
	}

	if ( glConfig.deviceSupportsGamma )
	{
		GLimp_SetGamma( s_gammatable, s_gammatable, s_gammatable );
	}
}

/*
===============
R_InitImages
===============
*/
void	R_InitImages( void ) {
	Com_Memset(hashTable, 0, sizeof(hashTable));
	// build brightness translation tables
	R_SetColorMappings();

	// create default texture and white texture
	R_CreateBuiltinImages();
}

/*
===============
R_DeleteTextures
===============
*/
void R_DeleteTextures( void ) {
	int		i;

	for ( i=0; i<tr.numImages ; i++ ) {
		qglDeleteTextures( 1, &tr.images[i]->texnum );
	}
	Com_Memset( tr.images, 0, sizeof( tr.images ) );

	tr.numImages = 0;

	GL_BindNullTextures();
}

/*
============================================================================

SKINS

============================================================================
*/

/*
==================
CommaParse

This is unfortunate, but the skin files aren't
compatible with our normal parsing rules.
==================
*/
static char *CommaParse( char **data_p ) {
	int c = 0, len;
	char *data;
	static	char	com_token[MAX_TOKEN_CHARS];

	data = *data_p;
	len = 0;
	com_token[0] = 0;

	// make sure incoming data is valid
	if ( !data ) {
		*data_p = NULL;
		return com_token;
	}

	while ( 1 ) {
		// skip whitespace
		while( (c = *data) <= ' ') {
			if( !c ) {
				break;
			}
			data++;
		}


		c = *data;

		// skip double slash comments
		if ( c == '/' && data[1] == '/' )
		{
			data += 2;
			while (*data && *data != '\n') {
				data++;
			}
		}
		// skip /* */ comments
		else if ( c=='/' && data[1] == '*' ) 
		{
			data += 2;
			while ( *data && ( *data != '*' || data[1] != '/' ) ) 
			{
				data++;
			}
			if ( *data ) 
			{
				data += 2;
			}
		}
		else
		{
			break;
		}
	}

	if ( c == 0 ) {
		return "";
	}

	// handle quoted strings
	if (c == '\"')
	{
		data++;
		while (1)
		{
			c = *data++;
			if (c=='\"' || !c)
			{
				com_token[len] = 0;
				*data_p = ( char * ) data;
				return com_token;
			}
			if (len < MAX_TOKEN_CHARS - 1)
			{
				com_token[len] = c;
				len++;
			}
		}
	}

	// parse a regular word
	do
	{
		if (len < MAX_TOKEN_CHARS - 1)
		{
			com_token[len] = c;
			len++;
		}
		data++;
		c = *data;
	} while (c>32 && c != ',' );

	com_token[len] = 0;

	*data_p = ( char * ) data;
	return com_token;
}


//----(SA) added so client can see what model or scale for the model was specified in a skin
/*
==============
RE_GetSkinModel
==============
*/
qboolean RE_GetSkinModel( qhandle_t skinid, const char *type, char *name ) {
	int i;
	skin_t      *bar;

	if ( skinid < 1 || skinid >= tr.numSkins ) {
		return qfalse;
	}

	bar = tr.skins[skinid];

	if ( !Q_stricmp( type, "playerscale" ) ) {    // client is requesting scale from the skin rather than a model
		Com_sprintf( name, MAX_QPATH, "%.2f %.2f %.2f", bar->scale[0], bar->scale[1], bar->scale[2] );
		return qtrue;
	}

	for ( i = 0; i < bar->numModels; i++ )
	{
		if ( !Q_stricmp( bar->models[i]->type, type ) ) { // (SA) whoops, should've been this way
			Q_strncpyz( name, bar->models[i]->model, sizeof( bar->models[i]->model ) );
			return qtrue;
		}
	}
	return qfalse;
}

/*
==============
RE_GetShaderFromModel
	return a shader index for a given model's surface
	'withlightmap' set to '0' will create a new shader that is a copy of the one found
	on the model, without the lighmap stage, if the shader has a lightmap stage

	NOTE: only works for bmodels right now.  Could modify for other models (md3's etc.)
==============
*/
qhandle_t RE_GetShaderFromModel( qhandle_t modelid, int surfnum, int withlightmap ) {
//	model_t     *model;
//	bmodel_t    *bmodel;
//	msurface_t  *surf;
//	shader_t    *shd;

//	if ( surfnum < 0 ) {
//		surfnum = 0;
//	}

//	model = R_GetModelByHandle( modelid );  // (SA) should be correct now
/* FIXME - Rend2
	if ( model ) {
		bmodel  = model->bmodel;
		if ( bmodel && bmodel->firstSurface ) {
			if ( surfnum >= bmodel->numSurfaces ) { // if it's out of range, return the first surface
				surfnum = 0;
			}

			surf = bmodel->firstSurface + surfnum;
//			if(surf->shader->lightmapIndex != LIGHTMAP_NONE) {
			if ( surf->shader->lightmapIndex > LIGHTMAP_NONE ) {
				image_t *image;
				long hash;
				qboolean mip = qtrue;   // mip generation on by default

				// get mipmap info for original texture
				hash = generateHashValue( surf->shader->name );
				for ( image = hashTable[hash]; image; image = image->next ) {
					if ( !strcmp( surf->shader->name, image->imgName ) ) {
						mip = image->flags & IMGFLAG_MIPMAP;
						break;
					}
				}
				shd = R_FindShader( surf->shader->name, LIGHTMAP_NONE, mip );
				shd->stages[0]->rgbGen = CGEN_LIGHTING_DIFFUSE; // (SA) new
			} else {
				shd = surf->shader;
			}

			return shd->index;
		}
	}
*/
	return 0;
}

//----(SA) end

/*
===============
RE_RegisterSkin

===============
*/
qhandle_t RE_RegisterSkin( const char *name ) {
	skinSurface_t parseSurfaces[MAX_SKIN_SURFACES];
	qhandle_t	hSkin;
	skin_t		*skin;
	skinSurface_t	*surf;
	skinModel_t *model;		//----(SA) added
	union {
		char *c;
		void *v;
	} text;
	char		*text_p;
	char		*token;
	char		surfName[MAX_QPATH];
	int			totalSurfaces;

	if ( !name || !name[0] ) {
		ri.Printf( PRINT_DEVELOPER, "Empty name passed to RE_RegisterSkin\n" );
		return 0;
	}

	if ( strlen( name ) >= MAX_QPATH ) {
		ri.Printf( PRINT_DEVELOPER, "Skin name exceeds MAX_QPATH\n" );
		return 0;
	}


	// see if the skin is already loaded
	for ( hSkin = 1; hSkin < tr.numSkins ; hSkin++ ) {
		skin = tr.skins[hSkin];
		if ( !Q_stricmp( skin->name, name ) ) {
			if( skin->numSurfaces == 0 ) {
				return 0;		// default skin
			}
			return hSkin;
		}
	}

	// allocate a new skin
	if ( tr.numSkins == MAX_SKINS ) {
		ri.Printf( PRINT_WARNING, "WARNING: RE_RegisterSkin( '%s' ) MAX_SKINS hit\n", name );
		return 0;
	}

//----(SA)	moved things around slightly to fix the problem where you restart
//			a map that has ai characters who had invalid skin names entered
//			in thier "skin" or "head" field

	R_IssuePendingRenderCommands();

	// If not a .skin file, load as a single shader
	if ( strcmp( name + strlen( name ) - 5, ".skin" ) ) {
		tr.numSkins++;
		skin = ri.Hunk_Alloc( sizeof( skin_t ), h_low );
		tr.skins[hSkin] = skin;
		Q_strncpyz( skin->name, name, sizeof( skin->name ) );
		skin->numSurfaces   = 0;
		skin->numModels     = 0;		//----(SA) added
		skin->numSurfaces = 1;
		skin->surfaces = ri.Hunk_Alloc( sizeof( skinSurface_t ), h_low );
		skin->surfaces[0].shader = R_FindShader( name, LIGHTMAP_NONE, qtrue );
		return hSkin;
	}

	// load and parse the skin file
    ri.FS_ReadFile( name, &text.v );
	if ( !text.c ) {
		return 0;
	}

	tr.numSkins++;
	skin = ri.Hunk_Alloc( sizeof( skin_t ), h_low );
	tr.skins[hSkin] = skin;
	Q_strncpyz( skin->name, name, sizeof( skin->name ) );
	skin->numSurfaces   = 0;
	skin->numModels     = 0;		//----(SA) added

//----(SA)	end

	totalSurfaces = 0;
	text_p = text.c;
	while ( text_p && *text_p ) {
		// get surface name
		token = CommaParse( &text_p );
		Q_strncpyz( surfName, token, sizeof( surfName ) );

		if ( !token[0] ) {
			break;
		}
		// lowercase the surface name so skin compares are faster
		Q_strlwr( surfName );

		if ( *text_p == ',' ) {
			text_p++;
		}

		if ( strstr( token, "tag_" ) ) {
			continue;
		}

		if ( strstr( token, "md3_" ) ) {  // this is specifying a model
			if ( skin->numModels >= MAX_PART_MODELS ) {
				ri.Printf( PRINT_WARNING, "WARNING: Ignoring models in '%s', the max is %d!\n", name, MAX_PART_MODELS );
				break;
			}

			model = skin->models[ skin->numModels ] = ri.Hunk_Alloc( sizeof( *skin->models[0] ), h_low );
			Q_strncpyz( model->type, token, sizeof( model->type ) );

			// get the model name
			token = CommaParse( &text_p );

			Q_strncpyz( model->model, token, sizeof( model->model ) );

			skin->numModels++;
			continue;
		}

//----(SA)	added
		if ( strstr( token, "playerscale" ) ) {
			token = CommaParse( &text_p );
			skin->scale[0] = atof( token );   // uniform scaling for now
			skin->scale[1] = atof( token );
			skin->scale[2] = atof( token );
			continue;
		}
//----(SA) end

		// parse the shader name
		token = CommaParse( &text_p );

		if ( skin->numSurfaces < MAX_SKIN_SURFACES ) {
			surf = &parseSurfaces[skin->numSurfaces];
			Q_strncpyz( surf->name, surfName, sizeof( surf->name ) );
			surf->shader = R_FindShader( token, LIGHTMAP_NONE, qtrue );
			skin->numSurfaces++;
		}

		totalSurfaces++;
	}

	ri.FS_FreeFile( text.v );

	if ( totalSurfaces > MAX_SKIN_SURFACES ) {
		ri.Printf( PRINT_WARNING, "WARNING: Ignoring excess surfaces (found %d, max is %d) in skin '%s'!\n",
					totalSurfaces, MAX_SKIN_SURFACES, name );
	}

	// never let a skin have 0 shaders
	//----(SA)	allow this for the (current) special case of the loper's upper body
	//			(it's upper body has no surfaces, only tags)
	if ( skin->numSurfaces == 0 ) {
		if ( !( strstr( name, "loper" ) && strstr( name, "upper" ) ) ) {
			return 0;		// use default skin
		}
	}

	// copy surfaces to skin
	skin->surfaces = ri.Hunk_Alloc( skin->numSurfaces * sizeof( skinSurface_t ), h_low );
	memcpy( skin->surfaces, parseSurfaces, skin->numSurfaces * sizeof( skinSurface_t ) );

	return hSkin;
}


/*
===============
R_InitSkins
===============
*/
void	R_InitSkins( void ) {
	skin_t		*skin;

	tr.numSkins = 1;

	// make the default skin have all default shaders
	skin = tr.skins[0] = ri.Hunk_Alloc( sizeof( skin_t ), h_low );
	Q_strncpyz( skin->name, "<default skin>", sizeof( skin->name )  );
	skin->numSurfaces = 1;
	skin->surfaces = ri.Hunk_Alloc( sizeof( skinSurface_t ), h_low );
	skin->surfaces[0].shader = tr.defaultShader;
}

/*
===============
R_GetSkinByHandle
===============
*/
skin_t	*R_GetSkinByHandle( qhandle_t hSkin ) {
	if ( hSkin < 1 || hSkin >= tr.numSkins ) {
		return tr.skins[0];
	}
	return tr.skins[ hSkin ];
}

/*
===============
R_SkinList_f
===============
*/
void	R_SkinList_f( void ) {
	int			i, j;
	skin_t		*skin;

	ri.Printf (PRINT_ALL, "------------------\n");

	for ( i = 0 ; i < tr.numSkins ; i++ ) {
		skin = tr.skins[i];

		ri.Printf( PRINT_ALL, "%3i:%s (%d surfaces)\n", i, skin->name, skin->numSurfaces );
		for ( j = 0 ; j < skin->numSurfaces ; j++ ) {
			ri.Printf( PRINT_ALL, "       %s = %s\n", 
				skin->surfaces[j].name, skin->surfaces[j].shader->name );
		}
	}
	ri.Printf (PRINT_ALL, "------------------\n");
}

// Ridah, utility for automatically cropping and numbering a bunch of images in a directory
/*
=============
SaveTGA

  saves out to 24 bit uncompressed format (no alpha)
=============
*/
void SaveTGA( char *name, byte **pic, int width, int height ) {
	byte    *inpixel, *outpixel;
	byte    *outbuf, *b;

	outbuf = ri.Hunk_AllocateTempMemory( width * height * 4 + 18 );
	b = outbuf;

	memset( b, 0, 18 );
	b[2] = 2;       // uncompressed type
	b[12] = width & 255;
	b[13] = width >> 8;
	b[14] = height & 255;
	b[15] = height >> 8;
	b[16] = 24; // pixel size

	{
		int row, col;
		int rows, cols;

		rows = ( height );
		cols = ( width );

		outpixel = b + 18;

		for ( row = ( rows - 1 ); row >= 0; row-- )
		{
			inpixel = ( ( *pic ) + ( row * cols ) * 4 );

			for ( col = 0; col < cols; col++ )
			{
				*outpixel++ = *( inpixel + 2 );   // blue
				*outpixel++ = *( inpixel + 1 );   // green
				*outpixel++ = *( inpixel + 0 );   // red
				//*outpixel++ = *(inpixel + 3);	// alpha

				inpixel += 4;
			}
		}
	}

	ri.FS_WriteFile( name, outbuf, (int)( outpixel - outbuf ) );

	ri.Hunk_FreeTempMemory( outbuf );

}

/*
=============
SaveTGAAlpha

  saves out to 32 bit uncompressed format (with alpha)
=============
*/
void SaveTGAAlpha( char *name, byte **pic, int width, int height ) {
	byte    *inpixel, *outpixel;
	byte    *outbuf, *b;

	outbuf = ri.Hunk_AllocateTempMemory( width * height * 4 + 18 );
	b = outbuf;

	memset( b, 0, 18 );
	b[2] = 2;       // uncompressed type
	b[12] = width & 255;
	b[13] = width >> 8;
	b[14] = height & 255;
	b[15] = height >> 8;
	b[16] = 32; // pixel size

	{
		int row, col;
		int rows, cols;

		rows = ( height );
		cols = ( width );

		outpixel = b + 18;

		for ( row = ( rows - 1 ); row >= 0; row-- )
		{
			inpixel = ( ( *pic ) + ( row * cols ) * 4 );

			for ( col = 0; col < cols; col++ )
			{
				*outpixel++ = *( inpixel + 2 );   // blue
				*outpixel++ = *( inpixel + 1 );   // green
				*outpixel++ = *( inpixel + 0 );   // red
				*outpixel++ = *( inpixel + 3 );   // alpha

				inpixel += 4;
			}
		}
	}

	ri.FS_WriteFile( name, outbuf, (int)( outpixel - outbuf ) );

	ri.Hunk_FreeTempMemory( outbuf );

}

/*
==============
R_CropImage
==============
*/
#define CROPIMAGES_ENABLED
//#define FUNNEL_HACK
#define RESIZE
//#define QUICKTIME_BANNER
#define TWILTB2_HACK

qboolean R_CropImage( char *name, byte **pic, int border, int *width, int *height, int lastBox[2] ) {
#ifdef CROPIMAGES_ENABLED
	int row, col;
	int rows, cols;
	byte    *inpixel, *temppic, *outpixel;
	int mins[2], maxs[2];
	int diff[2];
	//int	newWidth;
	int /*a, max,*/ i;
	int alpha;
	//int	*center;
	qboolean /*invalid,*/ skip;
	vec3_t fCol, fScale;
	qboolean filterColors = qfalse;
	int fCount;
	float f,c;
#define FADE_BORDER_RANGE   ( ( *width ) / 40 )

	rows = ( *height );
	cols = ( *width );

	mins[0] = 99999;
	mins[1] = 99999;
	maxs[0] = -99999;
	maxs[1] = -99999;

#ifdef TWILTB2_HACK
	// find the filter color (use first few pixels)
	filterColors = qtrue;
	inpixel = ( *pic );
	VectorClear( fCol );
	for ( fCount = 0; fCount < 8; fCount++, inpixel += 4 ) {
		for ( i = 0; i < 3; i++ ) {
			if ( *( inpixel + i ) > 70 ) {
				continue;   // too bright, cant be noise
			}
			if ( fCol[i] < *( inpixel + i ) ) {
				fCol[i] = *( inpixel + i );
			}
		}
	}
	//VectorScale( fCol, 1.0/fCount, fCol );
	for ( i = 0; i < 3; i++ ) {
		fCol[i] += 4;
		fScale[i] = 255.0 / ( 255.0 - fCol[i] );
	}
#endif

	for ( row = 0; row < rows; row++ )
	{
		inpixel = ( ( *pic ) + ( row * cols ) * 4 );

		for ( col = 0; col < cols; col++, inpixel += 4 )
		{
			if ( filterColors ) {
				// special code for filtering the twiltb series
				for ( i = 0; i < 3; i++ ) {
					f = *( inpixel + i );
					f -= fCol[i];
					if ( f <= 0 ) {
						f = 0;
					} else { f *= fScale[i];}
					if ( f > 255 ) {
						f = 255;
					}
					*( inpixel + i ) = f;
				}
				// if this pixel is near the edge, then fade it out (just do a brightness fade)
				if ( (int *)inpixel ) {
					// calc the fade scale
					f = (float)row / FADE_BORDER_RANGE;
					if ( f > (float)( rows - row - 1 ) / FADE_BORDER_RANGE ) {
						f = (float)( rows - row - 1 ) / FADE_BORDER_RANGE;
					}
					if ( f > (float)( cols - col - 1 ) / FADE_BORDER_RANGE ) {
						f = (float)( cols - col - 1 ) / FADE_BORDER_RANGE;
					}
					if ( f > (float)( col ) / FADE_BORDER_RANGE ) {
						f = (float)( col ) / FADE_BORDER_RANGE;
					}
					if ( f < 1.0 ) {
						if ( f <= 0 ) {
							*( (int *)inpixel ) = 0;
						} else {
							f += 0.2 * crandom();
							if ( f < 1.0 ) {
								if ( f <= 0 ) {
									*( (int *)inpixel ) = 0;
								} else {
									f = 1.0 - f;
									for ( i = 0; i < 3; i++ ) {
										c = *( inpixel + i );
										c -= f * c;
										if ( c < 0 ) {
											c = 0;
										}
										*( inpixel + i ) = c;
									}
								}
							}
						}
					}
				}
				continue;
			}

			skip = qfalse;
#ifdef QUICKTIME_BANNER
			// hack for quicktime ripped images
			if ( ( col > cols - 3 || row > rows - 36 ) ) {
				// filter this pixel out
				*( inpixel + 0 ) = 0;
				*( inpixel + 1 ) = 0;
				*( inpixel + 2 ) = 0;
				skip = qtrue;
			}
#endif

			if ( !skip ) {
				if (    ( *( inpixel + 0 ) > 20 )       // blue
						||  ( *( inpixel + 1 ) > 20 ) // green
						||  ( *( inpixel + 2 ) > 20 ) ) { // red

					if ( col < mins[0] ) {
						mins[0] = col;
					}
					if ( col > maxs[0] ) {
						maxs[0] = col;
					}
					if ( row < mins[1] ) {
						mins[1] = row;
					}
					if ( row > maxs[1] ) {
						maxs[1] = row;
					}

				} else {
					// filter this pixel out
					*( inpixel + 0 ) = 0;
					*( inpixel + 1 ) = 0;
					*( inpixel + 2 ) = 0;
				}
			}

#ifdef FUNNEL_HACK  // scale brightness down
			for ( i = 0; i < 3; i++ ) {
				alpha = *( inpixel + i );
				if ( ( alpha -= 20 ) < 0 ) {
					alpha = 0;
				}
				*( inpixel + i ) = alpha;
			}
#endif

			// set the alpha component
			alpha = *( inpixel + 0 ); // + *(inpixel + 1) + *(inpixel + 2);
			if ( *( inpixel + 1 ) > alpha ) {
				alpha = *( inpixel + 1 );
			}
			if ( *( inpixel + 2 ) > alpha ) {
				alpha = *( inpixel + 2 );
			}
			//alpha = (int)((float)alpha / 3.0);
			//alpha /= 3;
			if ( alpha > 255 ) {
				alpha = 255;
			}
			*( inpixel + 3 ) = (byte)alpha;
		}
	}

#ifdef RESIZE
	return qtrue;
#endif

	// convert it so that the center is the center of the image
	// this is used for some explosions
	/*
	for (i=0; i<2; i++) {
		if (i==0)	center = width;
		else		center = height;

		if ((*center/2 - mins[i]) > (maxs[i] - *center/2)) {
			maxs[i] = *center/2 + (*center/2 - mins[i]);
		} else {
			mins[i] = *center/2 - (maxs[i] - *center/2);
		}
	}
	*/

	// HACK for funnel
#ifdef FUNNEL_HACK
	mins[0] = 210;
	maxs[0] = 430;
	mins[1] = 0;
	maxs[1] = *height - 1;

	for ( i = 0; i < 2; i++ ) {
		diff[i] = maxs[i] - mins[i];
	}
#else

#ifndef RESIZE
	// apply the border
	for ( i = 0; i < 2; i++ ) {
		mins[i] -= border;
		if ( mins[i] < 0 ) {
			mins[i] = 0;
		}
		maxs[i] += border;
		if ( i == 0 ) {
			if ( maxs[i] > *width - 1 ) {
				maxs[i] = *width - 1;
			}
		} else {
			if ( maxs[i] > *height - 1 ) {
				maxs[i] = *height - 1;
			}
		}
	}

	// we have the mins/maxs, so work out the best square to crop to
	for ( i = 0; i < 2; i++ ) {
		diff[i] = maxs[i] - mins[i];
	}

	// widen the axis that has the smallest diff
	a = -1;
	if ( diff[1] > diff[0] ) {
		a = 0;
		max = *width - 1;
	} else if ( diff[0] > diff[1] ) {
		a = 1;
		max = *height - 1;
	}
	if ( a >= 0 ) {
		invalid = qfalse;
		while ( diff[a] < diff[!a] ) {
			if ( invalid ) {
				Com_Printf( "unable to find a good crop size\n" );
				return qfalse;
			}
			invalid = qtrue;
			if ( mins[a] > 0 ) {
				mins[a] -= 1;
				diff[a] = maxs[a] - mins[a];
				invalid = qfalse;
			}
			if ( ( diff[a] < diff[!a] ) && ( maxs[a] < max ) ) {
				maxs[a] += 1;
				diff[a] = maxs[a] - mins[a];
				invalid = qfalse;
			}
		}
	}

	// make sure it's bigger or equal to the last one
	for ( i = 0; i < 2; i++ ) {
		if ( ( maxs[i] - mins[i] ) < lastBox[i] ) {
			if ( i == 0 ) {
				center = width;
			} else { center = height;}

			maxs[i] = *center / 2 + ( lastBox[i] / 2 );
			mins[i] = maxs[i] - lastBox[i];
			diff[i] = lastBox[i];
		}
	}
#else
	for ( i = 0; i < 2; i++ ) {
		diff[i] = maxs[i] - mins[i];
		lastBox[i] = diff[i];
	}
#endif  // RESIZE
#endif  // FUNNEL_HACK

	temppic = ri.Z_Malloc( sizeof( unsigned int ) * diff[0] * diff[1] );
	outpixel = temppic;

	for ( row = mins[1]; row < maxs[1]; row++ )
	{
		inpixel = ( ( *pic ) + ( row * cols ) * 4 );
		inpixel += mins[0] * 4;

		for ( col = mins[0]; col < maxs[0]; col++ )
		{
			*outpixel++ = *( inpixel + 0 );   // blue
			*outpixel++ = *( inpixel + 1 );   // green
			*outpixel++ = *( inpixel + 2 );   // red
			*outpixel++ = *( inpixel + 3 );   // alpha

			inpixel += 4;
		}
	}

	// for some reason this causes memory drop, not worth investigating (dev command only)
	//ri.Free( *pic );

	*pic = temppic;

	*width = diff[0];
	*height = diff[1];

	return qtrue;
#else
	return qtrue;   // shutup the compiler
#endif
}


/*
===============
R_CropAndNumberImagesInDirectory
===============
*/
void    R_CropAndNumberImagesInDirectory( char *dir, char *ext, int maxWidth, int maxHeight, int withAlpha ) {
#ifdef CROPIMAGES_ENABLED
	char    **fileList;
	int numFiles, j;
#ifndef RESIZE
	int i;
#endif
	byte    *pic, *temppic;
	int width, height, newWidth, newHeight;
	GLenum  picFormat;
	int picNumMips;
	char    *pch;
	int b,c,d,lastNumber;
	int lastBox[2] = {0,0};

	fileList = ri.FS_ListFiles( dir, ext, &numFiles );

	if ( !numFiles ) {
		ri.Printf( PRINT_ALL, "no '%s' files in directory '%s'\n", ext, dir );
		return;
	}

	ri.Printf( PRINT_ALL, "%i files found, beginning processing..\n", numFiles );

	for ( j = 0; j < numFiles; j++ ) {
		char filename[MAX_QPATH], outfilename[MAX_QPATH];

		if ( !Q_strncmp( fileList[j], "spr", 3 ) ) {
			continue;
		}

		Com_sprintf( filename, sizeof( filename ), "%s/%s", dir, fileList[j] );
		ri.Printf( PRINT_ALL, "...cropping '%s'.. ", filename );

		R_LoadImage( filename, &pic, &width, &height, &picFormat, &picNumMips, 1, qfalse );
		if ( !pic ) {
			ri.Printf( PRINT_ALL, "error reading file, ignoring.\n" );
			continue;
		}

		// file has been read, crop it, resize it down to a power of 2, then save
		if ( !R_CropImage( filename, &pic, 6, &width, &height, lastBox ) ) {
			ri.Printf( PRINT_ALL, "unable to crop image.\n" );
			//ri.Free( pic );
			break;
		}
#ifndef RESIZE
		for ( i = 2; ( 1 << i ) <= maxWidth; i++ ) {
			if ( ( width < ( 1 << i ) ) && ( width > ( 1 << ( i - 1 ) ) ) ) {
				newWidth = ( 1 << ( i - 1 ) );
				if ( newWidth > maxWidth ) {
					newWidth = maxWidth;
				}
				newHeight = newWidth;
				temppic = ri.Z_Malloc( sizeof( unsigned int ) * newWidth * newHeight );
				ResampleTexture( (unsigned int *)pic, width, height, (unsigned int *)temppic, newWidth, newHeight );
				memcpy( pic, temppic, sizeof( unsigned int ) * newWidth * newHeight );
				ri.Free( temppic );
				width = height = newWidth;
				break;
			}
		}
		if ( width > maxWidth ) {
			// we need to force the scale downwards
			newWidth = maxWidth;
			newHeight = maxWidth;
			temppic = ri.Z_Malloc( sizeof( unsigned int ) * newWidth * newHeight );
			ResampleTexture( (unsigned int *)pic, width, height, (unsigned int *)temppic, newWidth, newHeight );
			memcpy( pic, temppic, sizeof( unsigned int ) * newWidth * newHeight );
			ri.Free( temppic );
			width = newWidth;
			height = newHeight;
		}
#else
		newWidth = maxWidth;
		newHeight = maxHeight;
		temppic = ri.Z_Malloc( sizeof( unsigned int ) * newWidth * newHeight );
		ResampleTexture( pic, width, height, temppic, newWidth, newHeight );
		memcpy( pic, temppic, sizeof( unsigned int ) * newWidth * newHeight );
		ri.Free( temppic );
		width = newWidth;
		height = newHeight;
#endif

		// set the new filename
		pch = strrchr( filename, '/' );
		*pch = '\0';
		lastNumber = j;
		b = lastNumber / 100;
		lastNumber -= b * 100;
		c = lastNumber / 10;
		lastNumber -= c * 10;
		d = lastNumber;
		Com_sprintf( outfilename, sizeof( outfilename ), "%s/spr%i%i%i.tga", filename, b, c, d );

		if ( withAlpha ) {
			SaveTGAAlpha( outfilename, &pic, width, height );
		} else {
			SaveTGA( outfilename, &pic, width, height );
		}

		// free the pixel data
		//ri.Free( pic );

		ri.Printf( PRINT_ALL, "done.\n" );
	}
#endif
}

/*
==============
R_CropImages_f
==============
*/
void R_CropImages_f( void ) {
#ifdef CROPIMAGES_ENABLED
	if ( ri.Cmd_Argc() < 5 ) {
		ri.Printf( PRINT_ALL, "syntax: cropimages <dir> <extension> <maxWidth> <maxHeight> <alpha 0/1>\neg: 'cropimages sprites/fire1 .tga 64 64 0'\n" );
		return;
	}
	R_CropAndNumberImagesInDirectory( ri.Cmd_Argv( 1 ), ri.Cmd_Argv( 2 ), atoi( ri.Cmd_Argv( 3 ) ), atoi( ri.Cmd_Argv( 4 ) ), atoi( ri.Cmd_Argv( 5 ) ) );
#else
	ri.Printf( PRINT_ALL, "This command has been disabled.\n" );
#endif
}
// done.

