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
cl_texcache.c -- WolfOSP: the texture cache

The renderers keep here, in the "texcache" folder of fs_homepath, their
compressed textures, as the GL driver or the engine's encoder (cl_texenc.c)
made them: the blocks of every mipmap level. A later load of the same image
with the same settings, card and driver uploads them as they are, without
reading and decoding the image or compressing it again (the driver's
compression took 8 to 19 s of a first load with the HD texture packs).

A file holds one image: a header, the key the renderer made it under (the
image file's name, size and CRC-32, its pk3's checksum, the settings that
change its pixels, the format, the GL renderer and driver version), and the
renderer's data, with a CRC-32 of the key and the data. It is written under
a name of its own and then renamed, so a half-written file is never read; a
damaged file (by its sizes or CRC) is deleted, one that holds another key is
not used.

The files are written by a thread of their own, so the load goes on
meanwhile (the CRC and the write took 0.6 s of a first load with the HD
packs here, and creating files costs more on Windows); at most
TEXCACHE_MAX_QUEUED bytes wait for it, in memory from malloc. Of the
engine's the thread uses Sys_FOpen and Sys_Mkdir only: no zone memory, cvars
or printing.

r_textureCache 0 turns the cache off; r_textureCacheMB caps the folder (the
files used longest ago go first); texcache_clear empties it and texcache_info
says where it is and how full. It leaves TEXCACHE_KEEP_FREE bytes of the disk
free: what else is written there, the config first of all, needs room too.
*/

// stat, readdir and statvfs for large disks in the 32-bit build too
#define _FILE_OFFSET_BITS 64

#include "client.h"
#include "zlib.h"

#ifdef USE_LOCAL_HEADERS
#	include "SDL.h"
#else
#	include <SDL.h>
#endif

#include <limits.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef _WIN32
#	include <windows.h>
#	include <sys/utime.h>
#	include <io.h>
#else
#	include <utime.h>
#	include <dirent.h>
#	include <sys/statvfs.h>
#endif

#define TEXCACHE_DIR		"texcache"
#define TEXCACHE_EXT		".wtc"
#define TEXCACHE_MAGIC		0x31435457	// "WTC1"
#define TEXCACHE_VERSION	1
// a sanity limit for a file's header: a 4096x4096 image with all its levels is
// 22 MiB in one byte a pixel
#define TEXCACHE_MAX_DATA	( 128 << 20 )
// what may wait for the writer thread, the file it is writing included
#define TEXCACHE_MAX_QUEUED	( 32 << 20 )
#define TEXCACHE_KEEP_FREE	( 256 << 20 )
// a temporary file older than this is left over from a run that ended
// while writing it (younger ones may be another game's, writing now)
#define TEXCACHE_TEMP_AGE	600

typedef struct {
	int magic;
	int version;
	int keyLen;
	int dataLen;
	unsigned crc;		// of the key and the data
} texCacheHeader_t;

typedef struct {
	char name[24];		// 16 hex digits and the extension
	int size;
	int time;			// last used (the file's modification time)
} texCacheFile_t;

// the folder's files; in the C heap, as there may be too many for the zone
typedef struct {
	texCacheFile_t *files;
	int num, max;		// in FILES, which lacks some when there was no memory for more
	int count;			// all of them
} texCacheList_t;

static cvar_t *r_textureCache;
static cvar_t *r_textureCacheMB;

static long long tcTotal = -1;		// the size of the folder's files, about; -1: not counted yet
static long long tcFullAt;			// the cap the folder couldn't be brought under
static int tcTempCount;

// a file for the writer thread to write: the key, then the data
typedef struct texCacheJob_s {
	struct texCacheJob_s *next;
	char temp[MAX_OSPATH];		// written as this
	char path[MAX_OSPATH];		// then renamed to this
	char dir[MAX_OSPATH];		// made when the first open fails
	int keyLen, dataLen;
	byte bytes[1];
} texCacheJob_t;

static SDL_Thread *tcThread;
static SDL_mutex *tcLock;
static SDL_cond *tcWake;		// a job came, or the thread is to end
static SDL_cond *tcDone;		// a job was written
static texCacheJob_t *tcHead, *tcTail;
static int tcQueued;			// bytes waiting or being written
static qboolean tcQuit;
static qboolean tcNoThread;		// it couldn't be started: written at once
static qboolean tcFailed;		// a file couldn't be written
static qboolean tcDiskFull;		// as there was no room: no more are tried
static qboolean tcSaidFailed;

static const char *TC_Dir( void ) {
	static char dir[MAX_OSPATH];

	Com_sprintf( dir, sizeof( dir ), "%s%c%s", Cvar_VariableString( "fs_homepath" ), PATH_SEP, TEXCACHE_DIR );
	return dir;
}

static const char *TC_Path( const char *name ) {
	static char path[MAX_OSPATH];

	Com_sprintf( path, sizeof( path ), "%s%c%s", TC_Dir(), PATH_SEP, name );
	return path;
}

// the file name for KEY: an FNV-1a 64-bit hash of it, in hex (the file
// holds the whole key, and is used only for that key)
static void TC_Name( const byte *key, int keyLen, char *name, int size ) {
	unsigned long long h = 0xcbf29ce484222325ULL;
	int i;

	for ( i = 0; i < keyLen; i++ ) {
		h = ( h ^ key[i] ) * 0x100000001b3ULL;
	}
	Com_sprintf( name, size, "%08x%08x%s", (unsigned)( h >> 32 ), (unsigned)h, TEXCACHE_EXT );
}

// whether NAME ends in EXT
static qboolean TC_EndsIn( const char *name, const char *ext ) {
	size_t len = strlen( name ), extLen = strlen( ext );

	return len > extLen && !strcmp( name + len - extLen, ext );
}

// calls FN, with TO, for each file in the folder whose name ends in EXT,
// however many there are (Sys_ListFiles gives at most 4095). Files only, with
// that very ending (Windows also matches "*.wtc" with a long name's short one)
static void TC_EachFile( const char *ext, void ( *fn )( const char *name, int size, int time, void *to ), void *to ) {
#ifdef _WIN32
	struct _finddata_t found;
	intptr_t handle;

	handle = _findfirst( va( "%s\\*%s", TC_Dir(), ext ), &found );
	if ( handle == -1 ) {
		return;
	}
	do {
		if ( !( found.attrib & _A_SUBDIR ) && TC_EndsIn( found.name, ext ) ) {
			fn( found.name, (int)found.size, (int)found.time_write, to );
		}
	} while ( _findnext( handle, &found ) == 0 );
	_findclose( handle );
#else
	DIR *dir;
	struct dirent *d;
	struct stat st;

	dir = opendir( TC_Dir() );
	if ( !dir ) {
		return;
	}
	while ( ( d = readdir( dir ) ) != NULL ) {
		if ( TC_EndsIn( d->d_name, ext ) && !stat( TC_Path( d->d_name ), &st ) && S_ISREG( st.st_mode ) ) {
			fn( d->d_name, (int)st.st_size, (int)st.st_mtime, to );
		}
	}
	closedir( dir );
#endif
}

static void TC_ListOne( const char *name, int size, int used, void *to ) {
	texCacheList_t *list = to;
	texCacheFile_t *file;

	tcTotal += size;
	list->count++;
	if ( list->num == list->max ) {
		int max = list->max ? list->max * 2 : 1024;

		file = max > 0 && max <= INT_MAX / (int)sizeof( *file ) ? realloc( list->files, max * sizeof( *file ) ) : NULL;
		if ( !file ) {
			return;
		}
		list->files = file;
		list->max = max;
	}
	file = &list->files[list->num];
	if ( strlen( name ) < sizeof( file->name ) ) {
		strcpy( file->name, name );
		file->size = size;
		// (a day ahead: the clock was wrong when it was used)
		file->time = (long long)used - time( NULL ) > 24 * 3600 ? 0 : used;
		list->num++;
	}
}

static void TC_RemoveOldTemp( const char *name, int size, int written, void *to ) {
	if ( (long long)time( NULL ) - written > TEXCACHE_TEMP_AGE ) {
		remove( TC_Path( name ) );
	}
}

// waits until the writer thread has written every file given it
static void TC_Flush( void ) {
	if ( !tcThread ) {
		return;
	}
	SDL_LockMutex( tcLock );
	while ( tcQueued ) {
		SDL_CondWait( tcDone, tcLock );
	}
	SDL_UnlockMutex( tcLock );
}

// lists the folder's files, which the caller frees, and counts their size;
// deletes the temporary ones a run that ended while writing left
static void TC_List( texCacheList_t *list ) {
	TC_Flush();
	TC_EachFile( ".tmp", TC_RemoveOldTemp, NULL );
	Com_Memset( list, 0, sizeof( *list ) );
	tcTotal = 0;
	TC_EachFile( TEXCACHE_EXT, TC_ListOne, list );
}

// the cap, and what the folder is brought down to when it would be over it
// (a tenth under it, not one file at each write)
#define TC_CAP()	( (long long)r_textureCacheMB->integer << 20 )
#define TC_EVICT_TO( cap )	( ( cap ) - ( cap ) / 10 )

static int TC_UsedEarlier( const void *a, const void *b ) {
	int ta = ( (const texCacheFile_t *)a )->time, tb = ( (const texCacheFile_t *)b )->time;

	return ta < tb ? -1 : ta > tb;
}

// makes room for SIZE bytes more: when the folder would be over its cap,
// deletes the files used longest ago until it is a tenth under it. The total
// isn't exact (a file written again counts twice, one that couldn't be written
// too, another game's not at all), so the folder is listed for this. Says
// whether there is room
static qboolean TC_MakeRoom( int size ) {
	texCacheList_t list;
	long long cap = TC_CAP();
	int i;

	if ( tcTotal >= 0 && tcTotal + size <= cap ) {
		return qtrue;
	}
	// once nothing could be deleted, the folder isn't listed for every image
	if ( tcFullAt == cap ) {
		return qfalse;
	}
	TC_List( &list );
	if ( tcTotal + size > cap && list.num ) {
		qsort( list.files, list.num, sizeof( list.files[0] ), TC_UsedEarlier );
		for ( i = 0; i < list.num && tcTotal + size > TC_EVICT_TO( cap ); i++ ) {
			if ( !remove( TC_Path( list.files[i].name ) ) ) {
				tcTotal -= list.files[i].size;
			}
		}
	}
	free( list.files );
	if ( tcTotal + size > cap ) {
		tcFullAt = cap;
		return qfalse;
	}
	return qtrue;
}

/*
=================
CL_TexCacheRead

The data stored under KEY, in memory from Z_TagTryMalloc (TAG_RENDERER),
which the caller frees; NULL if there is none, or no room for it.
=================
*/
void *CL_TexCacheRead( const void *key, int keyLen, int *dataLen ) {
	char name[24];
	const char *path;
	texCacheHeader_t h;
	byte *buf = NULL, *keyBuf;
	FILE *f;
	unsigned crc;
	qboolean bad = qtrue;

	*dataLen = 0;
	if ( !r_textureCache->integer || keyLen <= 0 || keyLen > TEXCACHE_MAX_KEY ) {
		return NULL;
	}

	// after a change in play: the folder may be over its cap, and when
	// everything is in it nothing is written
	if ( r_textureCacheMB->modified ) {
		r_textureCacheMB->modified = qfalse;
		TC_MakeRoom( 0 );
	}

	TC_Name( key, keyLen, name, sizeof( name ) );
	path = TC_Path( name );
	f = Sys_FOpen( path, "rb" );
	if ( !f ) {
		return NULL;
	}

	keyBuf = Z_Malloc( keyLen );
	if ( fread( &h, sizeof( h ), 1, f ) == 1 &&
		 LittleLong( h.magic ) == TEXCACHE_MAGIC && LittleLong( h.version ) == TEXCACHE_VERSION &&
		 LittleLong( h.keyLen ) == keyLen &&
		 LittleLong( h.dataLen ) > 0 && LittleLong( h.dataLen ) <= TEXCACHE_MAX_DATA &&
		 fread( keyBuf, keyLen, 1, f ) == 1 ) {
		if ( memcmp( keyBuf, key, keyLen ) ) {
			bad = qfalse;	// another key with the same hash: kept, not ours
		} else if ( ( buf = Z_TagTryMalloc( LittleLong( h.dataLen ), TAG_RENDERER ) ) != NULL ) {
			if ( fread( buf, LittleLong( h.dataLen ), 1, f ) == 1 ) {
				crc = crc32( 0, keyBuf, keyLen );
				crc = crc32( crc, buf, LittleLong( h.dataLen ) );
				if ( crc == (unsigned)LittleLong( h.crc ) ) {
					*dataLen = LittleLong( h.dataLen );
					bad = qfalse;
				}
			}
			if ( !*dataLen ) {
				Z_Free( buf );
				buf = NULL;
			}
		} else {
			bad = qfalse;	// no room now; the file may be fine
		}
	}
	Z_Free( keyBuf );
	fclose( f );

	if ( bad ) {
		Com_DPrintf( "texture cache: %s is damaged, deleted\n", name );
		remove( path );
		return NULL;
	}

	if ( buf ) {
		// used now: the last to go (utime with NULL sets it to now)
		utime( path, NULL );
	}
	return buf;
}

// whether the disk DIR is on keeps TEXCACHE_KEEP_FREE with SIZE bytes more on
// it (so it seems when it can't be asked: the write shows it)
static qboolean TC_DiskHasRoom( const char *dir, int size ) {
#ifdef _WIN32
	ULARGE_INTEGER avail;

	return !GetDiskFreeSpaceExA( dir, &avail, NULL, NULL ) ||
		avail.QuadPart >= (unsigned long long)TEXCACHE_KEEP_FREE + size;
#else
	struct statvfs st;

	return statvfs( dir, &st ) ||
		(unsigned long long)st.f_bavail * st.f_frsize >= (unsigned long long)TEXCACHE_KEEP_FREE + size;
#endif
}

// writes JOB's file (in the writer thread, or at once without one); false
// if it couldn't
static qboolean TC_WriteJob( const texCacheJob_t *job ) {
	texCacheHeader_t h;
	FILE *f;
	qboolean ok;
#ifdef _WIN32
	int i;
#endif

	if ( tcDiskFull ) {
		return qfalse;
	}

	f = Sys_FOpen( job->temp, "wb" );
	if ( !f ) {
		Sys_Mkdir( job->dir );
		f = Sys_FOpen( job->temp, "wb" );
		if ( !f ) {
			return qfalse;
		}
	}

	h.magic = LittleLong( TEXCACHE_MAGIC );
	h.version = LittleLong( TEXCACHE_VERSION );
	h.keyLen = LittleLong( job->keyLen );
	h.dataLen = LittleLong( job->dataLen );
	h.crc = LittleLong( crc32( 0, job->bytes, job->keyLen + job->dataLen ) );

	ok = TC_DiskHasRoom( job->dir, sizeof( h ) + job->keyLen + job->dataLen ) &&
		fwrite( &h, sizeof( h ), 1, f ) == 1 &&
		fwrite( job->bytes, job->keyLen + job->dataLen, 1, f ) == 1;
	if ( fclose( f ) ) {
		ok = qfalse;
	}

	if ( !ok ) {
		tcDiskFull = qtrue;
	} else {
#ifdef _WIN32
		// rename doesn't replace a file there
		remove( job->path );
#endif
		ok = !rename( job->temp, job->path );
#ifdef _WIN32
		for ( i = 0; !ok && i < 10; i++ ) {
			// another game on this cache wrote the same file just now, or reads
			// it: what it holds is the same
			if ( ( f = Sys_FOpen( job->path, "rb" ) ) != NULL ) {
				fclose( f );
				remove( job->temp );
				return qtrue;
			}
			// a virus scanner may hold the new file for a moment (not waited
			// for again when it was in vain)
			if ( tcFailed ) {
				break;
			}
			SDL_Delay( 20 );
			ok = !rename( job->temp, job->path );
		}
#endif
	}
	if ( !ok ) {
		remove( job->temp );
	}
	return ok;
}

static int TC_Writer( void *unused ) {
	texCacheJob_t *job;
	qboolean ok;

	SDL_LockMutex( tcLock );
	for ( ;; ) {
		while ( !tcHead && !tcQuit ) {
			SDL_CondWait( tcWake, tcLock );
		}
		if ( !tcHead ) {
			break;		// to end, and all written
		}
		job = tcHead;
		tcHead = job->next;
		if ( !tcHead ) {
			tcTail = NULL;
		}
		SDL_UnlockMutex( tcLock );

		ok = TC_WriteJob( job );

		SDL_LockMutex( tcLock );
		if ( !ok ) {
			tcFailed = qtrue;
		}
		tcQueued -= job->keyLen + job->dataLen;
		free( job );
		SDL_CondBroadcast( tcDone );
	}
	SDL_UnlockMutex( tcLock );
	return 0;
}

static qboolean TC_StartWriter( void ) {
	if ( tcThread ) {
		return qtrue;
	}
	if ( tcNoThread ) {
		return qfalse;
	}
	tcLock = SDL_CreateMutex();
	tcWake = SDL_CreateCond();
	tcDone = SDL_CreateCond();
	tcQuit = qfalse;
	if ( tcLock && tcWake && tcDone ) {
		tcThread = SDL_CreateThread( TC_Writer, "texcache", NULL );
	}
	if ( !tcThread ) {
		Com_DPrintf( "texture cache: no writer thread (%s), files written at once\n", SDL_GetError() );
		tcNoThread = qtrue;
		if ( tcLock ) {
			SDL_DestroyMutex( tcLock );
		}
		if ( tcWake ) {
			SDL_DestroyCond( tcWake );
		}
		if ( tcDone ) {
			SDL_DestroyCond( tcDone );
		}
		tcLock = NULL;
		tcWake = tcDone = NULL;
		return qfalse;
	}
	return qtrue;
}

// ends the writer thread, once it has written every file given it
static void TC_StopWriter( void ) {
	if ( !tcThread ) {
		return;
	}
	SDL_LockMutex( tcLock );
	tcQuit = qtrue;
	SDL_CondSignal( tcWake );
	SDL_UnlockMutex( tcLock );
	SDL_WaitThread( tcThread, NULL );
	SDL_DestroyMutex( tcLock );
	SDL_DestroyCond( tcWake );
	SDL_DestroyCond( tcDone );
	tcThread = NULL;
	tcLock = NULL;
	tcWake = tcDone = NULL;
}

/*
=================
CL_TexCacheWrite

Stores DATA under KEY, replacing what was there: given to the writer
thread, which writes it while the load goes on.
=================
*/
void CL_TexCacheWrite( const void *key, int keyLen, const void *data, int dataLen ) {
	char name[24], temp[48];
	texCacheJob_t *job;
	int size = sizeof( texCacheHeader_t ) + keyLen + dataLen;
	qboolean room, failed;

	if ( !r_textureCache->integer || keyLen <= 0 || keyLen > TEXCACHE_MAX_KEY || dataLen <= 0 || dataLen > TEXCACHE_MAX_DATA ) {
		return;
	}

	// a file larger than the folder is brought down to is not kept (and
	// empties nothing)
	if ( (long long)size > TC_EVICT_TO( TC_CAP() ) ) {
		return;
	}
	// (no room: its files can't be deleted)
	room = TC_MakeRoom( size );

	// room in the queue first, so no more than it waits in memory
	if ( room && TC_StartWriter() ) {
		SDL_LockMutex( tcLock );
		while ( tcQueued && tcQueued + keyLen + dataLen > TEXCACHE_MAX_QUEUED ) {
			SDL_CondWait( tcDone, tcLock );
		}
		failed = tcFailed;
		SDL_UnlockMutex( tcLock );
	} else {
		failed = !room || tcFailed;
	}
	if ( failed && !tcSaidFailed ) {
		tcSaidFailed = qtrue;
		Com_Printf( S_COLOR_YELLOW "WARNING: the texture cache can't write to %s (no right to, or the disk is nearly full): "
			"textures are made again at each load\n", TC_Dir() );
	}
	if ( !room ) {
		return;
	}

	job = malloc( sizeof( *job ) + keyLen + dataLen );
	if ( !job ) {
		return;
	}
	TC_Name( key, keyLen, name, sizeof( name ) );
	// a name no other run of the game uses at the same time
	Com_sprintf( temp, sizeof( temp ), "%.16s-%x-%x.tmp", name, (unsigned)Sys_PID(), ++tcTempCount );
	Q_strncpyz( job->temp, TC_Path( temp ), sizeof( job->temp ) );
	Q_strncpyz( job->path, TC_Path( name ), sizeof( job->path ) );
	Q_strncpyz( job->dir, TC_Dir(), sizeof( job->dir ) );
	job->next = NULL;
	job->keyLen = keyLen;
	job->dataLen = dataLen;
	Com_Memcpy( job->bytes, key, keyLen );
	Com_Memcpy( job->bytes + keyLen, data, dataLen );

	tcTotal += size;

	if ( !tcThread ) {
		if ( !TC_WriteJob( job ) ) {
			tcFailed = qtrue;
		}
		free( job );
		return;
	}
	SDL_LockMutex( tcLock );
	if ( tcTail ) {
		tcTail->next = job;
	} else {
		tcHead = job;
	}
	tcTail = job;
	tcQueued += keyLen + dataLen;
	SDL_CondSignal( tcWake );
	SDL_UnlockMutex( tcLock );
}

/*
=================
CL_TexCacheClear_f
=================
*/
static void TC_ClearOne( const char *name, int size, int time, void *to ) {
	if ( !remove( TC_Path( name ) ) ) {
		( *(int *)to )++;
	}
}

static void CL_TexCacheClear_f( void ) {
	int removed = 0;

	// the files waiting go first (and their temporary files with them)
	TC_Flush();
	TC_EachFile( TEXCACHE_EXT, TC_ClearOne, &removed );
	tcTotal = -1;
	tcFullAt = 0;
	tcFailed = tcDiskFull = tcSaidFailed = qfalse;
	Com_Printf( "texture cache: %d files deleted from %s\n", removed, TC_Dir() );
}

/*
=================
CL_TexCacheInfo_f
=================
*/
static void CL_TexCacheInfo_f( void ) {
	texCacheList_t list;

	TC_List( &list );
	free( list.files );
	Com_Printf( "texture cache: %s\n", TC_Dir() );
	Com_Printf( "%d files, %d MB of %d MB (r_textureCacheMB), %s\n", list.count,
		(int)( ( tcTotal + ( 1 << 19 ) ) >> 20 ), r_textureCacheMB->integer,
		r_textureCache->integer ? "on" : "off (r_textureCache 0)" );
	if ( tcFailed ) {
		Com_Printf( S_COLOR_YELLOW "Files couldn't be written to it this run: no right to, or the disk is nearly full.\n" );
	}
	if ( tcFullAt == TC_CAP() ) {
		Com_Printf( S_COLOR_YELLOW "It is full, and its files can't be deleted.\n" );
	}
}

/*
=================
CL_TexCacheInit
=================
*/
void CL_TexCacheInit( void ) {
	r_textureCache = Cvar_Get( "r_textureCache", "1", CVAR_ARCHIVE );
	Cvar_CheckRange( r_textureCache, 0, 1, qtrue );
	r_textureCacheMB = Cvar_Get( "r_textureCacheMB", "2048", CVAR_ARCHIVE );
	Cvar_CheckRange( r_textureCacheMB, 64, 65536, qtrue );
	// (not a change: each game folder's config has a cap of its own, and this
	// one's doesn't trim the folder they share until a new file needs room)
	r_textureCacheMB->modified = qfalse;

	Cmd_AddCommand( "texcache_clear", CL_TexCacheClear_f );
	Cmd_AddCommand( "texcache_info", CL_TexCacheInfo_f );
}

/*
=================
CL_TexCacheShutdown
=================
*/
void CL_TexCacheShutdown( void ) {
	TC_StopWriter();
	Cmd_RemoveCommand( "texcache_clear" );
	Cmd_RemoveCommand( "texcache_info" );
	tcTotal = -1;
	tcFullAt = 0;
	tcFailed = tcDiskFull = tcSaidFailed = qfalse;
}
