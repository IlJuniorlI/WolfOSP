/*
===========================================================================
WolfOSP: a link to a demo, when the game runs already

The link wolfosp:demo/N on a web page starts WolfOSP with --demo-link (see
Sys_DemoLink in sys_main.c). If a WolfOSP of this user runs already, the new
one gives it the number and ends, before it has made a window or written a
file. The number is all that goes over, and CL_WebDemo checks it again: any
program of this user can send one.

Windows: the first game holds a named mutex and has a window that isn't on
the screen, for the number to be posted to. Linux: the first game has a
socket with a name outside the file system, which goes when the game ends,
however that is.
===========================================================================
*/

#ifdef __linux__
#define _GNU_SOURCE			// struct ucred
#endif

#include "../qcommon/q_shared.h"
#include "../qcommon/qcommon.h"
#include "sys_local.h"

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <errno.h>
#include <stddef.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#define DEMOLINK_RETRY	5000	// msec until the next try to be the one that gets links

static qboolean demoLinkOurs;	// this game gets them

#ifdef _WIN32

#define DEMOLINK_NAME	"WolfOSPDemoLink"
#define WM_DEMOLINK		( WM_APP + 1 )

static HANDLE demoLinkMutex;
static HWND demoLinkWindow;
static int demoLinkNumber;

static LRESULT CALLBACK Sys_DemoLinkProc( HWND window, UINT msg, WPARAM wParam, LPARAM lParam )
{
	if( msg == WM_DEMOLINK )
	{
		demoLinkNumber = (int)wParam;
		return 0;
	}
	return DefWindowProcA( window, msg, wParam, lParam );
}

/*
==================
Sys_DemoLinkListen

This game gets the links from now on: qfalse when another one does

Sys_DemoLinkEnd

The game ends, which can take a while, also with an error's dialog open: it
takes no more links, which nobody would look at. It keeps the name, though,
so that a game started by one now waits for its end (Sys_DemoLinkPass)
==================
*/
qboolean Sys_DemoLinkListen( void )
{
	BOOL (WINAPI *changeFilter)( HWND, UINT, DWORD, void * );
	WNDCLASSA wc;
	DWORD error;

	demoLinkMutex = CreateMutexA( NULL, FALSE, DEMOLINK_NAME );
	error = GetLastError( );
	if( error == ERROR_ALREADY_EXISTS || error == ERROR_ACCESS_DENIED )	// (denied: one run as administrator)
	{
		if( demoLinkMutex )
			CloseHandle( demoLinkMutex );
		demoLinkMutex = NULL;
		return qfalse;
	}

	Com_Memset( &wc, 0, sizeof( wc ) );
	wc.lpfnWndProc = Sys_DemoLinkProc;
	wc.hInstance = GetModuleHandleA( NULL );
	wc.lpszClassName = DEMOLINK_NAME;
	RegisterClassA( &wc );
	demoLinkWindow = CreateWindowExA( 0, DEMOLINK_NAME, "", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL );

	// a game run as administrator takes it from a browser that isn't (Windows 7 and up)
	changeFilter = (void *)GetProcAddress( GetModuleHandleA( "user32.dll" ), "ChangeWindowMessageFilterEx" );
	if( demoLinkWindow && changeFilter )
		changeFilter( demoLinkWindow, WM_DEMOLINK, 1 /* MSGFLT_ALLOW */, NULL );

	demoLinkOurs = qtrue;
	return qtrue;
}

// gives NUMBER to the game that gets the links
static qboolean Sys_DemoLinkSend( int number )
{
	HWND window = FindWindowExA( HWND_MESSAGE, NULL, DEMOLINK_NAME, NULL );
	DWORD pid;

	if( !window )
		return qfalse;

	// it may come to the front, as this one, just started by the player, could
	GetWindowThreadProcessId( window, &pid );
	AllowSetForegroundWindow( pid );
	return PostMessageA( window, WM_DEMOLINK, number, 0 ) != 0;
}

// the last number given to this game since the last call, or 0. SDL takes the
// message from the queue, with those of the game's window (IN_Frame). Nothing
// else may: a PeekMessage for this window alone, every frame, let Windows think
// that the game's window had stopped responding. Every 5 seconds it put its own
// ("Ghost") over it: a long frame, and a blink in fullscreen (WolfOSP 1.0.5)
static int Sys_DemoLinkReceive( void )
{
	int number = demoLinkNumber;

	demoLinkNumber = 0;
	return number;
}

void Sys_DemoLinkEnd( void )
{
	if( demoLinkWindow )
		DestroyWindow( demoLinkWindow );
	demoLinkWindow = NULL;
}

static void Sys_DemoLinkClose( void )
{
	Sys_DemoLinkEnd( );
	if( demoLinkMutex )
		CloseHandle( demoLinkMutex );
	demoLinkMutex = NULL;
}

#elif defined(__linux__)

static int demoLinkSocket = -1;

// the socket's name, with a 0 in front: not a file
static socklen_t Sys_DemoLinkAddress( struct sockaddr_un *address )
{
	Com_Memset( address, 0, sizeof( *address ) );
	address->sun_family = AF_UNIX;
	Com_sprintf( address->sun_path + 1, sizeof( address->sun_path ) - 1, "wolfosp-demolink-%u", (unsigned)getuid( ) );
	return offsetof( struct sockaddr_un, sun_path ) + 1 + strlen( address->sun_path + 1 );
}

qboolean Sys_DemoLinkListen( void )
{
	struct sockaddr_un address;
	socklen_t len = Sys_DemoLinkAddress( &address );
	int on = 1;

	demoLinkSocket = socket( AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0 );
	if( demoLinkSocket >= 0 )
	{
		setsockopt( demoLinkSocket, SOL_SOCKET, SO_PASSCRED, &on, sizeof( on ) );
		if( bind( demoLinkSocket, (struct sockaddr *)&address, len ) )
		{
			qboolean taken = errno == EADDRINUSE;

			close( demoLinkSocket );
			demoLinkSocket = -1;
			if( taken )
				return qfalse;
		}
	}

	demoLinkOurs = qtrue;
	return qtrue;
}

static qboolean Sys_DemoLinkSend( int number )
{
	struct sockaddr_un address;
	socklen_t len = Sys_DemoLinkAddress( &address );
	char text[ 16 ];
	int s;
	qboolean sent;

	s = socket( AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0 );
	if( s < 0 )
		return qfalse;

	Com_sprintf( text, sizeof( text ), "%i", number );
	sent = sendto( s, text, strlen( text ), 0, (struct sockaddr *)&address, len ) == strlen( text );
	close( s );
	return sent;
}

static int Sys_DemoLinkReceive( void )
{
	char text[ 16 ];
	union {
		struct cmsghdr align;
		char space[ CMSG_SPACE( sizeof( struct ucred ) ) ];
	} control;
	struct iovec iov = { text, sizeof( text ) - 1 };
	struct msghdr msg;
	struct cmsghdr *c;
	struct ucred sender;
	int len, number = 0;

	while( demoLinkSocket >= 0 )
	{
		Com_Memset( &msg, 0, sizeof( msg ) );
		msg.msg_iov = &iov;
		msg.msg_iovlen = 1;
		msg.msg_control = &control;
		msg.msg_controllen = sizeof( control );

		len = recvmsg( demoLinkSocket, &msg, 0 );
		if( len < 0 )
			break;
		text[ len ] = '\0';

		// this user's programs only
		c = CMSG_FIRSTHDR( &msg );
		if( !c || c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_CREDENTIALS )
			continue;
		Com_Memcpy( &sender, CMSG_DATA( c ), sizeof( sender ) );
		if( sender.uid == getuid( ) )
			number = CL_WebDemoNumber( text );
	}

	return number;
}

void Sys_DemoLinkEnd( void )
{
	if( demoLinkSocket >= 0 )
		shutdown( demoLinkSocket, SHUT_RD );
}

static void Sys_DemoLinkClose( void )
{
	if( demoLinkSocket >= 0 )
		close( demoLinkSocket );
	demoLinkSocket = -1;
}

#else

// (no links there)
qboolean Sys_DemoLinkListen( void ) { return demoLinkOurs = qtrue; }
static qboolean Sys_DemoLinkSend( int number ) { return qfalse; }
static int Sys_DemoLinkReceive( void ) { return 0; }
void Sys_DemoLinkEnd( void ) { }
static void Sys_DemoLinkClose( void ) { }

#endif

/*
==================
Sys_DemoLinkPass

For a game a link has started: the game that runs already plays demo NUMBER
(DEMOLINK_PASSED), there is none (DEMOLINK_FIRST: this one gets the links
now), or it can't be reached. It may be starting, or ending: so it is tried
for some seconds.
==================
*/
demoLinkPass_t Sys_DemoLinkPass( int number )
{
	int start = Sys_Milliseconds( );

	do
	{
		if( Sys_DemoLinkListen( ) )
			return DEMOLINK_FIRST;
		if( Sys_DemoLinkSend( number ) )
			return DEMOLINK_PASSED;
		Sys_Sleep( 50 );
	} while( Sys_Milliseconds( ) - start < 3000 );

	return DEMOLINK_FAILED;
}

/*
==================
Sys_DemoLinkPoll

Every frame of the client: the demo of a link that was clicked, or 0
==================
*/
int Sys_DemoLinkPoll( void )
{
	static int nextTry;

	if( !demoLinkOurs )
	{
		// the game that got them may have ended
		if( Sys_Milliseconds( ) - nextTry < 0 )
			return 0;
		nextTry = Sys_Milliseconds( ) + DEMOLINK_RETRY;
		if( !Sys_DemoLinkListen( ) )
			return 0;
	}
	return Sys_DemoLinkReceive( );
}

/*
==================
Sys_DemoLinkStop

A server started with the game's program plays no demos
==================
*/
void Sys_DemoLinkStop( void )
{
	Sys_DemoLinkClose( );
	demoLinkOurs = qfalse;
}
