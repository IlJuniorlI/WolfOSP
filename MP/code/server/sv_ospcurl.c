/*
===========================================================================
WolfOSP: the HTTP requests of the stats uploader (sv_ospstats.c), with libcurl

One POST at a time, in a thread of its own: the server only starts it and
looks whether it is over, and waits for nothing of it. (libcurl doesn't wait
for the network, but for each new https connection it reads the system's
certificates, 10 to 35 ms, and Windows asks their issuer whether the site's
was withdrawn.) The site's name is looked up in yet another thread, which is
left to end on its own when the request is over first: libcurl up to 7.37 and
from 7.61 to 8.19 waits for its own lookup, and with a dead DNS server that
takes longer than the request may. libcurl is given the addresses found. The
request is the one ospstats.py makes: HTTP/1.1, the headers it sends, no
proxy, no redirect followed, the certificate checked for https.

Linux loads the system's libcurl when it is first needed (libcurl.so.4,
as the client does for downloads), so the server needs no new library to
start, and works without one (rounds are then kept, not sent). Windows
links the libcurl.a the client links (Schannel: Windows' own TLS and
certificates).
===========================================================================
*/

#include "server.h"

#ifdef _WIN32
#ifndef CURL_STATICLIB
#define CURL_STATICLIB
#endif
#else
#include <dlfcn.h>
#include <signal.h>
#include <unistd.h>
#include <sys/resource.h>
#endif
#include "../curl-8.24.0/include/curl/curl.h"
#ifdef _WIN32
#include <process.h>		// (winsock2.h and ws2tcpip.h come with curl.h)
#else
#include <pthread.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#endif

#ifdef _WIN32
#define OC( f ) f
#else
// the library's functions, by names of their own (the client has its qcurl_*)
static CURLcode (*oc_curl_global_init)( long flags );
static curl_version_info_data *(*oc_curl_version_info)( CURLversion age );
static CURL *(*oc_curl_easy_init)( void );
static CURLcode (*oc_curl_easy_setopt)( CURL *curl, CURLoption option, ... );
static void (*oc_curl_easy_cleanup)( CURL *curl );
static CURLcode (*oc_curl_easy_getinfo)( CURL *curl, CURLINFO info, ... );
static const char *(*oc_curl_easy_strerror)( CURLcode code );
static CURLM *(*oc_curl_multi_init)( void );
static CURLMcode (*oc_curl_multi_cleanup)( CURLM *multi );
static CURLMcode (*oc_curl_multi_add_handle)( CURLM *multi, CURL *curl );
static CURLMcode (*oc_curl_multi_remove_handle)( CURLM *multi, CURL *curl );
static CURLMcode (*oc_curl_multi_perform)( CURLM *multi, int *running );
static CURLMcode (*oc_curl_multi_wait)( CURLM *multi, struct curl_waitfd *more, unsigned numMore, int ms, int *num );
static CURLMsg *(*oc_curl_multi_info_read)( CURLM *multi, int *left );
static struct curl_slist *(*oc_curl_slist_append)( struct curl_slist *list, const char *s );
static void (*oc_curl_slist_free_all)( struct curl_slist *list );

#define OC_FN( f ) { #f, (void **)&oc_##f }
static const struct {
	const char *name;
	void **fn;
} oc_fns[] = {
	OC_FN( curl_global_init ), OC_FN( curl_version_info ), OC_FN( curl_easy_init ), OC_FN( curl_easy_setopt ),
	OC_FN( curl_easy_cleanup ), OC_FN( curl_easy_getinfo ), OC_FN( curl_easy_strerror ), OC_FN( curl_multi_init ),
	OC_FN( curl_multi_cleanup ), OC_FN( curl_multi_add_handle ), OC_FN( curl_multi_remove_handle ),
	OC_FN( curl_multi_perform ), OC_FN( curl_multi_wait ), OC_FN( curl_multi_info_read ), OC_FN( curl_slist_append ),
	OC_FN( curl_slist_free_all )
};
static const char *oc_libs[] = { "libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so" };
#define OC( f ) oc_##f
#endif

#define OC_KEEP		2000		// bytes of the answer kept (ospstats reads as much)

static qboolean oc_loaded;
static char oc_why[256];		// why libcurl can't be used, once it was tried
static char oc_version[128];
static unsigned oc_versionNum;	// the libcurl loaded, as 0xXXYYZZ

// A POST. The server fills it in and starts its thread, which has it alone
// until over is set. The last of the two to let go of it frees it
typedef struct {
	CURLM *multi;				// with the line to the site, which the next one may go on with
	CURL *easy;
	struct curl_slist *headers;
	struct curl_slist *resolve;	// the addresses looked up, for CURLOPT_RESOLVE
	char *body;
	char host[256];
	int port;
	int timeout;				// in ms
	int extra;					// and what a demo gets on top, once the name is found
	char error[CURL_ERROR_SIZE];
	ospAnswer_t answer;
	int refs;					// the thread's and the server's
	int over;					// the answer is there
	int dropped;				// nobody waits for it any more
} ocRequest_t;

static ocRequest_t *oc_request;	// the one under way
static CURLM *oc_multi;			// between two requests: the last one's
static int oc_threads;			// requests' threads that run
static int oc_quit;				// the program ends
static qboolean oc_used;			// a request was started (the server's thread only)

// refs, over, dropped, oc_threads and oc_quit are read and written by both sides
#define OC_GET( v )			__atomic_load_n( &( v ), __ATOMIC_ACQUIRE )
#define OC_SET( v, n )		__atomic_store_n( &( v ), n, __ATOMIC_RELEASE )
#define OC_ADD( v, n )		__atomic_add_fetch( &( v ), n, __ATOMIC_ACQ_REL )

/*
=============================================================================

THREADS

What runs in them calls nothing of the engine's that prints, raises an error,
or returns a buffer all share (va).

=============================================================================
*/

#ifdef _WIN32
typedef unsigned ( __stdcall *ocThread_t )( void *arg );
#define OC_THREAD( name )	static unsigned __stdcall name( void *arg )
#else
typedef void *( *ocThread_t )( void *arg );
#define OC_THREAD( name )	static void *name( void *arg )
#endif

static qboolean OC_StartThread( ocThread_t run, void *arg ) {
#ifdef _WIN32
	HANDLE h = (HANDLE)_beginthreadex( NULL, 0, run, arg, 0, NULL );

	if ( h ) {
		CloseHandle( h );
	}
	return h != 0;
#else
	pthread_t t;
	pthread_attr_t attr;
	sigset_t blocked, before;
	qboolean started;

	pthread_attr_init( &attr );
	pthread_attr_setdetachstate( &attr, PTHREAD_CREATE_DETACHED );
	// the signals to quit are the server's
	sigfillset( &blocked );
	sigdelset( &blocked, SIGSEGV );
	sigdelset( &blocked, SIGBUS );
	sigdelset( &blocked, SIGFPE );
	sigdelset( &blocked, SIGILL );
	pthread_sigmask( SIG_SETMASK, &blocked, &before );
	started = pthread_create( &t, &attr, run, arg ) == 0;
	pthread_sigmask( SIG_SETMASK, &before, NULL );
	pthread_attr_destroy( &attr );
	return started;
#endif
}

static void OC_Sleep( int ms ) {
#ifdef _WIN32
	Sleep( ms );
#else
	usleep( ms * 1000 );
#endif
}

/*
=============================================================================

LOOKING UP THE SITE'S NAME

In a thread that is never waited for: the request's thread reads what it found
once it is done, and when the request is over first, the lookup's ends on its
own later, and the last of the two frees the lookup.

=============================================================================
*/

typedef struct {
	char host[256];
	char addrs[512];		// what was found, for CURLOPT_RESOLVE: "1.2.3.4,[2001:db8::1]"
	int refs;				// the thread's and the request's
	qboolean done;
#ifdef _WIN32
	CRITICAL_SECTION lock;
#else
	pthread_mutex_t lock;
#endif
} ocLookup_t;

static void OC_Lock( ocLookup_t *l ) {
#ifdef _WIN32
	EnterCriticalSection( &l->lock );
#else
	pthread_mutex_lock( &l->lock );
#endif
}

static void OC_Unlock( ocLookup_t *l ) {
#ifdef _WIN32
	LeaveCriticalSection( &l->lock );
#else
	pthread_mutex_unlock( &l->lock );
#endif
}

static void OC_Release( ocLookup_t *l ) {
	int refs;

	OC_Lock( l );
	refs = --l->refs;
	OC_Unlock( l );
	if ( !refs ) {
#ifdef _WIN32
		DeleteCriticalSection( &l->lock );
#else
		pthread_mutex_destroy( &l->lock );
#endif
		free( l );
	}
}

static void OC_LookUp( ocLookup_t *l ) {
	struct addrinfo hints, *res, *ai;
	char addrs[sizeof( l->addrs )], one[80];
	int pass, len = 0;

	addrs[0] = 0;
	Com_Memset( &hints, 0, sizeof( hints ) );
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	if ( getaddrinfo( l->host, NULL, &hints, &res ) == 0 ) {
		// IPv4 first; IPv6 in brackets, as CURLOPT_RESOLVE takes them
		for ( pass = 0; pass < 2; pass++ ) {
			for ( ai = res; ai; ai = ai->ai_next ) {
				int n;

				if ( ai->ai_family != ( pass ? AF_INET6 : AF_INET )
						|| getnameinfo( ai->ai_addr, ai->ai_addrlen, one, sizeof( one ), NULL, 0, NI_NUMERICHOST )
						|| strchr( one, '%' ) ) {	// (a link-local address with its interface)
					continue;
				}
				// (no Com_sprintf: it prints when it cuts, and this is not the main thread)
				n = strlen( one );
				if ( len + ( len ? 1 : 0 ) + ( pass ? 2 : 0 ) + n >= sizeof( addrs ) ) {
					continue;
				}
				if ( len ) {
					addrs[len++] = ',';
				}
				if ( pass ) {
					addrs[len++] = '[';
				}
				memcpy( addrs + len, one, n );
				len += n;
				if ( pass ) {
					addrs[len++] = ']';
				}
				addrs[len] = 0;
			}
		}
		freeaddrinfo( res );
	}
	OC_Lock( l );
	Q_strncpyz( l->addrs, addrs, sizeof( l->addrs ) );
	l->done = qtrue;
	OC_Unlock( l );
	OC_Release( l );
}

OC_THREAD( OC_LookUpThread ) {
	OC_LookUp( arg );
	return 0;
}

// starts looking host up (NULL when no thread could be started)
static ocLookup_t *OC_StartLookUp( const char *host ) {
	ocLookup_t *l = calloc( 1, sizeof( *l ) );

	if ( !l ) {
		return NULL;
	}
	Q_strncpyz( l->host, host, sizeof( l->host ) );
	l->refs = 2;
#ifdef _WIN32
	InitializeCriticalSection( &l->lock );
#else
	pthread_mutex_init( &l->lock, NULL );
#endif
	if ( !OC_StartThread( OC_LookUpThread, l ) ) {
		l->refs = 1;
		OC_Release( l );
		return NULL;
	}
	return l;
}

// whether host is an address, which needs no lookup
static qboolean OC_Numeric( const char *host ) {
	struct addrinfo hints, *res;

	Com_Memset( &hints, 0, sizeof( hints ) );
	hints.ai_family = AF_UNSPEC;
	hints.ai_flags = AI_NUMERICHOST;
	if ( getaddrinfo( host, NULL, &hints, &res ) ) {
		return qfalse;
	}
	freeaddrinfo( res );
	return qtrue;
}

// The program ends: not under a request's thread, which may be in the TLS
// library that exit takes down
static void OC_AtExit( void ) {
	int i;

	OC_SET( oc_quit, 1 );
	for ( i = 0; i < 100 && OC_GET( oc_threads ); i++ ) {
		OC_Sleep( 10 );
	}
	if ( oc_used ) {
		OC_Sleep( 10 );		// the last one has counted itself out, maybe just now, and ends
	}
}

/*
==================
SV_OspCurlLoad

Makes libcurl ready, the first time: whether it can be used (if not, why
in SV_OspCurlWhy).
==================
*/
qboolean SV_OspCurlLoad( void ) {
	curl_version_info_data *info;

	if ( oc_loaded ) {
		return qtrue;
	}
	if ( oc_why[0] ) {
		return qfalse;
	}
#ifndef _WIN32
	{
		void *lib = NULL;
		int i;

		for ( i = 0; i < ARRAY_LEN( oc_libs ) && !lib; i++ ) {
			lib = dlopen( oc_libs[i], RTLD_NOW );
		}
		if ( !lib ) {
			Com_sprintf( oc_why, sizeof( oc_why ), "%s cannot be loaded: install libcurl (the 32-bit one, "
				"e.g. libcurl4:i386)", oc_libs[0] );
			return qfalse;
		}
		for ( i = 0; i < ARRAY_LEN( oc_fns ); i++ ) {
			*oc_fns[i].fn = dlsym( lib, oc_fns[i].name );
			if ( !*oc_fns[i].fn ) {
				Com_sprintf( oc_why, sizeof( oc_why ), "the libcurl found has no %s", oc_fns[i].name );
				dlclose( lib );
				return qfalse;
			}
		}
	}
	// The requests run with CURLOPT_NOSIGNAL (libcurl must not use signals in a
	// game server): libcurl then doesn't keep SIGPIPE away itself, from a TLS
	// library that writes to a connection the site has closed. Sys_PlatformInit
	// ignores it.
#endif
	if ( OC( curl_global_init )( CURL_GLOBAL_DEFAULT ) != CURLE_OK ) {
		Q_strncpyz( oc_why, "libcurl could not start", sizeof( oc_why ) );
		return qfalse;
	}
	info = OC( curl_version_info )( CURLVERSION_NOW );
	oc_versionNum = info->version_num;
	Com_sprintf( oc_version, sizeof( oc_version ), "libcurl %s%s%s", info->version,
		info->ssl_version ? ", " : " (no TLS: https can't be used)", info->ssl_version ? info->ssl_version : "" );
	atexit( OC_AtExit );	// (after the TLS library's own, so it comes before)
	oc_loaded = qtrue;
	return qtrue;
}

// why libcurl can't be used ("" when it can, or wasn't tried)
const char *SV_OspCurlWhy( void ) {
	return oc_why;
}

// libcurl's version and TLS library ("" before it is loaded)
const char *SV_OspCurlVersion( void ) {
	return oc_loaded ? oc_version : "";
}

static size_t OC_Body( char *data, size_t size, size_t n, void *arg ) {
	ospAnswer_t *a = arg;
	size_t len = size * n, room = OC_KEEP - a->textLen;

	if ( room > 0 ) {
		size_t take = len < room ? len : room;

		Com_Memcpy( a->text + a->textLen, data, take );
		a->textLen += take;
		a->text[a->textLen] = 0;
	}
	return len;
}

static size_t OC_Header( char *data, size_t size, size_t n, void *arg ) {
	ospAnswer_t *a = arg;
	size_t len = size * n;
	char line[256];

	if ( len >= 5 && !Q_strncmp( data, "HTTP/", 5 ) ) {
		a->retryAfter[0] = 0;		// a new answer (after a 1xx one)
	} else if ( len > 12 && len < sizeof( line ) && !Q_stricmpn( data, "Retry-After:", 12 ) ) {
		char *v, *e;

		Com_Memcpy( line, data, len );
		line[len] = 0;
		for ( v = line + 12; *v == ' ' || *v == '\t'; v++ ) {
		}
		for ( e = v + strlen( v ); e > v && ( e[-1] == '\r' || e[-1] == '\n' || e[-1] == ' ' || e[-1] == '\t' ); e-- ) {
		}
		*e = 0;
		Q_strncpyz( a->retryAfter, v, sizeof( a->retryAfter ) );
	}
	return len;
}

// the thread or the server lets go of the request
static void OC_Free( ocRequest_t *r ) {
	if ( OC_ADD( r->refs, -1 ) ) {
		return;
	}
	if ( r->easy ) {
		OC( curl_easy_cleanup )( r->easy );
	}
	if ( r->multi ) {
		OC( curl_multi_cleanup )( r->multi );
	}
	if ( r->headers ) {
		OC( curl_slist_free_all )( r->headers );
	}
	if ( r->resolve ) {
		OC( curl_slist_free_all )( r->resolve );
	}
	free( r->body );
	free( r );
}

// there is no answer: why
static void QDECL OC_Fail( ocRequest_t *r, const char *fmt, ... ) __attribute__( ( format( printf, 2, 3 ) ) );
static void QDECL OC_Fail( ocRequest_t *r, const char *fmt, ... ) {
	va_list args;

	va_start( args, fmt );
	Q_vsnprintf( r->answer.error, sizeof( r->answer.error ), fmt, args );
	va_end( args );
	r->answer.error[sizeof( r->answer.error ) - 1] = 0;
}

static qboolean OC_Unwanted( ocRequest_t *r ) {
	return OC_GET( r->dropped ) || OC_GET( oc_quit );
}

// list with s added (unchanged, and *ok qfalse, when it can't be)
static struct curl_slist *OC_Add( struct curl_slist *list, const char *s, qboolean *ok ) {
	struct curl_slist *longer;

	if ( !*ok ) {
		return list;
	}
	longer = OC( curl_slist_append )( list, s );
	if ( !longer ) {
		*ok = qfalse;
		return list;
	}
	return longer;
}

/*
==================
OC_FindHost

Looks the site's name up and gives libcurl the addresses. qfalse: the request
is over, or nobody waits for it any more
==================
*/
static qboolean OC_FindHost( ocRequest_t *r ) {
	const int started = Sys_Milliseconds();
	ocLookup_t *l = OC_StartLookUp( r->host );
	char addrs[sizeof( l->addrs )], entry[sizeof( r->host ) + sizeof( addrs ) + 16];
	qboolean done, ok = qtrue;
	int spent;

	if ( !l ) {
		return qtrue;		// left to libcurl
	}
	while ( 1 ) {
		spent = Sys_Milliseconds() - started;
		OC_Lock( l );
		done = l->done;
		Q_strncpyz( addrs, l->addrs, sizeof( addrs ) );
		OC_Unlock( l );
		if ( done || spent >= r->timeout || OC_Unwanted( r ) ) {
			break;
		}
		OC_Sleep( 10 );
	}
	OC_Release( l );		// a lookup under way ends on its own
	if ( !done ) {
		OC_Fail( r, "Resolving timed out after %d milliseconds", spent );
		return qfalse;
	}
	if ( !addrs[0] ) {
		OC_Fail( r, "Could not resolve host: %s", r->host );
		return qfalse;
	}
	// libcurl before 7.59 takes one address (an entry of more, not at
	// all), and before 7.57 without brackets
	if ( oc_versionNum < 0x073b00 ) {
		char *comma = strchr( addrs, ',' );

		if ( comma ) {
			*comma = 0;
		}
		if ( addrs[0] == '[' && oc_versionNum < 0x073900 ) {
			size_t n = strlen( addrs );

			memmove( addrs, addrs + 1, n - 2 );
			addrs[n - 2] = 0;
		}
	}
	// libcurl takes these, not its own lookup: an older entry for the
	// host is dropped first (one given this way never expires). Com_sprintf
	// prints when it cuts, which this thread may not; entry holds the longest.
	Com_sprintf( entry, sizeof( entry ), "-%s:%d", r->host, r->port );
	r->resolve = OC_Add( NULL, entry, &ok );
	Com_sprintf( entry, sizeof( entry ), "%s:%d:%s", r->host, r->port, addrs );
	r->resolve = OC_Add( r->resolve, entry, &ok );
	if ( !ok ) {
		OC_Fail( r, "out of memory" );
		return qfalse;
	}
	OC( curl_easy_setopt )( r->easy, CURLOPT_RESOLVE, r->resolve );
	// what is left of the time, for the rest
	OC( curl_easy_setopt )( r->easy, CURLOPT_TIMEOUT_MS, (long)( MAX( r->timeout - spent, 1000 ) + r->extra ) );
	return qtrue;
}

/*
==================
OC_Finished

Whether libcurl is through with the request; then its answer, or why there was
none, is in r->answer
==================
*/
static qboolean OC_Finished( ocRequest_t *r ) {
	CURLMsg *m;
	int left;

	while ( ( m = OC( curl_multi_info_read )( r->multi, &left ) ) != NULL ) {
		if ( m->msg != CURLMSG_DONE || m->easy_handle != r->easy ) {
			continue;
		}
		if ( m->data.result == CURLE_OK ) {
			long status = 0;

			OC( curl_easy_getinfo )( r->easy, CURLINFO_RESPONSE_CODE, &status );
			r->answer.status = (int)status;
			if ( !r->answer.status ) {
				// no status line: an HTTP/0.9 answer, which only a libcurl older
				// than 7.66 takes (newer ones fail it with an error of their own)
				OC_Fail( r, "not an HTTP answer" );
			}
		} else {
			double begun = 0;

			// 0 until there is a connection
			r->answer.begun = OC( curl_easy_getinfo )( r->easy, CURLINFO_PRETRANSFER_TIME, &begun ) == CURLE_OK && begun > 0;
			OC_Fail( r, "%s", r->error[0] ? r->error : OC( curl_easy_strerror )( m->data.result ) );
		}
		return qtrue;
	}
	return qfalse;
}

// the request, from the lookup to its answer
static void OC_Post( ocRequest_t *r ) {
	int running, num;

	if ( !r->multi && !( r->multi = OC( curl_multi_init )() ) ) {
		OC_Fail( r, "out of memory" );
		return;
	}
	// a name is looked up first (an address, or a lookup that can't be
	// started, is left to libcurl)
	if ( !OC_Numeric( r->host ) && !OC_FindHost( r ) ) {
		return;
	}
	if ( OC( curl_multi_add_handle )( r->multi, r->easy ) != CURLM_OK ) {
		OC_Fail( r, "libcurl could not start the request" );
		return;
	}
	while ( !OC_Unwanted( r ) ) {
		if ( OC( curl_multi_perform )( r->multi, &running ) > CURLM_OK ) {
			OC_Fail( r, "libcurl could not go on with the request" );
			break;
		}
		if ( OC_Finished( r ) ) {
			break;
		}
		num = 0;
		OC( curl_multi_wait )( r->multi, NULL, 0, 100, &num );
		if ( !num ) {
			OC_Sleep( 10 );		// it doesn't wait when there is no connection to wait for
		}
	}
	OC( curl_multi_remove_handle )( r->multi, r->easy );
}

OC_THREAD( OC_PostThread ) {
	ocRequest_t *r = arg;
	// on a busy machine it waits for a free processor: also where the server
	// fills most of a single one, its ticks begin in time
#ifdef _WIN32
	SetThreadPriority( GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL );
#elif defined( __linux__ )
	// 0: on Linux, this thread alone. 10 below the server's own, which an
	// administrator may have set
	setpriority( PRIO_PROCESS, 0, MIN( getpriority( PRIO_PROCESS, 0 ) + 10, 19 ) );
#endif

	OC_Post( r );
	OC( curl_easy_cleanup )( r->easy );
	r->easy = NULL;
	free( r->body );		// (the server has better to do: a demo is large)
	r->body = NULL;
	OC_SET( r->over, 1 );
	OC_Free( r );
	OC_ADD( oc_threads, -1 );
	return 0;
}

/*
==================
SV_OspCurlStart

Starts a POST of body (len bytes) to url (whose host and port these are),
with ospstats' headers: whether it started (why not in err). The key goes
in the x-api-key header only. The body is the request's from here on, also
when it didn't start, and is freed with it (free).

demo: for a demo, its headers, NULL after the last. It goes no faster than
speed bytes a second (0: no limit), and timeout is how long it may stand still.
==================
*/
qboolean SV_OspCurlStart( const char *url, const char *host, int port, const char *matchId, const char *key,
	const char *const *demo, char *body, int len, int timeout, int speed, char *err, int errSize ) {
	static const char *fixed[] = {
		"Expect:",			// no "Expect: 100-continue": the body goes with the request, as ospstats sends it
		"Accept:"			// nor curl's "Accept: */*"
	};
	char header[1100];
	ocRequest_t *r;
	qboolean ok = qtrue;
	CURL *e;
	int i;

	if ( !oc_loaded || oc_request ) {
		Q_strncpyz( err, oc_request ? "a request is under way" : "libcurl is not loaded", errSize );
		free( body );
		return qfalse;
	}
	r = calloc( 1, sizeof( *r ) );
	if ( !r ) {
		Q_strncpyz( err, "out of memory", errSize );
		free( body );
		return qfalse;
	}
	r->refs = 1;
	r->body = body;
	r->easy = e = OC( curl_easy_init )();
	if ( !e ) {
		Q_strncpyz( err, "libcurl could not make a request", errSize );
		OC_Free( r );
		return qfalse;
	}
	// header names exactly as rtcwPro's API reads them (it looks up "matchid" as written)
	Com_sprintf( header, sizeof( header ), "matchid: %s", matchId );
	r->headers = OC_Add( NULL, header, &ok );
	Com_sprintf( header, sizeof( header ), "x-api-key: %s", key );
	r->headers = OC_Add( r->headers, header, &ok );
	Com_Memset( header, 0, sizeof( header ) );
	r->headers = OC_Add( r->headers, demo ? "Content-Type: application/octet-stream" : "Content-Type: text/plain", &ok );
	for ( i = 0; i < ARRAY_LEN( fixed ); i++ ) {
		r->headers = OC_Add( r->headers, fixed[i], &ok );
	}
	for ( i = 0; demo && demo[i]; i++ ) {
		r->headers = OC_Add( r->headers, demo[i], &ok );
	}
	if ( !ok ) {
		Q_strncpyz( err, "out of memory", errSize );
		OC_Free( r );
		return qfalse;
	}

	OC( curl_easy_setopt )( e, CURLOPT_URL, url );
	OC( curl_easy_setopt )( e, CURLOPT_PROTOCOLS, (long)( CURLPROTO_HTTP | CURLPROTO_HTTPS ) );
	OC( curl_easy_setopt )( e, CURLOPT_REDIR_PROTOCOLS, (long)( CURLPROTO_HTTP | CURLPROTO_HTTPS ) );
	OC( curl_easy_setopt )( e, CURLOPT_FOLLOWLOCATION, 0L );
	OC( curl_easy_setopt )( e, CURLOPT_PROXY, "" );		// no proxy, whatever the environment says
	OC( curl_easy_setopt )( e, CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1 );
	OC( curl_easy_setopt )( e, CURLOPT_SSL_VERIFYPEER, 1L );
	OC( curl_easy_setopt )( e, CURLOPT_SSL_VERIFYHOST, 2L );
	OC( curl_easy_setopt )( e, CURLOPT_NOSIGNAL, 1L );
	if ( !demo ) {
		// a connection per file, as ospstats
		OC( curl_easy_setopt )( e, CURLOPT_FRESH_CONNECT, 1L );
		OC( curl_easy_setopt )( e, CURLOPT_FORBID_REUSE, 1L );
	} else {
		// demos share one. A line that takes less than 10 KB a second (or half
		// the speed it may have) isn't one for demos
		const int slowest = speed && speed < 20 * 1024 ? speed / 2 : 10 * 1024;

		r->extra = len / slowest * 1000;
		OC( curl_easy_setopt )( e, CURLOPT_CONNECTTIMEOUT, (long)timeout );
		OC( curl_easy_setopt )( e, CURLOPT_LOW_SPEED_LIMIT, 1L );
		OC( curl_easy_setopt )( e, CURLOPT_LOW_SPEED_TIME, (long)timeout );
		OC( curl_easy_setopt )( e, CURLOPT_MAX_SEND_SPEED_LARGE, (curl_off_t)speed );
	}
	OC( curl_easy_setopt )( e, CURLOPT_TIMEOUT, (long)( timeout + r->extra / 1000 ) );
	OC( curl_easy_setopt )( e, CURLOPT_HTTPHEADER, r->headers );
	OC( curl_easy_setopt )( e, CURLOPT_POSTFIELDSIZE, (long)len );
	OC( curl_easy_setopt )( e, CURLOPT_POSTFIELDS, body );
	OC( curl_easy_setopt )( e, CURLOPT_WRITEFUNCTION, OC_Body );
	OC( curl_easy_setopt )( e, CURLOPT_WRITEDATA, &r->answer );
	OC( curl_easy_setopt )( e, CURLOPT_HEADERFUNCTION, OC_Header );
	OC( curl_easy_setopt )( e, CURLOPT_HEADERDATA, &r->answer );
	OC( curl_easy_setopt )( e, CURLOPT_ERRORBUFFER, r->error );
	Q_strncpyz( r->host, host, sizeof( r->host ) );
	r->port = port;
	r->timeout = timeout * 1000;
	r->multi = oc_multi;
	oc_multi = NULL;

	r->refs = 2;
	OC_ADD( oc_threads, 1 );
	oc_used = qtrue;
	if ( !OC_StartThread( OC_PostThread, r ) ) {
		OC_ADD( oc_threads, -1 );
		r->refs = 1;
		OC_Free( r );
		Q_strncpyz( err, "the thread that sends can't be started", errSize );
		return qfalse;
	}
	oc_request = r;
	return qtrue;
}

/*
==================
SV_OspCurlPoll

Whether the POST under way is over, and then its answer (or why there was
none) in a.
==================
*/
qboolean SV_OspCurlPoll( ospAnswer_t *a ) {
	ocRequest_t *r = oc_request;

	if ( !r || !OC_GET( r->over ) ) {
		return qfalse;
	}
	*a = r->answer;
	oc_multi = r->multi;
	r->multi = NULL;
	OC_Free( r );
	oc_request = NULL;
	return qtrue;
}

// drops the POST under way, if any (its answer will not be known): its thread
// soon ends
void SV_OspCurlStop( void ) {
	if ( oc_request ) {
		OC_SET( oc_request->dropped, 1 );
		OC_Free( oc_request );
		oc_request = NULL;
	}
}
