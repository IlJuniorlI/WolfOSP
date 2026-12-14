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

// vk_gl.c -- the part of OpenGL 1.x the opengl1 renderer uses, on Vulkan:
// state, matrices, client arrays and immediate mode, textures, draws,
// clears and read-backs. The opengl1 renderer's qgl* pointers lead here.

#include "vk_local.h"

#define VKGL_UNITS			2
#define VKGL_MAX_PENDING	256		// copies waiting for one texture: past this they go in
#define VKGL_BAND_BYTES		( 4 * 1024 * 1024 )	// a bigger level is staged in bands of rows
#define VKGL_MAX_SIZE		8192	// the texture size the renderer is told
#define VKGL_MAX_NAMES		( 1 << 20 )	// texture names above this aren't taken
#define VKGL_MV_DEPTH		32
#define VKGL_PROJ_DEPTH		4
#define VKGL_MAX_SAMPLERS	( 6 * 2 * 2 * 2 * 16 )	// every VKGL_SamplerKey: min, mag, wrap s and t, anisotropy
#define VKGL_PIPELINE_SLOTS	1024		// hash slots at first; doubled when 3/4 full
#define VKGL_SET_POOL_SIZE	1024
#define VKGL_DEPTH_RING		1024		// depth tests in flight, a power of two
#define VKGL_ANSWER_BITS	12			// 4096 slots for corona depth answers
#define VKGL_ANSWER_PROBES	16			// the slots an answer can be in, from its tag's hash

typedef enum {
	VKGL_SWIZZLE_RGBA,
	VKGL_SWIZZLE_RGB,			// alpha 1
	VKGL_SWIZZLE_LUMINANCE,		// r r r 1
	VKGL_SWIZZLE_LUMINANCE_ALPHA
	// no GL_ALPHA: the renderer makes none, and OpenGL draws their colour as the fragment's
} vkglSwizzle_t;

// texture data waiting in staging for its copy
typedef struct {
	int				level, x, y, w, h;
	vkChunk_t		*chunk;		// NULL: no data (glTexImage2D with NULL pixels)
	VkDeviceSize	offset;
} vkglUpload_t;

typedef struct {
	// as OpenGL sees it
	int				width, height;	// level 0
	int				levels;			// specified from level 0 on without a gap
	vkglSwizzle_t	swizzle;
	GLint			internalFormat;	// level 0's, as asked for
	GLenum			minFilter, magFilter, wrapS, wrapT;
	int				anisotropy;

	// in Vulkan
	VkImage			image;
	VkImageView		view;
	vkMem_t			mem;
	int				imageWidth, imageHeight, imageLevels;
	vkglSwizzle_t	viewSwizzle;

	VkDescriptorSet	set;
	VkDescriptorPool setPool;
	uint32_t		setSampler;

	vkglUpload_t	*pending;		// malloc'd, freed once the copies are in
	int				numPending, maxPending;
	qboolean		listed;			// in vkgl.pendingList
} vkglTexture_t;

typedef struct {
	qboolean		enabled;
	int				size;
	GLenum			type;
	int				stride;
	const void		*ptr;
} vkglArray_t;

// the streams of one draw; NULL colour or texture coordinates: the current ones
typedef struct {
	const void		*pos;			// x, y and z floats
	int				posStride;
	const void		*color;			// 4 bytes
	int				colorStride;
	const float		*tc[VKGL_UNITS];
	int				tcStride[VKGL_UNITS];
} vkglArrays_t;

typedef struct {
	const void		*idx;		// NULL: first, first + 1, ...
	GLenum			type;
	int				first;
} vkglIndexSrc_t;

typedef struct {
	uint64_t		key;
	VkPipeline		pipeline;
} vkglPipeline_t;

typedef struct {
	uint32_t		key;
	VkSampler		sampler;
} vkglSampler_t;

typedef struct {
	// enables
	qboolean		blend, depthTest, cullFace, alphaTest, fog, scissorTest;
	qboolean		polygonOffsetFill, polygonOffsetLine, stencilTest, clipPlane0;
	qboolean		texture2D[VKGL_UNITS];

	GLenum			blendSrc, blendDst;
	GLenum			depthFunc;
	qboolean		depthMask;
	GLenum			cullFaceMode;
	GLenum			alphaFunc;
	float			alphaRef;
	qboolean		colorMask[4];
	GLenum			polygonMode;
	float			polygonFactor, polygonUnits;
	GLenum			stencilFunc;
	int				stencilRef;
	uint32_t		stencilValueMask, stencilWriteMask;
	GLenum			stencilFail, stencilZFail, stencilZPass;
	float			lineWidth;

	int				viewport[4];
	int				scissor[4];
	float			depthNear, depthFar;
	float			clearColor[4];
	float			clearDepth;
	int				clearStencil;

	GLenum			fogMode;
	float			fogDensity, fogStart, fogEnd;
	float			fogColor[4];

	int				activeTexture, clientActiveTexture;
	GLuint			boundTexture[VKGL_UNITS];
	GLenum			texEnv[VKGL_UNITS];

	float			color[4];
	float			texCoord[VKGL_UNITS][2];

	vkglArray_t		vertexArray, colorArray, texCoordArray[VKGL_UNITS];

	GLenum			matrixMode;
	float			modelView[VKGL_MV_DEPTH][16];
	int				modelViewDepth;
	float			projection[VKGL_PROJ_DEPTH][16];
	int				projectionDepth;
	float			clipPlane[4];		// eye space

	int				packAlignment, unpackAlignment;
} vkglState_t;

// a depth test waiting for the card
typedef struct {
	unsigned		tag;
	int64_t			frame;
	int				x, y;			// in the image, rows from the top
	float			threshold;
	uint64_t		value;			// the submit it went with, 0 before that
} vkglDepthTest_t;

// the last answer for a tag
typedef struct {
	qboolean		known;
	unsigned		tag;
	int64_t			frame;
	int				nearer;			// 1 if the depth there was nearer than the threshold
} vkglDepthAnswer_t;

static struct {
	vkglState_t		s;

	vkglTexture_t	**textures;
	int				maxTextures;
	int				nextName;
	vkglTexture_t	white;
	int				*pendingList;
	int				numPending, maxPending;
	vkglTexture_t	*uploadTarget;		// the texture VK_StagingAlloc is getting room for

	uint32_t		*corners;			// a GL_POLYGON's in line mode
	int				maxCorners;

	VkDescriptorPool *setPools;
	int				numSetPools;

	vkglSampler_t	samplers[VKGL_MAX_SAMPLERS];
	int				numSamplers;

	vkglPipeline_t	*pipelines;
	int				numPipelines, maxPipelines;		// maxPipelines: slots, a power of two

	// immediate mode
	qboolean		inBegin;
	GLenum			beginMode;
	float			*immPos;		// 4 per vertex
	byte			*immColor;
	float			*immTc[VKGL_UNITS];
	int				immCount, immMax;
	float			immFirstColor[4];	// the first vertex's
	qboolean		immOneColor;		// every vertex has it

	// glLockArraysEXT: positions copied once for the draws in between
	qboolean		locked;
	int				lockFirst, lockCount;
	VkBuffer		lockBuffer;
	VkDeviceSize	lockOffset;
	const void		*lockPtr;
	int				lockStride;
	uint32_t		lockSerial;

	// what the frame's command buffer has bound
	VkPipeline		boundPipeline;
	VkViewport		boundViewport;
	VkRect2D		boundScissor;
	float			boundBias[2];
	uint32_t		boundStencil[3];
	float			boundLineWidth;
	VkDescriptorSet	boundSets[VKGL_UNITS];
	vkChunk_t		*boundUboChunk;
	uint32_t		boundUboOffset;
	vkPush_t		boundPush;
	qboolean		dynamicKnown;

	// uniforms
	qboolean		uniformsDirty;
	vkChunk_t		*uboChunk;
	uint32_t		uboOffset;

	// depth tests without waiting (coronas): a ring, oldest first;
	// copied <= head, stamped <= copied, tail <= stamped
	VkBuffer		depthBuffer;	// a texel for each ring entry
	VkDeviceMemory	depthMemory;
	byte			*depthMapped;
	qboolean		depthCoherent;
	vkglDepthTest_t	depthTests[VKGL_DEPTH_RING];
	unsigned		depthHead, depthCopied, depthStamped, depthTail;
	vkglDepthAnswer_t depthAnswers[1 << VKGL_ANSWER_BITS];
	int64_t			depthCollected;	// vk.frameCount + 1 at the last collect
	int64_t			depthRetry;		// no room for the ring: vk.frameCount to try again

	char			extensions[512];
	char			renderer[256];
	char			version[128];
	qboolean		warned[16];
} vkgl;

#define S vkgl.s

// the biggest texture side the renderer is told of, which keeps a banded
// mip chain inside VKGL_MAX_PENDING
static int VKGL_MaxSize( void ) {
	return vk.props.limits.maxImageDimension2D < VKGL_MAX_SIZE ? (int)vk.props.limits.maxImageDimension2D : VKGL_MAX_SIZE;
}

static void VKGL_WarnOnce( int which, const char *msg ) {
	if ( !vkgl.warned[which] ) {
		vkgl.warned[which] = qtrue;
		ri.Printf( PRINT_DEVELOPER, "^3Vulkan: %s\n", msg );
	}
}

/*
==============================================================================

MATRICES

==============================================================================
*/

static void VKGL_Identity( float *m ) {
	Com_Memset( m, 0, 16 * sizeof( float ) );
	m[0] = m[5] = m[10] = m[15] = 1.0f;
}

// out = a * b, column-major as OpenGL keeps them
static void VKGL_Multiply( const float *a, const float *b, float *out ) {
	float t[16];
	int c, r;

	for ( c = 0; c < 4; c++ ) {
		for ( r = 0; r < 4; r++ ) {
			t[c * 4 + r] = a[0 * 4 + r] * b[c * 4 + 0] + a[1 * 4 + r] * b[c * 4 + 1] +
				a[2 * 4 + r] * b[c * 4 + 2] + a[3 * 4 + r] * b[c * 4 + 3];
		}
	}
	Com_Memcpy( out, t, sizeof( t ) );
}

static qboolean VKGL_Invert( const float *m, float *out ) {
	float inv[16], det;
	int i;

	inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
	inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
	inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
	inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
	inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
	inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
	inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
	inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
	inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
	inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
	inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
	inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
	inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
	inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
	inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
	inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];

	det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
	if ( det == 0.0f ) {
		return qfalse;
	}
	det = 1.0f / det;
	for ( i = 0; i < 16; i++ ) {
		out[i] = inv[i] * det;
	}
	return qtrue;
}

static float *VKGL_CurrentMatrix( void ) {
	static float unused[16];	// GL_TEXTURE: the renderer never selects it

	switch ( S.matrixMode ) {
		case GL_MODELVIEW:	return S.modelView[S.modelViewDepth];
		case GL_PROJECTION:	return S.projection[S.projectionDepth];
		default:			return unused;
	}
}

static void VKGL_MatrixChanged( void ) {
	vkgl.uniformsDirty = qtrue;
}

void APIENTRY vkgl_MatrixMode( GLenum mode ) {
	S.matrixMode = mode;
}

void APIENTRY vkgl_LoadIdentity( void ) {
	VKGL_Identity( VKGL_CurrentMatrix() );
	VKGL_MatrixChanged();
}

void APIENTRY vkgl_LoadMatrixf( const GLfloat *m ) {
	Com_Memcpy( VKGL_CurrentMatrix(), m, 16 * sizeof( float ) );
	VKGL_MatrixChanged();
}

static void VKGL_MultMatrix( const float *m ) {
	float *c = VKGL_CurrentMatrix();
	VKGL_Multiply( c, m, c );
	VKGL_MatrixChanged();
}

void APIENTRY vkgl_PushMatrix( void ) {
	int *depth, max;
	float *stack;

	switch ( S.matrixMode ) {
		case GL_MODELVIEW:	depth = &S.modelViewDepth; max = VKGL_MV_DEPTH; stack = S.modelView[0]; break;
		case GL_PROJECTION:	depth = &S.projectionDepth; max = VKGL_PROJ_DEPTH; stack = S.projection[0]; break;
		default:			return;
	}
	if ( *depth + 1 >= max ) {
		VKGL_WarnOnce( 0, "glPushMatrix: stack overflow" );
		return;
	}
	Com_Memcpy( stack + ( *depth + 1 ) * 16, stack + *depth * 16, 16 * sizeof( float ) );
	( *depth )++;
}

void APIENTRY vkgl_PopMatrix( void ) {
	int *depth;

	switch ( S.matrixMode ) {
		case GL_MODELVIEW:	depth = &S.modelViewDepth; break;
		case GL_PROJECTION:	depth = &S.projectionDepth; break;
		default:			return;
	}
	if ( *depth == 0 ) {
		VKGL_WarnOnce( 1, "glPopMatrix: stack underflow" );
		return;
	}
	( *depth )--;
	VKGL_MatrixChanged();
}

void APIENTRY vkgl_Translatef( GLfloat x, GLfloat y, GLfloat z ) {
	float m[16];

	VKGL_Identity( m );
	m[12] = x;
	m[13] = y;
	m[14] = z;
	VKGL_MultMatrix( m );
}

void APIENTRY vkgl_Ortho( GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f ) {
	float m[16];

	Com_Memset( m, 0, sizeof( m ) );
	m[0] = 2.0 / ( r - l );
	m[5] = 2.0 / ( t - b );
	m[10] = -2.0 / ( f - n );
	m[12] = -( r + l ) / ( r - l );
	m[13] = -( t + b ) / ( t - b );
	m[14] = -( f + n ) / ( f - n );
	m[15] = 1.0f;
	VKGL_MultMatrix( m );
}

void APIENTRY vkgl_Frustum( GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f ) {
	float m[16];

	Com_Memset( m, 0, sizeof( m ) );
	m[0] = 2.0 * n / ( r - l );
	m[5] = 2.0 * n / ( t - b );
	m[8] = ( r + l ) / ( r - l );
	m[9] = ( t + b ) / ( t - b );
	m[10] = -( f + n ) / ( f - n );
	m[11] = -1.0f;
	m[14] = -2.0 * f * n / ( f - n );
	VKGL_MultMatrix( m );
}

void APIENTRY vkgl_ClipPlane( GLenum plane, const GLdouble *eq ) {
	float inv[16], p[4];
	const float *mv = S.modelView[S.modelViewDepth];
	int j;

	if ( plane != GL_CLIP_PLANE0 ) {
		VKGL_WarnOnce( 2, "only GL_CLIP_PLANE0 is there" );
		return;
	}
	// OpenGL keeps it in eye space: the plane times the inverse modelview
	p[0] = eq[0];
	p[1] = eq[1];
	p[2] = eq[2];
	p[3] = eq[3];
	if ( !VKGL_Invert( mv, inv ) ) {
		VKGL_Identity( inv );
	}
	for ( j = 0; j < 4; j++ ) {
		S.clipPlane[j] = p[0] * inv[j * 4 + 0] + p[1] * inv[j * 4 + 1] + p[2] * inv[j * 4 + 2] + p[3] * inv[j * 4 + 3];
	}
	vkgl.uniformsDirty = qtrue;
}

/*
==============================================================================

STATE

==============================================================================
*/

static qboolean *VKGL_Cap( GLenum cap ) {
	switch ( cap ) {
		case GL_BLEND:					return &S.blend;
		case GL_DEPTH_TEST:				return &S.depthTest;
		case GL_CULL_FACE:				return &S.cullFace;
		case GL_ALPHA_TEST:				return &S.alphaTest;
		case GL_FOG:					return &S.fog;
		case GL_SCISSOR_TEST:			return &S.scissorTest;
		case GL_POLYGON_OFFSET_FILL:	return &S.polygonOffsetFill;
		case GL_POLYGON_OFFSET_LINE:	return &S.polygonOffsetLine;
		case GL_STENCIL_TEST:			return &S.stencilTest;
		case GL_CLIP_PLANE0:			return &S.clipPlane0;
		case GL_TEXTURE_2D:				return &S.texture2D[S.activeTexture];
		default:						return NULL;
	}
}

void APIENTRY vkgl_Enable( GLenum cap ) {
	qboolean *p = VKGL_Cap( cap );
	if ( p ) {
		*p = qtrue;
	}
}

void APIENTRY vkgl_Disable( GLenum cap ) {
	qboolean *p = VKGL_Cap( cap );
	if ( p ) {
		*p = qfalse;
	}
}

static vkglArray_t *VKGL_ClientArray( GLenum cap ) {
	switch ( cap ) {
		case GL_VERTEX_ARRAY:			return &S.vertexArray;
		case GL_COLOR_ARRAY:			return &S.colorArray;
		case GL_TEXTURE_COORD_ARRAY:	return &S.texCoordArray[S.clientActiveTexture];
		default:						return NULL;
	}
}

GLboolean APIENTRY vkgl_IsEnabled( GLenum cap ) {
	qboolean *p = VKGL_Cap( cap );
	vkglArray_t *a;

	if ( p ) {
		return *p ? GL_TRUE : GL_FALSE;
	}
	a = VKGL_ClientArray( cap );
	if ( a ) {
		return a->enabled ? GL_TRUE : GL_FALSE;
	}
	return GL_FALSE;
}

void APIENTRY vkgl_EnableClientState( GLenum cap ) {
	vkglArray_t *a = VKGL_ClientArray( cap );
	if ( a ) {
		a->enabled = qtrue;
	}
}

void APIENTRY vkgl_DisableClientState( GLenum cap ) {
	vkglArray_t *a = VKGL_ClientArray( cap );
	if ( a ) {
		a->enabled = qfalse;
	}
}

static void VKGL_SetArray( vkglArray_t *a, GLint size, GLenum type, GLsizei stride, const GLvoid *ptr ) {
	a->size = size;
	a->type = type;
	a->stride = stride;
	a->ptr = ptr;
}

void APIENTRY vkgl_VertexPointer( GLint size, GLenum type, GLsizei stride, const GLvoid *ptr ) {
	VKGL_SetArray( &S.vertexArray, size, type, stride, ptr );
}

void APIENTRY vkgl_ColorPointer( GLint size, GLenum type, GLsizei stride, const GLvoid *ptr ) {
	VKGL_SetArray( &S.colorArray, size, type, stride, ptr );
}

void APIENTRY vkgl_TexCoordPointer( GLint size, GLenum type, GLsizei stride, const GLvoid *ptr ) {
	VKGL_SetArray( &S.texCoordArray[S.clientActiveTexture], size, type, stride, ptr );
}

void APIENTRY vkgl_NormalPointer( GLenum type, GLsizei stride, const GLvoid *ptr ) {
	// no lighting
}

void APIENTRY vkgl_BlendFunc( GLenum sfactor, GLenum dfactor ) {
	S.blendSrc = sfactor;
	S.blendDst = dfactor;
}

void APIENTRY vkgl_DepthFunc( GLenum func ) {
	S.depthFunc = func;
}

void APIENTRY vkgl_DepthMask( GLboolean flag ) {
	S.depthMask = flag != GL_FALSE;
}

void APIENTRY vkgl_DepthRange( GLclampd n, GLclampd f ) {
	S.depthNear = Com_Clamp( 0.0f, 1.0f, n );
	S.depthFar = Com_Clamp( 0.0f, 1.0f, f );
}

void APIENTRY vkgl_CullFace( GLenum mode ) {
	S.cullFaceMode = mode;
}

void APIENTRY vkgl_AlphaFunc( GLenum func, GLclampf ref ) {
	S.alphaFunc = func;
	S.alphaRef = Com_Clamp( 0.0f, 1.0f, ref );
}

void APIENTRY vkgl_ColorMask( GLboolean r, GLboolean g, GLboolean b, GLboolean a ) {
	S.colorMask[0] = r != GL_FALSE;
	S.colorMask[1] = g != GL_FALSE;
	S.colorMask[2] = b != GL_FALSE;
	S.colorMask[3] = a != GL_FALSE;
}

void APIENTRY vkgl_PolygonMode( GLenum face, GLenum mode ) {
	S.polygonMode = mode;
}

void APIENTRY vkgl_PolygonOffset( GLfloat factor, GLfloat units ) {
	S.polygonFactor = factor;
	S.polygonUnits = units;
}

void APIENTRY vkgl_StencilFunc( GLenum func, GLint ref, GLuint mask ) {
	S.stencilFunc = func;
	S.stencilRef = ref;
	S.stencilValueMask = mask;
}

void APIENTRY vkgl_StencilMask( GLuint mask ) {
	S.stencilWriteMask = mask;
}

void APIENTRY vkgl_StencilOp( GLenum fail, GLenum zfail, GLenum zpass ) {
	S.stencilFail = fail;
	S.stencilZFail = zfail;
	S.stencilZPass = zpass;
}

void APIENTRY vkgl_LineWidth( GLfloat width ) {
	S.lineWidth = width;
}

void APIENTRY vkgl_Viewport( GLint x, GLint y, GLsizei w, GLsizei h ) {
	S.viewport[0] = x;
	S.viewport[1] = y;
	S.viewport[2] = w;
	S.viewport[3] = h;
}

void APIENTRY vkgl_Scissor( GLint x, GLint y, GLsizei w, GLsizei h ) {
	S.scissor[0] = x;
	S.scissor[1] = y;
	S.scissor[2] = w;
	S.scissor[3] = h;
}

void APIENTRY vkgl_ClearColor( GLclampf r, GLclampf g, GLclampf b, GLclampf a ) {
	S.clearColor[0] = Com_Clamp( 0.0f, 1.0f, r );
	S.clearColor[1] = Com_Clamp( 0.0f, 1.0f, g );
	S.clearColor[2] = Com_Clamp( 0.0f, 1.0f, b );
	S.clearColor[3] = Com_Clamp( 0.0f, 1.0f, a );
}

void APIENTRY vkgl_ClearDepth( GLclampd depth ) {
	S.clearDepth = Com_Clamp( 0.0f, 1.0f, depth );
}

void APIENTRY vkgl_ClearStencil( GLint s ) {
	S.clearStencil = s;
}

void APIENTRY vkgl_ShadeModel( GLenum mode ) {
	// smooth only; the renderer asks for flat with REPLACE_MODE, which it isn't built with
}

void APIENTRY vkgl_Hint( GLenum target, GLenum mode ) {
}

void APIENTRY vkgl_DrawBuffer( GLenum mode ) {
	// one buffer, presented at the swap
}

void APIENTRY vkgl_PixelStorei( GLenum pname, GLint param ) {
	if ( param != 1 && param != 2 && param != 4 && param != 8 ) {
		return;
	}
	if ( pname == GL_PACK_ALIGNMENT ) {
		S.packAlignment = param;
	} else if ( pname == GL_UNPACK_ALIGNMENT ) {
		S.unpackAlignment = param;
	}
}

// the uniforms only when a value changes: the renderer sets them for every fogged batch
void APIENTRY vkgl_Fogf( GLenum pname, GLfloat param ) {
	switch ( pname ) {
		case GL_FOG_DENSITY:	if ( S.fogDensity == param ) { return; } S.fogDensity = param; break;
		case GL_FOG_START:		if ( S.fogStart == param ) { return; } S.fogStart = param; break;
		case GL_FOG_END:		if ( S.fogEnd == param ) { return; } S.fogEnd = param; break;
		case GL_FOG_MODE:		S.fogMode = (GLenum)param; return;	// in the push constants
		default:				return;
	}
	vkgl.uniformsDirty = qtrue;
}

void APIENTRY vkgl_Fogi( GLenum pname, GLint param ) {
	vkgl_Fogf( pname, param );
}

void APIENTRY vkgl_Fogfv( GLenum pname, const GLfloat *params ) {
	if ( pname == GL_FOG_COLOR ) {
		float c[4];
		int i;
		for ( i = 0; i < 4; i++ ) {
			c[i] = Com_Clamp( 0.0f, 1.0f, params[i] );
		}
		if ( memcmp( c, S.fogColor, sizeof( c ) ) ) {
			Com_Memcpy( S.fogColor, c, sizeof( c ) );
			vkgl.uniformsDirty = qtrue;
		}
	} else {
		vkgl_Fogf( pname, params[0] );
	}
}

void APIENTRY vkgl_TexEnvf( GLenum target, GLenum pname, GLfloat param ) {
	if ( target == GL_TEXTURE_ENV && pname == GL_TEXTURE_ENV_MODE ) {
		S.texEnv[S.activeTexture] = (GLenum)param;
	}
}

static void APIENTRY vkgl_ActiveTextureARB( GLenum texture ) {
	int unit = texture - GL_TEXTURE0_ARB;
	if ( unit >= 0 && unit < VKGL_UNITS ) {
		S.activeTexture = unit;
	}
}

static void APIENTRY vkgl_ClientActiveTextureARB( GLenum texture ) {
	int unit = texture - GL_TEXTURE0_ARB;
	if ( unit >= 0 && unit < VKGL_UNITS ) {
		S.clientActiveTexture = unit;
	}
}

void APIENTRY vkgl_Color4f( GLfloat r, GLfloat g, GLfloat b, GLfloat a ) {
	S.color[0] = r;
	S.color[1] = g;
	S.color[2] = b;
	S.color[3] = a;
}

void APIENTRY vkgl_Color3f( GLfloat r, GLfloat g, GLfloat b ) {
	vkgl_Color4f( r, g, b, 1.0f );
}

void APIENTRY vkgl_Color3fv( const GLfloat *v ) {
	vkgl_Color4f( v[0], v[1], v[2], 1.0f );
}

void APIENTRY vkgl_Color4ub( GLubyte r, GLubyte g, GLubyte b, GLubyte a ) {
	vkgl_Color4f( r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f );
}

void APIENTRY vkgl_Color4ubv( const GLubyte *v ) {
	vkgl_Color4ub( v[0], v[1], v[2], v[3] );
}

void APIENTRY vkgl_TexCoord2f( GLfloat s, GLfloat t ) {
	S.texCoord[0][0] = s;
	S.texCoord[0][1] = t;
}

void APIENTRY vkgl_TexCoord2fv( const GLfloat *v ) {
	vkgl_TexCoord2f( v[0], v[1] );
}

void APIENTRY vkgl_MultiTexCoord4f( GLenum target, GLfloat s, GLfloat t, GLfloat r, GLfloat q ) {
	int unit = target - GL_TEXTURE0_ARB;
	if ( unit >= 0 && unit < VKGL_UNITS ) {
		S.texCoord[unit][0] = s;
		S.texCoord[unit][1] = t;
	}
}

static void APIENTRY vkgl_MultiTexCoord2fARB( GLenum target, GLfloat s, GLfloat t ) {
	vkgl_MultiTexCoord4f( target, s, t, 0.0f, 1.0f );
}

static void APIENTRY vkgl_LockArraysEXT( GLint first, GLsizei count );
static void APIENTRY vkgl_UnlockArraysEXT( void );

GLenum APIENTRY vkgl_GetError( void ) {
	return GL_NO_ERROR;
}

void APIENTRY vkgl_GetIntegerv( GLenum pname, GLint *params ) {
	switch ( pname ) {
		case GL_MAX_TEXTURE_SIZE:
			*params = VKGL_MaxSize();
			break;
		case GL_MAX_TEXTURE_UNITS_ARB:
			*params = VKGL_UNITS;
			break;
		case GL_PACK_ALIGNMENT:
			*params = S.packAlignment;
			break;
		case GL_UNPACK_ALIGNMENT:
			*params = S.unpackAlignment;
			break;
		case GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT:
			*params = vk.samplerAnisotropy ? (GLint)vk.props.limits.maxSamplerAnisotropy : 1;
			break;
		default:
			*params = 0;
			break;
	}
}

void APIENTRY vkgl_GetBooleanv( GLenum pname, GLboolean *params ) {
	if ( pname == GL_COLOR_WRITEMASK ) {
		params[0] = S.colorMask[0];
		params[1] = S.colorMask[1];
		params[2] = S.colorMask[2];
		params[3] = S.colorMask[3];
	} else {
		*params = GL_FALSE;
	}
}

const GLubyte * APIENTRY vkgl_GetString( GLenum name ) {
	switch ( name ) {
		case GL_VENDOR:		return (const GLubyte *)VK_DeviceVendor();
		case GL_RENDERER:	return (const GLubyte *)vkgl.renderer;
		case GL_VERSION:	return (const GLubyte *)vkgl.version;
		case GL_EXTENSIONS:	return (const GLubyte *)vkgl.extensions;
		default:			return NULL;
	}
}

void APIENTRY vkgl_Flush( void ) {
}

void APIENTRY vkgl_Finish( void ) {
	VK_WaitSubmitted();
}

/*
==============================================================================

TEXTURES

==============================================================================
*/

static vkglTexture_t *VKGL_Texture( GLuint name, qboolean create ) {
	if ( !name ) {
		return NULL;		// the default texture: drawn as white
	}
	if ( name >= (GLuint)vkgl.maxTextures ) {
		vkglTexture_t **n;
		int max;

		if ( !create || name >= VKGL_MAX_NAMES ) {
			return NULL;
		}
		max = vkgl.maxTextures ? vkgl.maxTextures : 1024;
		while ( (GLuint)max <= name ) {
			max *= 2;
		}
		n = realloc( vkgl.textures, max * sizeof( *n ) );
		if ( !n ) {
			ri.Error( ERR_FATAL, "Vulkan: out of memory for textures" );
		}
		Com_Memset( n + vkgl.maxTextures, 0, ( max - vkgl.maxTextures ) * sizeof( *n ) );
		vkgl.textures = n;
		vkgl.maxTextures = max;
	}
	if ( !vkgl.textures[name] && create ) {
		vkglTexture_t *t = calloc( 1, sizeof( *t ) );
		if ( !t ) {
			ri.Error( ERR_FATAL, "Vulkan: out of memory for a texture" );
		}
		t->minFilter = GL_NEAREST_MIPMAP_LINEAR;	// OpenGL's defaults
		t->magFilter = GL_LINEAR;
		t->wrapS = t->wrapT = GL_REPEAT;
		t->anisotropy = 1;
		vkgl.textures[name] = t;
	}
	return vkgl.textures[name];
}

static vkglTexture_t *VKGL_BoundTexture( void ) {
	return VKGL_Texture( S.boundTexture[S.activeTexture], qtrue );
}

void APIENTRY vkgl_GenTextures( GLsizei n, GLuint *textures ) {
	int i;

	for ( i = 0; i < n; i++ ) {
		while ( vkgl.nextName < vkgl.maxTextures && vkgl.textures[vkgl.nextName] ) {
			vkgl.nextName++;
		}
		textures[i] = vkgl.nextName;
		VKGL_Texture( vkgl.nextName, qtrue );
		vkgl.nextName++;
	}
}

static void VKGL_DropPending( vkglTexture_t *t, int index ) {
	if ( t->pending[index].chunk ) {
		t->pending[index].chunk->pendingRefs--;
	}
	memmove( &t->pending[index], &t->pending[index + 1], ( t->numPending - index - 1 ) * sizeof( vkglUpload_t ) );
	t->numPending--;
}

static void VKGL_RetireTexture( vkglTexture_t *t, qboolean image, qboolean view ) {
	vkRetire_t r;

	Com_Memset( &r, 0, sizeof( r ) );
	if ( t->set ) {
		r.set = t->set;
		r.setPool = t->setPool;
		t->set = VK_NULL_HANDLE;
	}
	if ( view && t->view ) {
		r.view = t->view;
		t->view = VK_NULL_HANDLE;
	}
	if ( image && t->image ) {
		r.image = t->image;
		r.mem = t->mem;
		t->image = VK_NULL_HANDLE;
		Com_Memset( &t->mem, 0, sizeof( t->mem ) );
	}
	if ( r.set || r.view || r.image ) {
		VK_Retire( &r );
	}
}

static void VKGL_FreeTexture( vkglTexture_t *t ) {
	while ( t->numPending ) {
		VKGL_DropPending( t, t->numPending - 1 );
	}
	free( t->pending );
	t->pending = NULL;
	t->maxPending = 0;
	VKGL_RetireTexture( t, qtrue, qtrue );
}

void APIENTRY vkgl_DeleteTextures( GLsizei n, const GLuint *textures ) {
	int i, u;

	for ( i = 0; i < n; i++ ) {
		GLuint name = textures[i];
		vkglTexture_t *t;

		if ( !name || name >= (GLuint)vkgl.maxTextures || !vkgl.textures[name] ) {
			continue;
		}
		t = vkgl.textures[name];
		VKGL_FreeTexture( t );
		free( t );
		vkgl.textures[name] = NULL;
		if ( (int)name < vkgl.nextName ) {
			vkgl.nextName = name;
		}
		for ( u = 0; u < VKGL_UNITS; u++ ) {
			if ( S.boundTexture[u] == name ) {
				S.boundTexture[u] = 0;
			}
		}
	}
}

void APIENTRY vkgl_BindTexture( GLenum target, GLuint texture ) {
	S.boundTexture[S.activeTexture] = texture;
	VKGL_Texture( texture, qtrue );
}

static vkglSwizzle_t VKGL_SwizzleFor( GLint internalFormat ) {
	switch ( internalFormat ) {
		case 1:
		case GL_LUMINANCE:
		case GL_LUMINANCE8:
			return VKGL_SWIZZLE_LUMINANCE;
		case 2:
		case GL_LUMINANCE_ALPHA:
		case GL_LUMINANCE8_ALPHA8:
			return VKGL_SWIZZLE_LUMINANCE_ALPHA;
		case 3:
		case GL_RGB:
		case GL_RGB4:
		case GL_RGB5:
		case GL_RGB8:
		case GL_R3_G3_B2:
			return VKGL_SWIZZLE_RGB;
		default:
			return VKGL_SWIZZLE_RGBA;
	}
}

// RGBA rows, tight, from rows STRIDE bytes apart
static void VKGL_CopyRows( byte *dst, const byte *src, int w, int h, int stride ) {
	int y;

	if ( stride == w * 4 ) {
		Com_Memcpy( dst, src, (size_t)w * 4 * h );
		return;
	}
	for ( y = 0; y < h; y++ ) {
		Com_Memcpy( dst + (size_t)y * w * 4, src + (size_t)y * stride, (size_t)w * 4 );
	}
}

static void VKGL_ListPending( vkglTexture_t *t, GLuint name ) {
	if ( t->listed ) {
		return;
	}
	if ( vkgl.numPending == vkgl.maxPending ) {
		int *n;
		vkgl.maxPending = vkgl.maxPending ? vkgl.maxPending * 2 : 256;
		n = realloc( vkgl.pendingList, vkgl.maxPending * sizeof( *n ) );
		if ( !n ) {
			ri.Error( ERR_FATAL, "Vulkan: out of memory for texture uploads" );
		}
		vkgl.pendingList = n;
	}
	vkgl.pendingList[vkgl.numPending++] = name;
	t->listed = qtrue;
}

static void VKGL_FinalizeTexture( vkglTexture_t *t );

static vkglUpload_t *VKGL_NewUpload( vkglTexture_t *t ) {
	if ( t->numPending == VKGL_MAX_PENDING ) {
		VKGL_FinalizeTexture( t );
	}
	if ( t->numPending == t->maxPending ) {
		int max = t->maxPending ? t->maxPending * 2 : 16;
		vkglUpload_t *n = realloc( t->pending, max * sizeof( *n ) );
		if ( !n ) {
			ri.Error( ERR_FATAL, "Vulkan: out of memory for texture uploads" );
		}
		t->pending = n;
		t->maxPending = max;
	}
	// no chunk yet: an error on the way to one (a lost device) frees the texture with it
	Com_Memset( &t->pending[t->numPending], 0, sizeof( vkglUpload_t ) );
	return &t->pending[t->numPending++];
}

// the pixels VKGL_AddUpload takes: RGBA bytes, which is all the renderer uploads
// (its other formats are OpenGL ES's, a build without this renderer)
static qboolean VKGL_PixelsOk( GLenum format, GLenum type ) {
	if ( format != GL_RGBA || type != GL_UNSIGNED_BYTE ) {
		VKGL_WarnOnce( 3, "glTex(Sub)Image2D: only RGBA unsigned bytes (nothing uploaded)" );
		return qfalse;
	}
	return qtrue;
}

// a big level goes in bands of rows, each with its own staging and copy, so
// no mapping has to hold all of it in one piece
static void VKGL_AddUpload( vkglTexture_t *t, GLuint name, int level, int x, int y, int w, int h,
	const GLvoid *pixels ) {
	vkglUpload_t *u;
	int stride, rows, y0;

	if ( !pixels ) {
		u = VKGL_NewUpload( t );
		u->level = level;
		u->x = x;
		u->y = y;
		u->w = w;
		u->h = h;
	} else {
		stride = ( w * 4 + S.unpackAlignment - 1 ) & ~( S.unpackAlignment - 1 );
		rows = VKGL_BAND_BYTES / ( w * 4 );
		if ( rows < 1 ) {
			rows = 1;
		}
		vkgl.uploadTarget = t;
		for ( y0 = 0; y0 < h; y0 += rows ) {
			int n = ( h - y0 < rows ) ? h - y0 : rows;
			u = VKGL_NewUpload( t );
			u->level = level;
			u->x = x;
			u->y = y + y0;
			u->w = w;
			u->h = n;
			VKGL_CopyRows( VK_StagingAlloc( (VkDeviceSize)w * n * 4, &u->chunk, &u->offset ),
				(const byte *)pixels + (size_t)y0 * stride, w, n, stride );
			u->chunk->pendingRefs++;
		}
		vkgl.uploadTarget = NULL;
	}
	if ( name ) {
		VKGL_ListPending( t, name );
	}
}

void APIENTRY vkgl_TexImage2D( GLenum target, GLint level, GLint internalFormat, GLsizei width, GLsizei height,
	GLint border, GLenum format, GLenum type, const GLvoid *pixels ) {
	GLuint name = S.boundTexture[S.activeTexture];
	vkglTexture_t *t = VKGL_BoundTexture();
	int i;

	if ( !t || target != GL_TEXTURE_2D || level < 0 || level > 15 || width <= 0 || height <= 0 ||
		width > VKGL_MaxSize() || height > VKGL_MaxSize() || ( pixels && !VKGL_PixelsOk( format, type ) ) ) {
		return;
	}

	if ( level == 0 ) {
		// a new level 0: what came before for this texture is gone
		for ( i = t->numPending - 1; i >= 0; i-- ) {
			VKGL_DropPending( t, i );
		}
		t->width = width;
		t->height = height;
		t->levels = 1;
		t->swizzle = VKGL_SwizzleFor( internalFormat );
		t->internalFormat = internalFormat;
	} else {
		int w = t->width >> level, h = t->height >> level;
		if ( w < 1 ) {
			w = 1;
		}
		if ( h < 1 ) {
			h = 1;
		}
		if ( !t->width || width != w || height != h || ( !( t->width >> level ) && !( t->height >> level ) ) ) {
			VKGL_WarnOnce( 4, "glTexImage2D: a mip level that doesn't fit level 0" );
			return;
		}
		if ( level == t->levels ) {
			t->levels++;
		}
	}
	VKGL_AddUpload( t, name, level, 0, 0, width, height, pixels );
}

void APIENTRY vkgl_TexSubImage2D( GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h,
	GLenum format, GLenum type, const GLvoid *pixels ) {
	GLuint name = S.boundTexture[S.activeTexture];
	vkglTexture_t *t = VKGL_BoundTexture();
	int lw, lh;

	if ( !t || !pixels || level < 0 || level >= t->levels || w <= 0 || h <= 0 || !VKGL_PixelsOk( format, type ) ) {
		return;
	}
	lw = t->width >> level;
	lh = t->height >> level;
	if ( x < 0 || y < 0 || x + w > ( lw ? lw : 1 ) || y + h > ( lh ? lh : 1 ) ) {
		return;
	}
	VKGL_AddUpload( t, name, level, x, y, w, h, pixels );
}

// what opengl1's texture cache asks of a level (only with texture compression,
// which this renderer doesn't offer): its size and internal format, never compressed
void APIENTRY vkgl_GetTexLevelParameteriv( GLenum target, GLint level, GLenum pname, GLint *params ) {
	vkglTexture_t *t = VKGL_BoundTexture();
	int w = 0, h = 0;

	if ( t && target == GL_TEXTURE_2D && level >= 0 && level < t->levels ) {
		w = t->width >> level;
		h = t->height >> level;
		w = w ? w : 1;
		h = h ? h : 1;
	}
	switch ( pname ) {
		case GL_TEXTURE_WIDTH:				*params = w; break;
		case GL_TEXTURE_HEIGHT:				*params = h; break;
		case GL_TEXTURE_INTERNAL_FORMAT:	*params = w ? t->internalFormat : 0; break;
		default:							*params = 0; break;	// GL_TEXTURE_COMPRESSED: GL_FALSE
	}
}

static void VKGL_TexParameter( GLenum pname, float value ) {
	vkglTexture_t *t = VKGL_BoundTexture();

	if ( !t ) {
		return;
	}
	switch ( pname ) {
		case GL_TEXTURE_MIN_FILTER:	t->minFilter = (GLenum)value; break;
		case GL_TEXTURE_MAG_FILTER:	t->magFilter = (GLenum)value; break;
		case GL_TEXTURE_WRAP_S:		t->wrapS = (GLenum)value; break;
		case GL_TEXTURE_WRAP_T:		t->wrapT = (GLenum)value; break;
		case GL_TEXTURE_MAX_ANISOTROPY_EXT:
			t->anisotropy = (int)value;
			break;
		default:
			break;
	}
}

void APIENTRY vkgl_TexParameterf( GLenum target, GLenum pname, GLfloat param ) {
	VKGL_TexParameter( pname, param );
}

void APIENTRY vkgl_TexParameteri( GLenum target, GLenum pname, GLint param ) {
	VKGL_TexParameter( pname, param );
}

static VkComponentMapping VKGL_Components( vkglSwizzle_t s ) {
	VkComponentMapping m;

	m.r = VK_COMPONENT_SWIZZLE_R;
	m.g = VK_COMPONENT_SWIZZLE_G;
	m.b = VK_COMPONENT_SWIZZLE_B;
	m.a = VK_COMPONENT_SWIZZLE_A;
	switch ( s ) {
		case VKGL_SWIZZLE_RGB:
			m.a = VK_COMPONENT_SWIZZLE_ONE;
			break;
		case VKGL_SWIZZLE_LUMINANCE:
			m.g = m.b = VK_COMPONENT_SWIZZLE_R;
			m.a = VK_COMPONENT_SWIZZLE_ONE;
			break;
		case VKGL_SWIZZLE_LUMINANCE_ALPHA:
			m.g = m.b = VK_COMPONENT_SWIZZLE_R;
			break;
		default:
			break;
	}
	return m;
}

// record the texture's copies in the upload commands
static void VKGL_FinalizeTexture( vkglTexture_t *t ) {
	VkCommandBuffer cb;
	VkImageLayout from;
	qboolean created = qfalse;
	int i, j;

	if ( !t->numPending ) {
		return;
	}

	if ( !t->image || t->imageWidth != t->width || t->imageHeight != t->height || t->imageLevels != t->levels ) {
		VkImageCreateInfo info;

		if ( t->image && t->imageLevels < t->levels && t->imageWidth == t->width && t->imageHeight == t->height ) {
			VKGL_WarnOnce( 5, "mip levels added to a texture already drawn with: the earlier levels are lost" );
		}
		VKGL_RetireTexture( t, qtrue, qtrue );

		Com_Memset( &info, 0, sizeof( info ) );
		info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		info.imageType = VK_IMAGE_TYPE_2D;
		info.format = VK_FORMAT_R8G8B8A8_UNORM;
		info.extent.width = t->width;
		info.extent.height = t->height;
		info.extent.depth = 1;
		info.mipLevels = t->levels;
		info.arrayLayers = 1;
		info.samples = VK_SAMPLE_COUNT_1_BIT;
		info.tiling = VK_IMAGE_TILING_OPTIMAL;
		info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		VK_CheckMade( qvkCreateImage( vk.device, &info, NULL, &t->image ), &t->image, "vkCreateImage" );
		if ( !VK_AllocImageMemory( t->image, &t->mem ) ) {
			ri.Error( ERR_FATAL, "Vulkan: out of video memory for a %dx%d texture", t->width, t->height );
		}
		t->imageWidth = t->width;
		t->imageHeight = t->height;
		t->imageLevels = t->levels;
		created = qtrue;
	}

	if ( !t->view || t->viewSwizzle != t->swizzle ) {
		VkImageViewCreateInfo vinfo;

		VKGL_RetireTexture( t, qfalse, qtrue );
		Com_Memset( &vinfo, 0, sizeof( vinfo ) );
		vinfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		vinfo.image = t->image;
		vinfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
		vinfo.format = VK_FORMAT_R8G8B8A8_UNORM;
		vinfo.components = VKGL_Components( t->swizzle );
		vinfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		vinfo.subresourceRange.levelCount = t->imageLevels;
		vinfo.subresourceRange.layerCount = 1;
		VK_CheckMade( qvkCreateImageView( vk.device, &vinfo, NULL, &t->view ), &t->view, "vkCreateImageView" );
		t->viewSwizzle = t->swizzle;
	}

	cb = VK_UploadCmd();
	// an image made before holds what was uploaded, and is read by shaders
	from = created ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	VK_ImageBarrier( cb, t->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, t->imageLevels, from,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
		VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT );

	for ( i = 0; i < t->numPending; i++ ) {
		vkglUpload_t *u = &t->pending[i];
		VkBufferImageCopy copy;

		if ( !u->chunk ) {
			continue;
		}
		if ( u->level < t->imageLevels ) {
			// where two uploads overlap, OpenGL's later one wins: its copy waits
			for ( j = 0; j < i; j++ ) {
				const vkglUpload_t *e = &t->pending[j];
				if ( e->chunk && e->level == u->level && e->x < u->x + u->w && u->x < e->x + e->w &&
					e->y < u->y + u->h && u->y < e->y + e->h ) {
					VK_ImageBarrier( cb, t->image, VK_IMAGE_ASPECT_COLOR_BIT, u->level, 1,
						VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
						VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
						VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT );
					break;
				}
			}
			Com_Memset( &copy, 0, sizeof( copy ) );
			copy.bufferOffset = u->offset;
			copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			copy.imageSubresource.mipLevel = u->level;
			copy.imageSubresource.layerCount = 1;
			copy.imageOffset.x = u->x;
			copy.imageOffset.y = u->y;
			copy.imageExtent.width = u->w;
			copy.imageExtent.height = u->h;
			copy.imageExtent.depth = 1;
			qvkCmdCopyBufferToImage( cb, u->chunk->buffer, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy );
		}
		u->chunk->pendingRefs--;
		u->chunk->toStamp = qtrue;
	}
	t->numPending = 0;
	free( t->pending );
	t->pending = NULL;
	t->maxPending = 0;

	VK_ImageBarrier( cb, t->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, t->imageLevels, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT );
}

// the staging is past its cap, or has no room for another chunk: every texture
// waiting for its copies gets them, but the one taking a level now, whose other
// levels may still come
void VKGL_FinalizeOtherPending( void ) {
	int i, n = 0;

	for ( i = 0; i < vkgl.numPending; i++ ) {
		vkglTexture_t *t = VKGL_Texture( vkgl.pendingList[i], qfalse );
		if ( !t ) {
			continue;
		}
		if ( t == vkgl.uploadTarget ) {
			vkgl.pendingList[n++] = vkgl.pendingList[i];
			continue;
		}
		VKGL_FinalizeTexture( t );
		t->listed = qfalse;
	}
	vkgl.numPending = n;
	if ( vkgl.uploadTarget != &vkgl.white ) {
		VKGL_FinalizeTexture( &vkgl.white );
	}
}

void VKGL_FinalizePendingTextures( void ) {
	int i;

	for ( i = 0; i < vkgl.numPending; i++ ) {
		vkglTexture_t *t = VKGL_Texture( vkgl.pendingList[i], qfalse );
		if ( t ) {
			VKGL_FinalizeTexture( t );
			t->listed = qfalse;
		}
	}
	vkgl.numPending = 0;
	VKGL_FinalizeTexture( &vkgl.white );
}

static uint32_t VKGL_SamplerKey( const vkglTexture_t *t ) {
	uint32_t min, aniso;

	switch ( t->minFilter ) {
		case GL_NEAREST:				min = 0; break;
		case GL_LINEAR:					min = 1; break;
		case GL_NEAREST_MIPMAP_NEAREST:	min = 2; break;
		case GL_LINEAR_MIPMAP_NEAREST:	min = 3; break;
		case GL_NEAREST_MIPMAP_LINEAR:	min = 4; break;
		default:						min = 5; break;		// GL_LINEAR_MIPMAP_LINEAR
	}
	aniso = vk.samplerAnisotropy ? Com_Clamp( 1, 16, t->anisotropy ) : 1;
	return min | ( t->magFilter == GL_NEAREST ? 0 : 8 ) | ( t->wrapS == GL_REPEAT ? 0 : 16 ) |
		( t->wrapT == GL_REPEAT ? 0 : 32 ) | ( aniso << 6 );
}

static VkSampler VKGL_GetSampler( uint32_t key ) {
	VkSamplerCreateInfo info;
	uint32_t min = key & 7, aniso = key >> 6;
	VkSampler s;
	int i;

	for ( i = 0; i < vkgl.numSamplers; i++ ) {
		if ( vkgl.samplers[i].key == key ) {
			return vkgl.samplers[i].sampler;
		}
	}
	if ( vkgl.numSamplers == VKGL_MAX_SAMPLERS ) {
		ri.Error( ERR_FATAL, "Vulkan: too many sampler kinds" );
	}

	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
	info.magFilter = ( key & 8 ) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
	info.minFilter = ( min == 1 || min == 3 || min == 5 ) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
	info.mipmapMode = ( min >= 4 ) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
	info.addressModeU = ( key & 16 ) ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
	info.addressModeV = ( key & 32 ) ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
	info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
	info.anisotropyEnable = aniso > 1 && min >= 2;
	info.maxAnisotropy = Com_Clamp( 1.0f, vk.props.limits.maxSamplerAnisotropy, aniso );
	info.minLod = 0.0f;
	// without mipmaps the minification filter still applies: Vulkan's way
	info.maxLod = ( min < 2 ) ? 0.25f : VK_LOD_CLAMP_NONE;
	info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
	VK_Check( qvkCreateSampler( vk.device, &info, NULL, &s ), "vkCreateSampler" );

	vkgl.samplers[vkgl.numSamplers].key = key;
	vkgl.samplers[vkgl.numSamplers].sampler = s;
	vkgl.numSamplers++;
	return s;
}

static VkDescriptorPool VKGL_NewSetPool( void ) {
	VkDescriptorPoolSize size;
	VkDescriptorPoolCreateInfo info;
	VkDescriptorPool *n;

	n = realloc( vkgl.setPools, ( vkgl.numSetPools + 1 ) * sizeof( *n ) );
	if ( !n ) {
		ri.Error( ERR_FATAL, "Vulkan: out of memory for descriptor pools" );
	}
	vkgl.setPools = n;

	size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	size.descriptorCount = VKGL_SET_POOL_SIZE;
	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
	info.maxSets = VKGL_SET_POOL_SIZE;
	info.poolSizeCount = 1;
	info.pPoolSizes = &size;
	VK_CheckMade( qvkCreateDescriptorPool( vk.device, &info, NULL, &vkgl.setPools[vkgl.numSetPools] ),
		&vkgl.setPools[vkgl.numSetPools], "vkCreateDescriptorPool" );
	return vkgl.setPools[vkgl.numSetPools++];
}

// the texture's descriptor set, made again when its sampler or view changed
static VkDescriptorSet VKGL_TextureSet( vkglTexture_t *t ) {
	VkDescriptorSetAllocateInfo ainfo;
	VkDescriptorImageInfo iinfo;
	VkWriteDescriptorSet w;
	uint32_t key;
	int i;

	VKGL_FinalizeTexture( t );
	if ( !t->image ) {
		t = &vkgl.white;
		VKGL_FinalizeTexture( t );
	}

	key = VKGL_SamplerKey( t );
	if ( t->set && t->setSampler == key ) {
		return t->set;
	}
	VKGL_RetireTexture( t, qfalse, qfalse );

	Com_Memset( &ainfo, 0, sizeof( ainfo ) );
	ainfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	ainfo.descriptorSetCount = 1;
	ainfo.pSetLayouts = &vk.texSetLayout;
	for ( i = vkgl.numSetPools - 1; i >= 0; i-- ) {
		ainfo.descriptorPool = vkgl.setPools[i];
		if ( qvkAllocateDescriptorSets( vk.device, &ainfo, &t->set ) == VK_SUCCESS ) {
			break;
		}
	}
	if ( i < 0 ) {
		ainfo.descriptorPool = VKGL_NewSetPool();
		VK_CheckMade( qvkAllocateDescriptorSets( vk.device, &ainfo, &t->set ), &t->set, "vkAllocateDescriptorSets" );
	}
	t->setPool = ainfo.descriptorPool;
	t->setSampler = key;

	iinfo.sampler = VKGL_GetSampler( key );
	iinfo.imageView = t->view;
	iinfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	Com_Memset( &w, 0, sizeof( w ) );
	w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	w.dstSet = t->set;
	w.descriptorCount = 1;
	w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	w.pImageInfo = &iinfo;
	qvkUpdateDescriptorSets( vk.device, 1, &w, 0, NULL );
	return t->set;
}

void APIENTRY vkgl_CopyTexSubImage2D( GLenum target, GLint level, GLint xoff, GLint yoff, GLint x, GLint y,
	GLsizei w, GLsizei h ) {
	vkglTexture_t *t = VKGL_BoundTexture();
	VkCommandBuffer cb;
	VkImageBlit blit;
	int lw, lh;

	if ( !t || w <= 0 || h <= 0 ) {
		return;
	}
	// its copies go in the upload commands, which the queue gets before the frame's
	VKGL_FinalizeTexture( t );
	if ( !t->image || level < 0 || level >= t->imageLevels ) {
		return;
	}
	// a box outside the level is an OpenGL error, one outside the window
	// undefined; neither is copied (bloom's boxes are inside both)
	lw = t->imageWidth >> level;
	lh = t->imageHeight >> level;
	if ( x < 0 || y < 0 || x + w > vk.width || y + h > vk.height ||
		xoff < 0 || yoff < 0 || xoff + w > ( lw ? lw : 1 ) || yoff + h > ( lh ? lh : 1 ) ) {
		VKGL_WarnOnce( 8, "glCopyTexSubImage2D: a box outside the screen or the texture" );
		return;
	}

	cb = VK_Cmd();
	VK_EndRenderPass();
	VK_ImageBarrier( cb, vk.colorImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
		VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT );
	VK_ImageBarrier( cb, t->image, VK_IMAGE_ASPECT_COLOR_BIT, level, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
		VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT );

	// OpenGL's rows go up from the bottom, the render target's down from the top
	Com_Memset( &blit, 0, sizeof( blit ) );
	blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	blit.srcSubresource.layerCount = 1;
	blit.srcOffsets[0].x = x;
	blit.srcOffsets[0].y = vk.height - y;
	blit.srcOffsets[1].x = x + w;
	blit.srcOffsets[1].y = vk.height - y - h;
	blit.srcOffsets[1].z = 1;
	blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	blit.dstSubresource.mipLevel = level;
	blit.dstSubresource.layerCount = 1;
	blit.dstOffsets[0].x = xoff;
	blit.dstOffsets[0].y = yoff;
	blit.dstOffsets[1].x = xoff + w;
	blit.dstOffsets[1].y = yoff + h;
	blit.dstOffsets[1].z = 1;
	qvkCmdBlitImage( cb, vk.colorImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t->image,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST );

	VK_ImageBarrier( cb, t->image, VK_IMAGE_ASPECT_COLOR_BIT, level, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT );
	VK_ImageBarrier( cb, vk.colorImage, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
		VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT );
}

/*
==============================================================================

PIPELINES

==============================================================================
*/

static int VKGL_BlendIndex( GLenum f ) {
	switch ( f ) {
		case GL_ZERO:					return 0;
		case GL_ONE:					return 1;
		case GL_SRC_COLOR:				return 2;
		case GL_ONE_MINUS_SRC_COLOR:	return 3;
		case GL_DST_COLOR:				return 4;
		case GL_ONE_MINUS_DST_COLOR:	return 5;
		case GL_SRC_ALPHA:				return 6;
		case GL_ONE_MINUS_SRC_ALPHA:	return 7;
		case GL_DST_ALPHA:				return 8;
		case GL_ONE_MINUS_DST_ALPHA:	return 9;
		case GL_SRC_ALPHA_SATURATE:		return 10;
		default:						return 1;
	}
}

static const VkBlendFactor vkglBlendFactors[] = {
	VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
	VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR, VK_BLEND_FACTOR_SRC_ALPHA,
	VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
	VK_BLEND_FACTOR_SRC_ALPHA_SATURATE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE,
	VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE
};

// GL_NEVER .. GL_ALWAYS are 0x200 .. 0x207, as VkCompareOp's NEVER .. ALWAYS are 0 .. 7
static int VKGL_CompareIndex( GLenum f ) {
	if ( f >= GL_NEVER && f <= GL_ALWAYS ) {
		return f - GL_NEVER;
	}
	return VK_COMPARE_OP_ALWAYS;
}

static int VKGL_StencilOpIndex( GLenum op ) {
	switch ( op ) {
		case GL_ZERO:		return VK_STENCIL_OP_ZERO;
		case GL_REPLACE:	return VK_STENCIL_OP_REPLACE;
		case GL_INCR:		return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
		case GL_DECR:		return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
		case GL_INVERT:		return VK_STENCIL_OP_INVERT;
		default:			return VK_STENCIL_OP_KEEP;
	}
}

#define PK_TOPOLOGY_SHIFT	36

static uint64_t VKGL_PipelineKey( VkPrimitiveTopology topology ) {
	uint64_t k = 0;

	if ( S.blend ) {
		k |= 1 | ( VKGL_BlendIndex( S.blendSrc ) << 1 ) | ( VKGL_BlendIndex( S.blendDst ) << 5 );
	}
	if ( S.depthTest ) {
		k |= ( 1 << 9 ) | ( VKGL_CompareIndex( S.depthFunc ) << 10 );
		if ( S.depthMask ) {
			k |= 1 << 13;
		}
	}
	if ( S.cullFace ) {
		k |= ( S.cullFaceMode == GL_FRONT ? 1 : S.cullFaceMode == GL_BACK ? 2 : 3 ) << 14;
	}
	// (Vulkan biases polygons only: line mode's lists get no GL_POLYGON_OFFSET_LINE,
	// which the renderer never turns on)
	if ( S.polygonMode == GL_LINE ? S.polygonOffsetLine : S.polygonOffsetFill ) {
		k |= 1 << 17;
	}
	k |= ( S.colorMask[0] | ( S.colorMask[1] << 1 ) | ( S.colorMask[2] << 2 ) | ( S.colorMask[3] << 3 ) ) << 18;
	if ( S.stencilTest ) {
		k |= (uint64_t)1 << 22;
		k |= (uint64_t)VKGL_CompareIndex( S.stencilFunc ) << 23;
		k |= (uint64_t)VKGL_StencilOpIndex( S.stencilFail ) << 26;
		k |= (uint64_t)VKGL_StencilOpIndex( S.stencilZFail ) << 29;
		k |= (uint64_t)VKGL_StencilOpIndex( S.stencilZPass ) << 32;
	}
	k |= (uint64_t)topology << PK_TOPOLOGY_SHIFT;
	return k;
}

static VkPipeline VKGL_CreatePipeline( uint64_t key ) {
	VkPipelineShaderStageCreateInfo stages[2];
	VkVertexInputBindingDescription bindings[4];
	VkVertexInputAttributeDescription attrs[4];
	VkPipelineVertexInputStateCreateInfo vin;
	VkPipelineInputAssemblyStateCreateInfo ia;
	VkPipelineViewportStateCreateInfo vp;
	VkPipelineRasterizationStateCreateInfo rs;
	VkPipelineMultisampleStateCreateInfo ms;
	VkPipelineDepthStencilStateCreateInfo ds;
	VkPipelineColorBlendAttachmentState cba;
	VkPipelineColorBlendStateCreateInfo cb;
	VkDynamicState dyn[7];
	VkPipelineDynamicStateCreateInfo dy;
	VkGraphicsPipelineCreateInfo info;
	VkStencilOpState sop;
	VkPipeline pipeline;
	int i, numDyn = 0;

	Com_Memset( stages, 0, sizeof( stages ) );
	stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
	stages[0].module = vk.vertModule;
	stages[0].pName = "main";
	stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
	stages[1].module = vk.fragModule;
	stages[1].pName = "main";

	bindings[0].stride = VK_POS_STRIDE;
	bindings[1].stride = VK_COLOR_STRIDE;
	bindings[2].stride = VK_TC_STRIDE;
	bindings[3].stride = VK_TC_STRIDE;
	attrs[0].format = VK_FORMAT_R32G32B32_SFLOAT;
	attrs[1].format = VK_FORMAT_R8G8B8A8_UNORM;
	attrs[2].format = VK_FORMAT_R32G32_SFLOAT;
	attrs[3].format = VK_FORMAT_R32G32_SFLOAT;
	for ( i = 0; i < 4; i++ ) {
		bindings[i].binding = i;
		bindings[i].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
		attrs[i].location = i;
		attrs[i].binding = i;
		attrs[i].offset = 0;
	}
	Com_Memset( &vin, 0, sizeof( vin ) );
	vin.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vin.vertexBindingDescriptionCount = 4;
	vin.pVertexBindingDescriptions = bindings;
	vin.vertexAttributeDescriptionCount = 4;
	vin.pVertexAttributeDescriptions = attrs;

	Com_Memset( &ia, 0, sizeof( ia ) );
	ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	ia.topology = (VkPrimitiveTopology)( ( key >> PK_TOPOLOGY_SHIFT ) & 15 );

	Com_Memset( &vp, 0, sizeof( vp ) );
	vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	vp.viewportCount = 1;
	vp.scissorCount = 1;

	Com_Memset( &rs, 0, sizeof( rs ) );
	rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	rs.polygonMode = VK_POLYGON_MODE_FILL;
	switch ( ( key >> 14 ) & 3 ) {
		case 1:		rs.cullMode = VK_CULL_MODE_FRONT_BIT; break;
		case 2:		rs.cullMode = VK_CULL_MODE_BACK_BIT; break;
		case 3:		rs.cullMode = VK_CULL_MODE_FRONT_AND_BACK; break;
		default:	rs.cullMode = VK_CULL_MODE_NONE; break;
	}
	// the viewport's negative height keeps OpenGL's winding
	rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
	rs.depthBiasEnable = ( key & ( 1 << 17 ) ) ? VK_TRUE : VK_FALSE;
	rs.lineWidth = 1.0f;

	Com_Memset( &ms, 0, sizeof( ms ) );
	ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	Com_Memset( &ds, 0, sizeof( ds ) );
	ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
	ds.depthTestEnable = ( key & ( 1 << 9 ) ) ? VK_TRUE : VK_FALSE;
	ds.depthWriteEnable = ( key & ( 1 << 13 ) ) ? VK_TRUE : VK_FALSE;
	ds.depthCompareOp = (VkCompareOp)( ( key >> 10 ) & 7 );
	ds.stencilTestEnable = ( key & ( (uint64_t)1 << 22 ) ) ? VK_TRUE : VK_FALSE;
	Com_Memset( &sop, 0, sizeof( sop ) );
	sop.compareOp = (VkCompareOp)( ( key >> 23 ) & 7 );
	sop.failOp = (VkStencilOp)( ( key >> 26 ) & 7 );
	sop.depthFailOp = (VkStencilOp)( ( key >> 29 ) & 7 );
	sop.passOp = (VkStencilOp)( ( key >> 32 ) & 7 );
	ds.front = sop;
	ds.back = sop;
	ds.maxDepthBounds = 1.0f;

	Com_Memset( &cba, 0, sizeof( cba ) );
	cba.blendEnable = ( key & 1 ) ? VK_TRUE : VK_FALSE;
	cba.srcColorBlendFactor = vkglBlendFactors[( key >> 1 ) & 15];
	cba.dstColorBlendFactor = vkglBlendFactors[( key >> 5 ) & 15];
	cba.colorBlendOp = VK_BLEND_OP_ADD;
	// alpha blends as colour does (SRC_ALPHA_SATURATE is ONE for alpha, as in OpenGL)
	cba.srcAlphaBlendFactor = cba.srcColorBlendFactor;
	cba.dstAlphaBlendFactor = cba.dstColorBlendFactor;
	cba.alphaBlendOp = VK_BLEND_OP_ADD;
	cba.colorWriteMask = (VkColorComponentFlags)( ( key >> 18 ) & 15 );

	Com_Memset( &cb, 0, sizeof( cb ) );
	cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	cb.attachmentCount = 1;
	cb.pAttachments = &cba;

	dyn[numDyn++] = VK_DYNAMIC_STATE_VIEWPORT;
	dyn[numDyn++] = VK_DYNAMIC_STATE_SCISSOR;
	dyn[numDyn++] = VK_DYNAMIC_STATE_DEPTH_BIAS;
	dyn[numDyn++] = VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK;
	dyn[numDyn++] = VK_DYNAMIC_STATE_STENCIL_WRITE_MASK;
	dyn[numDyn++] = VK_DYNAMIC_STATE_STENCIL_REFERENCE;
	if ( vk.wideLines ) {
		dyn[numDyn++] = VK_DYNAMIC_STATE_LINE_WIDTH;
	}
	Com_Memset( &dy, 0, sizeof( dy ) );
	dy.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dy.dynamicStateCount = numDyn;
	dy.pDynamicStates = dyn;

	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	info.stageCount = 2;
	info.pStages = stages;
	info.pVertexInputState = &vin;
	info.pInputAssemblyState = &ia;
	info.pViewportState = &vp;
	info.pRasterizationState = &rs;
	info.pMultisampleState = &ms;
	info.pDepthStencilState = &ds;
	info.pColorBlendState = &cb;
	info.pDynamicState = &dy;
	info.layout = vk.pipelineLayout;
	info.renderPass = vk.renderPass;
	info.subpass = 0;
	VK_Check( qvkCreateGraphicsPipelines( vk.device, vk.pipelineCache, 1, &info, NULL, &pipeline ), "vkCreateGraphicsPipelines" );
	vk.stats.pipelines++;
	return pipeline;
}

// the slot of KEY in the table, or the empty one where it goes; the table
// is never full (at most 3/4)
static vkglPipeline_t *VKGL_PipelineSlot( vkglPipeline_t *table, int max, uint64_t key ) {
	vkglPipeline_t *p;
	uint64_t m = key;
	uint32_t h;

	// every bit of the key in the low ones the mask keeps (MurmurHash3's finish)
	m ^= m >> 33;
	m *= 0xff51afd7ed558ccdULL;
	m ^= m >> 33;
	m *= 0xc4ceb9fe1a85ec53ULL;
	m ^= m >> 33;
	h = (uint32_t)m;

	for ( ;; h++ ) {
		p = &table[h & ( max - 1 )];
		if ( !p->pipeline || p->key == key ) {
			return p;
		}
	}
}

static VkPipeline VKGL_GetPipeline( uint64_t key ) {
	vkglPipeline_t *p;
	int i;

	if ( ( vkgl.numPipelines + 1 ) * 4 > vkgl.maxPipelines * 3 ) {
		int max = vkgl.maxPipelines ? vkgl.maxPipelines * 2 : VKGL_PIPELINE_SLOTS;
		vkglPipeline_t *table = calloc( max, sizeof( *table ) );

		if ( !table ) {
			ri.Error( ERR_FATAL, "Vulkan: out of memory for pipelines" );
		}
		for ( i = 0; i < vkgl.maxPipelines; i++ ) {
			if ( vkgl.pipelines[i].pipeline ) {
				*VKGL_PipelineSlot( table, max, vkgl.pipelines[i].key ) = vkgl.pipelines[i];
			}
		}
		free( vkgl.pipelines );
		vkgl.pipelines = table;
		vkgl.maxPipelines = max;
	}
	p = VKGL_PipelineSlot( vkgl.pipelines, vkgl.maxPipelines, key );
	if ( !p->pipeline ) {
		p->key = key;
		p->pipeline = VKGL_CreatePipeline( key );
		vkgl.numPipelines++;
	}
	return p->pipeline;
}

/*
==============================================================================

DRAWING

==============================================================================
*/

void VKGL_NewCommandBuffer( void ) {
	vkgl.boundPipeline = VK_NULL_HANDLE;
	vkgl.boundSets[0] = vkgl.boundSets[1] = VK_NULL_HANDLE;
	vkgl.boundUboChunk = NULL;
	// the last uniforms' chunk belongs to commands already sent: it may be reused
	vkgl.uboChunk = NULL;
	vkgl.dynamicKnown = qfalse;
	Com_Memset( &vkgl.boundPush, 0xff, sizeof( vkgl.boundPush ) );
}

static void VKGL_UpdateUniforms( VkCommandBuffer cb ) {
	if ( vkgl.uniformsDirty || !vkgl.uboChunk ) {
		VkDeviceSize align = vk.props.limits.minUniformBufferOffsetAlignment;
		VkDeviceSize offset;
		vkUniforms_t *u;

		if ( align < 16 ) {
			align = 16;
		}
		u = VK_StreamAlloc( sizeof( *u ), align, &vkgl.uboChunk, &offset );
		vkgl.uboOffset = (uint32_t)offset;
		VKGL_Multiply( S.projection[S.projectionDepth], S.modelView[S.modelViewDepth], u->mvp );
		Com_Memcpy( u->modelView, S.modelView[S.modelViewDepth], sizeof( u->modelView ) );
		Com_Memcpy( u->clipPlane, S.clipPlane, sizeof( u->clipPlane ) );
		Com_Memcpy( u->fogColor, S.fogColor, sizeof( u->fogColor ) );
		u->fogParams[0] = S.fogDensity;
		u->fogParams[1] = S.fogStart;
		u->fogParams[2] = S.fogEnd;
		u->fogParams[3] = ( S.fogEnd != S.fogStart ) ? 1.0f / ( S.fogEnd - S.fogStart ) : 1.0f;	// Mesa's step when they meet
		vkgl.uniformsDirty = qfalse;
	}
	if ( vkgl.boundUboChunk != vkgl.uboChunk || vkgl.boundUboOffset != vkgl.uboOffset ) {
		qvkCmdBindDescriptorSets( cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipelineLayout, 0, 1,
			&vkgl.uboChunk->uboSet, 1, &vkgl.uboOffset );
		vkgl.boundUboChunk = vkgl.uboChunk;
		vkgl.boundUboOffset = vkgl.uboOffset;
	}
}

// the scissor box in the target's rows from the top (all of it with the test off), clamped to the
// target: an empty box has a zero width or height
static VkRect2D VKGL_ScissorRect( void ) {
	VkRect2D r;
	int x0, y0, x1, y1;

	if ( S.scissorTest ) {
		x0 = S.scissor[0];
		y0 = vk.height - ( S.scissor[1] + S.scissor[3] );
		x1 = x0 + S.scissor[2];
		y1 = y0 + S.scissor[3];
	} else {
		x0 = y0 = 0;
		x1 = vk.width;
		y1 = vk.height;
	}
	x0 = Com_Clamp( 0, vk.width, x0 );
	x1 = Com_Clamp( 0, vk.width, x1 );
	y0 = Com_Clamp( 0, vk.height, y0 );
	y1 = Com_Clamp( 0, vk.height, y1 );
	r.offset.x = x0;
	r.offset.y = y0;
	r.extent.width = x1 > x0 ? x1 - x0 : 0;
	r.extent.height = y1 > y0 ? y1 - y0 : 0;
	return r;
}

static void VKGL_UpdateDynamic( VkCommandBuffer cb ) {
	VkViewport v;
	VkRect2D r;
	float bias[2];
	uint32_t stencil[3];

	// OpenGL's y goes up from the bottom: a negative height flips it
	v.x = S.viewport[0];
	v.y = vk.height - S.viewport[1];
	v.width = S.viewport[2];
	v.height = -S.viewport[3];
	v.minDepth = S.depthNear;
	v.maxDepth = S.depthFar;
	if ( !vkgl.dynamicKnown || memcmp( &v, &vkgl.boundViewport, sizeof( v ) ) ) {
		qvkCmdSetViewport( cb, 0, 1, &v );
		vkgl.boundViewport = v;
	}

	r = VKGL_ScissorRect();
	if ( !vkgl.dynamicKnown || memcmp( &r, &vkgl.boundScissor, sizeof( r ) ) ) {
		qvkCmdSetScissor( cb, 0, 1, &r );
		vkgl.boundScissor = r;
	}

	bias[0] = S.polygonUnits;
	bias[1] = S.polygonFactor;
	if ( !vkgl.dynamicKnown || bias[0] != vkgl.boundBias[0] || bias[1] != vkgl.boundBias[1] ) {
		qvkCmdSetDepthBias( cb, bias[0], 0.0f, bias[1] );
		vkgl.boundBias[0] = bias[0];
		vkgl.boundBias[1] = bias[1];
	}

	stencil[0] = S.stencilValueMask;
	stencil[1] = S.stencilWriteMask;
	stencil[2] = S.stencilRef;
	if ( !vkgl.dynamicKnown || memcmp( stencil, vkgl.boundStencil, sizeof( stencil ) ) ) {
		qvkCmdSetStencilCompareMask( cb, VK_STENCIL_FACE_FRONT_AND_BACK, stencil[0] );
		qvkCmdSetStencilWriteMask( cb, VK_STENCIL_FACE_FRONT_AND_BACK, stencil[1] );
		qvkCmdSetStencilReference( cb, VK_STENCIL_FACE_FRONT_AND_BACK, stencil[2] );
		Com_Memcpy( vkgl.boundStencil, stencil, sizeof( stencil ) );
	}

	if ( vk.wideLines ) {
		float w = Com_Clamp( vk.props.limits.lineWidthRange[0], vk.props.limits.lineWidthRange[1], S.lineWidth );
		if ( !vkgl.dynamicKnown || w != vkgl.boundLineWidth ) {
			qvkCmdSetLineWidth( cb, w );
			vkgl.boundLineWidth = w;
		}
	}
	vkgl.dynamicKnown = qtrue;
}

static int VKGL_EnvIndex( GLenum env ) {
	switch ( env ) {
		case GL_REPLACE:	return 1;
		case GL_DECAL:		return 2;
		case GL_ADD:		return 3;
		default:			return 0;
	}
}

static qboolean VKGL_HasAlpha( vkglSwizzle_t s ) {
	return s != VKGL_SWIZZLE_RGB && s != VKGL_SWIZZLE_LUMINANCE;
}

static void VKGL_BindTextures( VkCommandBuffer cb, vkPush_t *push, qboolean colorArray ) {
	int u;

	push->flags = colorArray ? VKF_COLOR_ARRAY : 0;
	for ( u = 0; u < VKGL_UNITS; u++ ) {
		vkglTexture_t *t;
		VkDescriptorSet set;

		if ( !S.texture2D[u] ) {
			continue;
		}
		t = VKGL_Texture( S.boundTexture[u], qfalse );
		set = VKGL_TextureSet( t ? t : &vkgl.white );
		if ( set != vkgl.boundSets[u] ) {
			qvkCmdBindDescriptorSets( cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipelineLayout, 1 + u, 1, &set, 0, NULL );
			vkgl.boundSets[u] = set;
		}
		push->flags |= ( VKF_TEX0 << u ) | ( VKGL_EnvIndex( S.texEnv[u] ) << ( VKF_ENV0_SHIFT + 2 * u ) );
		if ( t && t->image && !VKGL_HasAlpha( t->swizzle ) ) {
			push->flags |= VKF_TEX0_NOALPHA << u;
		}
	}
	// a set for a unit that's off: the shader declares both
	for ( u = 0; u < VKGL_UNITS; u++ ) {
		if ( !vkgl.boundSets[u] ) {
			VkDescriptorSet set = VKGL_TextureSet( &vkgl.white );
			qvkCmdBindDescriptorSets( cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipelineLayout, 1 + u, 1, &set, 0, NULL );
			vkgl.boundSets[u] = set;
		}
	}
}

static void VKGL_PushConstants( VkCommandBuffer cb, vkPush_t *push ) {
	push->color[0] = Com_Clamp( 0.0f, 1.0f, S.color[0] );
	push->color[1] = Com_Clamp( 0.0f, 1.0f, S.color[1] );
	push->color[2] = Com_Clamp( 0.0f, 1.0f, S.color[2] );
	push->color[3] = Com_Clamp( 0.0f, 1.0f, S.color[3] );
	push->alphaRef = S.alphaRef;
	push->pad[0] = push->pad[1] = 0.0f;

	if ( S.alphaTest && S.alphaFunc >= GL_NEVER && S.alphaFunc < GL_ALWAYS ) {
		push->flags |= ( S.alphaFunc - GL_NEVER + 1 ) << VKF_ALPHA_SHIFT;
	}
	if ( S.clipPlane0 ) {
		push->flags |= VKF_CLIP;
	}
	if ( S.fog ) {
		push->flags |= VKF_FOG;
		if ( S.fogMode == GL_EXP ) {
			push->flags |= 1 << VKF_FOGMODE_SHIFT;
		} else if ( S.fogMode == GL_EXP2 ) {
			push->flags |= 2 << VKF_FOGMODE_SHIFT;
		}
	}
	if ( memcmp( push, &vkgl.boundPush, sizeof( *push ) ) ) {
		qvkCmdPushConstants( cb, vk.pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
			0, sizeof( *push ), push );
		vkgl.boundPush = *push;
	}
}

// a vertex stream for [first, first + n): copied, or the zero buffer
static void VKGL_Stream( const void *src, int stride, int elemSize, int destStride, int first, int n,
	VkBuffer *buffer, VkDeviceSize *offset ) {
	vkChunk_t *chunk;
	byte *dst;
	int i;

	if ( !src ) {
		if ( (VkDeviceSize)n * destStride <= vk.zeroSize ) {
			*buffer = vk.zeroBuffer;
			*offset = 0;
			return;
		}
		dst = VK_StreamAlloc( (VkDeviceSize)n * destStride, 16, &chunk, offset );
		Com_Memset( dst, 0, (size_t)n * destStride );
		*buffer = chunk->buffer;
		return;
	}
	dst = VK_StreamAlloc( (VkDeviceSize)n * destStride, 16, &chunk, offset );
	*buffer = chunk->buffer;
	src = (const byte *)src + (size_t)first * stride;
	if ( stride == destStride ) {
		// in one piece, but no further than the last element's own bytes
		Com_Memcpy( dst, src, (size_t)( n - 1 ) * destStride + elemSize );
		return;
	}
	for ( i = 0; i < n; i++ ) {
		Com_Memcpy( dst + i * destStride, (const byte *)src + i * stride, elemSize );
	}
}

static void VKGL_PositionStream( const vkglArrays_t *a, int first, int n, VkBuffer *buffer, VkDeviceSize *offset ) {
	// glLockArraysEXT copied them already
	if ( vkgl.locked && a->pos == vkgl.lockPtr && a->posStride == vkgl.lockStride && vkgl.lockSerial == vk.cmdSerial &&
		first >= vkgl.lockFirst && first + n <= vkgl.lockFirst + vkgl.lockCount ) {
		*buffer = vkgl.lockBuffer;
		*offset = vkgl.lockOffset + (VkDeviceSize)( first - vkgl.lockFirst ) * VK_POS_STRIDE;
		return;
	}
	// x, y and z: the vertex shader takes no w
	VKGL_Stream( a->pos, a->posStride, 12, VK_POS_STRIDE, first, n, buffer, offset );
}

static void VKGL_DrawIndexed( VkPrimitiveTopology topology, vkChunk_t *ichunk, VkDeviceSize ioffset, uint32_t numIndexes,
	int minV, int maxV, const vkglArrays_t *a ) {
	VkCommandBuffer cb;
	VkPipeline pipeline;
	VkBuffer buffers[4];
	VkDeviceSize offsets[4];
	vkPush_t push;
	int n = maxV - minV + 1, u;

	VK_BeginRenderPass();
	cb = vk.cmd;
	vk.stats.draws++;

	pipeline = VKGL_GetPipeline( VKGL_PipelineKey( topology ) );
	if ( pipeline != vkgl.boundPipeline ) {
		qvkCmdBindPipeline( cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline );
		vkgl.boundPipeline = pipeline;
	}
	VKGL_UpdateDynamic( cb );
	VKGL_UpdateUniforms( cb );
	VKGL_BindTextures( cb, &push, a->color != NULL );
	VKGL_PushConstants( cb, &push );

	VKGL_PositionStream( a, minV, n, &buffers[0], &offsets[0] );
	VKGL_Stream( a->color, a->colorStride, 4, VK_COLOR_STRIDE, minV, n, &buffers[1], &offsets[1] );
	for ( u = 0; u < VKGL_UNITS; u++ ) {
		if ( !S.texture2D[u] ) {
			VKGL_Stream( NULL, 0, 0, VK_TC_STRIDE, 0, n, &buffers[2 + u], &offsets[2 + u] );
		} else if ( a->tc[u] ) {
			VKGL_Stream( a->tc[u], a->tcStride[u], VK_TC_STRIDE, VK_TC_STRIDE, minV, n, &buffers[2 + u], &offsets[2 + u] );
		} else {
			// no array: the current coordinates for every vertex
			vkChunk_t *chunk;
			float *dst = VK_StreamAlloc( (VkDeviceSize)n * VK_TC_STRIDE, 16, &chunk, &offsets[2 + u] );
			int i;
			buffers[2 + u] = chunk->buffer;
			for ( i = 0; i < n; i++ ) {
				dst[i * 2 + 0] = S.texCoord[u][0];
				dst[i * 2 + 1] = S.texCoord[u][1];
			}
		}
	}
	qvkCmdBindVertexBuffers( cb, 0, 4, buffers, offsets );
	qvkCmdBindIndexBuffer( cb, ichunk->buffer, ioffset, VK_INDEX_TYPE_UINT32 );
	qvkCmdDrawIndexed( cb, numIndexes, 1, 0, -minV, 0 );
}

static ID_INLINE uint32_t VKGL_Index( const vkglIndexSrc_t *s, int i ) {
	if ( !s->idx ) {
		return s->first + i;
	}
	switch ( s->type ) {
		case GL_UNSIGNED_INT:	return ( (const uint32_t *)s->idx )[i];
		case GL_UNSIGNED_SHORT:	return ( (const uint16_t *)s->idx )[i];
		default:				return ( (const byte *)s->idx )[i];
	}
}

// clip coordinates x, y and w of vertex V, with w 1 as the vertex shader has it
static void VKGL_ClipXYW( const vkglArrays_t *a, const float *m, uint32_t v, float *out ) {
	const float *p = (const float *)( (const byte *)a->pos + (size_t)v * a->posStride );
	float z = p[2];

	out[0] = m[0] * p[0] + m[4] * p[1] + m[8] * z + m[12];
	out[1] = m[1] * p[0] + m[5] * p[1] + m[9] * z + m[13];
	out[2] = m[3] * p[0] + m[7] * p[1] + m[11] * z + m[15];
}

/*
line mode: the edges of a polygon with corners V, if it isn't culled; returns
the number of indexes. It faces the way its corners go round in normalized
device coordinates, counter-clockwise the front (glFrontFace isn't used); the
sum of its fan's determinants of clip x, y and w has that sign, also for
corners behind the eye, which OpenGL would clip first
*/
static int VKGL_LinePolygon( const vkglArrays_t *a, const float *mvp, const uint32_t *v, int numCorners, uint32_t *dst ) {
	float c0[3], c1[3], c2[3], area = 0.0f;
	int i, n = 0;

	if ( S.cullFace ) {
		if ( S.cullFaceMode == GL_FRONT_AND_BACK ) {
			return 0;
		}
		VKGL_ClipXYW( a, mvp, v[0], c0 );
		VKGL_ClipXYW( a, mvp, v[1], c1 );
		for ( i = 2; i < numCorners; i++ ) {
			VKGL_ClipXYW( a, mvp, v[i], c2 );
			area += c0[0] * ( c1[1] * c2[2] - c1[2] * c2[1] ) - c0[1] * ( c1[0] * c2[2] - c1[2] * c2[0] ) +
				c0[2] * ( c1[0] * c2[1] - c1[1] * c2[0] );
			VectorCopy( c2, c1 );
		}
		if ( ( area > 0.0f ) == ( S.cullFaceMode == GL_FRONT ) ) {
			return 0;
		}
	}
	for ( i = 0; i < numCorners; i++ ) {
		dst[n++] = v[i];
		dst[n++] = v[i + 1 < numCorners ? i + 1 : 0];
	}
	return n;
}

/*
line mode (r_showtris, R_DebugPolygon): OpenGL draws the edges of each polygon
it doesn't cull, so they come as a line list, culled here (lines aren't). At
most 6 indexes for each of COUNT, written to DST only: it's mapped memory, slow
to read back, so GL_POLYGON's corners wait in vkgl.corners
*/
static int VKGL_ExpandLines( GLenum mode, const vkglIndexSrc_t *s, int count, const vkglArrays_t *a, uint32_t *dst ) {
	float mvp[16];
	uint32_t v[4], *corners;
	int i, n = 0;

	VKGL_Multiply( S.projection[S.projectionDepth], S.modelView[S.modelViewDepth], mvp );
	switch ( mode ) {
		case GL_TRIANGLES:
			for ( i = 0; i + 2 < count; i += 3 ) {
				v[0] = VKGL_Index( s, i );
				v[1] = VKGL_Index( s, i + 1 );
				v[2] = VKGL_Index( s, i + 2 );
				n += VKGL_LinePolygon( a, mvp, v, 3, dst + n );
			}
			break;
		case GL_TRIANGLE_STRIP:
			for ( i = 0; i + 2 < count; i++ ) {
				// every other triangle the other way round, so all face alike
				v[0] = VKGL_Index( s, ( i & 1 ) ? i + 1 : i );
				v[1] = VKGL_Index( s, ( i & 1 ) ? i : i + 1 );
				v[2] = VKGL_Index( s, i + 2 );
				n += VKGL_LinePolygon( a, mvp, v, 3, dst + n );
			}
			break;
		case GL_TRIANGLE_FAN:
			for ( i = 1; i + 1 < count; i++ ) {
				v[0] = VKGL_Index( s, 0 );
				v[1] = VKGL_Index( s, i );
				v[2] = VKGL_Index( s, i + 1 );
				n += VKGL_LinePolygon( a, mvp, v, 3, dst + n );
			}
			break;
		case GL_QUADS:
			for ( i = 0; i + 3 < count; i += 4 ) {
				v[0] = VKGL_Index( s, i );
				v[1] = VKGL_Index( s, i + 1 );
				v[2] = VKGL_Index( s, i + 2 );
				v[3] = VKGL_Index( s, i + 3 );
				n += VKGL_LinePolygon( a, mvp, v, 4, dst + n );
			}
			break;
		case GL_QUAD_STRIP:
			for ( i = 0; i + 3 < count; i += 2 ) {
				v[0] = VKGL_Index( s, i );
				v[1] = VKGL_Index( s, i + 1 );
				v[2] = VKGL_Index( s, i + 3 );
				v[3] = VKGL_Index( s, i + 2 );
				n += VKGL_LinePolygon( a, mvp, v, 4, dst + n );
			}
			break;
		case GL_POLYGON:
			if ( count >= 3 ) {
				if ( count > vkgl.maxCorners ) {
					corners = realloc( vkgl.corners, count * sizeof( *corners ) );
					if ( !corners ) {
						ri.Error( ERR_FATAL, "Vulkan: out of memory for a polygon" );
					}
					vkgl.corners = corners;
					vkgl.maxCorners = count;
				}
				corners = vkgl.corners;
				for ( i = 0; i < count; i++ ) {
					corners[i] = VKGL_Index( s, i );
				}
				n = VKGL_LinePolygon( a, mvp, corners, count, dst );
			}
			break;
	}
	return n;
}

// the vertices COUNT indexes of S use, which takes in all an expansion keeps;
// read from S, not from the expansion in mapped memory
static void VKGL_IndexRange( const vkglIndexSrc_t *s, int count, uint32_t *minV, uint32_t *maxV ) {
	int i;

	if ( !s->idx ) {
		*minV = (uint32_t)s->first;
		*maxV = (uint32_t)( s->first + count - 1 );
		return;
	}
	for ( i = 0; i < count; i++ ) {
		uint32_t v = VKGL_Index( s, i );
		if ( v < *minV ) {
			*minV = v;
		}
		if ( v > *maxV ) {
			*maxV = v;
		}
	}
}

// OpenGL's primitive kinds as lists; returns the number of indexes
static int VKGL_ExpandIndexes( GLenum mode, const vkglIndexSrc_t *s, int count, uint32_t *dst, VkPrimitiveTopology *topology ) {
	int i, n = 0;

	switch ( mode ) {
		case GL_POINTS:
			*topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
			for ( i = 0; i < count; i++ ) {
				dst[n++] = VKGL_Index( s, i );
			}
			break;
		case GL_LINES:
			*topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
			for ( i = 0; i + 1 < count; i += 2 ) {
				dst[n++] = VKGL_Index( s, i );
				dst[n++] = VKGL_Index( s, i + 1 );
			}
			break;
		case GL_LINE_STRIP:
		case GL_LINE_LOOP:
			*topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
			for ( i = 0; i + 1 < count; i++ ) {
				dst[n++] = VKGL_Index( s, i );
				dst[n++] = VKGL_Index( s, i + 1 );
			}
			if ( mode == GL_LINE_LOOP && count > 1 ) {
				dst[n++] = VKGL_Index( s, count - 1 );
				dst[n++] = VKGL_Index( s, 0 );
			}
			break;
		case GL_TRIANGLES:
			*topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
			for ( i = 0; i + 2 < count; i += 3 ) {
				dst[n++] = VKGL_Index( s, i );
				dst[n++] = VKGL_Index( s, i + 1 );
				dst[n++] = VKGL_Index( s, i + 2 );
			}
			break;
		case GL_TRIANGLE_STRIP:
			*topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
			for ( i = 0; i + 2 < count; i++ ) {
				// every other triangle the other way round, so all face alike
				dst[n++] = VKGL_Index( s, ( i & 1 ) ? i + 1 : i );
				dst[n++] = VKGL_Index( s, ( i & 1 ) ? i : i + 1 );
				dst[n++] = VKGL_Index( s, i + 2 );
			}
			break;
		case GL_TRIANGLE_FAN:
		case GL_POLYGON:
			*topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
			for ( i = 1; i + 1 < count; i++ ) {
				dst[n++] = VKGL_Index( s, 0 );
				dst[n++] = VKGL_Index( s, i );
				dst[n++] = VKGL_Index( s, i + 1 );
			}
			break;
		case GL_QUADS:
			*topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
			for ( i = 0; i + 3 < count; i += 4 ) {
				dst[n++] = VKGL_Index( s, i );
				dst[n++] = VKGL_Index( s, i + 1 );
				dst[n++] = VKGL_Index( s, i + 2 );
				dst[n++] = VKGL_Index( s, i );
				dst[n++] = VKGL_Index( s, i + 2 );
				dst[n++] = VKGL_Index( s, i + 3 );
			}
			break;
		case GL_QUAD_STRIP:
			*topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
			for ( i = 0; i + 3 < count; i += 2 ) {
				dst[n++] = VKGL_Index( s, i );
				dst[n++] = VKGL_Index( s, i + 1 );
				dst[n++] = VKGL_Index( s, i + 3 );
				dst[n++] = VKGL_Index( s, i );
				dst[n++] = VKGL_Index( s, i + 3 );
				dst[n++] = VKGL_Index( s, i + 2 );
			}
			break;
		default:
			*topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
			break;
	}
	return n;
}

static void VKGL_Draw( GLenum mode, const vkglIndexSrc_t *s, int count, const vkglArrays_t *a ) {
	VkPrimitiveTopology topology;
	vkChunk_t *chunk;
	VkDeviceSize offset, maxIndexes;
	uint32_t *idx, minV = UINT32_MAX, maxV = 0;
	qboolean lines, copy;
	int i, n;

	// (a viewport without area draws nothing, and Vulkan has none such)
	if ( count <= 0 || !vk.initialized || !a->pos || S.viewport[2] <= 0 || S.viewport[3] <= 0 ) {
		return;
	}
	lines = S.polygonMode == GL_LINE && ( mode == GL_TRIANGLES || mode == GL_TRIANGLE_STRIP ||
		mode == GL_TRIANGLE_FAN || mode == GL_QUADS || mode == GL_QUAD_STRIP || mode == GL_POLYGON );

	// GL_TRIANGLES from 32-bit indexes, as R_DrawElements draws, are copied;
	// the other modes expand (line mode's edges up to 6 a vertex)
	copy = !lines && mode == GL_TRIANGLES && s->idx && s->type == GL_UNSIGNED_INT;
	maxIndexes = copy ? (VkDeviceSize)count : (VkDeviceSize)count * ( lines ? 6 : 3 ) + 6;
	idx = VK_StreamAlloc( maxIndexes * sizeof( uint32_t ), 4, &chunk, &offset );
	if ( !copy ) {
		if ( lines ) {
			n = VKGL_ExpandLines( mode, s, count, a, idx );
			topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
		} else {
			n = VKGL_ExpandIndexes( mode, s, count, idx, &topology );
		}
		VKGL_IndexRange( s, count, &minV, &maxV );
	} else {
		const uint32_t *src = s->idx;
		n = count - count % 3;
		for ( i = 0; i < n; i++ ) {
			uint32_t v = src[i];
			idx[i] = v;
			if ( v < minV ) {
				minV = v;
			}
			if ( v > maxV ) {
				maxV = v;
			}
		}
		topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	}
	// give back what the indexes didn't use
	chunk->used = offset + (VkDeviceSize)n * sizeof( uint32_t );
	vk.stats.streamBytes -= ( maxIndexes - n ) * sizeof( uint32_t );
	if ( !n ) {
		return;
	}
	VKGL_DrawIndexed( topology, chunk, offset, n, minV, maxV, a );
}

static void VKGL_ClientArrays( vkglArrays_t *a ) {
	int u;

	Com_Memset( a, 0, sizeof( *a ) );
	if ( !S.vertexArray.enabled ) {
		return;
	}
	// the arrays the renderer gives (OpenGL ES builds, which have no Vulkan
	// renderer, give others)
	if ( S.vertexArray.type != GL_FLOAT || S.vertexArray.size != 3 ) {
		VKGL_WarnOnce( 9, "glVertexPointer: only 3 floats a vertex (nothing drawn)" );
		return;
	}
	a->pos = S.vertexArray.ptr;
	a->posStride = S.vertexArray.stride ? S.vertexArray.stride : 12;
	if ( S.colorArray.enabled ) {
		if ( S.colorArray.type == GL_UNSIGNED_BYTE && S.colorArray.size == 4 ) {
			a->color = S.colorArray.ptr;
			a->colorStride = S.colorArray.stride ? S.colorArray.stride : 4;
		} else {
			VKGL_WarnOnce( 10, "glColorPointer: only 4 unsigned bytes a vertex (the current colour drawn)" );
		}
	}
	for ( u = 0; u < VKGL_UNITS; u++ ) {
		vkglArray_t *t = &S.texCoordArray[u];
		if ( t->enabled && t->type == GL_FLOAT && t->size >= 2 ) {
			a->tc[u] = t->ptr;
			a->tcStride[u] = t->stride ? t->stride : t->size * 4;
		}
	}
}

void APIENTRY vkgl_DrawElements( GLenum mode, GLsizei count, GLenum type, const GLvoid *indices ) {
	vkglArrays_t a;
	vkglIndexSrc_t s;

	VKGL_ClientArrays( &a );
	s.idx = indices;
	s.type = type;
	s.first = 0;
	VKGL_Draw( mode, &s, count, &a );
}

void APIENTRY vkgl_DrawArrays( GLenum mode, GLint first, GLsizei count ) {
	vkglArrays_t a;
	vkglIndexSrc_t s;

	VKGL_ClientArrays( &a );
	s.idx = NULL;
	s.type = GL_UNSIGNED_INT;
	s.first = first;
	VKGL_Draw( mode, &s, count, &a );
}

static void APIENTRY vkgl_LockArraysEXT( GLint first, GLsizei count ) {
	vkglArrays_t a;

	vkgl.locked = qfalse;
	VKGL_ClientArrays( &a );
	if ( !a.pos || count <= 0 ) {
		return;
	}
	VKGL_PositionStream( &a, first, count, &vkgl.lockBuffer, &vkgl.lockOffset );
	vkgl.lockFirst = first;
	vkgl.lockCount = count;
	vkgl.lockPtr = a.pos;
	vkgl.lockStride = a.posStride;
	// the copy is good for the command buffer that's recording
	VK_Cmd();
	vkgl.lockSerial = vk.cmdSerial;
	vkgl.locked = qtrue;
}

static void APIENTRY vkgl_UnlockArraysEXT( void ) {
	vkgl.locked = qfalse;
}

/*
==============================================================================

IMMEDIATE MODE

==============================================================================
*/

static void VKGL_ImmGrow( void ) {
	int max = vkgl.immMax ? vkgl.immMax * 2 : 1024, u;

	vkgl.immPos = realloc( vkgl.immPos, max * 4 * sizeof( float ) );
	vkgl.immColor = realloc( vkgl.immColor, max * 4 );
	for ( u = 0; u < VKGL_UNITS; u++ ) {
		vkgl.immTc[u] = realloc( vkgl.immTc[u], max * 2 * sizeof( float ) );
		if ( !vkgl.immTc[u] ) {
			ri.Error( ERR_FATAL, "Vulkan: out of memory for vertexes" );
		}
	}
	if ( !vkgl.immPos || !vkgl.immColor ) {
		ri.Error( ERR_FATAL, "Vulkan: out of memory for vertexes" );
	}
	vkgl.immMax = max;
}

void APIENTRY vkgl_Begin( GLenum mode ) {
	vkgl.inBegin = qtrue;
	vkgl.beginMode = mode;
	vkgl.immCount = 0;
}

static void VKGL_ImmVertex( float x, float y, float z ) {
	int i = vkgl.immCount, u;

	if ( !vkgl.inBegin ) {
		return;
	}
	if ( i == vkgl.immMax ) {
		VKGL_ImmGrow();
	}
	vkgl.immPos[i * 4 + 0] = x;
	vkgl.immPos[i * 4 + 1] = y;
	vkgl.immPos[i * 4 + 2] = z;
	vkgl.immPos[i * 4 + 3] = 1.0f;
	vkgl.immColor[i * 4 + 0] = (byte)( Com_Clamp( 0.0f, 1.0f, S.color[0] ) * 255.0f + 0.5f );
	vkgl.immColor[i * 4 + 1] = (byte)( Com_Clamp( 0.0f, 1.0f, S.color[1] ) * 255.0f + 0.5f );
	vkgl.immColor[i * 4 + 2] = (byte)( Com_Clamp( 0.0f, 1.0f, S.color[2] ) * 255.0f + 0.5f );
	vkgl.immColor[i * 4 + 3] = (byte)( Com_Clamp( 0.0f, 1.0f, S.color[3] ) * 255.0f + 0.5f );
	if ( !i ) {
		Com_Memcpy( vkgl.immFirstColor, S.color, sizeof( vkgl.immFirstColor ) );
		vkgl.immOneColor = qtrue;
	} else if ( vkgl.immOneColor && memcmp( vkgl.immFirstColor, S.color, sizeof( vkgl.immFirstColor ) ) ) {
		vkgl.immOneColor = qfalse;
	}
	for ( u = 0; u < VKGL_UNITS; u++ ) {
		vkgl.immTc[u][i * 2 + 0] = S.texCoord[u][0];
		vkgl.immTc[u][i * 2 + 1] = S.texCoord[u][1];
	}
	vkgl.immCount++;
}

void APIENTRY vkgl_Vertex3f( GLfloat x, GLfloat y, GLfloat z ) {
	VKGL_ImmVertex( x, y, z );
}

void APIENTRY vkgl_Vertex3fv( const GLfloat *v ) {
	VKGL_ImmVertex( v[0], v[1], v[2] );
}

void APIENTRY vkgl_Vertex2f( GLfloat x, GLfloat y ) {
	VKGL_ImmVertex( x, y, 0.0f );
}

// glArrayElement: one vertex from the client arrays, inside glBegin and glEnd
void APIENTRY vkgl_ArrayElement( GLint i ) {
	vkglArrays_t a;
	const float *p;
	int u;

	VKGL_ClientArrays( &a );
	if ( !a.pos ) {
		return;
	}
	// the arrays' values become the current ones, as in OpenGL
	if ( a.color ) {
		const byte *c = (const byte *)a.color + (size_t)i * a.colorStride;
		S.color[0] = c[0] / 255.0f;
		S.color[1] = c[1] / 255.0f;
		S.color[2] = c[2] / 255.0f;
		S.color[3] = c[3] / 255.0f;
	}
	for ( u = 0; u < VKGL_UNITS; u++ ) {
		if ( a.tc[u] ) {
			const float *t = (const float *)( (const byte *)a.tc[u] + (size_t)i * a.tcStride[u] );
			S.texCoord[u][0] = t[0];
			S.texCoord[u][1] = t[1];
		}
	}
	p = (const float *)( (const byte *)a.pos + (size_t)i * a.posStride );
	VKGL_ImmVertex( p[0], p[1], p[2] );
}

void APIENTRY vkgl_End( void ) {
	vkglArrays_t a;
	vkglIndexSrc_t s;
	int u;

	if ( !vkgl.inBegin ) {
		return;
	}
	vkgl.inBegin = qfalse;
	if ( !vkgl.immCount ) {
		return;
	}
	Com_Memset( &a, 0, sizeof( a ) );
	a.pos = vkgl.immPos;
	a.posStride = VK_POS_STRIDE;
	a.color = vkgl.immColor;
	a.colorStride = VK_COLOR_STRIDE;
	for ( u = 0; u < VKGL_UNITS; u++ ) {
		a.tc[u] = vkgl.immTc[u];
		a.tcStride[u] = VK_TC_STRIDE;
	}
	s.idx = NULL;
	s.type = GL_UNSIGNED_INT;
	s.first = 0;
	if ( vkgl.immOneColor ) {
		// one colour: in floats, as OpenGL keeps it (a glColor after the
		// last vertex isn't it)
		float saved[4];

		Com_Memcpy( saved, S.color, sizeof( saved ) );
		Com_Memcpy( S.color, vkgl.immFirstColor, sizeof( saved ) );
		a.color = NULL;
		VKGL_Draw( vkgl.beginMode, &s, vkgl.immCount, &a );
		Com_Memcpy( S.color, saved, sizeof( saved ) );
		return;
	}
	VKGL_Draw( vkgl.beginMode, &s, vkgl.immCount, &a );
}

/*
==============================================================================

CLEAR AND READ-BACK

==============================================================================
*/

// a colour clear through a colour mask (r_anaglyphMode, each eye's): a quad
// drawn with it, as vkCmdClearAttachments writes every channel
static void VKGL_ClearColorMasked( void ) {
	vkglState_t saved = S;
	int u;

	S.blend = S.depthTest = S.cullFace = S.alphaTest = S.fog = qfalse;
	S.polygonOffsetFill = S.polygonOffsetLine = S.stencilTest = S.clipPlane0 = qfalse;
	for ( u = 0; u < VKGL_UNITS; u++ ) {
		S.texture2D[u] = qfalse;
	}
	S.depthMask = qfalse;
	S.polygonMode = GL_FILL;
	S.viewport[0] = S.viewport[1] = 0;
	S.viewport[2] = vk.width;
	S.viewport[3] = vk.height;
	S.depthNear = 0.0f;
	S.depthFar = 1.0f;
	S.modelViewDepth = S.projectionDepth = 0;
	VKGL_Identity( S.modelView[0] );
	VKGL_Identity( S.projection[0] );
	Com_Memcpy( S.color, S.clearColor, sizeof( S.color ) );
	vkgl.uniformsDirty = qtrue;

	vkgl_Begin( GL_QUADS );
	vkgl_Vertex2f( -1.0f, -1.0f );
	vkgl_Vertex2f( 1.0f, -1.0f );
	vkgl_Vertex2f( 1.0f, 1.0f );
	vkgl_Vertex2f( -1.0f, 1.0f );
	vkgl_End();

	S = saved;
	vkgl.uniformsDirty = qtrue;
}

void APIENTRY vkgl_Clear( GLbitfield mask ) {
	VkClearAttachment att[2];
	VkClearRect rect;
	uint32_t n = 0;

	if ( !vk.initialized ) {
		return;
	}
	if ( ( mask & GL_COLOR_BUFFER_BIT ) && !( S.colorMask[0] && S.colorMask[1] && S.colorMask[2] && S.colorMask[3] ) ) {
		if ( S.colorMask[0] || S.colorMask[1] || S.colorMask[2] || S.colorMask[3] ) {
			VKGL_ClearColorMasked();
		}
		mask &= ~GL_COLOR_BUFFER_BIT;
	}
	if ( mask & GL_COLOR_BUFFER_BIT ) {
		Com_Memset( &att[n], 0, sizeof( att[n] ) );
		att[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		att[n].colorAttachment = 0;
		Com_Memcpy( att[n].clearValue.color.float32, S.clearColor, sizeof( S.clearColor ) );
		n++;
	}
	if ( ( ( mask & GL_DEPTH_BUFFER_BIT ) && S.depthMask ) || ( ( mask & GL_STENCIL_BUFFER_BIT ) && S.stencilWriteMask ) ) {
		Com_Memset( &att[n], 0, sizeof( att[n] ) );
		if ( ( mask & GL_DEPTH_BUFFER_BIT ) && S.depthMask ) {
			att[n].aspectMask |= VK_IMAGE_ASPECT_DEPTH_BIT;
		}
		// (every stencil bit: the renderer's write masks are all or none)
		if ( ( mask & GL_STENCIL_BUFFER_BIT ) && S.stencilWriteMask ) {
			att[n].aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
		}
		att[n].clearValue.depthStencil.depth = S.clearDepth;
		att[n].clearValue.depthStencil.stencil = S.clearStencil;
		n++;
	}
	if ( !n ) {
		return;
	}

	// the scissor box limits it, as in OpenGL
	rect.rect = VKGL_ScissorRect();
	if ( !rect.rect.extent.width || !rect.rect.extent.height ) {
		return;
	}
	rect.baseArrayLayer = 0;
	rect.layerCount = 1;

	VK_BeginRenderPass();
	qvkCmdClearAttachments( vk.cmd, n, att, 1, &rect );
}

// copies a box of the render target to the read-back buffer, rows top down, and waits;
// qfalse when there's no room for the buffer
static qboolean VKGL_ReadImage( VkImage image, VkImageAspectFlags aspect, int x, int y, int w, int h, int texel ) {
	VkCommandBuffer cb;
	VkBufferImageCopy copy;
	VkBufferMemoryBarrier b;
	VkImageAspectFlags barrierAspect;
	VkImageLayout layout;
	VkPipelineStageFlags stage;
	VkAccessFlags written, access;

	if ( image == vk.depthImage ) {
		barrierAspect = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
		layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		stage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
		written = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		access = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | written;
	} else {
		barrierAspect = VK_IMAGE_ASPECT_COLOR_BIT;
		layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		written = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		access = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | written;
	}

	if ( !VK_EnsureReadBuffer( (VkDeviceSize)w * h * texel ) ) {
		return qfalse;
	}
	vk.stats.reads++;
	cb = VK_Cmd();
	VK_EndRenderPass();
	VK_ImageBarrier( cb, image, barrierAspect, 0, 1, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, stage, written,
		VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT );

	Com_Memset( &copy, 0, sizeof( copy ) );
	copy.imageSubresource.aspectMask = aspect;
	copy.imageSubresource.layerCount = 1;
	copy.imageOffset.x = x;
	copy.imageOffset.y = y;
	copy.imageExtent.width = w;
	copy.imageExtent.height = h;
	copy.imageExtent.depth = 1;
	qvkCmdCopyImageToBuffer( cb, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.readBuffer, 1, &copy );

	VK_ImageBarrier( cb, image, barrierAspect, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, layout,
		VK_PIPELINE_STAGE_TRANSFER_BIT, 0, stage, access );
	Com_Memset( &b, 0, sizeof( b ) );
	b.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
	b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	b.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
	b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.buffer = vk.readBuffer;
	b.size = VK_WHOLE_SIZE;
	qvkCmdPipelineBarrier( cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, NULL, 1, &b, 0, NULL );

	VK_SubmitAndWait();
	if ( !vk.readCoherent ) {
		VkMappedMemoryRange range;
		Com_Memset( &range, 0, sizeof( range ) );
		range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
		range.memory = vk.readMemory;
		range.size = VK_WHOLE_SIZE;
		qvkInvalidateMappedMemoryRanges( vk.device, 1, &range );
	}
	return qtrue;
}

void APIENTRY vkgl_ReadPixels( GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, GLvoid *pixels ) {
	int bpp, rowBytes, stride, r, i;
	byte *out = pixels;

	if ( !vk.initialized || w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > vk.width || y + h > vk.height ) {
		return;
	}

	// what the renderer reads: RGB (screenshots, cl_avi) and
	// r_measureOverdraw's stencil (its RGBA reads are OpenGL ES's, a build
	// without this renderer); depth goes through VKGL_DepthTest
	bpp = format == GL_STENCIL_INDEX ? 1 : format == GL_RGB ? 3 : 0;
	if ( !bpp || type != GL_UNSIGNED_BYTE ) {
		VKGL_WarnOnce( 6, "glReadPixels: a format or type that isn't there" );
		return;
	}
	rowBytes = w * bpp;
	stride = ( rowBytes + S.packAlignment - 1 ) & ~( S.packAlignment - 1 );
	if ( format == GL_STENCIL_INDEX ? !VKGL_ReadImage( vk.depthImage, VK_IMAGE_ASPECT_STENCIL_BIT, x, vk.height - y - h, w, h, 1 ) :
		!VKGL_ReadImage( vk.colorImage, VK_IMAGE_ASPECT_COLOR_BIT, x, vk.height - y - h, w, h, 4 ) ) {
		// black, not what the memory held
		Com_Memset( out, 0, (size_t)( h - 1 ) * stride + rowBytes );
		return;
	}

	for ( r = 0; r < h; r++ ) {
		// OpenGL's first row is the bottom one
		const byte *src = vk.readMapped + (size_t)( h - 1 - r ) * w * ( format == GL_STENCIL_INDEX ? 1 : 4 );
		byte *dst = out + (size_t)r * stride;

		if ( format == GL_STENCIL_INDEX ) {
			Com_Memcpy( dst, src, rowBytes );
			continue;
		}
		for ( i = 0; i < w; i++ ) {
			dst[i * 3 + 0] = src[i * 4 + 0];
			dst[i * 3 + 1] = src[i * 4 + 1];
			dst[i * 3 + 2] = src[i * 4 + 2];
		}
	}
}

/*
==============================================================================

DEPTH TESTS WITHOUT WAITING

Coronas ask once a frame whether something is in front of each flare. With
glReadPixels the CPU waits for the card every time; here the depth under the
flare is copied into a ring when the view is drawn, and the answer is taken
once the card has finished that frame, VK_FRAMES_IN_FLIGHT frames later at most.

==============================================================================
*/

// records the copies of the tests queued since the last call; called before
// anything else is drawn and before the frame's commands are sent
void VKGL_CopyDepthTests( void ) {
	VkBufferImageCopy copies[64];
	VkBufferMemoryBarrier b;
	VkCommandBuffer cb;
	const VkImageAspectFlags aspect = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
	const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	const VkAccessFlags access = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	int n;

	if ( vkgl.depthCopied == vkgl.depthHead ) {
		return;
	}

	cb = VK_Cmd();
	VK_EndRenderPass();
	VK_ImageBarrier( cb, vk.depthImage, aspect, 0, 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, stage, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT );

	while ( vkgl.depthCopied != vkgl.depthHead ) {
		for ( n = 0; n < ARRAY_LEN( copies ) && vkgl.depthCopied != vkgl.depthHead; n++, vkgl.depthCopied++ ) {
			unsigned index = vkgl.depthCopied & ( VKGL_DEPTH_RING - 1 );
			const vkglDepthTest_t *t = &vkgl.depthTests[index];

			Com_Memset( &copies[n], 0, sizeof( copies[n] ) );
			copies[n].bufferOffset = (VkDeviceSize)index * 4;
			copies[n].imageSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
			copies[n].imageSubresource.layerCount = 1;
			copies[n].imageOffset.x = t->x;
			copies[n].imageOffset.y = t->y;
			copies[n].imageExtent.width = 1;
			copies[n].imageExtent.height = 1;
			copies[n].imageExtent.depth = 1;
		}
		qvkCmdCopyImageToBuffer( cb, vk.depthImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vkgl.depthBuffer, n, copies );
	}

	VK_ImageBarrier( cb, vk.depthImage, aspect, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, stage, access );
	Com_Memset( &b, 0, sizeof( b ) );
	b.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
	b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	b.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
	b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.buffer = vkgl.depthBuffer;
	b.size = VK_WHOLE_SIZE;
	qvkCmdPipelineBarrier( cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, NULL, 1, &b, 0, NULL );
}

// the frame's commands went with submit VALUE: the copies recorded so far are in it
void VKGL_StampDepthTests( uint64_t value ) {
	for ( ; vkgl.depthStamped != vkgl.depthCopied; vkgl.depthStamped++ ) {
		vkgl.depthTests[vkgl.depthStamped & ( VKGL_DEPTH_RING - 1 )].value = value;
	}
}

static float VKGL_DepthValue( const byte *texel ) {
	uint32_t v;

	Com_Memcpy( &v, texel, 4 );
	if ( vk.depthFormat == VK_FORMAT_D32_SFLOAT_S8_UINT ) {
		float f;
		Com_Memcpy( &f, &v, 4 );
		return f;
	}
	return ( v & 0xFFFFFF ) / 16777215.0f;
}

// an answer recent enough to use: tests are answered within two frames (one more as a margin)
static qboolean VKGL_AnswerFresh( const vkglDepthAnswer_t *a ) {
	return a->known && vk.frameCount - a->frame <= VK_FRAMES_IN_FLIGHT + 1;
}

// TAG's answer slot, among a few from its hash; with ADD, when it has none,
// one free or too old to use (NULL when all are taken: that answer is lost)
static vkglDepthAnswer_t *VKGL_DepthAnswer( unsigned tag, qboolean add ) {
	unsigned h = ( tag * 2654435761u ) >> ( 32 - VKGL_ANSWER_BITS ), i;
	vkglDepthAnswer_t *spare = NULL;

	for ( i = 0; i < VKGL_ANSWER_PROBES; i++ ) {
		vkglDepthAnswer_t *a = &vkgl.depthAnswers[( h + i ) & ( ( 1 << VKGL_ANSWER_BITS ) - 1 )];
		if ( a->known && a->tag == tag ) {
			return a;
		}
		if ( !spare && !VKGL_AnswerFresh( a ) ) {
			spare = a;
		}
	}
	return add ? spare : NULL;
}

// takes the answers of the tests the card has finished, once a frame
static void VKGL_CollectDepthTests( void ) {
	qboolean invalidated = qfalse;

	if ( vkgl.depthCollected == vk.frameCount + 1 ) {
		return;
	}
	vkgl.depthCollected = vk.frameCount + 1;
	VK_UpdateCompleted();
	while ( vkgl.depthTail != vkgl.depthStamped ) {
		unsigned index = vkgl.depthTail & ( VKGL_DEPTH_RING - 1 );
		const vkglDepthTest_t *t = &vkgl.depthTests[index];
		vkglDepthAnswer_t *a;

		if ( t->value > vk.completed ) {
			break;
		}
		if ( !invalidated && !vkgl.depthCoherent ) {
			VkMappedMemoryRange range;

			Com_Memset( &range, 0, sizeof( range ) );
			range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
			range.memory = vkgl.depthMemory;
			range.size = VK_WHOLE_SIZE;
			qvkInvalidateMappedMemoryRanges( vk.device, 1, &range );
			invalidated = qtrue;
		}
		a = VKGL_DepthAnswer( t->tag, qtrue );
		if ( a ) {
			a->known = qtrue;
			a->tag = t->tag;
			a->frame = t->frame;
			a->nearer = VKGL_DepthValue( vkgl.depthMapped + index * 4 ) < t->threshold;
		}
		vkgl.depthTail++;
	}
}

/*
VKGL_DepthTest

Queues a test of the depth at window point X, Y (OpenGL's, from the bottom)
against THRESHOLD, as it is when the view is drawn. Returns the answer of the
last finished test with the same TAG: 1 if the depth there was nearer than its
threshold, 0 if not, -1 if there is none from the last few frames.
*/
int VKGL_DepthTest( unsigned tag, int x, int y, float threshold ) {
	const vkglDepthAnswer_t *a;
	vkglDepthTest_t *t;
	int answer = -1;

	if ( !vk.initialized ) {
		return -1;
	}

	VKGL_CollectDepthTests();
	a = VKGL_DepthAnswer( tag, qfalse );
	if ( a && VKGL_AnswerFresh( a ) ) {
		answer = a->nearer;
	}

	if ( x < 0 || y < 0 || x >= vk.width || y >= vk.height || vkgl.depthHead - vkgl.depthTail >= VKGL_DEPTH_RING ) {
		return answer;
	}
	if ( !vkgl.depthBuffer ) {
		if ( vk.frameCount - vkgl.depthRetry < 0 || !VK_CreateMappedBuffer( VKGL_DEPTH_RING * 4,
			VK_BUFFER_USAGE_TRANSFER_DST_BIT, qtrue, &vkgl.depthBuffer, &vkgl.depthMemory, &vkgl.depthMapped,
			&vkgl.depthCoherent ) ) {
			// the address space may be back later (staging goes after 100 idle frames)
			if ( vk.frameCount - vkgl.depthRetry >= 0 ) {
				vkgl.depthRetry = vk.frameCount + 100;
			}
			// (not a developer's message: the coronas aren't shown)
			if ( !vkgl.warned[7] ) {
				vkgl.warned[7] = qtrue;
				ri.Printf( PRINT_WARNING, "Vulkan: no room for the corona depth tests; coronas are hidden until there is\n" );
			}
			return answer;
		}
	}

	t = &vkgl.depthTests[vkgl.depthHead & ( VKGL_DEPTH_RING - 1 )];
	t->tag = tag;
	t->frame = vk.frameCount;
	t->x = x;
	t->y = vk.height - 1 - y;
	t->threshold = threshold;
	t->value = 0;
	vkgl.depthHead++;

	// the copy goes in before the next draw, which could change the depth
	VK_Cmd();
	VK_EndRenderPass();
	return answer;
}

/*
==============================================================================

INIT

==============================================================================
*/

qboolean VKGL_ExtensionSupported( const char *name ) {
	const char *p = vkgl.extensions;
	size_t len = strlen( name );

	while ( ( p = strstr( p, name ) ) != NULL ) {
		if ( ( p == vkgl.extensions || p[-1] == ' ' ) && ( p[len] == ' ' || p[len] == '\0' ) ) {
			return qtrue;
		}
		p += len;
	}
	return qfalse;
}

void *VKGL_GetProcAddress( const char *name ) {
	if ( !strcmp( name, "glActiveTextureARB" ) )		return (void *)vkgl_ActiveTextureARB;
	if ( !strcmp( name, "glClientActiveTextureARB" ) )	return (void *)vkgl_ClientActiveTextureARB;
	if ( !strcmp( name, "glMultiTexCoord2fARB" ) )		return (void *)vkgl_MultiTexCoord2fARB;
	if ( !strcmp( name, "glLockArraysEXT" ) )			return (void *)vkgl_LockArraysEXT;
	if ( !strcmp( name, "glUnlockArraysEXT" ) )			return (void *)vkgl_UnlockArraysEXT;
	return NULL;
}

static void VKGL_DefaultState( void ) {
	int u;

	Com_Memset( &S, 0, sizeof( S ) );
	S.blendSrc = GL_ONE;
	S.blendDst = GL_ZERO;
	S.depthFunc = GL_LESS;
	S.depthMask = qtrue;
	S.cullFaceMode = GL_BACK;
	S.alphaFunc = GL_ALWAYS;
	S.colorMask[0] = S.colorMask[1] = S.colorMask[2] = S.colorMask[3] = qtrue;
	S.polygonMode = GL_FILL;
	S.stencilFunc = GL_ALWAYS;
	S.stencilValueMask = S.stencilWriteMask = 0xFFFFFFFF;
	S.stencilFail = S.stencilZFail = S.stencilZPass = GL_KEEP;
	S.lineWidth = 1.0f;
	S.viewport[2] = S.scissor[2] = vk.width;
	S.viewport[3] = S.scissor[3] = vk.height;
	S.depthFar = 1.0f;
	S.clearDepth = 1.0f;
	S.fogMode = GL_EXP;
	S.fogDensity = 1.0f;
	S.fogEnd = 1.0f;
	for ( u = 0; u < VKGL_UNITS; u++ ) {
		S.texEnv[u] = GL_MODULATE;
	}
	S.color[0] = S.color[1] = S.color[2] = S.color[3] = 1.0f;
	S.matrixMode = GL_MODELVIEW;
	VKGL_Identity( S.modelView[0] );
	VKGL_Identity( S.projection[0] );
	S.packAlignment = S.unpackAlignment = 4;
	vkgl.uniformsDirty = qtrue;
}

void VKGL_Init( void ) {
	static const byte white[4] = { 255, 255, 255, 255 };

	Com_Memset( &vkgl, 0, sizeof( vkgl ) );
	vkgl.nextName = 1;
	VKGL_DefaultState();
	VKGL_NewCommandBuffer();

	Com_sprintf( vkgl.renderer, sizeof( vkgl.renderer ), "%s", vk.props.deviceName );
	Com_sprintf( vkgl.version, sizeof( vkgl.version ), "1.3 Vulkan %d.%d.%d", VK_VERSION_MAJOR( vk.props.apiVersion ),
		VK_VERSION_MINOR( vk.props.apiVersion ), VK_VERSION_PATCH( vk.props.apiVersion ) );
	Q_strncpyz( vkgl.extensions, "GL_ARB_multitexture GL_EXT_compiled_vertex_array GL_EXT_texture_env_add "
		"GL_SGIS_texture_edge_clamp", sizeof( vkgl.extensions ) );
	if ( vk.samplerAnisotropy ) {
		Q_strcat( vkgl.extensions, sizeof( vkgl.extensions ), " GL_EXT_texture_filter_anisotropic" );
	}

	// drawn where a texture is missing, and bound to units that are off
	vkgl.white.minFilter = vkgl.white.magFilter = GL_NEAREST;
	vkgl.white.wrapS = vkgl.white.wrapT = GL_REPEAT;
	vkgl.white.anisotropy = 1;
	vkgl.white.width = vkgl.white.height = 1;
	vkgl.white.levels = 1;
	vkgl.white.swizzle = VKGL_SWIZZLE_RGBA;
	VKGL_AddUpload( &vkgl.white, 0, 0, 0, 0, 1, 1, white );
}

void VKGL_Shutdown( void ) {
	int i;

	// vk_core.c waited for the device
	for ( i = 0; i < vkgl.maxTextures; i++ ) {
		if ( vkgl.textures[i] ) {
			VKGL_FreeTexture( vkgl.textures[i] );
			free( vkgl.textures[i] );
		}
	}
	free( vkgl.textures );
	VKGL_FreeTexture( &vkgl.white );
	free( vkgl.pendingList );
	free( vkgl.corners );

	for ( i = 0; i < vkgl.maxPipelines; i++ ) {
		if ( vkgl.pipelines[i].pipeline ) {
			qvkDestroyPipeline( vk.device, vkgl.pipelines[i].pipeline, NULL );
		}
	}
	free( vkgl.pipelines );
	for ( i = 0; i < vkgl.numSamplers; i++ ) {
		qvkDestroySampler( vk.device, vkgl.samplers[i].sampler, NULL );
	}
	if ( vkgl.depthBuffer ) {
		VK_DestroyMappedBuffer( vkgl.depthBuffer, vkgl.depthMemory, VKGL_DEPTH_RING * 4 );
	}

	free( vkgl.immPos );
	free( vkgl.immColor );
	for ( i = 0; i < VKGL_UNITS; i++ ) {
		free( vkgl.immTc[i] );
	}
}

void VKGL_DestroySetPools( void ) {
	int i;

	for ( i = 0; i < vkgl.numSetPools; i++ ) {
		qvkDestroyDescriptorPool( vk.device, vkgl.setPools[i], NULL );
	}
	free( vkgl.setPools );
	vkgl.setPools = NULL;
	vkgl.numSetPools = 0;
}
