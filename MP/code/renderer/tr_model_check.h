/*
===========================================================================

Return to Castle Wolfenstein multiplayer GPL Source Code
Copyright (C) 1999-2010 id Software LLC, a ZeniMax Media company.

This file is part of the Return to Castle Wolfenstein multiplayer GPL Source Code (“RTCW MP Source Code”).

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

===========================================================================
*/

// WolfOSP: a model comes from any server's pack, and the loaders and the drawing
// code go by the offsets, counts and indexes in it. All of that is checked here,
// on the file as it was read (not swapped yet), before the loaders use it.
// Shared by both renderers (each one's tr_model.c includes it).
//
// The limits are those of memory only: what draws wrongly but safely is let through.

typedef struct {
	int start, end;
	qboolean written;           // the loader writes there
} modelPart_t;

typedef struct {
	byte *base;
	int size;                   // that can be used of it
	int numParts;
	modelPart_t parts[16];      // the model's, and the current surface's
} modelCheck_t;

/*
=================
R_ModelProduct

-1 if there is none, which is no count for R_ModelPart
=================
*/
static int R_ModelProduct( int a, int b ) {
	if ( a < 0 || b < 0 || ( b && a > INT_MAX / b ) ) {
		return -1;
	}
	return a * b;
}

/*
=================
R_ModelRange

Whether count things of a size are between from + ofs and limit
=================
*/
static qboolean R_ModelRange( int from, int ofs, int count, int size, int limit ) {
	if ( !count ) {
		return qtrue;           // then the offset may be anything
	}
	return count > 0 && ofs >= 0 && ofs <= limit - from && count <= ( limit - from - ofs ) / size;
}

/*
=================
R_ModelPart

The same, and remembers it. Something that is written must not lie in anything
else: that would change what was checked already
=================
*/
static qboolean R_ModelPart( modelCheck_t *check, int from, int ofs, int count, int size, int limit, qboolean written ) {
	modelPart_t *part;
	int i;

	if ( !R_ModelRange( from, ofs, count, size, limit ) ) {
		return qfalse;
	}
	if ( !count ) {
		return qtrue;
	}

	part = &check->parts[check->numParts];
	part->start = from + ofs;
	part->end = part->start + count * size;
	part->written = written;
	for ( i = 0 ; i < check->numParts ; i++ ) {
		if ( ( written || check->parts[i].written ) &&
			 part->start < check->parts[i].end && check->parts[i].start < part->end ) {
			return qfalse;
		}
	}
	check->numParts++;
	return qtrue;
}

/*
=================
R_ModelIndexes

Whether all of these numbers are ones of total things
=================
*/
static qboolean R_ModelIndexes( const int *in, int count, int total ) {
	int i, num;

	for ( i = 0 ; i < count ; i++ ) {
		num = LittleLong( in[i] );
		if ( num < 0 || num >= total ) {
			return qfalse;
		}
	}
	return qtrue;
}

/*
=================
R_ModelNames

Ends names that don't
=================
*/
static void R_ModelNames( byte *name, int count, int stride, int length ) {
	int i;

	for ( i = 0 ; i < count ; i++, name += stride ) {
		name[length - 1] = 0;
	}
}

/*
=================
R_ModelNextSurface

Where the surface at surf ends: the next one is there. The last one's offset to
it isn't used, and may be anything. 0 if it is bad
=================
*/
static int R_ModelNextSurface( const modelCheck_t *check, int surf, int headerSize, int ofsEnd, qboolean last ) {
	if ( last ) {
		return check->size;
	}
	if ( ofsEnd < headerSize || ofsEnd > check->size - surf ) {
		return 0;
	}
	return surf + ofsEnd;
}

/*
=================
R_BadModel
=================
*/
static int R_BadModel( const char *name ) {
	ri.Printf( PRINT_WARNING, "WARNING: model %s is damaged, not loaded\n", name );
	return 0;
}

/*
=================
R_CheckMD3

Returns the size of its data, or 0 if it can't be used
=================
*/
static int R_CheckMD3( void *buffer, int filesize, const char *name ) {
	modelCheck_t check;
	const md3Header_t *md3 = buffer;
	md3Surface_t *surf;
	int i, pos, end, numFrames, numVerts, numTriangles, numModelParts, numSurfaces;

	if ( filesize < sizeof( *md3 ) || LittleLong( md3->ofsEnd ) < (int)sizeof( *md3 ) ) {
		return R_BadModel( name );
	}
	memset( &check, 0, sizeof( check ) );
	check.base = buffer;
	check.size = MIN( LittleLong( md3->ofsEnd ), filesize );

	numFrames = LittleLong( md3->numFrames );
	numSurfaces = LittleLong( md3->numSurfaces );
	if ( numSurfaces < 0 ||
		 !R_ModelPart( &check, 0, 0, 1, sizeof( *md3 ), check.size, qtrue ) ||
		 !R_ModelPart( &check, 0, LittleLong( md3->ofsFrames ), numFrames, sizeof( md3Frame_t ), check.size, qtrue ) ||
		 !R_ModelPart( &check, 0, LittleLong( md3->ofsTags ), R_ModelProduct( LittleLong( md3->numTags ), numFrames ),
					   sizeof( md3Tag_t ), check.size, qtrue ) ) {
		return R_BadModel( name );
	}
	R_ModelNames( check.base + LittleLong( md3->ofsTags ), R_ModelProduct( LittleLong( md3->numTags ), numFrames ),
				  sizeof( md3Tag_t ), MAX_QPATH );
	numModelParts = check.numParts;

	pos = LittleLong( md3->ofsSurfaces );
	for ( i = 0 ; i < numSurfaces ; i++, pos = end ) {
		check.numParts = numModelParts;
		if ( !R_ModelPart( &check, 0, pos, 1, sizeof( *surf ), check.size, qtrue ) ) {
			return R_BadModel( name );
		}
		surf = (md3Surface_t *)( check.base + pos );
		end = R_ModelNextSurface( &check, pos, sizeof( *surf ), LittleLong( surf->ofsEnd ), i == numSurfaces - 1 );
		numVerts = LittleLong( surf->numVerts );
		numTriangles = LittleLong( surf->numTriangles );
		if ( !end ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsShaders ), LittleLong( surf->numShaders ), sizeof( md3Shader_t ), end, qtrue ) ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsTriangles ), numTriangles, sizeof( md3Triangle_t ), end, qfalse ) ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsSt ), numVerts, sizeof( md3St_t ), end, qfalse ) ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsXyzNormals ), R_ModelProduct( numVerts, numFrames ),
						   sizeof( md3XyzNormal_t ), end, qfalse ) ) {
			return R_BadModel( name );
		}
		R_ModelNames( (byte *)surf->name, 1, 0, sizeof( surf->name ) );
		R_ModelNames( (byte *)surf + LittleLong( surf->ofsShaders ), LittleLong( surf->numShaders ), sizeof( md3Shader_t ), MAX_QPATH );
		if ( !R_ModelIndexes( (int *)( (byte *)surf + LittleLong( surf->ofsTriangles ) ), numTriangles * 3, numVerts ) ) {
			return R_BadModel( name );
		}
	}

	return check.size;
}

/*
=================
R_CheckMDC

Returns the size of its data, or 0 if it can't be used
=================
*/
static int R_CheckMDC( void *buffer, int filesize, const char *name ) {
	modelCheck_t check;
	const mdcHeader_t *mdc = buffer;
	mdcSurface_t *surf;
	const short *baseFrames, *compFrames;
	int i, j, pos, end, numFrames, numVerts, numTriangles, numBaseFrames, numCompFrames, numModelParts, numSurfaces;

	if ( filesize < sizeof( *mdc ) || LittleLong( mdc->ofsEnd ) < (int)sizeof( *mdc ) ) {
		return R_BadModel( name );
	}
	memset( &check, 0, sizeof( check ) );
	check.base = buffer;
	check.size = MIN( LittleLong( mdc->ofsEnd ), filesize );

	numFrames = LittleLong( mdc->numFrames );
	numSurfaces = LittleLong( mdc->numSurfaces );
	if ( numSurfaces < 0 ||
		 !R_ModelPart( &check, 0, 0, 1, sizeof( *mdc ), check.size, qtrue ) ||
		 !R_ModelPart( &check, 0, LittleLong( mdc->ofsFrames ), numFrames, sizeof( md3Frame_t ), check.size, qtrue ) ||
		 !R_ModelPart( &check, 0, LittleLong( mdc->ofsTagNames ), LittleLong( mdc->numTags ), sizeof( mdcTagName_t ), check.size, qtrue ) ||
		 !R_ModelPart( &check, 0, LittleLong( mdc->ofsTags ), R_ModelProduct( LittleLong( mdc->numTags ), numFrames ),
					   sizeof( mdcTag_t ), check.size, qfalse ) ) {
		return R_BadModel( name );
	}
	R_ModelNames( check.base + LittleLong( mdc->ofsTagNames ), LittleLong( mdc->numTags ), sizeof( mdcTagName_t ), MAX_QPATH );
	numModelParts = check.numParts;

	pos = LittleLong( mdc->ofsSurfaces );
	for ( i = 0 ; i < numSurfaces ; i++, pos = end ) {
		check.numParts = numModelParts;
		if ( !R_ModelPart( &check, 0, pos, 1, sizeof( *surf ), check.size, qtrue ) ) {
			return R_BadModel( name );
		}
		surf = (mdcSurface_t *)( check.base + pos );
		end = R_ModelNextSurface( &check, pos, sizeof( *surf ), LittleLong( surf->ofsEnd ), i == numSurfaces - 1 );
		numVerts = LittleLong( surf->numVerts );
		numTriangles = LittleLong( surf->numTriangles );
		numBaseFrames = LittleLong( surf->numBaseFrames );
		numCompFrames = LittleLong( surf->numCompFrames );
		if ( !end ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsShaders ), LittleLong( surf->numShaders ), sizeof( md3Shader_t ), end, qtrue ) ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsTriangles ), numTriangles, sizeof( md3Triangle_t ), end, qfalse ) ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsSt ), numVerts, sizeof( md3St_t ), end, qfalse ) ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsXyzNormals ), R_ModelProduct( numVerts, numBaseFrames ),
						   sizeof( md3XyzNormal_t ), end, qfalse ) ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsXyzCompressed ), R_ModelProduct( numVerts, numCompFrames ),
						   sizeof( mdcXyzCompressed_t ), end, qfalse ) ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsFrameBaseFrames ), numFrames, sizeof( short ), end, qfalse ) ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsFrameCompFrames ), numFrames, sizeof( short ), end, qfalse ) ) {
			return R_BadModel( name );
		}
		R_ModelNames( (byte *)surf->name, 1, 0, sizeof( surf->name ) );
		R_ModelNames( (byte *)surf + LittleLong( surf->ofsShaders ), LittleLong( surf->numShaders ), sizeof( md3Shader_t ), MAX_QPATH );
		if ( !R_ModelIndexes( (int *)( (byte *)surf + LittleLong( surf->ofsTriangles ) ), numTriangles * 3, numVerts ) ) {
			return R_BadModel( name );
		}

		// a frame without a compressed one has -1 there
		baseFrames = (short *)( (byte *)surf + LittleLong( surf->ofsFrameBaseFrames ) );
		compFrames = (short *)( (byte *)surf + LittleLong( surf->ofsFrameCompFrames ) );
		for ( j = 0 ; j < numFrames ; j++ ) {
			if ( LittleShort( baseFrames[j] ) < 0 || LittleShort( baseFrames[j] ) >= numBaseFrames ||
				 ( numCompFrames && LittleShort( compFrames[j] ) >= numCompFrames ) ) {
				return R_BadModel( name );
			}
		}
	}

	return check.size;
}

/*
=================
R_CheckMDSBones

Whether every bone's parent, and its parent and so on, ends at one that has none
=================
*/
static qboolean R_CheckMDSBones( const mdsBoneInfo_t *bones, int numBones ) {
	int i, j, bone;

	for ( i = 0 ; i < numBones ; i++ ) {
		for ( j = 0, bone = i ; bone >= 0 ; j++ ) {
			if ( bone >= numBones || j >= numBones ) {
				return qfalse;
			}
			bone = LittleLong( bones[bone].parent );
		}
	}
	return qtrue;
}

/*
=================
R_CheckMDS

Returns the size of its data, or 0 if it can't be used
=================
*/
static int R_CheckMDS( void *buffer, int filesize, const char *name ) {
	modelCheck_t check;
	const mdsHeader_t *mds = buffer;
	mdsSurface_t *surf;
	const mdsTag_t *tag;
	const mdsVertex_t *v;
	int *collapse;
	int i, j, k, pos, end, vert, numBones, numVerts, numTriangles, numWeights, numModelParts, numSurfaces;

	if ( filesize < sizeof( *mds ) || LittleLong( mds->ofsEnd ) < (int)sizeof( *mds ) ) {
		return R_BadModel( name );
	}
	memset( &check, 0, sizeof( check ) );
	check.base = buffer;
	check.size = MIN( LittleLong( mds->ofsEnd ), filesize );

	numBones = LittleLong( mds->numBones );
	numSurfaces = LittleLong( mds->numSurfaces );
	if ( numSurfaces < 0 || numBones < 0 || numBones > MDS_MAX_BONES ||
		 !R_ModelPart( &check, 0, 0, 1, sizeof( *mds ), check.size, qtrue ) ||
		 !R_ModelPart( &check, 0, LittleLong( mds->ofsFrames ), LittleLong( mds->numFrames ),
					   sizeof( mdsFrame_t ) + ( numBones - 1 ) * sizeof( mdsBoneFrameCompressed_t ), check.size, qfalse ) ||
		 !R_ModelPart( &check, 0, LittleLong( mds->ofsBones ), numBones, sizeof( mdsBoneInfo_t ), check.size, qfalse ) ||
		 !R_ModelPart( &check, 0, LittleLong( mds->ofsTags ), LittleLong( mds->numTags ), sizeof( mdsTag_t ), check.size, qtrue ) ||
		 !R_CheckMDSBones( (mdsBoneInfo_t *)( check.base + LittleLong( mds->ofsBones ) ), numBones ) ) {
		return R_BadModel( name );
	}
	R_ModelNames( check.base + LittleLong( mds->ofsTags ), LittleLong( mds->numTags ), sizeof( mdsTag_t ), MAX_QPATH );
	tag = (mdsTag_t *)( check.base + LittleLong( mds->ofsTags ) );
	for ( i = 0 ; i < LittleLong( mds->numTags ) ; i++, tag++ ) {
		if ( !R_ModelIndexes( &tag->boneIndex, 1, numBones ) ) {
			return R_BadModel( name );
		}
	}
	numModelParts = check.numParts;

	pos = LittleLong( mds->ofsSurfaces );
	for ( i = 0 ; i < numSurfaces ; i++, pos = end ) {
		check.numParts = numModelParts;
		if ( !R_ModelPart( &check, 0, pos, 1, sizeof( *surf ), check.size, qtrue ) ) {
			return R_BadModel( name );
		}
		surf = (mdsSurface_t *)( check.base + pos );
		end = R_ModelNextSurface( &check, pos, sizeof( *surf ), LittleLong( surf->ofsEnd ), i == numSurfaces - 1 );
		numVerts = LittleLong( surf->numVerts );
		numTriangles = LittleLong( surf->numTriangles );
		if ( !end || numVerts < 0 ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsTriangles ), numTriangles, sizeof( mdsTriangle_t ), end, qfalse ) ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsCollapseMap ), numVerts, sizeof( int ), end, qtrue ) ||
			 !R_ModelPart( &check, pos, LittleLong( surf->ofsBoneReferences ), LittleLong( surf->numBoneReferences ), sizeof( int ), end, qfalse ) ) {
			return R_BadModel( name );
		}

		// the vertexes are as long as they have weights. The first weight is used in any case
		vert = LittleLong( surf->ofsVerts );
		for ( j = 0 ; j < numVerts ; j++ ) {
			if ( !R_ModelRange( pos, vert, 1, sizeof( *v ), end ) ) {
				return R_BadModel( name );
			}
			v = (mdsVertex_t *)( check.base + pos + vert );
			numWeights = LittleLong( v->numWeights );
			if ( numWeights < 1 || !R_ModelRange( pos, vert + offsetof( mdsVertex_t, weights ), numWeights, sizeof( mdsWeight_t ), end ) ) {
				return R_BadModel( name );
			}
			for ( k = 0 ; k < numWeights ; k++ ) {
				if ( !R_ModelIndexes( &v->weights[k].boneIndex, 1, numBones ) ) {
					return R_BadModel( name );
				}
			}
			vert += offsetof( mdsVertex_t, weights ) + numWeights * sizeof( mdsWeight_t );
		}
		if ( !R_ModelPart( &check, pos, LittleLong( surf->ofsVerts ), numVerts ? vert - LittleLong( surf->ofsVerts ) : 0, 1, end, qfalse ) ) {
			return R_BadModel( name );
		}

		R_ModelNames( (byte *)surf->name, 1, 0, sizeof( surf->name ) );
		R_ModelNames( (byte *)surf->shader, 1, 0, sizeof( surf->shader ) );
		if ( !R_ModelIndexes( (int *)( (byte *)surf + LittleLong( surf->ofsTriangles ) ), numTriangles * 3, numVerts ) ||
			 !R_ModelIndexes( (int *)( (byte *)surf + LittleLong( surf->ofsBoneReferences ) ), LittleLong( surf->numBoneReferences ), numBones ) ) {
			return R_BadModel( name );
		}

		// a vertex collapses into one before it, until it is one of those that are drawn
		collapse = (int *)( (byte *)surf + LittleLong( surf->ofsCollapseMap ) );
		for ( j = 0 ; j < numVerts ; j++ ) {
			if ( !R_ModelIndexes( &collapse[j], 1, j ) ) {
				collapse[j] = LittleLong( j ? j - 1 : 0 );
			}
		}
	}

	return check.size;
}

/*
=================
R_CheckMDR

The loader copies this one part by part, and doesn't write to the file's data.
Returns the size of its data, or 0 if it can't be used
=================
*/
static int R_CheckMDR( const void *buffer, int filesize, const char *name ) {
	modelCheck_t check;
	const mdrHeader_t *mdr = buffer;
	const mdrLOD_t *lod;
	const mdrSurface_t *surf;
	const mdrVertex_t *v;
	const mdrTag_t *tag;
	int i, j, k, l, pos, end, surfPos, surfEnd, vert, frameSize, outSize, ofsFrames;
	int numBones, numFrames, numLODs, numSurfaces, numVerts, numWeights;

	if ( filesize < sizeof( *mdr ) || LittleLong( mdr->ofsEnd ) < (int)sizeof( *mdr ) || LittleLong( mdr->ofsEnd ) > filesize ) {
		return R_BadModel( name );
	}
	memset( &check, 0, sizeof( check ) );
	check.base = (byte *)buffer;
	check.size = LittleLong( mdr->ofsEnd );

	numBones = LittleLong( mdr->numBones );
	numFrames = LittleLong( mdr->numFrames );
	numLODs = LittleLong( mdr->numLODs );
	ofsFrames = LittleLong( mdr->ofsFrames );
	if ( numBones < 0 || numBones > MDR_MAX_BONES || numFrames < 1 || numLODs < 1 || ofsFrames == INT_MIN ) {
		return R_BadModel( name );
	}
	if ( ofsFrames < 0 ) {
		// compressed. The loader makes them this much bigger
		frameSize = offsetof( mdrCompFrame_t, bones ) + numBones * sizeof( mdrCompBone_t );
		outSize = R_ModelProduct( numFrames, sizeof( ( (mdrFrame_t *)0 )->name ) + numBones * ( sizeof( mdrBone_t ) - sizeof( mdrCompBone_t ) ) );
		ofsFrames = -ofsFrames;
	} else {
		frameSize = offsetof( mdrFrame_t, bones ) + numBones * sizeof( mdrBone_t );
		outSize = 0;
	}
	if ( outSize < 0 || outSize > INT_MAX - check.size ||
		 !R_ModelRange( 0, ofsFrames, numFrames, frameSize, check.size ) ||
		 !R_ModelRange( 0, LittleLong( mdr->ofsTags ), LittleLong( mdr->numTags ), sizeof( mdrTag_t ), check.size ) ) {
		return R_BadModel( name );
	}
	tag = (mdrTag_t *)( check.base + LittleLong( mdr->ofsTags ) );
	for ( i = 0 ; i < LittleLong( mdr->numTags ) ; i++, tag++ ) {
		if ( !R_ModelIndexes( &tag->boneIndex, 1, numBones ) ) {
			return R_BadModel( name );
		}
	}

	pos = LittleLong( mdr->ofsLODs );
	for ( l = 0 ; l < numLODs ; l++, pos = end ) {
		if ( !R_ModelRange( 0, pos, 1, sizeof( *lod ), check.size ) ) {
			return R_BadModel( name );
		}
		lod = (mdrLOD_t *)( check.base + pos );
		end = R_ModelNextSurface( &check, pos, sizeof( *lod ), LittleLong( lod->ofsEnd ), l == numLODs - 1 );
		numSurfaces = LittleLong( lod->numSurfaces );
		if ( !end || numSurfaces < 0 || !R_ModelRange( pos, LittleLong( lod->ofsSurfaces ), numSurfaces, sizeof( *surf ), end ) ) {
			return R_BadModel( name );
		}

		surfPos = numSurfaces ? pos + LittleLong( lod->ofsSurfaces ) : 0;
		for ( i = 0 ; i < numSurfaces ; i++, surfPos = surfEnd ) {
			if ( !R_ModelRange( 0, surfPos, 1, sizeof( *surf ), end ) ) {
				return R_BadModel( name );
			}
			surf = (mdrSurface_t *)( check.base + surfPos );
			surfEnd = i == numSurfaces - 1 ? end :
					  R_ModelNextSurface( &check, surfPos, sizeof( *surf ), LittleLong( surf->ofsEnd ), qfalse );
			numVerts = LittleLong( surf->numVerts );
			if ( !surfEnd || surfEnd > end || numVerts < 0 ||
				 !R_ModelRange( surfPos, LittleLong( surf->ofsTriangles ), LittleLong( surf->numTriangles ), sizeof( mdrTriangle_t ), surfEnd ) ||
				 !R_ModelIndexes( (int *)( (byte *)surf + LittleLong( surf->ofsTriangles ) ), LittleLong( surf->numTriangles ) * 3, numVerts ) ) {
				return R_BadModel( name );
			}

			// the vertexes are as long as they have weights
			vert = LittleLong( surf->ofsVerts );
			for ( j = 0 ; j < numVerts ; j++ ) {
				if ( !R_ModelRange( surfPos, vert, 1, offsetof( mdrVertex_t, weights ), surfEnd ) ) {
					return R_BadModel( name );
				}
				v = (mdrVertex_t *)( check.base + surfPos + vert );
				numWeights = LittleLong( v->numWeights );
				if ( !R_ModelRange( surfPos, vert + offsetof( mdrVertex_t, weights ), numWeights, sizeof( mdrWeight_t ), surfEnd ) ) {
					return R_BadModel( name );
				}
				for ( k = 0 ; k < numWeights ; k++ ) {
					if ( !R_ModelIndexes( &v->weights[k].boneIndex, 1, numBones ) ) {
						return R_BadModel( name );
					}
				}
				vert += offsetof( mdrVertex_t, weights ) + numWeights * sizeof( mdrWeight_t );
			}
		}
	}

	return check.size;
}
