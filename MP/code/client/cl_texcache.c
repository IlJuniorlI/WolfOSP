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
file that doesn't hold its key, or whose CRC doesn't match, is not used and
is deleted.

The files are written by a thread of their own, so the load goes on
meanwhile (the CRC and the write took 0.6 s of a first load with the HD
packs here, and creating files costs more on Windows); at most
TEXCACHE_MAX_QUEUED bytes wait for it, in memory from malloc. The thread
uses nothing of the engine's: no zone memory, cvars or printing.

r_textureCache 0 turns the cache off; r_textureCacheMB caps the folder (the
files used longest ago go first); texcache_clear empties it and texcache_info
says where it is and how full.
*/

#include "client.h"
#include "zlib.h"

#ifdef USE_LOCAL_HEADERS
#	include "SDL.h"
#else
#	include <SDL.h>
#endif

#include <time.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef _WIN32
#	include <sys/utime.h>
#	include <io.h>
#else
#	include <utime.h>
#	include <dirent.h>
#endif

int Sys_PID( void );

#define TEXCACHE_DIR		"texcache"
#define TEXCACHE_EXT		".wtc"
#define TEXCACHE_MAGIC		0x31435457	// "WTC1"
#define TEXCACHE_VERSION	1
// sanity limits for a file's header: a key holds a few names and numbers;
// a 4096x4096 image with all its levels is 22 MiB in one byte a pixel
#define TEXCACHE_MAX_KEY	4096
#define TEXCACHE_MAX_DATA	( 128 << 20 )
// what may wait for the writer thread, beyond the one file it writes
#define TEXCACHE_MAX_QUEUED	( 32 << 20 )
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

static cvar_t *r_textureCache;
static cvar_t *r_textureCacheMB;

// the folder's files, listed at the first write of a run (eviction); in
// the C heap, not the zone, which a list of very many ran out of (a fatal
// error at each map load). TCNOLIST: no memory for the whole list, so
// nothing more is stored this run (its cap couldn't be kept)
static texCacheFile_t *tcFiles;
static int tcNumFiles, tcMaxFiles;
static long long tcTotal;
static qboolean tcListed;
static qboolean tcNoList;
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
static int tcQueued;			// bytes waiting
static qboolean tcWriting;		// the thread is writing one
static qboolean tcQuit;
static qboolean tcNoThread;		// it couldn't be started: written at once
static qboolean tcFailed;		// a file couldn't be written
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

static qboolean TC_Enabled( void ) {
	return r_textureCache && r_textureCache->integer;
}

static int TC_FindFile( const char *name ) {
	int i;

	for ( i = 0; i < tcNumFiles; i++ ) {
		if ( !strcmp( tcFiles[i].name, name ) ) {
			return i;
		}
	}
	return -1;
}

static void TC_RemoveFile( int i ) {
	remove( TC_Path( tcFiles[i].name ) );
	tcTotal -= tcFiles[i].size;
	tcFiles[i] = tcFiles[--tcNumFiles];
}

// FRESH: the name isn't listed yet (TC_ListFiles: a folder's names are
// unique), so it isn't looked for: that took a while with many files
static void TC_AddFile2( const char *name, int size, int time, qboolean fresh ) {
	int i;

	if ( tcNoList ) {
		return;
	}
	i = fresh ? -1 : TC_FindFile( name );
	if ( i >= 0 ) {
		tcTotal -= tcFiles[i].size;
	} else {
		if ( tcNumFiles == tcMaxFiles ) {
			int max = tcMaxFiles ? tcMaxFiles * 2 : 1024;
			texCacheFile_t *more = NULL;

			if ( max > 0 && (size_t)max <= ( (size_t)-1 ) / sizeof( *more ) ) {
				more = realloc( tcFiles, max * sizeof( *more ) );
			}
			if ( !more ) {
				Com_Printf( S_COLOR_YELLOW "WARNING: no memory to list the %d files and more of %s: "
					"nothing more is stored in it this run\n", tcNumFiles, TC_Dir() );
				tcNoList = qtrue;
				return;
			}
			tcFiles = more;
			tcMaxFiles = max;
		}
		i = tcNumFiles++;
		Q_strncpyz( tcFiles[i].name, name, sizeof( tcFiles[i].name ) );
	}
	tcFiles[i].size = size;
	tcFiles[i].time = time;
	tcTotal += size;
}

static void TC_AddFile( const char *name, int size, int time ) {
	TC_AddFile2( name, size, time, qfalse );
}

// whether NAME ends in EXT
static qboolean TC_EndsIn( const char *name, const char *ext ) {
	size_t len = strlen( name ), extLen = strlen( ext );

	return len > extLen && !strcmp( name + len - extLen, ext );
}

#ifndef _WIN32
// whether D is a file, not a folder or anything else ("a.wtc" as a folder
// was counted, and removed when empty)
static qboolean TC_IsFile( const struct dirent *d ) {
	struct stat st;

#ifdef DT_REG
	if ( d->d_type != DT_UNKNOWN ) {
		return d->d_type == DT_REG;
	}
#endif
	return !stat( TC_Path( d->d_name ), &st ) && S_ISREG( st.st_mode );
}
#endif

// calls FN for each file in the folder whose name ends in EXT, however
// many there are (Sys_ListFiles gives at most 4095: a cache of stock-size
// textures has more, and then its cap and texcache_clear missed the rest).
// Files only, with that ending (Windows also matches "*.wtc" with a long
// name's short one: "notes.wtcx" was counted and deleted)
static void TC_EachFile( const char *ext, void ( *fn )( const char *name ) ) {
#ifdef _WIN32
	struct _finddata_t found;
	intptr_t handle;

	handle = _findfirst( va( "%s\\*%s", TC_Dir(), ext ), &found );
	if ( handle == -1 ) {
		return;
	}
	do {
		if ( !( found.attrib & _A_SUBDIR ) && TC_EndsIn( found.name, ext ) ) {
			fn( found.name );
		}
	} while ( _findnext( handle, &found ) == 0 );
	_findclose( handle );
#else
	DIR *dir;
	struct dirent *d;

	dir = opendir( TC_Dir() );
	if ( !dir ) {
		return;
	}
	while ( ( d = readdir( dir ) ) != NULL ) {
		if ( TC_EndsIn( d->d_name, ext ) && TC_IsFile( d ) ) {
			fn( d->d_name );
		}
	}
	closedir( dir );
#endif
}

static void TC_ListOne( const char *name ) {
	struct stat st;

	if ( strlen( name ) < sizeof( tcFiles[0].name ) && !stat( TC_Path( name ), &st ) ) {
		TC_AddFile2( name, (int)st.st_size, (int)st.st_mtime, qtrue );
	}
}

static void TC_RemoveOldTemp( const char *name ) {
	struct stat st;

	if ( !stat( TC_Path( name ), &st ) && (long long)time( NULL ) - (long long)st.st_mtime > TEXCACHE_TEMP_AGE ) {
		remove( TC_Path( name ) );
	}
}

// lists the folder's files, and deletes the temporary ones a run that
// ended while writing left
static void TC_ListFiles( void ) {
	if ( tcListed ) {
		return;
	}
	tcListed = qtrue;

	TC_EachFile( ".tmp", TC_RemoveOldTemp );
	TC_EachFile( TEXCACHE_EXT, TC_ListOne );
}

// the cap, and what the folder is brought down to when it would be over it
// (a tenth under it, not one file at each write)
#define TC_CAP()	( (long long)r_textureCacheMB->integer << 20 )
#define TC_EVICT_TO( cap )	( ( cap ) - ( cap ) / 10 )

static int TC_UsedEarlier( const void *a, const void *b ) {
	int ta = ( (const texCacheFile_t *)a )->time, tb = ( (const texCacheFile_t *)b )->time;

	return ta < tb ? -1 : ta > tb;
}

// when the folder would be over its cap with ROOM bytes more, deletes the
// files used longest ago until it is a tenth under it: the list sorted once
// by when they were used (a search of the whole list for each file deleted
// took billions of steps with some hundred thousand files)
static void TC_Evict( int room ) {
	long long cap = TC_CAP();
	int n = 0;

	if ( tcTotal + room <= cap ) {
		return;
	}
	qsort( tcFiles, tcNumFiles, sizeof( tcFiles[0] ), TC_UsedEarlier );
	while ( n < tcNumFiles && tcTotal + room > TC_EVICT_TO( cap ) ) {
		remove( TC_Path( tcFiles[n].name ) );
		tcTotal -= tcFiles[n].size;
		n++;
	}
	tcNumFiles -= n;
	memmove( tcFiles, tcFiles + n, tcNumFiles * sizeof( tcFiles[0] ) );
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
	if ( !TC_Enabled() || keyLen <= 0 || keyLen > TEXCACHE_MAX_KEY ) {
		return NULL;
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
		if ( tcListed && TC_FindFile( name ) >= 0 ) {
			TC_RemoveFile( TC_FindFile( name ) );
		}
		return NULL;
	}

	if ( buf ) {
		// used now: the last to go (utime with NULL sets it to now)
		utime( path, NULL );
		if ( tcListed ) {
			TC_AddFile( name, (int)( sizeof( h ) + keyLen + *dataLen ), (int)time( NULL ) );
		}
	}
	return buf;
}

// writes JOB's file (in the writer thread, or at once without one); false
// if it couldn't
static qboolean TC_WriteJob( const texCacheJob_t *job ) {
	texCacheHeader_t h;
	FILE *f;
	qboolean ok;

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

	ok = fwrite( &h, sizeof( h ), 1, f ) == 1 &&
		fwrite( job->bytes, job->keyLen + job->dataLen, 1, f ) == 1;
	if ( fclose( f ) ) {
		ok = qfalse;
	}

	if ( ok ) {
#ifdef _WIN32
		// rename doesn't replace a file there
		remove( job->path );
#endif
		ok = !rename( job->temp, job->path );
#ifdef _WIN32
		// another game on this cache wrote the same file just now, or reads it:
		// what it holds is the same
		if ( !ok && ( f = Sys_FOpen( job->path, "rb" ) ) != NULL ) {
			fclose( f );
			remove( job->temp );
			return qtrue;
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
		tcWriting = qtrue;
		SDL_UnlockMutex( tcLock );

		ok = TC_WriteJob( job );

		SDL_LockMutex( tcLock );
		if ( !ok ) {
			tcFailed = qtrue;
		}
		tcQueued -= job->keyLen + job->dataLen;
		tcWriting = qfalse;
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

// waits until the writer thread has written every file given it
static void TC_Flush( void ) {
	if ( !tcThread ) {
		return;
	}
	SDL_LockMutex( tcLock );
	while ( tcHead || tcWriting ) {
		SDL_CondWait( tcDone, tcLock );
	}
	SDL_UnlockMutex( tcLock );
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
	qboolean failed = tcFailed;

	if ( !TC_Enabled() || keyLen <= 0 || keyLen > TEXCACHE_MAX_KEY || dataLen <= 0 || dataLen > TEXCACHE_MAX_DATA ) {
		return;
	}

	// a file larger than the folder is brought down to is not kept (and
	// empties nothing)
	if ( (long long)size > TC_EVICT_TO( TC_CAP() ) ) {
		return;
	}
	TC_ListFiles();
	if ( tcNoList ) {
		return;
	}
	TC_Evict( size );

	// room in the queue first, so no more than it waits in memory
	if ( TC_StartWriter() ) {
		SDL_LockMutex( tcLock );
		while ( tcQueued && tcQueued + keyLen + dataLen > TEXCACHE_MAX_QUEUED ) {
			SDL_CondWait( tcDone, tcLock );
		}
		failed = tcFailed;
		SDL_UnlockMutex( tcLock );
	}
	if ( failed && !tcSaidFailed ) {
		tcSaidFailed = qtrue;
		Com_Printf( S_COLOR_YELLOW "WARNING: the texture cache can't write to %s (no right to, or the disk is full): "
			"textures are made again at each load\n", TC_Dir() );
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

	// counted now: a write that fails leaves a file listed that isn't there,
	// which eviction passes over (texcache_info lists them again)
	TC_AddFile( name, size, (int)time( NULL ) );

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
static int tcRemoved;

static void TC_ClearOne( const char *name ) {
	if ( !remove( TC_Path( name ) ) ) {
		tcRemoved++;
	}
}

static void CL_TexCacheClear_f( void ) {
	int removed;

	// the files waiting go first (and their temporary files with them)
	TC_Flush();
	tcRemoved = 0;
	TC_EachFile( TEXCACHE_EXT, TC_ClearOne );
	removed = tcRemoved;

	tcNumFiles = 0;
	tcTotal = 0;
	tcListed = qfalse;
	tcNoList = qfalse;
	tcFailed = tcSaidFailed = qfalse;
	Com_Printf( "texture cache: %d files deleted from %s\n", removed, TC_Dir() );
}

/*
=================
CL_TexCacheInfo_f
=================
*/
static void CL_TexCacheInfo_f( void ) {
	TC_Flush();
	if ( tcFailed && !tcNoList ) {
		// some are listed that aren't there
		tcNumFiles = 0;
		tcTotal = 0;
		tcListed = qfalse;
	}
	TC_ListFiles();
	Com_Printf( "texture cache: %s\n", TC_Dir() );
	Com_Printf( "%d files, %d MB of %d MB (r_textureCacheMB), %s\n", tcNumFiles,
		(int)( ( tcTotal + ( 1 << 19 ) ) >> 20 ), r_textureCacheMB->integer,
		r_textureCache->integer ? "on" : "off (r_textureCache 0)" );
	if ( tcNoList ) {
		Com_Printf( S_COLOR_YELLOW "Not all its files are counted (no memory to list them): nothing more is stored in it this run.\n" );
	}
	if ( tcFailed ) {
		Com_Printf( S_COLOR_YELLOW "Files couldn't be written to it this run: no right to, or the disk is full.\n" );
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
	free( tcFiles );
	tcFiles = NULL;
	tcNumFiles = tcMaxFiles = 0;
	tcTotal = 0;
	tcListed = qfalse;
	tcNoList = qfalse;
	tcFailed = tcSaidFailed = qfalse;
}
