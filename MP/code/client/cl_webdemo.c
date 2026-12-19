/*
===========================================================================
WolfOSP: plays a demo of wolfosp.com

"webdemo N" in the console, or the link wolfosp:demo/N on a web page
(sys/sys_demolink.c), gets demo N from the site, keeps it in
osp/demos/wolfosp/ of the home folder, and plays it. Nothing of it happens
while the player is on a server: the demo waits until they have left.

The number is all that is taken from a link. The address is fixed, and
unlike CL_cURL_BeginDownload, which gets a game server's files, this takes
https only, follows no redirect, limits the size, and tells the site nothing
about the player. The state isn't in clc or cls, which are cleared on the
way to a demo.
===========================================================================
*/

#include "client.h"

#define WEBDEMO_URL			"https://www.wolfosp.com/api/demo/"
#define WEBDEMO_DIR			"wolfosp"						// in demos/
#define WEBDEMO_PATH		DEFAULT_FSGAME "/demos/" WEBDEMO_DIR	// in the home folder
#define WEBDEMO_KEEP		20								// demos kept
#define WEBDEMO_MAX_SIZE	( 64 * 1024 * 1024 )			// of a demo, unpacked
#define WEBDEMO_TMP_AGE		3600							// seconds until a .tmp is a crash's

static struct {
	int wanted;					// the demo to play, 0: none
	qboolean told;				// that it waits

	// the download under way
	int number;					// 0: none
	qboolean dropped;			// its demo isn't wanted any more
#ifdef USE_CURL
	CURL *curl;
	CURLM *multi;
#endif
	fileHandle_t file;			// 0 until the first bytes of a demo
	int size;					// written so far
	int percent;				// for the screen, -1: not known
	int protocol;				// from the answer's headers: 60, 61, or 0
	char map[48];				// or ""
	char why[MAX_STRING_CHARS];	// what was wrong with the answer
} wd;

/*
==================
CL_WebDemoNumber

The number of a demo in text: 1 to 9 digits, the first not 0, and nothing
else; or 0
==================
*/
int CL_WebDemoNumber( const char *text ) {
	int i, number = 0;

	for ( i = 0; text[i] >= '0' && text[i] <= '9' && i < 9; i++ ) {
		number = number * 10 + text[i] - '0';
	}
	return text[i] || text[0] == '0' ? 0 : number;
}

/*
==================
CL_WebDemoProblem

In the console, and at the main menu, where nobody sees that, in its box
for errors
==================
*/
static void QDECL CL_WebDemoProblem( const char *fmt, ... ) __attribute__ ((format (printf, 1, 2)));
static void QDECL CL_WebDemoProblem( const char *fmt, ... ) {
	char text[MAX_STRING_CHARS];
	va_list argptr;
	qboolean open;

	va_start( argptr, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );

	Com_Printf( S_COLOR_YELLOW "%s\n", text );

	if ( clc.state == CA_DISCONNECTED && uivm ) {
		// (closing the box empties the cvar it shows. Opened again and again
		// the menu stops with an error, MAX_MODAL_MENUS)
		open = Cvar_VariableString( "com_errorMessage" )[0] != 0;
		Cvar_Set( "com_errorMessage", text );
		if ( !open ) {
			VM_Call( uivm, UI_SET_ACTIVE_MENU, UIMENU_MAIN );
		}
	}
}

// the file of demo NUMBER, recorded with PROTOCOL, or 0 for the one it is
// written to first
static void CL_WebDemoFile( int number, int protocol, char *name, int size ) {
	if ( protocol ) {
		Com_sprintf( name, size, "%i." DEMOEXT "%i", number, protocol );
	} else {
		Com_sprintf( name, size, "%i.tmp", number );
	}
}

static void CL_WebDemoRemove( const char *name ) {
	FS_Remove( FS_BuildOSPath( Cvar_VariableString( "fs_homepath" ), WEBDEMO_PATH, name ) );
}

/*
==================
CL_WebDemoPlay

Plays demo NUMBER if it is in the folder
==================
*/
static qboolean CL_WebDemoPlay( int number ) {
	char name[32];
	int protocol;

	for ( protocol = 60; protocol <= 61; protocol++ ) {
		CL_WebDemoFile( number, protocol, name, sizeof( name ) );
		if ( FS_SV_FileExists( va( WEBDEMO_PATH "/%s", name ) ) ) {
			wd.wanted = 0;
			Cvar_Set( "com_errorMessage", "" );		// of an earlier one, for the menu after the demo
			Cbuf_AddText( va( "demo " WEBDEMO_DIR "/%s\n", name ) );
			return qtrue;
		}
	}
	return qfalse;
}

#ifdef USE_CURL
typedef struct {
	int time;
	const char *name;
} webDemoFile_t;

static int QDECL CL_WebDemoNewer( const void *a, const void *b ) {
	const webDemoFile_t *fa = a, *fb = b;

	return fa->time < fb->time ? 1 : fa->time > fb->time ? -1 : 0;
}

/*
==================
CL_WebDemoTidy

Keeps the last demos. Only files named as those from the site are: a
player's own, or one given a name, stays. NEWEST is the one just fetched.
==================
*/
static void CL_WebDemoTidy( int newest ) {
	char dir[MAX_OSPATH], name[16];
	char **list;
	webDemoFile_t *files;
	int i, n, number, count = 0;

	Q_strncpyz( dir, FS_BuildOSPath( Cvar_VariableString( "fs_homepath" ), WEBDEMO_PATH, "" ), sizeof( dir ) );
	dir[strlen( dir ) - 1] = 0;		// the last separator
	list = Sys_ListFiles( dir, "", NULL, &n, qfalse );
	if ( !list ) {
		return;
	}

	files = Z_Malloc( n * sizeof( *files ) );
	for ( i = 0; i < n; i++ ) {
		const char *extension = COM_GetExtension( list[i] );
		int time = Sys_FileTime( va( "%s%c%s", dir, PATH_SEP, list[i] ) );

		COM_StripExtension( list[i], name, sizeof( name ) );
		number = CL_WebDemoNumber( name );
		if ( !number ) {
			continue;
		}
		if ( !strcmp( extension, DEMOEXT "60" ) || !strcmp( extension, DEMOEXT "61" ) ) {
			files[count].time = number == newest ? INT_MAX : time;
			files[count].name = list[i];
			count++;
		} else if ( !strcmp( extension, "tmp" ) && time < Com_RealTime( NULL ) - WEBDEMO_TMP_AGE ) {
			CL_WebDemoRemove( list[i] );	// the game crashed during its download
		}
	}

	qsort( files, count, sizeof( *files ), CL_WebDemoNewer );
	for ( i = WEBDEMO_KEEP; i < count; i++ ) {
		CL_WebDemoRemove( files[i].name );
	}

	Z_Free( files );
	Sys_FreeFileList( list );
}

/*
==================
CL_WebDemoHeader

The answer's headers, a line a call: how the demo was recorded, and its map.
Only what they can be is taken from them.
==================
*/
static const char *CL_WebDemoValue( const char *line, const char *name ) {
	int len = strlen( name );

	if ( Q_stricmpn( line, name, len ) ) {
		return NULL;
	}
	for ( line += len; *line == ' ' || *line == '\t'; line++ ) {
	}
	return line;
}

static size_t CL_WebDemoHeader( char *data, size_t size, size_t n, void *unused ) {
	char line[128];
	const char *value;
	int i, len = size * n;

	if ( len >= sizeof( line ) ) {
		return len;		// none of ours is as long
	}
	Com_Memcpy( line, data, len );
	while ( len > 0 && ( line[len - 1] == '\r' || line[len - 1] == '\n' || line[len - 1] == ' ' || line[len - 1] == '\t' ) ) {
		len--;
	}
	line[len] = 0;

	if ( !Q_strncmp( line, "HTTP/", 5 ) ) {		// an answer starts (after a 1xx one)
		wd.protocol = 0;
		wd.map[0] = 0;
	} else if ( ( value = CL_WebDemoValue( line, "X-Demo-Protocol:" ) ) != NULL ) {
		wd.protocol = !strcmp( value, "60" ) ? 60 : !strcmp( value, "61" ) ? 61 : 0;
	} else if ( ( value = CL_WebDemoValue( line, "X-Demo-Map:" ) ) != NULL ) {
		for ( i = 0; Q_isalpha( value[i] ) || ( value[i] >= '0' && value[i] <= '9' ) || value[i] == '_' || value[i] == '-'; i++ ) {
		}
		Q_strncpyz( wd.map, value[i] || i >= sizeof( wd.map ) ? "" : value, sizeof( wd.map ) );
	}
	return size * n;
}

/*
==================
CL_WebDemoWrite

The answer's contents, unpacked. The file is made once there is a demo to
put into it; 0 ends the download
==================
*/
static size_t CL_WebDemoWrite( void *data, size_t size, size_t n, void *unused ) {
	char name[32];
	int len = size * n;
	long code = 0;

	if ( wd.dropped ) {
		return 0;
	}

	if ( !wd.file ) {
		qcurl_easy_getinfo( wd.curl, CURLINFO_RESPONSE_CODE, &code );
		if ( code != 200 ) {
			return 0;		// the site's words for it aren't needed
		}
		if ( !wd.protocol ) {
			Com_sprintf( wd.why, sizeof( wd.why ), "wolfosp.com didn't say what demo %i was recorded with, so it can't be played.", wd.number );
			return 0;
		}
		if ( wd.map[0] && FS_ReadFile( va( "maps/%s.bsp", wd.map ), NULL ) <= 0 ) {
			Com_sprintf( wd.why, sizeof( wd.why ), "Demo %i was played on %s, a map you don't have. Put its pk3 into WolfOSP's main folder, then try again.", wd.number, wd.map );
			return 0;
		}
		CL_WebDemoFile( wd.number, 0, name, sizeof( name ) );
		wd.file = FS_SV_FOpenFileWrite( va( WEBDEMO_PATH "/%s", name ) );
	}
	if ( len > WEBDEMO_MAX_SIZE - wd.size ) {
		Com_sprintf( wd.why, sizeof( wd.why ), "Demo %i is too large: more than %i MB.", wd.number, WEBDEMO_MAX_SIZE >> 20 );
		return 0;
	}
	if ( FS_Write( data, len, wd.file ) != len ) {
		Com_sprintf( wd.why, sizeof( wd.why ), "Demo %i can't be saved. Is the disk full?", wd.number );
		return 0;
	}
	wd.size += len;
	return len;
}

// closes the file of the download, if it has one: whether all of it got there
static qboolean CL_WebDemoClose( void ) {
	qboolean good;

	if ( !wd.file ) {
		return qfalse;
	}
	FS_Flush( wd.file );
	good = !FS_WriteFailed( wd.file );
	FS_FCloseFile( wd.file );
	wd.file = 0;
	return good;
}

/*
==================
CL_WebDemoDone

The download ended, with RESULT and the site's CODE
==================
*/
static void CL_WebDemoDone( CURLcode result, long code ) {
	char tmp[32], name[32];
	int number = wd.number;
	qboolean hadFile = wd.file != 0;
	qboolean saved = CL_WebDemoClose();

	CL_WebDemoFile( number, 0, tmp, sizeof( tmp ) );
	if ( result == CURLE_OK && code == 200 && saved ) {
		CL_WebDemoFile( number, wd.protocol, name, sizeof( name ) );
		FS_SV_Rename( va( WEBDEMO_PATH "/%s", tmp ), va( WEBDEMO_PATH "/%s", name ), qtrue );
		CL_WebDemoTidy( number );
		if ( CL_WebDemoPlay( number ) ) {
			return;
		}
	}
	if ( hadFile ) {
		CL_WebDemoRemove( tmp );
	}

	wd.wanted = 0;
	if ( wd.why[0] ) {
		CL_WebDemoProblem( "%s", wd.why );
	} else if ( code == 404 ) {
		CL_WebDemoProblem( "wolfosp.com has no demo %i (any more): it keeps demos for 90 days.", number );
	} else if ( code == 429 ) {
		CL_WebDemoProblem( "wolfosp.com sent many demos to your address and takes a break. Try demo %i again in a few minutes.", number );
	} else if ( code && code != 200 ) {
		CL_WebDemoProblem( "Demo %i can't be had from wolfosp.com right now (it answered %li). Try again later.", number, code );
	} else if ( result != CURLE_OK ) {
		CL_WebDemoProblem( "Demo %i didn't come from wolfosp.com: %s.", number, qcurl_easy_strerror( result ) );
	} else if ( !wd.size ) {
		CL_WebDemoProblem( "wolfosp.com sent an empty demo %i.", number );
	} else {
		CL_WebDemoProblem( "Demo %i can't be saved. Is the disk full?", number );
	}
}

/*
==================
CL_WebDemoEnd

Gives libcurl's handles back. Not during a download: some versions of
libcurl wait here for a name lookup under way, and the game with them (see
CL_cURL_BeginDownload). One not wanted any more ends on its own.
==================
*/
static void CL_WebDemoEnd( void ) {
	if ( wd.curl ) {
		if ( wd.multi ) {
			qcurl_multi_remove_handle( wd.multi, wd.curl );
		}
		qcurl_easy_cleanup( wd.curl );
	}
	if ( wd.multi ) {
		qcurl_multi_cleanup( wd.multi );
	}
	wd.curl = NULL;
	wd.multi = NULL;
	wd.number = 0;
}

/*
==================
CL_WebDemoBegin
==================
*/
static void CL_WebDemoBegin( int number ) {
	if ( !CL_cURL_Init() ) {
		wd.wanted = 0;
#ifdef __linux__
		CL_WebDemoProblem( "Demos of wolfosp.com need libcurl: install the 32-bit one, such as libcurl4:i386." );
#else
		CL_WebDemoProblem( "Demos of wolfosp.com need libcurl, which can't be loaded." );
#endif
		return;
	}

	wd.number = number;
	wd.dropped = qfalse;
	wd.size = 0;
	wd.percent = -1;
	wd.protocol = 0;
	wd.map[0] = wd.why[0] = 0;

	wd.curl = qcurl_easy_init();
	wd.multi = qcurl_multi_init();
	if ( !wd.curl || !wd.multi ) {
		CL_WebDemoDone( CURLE_FAILED_INIT, 0 );
		CL_WebDemoEnd();
		return;
	}

	qcurl_easy_setopt( wd.curl, CURLOPT_URL, va( WEBDEMO_URL "%i", number ) );	// (libcurl copies it)
	// (libcurl 7.85's CURLOPT_PROTOCOLS_STR isn't in older ones)
	qcurl_easy_setopt( wd.curl, CURLOPT_PROTOCOLS, (long)CURLPROTO_HTTPS );
	qcurl_easy_setopt( wd.curl, CURLOPT_FOLLOWLOCATION, 0L );
	qcurl_easy_setopt( wd.curl, CURLOPT_USERAGENT, "WolfOSP" );
	qcurl_easy_setopt( wd.curl, CURLOPT_ACCEPT_ENCODING, "gzip" );		// (or not, without zlib)
	qcurl_easy_setopt( wd.curl, CURLOPT_HEADERFUNCTION, CL_WebDemoHeader );
	qcurl_easy_setopt( wd.curl, CURLOPT_WRITEFUNCTION, CL_WebDemoWrite );
	// as in CL_cURL_BeginDownload, which says why
	qcurl_easy_setopt( wd.curl, CURLOPT_NOSIGNAL, 1L );
	qcurl_easy_setopt( wd.curl, CURLOPT_CONNECTTIMEOUT, 30L );
	qcurl_easy_setopt( wd.curl, CURLOPT_LOW_SPEED_LIMIT, 1L );
	qcurl_easy_setopt( wd.curl, CURLOPT_LOW_SPEED_TIME, 30L );
	qcurl_easy_setopt( wd.curl, CURLOPT_QUICK_EXIT, 1L );
	qcurl_multi_setopt( wd.multi, CURLMOPT_QUICK_EXIT, 1L );
	CL_cURL_KeepLoaded();

	if ( qcurl_multi_add_handle( wd.multi, wd.curl ) != CURLM_OK ) {
		CL_WebDemoDone( CURLE_FAILED_INIT, 0 );
		CL_WebDemoEnd();
		return;
	}
	Com_Printf( "Getting demo %i from wolfosp.com\n", number );
}

/*
==================
CL_WebDemoPerform
==================
*/
static void CL_WebDemoPerform( void ) {
	CURLMsg *msg;
	CURLcode result;
	double total = 0, now = 0;
	long code = 0;
	int n;

	qcurl_multi_perform( wd.multi, &n );
	msg = qcurl_multi_info_read( wd.multi, &n );
	if ( !msg ) {
		qcurl_easy_getinfo( wd.curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD, &total );
		qcurl_easy_getinfo( wd.curl, CURLINFO_SIZE_DOWNLOAD, &now );
		wd.percent = total > 0 && wd.file ? now * 100 / total : -1;
		return;
	}

	result = msg->data.result;
	qcurl_easy_getinfo( wd.curl, CURLINFO_RESPONSE_CODE, &code );
	if ( !wd.dropped ) {
		CL_WebDemoDone( result, code );
	}
	CL_WebDemoEnd();
}
#endif // USE_CURL

/*
==================
CL_WebDemoDrop

Nobody waits for the download under way any more, and nothing of it is left.
It may still go on for a moment, see CL_WebDemoEnd
==================
*/
void CL_WebDemoDrop( void ) {
#ifdef USE_CURL
	char name[32];

	if ( !wd.number || wd.dropped ) {
		return;
	}
	wd.dropped = qtrue;
	if ( wd.file ) {
		CL_WebDemoClose();
		CL_WebDemoFile( wd.number, 0, name, sizeof( name ) );
		CL_WebDemoRemove( name );
	}
#endif
}

/*
==================
CL_WebDemo

Plays demo NUMBER of wolfosp.com, as soon as it can. Also before Com_Init,
from a link that starts the game
==================
*/
void CL_WebDemo( int number ) {
	if ( number < 1 || number > 999999999 ) {
		return;
	}
	if ( wd.number != number ) {
		CL_WebDemoDrop();
	}
	wd.wanted = number;
	wd.told = qfalse;
}

/*
==================
CL_WebDemo_f
==================
*/
void CL_WebDemo_f( void ) {
	int number = Cmd_Argc() == 2 ? CL_WebDemoNumber( Cmd_Argv( 1 ) ) : 0;

	if ( !number ) {
		Com_Printf( "webdemo <number>: plays a demo of wolfosp.com, by the number in its address\n" );
		return;
	}
	CL_WebDemo( number );
}

// whether the player is on a server, their own too, or on the way to one
static qboolean CL_WebDemoInMatch( void ) {
	return com_sv_running->integer || ( clc.state > CA_DISCONNECTED && clc.state != CA_CINEMATIC && !clc.demoplaying );
}

/*
==================
CL_WebDemoFrame
==================
*/
void CL_WebDemoFrame( void ) {
	qboolean inMatch = CL_WebDemoInMatch();
	int number = Sys_DemoLinkPoll();

	// a link was clicked, and this game runs already
	if ( number ) {
		CL_WebDemo( number );
		if ( !inMatch ) {
			IN_RaiseWindow();
		}
	}

#ifdef USE_CURL
	if ( wd.number ) {
		CL_WebDemoPerform();
	}
#endif

	if ( !wd.wanted ) {
		return;
	}

	if ( inMatch ) {
		// not the download either, which would cost them ping
		CL_WebDemoDrop();
		// said when they see it: back in the game, which they left for a
		// click, and with no menu over it
		if ( !wd.told && clc.state == CA_ACTIVE && !com_unfocused->integer && !com_minimized->integer &&
			!( Key_GetCatcher() & ( KEYCATCH_UI | KEYCATCH_CGAME ) ) ) {
			wd.told = qtrue;
			Com_Printf( S_COLOR_YELLOW "Demo %i of wolfosp.com starts when you have left this server.\n", wd.wanted );
		}
		return;
	}
	wd.told = qfalse;

	if ( Q_stricmp( Cvar_VariableString( "fs_game" ), DEFAULT_FSGAME ) ) {
		wd.wanted = 0;
		CL_WebDemoProblem( "The demos of wolfosp.com need OSP, and this game was started with another mod." );
		return;
	}
	if ( CL_WebDemoPlay( wd.wanted ) ) {
		return;
	}
#ifdef USE_CURL
	if ( !wd.number ) {
		CL_WebDemoBegin( wd.wanted );
	}
#else
	wd.wanted = 0;
	CL_WebDemoProblem( "This WolfOSP was built without libcurl, which the demos of wolfosp.com need." );
#endif
}

/*
==================
CL_WebDemoDraw

The download under way, over whatever is on the screen
==================
*/
void CL_WebDemoDraw( void ) {
	char text[64];

	if ( !wd.number || wd.dropped ) {
		return;
	}
	if ( wd.percent >= 0 ) {
		Com_sprintf( text, sizeof( text ), "Getting demo %i: %i%%", wd.number, wd.percent );
	} else {
		Com_sprintf( text, sizeof( text ), "Getting demo %i", wd.number );
	}
	SCR_DrawStringExt( 320 - strlen( text ) * 4, 4, 8, text, g_color_table[7], qtrue, qfalse );
}
