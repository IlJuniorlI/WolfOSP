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

// WolfOSP: a map comes from any server's pack, and the loaders index with what
// it says. All of that is checked here, once, before anything is loaded.
// Shared by both renderers (each one's tr_bsp.c includes it).

// deeper than any map's tree: the walks through it are recursive
#define MAX_NODE_DEPTH  1024

/*
=================
R_BadMap
=================
*/
static void QDECL R_BadMap( const char *name, const char *what ) {
	ri.Error( ERR_DROP, "RE_LoadWorldMap: %s is damaged (%s)", name, what );
}

/*
=================
R_RangeInLump

count things from the one at first on, of total. A first that isn't used may be anything
=================
*/
static qboolean R_RangeInLump( int first, int count, int total ) {
	return count == 0 || ( count > 0 && first >= 0 && first <= total && count <= total - first );
}

/*
=================
R_CheckNodes

Every way down from the first node ends in a leaf
=================
*/
static void R_CheckNodes( const char *name, const dnode_t *nodes, int numNodes, int numLeafs, int numPlanes ) {
	int stack[MAX_NODE_DEPTH + 1], depths[MAX_NODE_DEPTH + 1];
	int i, j, child, num, depth, numStack, visited;

	for ( i = 0 ; i < numNodes ; i++ ) {
		num = LittleLong( nodes[i].planeNum );
		if ( num < 0 || num >= numPlanes ) {
			R_BadMap( name, "node plane" );
		}
		for ( j = 0 ; j < 2 ; j++ ) {
			child = LittleLong( nodes[i].children[j] );
			if ( child >= 0 ? child >= numNodes : -1 - child >= numLeafs ) {
				R_BadMap( name, "node child" );
			}
		}
	}

	if ( !numNodes ) {
		return;
	}

	stack[0] = 0;
	depths[0] = 1;
	numStack = 1;
	visited = 0;
	while ( numStack ) {
		numStack--;
		num = stack[numStack];
		depth = depths[numStack];

		// more than there are: some are met again and again
		if ( ++visited > numNodes || depth > MAX_NODE_DEPTH ) {
			R_BadMap( name, "node tree" );
		}

		// (never more waiting than one for each level, and the last one's two)
		for ( j = 0 ; j < 2 ; j++ ) {
			child = LittleLong( nodes[num].children[j] );
			if ( child >= 0 ) {
				stack[numStack] = child;
				depths[numStack] = depth + 1;
				numStack++;
			}
		}
	}
}

/*
=================
R_CheckSurfaces
=================
*/
static void R_CheckSurfaces( const char *name, const dheader_t *header, byte *base ) {
	dsurface_t *surf = (void *)( base + header->lumps[LUMP_SURFACES].fileofs );
	const dshader_t *shaders = (const void *)( base + header->lumps[LUMP_SHADERS].fileofs );
	const int *indexes = (const void *)( base + header->lumps[LUMP_DRAWINDEXES].fileofs );
	int numSurfaces = header->lumps[LUMP_SURFACES].filelen / sizeof( dsurface_t );
	int numShaders = header->lumps[LUMP_SHADERS].filelen / sizeof( dshader_t );
	int numVerts = header->lumps[LUMP_DRAWVERTS].filelen / sizeof( drawVert_t );
	int numIndexes = header->lumps[LUMP_DRAWINDEXES].filelen / sizeof( int );
	int numFogs = header->lumps[LUMP_FOGS].filelen / sizeof( dfog_t );
	int i, j, num, type, width, height, firstVert, surfVerts, firstIndex, surfIndexes;

	for ( i = 0 ; i < numSurfaces ; i++, surf++ ) {
		num = LittleLong( surf->shaderNum );
		if ( num < 0 || num >= numShaders ) {
			R_BadMap( name, "surface shader" );
		}

		type = LittleLong( surf->surfaceType );
		firstVert = LittleLong( surf->firstVert );

		// no fog, rather than a damaged map: flares have fog 0 in most of
		// RtCW's own maps, which have none
		if ( LittleLong( surf->fogNum ) < -1 || LittleLong( surf->fogNum ) >= numFogs ) {
			surf->fogNum = LittleLong( -1 );
		}

		if ( type == MST_PATCH ) {
			if ( LittleLong( shaders[num].surfaceFlags ) & SURF_NODRAW ) {
				continue;   // the loaders look no further either
			}
			width = LittleLong( surf->patchWidth );
			height = LittleLong( surf->patchHeight );
			// (the clip map doesn't load with one of less than 3, or an even number, either)
			if ( width < 3 || !( width & 1 ) || width > MAX_GRID_SIZE || height < 3 || !( height & 1 ) || height > MAX_GRID_SIZE ||
				 width * height > MAX_PATCH_SIZE * MAX_PATCH_SIZE ) {
				R_BadMap( name, "patch size" );
			}
			if ( !R_RangeInLump( firstVert, width * height, numVerts ) ) {
				R_BadMap( name, "patch vertexes" );
			}
		} else if ( type == MST_PLANAR || type == MST_TRIANGLE_SOUP ) {
			surfVerts = LittleLong( surf->numVerts );
			if ( !R_RangeInLump( firstVert, surfVerts, numVerts ) ) {
				R_BadMap( name, "surface vertexes" );
			}
			firstIndex = LittleLong( surf->firstIndex );
			surfIndexes = LittleLong( surf->numIndexes );
			if ( !R_RangeInLump( firstIndex, surfIndexes, numIndexes ) ) {
				R_BadMap( name, "surface indexes" );
			}
			for ( j = 0 ; j < surfIndexes ; j++ ) {
				num = LittleLong( indexes[firstIndex + j] );
				if ( num < 0 || num >= surfVerts ) {
					R_BadMap( name, "surface index" );
				}
			}
		}
	}
}

/*
=================
R_CheckFogs
=================
*/
static void R_CheckFogs( const char *name, const dheader_t *header, byte *base, int numPlanes ) {
	dfog_t *fog = (void *)( base + header->lumps[LUMP_FOGS].fileofs );
	const dbrush_t *brushes = (const void *)( base + header->lumps[LUMP_BRUSHES].fileofs );
	const dbrushside_t *sides = (const void *)( base + header->lumps[LUMP_BRUSHSIDES].fileofs );
	int numFogs = header->lumps[LUMP_FOGS].filelen / sizeof( dfog_t );
	int numBrushes = header->lumps[LUMP_BRUSHES].filelen / sizeof( dbrush_t );
	int numSides = header->lumps[LUMP_BRUSHSIDES].filelen / sizeof( dbrushside_t );
	int i, j, num, firstSide, visibleSide;

	for ( i = 0 ; i < numFogs ; i++, fog++ ) {
		num = LittleLong( fog->brushNum );
		if ( num < 0 || num >= numBrushes ) {
			R_BadMap( name, "fog brush" );
		}

		// the six sides of its box, and the visible one
		firstSide = LittleLong( brushes[num].firstSide );
		visibleSide = LittleLong( fog->visibleSide );
		if ( !R_RangeInLump( firstSide, 6, numSides ) ||
			 ( visibleSide != -1 && ( visibleSide < 0 || visibleSide >= numSides - firstSide ) ) ) {
			R_BadMap( name, "fog brush side" );
		}
		for ( j = 0 ; j < 7 ; j++ ) {
			if ( j == 6 && visibleSide == -1 ) {
				break;
			}
			num = LittleLong( sides[firstSide + ( j == 6 ? visibleSide : j )].planeNum );
			if ( num < 0 || num >= numPlanes ) {
				R_BadMap( name, "fog plane" );
			}
		}
	}
}

/*
=================
R_CheckWorldMap

The header has been swapped
=================
*/
static void R_CheckWorldMap( const char *name, dheader_t *header, int length ) {
	byte *base = (byte *)header;
	const lump_t *l;
	const dleaf_t *leaf;
	const dmodel_t *model;
	const int *vis;
	dshader_t *shader;
	dfog_t *fog;
	int numPlanes, numLeafs, numMarks, numSurfaces, numClusters, clusterBytes;
	int i, count;

	for ( i = 0 ; i < HEADER_LUMPS ; i++ ) {
		l = &header->lumps[i];
		if ( !R_RangeInLump( l->fileofs, l->filelen, length ) ) {
			R_BadMap( name, "lump outside the file" );
		}
		// where an empty one is doesn't matter, but pointers are made from it
		if ( !l->filelen ) {
			header->lumps[i].fileofs = 0;
		}
	}

	// end the names. Before all else: in a damaged file, that may be anywhere
	shader = (void *)( base + header->lumps[LUMP_SHADERS].fileofs );
	count = header->lumps[LUMP_SHADERS].filelen / sizeof( *shader );
	for ( i = 0 ; i < count ; i++ ) {
		shader[i].shader[sizeof( shader->shader ) - 1] = 0;
	}
	fog = (void *)( base + header->lumps[LUMP_FOGS].fileofs );
	count = header->lumps[LUMP_FOGS].filelen / sizeof( *fog );
	for ( i = 0 ; i < count ; i++ ) {
		fog[i].shader[sizeof( fog->shader ) - 1] = 0;
	}

	numPlanes = header->lumps[LUMP_PLANES].filelen / sizeof( dplane_t );
	numLeafs = header->lumps[LUMP_LEAFS].filelen / sizeof( dleaf_t );
	numMarks = header->lumps[LUMP_LEAFSURFACES].filelen / sizeof( int );
	numSurfaces = header->lumps[LUMP_SURFACES].filelen / sizeof( dsurface_t );

	R_CheckSurfaces( name, header, base );
	R_CheckFogs( name, header, base, numPlanes );

	if ( !numLeafs ) {
		R_BadMap( name, "no leafs" );
	}
	R_CheckNodes( name, (void *)( base + header->lumps[LUMP_NODES].fileofs ),
				  header->lumps[LUMP_NODES].filelen / sizeof( dnode_t ), numLeafs, numPlanes );

	// (the surfaces the leafs name are checked by R_LoadMarksurfaces)
	leaf = (const void *)( base + header->lumps[LUMP_LEAFS].fileofs );
	for ( i = 0 ; i < numLeafs ; i++, leaf++ ) {
		if ( !R_RangeInLump( LittleLong( leaf->firstLeafSurface ), LittleLong( leaf->numLeafSurfaces ), numMarks ) ) {
			R_BadMap( name, "leaf surfaces" );
		}
		// a bit in areamask
		if ( LittleLong( leaf->area ) >= MAX_MAP_AREAS ) {
			R_BadMap( name, "leaf area" );
		}
		// each is one or more leafs. The highest one is the size of novis
		if ( LittleLong( leaf->cluster ) >= numLeafs ) {
			R_BadMap( name, "leaf cluster" );
		}
	}

	model = (const void *)( base + header->lumps[LUMP_MODELS].fileofs );
	count = header->lumps[LUMP_MODELS].filelen / sizeof( *model );
	if ( !count ) {
		R_BadMap( name, "no models" );
	}
	for ( i = 0 ; i < count ; i++, model++ ) {
		if ( !R_RangeInLump( LittleLong( model->firstSurface ), LittleLong( model->numSurfaces ), numSurfaces ) ) {
			R_BadMap( name, "model surfaces" );
		}
	}

	// a row of bits for each cluster
	l = &header->lumps[LUMP_VISIBILITY];
	if ( l->filelen ) {
		vis = (const void *)( base + l->fileofs );
		numClusters = l->filelen < 8 ? -1 : LittleLong( vis[0] );
		clusterBytes = l->filelen < 8 ? 0 : LittleLong( vis[1] );
		if ( numClusters < 0 || ( numClusters && ( clusterBytes < ( numClusters - 1 ) / 8 + 1 ||
												   clusterBytes > ( l->filelen - 8 ) / numClusters ) ) ) {
			R_BadMap( name, "visibility" );
		}
	}
}
