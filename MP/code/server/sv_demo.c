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
WolfOSP: demos recorded on the server (sv_demo.c): of the players, and of the
whole match

One normal demo for each recorded player and round, made of what the server
sent them: the gamestate, then every snapshot with its server commands, as
CL_Record_f and CL_WriteDemoMessage (client/cl_main.c) write them. The names
end in .dm_60, RtCW 1.41's: what differs between the protocols (the voice
chat, the netchan's encoding) isn't in them.

A message is copied as it was sent. Only where a demo couldn't be played
from it, would grow for nothing, or would show others what isn't for them, is
it written anew for the file, and the player's own is left as it is
(SV_DemoSnapshot):
- it builds on one from before the recording began, or from while the
  player loaded the map (those aren't in the file)
- it builds on none, as a player's who doesn't answer any more
- it repeats many server commands, which the player hasn't acknowledged
- the player acknowledged some before they were sent, as no client of the
  game does
- it has team chat or a private message in it (unless sv_demoTeamChat is 1)

The demo of the match is nobody's: the server makes it as if one more client,
a spectator, looked on and got everything, every player with their health and
what else only they are told (SV_DemoMatchPlayer), and the table of the scores
(SV_DemoMatchScores).

A round is what the game's gamestate cvar says it is (SV_DemoRounds). With
the round stats (sv_ospstats.c) the demos of a round can go to the stats
site: SV_DemoOfRound and SV_DemoSendRound say which, and the files follow
once they are written (SV_DemoSettle).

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

Text of the game module's that is about no single demo goes into a text file
for each round, whether demos are recorded or not (SV_DemoShotsLine). It is
written, named and deleted as the demos are, and never sent.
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
#include <sys/resource.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#define DEMO_DIR            "svdemos"       // in the game folder of the home path, with a folder for each server in it
#define DEMO_PIECE_SIZE     ( 64 * 1024 )   // what the thread gets at a time: the longest message fits
#define DEMO_PIECE_MSEC     10000           // and after this long, so that a crash loses no more
#define DEMO_MAX_QUEUED     ( 32 << 20 )    // the most that waits for the disk; the game's text gives way at half of it
#define DEMO_MAX_FILE       ( 1 << 30 )     // a longer one goes on in a new file
#define DEMO_MIN_FREE       ( 100 << 20 )   // what stays free on the disk
#define DEMO_CLEAN_SECS     60              // the folder is looked through no more often for a new file
#define DEMO_QUIT_MSEC      5000            // the longest the server's end waits for the disk
#define DEMO_WHY_SIZE       512             // for why a file can't be written
#define DEMO_INFO_SIZE      8192            // the lines that wait for the player's next message
#define DEMO_INFO_LINE      1024            // the longest line
#define DEMO_INFO_END       "WOSP"
#define DEMO_INFO_VERSION   1
#define DEMO_SHOTS_EXT      ".txt"
#define DEMO_ROUND_BEFORE   5000            // a round's demos begin this long before it, when there is a countdown
#define DEMO_ROUND_AFTER    5000            // and end this long after it, at the latest
#define DEMO_REPEATED       8               // the most commands a message of the player's has that were in the one before
#define DEMO_MATCH          MAX_CLIENTS     // the match's place in svDemos, after the players'
#define DEMO_SHOTS          ( MAX_CLIENTS + 1 ) // for SV_DemoNewFile: the game's text file
#define DEMO_MATCH_MSEC     50              // between its snapshots
#define DEMO_MATCH_SCORES   2000            // and between two tables of the scores
#define DEMO_MATCH_COMMANDS 64              // the most server commands in one of its messages
#define DEMO_MATCH_WAITING  1024            // and the most that wait for one

// RtCW 1.41 keeps the entities of the last snapshots in 2048 places, and
// can't build on one whose entities it has written over (WolfOSP has 8192)
#define DEMO_MAX_ENTITIES   ( 2048 - MAX_SNAPSHOT_ENTITIES )

static cvar_t *sv_autoRecordDemo;
static cvar_t *sv_autoRecordMatch;
static cvar_t *sv_demoTeamChat;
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

// what the thread has to do
typedef enum {
	DEMO_JOB_WRITE,             // a piece
	DEMO_JOB_END,               // the end of a file
	DEMO_JOB_LOAD,              // read a demo that goes to the stats site
	DEMO_JOB_FLUSH              // put a file through to the disk
} svDemoJobType_t;

typedef struct svDemoJob_s {
	struct svDemoJob_s *next;
	svDemoJobType_t type;
	struct svDemoFile_s *file;
	int len;                    // of the bytes after it, 0 without any
} svDemoJob_t;

typedef struct {
	svDemoJob_t job;
	byte data[DEMO_PIECE_SIZE];
} svDemoPiece_t;

typedef struct {
	svDemoJob_t job;
	char path[MAX_OSPATH];
} svDemoFlush_t;

// a demo's file. The server makes it, and it is the thread's from the first
// job on (the names stay as they are, so the server may read them)
typedef struct svDemoFile_s {
	svDemoJob_t end;            // the job that ends it
	char home[MAX_OSPATH];      // the game folder in the home path
	char top[MAX_OSPATH];       // DEMO_DIR in it
	char dir[MAX_OSPATH];       // and this server's folder in that
	char folder[MAX_QPATH + 16];    // the same for the console: svdemos/27960
	char name[MAX_QPATH];       // the file's, without its extension
	char ext[16];
	int batch;                  // svDemoBatch it was made in
	qboolean discard;           // delete it when it ends
	qboolean text;              // not a demo: the game's text file

	// the server's, for a demo that may go to the stats site
	struct svDemoFile_s *nextEnded;
	qboolean kept;              // it may: the server frees it, not the thread
	qboolean match;             // the match's, not a player's
	int part;                   // svDemoPart it was made in
	char id[33];                // the player's OSP id, "" unknown
	qboolean named;             // the round's stats say that it follows

	// the thread's
	struct svDemoFile_s *nextOpen;
	char path[MAX_OSPATH + MAX_QPATH + 32];
	qboolean tried;             // to make it
	qboolean made;              // it is there
	int fd;                     // -1 when there is none, or no more
	long long size;
	qboolean closed;            // done with (under the lock)
	qboolean whole;             // and everything is in it
} svDemoFile_t;

// a demo that the thread reads, to be sent
struct svDemoLoad_s {
	svDemoJob_t job;
	char path[MAX_OSPATH + MAX_QPATH + 2];
	int maxBytes;
	byte *data;                 // the thread's until it is done (under the lock)
	int len;
	char why[128];              // there is no data
	qboolean again;             // and there may be another time
	qboolean done;
	qboolean unwanted;          // the thread frees it
};

static struct {
	svDemoJob_t *head, *tail;
	int queued;                 // bytes that wait
	qboolean busy;              // the thread is at a job
	qboolean flushing;          // which is to put a file through to the disk
	qboolean ending;            // the server waits for the thread: no more of those
	qboolean failed;            // a file of failedBatch couldn't be written
	int failedBatch;
	char why[DEMO_WHY_SIZE];    // the reason
	int deleted;                // old files since the server last asked
	char folder[MAX_QPATH + 16];    // and from where, for the console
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
static int svDemoBadBatch;      // nothing more is written of this svDemoBatch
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
SV_DemoNameType

Whether a file's name is one SV_DemoFileName and SV_DemoCreate make:
sv-YYYYMMDD-HHMMSS-MAP-NN-PLAYER.dm_60, sv-YYYYMMDD-HHMMSS-MAP-match.dm_60 or
sv-YYYYMMDD-HHMMSS-MAP-shots.txt, with -r1 or -r2 after MAP in a stopwatch
round, or with -2 and so on at the end. One with more than that was given a
name by someone, who wants to keep it.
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

typedef enum {
	DEMO_NAME_NONE,
	DEMO_NAME_DEMO,
	DEMO_NAME_SHOTS
} svDemoNameType_t;

static svDemoNameType_t SV_DemoNameType( const char *name ) {
	static const char start[] = "sv-00000000-000000-";
	svDemoNameType_t type = DEMO_NAME_DEMO;
	const char *p, *q;
	int i;

	if ( strlen( name ) >= MAX_QPATH ) {
		return DEMO_NAME_NONE;
	}
	for ( i = 0; start[i]; i++ ) {
		if ( start[i] == '0' ? name[i] < '0' || name[i] > '9' : name[i] != start[i] ) {
			return DEMO_NAME_NONE;
		}
	}
	p = name + i;
	q = SV_DemoSkipWord( p );               // the map
	if ( q == p || *q != '-' ) {
		return DEMO_NAME_NONE;
	}
	p = q + 1;
	if ( p[0] == 'r' && ( p[1] == '1' || p[1] == '2' ) && p[2] == '-' ) {
		p += 3;                             // the round
	}
	if ( !strncmp( p, "match", 5 ) ) {
		q = p + 5;
	} else if ( !strncmp( p, "shots", 5 ) ) {
		q = p + 5;
		type = DEMO_NAME_SHOTS;
	} else {
		q = SV_DemoSkipDigits( p );         // the slot
		if ( q != p + 2 || *q != '-' ) {
			return DEMO_NAME_NONE;
		}
		p = q + 1;
		q = SV_DemoSkipWord( p );           // the player
		if ( q == p ) {
			return DEMO_NAME_NONE;
		}
	}
	while ( *q == '-' ) {
		p = q + 1;
		q = SV_DemoSkipDigits( p );
		if ( q == p ) {
			return DEMO_NAME_NONE;
		}
	}
	if ( type == DEMO_NAME_SHOTS ) {
		return strcmp( q, DEMO_SHOTS_EXT ) ? DEMO_NAME_NONE : type;
	}
	if ( strncmp( q, "." DEMOEXT, strlen( "." DEMOEXT ) ) ) {
		return DEMO_NAME_NONE;
	}
	p = q + strlen( "." DEMOEXT );
	q = SV_DemoSkipDigits( p );
	return q != p && !*q ? type : DEMO_NAME_NONE;
}

// a demo, which may go to the stats site
qboolean SV_DemoIsOurName( const char *name ) {
	return SV_DemoNameType( name ) == DEMO_NAME_DEMO;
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

The server's own files in a folder, the oldest first: *num of them, to be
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
		if ( !SV_DemoNameType( found.cFileName ) || ( found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY )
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
		if ( !SV_DemoNameType( found->d_name ) ) {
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

A file that this server is recording, NULL if it isn't one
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

Deletes one of the server's files, unless it is being recorded: by this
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

Deletes the server's files that are too old (sv_demoKeepDays), then the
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
SV_DemoPut

Adds bytes to a file: all of them or none. Returns errno, 0 when they are in it.
==================
*/
static int SV_DemoPut( svDemoFile_t *file, const void *data, int len ) {
	int done = 0, n, err;

	while ( done < len ) {
		errno = 0;
		n = write( file->fd, (const byte *)data + done, len - done );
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
		lseek( file->fd, (long)file->size, SEEK_SET );
		return err;
	}
	file->size += len;
	svDemoTotal += len;
	return 0;
}

/*
==================
SV_DemoWriteFailed

A file can't be written: it and the others of its batch end where they are,
at the end of a message, so that they play to there. The last files of a round
don't take those of the next one with them.
==================
*/
static void SV_DemoWriteFailed( const svDemoFile_t *failed, const char *why ) {
	svDemoFile_t *file, *next;

	svDemoBadBatch = failed->batch;
	for ( file = svDemoOpen; file; file = next ) {
		next = file->nextOpen;
		if ( file->batch == svDemoBadBatch ) {
			if ( file->text && file->size ) {
				SV_DemoPut( file, "stopped\n", 8 );    // if there is room for that
			}
			SV_DemoCloseFile( file );
		}
	}
	SV_DemoLock();
	svDemoShared.failed = qtrue;
	svDemoShared.failedBatch = svDemoBadBatch;
	Q_strncpyz( svDemoShared.why, why, sizeof( svDemoShared.why ) );
	SV_DemoUnlock();
}

/*
==================
SV_DemoHasRoom

Whether len more bytes may be written: the disk has room, and the folder
stays within sv_demoMaxMB, for which the oldest files go
==================
*/
static qboolean SV_DemoHasRoom( const svDemoFile_t *file, int len ) {
	long long avail, maxBytes;
	int keepDays;
	char why[DEMO_WHY_SIZE];

	SV_DemoLock();
	keepDays = svDemoShared.keepDays;
	maxBytes = svDemoShared.maxBytes;
	Q_strncpyz( svDemoShared.folder, file->folder, sizeof( svDemoShared.folder ) );
	SV_DemoUnlock();

	if ( strcmp( svDemoTotalDir, file->dir )
		 || ( !file->size && ( time( NULL ) < svDemoCleaned || time( NULL ) - svDemoCleaned >= DEMO_CLEAN_SECS ) )
		 || ( maxBytes && svDemoTotal + len > maxBytes ) ) {
		SV_DemoClean( file->dir, keepDays, maxBytes ? MAX( maxBytes - len, 1 ) : 0 );
	}
	if ( maxBytes && svDemoTotal + len > maxBytes ) {
		Com_sprintf( why, sizeof( why ), "the files being recorded alone fill sv_demoMaxMB (%i)", (int)( maxBytes >> 20 ) );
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

	if ( !Sys_Mkdir( file->home ) || !Sys_Mkdir( file->top ) || !Sys_Mkdir( file->dir ) ) {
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
			// another server's, in the same folder (one with the same port in another container, say)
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
			file->made = qtrue;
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
	const int err = SV_DemoPut( file, data, len );
	char why[DEMO_WHY_SIZE];

	if ( err ) {
		Com_sprintf( why, sizeof( why ), "%.180s can't be written (%.60s)", file->path, strerror( err ) );
		SV_DemoWriteFailed( file, why );
	}
}

/*
==================
SV_DemoEndFile
==================
*/
static void SV_DemoEndFile( svDemoFile_t *file ) {
	const qboolean whole = file->fd >= 0 && !file->discard;

	SV_DemoCloseFile( file );
	if ( file->made && ( file->discard || !file->size ) && remove( file->path ) == 0 ) {
		svDemoTotal -= file->size;
	}
	if ( !file->kept ) {
		free( file );       // and the job in it
		return;
	}
	SV_DemoLock();
	file->whole = whole;
	file->closed = qtrue;
	SV_DemoUnlock();
}

/*
==================
SV_DemoWithoutInfo

The length of a demo's message without the lines of text behind it. begun:
whether there were some before: the first ones begin with their version.
==================
*/
static int SV_DemoWithoutInfo( const byte *data, int len, qboolean *begun ) {
	const int end = strlen( DEMO_INFO_END ) + 2;
	const byte *text;
	int n;

	if ( len <= end || memcmp( data + len - strlen( DEMO_INFO_END ), DEMO_INFO_END, strlen( DEMO_INFO_END ) ) ) {
		return len;
	}
	n = data[len - end] | data[len - end + 1] << 8;
	text = data + len - end - n;
	if ( !n || n >= len - end || text[n - 1] != '\n' ) {
		return len;
	}
	if ( !*begun && ( n < 8 || memcmp( text, "wolfosp ", 8 ) ) ) {
		return len;
	}
	*begun = qtrue;
	return len - end - n;
}

/*
==================
SV_DemoRead

Reads a demo for the stats site, where anyone can download it: without the
lines of text, and with its end should the server have crashed before it.
Returns why it can't be sent, NULL if it can.
==================
*/
static const char *SV_DemoRead( svDemoLoad_t *load ) {
	byte *data;
	long size, in = 0, out = 0, done;
	int fd, n, head[2], sequence, len, last = 0, count = 0;
	qboolean info = qfalse;

#ifdef _WIN32
	fd = _open( load->path, _O_RDONLY | _O_BINARY | _O_NOINHERIT );
#else
	fd = open( load->path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC );
#endif
	if ( fd < 0 ) {
		load->again = errno != ENOENT;
		return load->again ? "it can't be opened" : "it isn't there any more";
	}
	size = lseek( fd, 0, SEEK_END );
	if ( size < 0 || lseek( fd, 0, SEEK_SET ) ) {
		close( fd );
		return "it can't be read";
	}
	if ( size > 2L * load->maxBytes ) {
		close( fd );
		return "it is too large";
	}
	data = malloc( size + 8 );
	if ( !data ) {
		close( fd );
		load->again = qtrue;
		return "out of memory";
	}
	load->data = data;
	for ( done = 0; done < size; done += n ) {
		n = read( fd, data + done, size - done );
		if ( n < 0 && errno == EINTR ) {
			n = 0;
		} else if ( n <= 0 ) {
			close( fd );
			load->again = qtrue;
			return "it can't be read";
		}
	}
	close( fd );

	while ( in + 8 <= size ) {
		memcpy( head, data + in, 8 );
		sequence = LittleLong( head[0] );
		len = LittleLong( head[1] );
		if ( len < 0 || len > MAX_MSGLEN || in + 8 + len > size ) {
			break;      // the end, or cut off here
		}
		n = SV_DemoWithoutInfo( data + in + 8, len, &info );
		if ( count && sequence <= last ) {
			// one made for the lines of text only (SV_DemoWriteInfo)
			if ( n > 8 ) {
				return "its messages aren't in order";
			}
			in += 8 + len;
			continue;
		}
		head[1] = LittleLong( n );
		memmove( data + out + 8, data + in + 8, n );
		memcpy( data + out, head, 8 );
		in += 8 + len;
		out += 8 + n;
		last = sequence;
		count++;
	}
	memset( data + out, 0xff, 8 );
	load->len = out + 8;
	if ( count < 10 ) {
		return "it is too short";
	}
	return load->len > load->maxBytes ? "it is too large" : NULL;
}

static void SV_DemoDoLoad( svDemoLoad_t *load ) {
	const char *why = SV_DemoRead( load );
	qboolean unwanted;

	if ( why ) {
		free( load->data );
		load->data = NULL;
		Q_strncpyz( load->why, why, sizeof( load->why ) );
	}
	SV_DemoLock();
	load->done = qtrue;
	unwanted = load->unwanted;
	SV_DemoUnlock();
	if ( unwanted ) {
		free( load->data );
		free( load );
	}
}

// (a failure is for nobody: the file is there, and is sent from the system's memory)
static void SV_DemoDoFlush( svDemoFlush_t *flush ) {
	qboolean ending;

	SV_DemoLock();
	ending = svDemoShared.ending;
	svDemoShared.flushing = !ending;
	SV_DemoUnlock();
	if ( ending ) {
		free( flush );
		return;
	}
#ifdef _WIN32
	// (the server may move it meanwhile)
	HANDLE file = CreateFileA( flush->path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
		OPEN_EXISTING, 0, NULL );

	if ( file != INVALID_HANDLE_VALUE ) {
		FlushFileBuffers( file );
		CloseHandle( file );
	}
#else
	int fd = open( flush->path, O_WRONLY | O_CLOEXEC );

	if ( fd >= 0 ) {
		fsync( fd );
		close( fd );
	}
#endif
	free( flush );
	SV_DemoLock();
	svDemoShared.flushing = qfalse;
	SV_DemoUnlock();
}

/*
==================
SV_DemoDoJob
==================
*/
static void SV_DemoDoJob( svDemoJob_t *job ) {
	svDemoFile_t *file = job->file;

	switch ( job->type ) {
	case DEMO_JOB_END:
		SV_DemoEndFile( file );
		return;
	case DEMO_JOB_LOAD:
		SV_DemoDoLoad( (svDemoLoad_t *)job );
		return;
	case DEMO_JOB_FLUSH:
		SV_DemoDoFlush( (svDemoFlush_t *)job );
		return;
	case DEMO_JOB_WRITE:
		break;
	}

	if ( !file->tried ) {
		file->tried = qtrue;
		if ( file->batch != svDemoBadBatch && SV_DemoCreate( file, job->len ) ) {
			SV_DemoWritePiece( file, ( (svDemoPiece_t *)job )->data, job->len );
		}
	} else if ( file->fd >= 0 && SV_DemoHasRoom( file, job->len ) ) {
		SV_DemoWritePiece( file, ( (svDemoPiece_t *)job )->data, job->len );
	}
	free( job );
}

/*
==================
SV_BackgroundThread

The thread that calls this gives way to the server's on a busy machine: without
that the system now and then runs it at once on the server's own processor, and
the tick that gave it work waits for it. Where there is only one, and the
server fills most of it, ticks would begin late
==================
*/
void SV_BackgroundThread( void ) {
#ifdef _WIN32
	SetThreadPriority( GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL );
#elif defined( __linux__ )
	struct sched_param param = { 0 };

	// 0: this thread alone, also for setpriority on Linux. 10 below the
	// server's own, which an administrator may have set
	sched_setscheduler( 0, SCHED_BATCH, &param );
	setpriority( PRIO_PROCESS, 0, MIN( getpriority( PRIO_PROCESS, 0 ) + 10, 19 ) );
#endif
}

/*
==================
SV_DemoWriter

The thread. It stays until the program ends.
==================
*/
#ifdef _WIN32
static unsigned __stdcall SV_DemoWriter( void *unused ) {
#else
static void *SV_DemoWriter( void *unused ) {
#endif
	svDemoJob_t *job;
	int len;

	SV_BackgroundThread();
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

		len = job->len;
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

Hands a job to the thread. qfalse when too much waits for it already, unless
it is the last of a file that has to have its end (always).
==================
*/
static qboolean SV_DemoQueue( svDemoJob_t *job, qboolean always ) {
	const int len = job->len;
	const int most = len && job->file->text ? DEMO_MAX_QUEUED / 2 : DEMO_MAX_QUEUED;

	job->next = NULL;
	SV_DemoLock();
	if ( len && !always && svDemoShared.queued + len > most ) {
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
DEMO_QUIT_MSEC. Files that are only put through to the disk aren't waited for
==================
*/
static qboolean SV_DemoWaitForWriter( void ) {
	const int start = Sys_Milliseconds();
	svDemoJob_t *job;
	qboolean done;

	SV_DemoLock();
	svDemoShared.ending = qtrue;
	while ( 1 ) {
		for ( job = svDemoShared.head; job && job->type == DEMO_JOB_FLUSH; job = job->next ) {
		}
		done = !job && ( !svDemoShared.busy || svDemoShared.flushing );
		if ( done || Sys_Milliseconds() - start >= DEMO_QUIT_MSEC ) {
			break;
		}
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
	svDemoShared.ending = qfalse;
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

// what a player is told
#define DEMO_TOLD_OWN        1      // they are recorded
#define DEMO_TOLD_TEAMCHAT   2      // with team chat
#define DEMO_TOLD_OWN_SENT   4      // and anyone can watch it
#define DEMO_TOLD_MATCH      8      // the match is
#define DEMO_TOLD_MATCH_SENT 16     // and anyone can watch that

// for each client slot, and for the match (only the second half is for that)
typedef struct {
	qboolean asked;             // svrecord: until the player leaves, or svstoprecord
	qboolean refused;           // svstoprecord: not by sv_autoRecordDemo, until the next map
	                            // or until they come back
	int told;                   // DEMO_TOLD_, what the player knows of
	int challenge;              // the connection this is for
	int connectTime;

	svDemoState_t state;
	int part;                   // svDemoPart it was begun in
	qboolean teamChat;          // sv_demoTeamChat then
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

static svDemo_t svDemos[MAX_CLIENTS + 1];
static qboolean svDemoWriterOn;
static qboolean svDemoUsed;     // svDemos has something in it
static qboolean svDemoClosed;   // the server ends
static int svDemoBatch = 1;     // goes up with each round and map, and as svrecord tries again
static qboolean svDemoFailed;   // no more recording until it does
static char svDemoWhy[DEMO_WHY_SIZE];
static int svDemoStartTime;     // svs.time the last one was begun in the middle of a map

// the round that is played, for the recording
typedef enum {
	DEMO_ROUND_NONE,
	DEMO_ROUND_COMING,      // the countdown is at its end
	DEMO_ROUND_ON,
	DEMO_ROUND_OVER         // just now
} svDemoRoundState_t;

static struct {
	svDemoRoundState_t state;
	int serverId;           // sv.serverId, which each map_restart changes
	int time;               // svs.time of the state
	int number;             // 1 or 2 in stopwatch, else 0
	qtime_t begun;          // for the names of its files
} svDemoRound;

static int svDemoPart = 1;      // goes up as a round's recording begins and as it ends: no demo
                                // goes on past that
static int svDemoRoundPart;     // the part of the newest round that was played, 0 none

// the demo of the match, with svDemos[DEMO_MATCH]
static struct {
	int clientNum;              // whose it says it is: nobody's
	vec3_t origin, angles;
	qboolean knownGame;         // RtCW's or OSP's, of which it can tell more (SV_DemoMatchPlayer, SV_DemoMatchScores)
	int nextTime;               // svs.time of the next snapshot
	int scoresTime;             // and of the next table
	struct {
		char *text;
		int time;               // svs.time it came
	} commands[DEMO_MATCH_WAITING];     // those that wait for it
	int numCommands, firstCommand;
	qboolean full;              // one had no place
	int last;                   // which of these two is the last snapshot
	struct {
		int numEntities;
		entityState_t entities[MAX_SNAPSHOT_ENTITIES];
		playerState_t ps;
	} snapshots[2];
} svDemoMatch;

// the text file of the round
static struct {
	svDemoFile_t *file;         // NULL until its first line
	svDemoPiece_t *piece;       // what isn't handed over yet, NULL if nothing
	int pieceTime;              // Sys_Milliseconds() it was begun
	int size;                   // of the file so far
	int lost;                   // lines without a place since the last one that got in
	int failedBatch;            // svDemoBatch in which it can't be written
} svDemoShots;

// ended demos that may go to the stats site, and the rounds whose do
static svDemoFile_t *svDemoEnded;
static struct {
	int part;                   // 0 none
	char stats[MAX_QPATH * 2];  // the name of the round's stats file
	char match[24];
	int round;
} svDemoSends[4];

static void SV_DemoEnd( svDemo_t *demo );
static void SV_DemoRounds( void );

/*
==================
SV_DemoEndAll
==================
*/
static void SV_DemoEndAll( void ) {
	int i;

	for ( i = 0; i <= MAX_CLIENTS; i++ ) {
		SV_DemoEnd( &svDemos[i] );
	}
}

/*
==================
SV_DemoFail

No demo can be recorded any more: end them all, until the next round or map
or the next svrecord
==================
*/
static void SV_DemoGiveUp( const char *why ) {
	svDemoFailed = qtrue;
	Q_strncpyz( svDemoWhy, why, sizeof( svDemoWhy ) );
	SV_DemoEndAll();
}

static void SV_DemoFail( const char *why ) {
	if ( !svDemoFailed ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: the recording of demos ends: %s\n", why );
		SV_DemoGiveUp( why );
	}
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
	if ( !SV_DemoQueue( &piece->job, qfalse ) ) {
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
		demo->piece->job.type = DEMO_JOB_WRITE;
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
SV_DemoMatchForget

Forgets the first commands that wait for the match's next message, or all (-1)
==================
*/
static void SV_DemoMatchForget( int count ) {
	if ( count < 0 ) {
		count = svDemoMatch.numCommands;
	}
	for ( ; count > 0; count-- ) {
		free( svDemoMatch.commands[svDemoMatch.firstCommand].text );
		svDemoMatch.commands[svDemoMatch.firstCommand].text = NULL;
		svDemoMatch.firstCommand = ( svDemoMatch.firstCommand + 1 ) % DEMO_MATCH_WAITING;
		svDemoMatch.numCommands--;
	}
}

/*
==================
SV_DemoMayBeSent

Whether a demo may go to the stats site, if the round's stats do: the match's,
or one that sv_autoRecordDemo made, of a round. Not one that svrecord asked
for or svstoprecord ended, nor of a kind that was switched off meanwhile, and
none with team chat in it.
==================
*/
static qboolean SV_DemoMayBeSent( const svDemo_t *demo ) {
	const qboolean match = demo == &svDemos[DEMO_MATCH];

	return demo->part == svDemoRoundPart && SV_OspStatsSendsDemos( match )
		   && ( match ? sv_autoRecordMatch->integer : ( sv_autoRecordDemo->integer && !demo->asked && !demo->refused && !demo->teamChat ) );
}

/*
==================
SV_DemoEnd

Ends a slot's demo, if there is one
==================
*/
static void SV_DemoEnd( svDemo_t *demo ) {
	svDemoFile_t *file = demo->file;
	byte *out;

	if ( file && svDemoRound.state == DEMO_ROUND_COMING && !demo->asked ) {
		file->discard = qtrue;      // nothing was played yet
	}
	if ( demo->state == DEMO_RUNNING && !file->discard ) {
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
	if ( file ) {
		demo->file = NULL;
		if ( !file->discard && !svDemoFailed && SV_DemoMayBeSent( demo ) ) {
			file->kept = qtrue;
			file->nextEnded = svDemoEnded;
			svDemoEnded = file;
		}
		file->end.type = DEMO_JOB_END;
		file->end.file = file;
		SV_DemoQueue( &file->end, qtrue );
	}
	free( demo->info );
	demo->info = NULL;
	demo->infoLen = 0;
	if ( demo == &svDemos[DEMO_MATCH] ) {
		SV_DemoMatchForget( -1 );       // those of the last DEMO_MATCH_MSEC
	}
}

/*
==================
SV_DemoPrepare

Begins a demo with the gamestate, in memory: no file is made for one who
doesn't get into the game. cl: NULL for the match's. sent: the gamestate that
goes to the player now, NULL in the middle of a map.
==================
*/
static void SV_DemoPrepare( client_t *cl, svDemo_t *demo, int sequence, const msg_t *sent ) {
	byte data[MAX_MSGLEN];
	msg_t msg;

	demo->state = DEMO_READY;
	demo->part = svDemoPart;
	demo->teamChat = cl && sv_demoTeamChat->integer;
	demo->size = 0;
	demo->lastCommand = cl ? cl->reliableSequence : 0;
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
		MSG_WriteLong( &msg, cl ? cl->lastClientCommand : 0 );
		SV_WriteGamestate( &msg, demo->lastCommand, cl ? cl - svs.clients : svDemoMatch.clientNum );
		sent = &msg;
	}
	if ( sent->overflowed || !SV_DemoWriteMessage( demo, sequence, sent ) ) {
		SV_DemoFail( "its gamestate is too long" );     // for the players too
	}
}

/*
==================
SV_DemoFileName

sv-DATE-TIME-MAP-SLOT-PLAYER, or with match (DEMO_MATCH) or shots
(DEMO_SHOTS) after MAP, and with -r1 or -r2 there in stopwatch. Of letters,
digits, - and _ only, and short enough for RtCW 1.41 with demos/, the
extension and a -2 (MAX_QPATH). SV_DemoNameType knows them by that. The time
is when the round's recording began: the files of a round stand together.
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

static void SV_DemoFileName( int slot, char *name, int size ) {
	static struct {
		char name[MAX_QPATH];   // without the player's
		int count;
	} last[DEMO_SHOTS + 1];
	char map[15], round[4], player[13];
	int room;
	qtime_t now;

	if ( svDemoRound.state ) {
		now = svDemoRound.begun;
	} else {
		Com_Memset( &now, 0, sizeof( now ) );
		Com_RealTime( &now );
	}
	round[0] = '\0';
	if ( svDemoRound.state && svDemoRound.number ) {
		Com_sprintf( round, sizeof( round ), "-r%i", svDemoRound.number );
	}
	SV_DemoCleanName( sv_mapname->string, map, sizeof( map ), "map" );
	Com_sprintf( name, size, "sv-%04i%02i%02i-%02i%02i%02i-%s%s-", now.tm_year + 1900, now.tm_mon + 1, now.tm_mday,
				 now.tm_hour, now.tm_min, now.tm_sec, map, round );
	Q_strcat( name, size, slot == DEMO_MATCH ? "match" : slot == DEMO_SHOTS ? "shots" : va( "%02i-", slot ) );
	if ( !strcmp( name, last[slot].name ) ) {
		last[slot].count++;         // another one of this round, or this second
	} else {
		Q_strncpyz( last[slot].name, name, sizeof( last[slot].name ) );
		last[slot].count = 1;
	}
	if ( slot < MAX_CLIENTS ) {
		room = MAX_QPATH - strlen( "demos/" ) - strlen( name ) - strlen( "-99." DEMOEXT "60" );
		SV_DemoCleanName( svs.clients[slot].name, player, MIN( room, (int)sizeof( player ) ), "player" );
		Q_strcat( name, size, player );
	}
	if ( last[slot].count > 1 ) {
		Q_strcat( name, size, va( "-%i", last[slot].count ) );
	}
}

/*
==================
SV_DemoNewFile

A file for a slot's demo, the match's or the game's text. The thread makes it
once there is something to write. NULL, with the reason, when that can't be.
==================
*/
static svDemoFile_t *SV_DemoNewFile( int slot, const char **why ) {
	svDemoFile_t *file;

	SV_WarnPortMoved();
	if ( !svDemoWriterOn ) {
		svDemoWriterOn = SV_DemoStartWriter();
		if ( !svDemoWriterOn ) {
			*why = "the thread that writes the files can't be started";
			return NULL;
		}
	}
	file = calloc( 1, sizeof( *file ) );
	if ( !file ) {
		*why = "out of memory";
		return NULL;
	}
	file->fd = -1;
	file->batch = svDemoBatch;
	file->match = slot == DEMO_MATCH;
	file->text = slot == DEMO_SHOTS;
	Q_strncpyz( file->home, FS_BuildOSPath( Cvar_VariableString( "fs_homepath" ), "", "" ), sizeof( file->home ) );
	Q_strncpyz( file->top, FS_BuildOSPath( Cvar_VariableString( "fs_homepath" ), "", DEMO_DIR ), sizeof( file->top ) );
	Com_sprintf( file->folder, sizeof( file->folder ), "%s/%s", DEMO_DIR, NET_ServerName() );
	Q_strncpyz( file->dir, FS_BuildOSPath( Cvar_VariableString( "fs_homepath" ), "", file->folder ), sizeof( file->dir ) );
	SV_DemoFileName( slot, file->name, sizeof( file->name ) );
	if ( file->text ) {
		Q_strncpyz( file->ext, DEMO_SHOTS_EXT, sizeof( file->ext ) );
	} else {
#ifdef LEGACY_PROTOCOL
		Com_sprintf( file->ext, sizeof( file->ext ), ".%s%i", DEMOEXT, PROTOCOL_LEGACY_VERSION );
#else
		Com_sprintf( file->ext, sizeof( file->ext ), ".%s%i", DEMOEXT, PROTOCOL_VERSION );
#endif
	}
	return file;
}

/*
==================
SV_DemoStart

The player is in the game, or it is the match's (cl NULL): the demo gets its
file
==================
*/
static qboolean SV_DemoStart( const client_t *cl, svDemo_t *demo ) {
	const char *why;
	svDemoFile_t *file = SV_DemoNewFile( demo - svDemos, &why );

	if ( !file ) {
		SV_DemoFail( why );
		return qfalse;
	}
	file->part = demo->part;
	demo->file = file;
	demo->state = DEMO_RUNNING;
	if ( demo->asked ) {
		Com_Printf( "Recording %s" S_COLOR_WHITE " to %s/%s%s\n", cl->name, file->folder, file->name, file->ext );
	} else {
		Com_DPrintf( "Recording %s" S_COLOR_WHITE " to %s/%s%s\n", cl ? cl->name : "the match", file->folder, file->name, file->ext );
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
		   && ( demo->asked || ( sv_autoRecordDemo->integer && svDemoRound.state && !demo->refused ) );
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
		demo->told = 0;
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
SV_DemoPrivateText

Whether a server command is team chat or a private message. OSP and RtCW send
team chat as tchat, and RtCW 1.4's game, OSP's too, sends private messages as
chat, with the name in brackets:
  chat "NAME^7: ^2TEXT"               to all
  chat "(NAME^7): ^5TEXT"             to the team, also with " (PLACE)" before the colon
  chat "[NAME^7]: ^6TEXT"             to one player, also with the place
  chat "console_tell: TEXT"           from the server to one player
rtcwPro and shrubmod send private messages as text for the console, "Message
from NAME" and "Message was sent to NAME". A name may have brackets of its own. If in doubt, it is private.
==================
*/
static qboolean SV_DemoPrivateText( const char *command ) {
	const int len = strcspn( command, " \t\r\n\"" );
	const char *text;
	char word[8];

	if ( len >= (int)sizeof( word ) ) {
		return qfalse;
	}
	Q_strncpyz( word, command, len + 1 );
	if ( !Q_stricmp( word, "tchat" ) || !Q_stricmp( word, "lchat" ) || !Q_stricmp( word, "vtchat" ) || !Q_stricmp( word, "vtell" ) ) {
		return qtrue;
	}
	if ( !Q_stricmp( word, "print" ) || !Q_stricmp( word, "@print" ) || !Q_stricmp( word, "popin" ) ) {
		return strstr( command, "essage from " ) || strstr( command, "essage was sent to" );
	}
	if ( Q_stricmp( word, "chat" ) ) {
		return qfalse;
	}
	for ( text = command + len; *text == ' ' || *text == '\t' || *text == '"'; text++ ) {
	}
	// (the client's marks for what it translates)
	while ( !strncmp( text, "[lof]", 5 ) || !strncmp( text, "[lon]", 5 ) ) {
		text += 5;
	}
	if ( !strncmp( text, "console_tell:", 13 ) ) {
		return qtrue;
	}
	if ( *text == '(' ) {
		return strstr( text, "^7):" ) || strstr( text, "^7) (" );
	}
	return *text == '[' && ( strstr( text, "^7]:" ) || strstr( text, "^7] (" ) );
}

/*
==================
SV_DemoHasPrivateText

Whether the next message to the player has a command that the demo mustn't
==================
*/
static qboolean SV_DemoHasPrivateText( const client_t *cl, const svDemo_t *demo ) {
	int i;

	if ( !demo->teamChat ) {
		for ( i = cl->reliableAcknowledge + 1; i <= cl->reliableSequence; i++ ) {
			if ( SV_DemoPrivateText( cl->reliableCommands[ i & ( MAX_RELIABLE_COMMANDS - 1 ) ] ) ) {
				return qtrue;
			}
		}
	}
	return qfalse;
}

/*
==================
SV_DemoAddCommand

A private one leaves its number, without text: the client does nothing then
==================
*/
static void SV_DemoAddCommand( const client_t *cl, const svDemo_t *demo, msg_t *msg, int number ) {
	const char *command = cl->reliableCommands[ number & ( MAX_RELIABLE_COMMANDS - 1 ) ];

	MSG_WriteByte( msg, svc_serverCommand );
	MSG_WriteLong( msg, number );
	MSG_WriteString( msg, !demo->teamChat && SV_DemoPrivateText( command ) ? "" : command );
}

/*
==================
SV_DemoWriteCommands

Adds the server commands the player has acknowledged that aren't in the
demo: those sent while they loaded the map. The later ones are in the
player's message. The messages get the numbers that are free before that one
(sequence): they were in one that the player got, and that the demo hasn't.
==================
*/
static void SV_DemoWriteCommands( const client_t *cl, svDemo_t *demo, int sequence ) {
	byte data[MAX_MSGLEN];
	msg_t msg;
	int i;

	i = MAX( demo->lastCommand, cl->reliableSequence - MAX_RELIABLE_COMMANDS ) + 1;
	while ( i <= cl->reliableAcknowledge ) {
		MSG_Init( &msg, data, sizeof( data ) );
		MSG_WriteLong( &msg, cl->lastClientCommand );
		for ( ; i <= cl->reliableAcknowledge && msg.cursize < MAX_MSGLEN - 2 * MAX_STRING_CHARS; i++ ) {
			SV_DemoAddCommand( cl, demo, &msg, i );
		}
		if ( !SV_DemoWriteMessage( demo, MIN( demo->lastSequence + 1, sequence - 1 ), &msg ) ) {
			return;
		}
	}
}

/*
==================
SV_DemoCopyBits

Adds the rest of a message, from this bit on, to another one. What its bits
mean doesn't depend on where they are, so that is the same as writing them
anew, which takes far longer.
==================
*/
static void SV_DemoCopyBits( msg_t *to, const msg_t *from, int bit ) {
	int left = from->bit - bit, n, value;

	if ( to->overflowed || to->bit + left >= to->maxsize << 3 ) {
		to->overflowed = qtrue;
		return;
	}
	while ( left > 0 ) {
		// up to the end of a byte of the one or the other
		n = MIN( left, 8 - MAX( to->bit & 7, bit & 7 ) );
		value = ( from->data[bit >> 3] >> ( bit & 7 ) ) & ( ( 1 << n ) - 1 );
		if ( !( to->bit & 7 ) ) {
			to->data[to->bit >> 3] = 0;
		}
		to->data[to->bit >> 3] |= value << ( to->bit & 7 );
		to->bit += n;
		bit += n;
		left -= n;
	}
	to->cursize = ( to->bit >> 3 ) + 1;
}

/*
==================
SV_DemoSnapshot

A snapshot goes to a client, with its server commands before it (it begins at
snapshotBit) and without the voice chat. deltaFrames: how many messages back
the one is that it builds on, 0 if on none. The demo's own one is made where
it can't use the player's, or where the player's is much longer than it need
be: one that builds on nothing, which a player who is gone gets until
sv_timeout, or one with many commands again that the player hasn't
acknowledged.
==================
*/
void SV_DemoSnapshot( client_t *cl, const msg_t *msg, int snapshotBit, int deltaFrames ) {
	const int sequence = cl->netchan.outgoingSequence;
	svDemo_t *demo;
	byte data[MAX_MSGLEN];
	msg_t own;
	int i, first, ownDelta;
	qboolean makeOwn;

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

	ownDelta = deltaFrames;
	makeOwn = qfalse;
	if ( !deltaFrames || !SV_DemoHasSnapshot( demo, sequence - deltaFrames ) ) {
		ownDelta = SV_DemoDeltaFrames( cl, demo, sequence );
		if ( ownDelta || deltaFrames ) {
			makeOwn = qtrue;
		}
	}
	first = MAX( demo->lastCommand, cl->reliableAcknowledge ) + 1;
	if ( demo->lastSequence >= sequence - 1 ) {
		// no number is free for SV_DemoWriteCommands, which has nothing to do
		// then, unless the client acknowledged commands before they were sent
		first = MAX( demo->lastCommand, cl->reliableSequence - MAX_RELIABLE_COMMANDS ) + 1;
	}
	if ( makeOwn || first <= cl->reliableAcknowledge || first - cl->reliableAcknowledge > DEMO_REPEATED + 1 || SV_DemoHasPrivateText( cl, demo ) ) {
		MSG_Init( &own, data, sizeof( data ) );
		MSG_WriteLong( &own, cl->lastClientCommand );
		for ( i = first; i <= cl->reliableSequence; i++ ) {
			SV_DemoAddCommand( cl, demo, &own, i );
		}
		if ( makeOwn ) {
			SV_WriteSnapshotToClient( cl, &own, ownDelta );
		} else {
			SV_DemoCopyBits( &own, msg, snapshotBit );
		}
		if ( own.overflowed ) {
			return;
		}
		msg = &own;
	}

	if ( first > cl->reliableAcknowledge ) {
		SV_DemoWriteCommands( cl, demo, sequence );
	}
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
SV_DemoGameLine

"game TIME TEXT", with the server time, in one line
==================
*/
static void SV_DemoGameLine( char *line, int size, const char *text ) {
	int len;

	Com_sprintf( line, size, "game %i ", sv.time );
	for ( len = strlen( line ); *text && len < size - 1; text++ ) {
		line[len++] = (byte)*text < ' ' ? ' ' : *text;
	}
	line[len] = '\0';
}

/*
=============================================================================

THE GAME'S TEXT FILE

One for each round the game has lines for (client -1 in SV_DemoGameInfo): as
long as the round's demos, but whether there are any or not, and only there
once a line came. Its name says shots, which is what OSP writes down there.
Its lines look as those in the demos do:
  wolfosp 1         the first one
  game TIME TEXT    the game's, with the server time
  lost N            N lines of the game's are missing here: the disk didn't
                    keep up, or there was no memory
  end               the last one
  stopped           or this: no more could be written, the console says why
With neither of the last two the server crashed, or ended while the disk
didn't keep up, or the disk had no room for the word either.
=============================================================================
*/

/*
==================
SV_DemoShotsHandOver

Gives the thread what there is in memory. qfalse when too much waits already:
it stays here then, for another try.
==================
*/
static qboolean SV_DemoShotsHandOver( qboolean always ) {
	if ( svDemoShots.piece ) {
		svDemoShots.piece->job.file = svDemoShots.file;
		if ( !SV_DemoQueue( &svDemoShots.piece->job, always ) ) {
			return qfalse;
		}
		svDemoShots.piece = NULL;
	}
	return qtrue;
}

/*
==================
SV_DemoShotsAdd

Adds a line, with how many are missing before it if some are: both or none.
qfalse when there is no place for that.
==================
*/
static qboolean SV_DemoShotsAdd( const char *line, qboolean always ) {
	char lost[24] = "";
	svDemoPiece_t *piece = svDemoShots.piece;
	int len;

	if ( svDemoShots.lost ) {
		Com_sprintf( lost, sizeof( lost ), "lost %i\n", svDemoShots.lost );
	}
	len = strlen( lost ) + strlen( line ) + 1;

	if ( piece && piece->job.len + len > DEMO_PIECE_SIZE ) {
		if ( !SV_DemoShotsHandOver( always ) ) {
			return qfalse;
		}
		piece = NULL;
	}
	if ( !piece ) {
		piece = malloc( sizeof( *piece ) );
		if ( !piece ) {
			return qfalse;
		}
		piece->job.type = DEMO_JOB_WRITE;
		piece->job.len = 0;
		if ( !svDemoShots.size ) {
			piece->job.len = Com_sprintf( (char *)piece->data, DEMO_PIECE_SIZE, "wolfosp %i\n", DEMO_INFO_VERSION );
		}
		svDemoShots.piece = piece;
		svDemoShots.pieceTime = Sys_Milliseconds();
	}
	Com_Memcpy( piece->data + piece->job.len, lost, strlen( lost ) );
	Com_Memcpy( piece->data + piece->job.len + strlen( lost ), line, strlen( line ) );
	piece->job.len += len;
	piece->data[piece->job.len - 1] = '\n';
	svDemoShots.size += len;
	svDemoShots.lost = 0;
	return qtrue;
}

/*
==================
SV_DemoShotsEnd

Ends the file, if there is one. It gets its last lines even if the disk
doesn't keep up. discard: nothing was played, delete it.
==================
*/
static void SV_DemoShotsEnd( qboolean discard ) {
	svDemoFile_t *file = svDemoShots.file;

	if ( file ) {
		file->discard = discard;
		if ( !discard && svDemoShots.failedBatch != file->batch ) {
			SV_DemoShotsAdd( "end", qtrue );
			SV_DemoShotsHandOver( qtrue );
		}
		free( svDemoShots.piece );
		svDemoShots.piece = NULL;
		svDemoShots.file = NULL;
		file->end.type = DEMO_JOB_END;
		file->end.file = file;
		SV_DemoQueue( &file->end, qtrue );
	}
	svDemoShots.size = 0;
	svDemoShots.lost = 0;
}

/*
==================
SV_DemoShotsLine

A line of the game's for the file. qfalse when it isn't taken; without text
the game only asks whether there is a file for it now: outside a round there
is none.
==================
*/
static qboolean SV_DemoShotsLine( const char *text ) {
	char line[DEMO_INFO_LINE - 1];
	const char *why;

	if ( svDemoClosed || sv.state != SS_GAME ) {
		return qfalse;          // also while a map loads or restarts: which round it is for isn't known then
	}
	if ( svDemoRound.serverId != sv.serverId ) {
		SV_DemoRounds();        // SV_DemoFrame hasn't seen this map yet
	}
	if ( !svDemoRound.state || svDemoShots.failedBatch == svDemoBatch ) {
		return qfalse;
	}
	if ( !text ) {
		return qtrue;
	}

	if ( svDemoShots.size >= DEMO_MAX_FILE ) {
		SV_DemoShotsEnd( qfalse );
	}
	if ( !svDemoShots.file ) {
		svDemoShots.file = SV_DemoNewFile( DEMO_SHOTS, &why );
		if ( !svDemoShots.file ) {
			svDemoShots.failedBatch = svDemoBatch;      // until the next round
			Com_Printf( S_COLOR_YELLOW "WARNING: this round gets no shots file: %s\n", why );
			return qfalse;
		}
	}
	SV_DemoGameLine( line, sizeof( line ), text );
	if ( !SV_DemoShotsAdd( line, qfalse ) ) {
		svDemoShots.lost++;
		return qfalse;
	}
	return qtrue;
}

/*
==================
SV_DemoGameInfo

The game module's line of text for a player's demo (G_DEMO_INFO in
game/g_public.h). It goes into that demo only, never to a player. qfalse when
there is no demo, or sv_demoInfo is 0; with no text the game only asks whether
it is worth making one. For client -1 it goes into the round's text file.
==================
*/
qboolean SV_DemoGameInfo( int clientNum, const char *text ) {
	char line[DEMO_INFO_LINE - 1];
	const client_t *cl;
	svDemo_t *demo;

	if ( clientNum == -1 ) {
		return SV_DemoShotsLine( text );
	}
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
	SV_DemoGameLine( line, sizeof( line ), text );
	SV_DemoAddInfo( cl, demo, "%s", line );
	return demo->state == DEMO_RUNNING;
}

/*
=============================================================================

ROUNDS

=============================================================================
*/

/*
==================
SV_DemoOpenRound

A round's recording begins: all demos that run end, so that each is of one
round
==================
*/
static void SV_DemoOpenRound( svDemoRoundState_t state ) {
	SV_DemoEndAll();
	svDemoPart++;
	svDemoBatch++;
	svDemoFailed = qfalse;

	svDemoRound.state = state;
	svDemoRound.time = svs.time;
	svDemoRound.number = 0;
	if ( Cvar_VariableIntegerValue( "g_gametype" ) == GT_WOLF_STOPWATCH ) {
		svDemoRound.number = Cvar_VariableIntegerValue( "g_currentRound" ) ? 2 : 1;
	}
	Com_Memset( &svDemoRound.begun, 0, sizeof( svDemoRound.begun ) );
	Com_RealTime( &svDemoRound.begun );
	if ( state == DEMO_ROUND_ON ) {
		svDemoRoundPart = svDemoPart;
	}
	Com_DPrintf( "Demos: a round %s\n", state == DEMO_ROUND_ON ? "is on" : "is about to begin" );
}

static void SV_DemoCloseRound( void ) {
	SV_DemoEndAll();
	SV_DemoShotsEnd( svDemoRound.state == DEMO_ROUND_COMING );
	svDemoPart++;
	if ( svDemoRound.state ) {
		Com_DPrintf( "Demos: the round is over\n" );
	}
	svDemoRound.state = DEMO_ROUND_NONE;
}

/*
==================
SV_DemoCallOffRound

The countdown was stopped: nothing was played, and the demos that the round
would have had go (SV_DemoEnd). Those that svrecord asked for go on.
==================
*/
static void SV_DemoCallOffRound( void ) {
	int i;

	for ( i = 0; i <= MAX_CLIENTS; i++ ) {
		if ( !svDemos[i].asked ) {
			SV_DemoEnd( &svDemos[i] );
		}
	}
	SV_DemoShotsEnd( qtrue );
	svDemoRound.state = DEMO_ROUND_NONE;
	Com_DPrintf( "Demos: the round was called off\n" );
}

/*
==================
SV_DemoRounds

Follows the game's rounds by its gamestate cvar, which RtCW's game and all
made from it have. Without one a round is a map.
==================
*/
static void SV_DemoRounds( void ) {
	const int game = Cvar_VariableIntegerValue( "gamestate" );
	const qboolean playing = game < GS_WARMUP_COUNTDOWN || game > GS_RESET;
	const qboolean restarted = svDemoRound.serverId != sv.serverId;
	qboolean soon = qfalse;

	svDemoRound.serverId = sv.serverId;
	if ( game == GS_WARMUP_COUNTDOWN ) {
		soon = atoi( sv.configstrings[CS_WARMUP] ) - sv.time <= DEMO_ROUND_BEFORE;
	}
	switch ( svDemoRound.state ) {
	case DEMO_ROUND_NONE:
		break;
	case DEMO_ROUND_COMING:
		if ( playing ) {
			svDemoRound.state = DEMO_ROUND_ON;
			svDemoRound.time = svs.time;
			svDemoRoundPart = svDemoPart;
			return;
		}
		if ( soon ) {
			return;
		}
		SV_DemoCallOffRound();      // or the countdown began anew
		break;
	case DEMO_ROUND_ON:
		// the game says that it is on, and restarts the map for it a second later
		if ( restarted && svs.time - svDemoRound.time > DEMO_ROUND_BEFORE ) {
			SV_DemoCloseRound();
			break;
		}
		if ( !playing ) {
			svDemoRound.state = DEMO_ROUND_OVER;
			svDemoRound.time = svs.time;
			svDemoMatch.scoresTime = svs.time;
		}
		return;
	case DEMO_ROUND_OVER:
		if ( !restarted && game == GS_INTERMISSION && svs.time - svDemoRound.time < DEMO_ROUND_AFTER ) {
			return;
		}
		SV_DemoCloseRound();
		break;
	}

	if ( playing ) {
		SV_DemoOpenRound( DEMO_ROUND_ON );
	} else if ( soon && atoi( sv.configstrings[CS_WARMUP] ) > 0 ) {
		SV_DemoOpenRound( DEMO_ROUND_COMING );
	}
}

/*
=============================================================================

THE DEMO OF THE MATCH

=============================================================================
*/

static qboolean SV_DemoSpectator( int clientNum ) {
	return atoi( Info_ValueForKey( sv.configstrings[CS_PLAYERS + clientNum], "t" ) ) == TEAM_SPECTATOR;
}

/*
==================
SV_DemoMatchCommand

A server command, to one client or to all (cl NULL): the demo of the match
gets those to all, once, and the public chat, which OSP sends to each player
singly. What only spectators get isn't public: what they say in RtCW's game,
and in OSP's with match_mutespecs 1
==================
*/
void SV_DemoMatchCommand( const client_t *cl, const char *command ) {
	const char *text;
	int i, at;

	if ( !svDemos[DEMO_MATCH].state || svDemoMatch.full ) {
		return;
	}
	if ( cl ) {
		if ( strncmp( command, "chat ", 5 ) && strncmp( command, "vchat ", 6 ) ) {
			return;
		}
		text = command + strcspn( command, "\"" );
		if ( !strncmp( text, "\"console: ", 10 ) ) {
			return;     // the server's to this one, or that someone broke a rule of sv_cvar
		}
		if ( SV_DemoSpectator( cl - svs.clients ) ) {
			return;
		}
	}
	if ( SV_DemoPrivateText( command ) ) {
		return;
	}
	if ( cl ) {
		for ( i = svDemoMatch.numCommands - 1; i >= 0; i-- ) {
			at = ( svDemoMatch.firstCommand + i ) % DEMO_MATCH_WAITING;
			if ( svDemoMatch.commands[at].time != svs.time ) {
				break;
			}
			if ( !strcmp( svDemoMatch.commands[at].text, command ) ) {
				return;
			}
		}
	}
	at = ( svDemoMatch.firstCommand + svDemoMatch.numCommands ) % DEMO_MATCH_WAITING;
	if ( svDemoMatch.numCommands < DEMO_MATCH_WAITING ) {
		svDemoMatch.commands[at].text = malloc( strlen( command ) + 1 );
	}
	if ( svDemoMatch.numCommands == DEMO_MATCH_WAITING || !svDemoMatch.commands[at].text ) {
		svDemoMatch.full = qtrue;       // it ends, and a new one begins
		return;
	}
	strcpy( svDemoMatch.commands[at].text, command );
	svDemoMatch.commands[at].time = svs.time;
	svDemoMatch.numCommands++;
}

/*
==================
SV_DemoFindSpot

The first of the map's entities whose key has this value: where it is, how it
is turned, and the entity it looks at
==================
*/
static qboolean SV_DemoFindSpot( const char *key, const char *value, vec3_t origin, vec3_t angles, char *target, int size ) {
	char *text = CM_EntityString();
	char name[MAX_TOKEN_CHARS];
	char *token;
	qboolean found;

	while ( 1 ) {
		token = COM_Parse( &text );
		if ( !text || token[0] != '{' ) {
			return qfalse;
		}
		found = qfalse;
		VectorClear( origin );
		VectorClear( angles );
		target[0] = '\0';
		while ( 1 ) {
			token = COM_Parse( &text );
			if ( !text ) {
				return qfalse;
			}
			if ( token[0] == '}' ) {
				break;
			}
			Q_strncpyz( name, token, sizeof( name ) );
			token = COM_Parse( &text );
			if ( !text ) {
				return qfalse;
			}
			if ( !Q_stricmp( name, key ) && !Q_stricmp( token, value ) ) {
				found = qtrue;
			}
			if ( !Q_stricmp( name, "origin" ) ) {
				sscanf( token, "%f %f %f", &origin[0], &origin[1], &origin[2] );
			} else if ( !Q_stricmp( name, "angles" ) ) {
				sscanf( token, "%f %f %f", &angles[0], &angles[1], &angles[2] );
			} else if ( !Q_stricmp( name, "angle" ) ) {
				angles[YAW] = atof( token );
			} else if ( !Q_stricmp( name, "target" ) ) {
				Q_strncpyz( target, token, size );
			}
		}
		if ( found ) {
			return qtrue;
		}
	}
}

/*
==================
SV_DemoMatchView

Where the demo of the match looks on from, when it is played in the game:
from where the players do between two maps (FindIntermissionPoint,
game/g_main.c), or from above the first player
==================
*/
static void SV_DemoMatchView( const client_t *someone ) {
	vec3_t at, ignored, dir;
	char target[MAX_QPATH], next[MAX_QPATH];

	if ( SV_DemoFindSpot( "classname", "info_player_intermission", svDemoMatch.origin, svDemoMatch.angles, target, sizeof( target ) ) ) {
		if ( target[0] && SV_DemoFindSpot( "targetname", target, at, ignored, next, sizeof( next ) ) ) {
			VectorSubtract( at, svDemoMatch.origin, dir );
			vectoangles( dir, svDemoMatch.angles );
		}
		return;
	}
	VectorCopy( SV_GameClientNum( someone - svs.clients )->origin, svDemoMatch.origin );
	svDemoMatch.origin[2] += 64;
	VectorClear( svDemoMatch.angles );
}

/*
==================
SV_DemoMatchBegin
==================
*/
static void SV_DemoMatchBegin( svDemo_t *demo, const client_t *someone ) {
	int i;

	SV_DemoMatchForget( -1 );
	svDemoMatch.firstCommand = 0;
	svDemoMatch.full = qfalse;
	svDemoMatch.nextTime = svDemoMatch.scoresTime = svs.time;
	svDemoMatch.knownGame = !Q_stricmp( FS_GetCurrentGameDir(), BASEGAME ) || !Q_stricmp( FS_GetCurrentGameDir(), "osp" );

	// a place that no player has
	for ( i = MAX_CLIENTS - 1; i > 0 && i < sv_maxclients->integer && svs.clients[i].state != CS_FREE; i-- ) {
	}
	svDemoMatch.clientNum = i > 0 ? i : MAX_CLIENTS - 1;
	SV_DemoMatchView( someone );

	SV_DemoPrepare( NULL, demo, 1, NULL );
	if ( demo->state ) {
		SV_DemoStart( NULL, demo );
	}
}

/*
==================
SV_DemoMatchScores

The table that TAB shows, as the game sends it to who asks for it
(DeathmatchScoreboardMessage, game/g_cmds.c), but with everybody's class, the
engine's pings, and the minutes since they came, not since they took a side
==================
*/
static void SV_DemoMatchScores( void ) {
	const playerState_t *ps, *other;
	const client_t *cl;
	char text[MAX_STRING_CHARS - 64], entry[128];
	int order[MAX_CLIENTS], ranks[MAX_CLIENTS];
	int i, j, left, num = 0;

	// players by their score, then spectators, then who still loads the map
	for ( i = 0; i < sv_maxclients->integer; i++ ) {
		cl = &svs.clients[i];
		if ( cl->state < CS_CONNECTED ) {
			continue;
		}
		ps = SV_GameClientNum( i );
		ranks[i] = cl->state < CS_ACTIVE ? 2 : SV_DemoSpectator( i );
		for ( j = num++; j > 0; j-- ) {
			other = SV_GameClientNum( order[j - 1] );
			if ( ranks[order[j - 1]] < ranks[i]
				 || ( ranks[order[j - 1]] == ranks[i] && other->persistant[PERS_SCORE] >= ps->persistant[PERS_SCORE] ) ) {
				break;
			}
			order[j] = order[j - 1];
		}
		order[j] = i;
	}

	text[0] = '\0';
	for ( i = 0; i < num && i < 32; i++ ) {     // more don't fit, nor does the game send them
		cl = &svs.clients[order[i]];
		ps = SV_GameClientNum( order[i] );
		left = ps->persistant[PERS_RESPAWNS_LEFT];
		if ( !left && ( ( ps->pm_flags & PMF_LIMBO ) || ( svDemoRound.state == DEMO_ROUND_OVER && ps->stats[STAT_HEALTH] <= 0 ) ) ) {
			left = -2;
		}
		Com_sprintf( entry, sizeof( entry ), " %i %i %i %i 0 %i %i %i", order[i], ps->persistant[PERS_SCORE],
					 cl->state < CS_ACTIVE ? -1 : MIN( cl->ping, 999 ), MIN( svs.time - cl->lastConnectTime, sv.time ) / 60000,
					 SV_GentityNum( order[i] )->s.powerups, ps->stats[STAT_PLAYER_CLASS], left );
		if ( strlen( text ) + strlen( entry ) >= sizeof( text ) ) {
			break;
		}
		Q_strcat( text, sizeof( text ), entry );
	}
	SV_DemoMatchCommand( NULL, va( "scores %i %i %i%s", i, atoi( sv.configstrings[CS_SCORES1] ), atoi( sv.configstrings[CS_SCORES2] ), text ) );
}

/*
==================
SV_DemoMatchPlayer

What the game tells only the player, for who follows them in the demo:
dl_intensity is their health, and with RtCW and OSP, in fields that they use
for no player,
- time: from the lowest byte on their stamina, 1 (none) to 101 (all of it), how
  far their aim spreads, the heat of their weapon. 0: this and the rest isn't
  known
- time2: the rounds in the weapon in their hands, and from bit 16 on those
  they have beside these, both with a sign
- origin2: how far they lean, in eighths of a unit, and grenadeTimeLeft
- angles2[0], angles2[2]: the hint under their crosshair, and its value
- effect1Time: the last hit they took, from the lowest byte on damageEvent,
  damageYaw, damagePitch and damageCount
- effect2Time: when their charge began, classWeaponTime
and apos.trBase, the way they look, in 32nds of a degree: the game sends whole
degrees, and one is a player's width at 2000 units.
What changes most often comes first, and small: each change costs its own
bytes and a bit for every field before it.
==================
*/
static void SV_DemoMatchPlayer( entityState_t *s, const playerState_t *ps ) {
	int weapon = s->weapon;
	int i;

	if ( ps->clientNum != s->number || ( ps->pm_flags & PMF_LIMBO ) ) {
		s->dl_intensity = 0;
		return;     // they wait for the respawn, and it can be that of who they follow
	}
	s->dl_intensity = MAX( ps->stats[STAT_HEALTH], 0 );
	if ( !svDemoMatch.knownGame || weapon < 0 || weapon >= MAX_WEAPONS ) {
		return;
	}
	// whose rounds these two fire (bg_itemlist in game/bg_misc.c; SP_worldspawn gives the others their own)
	if ( weapon == WP_SNIPERRIFLE ) {
		weapon = WP_MAUSER;
	} else if ( weapon == WP_DYNAMITE2 ) {
		weapon = WP_DYNAMITE;
	}
	s->time = ( 1 + (int)Com_Clamp( 0, 100, ( ps->sprintTime + 199 ) / 200 ) )      // the game's most is 20000
			  | (int)Com_Clamp( 0, 255, ps->aimSpreadScale ) << 8
			  | (int)Com_Clamp( 0, 255, ps->curWeapHeat ) << 16;
	s->time2 = ( ps->ammoclip[weapon] & 0xffff ) | ( ps->ammo[weapon] & 0xffff ) << 16;
	s->origin2[0] = (int)( ps->leanf * 8 );
	s->origin2[1] = ps->grenadeTimeLeft;
	s->angles2[0] = ps->serverCursorHint & 255;         // as a player gets them
	s->angles2[2] = ps->serverCursorHintVal & 255;
	s->effect1Time = ( ps->damageEvent & 255 ) | ( ps->damageYaw & 255 ) << 8 | ( ps->damagePitch & 255 ) << 16 | ( ps->damageCount & 255 ) << 24;
	s->effect2Time = ps->classWeaponTime;

	// with these in the hand, any pitch above 0 is a throw that isn't animated (CG_FireWeapon, cgame/cg_weapons.c)
	if ( weapon == WP_GRENADE_LAUNCHER || weapon == WP_GRENADE_PINEAPPLE || weapon == WP_DYNAMITE || weapon == WP_SMOKE_GRENADE ) {
		return;
	}
	for ( i = 0; i < 2; i++ ) {
		if ( fabs( ps->viewangles[i] - s->apos.trBase[i] ) < 1 ) {      // else the game means another way
			s->apos.trBase[i] = (int)( ps->viewangles[i] * 32 ) / 32.0f;
		}
	}
}

/*
==================
SV_DemoMatchEntities

All that players see, whoever sees it now, at most this many: the players
first, with what the game doesn't send of them (SV_DemoMatchPlayer), then
what matters most
==================
*/
static int SV_DemoMatchEntities( entityState_t *to, int most ) {
	byte order[MAX_GENTITIES];
	const sharedEntity_t *ent;
	int e, kind, left = most, num = 0;
	int counts[7] = { 0 };

	for ( e = 0; e < sv.num_entities; e++ ) {
		ent = SV_GentityNum( e );
		order[e] = 255;
		if ( !ent->r.linked || ( ent->r.svFlags & ( SVF_NOCLIENT | SVF_SINGLECLIENT | SVF_VISDUMMY | SVF_VISDUMMY_MULTIPLE ) ) ) {
			continue;
		}
		if ( e < MAX_CLIENTS ) {
			kind = 0;
		} else if ( ent->s.eType == ET_MISSILE ) {
			kind = 1;       // dynamite too
		} else if ( ent->s.eType == ET_ITEM ) {
			kind = 2;
		} else if ( ent->s.eType >= ET_EVENTS ) {
			kind = 3;
		} else if ( ent->s.eType == ET_MOVER ) {
			kind = 4;
		} else if ( ent->s.eType != ET_SPEAKER && ent->s.eType != ET_CORONA ) {
			kind = 5;
		} else {
			kind = 6;       // half of a map's
		}
		order[e] = kind;
		counts[kind]++;
	}
	// how many of each have a place
	for ( kind = 0; kind < 7; kind++ ) {
		counts[kind] = MIN( counts[kind], left );
		left -= counts[kind];
	}
	for ( e = 0; e < sv.num_entities; e++ ) {
		if ( order[e] == 255 || !counts[order[e]] ) {
			continue;
		}
		counts[order[e]]--;
		to[num] = SV_GentityNum( e )->s;
		to[num].number = e;
		if ( e < sv_maxclients->integer ) {
			SV_DemoMatchPlayer( &to[num], SV_GameClientNum( e ) );
		}
		num++;
	}
	return num;
}

/*
==================
SV_DemoMatchDelta

As SV_EmitPacketEntities (sv_snapshot.c)
==================
*/
static void SV_DemoMatchDelta( msg_t *msg, entityState_t *from, int numFrom, entityState_t *to, int numTo ) {
	int i = 0, j = 0, old, new;

	while ( i < numFrom || j < numTo ) {
		old = i < numFrom ? from[i].number : MAX_GENTITIES;
		new = j < numTo ? to[j].number : MAX_GENTITIES;
		if ( old == new ) {
			MSG_WriteDeltaEntity( msg, &from[i++], &to[j++], qfalse );
		} else if ( new < old ) {
			MSG_WriteDeltaEntity( msg, &sv.svEntities[new].baseline, &to[j++], qtrue );
		} else {
			MSG_WriteDeltaEntity( msg, &from[i++], NULL, qtrue );
		}
	}
	MSG_WriteBits( msg, MAX_GENTITIES - 1, GENTITYNUM_BITS );
}

/*
==================
SV_DemoMatchSnapshot

The next message of the match's demo: a snapshot like SV_WriteSnapshotToClient's,
of a spectator who sees everything
==================
*/
static void SV_DemoMatchSnapshot( svDemo_t *demo ) {
	const int last = svDemoMatch.last, next = !last;
	playerState_t *ps = &svDemoMatch.snapshots[next].ps;
	byte data[MAX_MSGLEN];
	msg_t msg;
	int i, most, commands;

	Com_Memset( ps, 0, sizeof( *ps ) );
	ps->commandTime = sv.time;
	ps->pm_type = PM_SPECTATOR;
	ps->clientNum = svDemoMatch.clientNum;
	ps->stats[STAT_HEALTH] = 100;
	ps->persistant[PERS_TEAM] = TEAM_SPECTATOR;
	VectorCopy( svDemoMatch.origin, ps->origin );
	VectorCopy( svDemoMatch.angles, ps->viewangles );

	for ( most = MAX_SNAPSHOT_ENTITIES; most >= 16; most /= 2 ) {
		svDemoMatch.snapshots[next].numEntities = SV_DemoMatchEntities( svDemoMatch.snapshots[next].entities, most );

		MSG_Init( &msg, data, sizeof( data ) );
		MSG_WriteLong( &msg, 0 );
		for ( commands = 0; commands < svDemoMatch.numCommands && commands < DEMO_MATCH_COMMANDS && msg.cursize < MAX_MSGLEN / 2; commands++ ) {
			MSG_WriteByte( &msg, svc_serverCommand );
			MSG_WriteLong( &msg, demo->lastCommand + 1 + commands );
			MSG_WriteString( &msg, svDemoMatch.commands[ ( svDemoMatch.firstCommand + commands ) % DEMO_MATCH_WAITING ].text );
		}

		MSG_WriteByte( &msg, svc_snapshot );
		MSG_WriteLong( &msg, sv.time );
		MSG_WriteByte( &msg, demo->lastSnapshot ? 1 : 0 );      // on the one before
		MSG_WriteByte( &msg, svs.snapFlagServerBit );
		i = 0;
		MSG_WriteByte( &msg, 1 );                               // no area is closed
		MSG_WriteData( &msg, &i, 1 );
		MSG_WriteDeltaPlayerstate( &msg, demo->lastSnapshot ? &svDemoMatch.snapshots[last].ps : NULL, ps );
		SV_DemoMatchDelta( &msg, svDemoMatch.snapshots[last].entities, demo->lastSnapshot ? svDemoMatch.snapshots[last].numEntities : 0,
						   svDemoMatch.snapshots[next].entities, svDemoMatch.snapshots[next].numEntities );

		if ( !msg.overflowed && msg.cursize < MAX_MSGLEN - 16 ) {
			break;
		}
	}
	if ( most < 16 || !SV_DemoWriteMessage( demo, demo->lastSequence + 1, &msg ) ) {
		SV_DemoEnd( demo );
		return;
	}
	demo->lastSnapshot = demo->lastSequence;
	demo->lastCommand += commands;
	SV_DemoMatchForget( commands );
	svDemoMatch.last = next;
	if ( demo->size >= DEMO_MAX_FILE ) {
		SV_DemoEnd( demo );
	}
}

/*
==================
SV_DemoMatchFrame
==================
*/
static void SV_DemoMatchFrame( void ) {
	svDemo_t *demo = &svDemos[DEMO_MATCH];
	const client_t *someone = NULL;
	int i;

	if ( sv_autoRecordMatch->integer && svDemoRound.state && !svDemoClosed && !svDemoFailed ) {
		for ( i = 0; i < sv_maxclients->integer && !someone; i++ ) {
			if ( svs.clients[i].state == CS_ACTIVE && svs.clients[i].netchan.remoteAddress.type != NA_BOT ) {
				someone = &svs.clients[i];
			}
		}
	}
	if ( demo->state && ( !someone || svDemoMatch.full ) ) {
		SV_DemoEnd( demo );
	}
	if ( !someone ) {
		return;
	}
	if ( !demo->state ) {
		SV_DemoMatchBegin( demo, someone );
		if ( !demo->state ) {
			return;
		}
	}
	if ( svs.time - svDemoMatch.nextTime >= 0 ) {
		svDemoMatch.nextTime = MAX( svDemoMatch.nextTime + DEMO_MATCH_MSEC, svs.time + 1 );
		if ( svs.time - svDemoMatch.scoresTime >= 0 ) {
			svDemoMatch.scoresTime = svs.time + DEMO_MATCH_SCORES;
			if ( svDemoMatch.knownGame ) {
				SV_DemoMatchScores();
			}
		}
		SV_DemoMatchSnapshot( demo );
	}
}

/*
=============================================================================

FOR THE STATS SITE

=============================================================================
*/

/*
==================
SV_DemoOfRound

The round that is played, or was until just now, 0 none: by this number the
round's stats ask for its demos
==================
*/
int SV_DemoOfRound( void ) {
	return svDemoRound.state == DEMO_ROUND_ON || svDemoRound.state == DEMO_ROUND_OVER ? svDemoRoundPart : 0;
}

/*
==================
SV_DemoNamed

Whether a round has a demo, of the player with this id or of the match (NULL),
that will go to the stats site if its stats do: they say so then
==================
*/
qboolean SV_DemoNamed( int part, const char *id ) {
	svDemoFile_t *file;
	qboolean named = qfalse;
	int i;

	for ( i = 0; i <= MAX_CLIENTS; i++ ) {
		file = svDemos[i].file;
		if ( file && file->part == part && file->match == !id && ( !id || !strcmp( file->id, id ) ) && SV_DemoMayBeSent( &svDemos[i] ) ) {
			file->named = named = qtrue;
		}
	}
	for ( file = svDemoEnded; file; file = file->nextEnded ) {
		if ( file->part == part && file->match == !id && ( !id || !strcmp( file->id, id ) ) ) {
			file->named = named = qtrue;
		}
	}
	return named;
}

/*
==================
SV_DemoSendRound

A round's stats are saved to be sent, and name demos: these follow
==================
*/
void SV_DemoSendRound( int part, const char *stats, const char *match, int round ) {
	int i, at = 0;

	for ( i = 0; i < ARRAY_LEN( svDemoSends ); i++ ) {
		if ( !svDemoSends[i].part ) {
			at = i;
			break;
		}
		if ( svDemoSends[i].part < svDemoSends[at].part ) {
			at = i;     // (the disk is that slow)
		}
	}
	svDemoSends[at].part = part;
	Q_strncpyz( svDemoSends[at].stats, stats, sizeof( svDemoSends[at].stats ) );
	Q_strncpyz( svDemoSends[at].match, match, sizeof( svDemoSends[at].match ) );
	svDemoSends[at].round = round;
}

/*
==================
SV_DemoFreeEnded

Forgets the ended demos of a round, or of all before it, that the thread is
done with
==================
*/
static void SV_DemoFreeEnded( int part, qboolean before ) {
	svDemoFile_t **at = &svDemoEnded, *file;
	qboolean closed;
	int i;

	while ( ( file = *at ) != NULL ) {
		for ( i = 0; i < ARRAY_LEN( svDemoSends ) && svDemoSends[i].part != file->part; i++ ) {
		}
		SV_DemoLock();
		closed = file->closed;
		SV_DemoUnlock();
		if ( closed && ( before ? file->part < part && i == ARRAY_LEN( svDemoSends ) : file->part == part ) ) {
			*at = file->nextEnded;
			free( file );
		} else {
			at = &file->nextEnded;
		}
	}
}

/*
==================
SV_DemoSettle

Hands the demos of a round whose stats go out to sv_ospstats.c, once they are
all written: of two of one player, who left and came back, the longer one
==================
*/
static void SV_DemoSettle( qboolean last ) {
	const svDemoFile_t *files[MAX_CLIENTS + 1], *file;
	const char *slash;
	int i, j, part, num;
	qboolean ready;

	for ( i = 0; i < ARRAY_LEN( svDemoSends ); i++ ) {
		part = svDemoSends[i].part;
		if ( !part || part == svDemoPart ) {
			continue;       // none, or they still run
		}
		ready = qtrue;
		num = 0;
		SV_DemoLock();
		for ( file = svDemoEnded; file; file = file->nextEnded ) {
			if ( file->part != part ) {
				continue;
			}
			if ( !file->closed ) {
				ready = qfalse;
			} else if ( file->whole && file->named ) {
				for ( j = 0; j < num && strcmp( files[j]->id, file->id ); j++ ) {
				}
				if ( j == num && num < ARRAY_LEN( files ) ) {
					files[num++] = file;
				} else if ( j < num && file->size > files[j]->size ) {
					files[j] = file;
				}
			}
		}
		SV_DemoUnlock();
		if ( !ready && !last ) {
			continue;
		}
		for ( j = 0; j < num; j++ ) {
			slash = strrchr( files[j]->path, PATH_SEP );
			SV_OspStatsDemo( svDemoSends[i].stats, svDemoSends[i].match, svDemoSends[i].round, j == num - 1,
							 files[j]->id, files[j]->dir, slash ? slash + 1 : files[j]->path );
		}
		svDemoSends[i].part = 0;
		SV_DemoFreeEnded( part, qfalse );
	}
	// those of rounds whose stats didn't go out: they would have by the next one
	SV_DemoFreeEnded( last ? svDemoPart + 1 : svDemoRoundPart, qtrue );
}

/*
==================
SV_DemoLoad

Has the thread read a demo to send it, without the lines of text. NULL when
that can't be. Then SV_DemoLoaded says when it is there; SV_DemoTakeLoad gives
its bytes away, to be freed with free, and SV_DemoFreeLoad ends it at any time.
==================
*/
svDemoLoad_t *SV_DemoLoad( const char *path, int maxBytes ) {
	svDemoLoad_t *load;

	if ( !svDemoWriterOn ) {
		svDemoWriterOn = SV_DemoStartWriter();
		if ( !svDemoWriterOn ) {
			return NULL;
		}
	}
	load = calloc( 1, sizeof( *load ) );
	if ( !load ) {
		return NULL;
	}
	Q_strncpyz( load->path, path, sizeof( load->path ) );
	load->maxBytes = maxBytes;
	load->job.type = DEMO_JOB_LOAD;
	SV_DemoQueue( &load->job, qtrue );
	return load;
}

qboolean SV_DemoLoaded( svDemoLoad_t *load, const byte **data, int *len, const char **why, qboolean *again ) {
	qboolean done;

	SV_DemoLock();
	done = load->done;
	SV_DemoUnlock();
	if ( !done ) {
		return qfalse;
	}
	*data = load->data;     // NULL: why not
	*len = load->len;
	*why = load->why;
	*again = load->again;
	return qtrue;
}

// (only once it is there)
byte *SV_DemoTakeLoad( svDemoLoad_t *load ) {
	byte *data = load->data;

	free( load );
	return data;
}

void SV_DemoFreeLoad( svDemoLoad_t *load ) {
	qboolean done;

	SV_DemoLock();
	done = load->done;
	load->unwanted = qtrue;
	SV_DemoUnlock();
	if ( done ) {
		free( load->data );
		free( load );
	}
}

/*
==================
SV_DemoFlushFile

Has the thread see to it that a file that was just written is on the disk, also
after a power cut: the server doesn't wait for that. Without the thread the
system does it in its own time
==================
*/
void SV_DemoFlushFile( const char *path ) {
	svDemoFlush_t *flush;

	if ( !svDemoWriterOn ) {
		svDemoWriterOn = SV_DemoStartWriter();
	}
	flush = svDemoWriterOn ? calloc( 1, sizeof( *flush ) ) : NULL;
	if ( flush ) {
		Q_strncpyz( flush->path, path, sizeof( flush->path ) );
		flush->job.type = DEMO_JOB_FLUSH;
		SV_DemoQueue( &flush->job, qtrue );
	}
}

/*
==================
SV_DemoNews

What the thread has to say
==================
*/
static void SV_DemoNews( void ) {
	char why[DEMO_WHY_SIZE], folder[MAX_QPATH + 16];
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
		current = svDemoShared.failedBatch == svDemoBatch;
	}
	deleted = svDemoShared.deleted;
	svDemoShared.deleted = 0;
	Q_strncpyz( folder, svDemoShared.folder, sizeof( folder ) );
	SV_DemoUnlock();

	if ( deleted ) {
		Com_Printf( "%i old file%s deleted from %s (sv_demoKeepDays, sv_demoMaxMB)\n", deleted, deleted == 1 ? "" : "s", folder );
	}
	if ( current ) {
		// (the demos may have ended before, and only the game's text went on)
		if ( !svDemoFailed || svDemoShots.failedBatch != svDemoBatch ) {
			Com_Printf( S_COLOR_YELLOW "WARNING: the recording ends: %s\n", why );
		}
		svDemoShots.failedBatch = svDemoBatch;
		SV_DemoShotsEnd( svDemoRound.state == DEMO_ROUND_COMING );
		if ( !svDemoFailed ) {
			SV_DemoGiveUp( why );
		}
	} else if ( failed ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: the files recorded before these miss their end: %s\n", why );
	}
}

/*
==================
SV_DemoTell

Tells a player what is recorded of them, and where it goes: once, and again
when there is more to tell
==================
*/
static void SV_DemoTell( client_t *cl, svDemo_t *demo ) {
	const qboolean own = demo->state == DEMO_RUNNING;
	const qboolean match = svDemos[DEMO_MATCH].state == DEMO_RUNNING;
	const qboolean ownSent = own && !demo->asked && !demo->teamChat && SV_OspStatsSendsDemos( qfalse );
	const qboolean matchSent = match && SV_OspStatsSendsDemos( qtrue );
	const int now = ( own ? DEMO_TOLD_OWN : 0 ) | ( own && demo->teamChat ? DEMO_TOLD_TEAMCHAT : 0 ) | ( ownSent ? DEMO_TOLD_OWN_SENT : 0 )
					| ( match ? DEMO_TOLD_MATCH : 0 ) | ( matchSent ? DEMO_TOLD_MATCH_SENT : 0 );
	const char *what, *them;

	if ( !( now & ~demo->told ) ) {
		return;
	}
	demo->told |= now;
	if ( own && demo->teamChat ) {
		what = match ? "demos of you, with team chat and private messages, and of each round"
			   : "demos of you: what you see, with team chat and private messages";
	} else if ( own ) {
		what = match ? "demos of you and of each round, without team chat and private messages"
			   : "demos of you: what you see, without team chat and private messages";
	} else {
		what = "a demo of each round, without team chat and private messages";
	}
	SV_SendServerCommand( cl, "chat \"console: " S_COLOR_YELLOW "This server records %s.\"", what );
	if ( ownSent || matchSent ) {
		them = ownSent == own && matchSent == match ? "them" : ownSent ? "those of you" : "those of the rounds";
		SV_SendServerCommand( cl, "chat \"console: " S_COLOR_YELLOW "Anyone can watch %s on %s.\"", them, SV_OspStatsDemoHost() );
	}
}

/*
==================
SV_DemoFrame

Before the snapshots: follow the rounds, end the demos of those who left,
tell the others that they are recorded, hand over what has waited for long,
and add to the demo of the match
==================
*/
void SV_DemoFrame( void ) {
	const int now = Sys_Milliseconds();
	client_t *cl;
	svDemo_t *demo;
	const char *id;
	int i;

	SV_DemoNews();
	if ( svDemoEnded || svDemoSends[0].part || svDemoSends[1].part || svDemoSends[2].part || svDemoSends[3].part ) {
		SV_DemoSettle( qfalse );
	}
	SV_DemoRounds();        // the game may have lines for a file at any time
	if ( svDemoShots.piece && now - svDemoShots.pieceTime >= DEMO_PIECE_MSEC ) {
		SV_DemoShotsHandOver( qfalse );
	}
	if ( !svDemoUsed && !sv_autoRecordDemo->integer && !sv_autoRecordMatch->integer ) {
		return;
	}
	svDemoUsed = qtrue;
	SV_DemoMatchFrame();

	for ( i = 0; i < MAX_CLIENTS; i++ ) {
		demo = &svDemos[i];
		cl = &svs.clients[i];
		if ( i >= sv_maxclients->integer || cl->state < CS_CONNECTED || cl->netchan.remoteAddress.type == NA_BOT ) {
			SV_DemoEnd( demo );
			Com_Memset( demo, 0, sizeof( *demo ) );
			continue;
		}
		demo = SV_DemoOfClient( cl );
		// CS_CONNECTED: a new gamestate is to come
		if ( demo->state && ( cl->state == CS_CONNECTED || !SV_DemoWanted( cl, demo ) ) ) {
			SV_DemoEnd( demo );
		}
		if ( demo->file ) {
			id = SV_OspStatsPlayerId( i );
			if ( id[0] ) {
				Q_strncpyz( demo->file->id, id, sizeof( demo->file->id ) );
			}
		}
		// (once their own has begun, if one is to; nothing can be told before
		// they have the map: SV_AddServerCommand)
		if ( cl->state == CS_ACTIVE && !cl->enteredByRestart && ( demo->state == DEMO_RUNNING || !SV_DemoWanted( cl, demo ) ) ) {
			SV_DemoTell( cl, demo );
		}
	}

	for ( i = 0; i <= MAX_CLIENTS; i++ ) {
		demo = &svDemos[i];
		if ( demo->piece && demo->state == DEMO_RUNNING && now - demo->pieceTime >= DEMO_PIECE_MSEC ) {
			SV_DemoHandOver( demo );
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
	SV_DemoCloseRound();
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

	SV_DemoCloseRound();
	svDemoFailed = qfalse;
	svDemoBatch++;
	svDemoClosed = qfalse;
	svDemoRound.serverId = sv.serverId;     // what the old map's game still says is for no round
	for ( i = 0; i < MAX_CLIENTS; i++ ) {
		svDemos[i].refused = qfalse;
	}
	if ( sv_autoRecordDemo->integer || sv_autoRecordMatch->integer ) {
		SV_WarnPortMoved();
	}
}

/*
==================
SV_DemoShutdown

The server ends: wait for the files, as the program may end too. Before
anything of the server's is freed, so that a fault in there costs no demo
==================
*/
void SV_DemoShutdown( void ) {
	if ( svDemoWriterOn && !SV_DemoWaitForWriter() ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: the last of what was recorded may be missing: the disk doesn't keep up\n" );
	}
	SV_DemoNews();
	if ( svDemoWriterOn ) {
		SV_DemoSettle( qtrue );
	}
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
			what = va( S_COLOR_GREEN "%s/%s%s", demo->file->folder, demo->file->name, demo->file->ext );
			size = demo->size >> 10;
		} else if ( SV_DemoWanted( cl, demo ) ) {
			what = "once the player is in the game";
		} else if ( sv_autoRecordDemo->integer && !demo->refused && !svDemoFailed ) {
			what = "once a round begins";
		} else {
			what = "no";
		}
		Com_Printf( "%2i %s" S_COLOR_WHITE "%*s %9i %s\n", i, cl->name, MAX( 16 - Q_PrintStrlen( cl->name ), 0 ), "", size, what );
	}
	demo = &svDemos[DEMO_MATCH];
	if ( demo->state == DEMO_RUNNING ) {
		Com_Printf( "   the match         %9i " S_COLOR_GREEN "%s/%s%s\n", demo->size >> 10, demo->file->folder, demo->file->name, demo->file->ext );
	} else if ( sv_autoRecordMatch->integer ) {
		Com_Printf( "   the match                   once a round begins\n" );
	}
	if ( svDemoShots.file ) {
		Com_Printf( "   the shots         %9i " S_COLOR_GREEN "%s/%s%s\n", svDemoShots.size >> 10, svDemoShots.file->folder, svDemoShots.file->name,
			svDemoShots.file->ext );
	}
	if ( svDemoFailed ) {
		Com_Printf( S_COLOR_YELLOW "No more demos in this round: %s\n", svDemoWhy );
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
		SV_DemoShotsEnd( qfalse );  // so that all files that are open are of one batch; its lines stay
		svDemoFailed = qfalse;      // try again
		svDemoBatch++;
	}
	for ( i = 0, cl = svs.clients; i < sv_maxclients->integer; i++, cl++ ) {
		if ( cl->state < CS_CONNECTED || cl->netchan.remoteAddress.type == NA_BOT || ( only && cl != only ) ) {
			continue;
		}
		demo = SV_DemoOfClient( cl );
		if ( record ) {
			if ( demo->state == DEMO_RUNNING && only ) {
				Com_Printf( "%s" S_COLOR_WHITE " is recorded already, to %s/%s%s\n", cl->name, demo->file->folder, demo->file->name, demo->file->ext );
			}
			demo->asked = qtrue;
			demo->refused = qfalse;
		} else {
			if ( demo->state == DEMO_RUNNING ) {
				Com_Printf( "Stopped %s/%s%s\n", demo->file->folder, demo->file->name, demo->file->ext );
			}
			demo->refused = qtrue;
			demo->told &= DEMO_TOLD_MATCH | DEMO_TOLD_MATCH_SENT;
			SV_DemoEnd( demo );
			demo->asked = qfalse;       // (after that: SV_DemoMayBeSent)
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
	// (none is archived, like the stats uploader's: a line taken out of the
	// server's config counts at the next start)
	sv_autoRecordDemo = Cvar_Get( "sv_autoRecordDemo", "0", 0 );
	Cvar_CheckRange( sv_autoRecordDemo, 0, 1, qtrue );
	sv_autoRecordMatch = Cvar_Get( "sv_autoRecordMatch", "0", 0 );
	Cvar_CheckRange( sv_autoRecordMatch, 0, 1, qtrue );
	sv_demoTeamChat = Cvar_Get( "sv_demoTeamChat", "0", 0 );
	Cvar_CheckRange( sv_demoTeamChat, 0, 1, qtrue );
	sv_demoInfo = Cvar_Get( "sv_demoInfo", "0", 0 );
	Cvar_CheckRange( sv_demoInfo, 0, 1, qtrue );
	sv_demoKeepDays = Cvar_Get( "sv_demoKeepDays", "7", 0 );
	Cvar_CheckRange( sv_demoKeepDays, 0, 3650, qtrue );
	sv_demoMaxMB = Cvar_Get( "sv_demoMaxMB", "5120", 0 );
	Cvar_CheckRange( sv_demoMaxMB, 0, 16 << 20, qtrue );
	// the number of the game module's call (game/g_public.h)
	Cvar_Get( "sv_demoInfoCall", va( "%i", G_DEMO_INFO ), CVAR_ROM );

	Cmd_AddCommand( "svrecord", SV_DemoRecord_f );
	Cmd_AddCommand( "svstoprecord", SV_DemoStopRecord_f );
}
