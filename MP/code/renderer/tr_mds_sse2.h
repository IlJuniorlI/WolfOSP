/*
===========================================================================

Return to Castle Wolfenstein multiplayer GPL Source Code
Copyright (C) 1999-2010 id Software LLC, a ZeniMax Media company. 

This file is part of the Return to Castle Wolfenstein multiplayer GPL Source Code (ÂRTCW MP Source CodeÂ).  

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
WolfOSP: the bones and vertexes of skeletal models (.mds) with SSE2, for
tr_animation.c of both renderers. The 32-bit build has x87 maths otherwise,
with which moving a vertex took ten times as long. Used where the processor has
SSE2 (mdsSSE2); tr_animation.c has the same in plain C.

The results are the same but for the last bits of the floats.
*/

// clang doesn't know the pragmas below: with it only where all of the build has SSE2
#if defined( __GNUC__ ) && ( defined( __i386__ ) || defined( __x86_64__ ) ) && ( !defined( __clang__ ) || defined( __SSE2__ ) )
#define MDS_SSE2

#ifdef __i386__
// for the rest of this file, and before the header, whose functions can only be
// inlined where the same holds: nothing may include that one before this file
// does (the build stops then)
#pragma GCC push_options
#pragma GCC target( "sse2,fpmath=sse" )
// the stack aligned, as it needn't be where a 32-bit program calls this. It also
// makes the compiler keep to the usual way of passing floats, which the callers,
// without SSE2, need
#define MDS_SSE2_FUNC static __attribute__(( force_align_arg_pointer, noinline ))
#else
#define MDS_SSE2_FUNC static
#endif
#define MDS_SSE2_INLINE static __inline __attribute__(( always_inline ))

#include <emmintrin.h>

/*
==============
MDS_SinCos

The sines and cosines of four angles, in 65536ths of a circle. Any angle
within +-65536 * 4 (those here are within +-65536 * 1.5).
==============
*/
MDS_SSE2_INLINE void MDS_SinCos( __m128 angles, __m128 *sines, __m128 *cosines ) {
	// the quarter circle that is nearest, and the rest in radians, +-pi/4
	const __m128i quarter = _mm_cvtps_epi32( _mm_mul_ps( angles, _mm_set1_ps( 1.0f / 16384 ) ) );
	const __m128 x = _mm_mul_ps( _mm_sub_ps( angles, _mm_mul_ps( _mm_cvtepi32_ps( quarter ), _mm_set1_ps( 16384.0f ) ) ), _mm_set1_ps( M_PI / 32768 ) );
	const __m128 xx = _mm_mul_ps( x, x );
	// Taylor's series, good to the last bit or two of a float up to pi/4
	const __m128 s = _mm_mul_ps( x, _mm_add_ps( _mm_set1_ps( 1.0f ), _mm_mul_ps( xx, _mm_add_ps( _mm_set1_ps( -1.0f / 6 ), _mm_mul_ps( xx,
			_mm_add_ps( _mm_set1_ps( 1.0f / 120 ), _mm_mul_ps( xx, _mm_set1_ps( -1.0f / 5040 ) ) ) ) ) ) ) );
	const __m128 c = _mm_add_ps( _mm_set1_ps( 1.0f ), _mm_mul_ps( xx, _mm_add_ps( _mm_set1_ps( -1.0f / 2 ), _mm_mul_ps( xx, _mm_add_ps( _mm_set1_ps( 1.0f / 24 ),
			_mm_mul_ps( xx, _mm_add_ps( _mm_set1_ps( -1.0f / 720 ), _mm_mul_ps( xx, _mm_set1_ps( 1.0f / 40320 ) ) ) ) ) ) ) ) );
	// an odd quarter swaps them; the sine is negative in 2 and 3, the cosine in 1 and 2
	const __m128 swap = _mm_castsi128_ps( _mm_cmpeq_epi32( _mm_and_si128( quarter, _mm_set1_epi32( 1 ) ), _mm_set1_epi32( 1 ) ) );
	const __m128 negS = _mm_castsi128_ps( _mm_slli_epi32( _mm_and_si128( quarter, _mm_set1_epi32( 2 ) ), 30 ) );
	const __m128 negC = _mm_castsi128_ps( _mm_slli_epi32( _mm_and_si128( _mm_add_epi32( quarter, _mm_set1_epi32( 1 ) ), _mm_set1_epi32( 2 ) ), 30 ) );

	*sines = _mm_xor_ps( _mm_or_ps( _mm_and_ps( swap, c ), _mm_andnot_ps( swap, s ) ), negS );
	*cosines = _mm_xor_ps( _mm_or_ps( _mm_and_ps( swap, s ), _mm_andnot_ps( swap, c ) ), negC );
}

// angles as 4 ints: pitch, yaw, roll, and one to ignore; or pitch and yaw of two
#define MDS_ANGLES( b )             _mm_srai_epi32( _mm_unpacklo_epi16( _mm_setzero_si128(), _mm_loadl_epi64( (const __m128i *)( b )->angles ) ), 16 )
#define MDS_OFFSET_ANGLES( b, b2 )  _mm_setr_epi32( ( b )->ofsAngles[0], ( b )->ofsAngles[1], ( b2 )->ofsAngles[0], ( b2 )->ofsAngles[1] )

// the shorter way round from one to the other: -32768 < a - b <= 32768
MDS_SSE2_INLINE __m128i MDS_AngleDiff( __m128i a, __m128i b ) {
	const __m128i half = _mm_set1_epi32( 32768 );

	return _mm_sub_epi32( half, _mm_and_si128( _mm_sub_epi32( half, _mm_sub_epi32( a, b ) ), _mm_set1_epi32( 65535 ) ) );
}

// a bone's angles between the frames
MDS_SSE2_INLINE __m128 MDS_LerpAngles( const mdsBoneFrameCompressed_t *b, const mdsBoneFrameCompressed_t *old, float backlerp ) {
	const __m128i angles = MDS_ANGLES( b );

	return _mm_sub_ps( _mm_cvtepi32_ps( angles ), _mm_mul_ps( _mm_cvtepi32_ps( MDS_AngleDiff( angles, MDS_ANGLES( old ) ) ), _mm_set1_ps( backlerp ) ) );
}

MDS_SSE2_INLINE void MDS_LerpDir( const float *from, const float *to, float frac, float *out ) {
	const float x = from[0] + frac * ( to[0] - from[0] ), y = from[1] + frac * ( to[1] - from[1] ), z = from[2] + frac * ( to[2] - from[2] );
	const float sq = x * x + y * y + z * z;
	const float scale = sq > 0 ? 1.0f / _mm_cvtss_f32( _mm_sqrt_ss( _mm_set_ss( sq ) ) ) : 0;

	out[0] = x * scale;
	out[1] = y * scale;
	out[2] = z * scale;
}

// which way the bone is from its parent, between the frames
MDS_SSE2_INLINE void MDS_OffsetDir( const mdsBoneFrameCompressed_t *b, const mdsBoneFrameCompressed_t *old, float frontlerp, float *dir ) {
	__m128 sines, cosines;
	float s[4], c[4], d[2][3];
	int i;

	MDS_SinCos( _mm_cvtepi32_ps( MDS_OFFSET_ANGLES( b, old ) ), &sines, &cosines );
	_mm_storeu_ps( s, sines );
	_mm_storeu_ps( c, cosines );
	for ( i = 0; i < 2; i++ ) {
		d[i][0] = c[i * 2] * c[i * 2 + 1];
		d[i][1] = c[i * 2] * s[i * 2 + 1];
		d[i][2] = -s[i * 2];
	}
	MDS_LerpDir( d[1], d[0], frontlerp, dir );
}

/*
==============
MDS_CalcBone

As R_CalcBoneLerp: legs and torso are the bone in the new and the old frame of
each, parentOffset is NULL for a bone that hangs on none (its place is then the
caller's)
==============
*/
MDS_SSE2_FUNC void MDS_CalcBone( const mdsBoneInfo_t *info, const mdsBoneFrameCompressed_t *legs, const mdsBoneFrameCompressed_t *oldLegs, float legsBacklerp,
		const mdsBoneFrameCompressed_t *torso, const mdsBoneFrameCompressed_t *oldTorso, float torsoBack, const float *parentOffset, mdsBoneFrame_t *out ) {
	const float weight = info->torsoWeight;
	__m128 angles, sines, cosines;
	float s[4], c[4], d[3], d2[3];

	// the angles, between the frames and, in the back, between legs and torso
	if ( weight == 1.0f ) {
		angles = MDS_LerpAngles( torso, oldTorso, torsoBack );
	} else {
		angles = MDS_LerpAngles( legs, oldLegs, legsBacklerp );
		if ( weight ) {
			const __m128 half = _mm_set1_ps( 32768 ), full = _mm_set1_ps( 65536 );
			__m128 diff = _mm_sub_ps( MDS_LerpAngles( torso, oldTorso, torsoBack ), angles );

			// the shorter way; they are less than two circles apart
			diff = _mm_sub_ps( diff, _mm_and_ps( _mm_cmpgt_ps( diff, half ), full ) );
			diff = _mm_sub_ps( diff, _mm_and_ps( _mm_cmpgt_ps( diff, half ), full ) );
			diff = _mm_add_ps( diff, _mm_and_ps( _mm_cmplt_ps( diff, _mm_sub_ps( _mm_setzero_ps(), half ) ), full ) );
			diff = _mm_add_ps( diff, _mm_and_ps( _mm_cmplt_ps( diff, _mm_sub_ps( _mm_setzero_ps(), half ) ), full ) );
			angles = _mm_add_ps( angles, _mm_mul_ps( diff, _mm_set1_ps( weight ) ) );
		}
	}

	// AnglesToAxis
	MDS_SinCos( angles, &sines, &cosines );
	_mm_storeu_ps( s, sines );
	_mm_storeu_ps( c, cosines );
#define SP s[PITCH]
#define SY s[YAW]
#define SR s[ROLL]
#define CP c[PITCH]
#define CY c[YAW]
#define CR c[ROLL]
	out->matrix[0][0] = CP * CY;
	out->matrix[0][1] = CP * SY;
	out->matrix[0][2] = -SP;
	out->matrix[1][0] = SR * SP * CY - CR * SY;
	out->matrix[1][1] = SR * SP * SY + CR * CY;
	out->matrix[1][2] = SR * CP;
	out->matrix[2][0] = CR * SP * CY + SR * SY;
	out->matrix[2][1] = CR * SP * SY - SR * CY;
	out->matrix[2][2] = CR * CP;
#undef SP
#undef SY
#undef SR
#undef CP
#undef CY
#undef CR

	if ( !parentOffset ) {
		return;
	}
	if ( weight == 1.0f ) {
		MDS_OffsetDir( torso, oldTorso, 1.0f - torsoBack, d );
	} else {
		MDS_OffsetDir( legs, oldLegs, 1.0f - legsBacklerp, d );
		if ( weight ) {
			MDS_OffsetDir( torso, oldTorso, 1.0f - torsoBack, d2 );
			MDS_LerpDir( d, d2, weight, d );
		}
	}
	out->translation[0] = parentOffset[0] + info->parentDist * d[0];
	out->translation[1] = parentOffset[1] + info->parentDist * d[1];
	out->translation[2] = parentOffset[2] + info->parentDist * d[2];
}

/*
==============
MDS_SkinVertexes

Moves count vertexes with their bones, boneRefs being all that they have.
Writes 4 floats for each to xyz and, unless it is NULL, to normals: 4 shorts
where they are packed, else 4 floats. The texture coordinates go to every
texCoordStep-th pair of floats at texCoords.
==============
*/
MDS_SSE2_FUNC void MDS_SkinVertexes( const mdsVertex_t *v, int count, const mdsBoneFrame_t *boneFrames, const int *boneRefs, int numBoneRefs,
		float *xyz, void *normals, qboolean packed, float *texCoords, int texCoordStep ) {
	// the bones by columns
	static __m128 columns[MDS_MAX_BONES][4];
	int i, j;

	for ( i = 0; i < numBoneRefs; i++ ) {
		const mdsBoneFrame_t *b = &boneFrames[boneRefs[i]];
		__m128 *col = columns[boneRefs[i]];

		if ( boneRefs[i] < 0 || boneRefs[i] >= MDS_MAX_BONES ) {
			continue;
		}
		for ( j = 0; j < 3; j++ ) {
			col[j] = _mm_setr_ps( b->matrix[0][j], b->matrix[1][j], b->matrix[2][j], 0 );
		}
		col[3] = _mm_setr_ps( b->translation[0], b->translation[1], b->translation[2], 1 );
	}

	for ( i = 0; i < count; i++, xyz += 4, texCoords += 2 * texCoordStep ) {
		const mdsWeight_t *w = v->weights;
		__m128 sum = _mm_setzero_ps();

		for ( j = 0; j < v->numWeights; j++, w++ ) {
			const __m128 *col = columns[w->boneIndex];
			const __m128 at = _mm_add_ps( _mm_add_ps( _mm_mul_ps( col[0], _mm_set1_ps( w->offset[0] ) ), _mm_mul_ps( col[1], _mm_set1_ps( w->offset[1] ) ) ),
					_mm_add_ps( _mm_mul_ps( col[2], _mm_set1_ps( w->offset[2] ) ), col[3] ) );

			sum = _mm_add_ps( sum, _mm_mul_ps( at, _mm_set1_ps( w->boneWeight ) ) );
		}
		_mm_storeu_ps( xyz, sum );

		if ( normals ) {
			const __m128 *col = columns[v->weights[0].boneIndex];
			__m128 normal = _mm_add_ps( _mm_add_ps( _mm_mul_ps( col[0], _mm_set1_ps( v->normal[0] ) ), _mm_mul_ps( col[1], _mm_set1_ps( v->normal[1] ) ) ),
					_mm_mul_ps( col[2], _mm_set1_ps( v->normal[2] ) ) );

			if ( packed ) {
				// as R_VaoPackNormal
				__m128i n;

				normal = _mm_mul_ps( normal, _mm_set1_ps( 32767.0f ) );
				normal = _mm_add_ps( normal, _mm_or_ps( _mm_and_ps( normal, _mm_set1_ps( -0.0f ) ), _mm_set1_ps( 0.5f ) ) );
				n = _mm_cvttps_epi32( normal );
				_mm_storel_epi64( (__m128i *)( (short *)normals + i * 4 ), _mm_packs_epi32( n, n ) );
			} else {
				_mm_storeu_ps( (float *)normals + i * 4, normal );
			}
		}

		texCoords[0] = v->texCoords[0];
		texCoords[1] = v->texCoords[1];

		v = (const mdsVertex_t *)&v->weights[v->numWeights];
	}
}

#ifdef __i386__
#pragma GCC pop_options
#endif

#endif
