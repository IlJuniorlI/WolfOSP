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
WolfOSP: the server's threads

SV_StartThread starts them all: those that write the demos (sv_demo.c) and
send files to a stats site (sv_ospcurl.c), and the helpers here, for work that
can be split among cores.

SV_RunJobs does a number of jobs on the server's thread and on up to
sv_snapshotThreads helpers, and returns when all of them are done. The
server's thread takes jobs like the others, so nothing is ever waited for but
jobs that others are at.

A job may read whatever the server has, as nothing else runs meanwhile, but
may write only what is its own. It can't print, raise errors or call the game
module.

So far the players' snapshots are packed this way (SV_SendClientMessages).
=============================================================================
*/

#ifdef __linux__
#define _GNU_SOURCE     // sched_getaffinity, SCHED_BATCH
#include <sched.h>
#include <sys/resource.h>
#endif
#include "server.h"
#ifdef _WIN32
#include <windows.h>
#include <process.h>
#else
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <unistd.h>
#endif

#define MAX_HELPERS     7
// fewer jobs than this for each thread aren't worth waking one
#define MIN_JOBS        4

static cvar_t *sv_snapshotThreads;
extern cvar_t *cl_shownet;

// under svHelpLock, but for helpers, which is the server's thread's own
static struct {
	int helpers;            // threads that run
	void ( *job )( int index );
	int count;
	int next;               // the first job nobody has taken
	int done;
	qboolean waiting;       // the server's thread, for the last ones
} svHelp;

#ifdef _WIN32
static CRITICAL_SECTION svHelpLock;
static HANDLE svHelpWake, svHelpDone;

#define Lock()          EnterCriticalSection( &svHelpLock )
#define Unlock()        LeaveCriticalSection( &svHelpLock )
#define Post( sem )     ReleaseSemaphore( sem, 1, NULL )
#define Wait( sem )     WaitForSingleObject( sem, INFINITE )
#else
static pthread_mutex_t svHelpLock = PTHREAD_MUTEX_INITIALIZER;
static sem_t svHelpWake, svHelpDone;

#define Lock()          pthread_mutex_lock( &svHelpLock )
#define Unlock()        pthread_mutex_unlock( &svHelpLock )
#define Post( sem )     sem_post( &sem )
#define Wait( sem )     while ( sem_wait( &sem ) && errno == EINTR )
#endif

/*
==================
SV_StartThread

Starts a thread that nobody waits for, with a stack of so many bytes, 0 for
the system's own
==================
*/
qboolean SV_StartThread( svThread_t run, void *arg, int stackSize ) {
#ifdef _WIN32
	uintptr_t thread = _beginthreadex( NULL, stackSize, run, arg, 0, NULL );

	if ( thread ) {
		CloseHandle( (HANDLE)thread );
	}
	return thread != 0;
#else
	pthread_t thread;
	pthread_attr_t attr;
	sigset_t blocked, before;
	qboolean started;

	// the signals to quit are the server's
	sigfillset( &blocked );
	sigdelset( &blocked, SIGSEGV );
	sigdelset( &blocked, SIGBUS );
	sigdelset( &blocked, SIGFPE );
	sigdelset( &blocked, SIGILL );
	pthread_sigmask( SIG_SETMASK, &blocked, &before );
	pthread_attr_init( &attr );
	if ( stackSize ) {
		pthread_attr_setstacksize( &attr, stackSize );
	}
	pthread_attr_setdetachstate( &attr, PTHREAD_CREATE_DETACHED );
	started = pthread_create( &thread, &attr, run, arg ) == 0;
	pthread_attr_destroy( &attr );
	pthread_sigmask( SIG_SETMASK, &before, NULL );
	return started;
#endif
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
SV_TakeJobs

Does jobs until none is left to take
==================
*/
static void SV_TakeJobs( void ) {
	int index;

	Lock();
	while ( svHelp.next < svHelp.count ) {
		index = svHelp.next++;
		Unlock();
		svHelp.job( index );
		Lock();
		svHelp.done++;
	}
	if ( svHelp.waiting && svHelp.done == svHelp.count ) {
		svHelp.waiting = qfalse;
		Post( svHelpDone );
	}
	Unlock();
}

SV_THREAD( SV_Helper ) {
	while ( 1 ) {
		Wait( svHelpWake );
		SV_TakeJobs();
	}
	return 0;
}

/*
==================
SV_Cores

How many cores the server may use: it can be held to some of the machine's
(taskset, containers)
==================
*/
static int SV_Cores( void ) {
#ifdef _WIN32
	DWORD_PTR ours, all;
	int cores = 0;

	if ( !GetProcessAffinityMask( GetCurrentProcess(), &ours, &all ) ) {
		return 1;
	}
	for ( ; ours; ours &= ours - 1 ) {
		cores++;
	}
	return cores;
#else
#ifdef __linux__
	cpu_set_t set;

	// this fails where the machine has more cores than fit in the set
	if ( !sched_getaffinity( 0, sizeof( set ), &set ) ) {
		return CPU_COUNT( &set );
	}
#endif
	return sysconf( _SC_NPROCESSORS_ONLN );
#endif
}

/*
==================
SV_Helpers

How many helpers SV_RunJobs has, after starting those that are missing. A
server that a player hosts has none: the game they play needs the cores.
==================
*/
int SV_Helpers( void ) {
	static qboolean ready, failed;
	static int cores;
	int wanted = com_dedicated->integer ? sv_snapshotThreads->integer : 0;

	// with cl_shownet the message code prints what it packs, which only the
	// server's thread may
	if ( wanted <= 0 || ( cl_shownet && cl_shownet->integer ) ) {
		return 0;
	}
	if ( !ready ) {
		cores = SV_Cores();
#ifdef _WIN32
		InitializeCriticalSection( &svHelpLock );
		svHelpWake = CreateSemaphoreA( NULL, 0, 0x7fffffff, NULL );
		svHelpDone = CreateSemaphoreA( NULL, 0, 1, NULL );
		failed = !svHelpWake || !svHelpDone;
#else
		// macOS has no semaphores of this kind
		failed = sem_init( &svHelpWake, 0, 0 ) || sem_init( &svHelpDone, 0, 0 );
#endif
		if ( failed ) {
			Com_Printf( S_COLOR_YELLOW "WARNING: sv_snapshotThreads doesn't work on this system\n" );
		}
		ready = qtrue;
	}
	// one that waits for another's core would only hold the server up
	wanted = MIN( wanted, cores - 1 );
	while ( svHelp.helpers < wanted && !failed ) {
		if ( SV_StartThread( SV_Helper, NULL, 256 * 1024 ) ) {
			svHelp.helpers++;
		} else {
			Com_Printf( S_COLOR_YELLOW "WARNING: sv_snapshotThreads: can't start a thread, going on with %i\n", svHelp.helpers );
			failed = qtrue;
		}
	}
	return MAX( 0, MIN( wanted, svHelp.helpers ) );
}

/*
==================
SV_RunJobs

Calls job with 0 to count - 1, in no order
==================
*/
void SV_RunJobs( void ( *job )( int index ), int count ) {
	int i, helpers = MIN( SV_Helpers(), count / MIN_JOBS - 1 );

	if ( helpers <= 0 ) {
		for ( i = 0; i < count; i++ ) {
			job( i );
		}
		return;
	}

	Lock();
	svHelp.job = job;
	svHelp.count = count;
	svHelp.next = 0;
	svHelp.done = 0;
	Unlock();
	for ( i = 0; i < helpers; i++ ) {
		Post( svHelpWake );
	}

	SV_TakeJobs();

	Lock();
	svHelp.waiting = svHelp.done < svHelp.count;
	i = svHelp.waiting;
	Unlock();
	if ( i ) {
		Wait( svHelpDone );
	}
}

/*
==================
SV_InitThreads
==================
*/
void SV_InitThreads( void ) {
	sv_snapshotThreads = Cvar_Get( "sv_snapshotThreads", "0", CVAR_ARCHIVE );
	Cvar_CheckRange( sv_snapshotThreads, 0, MAX_HELPERS, qtrue );
}
