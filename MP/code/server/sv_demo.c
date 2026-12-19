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
=============================================================================
WolfOSP: demos of the players, recorded on the server (sv_demo.c)

One normal demo for each recorded player and map, made of what the server
sent them: the gamestate, then every snapshot with its server commands, as
CL_Record_f and CL_WriteDemoMessage (client/cl_main.c) write them. The names
end in .dm_60, RtCW 1.41's: what differs between the protocols (the voice
chat, the netchan's encoding) isn't in them.

A message is copied as it was sent. Only where a demo couldn't be played
from it, or would grow for nothing, is the snapshot written anew for the
file, and the player's own is left as it is (SV_DemoSnapshot):
- it builds on one from before the recording began, or from while the
  player loaded the map (those aren't in the file)
- it builds on none, as a player's who doesn't answer any more

The disk is left to a thread of its own (SV_DemoWriter): the server fills
pieces of DEMO_PIECE_SIZE in memory and hands them over, so that a tick never
waits for a file. Should the disk not keep up, the recording ends, not the
server's tick. What the thread and the server share is svDemoShared, under
its lock.

With sv_demoInfo 1 the messages also carry lines of text that playing the
demo ignores, as it stops reading a message at its svc_EOF: what the player
acknowledged, and what the game module says (SV_DemoGameInfo). After the
svc_EOF come the lines, their length (2 bytes, low one first) and
DEMO_INFO_END, so they are found from the message's end.
=============================================================================
*/

// (this file's stat and readdir only: files and disks over 2 GB)
#define _FILE_OFFSET_BITS 64
#define _GNU_SOURCE             // SCHED_BATCH

#include "server.h"
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#include <process.h>
#include <io.h>
#else
#include <dirent.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#define DEMO_DIR            "svdemos"       // in the game folder of the home path
#define DEMO_PIECE_SIZE     ( 64 * 1024 )   // what the thread gets at a time: two messages at least
#define DEMO_PIECE_MSEC     10000           // and after this long, so that a crash loses no more
#define DEMO_MAX_QUEUED     ( 32 << 20 )    // the most that waits for the disk
#define DEMO_MAX_FILE       ( 1 << 30 )     // a longer one goes on in a new file
#define DEMO_MIN_FREE       ( 100 << 20 )   // what stays free on the disk
#define DEMO_CLEAN_SECS     60              // the folder is looked through no more often for a new file
#define DEMO_QUIT_MSEC      5000            // the longest the server's end waits for the disk
#define DEMO_WHY_SIZE       512             // for why a file can't be written
#define DEMO_INFO_SIZE      8192            // the lines that wait for the player's next message
#define DEMO_INFO_LINE      1024            // the longest line
#define DEMO_INFO_END       "WOSP"
#define DEMO_INFO_VERSION   1

// RtCW 1.41 keeps the entities of the last snapshots in 2048 places, and
// can't build on one whose entities it has written over (WolfOSP has 8192)
#define DEMO_MAX_ENTITIES   ( 2048 - MAX_SNAPSHOT_ENTITIES )

static cvar_t *sv_autoRecordDemo;
static cvar_t *sv_demoInfo;
static cvar_t *sv_demoKeepDays;
static cvar_t *sv_demoMaxMB;

/*
=============================================================================

THE THREAD THAT WRITES THE FILES

It calls nothing of the engine's but the Sys_ functions here, none of which
keep or share anything.

=============================================================================
*/

// what the thread has to do: write a piece, or end a file
typedef struct svDemoJob_s {
	struct svDemoJob_s *next;
	struct svDemoFile_s *file;
	int len;                    // of the bytes after it, -1 for the file's end
} svDemoJob_t;

typedef struct {
	svDemoJob_t job;
	byte data[DEMO_PIECE_SIZE];
} svDemoPiece_t;

// a demo's file. The server makes it, and it is the thread's from the first
// job on (the names stay as they are, so the server may read them)
typedef struct svDemoFile_s {
	svDemoJob_t end;            // the job that ends it
	char home[MAX_OSPATH];      // the game folder in the home path
	char dir[MAX_OSPATH];       // DEMO_DIR in it
	char name[MAX_QPATH];       // the file's, without its extension
	char ext[16];
	int round;                  // svDemoRound it was made in

	// the thread's
	struct svDemoFile_s *nextOpen;
	char path[MAX_OSPATH + MAX_QPATH + 32];
	qboolean tried;             // to make it
	int fd;                     // -1 when there is none, or no more
	long long size;
} svDemoFile_t;

static struct {
	svDemoJob_t *head, *tail;
	int queued;                 // bytes that wait
	qboolean busy;              // the thread is at a job
	qboolean failed;            // a file of failedRound couldn't be written
	int failedRound;
	char why[DEMO_WHY_SIZE];    // the reason
	int deleted;                // old demos since the server last asked
	int keepDays;               // the settings
	long long maxBytes;
} svDemoShared;

#ifdef _WIN32
static CRITICAL_SECTION svDemoLock;
static HANDLE svDemoWake, svDemoIdle;

static void SV_DemoLock( void ) {
	EnterCriticalSection( &svDemoLock );
}

static void SV_DemoUnlock( void ) {
	LeaveCriticalSection( &svDemoLock );
}
#else
static pthread_mutex_t svDemoLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t svDemoWake = PTHREAD_COND_INITIALIZER;
static pthread_cond_t svDemoIdle = PTHREAD_COND_INITIALIZER;

static void SV_DemoLock( void ) {
	pthread_mutex_lock( &svDemoLock );
}

static void SV_DemoUnlock( void ) {
	pthread_mutex_unlock( &svDemoLock );
}
#endif

// the thread's: the files that are open, and what their folder holds
static svDemoFile_t *svDemoOpen;
static int svDemoBadRound;      // nothing more is written of this svDemoRound
static char svDemoTotalDir[MAX_OSPATH];
static long long svDemoTotal;
static time_t svDemoCleaned;

typedef struct {
	char name[MAX_QPATH];
	long long size;
	long long time;
} svDemoOld_t;

/*
==================
SV_DemoIsOurName

Whether a file's name is one SV_DemoFileName and SV_DemoCreate make:
sv-YYYYMMDD-HHMMSS-MAP-NN-PLAYER.dm_60, or with -2 and so on after PLAYER. One
with more than that was given a name by someone, who wants to keep it.
==================
*/
static const char *SV_DemoSkipWord( const char *p ) {
	while ( ( *p >= 'a' && *p <= 'z' ) || ( *p >= 'A' && *p <= 'Z' ) || ( *p >= '0' && *p <= '9' ) || *p == '_' ) {
		p++;
	}
	return p;
}

static const char *SV_DemoSkipDigits( const char *p ) {
	while ( *p >= '0' && *p <= '9' ) {
		p++;
	}
	return p;
}

static qboolean SV_DemoIsOurName( const char *name ) {
	static const char start[] = "sv-00000000-000000-";
	const char *p, *q;
	int i;

	if ( strlen( name ) >= MAX_QPATH ) {
		return qfalse;
	}
	for ( i = 0; start[i]; i++ ) {
		if ( start[i] == '0' ? name[i] < '0' || name[i] > '9' : name[i] != start[i] ) {
			return qfalse;
		}
	}
	p = name + i;
	q = SV_DemoSkipWord( p );               // the map
	if ( q == p || *q != '-' ) {
		return qfalse;
	}
	p = q + 1;
	q = SV_DemoSkipDigits( p );             // the slot
	if ( q != p + 2 || *q != '-' ) {
		return qfalse;
	}
	p = q + 1;
	q = SV_DemoSkipWord( p );               // the player
	if ( q == p ) {
		return qfalse;
	}
	while ( *q == '-' ) {
		p = q + 1;
		q = SV_DemoSkipDigits( p );
		if ( q == p ) {
			return qfalse;
		}
	}
	if ( strncmp( q, "." DEMOEXT, strlen( "." DEMOEXT ) ) ) {
		return qfalse;
	}
	p = q + strlen( "." DEMOEXT );
	q = SV_DemoSkipDigits( p );
	return q != p && !*q;
}

static int SV_DemoCompareOld( const void *a, const void *b ) {
	const svDemoOld_t *x = a, *y = b;

	if ( x->time != y->time ) {
		return x->time < y->time ? -1 : 1;
	}
	return strcmp( x->name, y->name );
}

/*
==================
SV_DemoListOld

The server's own demos in a folder, the oldest first: *num of them, to be
freed. What isn't a plain file, or has another name, isn't among them.
==================
*/
static svDemoOld_t *SV_DemoListOld( const char *dir, int *num ) {
	svDemoOld_t *list = NULL, *more;
	int room = 0;
	char path[MAX_OSPATH + MAX_QPATH + 2];
#ifdef _WIN32
	WIN32_FIND_DATAA found;
	HANDLE h;
#else
	struct dirent *found;
	struct stat st;
	DIR *d;
#endif

	*num = 0;
#ifdef _WIN32
	Com_sprintf( path, sizeof( path ), "%s%c*", dir, PATH_SEP );
	h = FindFirstFileA( path, &found );
	if ( h == INVALID_HANDLE_VALUE ) {
		return NULL;
	}
	do {
		// a file that OneDrive keeps is a reparse point as a link is, but
		// doesn't stand for another name
		if ( !SV_DemoIsOurName( found.cFileName ) || ( found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
			 || ( ( found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT )
				  && IsReparseTagNameSurrogate( found.dwReserved0 ) ) ) {
			continue;
		}
#else
	d = opendir( dir );
	if ( !d ) {
		return NULL;
	}
	while ( ( found = readdir( d ) ) != NULL ) {
		if ( !SV_DemoIsOurName( found->d_name ) ) {
			continue;
		}
		Com_sprintf( path, sizeof( path ), "%s%c%s", dir, PATH_SEP, found->d_name );
		if ( lstat( path, &st ) || !S_ISREG( st.st_mode ) ) {
			continue;
		}
#endif
		if ( *num >= room ) {
			room = room ? room * 2 : 256;
			more = realloc( list, room * sizeof( *list ) );
			if ( !more ) {
				break;
			}
			list = more;
		}
#ifdef _WIN32
		Q_strncpyz( list[*num].name, found.cFileName, sizeof( list[*num].name ) );
		list[*num].size = ( (long long)found.nFileSizeHigh << 32 ) | found.nFileSizeLow;
		// seconds since 1970, from 100 ns since 1601
		list[*num].time = ( ( (long long)found.ftLastWriteTime.dwHighDateTime << 32 )
							| found.ftLastWriteTime.dwLowDateTime ) / 10000000 - 11644473600LL;
		( *num )++;
	} while ( FindNextFileA( h, &found ) );
	FindClose( h );
#else
		Q_strncpyz( list[*num].name, found->d_name, sizeof( list[*num].name ) );
		list[*num].size = st.st_size;
		list[*num].time = st.st_mtime;
		( *num )++;
	}
	closedir( d );
#endif
	if ( *num ) {
		qsort( list, *num, sizeof( *list ), SV_DemoCompareOld );
	}
	return list;
}

/*
==================
SV_DemoFindOpen

A demo that this server is recording, NULL if it isn't one
==================
*/
static const svDemoFile_t *SV_DemoFindOpen( const char *dir, const char *name ) {
	char path[MAX_OSPATH + MAX_QPATH + 2];
	const svDemoFile_t *file;

	Com_sprintf( path, sizeof( path ), "%s%c%s", dir, PATH_SEP, name );
	for ( file = svDemoOpen; file && strcmp( file->path, path ); file = file->nextOpen ) {
	}
	return file;
}

/*
==================
SV_DemoDeleteOld

Deletes one of the server's demos, unless it is being recorded: by this
server, or by another one that shares the folder and holds its lock (Windows
doesn't delete a file that is open)
==================
*/
static qboolean SV_DemoDeleteOld( const char *dir, const char *name ) {
	char path[MAX_OSPATH + MAX_QPATH + 2];
#ifndef _WIN32
	int fd;
#endif

	if ( SV_DemoFindOpen( dir, name ) ) {
		return qfalse;
	}
	Com_sprintf( path, sizeof( path ), "%s%c%s", dir, PATH_SEP, name );
#ifndef _WIN32
	fd = open( path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK );
	if ( fd < 0 ) {
		return qfalse;      // who knows whether it is being recorded
	}
	if ( flock( fd, LOCK_EX | LOCK_NB ) && errno == EWOULDBLOCK ) {
		close( fd );
		return qfalse;
	}
	close( fd );
#endif
	return remove( path ) == 0;
}

/*
==================
SV_DemoClean

Deletes the server's demos that are too old (sv_demoKeepDays), then the
oldest ones until the folder is within sv_demoMaxMB again, with some room
for the next ones. Counts what is left.
==================
*/
static void SV_DemoClean( const char *dir, int keepDays, long long maxBytes ) {
	const time_t now = time( NULL );
	const svDemoFile_t *file;
	svDemoOld_t *list;
	int num, i, deleted = 0;
	qboolean tooMuch;

	list = SV_DemoListOld( dir, &num );
	svDemoTotal = 0;
	for ( i = 0; i < num; i++ ) {
		file = SV_DemoFindOpen( dir, list[i].name );
		if ( file ) {
			// Windows' folders don't know the size of a file that is open
			list[i].size = file->size;
		}
		svDemoTotal += list[i].size;
	}
	tooMuch = maxBytes && svDemoTotal > maxBytes;
	for ( i = 0; i < num; i++ ) {
		if ( !( keepDays && list[i].time < (long long)now - keepDays * 86400LL )
			 && !( tooMuch && svDemoTotal > maxBytes - maxBytes / 20 ) ) {
			continue;
		}
		if ( SV_DemoDeleteOld( dir, list[i].name ) ) {
			svDemoTotal -= list[i].size;
			deleted++;
		}
	}
	free( list );

	Q_strncpyz( svDemoTotalDir, dir, sizeof( svDemoTotalDir ) );
	svDemoCleaned = now;
	if ( deleted ) {
		SV_DemoLock();
		svDemoShared.deleted += deleted;
		SV_DemoUnlock();
	}
}

/*
==================
SV_DemoCloseFile
==================
*/
static void SV_DemoCloseFile( svDemoFile_t *file ) {
	svDemoFile_t **p;

	if ( file->fd < 0 ) {
		return;
	}
	close( file->fd );
	file->fd = -1;
	for ( p = &svDemoOpen; *p; p = &( *p )->nextOpen ) {
		if ( *p == file ) {
			*p = file->nextOpen;
			break;
		}
	}
}

/*
==================
SV_DemoWriteFailed

A file can't be written: it and the others of its round end where they are,
at the end of a message, so that they play to there. The last files of a map
don't take those of the next one with them.
==================
*/
static void SV_DemoWriteFailed( const svDemoFile_t *failed, const char *why ) {
	svDemoFile_t *file, *next;

	svDemoBadRound = failed->round;
	for ( file = svDemoOpen; file; file = next ) {
		next = file->nextOpen;
		if ( file->round == svDemoBadRound ) {
			SV_DemoCloseFile( file );
		}
	}
	SV_DemoLock();
	svDemoShared.failed = qtrue;
	svDemoShared.failedRound = svDemoBadRound;
	Q_strncpyz( svDemoShared.why, why, sizeof( svDemoShared.why ) );
	SV_DemoUnlock();
}

/*
==================
SV_DemoHasRoom

Whether len more bytes may be written: the disk has room, and the folder
stays within sv_demoMaxMB, for which the oldest demos go
==================
*/
static qboolean SV_DemoHasRoom( const svDemoFile_t *file, int len ) {
	long long avail, maxBytes;
	int keepDays;
	char why[DEMO_WHY_SIZE];

	SV_DemoLock();
	keepDays = svDemoShared.keepDays;
	maxBytes = svDemoShared.maxBytes;
	SV_DemoUnlock();

	if ( strcmp( svDemoTotalDir, file->dir )
		 || ( !file->size && ( time( NULL ) < svDemoCleaned || time( NULL ) - svDemoCleaned >= DEMO_CLEAN_SECS ) )
		 || ( maxBytes && svDemoTotal + len > maxBytes ) ) {
		SV_DemoClean( file->dir, keepDays, maxBytes ? MAX( maxBytes - len, 1 ) : 0 );
	}
	if ( maxBytes && svDemoTotal + len > maxBytes ) {
		Com_sprintf( why, sizeof( why ), "the demos being recorded alone fill sv_demoMaxMB (%i)", (int)( maxBytes >> 20 ) );
		SV_DemoWriteFailed( file, why );
		return qfalse;
	}
	avail = Sys_DiskFree( file->dir );
	if ( avail >= 0 && avail < DEMO_MIN_FREE + len ) {
		Com_sprintf( why, sizeof( why ), "less than %i MB are free on the disk", DEMO_MIN_FREE >> 20 );
		SV_DemoWriteFailed( file, why );
		return qfalse;
	}
	return qtrue;
}

/*
==================
SV_DemoCreate

Makes a demo's file, never over another one's
==================
*/
static qboolean SV_DemoCreate( svDemoFile_t *file, int len ) {
	char why[DEMO_WHY_SIZE];
	int i, err;

	if ( !Sys_Mkdir( file->home ) || !Sys_Mkdir( file->dir ) ) {
		Com_sprintf( why, sizeof( why ), "the folder %.180s can't be made", file->dir );
		SV_DemoWriteFailed( file, why );
		return qfalse;
	}
	if ( !SV_DemoHasRoom( file, len ) ) {
		return qfalse;
	}
	for ( i = 1; i < 100; i++ ) {
		if ( i == 1 ) {
			Com_sprintf( file->path, sizeof( file->path ), "%s%c%s%s", file->dir, PATH_SEP, file->name, file->ext );
		} else {
			// another server's, in the same folder
			Com_sprintf( file->path, sizeof( file->path ), "%s%c%s-%i%s", file->dir, PATH_SEP, file->name, i, file->ext );
		}
#ifdef _WIN32
		file->fd = _open( file->path, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY | _O_NOINHERIT, _S_IREAD | _S_IWRITE );
#else
		file->fd = open( file->path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666 );
#endif
		if ( file->fd >= 0 ) {
#ifndef _WIN32
			flock( file->fd, LOCK_EX | LOCK_NB );
#endif
			file->nextOpen = svDemoOpen;
			svDemoOpen = file;
			return qtrue;
		}
		if ( errno != EEXIST ) {
			break;
		}
	}
	err = errno;
	Com_sprintf( why, sizeof( why ), "a file in %.150s can't be made (%.60s)", file->dir, strerror( err ) );
	SV_DemoWriteFailed( file, why );
	return qfalse;
}

/*
==================
SV_DemoWritePiece
==================
*/
static void SV_DemoWritePiece( svDemoFile_t *file, const byte *data, int len ) {
	char why[DEMO_WHY_SIZE];
	int done = 0, n, err;

	while ( done < len ) {
		errno = 0;
		n = write( file->fd, data + done, len - done );
		if ( n > 0 ) {
			done += n;
			continue;
		}
		if ( n < 0 && errno == EINTR ) {
			continue;
		}
		err = errno ? errno : ENOSPC;
		// back to the end of the last piece, which is the end of a message
#ifdef _WIN32
		_chsize( file->fd, (long)file->size );
#else
		if ( ftruncate( file->fd, file->size ) ) {
			// it ends in a message then: the player says that it was truncated
		}
#endif
		Com_sprintf( why, sizeof( why ), "%.180s can't be written (%.60s)", file->path, strerror( err ) );
		SV_DemoWriteFailed( file, why );
		return;
	}
	file->size += len;
	svDemoTotal += len;
}

/*
==================
SV_DemoDoJob
==================
*/
static void SV_DemoDoJob( svDemoJob_t *job ) {
	svDemoFile_t *file = job->file;

	if ( job->len < 0 ) {
		SV_DemoCloseFile( file );
		free( file );       // and the job in it
		return;
	}

	if ( !file->tried ) {
		file->tried = qtrue;
		if ( file->round != svDemoBadRound && SV_DemoCreate( file, job->len ) ) {
			SV_DemoWritePiece( file, ( (svDemoPiece_t *)job )->data, job->len );
		}
	} else if ( file->fd >= 0 && SV_DemoHasRoom( file, job->len ) ) {
		SV_DemoWritePiece( file, ( (svDemoPiece_t *)job )->data, job->len );
	}
	free( job );
}

/*
==================
SV_DemoWriter

The thread. It stays until the program ends. On a busy machine it is to wait
for a free processor: without that the system now and then runs it at once on
the server's own, and the tick that gave it work waits for it.
==================
*/
#ifdef _WIN32
static unsigned __stdcall SV_DemoWriter( void *unused ) {
#else
static void *SV_DemoWriter( void *unused ) {
#endif
	svDemoJob_t *job;
	int len;
#ifdef _WIN32
	SetThreadPriority( GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL );
#elif defined( SCHED_BATCH )
	struct sched_param param = { 0 };

	sched_setscheduler( 0, SCHED_BATCH, &param );   // 0: this thread
#endif

	SV_DemoLock();
	while ( 1 ) {
		while ( !svDemoShared.head ) {
#ifdef _WIN32
			SetEvent( svDemoIdle );
			SV_DemoUnlock();
			WaitForSingleObject( svDemoWake, INFINITE );
			SV_DemoLock();
#else
			pthread_cond_signal( &svDemoIdle );
			pthread_cond_wait( &svDemoWake, &svDemoLock );
#endif
		}
		job = svDemoShared.head;
		svDemoShared.head = job->next;
		if ( !svDemoShared.head ) {
			svDemoShared.tail = NULL;
		}
		svDemoShared.busy = qtrue;
		SV_DemoUnlock();

		len = MAX( job->len, 0 );
		SV_DemoDoJob( job );

		SV_DemoLock();
		svDemoShared.queued -= len;
		svDemoShared.busy = qfalse;
	}
	return 0;
}

/*
==================
SV_DemoStartWriter
==================
*/
static qboolean SV_DemoStartWriter( void ) {
	static qboolean started;
#ifdef _WIN32
	uintptr_t thread;

	if ( started ) {
		return qtrue;
	}
	if ( !svDemoWake ) {
		InitializeCriticalSection( &svDemoLock );
		svDemoWake = CreateEventA( NULL, FALSE, FALSE, NULL );
		svDemoIdle = CreateEventA( NULL, FALSE, FALSE, NULL );
	}
	thread = _beginthreadex( NULL, 256 * 1024, SV_DemoWriter, NULL, 0, NULL );
	if ( thread ) {
		CloseHandle( (HANDLE)thread );
		started = qtrue;
	}
#else
	pthread_t thread;
	pthread_attr_t attr;
	sigset_t blocked, before;

	if ( started ) {
		return qtrue;
	}
	// the signals to quit are the server's
	sigfillset( &blocked );
	sigdelset( &blocked, SIGSEGV );
	sigdelset( &blocked, SIGBUS );
	sigdelset( &blocked, SIGFPE );
	sigdelset( &blocked, SIGILL );
	pthread_sigmask( SIG_SETMASK, &blocked, &before );
	pthread_attr_init( &attr );
	pthread_attr_setstacksize( &attr, 256 * 1024 );
	pthread_attr_setdetachstate( &attr, PTHREAD_CREATE_DETACHED );
	started = pthread_create( &thread, &attr, SV_DemoWriter, NULL ) == 0;
	pthread_attr_destroy( &attr );
	pthread_sigmask( SIG_SETMASK, &before, NULL );
#endif
	return started;
}

/*
==================
SV_DemoQueue

Hands a job to the thread. qfalse when too much waits for it already.
==================
*/
static qboolean SV_DemoQueue( svDemoJob_t *job ) {
	const int len = MAX( job->len, 0 );

	job->next = NULL;
	SV_DemoLock();
	if ( len && svDemoShared.queued + len > DEMO_MAX_QUEUED ) {
		SV_DemoUnlock();
		return qfalse;
	}
	svDemoShared.keepDays = sv_demoKeepDays->integer;
	svDemoShared.maxBytes = (long long)sv_demoMaxMB->integer << 20;
	if ( svDemoShared.tail ) {
		svDemoShared.tail->next = job;
	} else {
		svDemoShared.head = job;
	}
	svDemoShared.tail = job;
	svDemoShared.queued += len;
#ifdef _WIN32
	SetEvent( svDemoWake );
#else
	pthread_cond_signal( &svDemoWake );
#endif
	SV_DemoUnlock();
	return qtrue;
}

/*
==================
SV_DemoWaitForWriter

Waits until the thread has nothing more to do, but for no longer than
DEMO_QUIT_MSEC
==================
*/
static qboolean SV_DemoWaitForWriter( void ) {
	const int start = Sys_Milliseconds();
	qboolean done;

	SV_DemoLock();
	while ( !( done = !svDemoShared.head && !svDemoShared.busy ) && Sys_Milliseconds() - start < DEMO_QUIT_MSEC ) {
#ifdef _WIN32
		SV_DemoUnlock();
		WaitForSingleObject( svDemoIdle, 50 );
		SV_DemoLock();
#else
		struct timeval now;
		struct timespec until;

		gettimeofday( &now, NULL );
		until.tv_sec = now.tv_sec + ( now.tv_usec + 50000 ) / 1000000;
		until.tv_nsec = ( now.tv_usec + 50000 ) % 1000000 * 1000;
		pthread_cond_timedwait( &svDemoIdle, &svDemoLock, &until );
#endif
	}
	SV_DemoUnlock();
	return done;
}

/*
=============================================================================

RECORDING

=============================================================================
*/

typedef enum {
	DEMO_NONE,
	DEMO_READY,     // the gamestate waits in memory for the player to enter the game
	DEMO_RUNNING    // in the file
} svDemoState_t;

// for each client slot
typedef struct {
	qboolean asked;             // svrecord: until the player leaves, or svstoprecord
	qboolean refused;           // svstoprecord: not by sv_autoRecordDemo, until the next map
	                            // or until they come back
	qboolean told;              // that they are recorded
	int challenge;              // the connection this is for
	int connectTime;

	svDemoState_t state;
	svDemoFile_t *file;
	svDemoPiece_t *piece;       // what isn't handed over yet, NULL if nothing
	int pieceTime;              // Sys_Milliseconds() it was begun
	int size;                   // of the demo so far

	int lastSequence;           // of the message written last
	int lastCommand;            // the newest server command in the file
	int lastSnapshot;           // the message number of the newest snapshot in it, 0 none
	struct {
		int number;
		unsigned entities;      // in the file's snapshots before it
	} snapshots[PACKET_BACKUP];
	unsigned entities;

	char *info;                 // DEMO_INFO_SIZE for the lines of text, NULL until needed
	int infoLen;
	qboolean infoBegun;         // the file has some
	int lastAcknowledged;       // the message noted last, the highest
} svDemo_t;

static svDemo_t svDemos[MAX_CLIENTS];
static qboolean svDemoWriterOn;
static qboolean svDemoUsed;     // svDemos has something in it
static qboolean svDemoClosed;   // the server ends
static int svDemoRound = 1;     // goes up with each map, and as svrecord tries again
static qboolean svDemoFailed;   // no recording for the rest of the round
static char svDemoWhy[DEMO_WHY_SIZE];
static int svDemoStartTime;     // svs.time the last one was begun in the middle of a map

static void SV_DemoEnd( svDemo_t *demo );

/*
==================
SV_DemoEndAll
==================
*/
static void SV_DemoEndAll( void ) {
	int i;

	for ( i = 0; i < MAX_CLIENTS; i++ ) {
		SV_DemoEnd( &svDemos[i] );
	}
}

/*
==================
SV_DemoFail

No demo can be recorded any more: end them all, until the next map or the
next svrecord
==================
*/
static void SV_DemoFail( const char *why ) {
	if ( svDemoFailed ) {
		return;
	}
	svDemoFailed = qtrue;
	Q_strncpyz( svDemoWhy, why, sizeof( svDemoWhy ) );
	Com_Printf( S_COLOR_YELLOW "WARNING: the demos of the players end: %s\n", why );
	SV_DemoEndAll();
}

/*
==================
SV_DemoHandOver

Gives the thread what a demo has in memory
==================
*/
static void SV_DemoHandOver( svDemo_t *demo ) {
	svDemoPiece_t *piece = demo->piece;

	if ( !piece ) {
		return;
	}
	demo->piece = NULL;
	piece->job.file = demo->file;
	if ( !SV_DemoQueue( &piece->job ) ) {
		free( piece );
		SV_DemoFail( "the disk doesn't keep up" );
	}
}

/*
==================
SV_DemoRoom

Where the next len bytes of a demo go, NULL if there is no memory
==================
*/
static byte *SV_DemoRoom( svDemo_t *demo, int len ) {
	if ( demo->piece && demo->piece->job.len + len > DEMO_PIECE_SIZE ) {
		SV_DemoHandOver( demo );
		if ( !demo->state ) {
			return NULL;
		}
	}
	if ( !demo->piece ) {
		demo->piece = malloc( sizeof( *demo->piece ) );
		if ( !demo->piece ) {
			SV_DemoFail( "out of memory" );
			return NULL;
		}
		demo->piece->job.len = 0;
		demo->pieceTime = Sys_Milliseconds();
	}
	return demo->piece->data + demo->piece->job.len;
}

/*
==================
SV_DemoWriteMessage

Adds a message to a demo, with its end, which the player's gets only as it
is sent (SV_Netchan_Transmit), and after that the lines of text that wait.
qfalse when it isn't in the demo.
==================
*/
static qboolean SV_DemoWriteMessage( svDemo_t *demo, int sequence, const msg_t *msg ) {
	byte *out = SV_DemoRoom( demo, 8 + MAX_MSGLEN );
	msg_t buf;
	int i, len;

	if ( !out ) {
		return qfalse;
	}

	buf = *msg;
	buf.data = out + 8;
	buf.maxsize = MAX_MSGLEN;
	Com_Memcpy( buf.data, msg->data, msg->cursize );
	MSG_WriteByte( &buf, svc_EOF );
	if ( buf.overflowed ) {
		return qfalse;
	}
	if ( !( buf.bit & 7 ) ) {
		// the bits end with a byte, and cursize counts the next one
		buf.data[buf.cursize - 1] = 0;
	}
	len = buf.cursize;

	if ( demo->infoLen && len + demo->infoLen + 2 + (int)strlen( DEMO_INFO_END ) <= MAX_MSGLEN ) {
		Com_Memcpy( buf.data + len, demo->info, demo->infoLen );
		len += demo->infoLen;
		buf.data[len++] = demo->infoLen & 255;
		buf.data[len++] = demo->infoLen >> 8;
		Com_Memcpy( buf.data + len, DEMO_INFO_END, strlen( DEMO_INFO_END ) );
		len += strlen( DEMO_INFO_END );
		demo->infoLen = 0;
	}

	i = LittleLong( sequence );
	Com_Memcpy( out, &i, 4 );
	i = LittleLong( len );
	Com_Memcpy( out + 4, &i, 4 );
	demo->piece->job.len += 8 + len;
	demo->size += 8 + len;
	demo->lastSequence = sequence;
	return qtrue;
}

/*
==================
SV_DemoWriteInfo

The lines of text in a message of their own
==================
*/
static void SV_DemoWriteInfo( const client_t *cl, svDemo_t *demo ) {
	byte data[64];
	msg_t msg;

	MSG_Init( &msg, data, sizeof( data ) );
	MSG_WriteLong( &msg, cl->lastClientCommand );
	SV_DemoWriteMessage( demo, demo->lastSequence, &msg );
}

/*
==================
SV_DemoAddInfo

Adds a line of text for the player's next message
==================
*/
static void QDECL __attribute__ ( ( format( printf, 3, 4 ) ) ) SV_DemoAddInfo( const client_t *cl, svDemo_t *demo, const char *fmt, ... ) {
	char line[DEMO_INFO_LINE];
	va_list argptr;
	int len;

	if ( !demo->info ) {
		demo->info = malloc( DEMO_INFO_SIZE );
		if ( !demo->info ) {
			return;
		}
	}
	if ( !demo->infoBegun ) {
		// what the lines look like, should that ever change
		demo->infoBegun = qtrue;
		demo->infoLen = Com_sprintf( demo->info, DEMO_INFO_SIZE, "wolfosp %i\n", DEMO_INFO_VERSION );
	}

	va_start( argptr, fmt );
	Q_vsnprintf( line, sizeof( line ) - 1, fmt, argptr );
	va_end( argptr );
	len = strlen( line );
	line[len++] = '\n';

	if ( demo->infoLen + len > DEMO_INFO_SIZE ) {
		SV_DemoWriteInfo( cl, demo );
		if ( demo->state != DEMO_RUNNING || demo->infoLen ) {
			return;
		}
	}
	Com_Memcpy( demo->info + demo->infoLen, line, len );
	demo->infoLen += len;
}

/*
==================
SV_DemoEnd

Ends a slot's demo, if there is one
==================
*/
static void SV_DemoEnd( svDemo_t *demo ) {
	byte *out;

	if ( demo->state == DEMO_RUNNING ) {
		if ( demo->infoLen && !svDemoFailed ) {
			SV_DemoWriteInfo( &svs.clients[demo - svDemos], demo );
		}
		if ( !svDemoFailed && ( out = SV_DemoRoom( demo, 8 ) ) != NULL ) {
			Com_Memset( out, 0xff, 8 );     // no message: the end
			demo->piece->job.len += 8;
			SV_DemoHandOver( demo );
		}
	}
	if ( demo->state == DEMO_NONE ) {
		return;             // none, or one that failed just now
	}
	demo->state = DEMO_NONE;
	free( demo->piece );
	demo->piece = NULL;
	if ( demo->file ) {
		demo->file->end.len = -1;
		demo->file->end.file = demo->file;
		SV_DemoQueue( &demo->file->end );
		demo->file = NULL;
	}
	free( demo->info );
	demo->info = NULL;
	demo->infoLen = 0;
}

/*
==================
SV_DemoPrepare

Begins a demo with the gamestate, in memory: no file is made for one who
doesn't get into the game. sent: the gamestate that goes to the player now,
NULL in the middle of a map.
==================
*/
static void SV_DemoPrepare( client_t *cl, svDemo_t *demo, int sequence, const msg_t *sent ) {
	byte data[MAX_MSGLEN];
	msg_t msg;

	demo->state = DEMO_READY;
	demo->size = 0;
	demo->lastCommand = cl->reliableSequence;
	demo->lastSnapshot = 0;
	demo->entities = 0;
	Com_Memset( demo->snapshots, 0, sizeof( demo->snapshots ) );
	demo->infoLen = 0;
	demo->infoBegun = qfalse;
	demo->lastAcknowledged = 0;

	// the player's has the commands that wait before the gamestate, which are
	// from the last map: the demo would begin with them
	if ( !sent || cl->reliableAcknowledge != cl->reliableSequence ) {
		MSG_Init( &msg, data, sizeof( data ) );
		MSG_WriteLong( &msg, cl->lastClientCommand );
		SV_WriteGamestate( cl, &msg );
		sent = &msg;
	}
	if ( sent->overflowed || !SV_DemoWriteMessage( demo, sequence, sent ) ) {
		SV_DemoFail( "its gamestate is too long" );     // for the players too
	}
}

/*
==================
SV_DemoFileName

sv-DATE-TIME-MAP-SLOT-PLAYER, of letters, digits, - and _ only, and short
enough for RtCW 1.41 with demos/ and the extension (MAX_QPATH).
SV_DemoIsOurName knows them by that.
==================
*/
static void SV_DemoCleanName( const char *from, char *to, int size, const char *none ) {
	int len = 0;

	for ( ; *from && len < size - 1; from++ ) {
		if ( Q_IsColorString( from ) ) {
			from++;
		} else if ( ( *from >= 'a' && *from <= 'z' ) || ( *from >= 'A' && *from <= 'Z' )
					|| ( *from >= '0' && *from <= '9' ) ) {
			to[len++] = *from;
		} else if ( len && to[len - 1] != '_' ) {
			to[len++] = '_';
		}
	}
	while ( len && to[len - 1] == '_' ) {
		len--;
	}
	to[len] = '\0';
	if ( !len ) {
		Q_strncpyz( to, none, size );
	}
}

static void SV_DemoFileName( const client_t *cl, char *name, int size ) {
	static struct {
		char name[MAX_QPATH];
		int count;
	} last[MAX_CLIENTS];
	const int slot = cl - svs.clients;
	char map[17], player[13];
	qtime_t now;

	Com_Memset( &now, 0, sizeof( now ) );
	Com_RealTime( &now );
	SV_DemoCleanName( sv_mapname->string, map, sizeof( map ), "map" );
	SV_DemoCleanName( cl->name, player, sizeof( player ), "player" );
	Com_sprintf( name, size, "sv-%04i%02i%02i-%02i%02i%02i-%s-%02i-%s", now.tm_year + 1900, now.tm_mon + 1, now.tm_mday,
				 now.tm_hour, now.tm_min, now.tm_sec, map, slot, player );

	// another one in the same second
	if ( !strcmp( name, last[slot].name ) ) {
		Q_strcat( name, size, va( "-%i", ++last[slot].count ) );
	} else {
		Q_strncpyz( last[slot].name, name, sizeof( last[slot].name ) );
		last[slot].count = 1;
	}
}

/*
==================
SV_DemoStart

The player is in the game: the demo gets its file
==================
*/
static qboolean SV_DemoStart( const client_t *cl, svDemo_t *demo ) {
	svDemoFile_t *file;

	if ( !svDemoWriterOn ) {
		svDemoWriterOn = SV_DemoStartWriter();
		if ( !svDemoWriterOn ) {
			SV_DemoFail( "the thread that writes them can't be started" );
			return qfalse;
		}
	}
	file = calloc( 1, sizeof( *file ) );
	if ( !file ) {
		SV_DemoFail( "out of memory" );
		return qfalse;
	}
	file->fd = -1;
	file->round = svDemoRound;
	Q_strncpyz( file->home, FS_BuildOSPath( Cvar_VariableString( "fs_homepath" ), "", "" ), sizeof( file->home ) );
	Q_strncpyz( file->dir, FS_BuildOSPath( Cvar_VariableString( "fs_homepath" ), "", DEMO_DIR ), sizeof( file->dir ) );
	SV_DemoFileName( cl, file->name, sizeof( file->name ) );
#ifdef LEGACY_PROTOCOL
	Com_sprintf( file->ext, sizeof( file->ext ), ".%s%i", DEMOEXT, PROTOCOL_LEGACY_VERSION );
#else
	Com_sprintf( file->ext, sizeof( file->ext ), ".%s%i", DEMOEXT, PROTOCOL_VERSION );
#endif
	demo->file = file;
	demo->state = DEMO_RUNNING;
	if ( demo->asked ) {
		Com_Printf( "Recording %s" S_COLOR_WHITE " to %s/%s%s\n", cl->name, DEMO_DIR, file->name, file->ext );
	} else {
		Com_DPrintf( "Recording %s" S_COLOR_WHITE " to %s/%s%s\n", cl->name, DEMO_DIR, file->name, file->ext );
	}
	return qtrue;
}

/*
==================
SV_DemoWanted
==================
*/
static qboolean SV_DemoWanted( const client_t *cl, const svDemo_t *demo ) {
	return !svDemoClosed && !svDemoFailed && cl->netchan.remoteAddress.type != NA_BOT
		   && ( demo->asked || ( sv_autoRecordDemo->integer && !demo->refused ) );
}

/*
==================
SV_DemoOfClient

A client's place in svDemos. The demo of an earlier connection ends there,
but not what svrecord and svstoprecord asked for: one who comes back into
their own place without leaving it (SV_DirectConnect) is the same player.
==================
*/
static svDemo_t *SV_DemoOfClient( const client_t *cl ) {
	svDemo_t *demo = &svDemos[cl - svs.clients];

	if ( demo->challenge != cl->challenge || demo->connectTime != cl->lastConnectTime ) {
		SV_DemoEnd( demo );
		demo->told = qfalse;
		demo->challenge = cl->challenge;
		demo->connectTime = cl->lastConnectTime;
		svDemoUsed = qtrue;
	}
	return demo;
}

/*
==================
SV_DemoNextSequence

The number the message that is sent now gets: those that still wait go first
==================
*/
static int SV_DemoNextSequence( const client_t *cl ) {
	return cl->netchan.outgoingSequence + ( cl->netchan.unsentFragments ? 1 : 0 ) + SV_Netchan_QueueLength( cl );
}

/*
==================
SV_DemoGamestate

A gamestate goes to a client: a new demo begins with it. One begun with an
earlier gamestate is over: the player didn't get that one, or had to load
the map again after a download.
==================
*/
void SV_DemoGamestate( client_t *cl, const msg_t *msg ) {
	svDemo_t *demo;

	if ( !svDemoUsed && !sv_autoRecordDemo->integer ) {
		return;
	}
	demo = SV_DemoOfClient( cl );
	SV_DemoEnd( demo );
	if ( SV_DemoWanted( cl, demo ) ) {
		svDemoUsed = qtrue;
		SV_DemoPrepare( cl, demo, SV_DemoNextSequence( cl ), msg );
	}
}

/*
==================
SV_DemoHasSnapshot

Whether a demo's player can build the next snapshot on this message's
==================
*/
static qboolean SV_DemoHasSnapshot( const svDemo_t *demo, int number ) {
	const int i = number & PACKET_MASK;

	return number > 0 && demo->snapshots[i].number == number
		   && demo->entities - demo->snapshots[i].entities <= DEMO_MAX_ENTITIES;
}

/*
==================
SV_DemoDeltaFrames

How many messages back the newest snapshot in a demo is, to build the next
one on it, 0 if that can't be. As SV_DeltaFrames for the client.
==================
*/
static int SV_DemoDeltaFrames( const client_t *cl, const svDemo_t *demo, int sequence ) {
	const int last = demo->lastSnapshot;

	if ( !SV_DemoHasSnapshot( demo, last ) || sequence - last >= PACKET_BACKUP - 3
		 || cl->frames[last & PACKET_MASK].first_entity <= svs.nextSnapshotEntities - svs.numSnapshotEntities ) {
		return 0;
	}
	return sequence - last;
}

/*
==================
SV_DemoWriteCommands

Adds the server commands the player has acknowledged that aren't in the
demo: those sent while they loaded the map. The later ones are in the
player's message.
==================
*/
static void SV_DemoWriteCommands( const client_t *cl, svDemo_t *demo ) {
	byte data[MAX_MSGLEN];
	msg_t msg;
	int i;

	i = MAX( demo->lastCommand, cl->reliableSequence - MAX_RELIABLE_COMMANDS ) + 1;
	while ( i <= cl->reliableAcknowledge ) {
		MSG_Init( &msg, data, sizeof( data ) );
		MSG_WriteLong( &msg, cl->lastClientCommand );
		for ( ; i <= cl->reliableAcknowledge && msg.cursize < MAX_MSGLEN / 2; i++ ) {
			MSG_WriteByte( &msg, svc_serverCommand );
			MSG_WriteLong( &msg, i );
			MSG_WriteString( &msg, cl->reliableCommands[ i & ( MAX_RELIABLE_COMMANDS - 1 ) ] );
		}
		if ( !SV_DemoWriteMessage( demo, demo->lastSequence, &msg ) ) {
			return;
		}
	}
}

/*
==================
SV_DemoSnapshot

A snapshot goes to a client, with its server commands and without the voice
chat. deltaFrames: how many messages back the one is that it builds on, 0 if
on none. The demo's own one is made where it can't use the player's, or
where the player's builds on nothing and is much longer than it need be: a
player who is gone gets such ones until sv_timeout.
==================
*/
void SV_DemoSnapshot( client_t *cl, const msg_t *msg, int deltaFrames ) {
	const int sequence = cl->netchan.outgoingSequence;
	svDemo_t *demo;
	byte data[MAX_MSGLEN];
	msg_t own;
	int ownDelta;

	if ( !svDemoUsed && !sv_autoRecordDemo->integer ) {
		return;
	}
	demo = SV_DemoOfClient( cl );
	if ( !demo->state && !SV_DemoWanted( cl, demo ) ) {
		return;
	}
	// not in the game, put there by a map_restart while it loads the map, or
	// put there for this snapshot and about to be dropped, as its pk3 files
	// are the wrong ones (SV_VerifyPaks_f)
	if ( cl->state != CS_ACTIVE || cl->enteredByRestart || ( cl->gotCP && !cl->pureAuthentic ) ) {
		return;
	}
	// too long, so the player gets an empty message. And one sent past
	// others is the server's last one (SV_FinalMessage)
	if ( msg->overflowed || cl->netchan.unsentFragments || cl->netchan_start_queue ) {
		return;
	}

	if ( demo->state == DEMO_NONE ) {
		// in the middle of a map: one player each tick, as a gamestate takes a
		// while to make
		if ( svDemoStartTime == svs.time ) {
			return;
		}
		svDemoStartTime = svs.time;
		svDemoUsed = qtrue;
		SV_DemoPrepare( cl, demo, sequence - 1, NULL );
		if ( !demo->state ) {
			return;
		}
	}
	if ( demo->state == DEMO_READY && !SV_DemoStart( cl, demo ) ) {
		return;
	}

	if ( !deltaFrames || !SV_DemoHasSnapshot( demo, sequence - deltaFrames ) ) {
		ownDelta = SV_DemoDeltaFrames( cl, demo, sequence );
		if ( ownDelta || deltaFrames ) {
			MSG_Init( &own, data, sizeof( data ) );
			MSG_WriteLong( &own, cl->lastClientCommand );
			SV_UpdateServerCommandsToClient( cl, &own );
			SV_WriteSnapshotToClient( cl, &own, ownDelta );
			if ( own.overflowed ) {
				return;
			}
			msg = &own;
		}
	}

	SV_DemoWriteCommands( cl, demo );
	if ( !demo->state || !SV_DemoWriteMessage( demo, sequence, msg ) ) {
		return;     // no memory, or the disk
	}

	demo->lastCommand = cl->reliableSequence;
	demo->lastSnapshot = sequence;
	demo->snapshots[sequence & PACKET_MASK].number = sequence;
	demo->snapshots[sequence & PACKET_MASK].entities = demo->entities;
	demo->entities += cl->frames[sequence & PACKET_MASK].num_entities;

	// (the next snapshot begins the new one)
	if ( demo->size >= DEMO_MAX_FILE ) {
		SV_DemoEnd( demo );
	}
}

/*
==================
SV_DemoAcknowledged

The client has told which message it got last: with sv_demoInfo the demo
notes each once, so that the ones that were lost can be seen:
"ack MESSAGE TIME", the message's number and the server time it was told at.
A lower number than the last comes from no game: noted, it would let a
client fill the disk by going back and forth.
==================
*/
void SV_DemoAcknowledged( const client_t *cl ) {
	svDemo_t *demo = &svDemos[cl - svs.clients];

	if ( demo->state != DEMO_RUNNING || !sv_demoInfo->integer || cl->messageAcknowledge <= demo->lastAcknowledged
		 || demo->connectTime != cl->lastConnectTime || demo->challenge != cl->challenge ) {
		return;
	}
	demo->lastAcknowledged = cl->messageAcknowledge;
	SV_DemoAddInfo( cl, demo, "ack %i %i", cl->messageAcknowledge, sv.time );
}

/*
==================
SV_DemoGameInfo

The game module's line of text for a player's demo (G_DEMO_INFO in
game/g_public.h): "game TIME TEXT", with the server time. It goes into that
demo only, never to a player. qfalse when there is no demo, or sv_demoInfo
is 0; with no text the game only asks whether it is worth making one.
==================
*/
qboolean SV_DemoGameInfo( int clientNum, const char *text ) {
	char line[DEMO_INFO_LINE];
	const client_t *cl;
	svDemo_t *demo;
	int i;

	if ( clientNum < 0 || clientNum >= sv_maxclients->integer || !svs.clients ) {
		return qfalse;
	}
	cl = &svs.clients[clientNum];
	demo = &svDemos[clientNum];
	if ( demo->state != DEMO_RUNNING || !sv_demoInfo->integer || cl->state != CS_ACTIVE
		 || demo->connectTime != cl->lastConnectTime || demo->challenge != cl->challenge ) {
		return qfalse;
	}
	if ( !text ) {
		return qtrue;
	}
	for ( i = 0; text[i] && i < (int)sizeof( line ) - 1; i++ ) {
		line[i] = (byte)text[i] < ' ' ? ' ' : text[i];      // one line
	}
	line[i] = '\0';
	SV_DemoAddInfo( cl, demo, "game %i %s", sv.time, line );
	return demo->state == DEMO_RUNNING;
}

/*
==================
SV_DemoNews

What the thread has to say
==================
*/
static void SV_DemoNews( void ) {
	char why[DEMO_WHY_SIZE];
	qboolean failed, current = qfalse;
	int deleted;

	if ( !svDemoWriterOn ) {
		return;
	}
	SV_DemoLock();
	failed = svDemoShared.failed;
	if ( failed ) {
		Q_strncpyz( why, svDemoShared.why, sizeof( why ) );
		svDemoShared.failed = qfalse;
		current = svDemoShared.failedRound == svDemoRound;
	}
	deleted = svDemoShared.deleted;
	svDemoShared.deleted = 0;
	SV_DemoUnlock();

	if ( deleted ) {
		Com_Printf( "%i old demo%s deleted from %s (sv_demoKeepDays, sv_demoMaxMB)\n", deleted, deleted == 1 ? "" : "s", DEMO_DIR );
	}
	if ( current ) {
		SV_DemoFail( why );
	} else if ( failed ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: the demos before these miss their end: %s\n", why );
	}
}

/*
==================
SV_DemoFrame

Before the snapshots: end the demos of those who left, tell the others that
they are recorded, and hand over what has waited for long
==================
*/
void SV_DemoFrame( void ) {
	const int now = Sys_Milliseconds();
	client_t *cl;
	svDemo_t *demo;
	int i;

	SV_DemoNews();
	if ( !svDemoUsed ) {
		return;
	}

	for ( i = 0; i < MAX_CLIENTS; i++ ) {
		demo = &svDemos[i];
		cl = &svs.clients[i];
		if ( i >= sv_maxclients->integer || cl->state < CS_CONNECTED || cl->netchan.remoteAddress.type == NA_BOT ) {
			SV_DemoEnd( demo );
			Com_Memset( demo, 0, sizeof( *demo ) );
			continue;
		}
		demo = SV_DemoOfClient( cl );
		if ( !demo->state ) {
			continue;
		}
		// CS_CONNECTED: a new gamestate is to come
		if ( cl->state == CS_CONNECTED || !SV_DemoWanted( cl, demo ) ) {
			SV_DemoEnd( demo );
			continue;
		}
		if ( demo->piece && demo->state == DEMO_RUNNING && now - demo->pieceTime >= DEMO_PIECE_MSEC ) {
			SV_DemoHandOver( demo );
		}
		if ( demo->state == DEMO_RUNNING && !demo->told ) {
			demo->told = qtrue;
			SV_SendServerCommand( cl, "chat \"console: " S_COLOR_YELLOW "This server records a demo of you: what you see, "
								  "with team chat and private messages.\"" );
		}
	}
}

/*
==================
SV_DemoClose

The server ends: no demo gets its last messages, with which playing the
demo would end in an error (SV_FinalMessage)
==================
*/
void SV_DemoClose( void ) {
	SV_DemoEndAll();
	svDemoClosed = qtrue;       // until SV_DemoMapStart
}

/*
==================
SV_DemoMapStart

A map is loaded
==================
*/
void SV_DemoMapStart( void ) {
	int i;

	SV_DemoEndAll();
	svDemoFailed = qfalse;
	svDemoRound++;
	svDemoClosed = qfalse;
	for ( i = 0; i < MAX_CLIENTS; i++ ) {
		svDemos[i].refused = qfalse;
	}
}

/*
==================
SV_DemoShutdown

The server ends: wait for the files, as the program may end too. Before
anything of the server's is freed: when the window of a server on Windows is
closed, this runs in a thread of its own (CON_CtrlHandler), the main one goes
on, and may crash and end the program as soon as the players are gone
==================
*/
void SV_DemoShutdown( void ) {
	if ( svDemoWriterOn && !SV_DemoWaitForWriter() ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: the last of the players' demos may be missing: the disk doesn't keep up\n" );
	}
	SV_DemoNews();
	Com_Memset( svDemos, 0, sizeof( svDemos ) );
	svDemoUsed = qfalse;
}

/*
=============================================================================

COMMANDS AND SETTINGS

=============================================================================
*/

/*
==================
SV_DemoList

Who is recorded
==================
*/
static void SV_DemoList( void ) {
	const client_t *cl;
	const svDemo_t *demo;
	const char *what;
	int i, size;

	Com_Printf( S_COLOR_CYAN "cl player                  KB demo\n" );
	Com_Printf( S_COLOR_CYAN "-- ---------------- --------- ----\n" );
	for ( i = 0, cl = svs.clients, demo = svDemos; i < sv_maxclients->integer; i++, cl++, demo++ ) {
		if ( cl->state < CS_CONNECTED || cl->netchan.remoteAddress.type == NA_BOT ) {
			continue;
		}
		size = 0;
		if ( demo->state == DEMO_RUNNING ) {
			what = va( S_COLOR_GREEN "%s/%s%s", DEMO_DIR, demo->file->name, demo->file->ext );
			size = demo->size >> 10;
		} else if ( SV_DemoWanted( cl, demo ) ) {
			what = "once the player is in the game";
		} else {
			what = "no";
		}
		Com_Printf( "%2i %s" S_COLOR_WHITE "%*s %9i %s\n", i, cl->name, MAX( 16 - Q_PrintStrlen( cl->name ), 0 ), "", size, what );
	}
	if ( svDemoFailed ) {
		Com_Printf( S_COLOR_YELLOW "No more demos on this map: %s\n", svDemoWhy );
	}
}

/*
==================
SV_DemoCommand

svrecord and svstoprecord, with a player (as the kick command finds them),
a slot's number or all
==================
*/
static void SV_DemoCommand( qboolean record ) {
	client_t *cl, *only = NULL;
	svDemo_t *demo;
	int i, count = 0;

	if ( !com_sv_running->integer ) {
		Com_Printf( "Server is not running.\n" );
		return;
	}
	if ( Cmd_Argc() != 2 ) {
		SV_DemoList();
		Com_Printf( "usage: %s <player or number>, or %s all\n", Cmd_Argv( 0 ), Cmd_Argv( 0 ) );
		return;
	}
	if ( Q_stricmp( Cmd_Argv( 1 ), "all" ) ) {
		only = SV_GetPlayerByHandle();
		if ( !only ) {
			return;
		}
		if ( only->netchan.remoteAddress.type == NA_BOT ) {
			Com_Printf( "Bots can't be recorded: nothing is sent to them.\n" );
			return;
		}
	}
	if ( record && svDemoFailed ) {
		svDemoFailed = qfalse;      // try again
		svDemoRound++;
	}
	for ( i = 0, cl = svs.clients; i < sv_maxclients->integer; i++, cl++ ) {
		if ( cl->state < CS_CONNECTED || cl->netchan.remoteAddress.type == NA_BOT || ( only && cl != only ) ) {
			continue;
		}
		demo = SV_DemoOfClient( cl );
		if ( record ) {
			if ( demo->state == DEMO_RUNNING && only ) {
				Com_Printf( "%s" S_COLOR_WHITE " is recorded already, to %s/%s%s\n", cl->name, DEMO_DIR, demo->file->name, demo->file->ext );
			}
			demo->asked = qtrue;
			demo->refused = qfalse;
		} else {
			if ( demo->state == DEMO_RUNNING ) {
				Com_Printf( "Stopped %s/%s%s\n", DEMO_DIR, demo->file->name, demo->file->ext );
			}
			demo->asked = qfalse;
			demo->refused = qtrue;
			demo->told = qfalse;
			SV_DemoEnd( demo );
		}
		count++;
	}
	svDemoUsed = qtrue;
	if ( !count ) {
		Com_Printf( "No players are on the server.\n" );
	}
}

static void SV_DemoRecord_f( void ) {
	SV_DemoCommand( qtrue );
}

static void SV_DemoStopRecord_f( void ) {
	SV_DemoCommand( qfalse );
}

/*
==================
SV_InitDemos
==================
*/
void SV_InitDemos( void ) {
	sv_autoRecordDemo = Cvar_Get( "sv_autoRecordDemo", "0", CVAR_ARCHIVE );
	Cvar_CheckRange( sv_autoRecordDemo, 0, 1, qtrue );
	sv_demoInfo = Cvar_Get( "sv_demoInfo", "0", CVAR_ARCHIVE );
	Cvar_CheckRange( sv_demoInfo, 0, 1, qtrue );
	sv_demoKeepDays = Cvar_Get( "sv_demoKeepDays", "30", CVAR_ARCHIVE );
	Cvar_CheckRange( sv_demoKeepDays, 0, 3650, qtrue );
	sv_demoMaxMB = Cvar_Get( "sv_demoMaxMB", "10240", CVAR_ARCHIVE );
	Cvar_CheckRange( sv_demoMaxMB, 0, 16 << 20, qtrue );
	// the number of the game module's call (game/g_public.h)
	Cvar_Get( "sv_demoInfoCall", va( "%i", G_DEMO_INFO ), CVAR_ROM );

	Cmd_AddCommand( "svrecord", SV_DemoRecord_f );
	Cmd_AddCommand( "svstoprecord", SV_DemoStopRecord_f );
}
