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
===========================================================================
WolfOSP: the Windows installer's helper (wolfosp-setup.nsi)

A small console program the installer unpacks into its temporary folder
and runs hidden (nsExec): what NSIS's own script can't do well. It is
never installed.

    retail REPORT DIR
        Looks for RtCW 1.41's pak files in DIR (an RtCW folder, its main
        folder, or a folder with the pk3 files) and checks them as WolfOSP
        does (files.c FS_CheckPak0 and FS_CheckMPPaks: the checksum the
        engine takes from a pk3's list of files). Writes what it found to
        REPORT. Exit status: 0 all there, 1 WolfOSP starts but something
        is missing or not 1.41's, 2 WolfOSP can't start with these, 3 no
        RtCW files in DIR.
    retail-copy DIR MAIN LIST
        Copies the pak files of DIR that WolfOSP can use into MAIN, and
        writes the names of those it copied to LIST, one a line (not those
        MAIN had already, nor those it replaced there: the uninstaller
        removes what is listed, and only that). RtCW 1.41's file in MAIN
        is never replaced. Exit
        status: 0 all copied or there, 1 some missing or of no use, 2 some
        could not be copied, 3 no RtCW files in DIR (none copied).
    cfgcheck IN OUT REPORT [--compress] [--hdsound] [--rules SERVER.cfg]...
             [--cvars LIST] [--removed LIST]
        Checks a player's config (wolfconfig_mp.cfg) for WolfOSP and writes
        it to OUT, fixed where a line would fail or break a rule, with the
        player's binds and other settings kept. REPORT says what was
        changed and why, and what only needs telling. --compress also
        turns texture compression on (r_ext_compressed_textures 2, which
        the HD texture packs need); --hdsound sets what the HD sound pack
        needs without OpenAL. --rules: the cvar rules (sv_cvar) of a server
        config, which a server running it holds its players to. --cvars:
        the engine's cvars, a name a line (with "latched" after one that
        changes only at the next start); --removed: cvars-removed.txt.
        Exit status: 0 nothing changed (OUT is IN with CRLF line ends),
        1 changed (LF line ends when CRLF would make OUT more than
        WolfOSP runs of a config), 2 not a config WolfOSP can use (OUT
        not written).
    probe REPORT URL...
        Writes the size of the file at each URL (https only) to REPORT, a
        line each, -1 when not known. Exit status: 0, or 1 when a
        connection failed (the URLs after it are not tried).
    fetch URL PAKKEY DEST
        Downloads URL (https only) to DEST, through DEST.part, and keeps it
        only when it is exactly the pack PAKKEY was made from (make-pakkey.py:
        the same list of files, and each file's data the checksum the list
        gives). A DEST that is that pack already is not downloaded again.
        Exit status: 0 DEST is the pack, 2 it is not (not downloaded, not
        that pack, DEST not writable, or PAKKEY unreadable).
    verify PK3 PAKKEY
        Only the check. Exit status: 0 it is the pack, 1 not.

The helper itself failing (out of memory, a file it must write, a wrong
command line) exits 9, which no command gives as its answer.

Paths are UTF-8 inside, UTF-16 to Windows. A REPORT is UTF-16LE with a
byte order mark on Windows (NSIS reads it with FileReadUTF16LE, Notepad
too), UTF-8 elsewhere; what goes to the console is ASCII, as nsExec shows
it.

On Windows it downloads with WinHTTP (Windows' own TLS and certificates);
built for Linux, only to test it, with libcurl.
===========================================================================
*/

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <errno.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <curl/curl.h>
#endif

#include "zlib.h"

#define ARRAY_LEN( a ) ( sizeof( a ) / sizeof( ( a )[0] ) )

/*
==============================================================================

Text: a growing buffer, and the report

==============================================================================
*/

typedef struct {
	char *s;
	size_t len, size;
} text_t;

static void Die( const char *fmt, ... );
static int Usage( void );

#define HELPER_FAILED	9	// the helper itself failed: no command's answer

static void T_Reserve( text_t *t, size_t more ) {
	if ( t->len + more + 1 > t->size ) {
		size_t size = t->size ? t->size : 256;
		while ( size < t->len + more + 1 ) {
			size *= 2;
		}
		t->s = realloc( t->s, size );
		if ( !t->s ) {
			Die( "out of memory" );
		}
		t->size = size;
		t->s[t->len] = 0;	// (a text nothing was added to is "")
	}
}

static void T_Add( text_t *t, const char *s, size_t len ) {
	T_Reserve( t, len );
	memcpy( t->s + t->len, s, len );
	t->len += len;
	t->s[t->len] = 0;
}

static void T_Puts( text_t *t, const char *s ) {
	T_Add( t, s, strlen( s ) );
}

static void T_Printf( text_t *t, const char *fmt, ... ) {
	va_list ap;
	int n;

	va_start( ap, fmt );
	n = vsnprintf( NULL, 0, fmt, ap );
	va_end( ap );
	if ( n < 0 ) {
		return;
	}
	T_Reserve( t, (size_t)n );
	va_start( ap, fmt );
	vsnprintf( t->s + t->len, (size_t)n + 1, fmt, ap );
	va_end( ap );
	t->len += (size_t)n;
}

static void T_Free( text_t *t ) {
	free( t->s );
	t->s = NULL;
	t->len = t->size = 0;
}

static text_t report;

static void Report( const char *fmt, ... ) {
	va_list ap;
	char buf[4096];

	va_start( ap, fmt );
	vsnprintf( buf, sizeof( buf ), fmt, ap );
	va_end( ap );
	T_Puts( &report, buf );
}

// to the console, as ASCII (nsExec shows the lines in the installer's log)
static void Say( const char *fmt, ... ) {
	va_list ap;
	char buf[4096], *p, *q;

	va_start( ap, fmt );
	vsnprintf( buf, sizeof( buf ), fmt, ap );
	va_end( ap );
	// ASCII only (the installer's log reads it in the ANSI code page): a
	// ? for each other character, of however many UTF-8 bytes
	for ( p = q = buf; *p; p++ ) {
		unsigned char ch = (unsigned char)*p;

		if ( ( ch & 0xc0 ) == 0x80 ) {
			continue;
		}
		*q++ = ch >= 0x80 || ( ch < 0x20 && ch != '\n' ) ? '?' : (char)ch;
	}
	*q = 0;
	fputs( buf, stdout );
	fflush( stdout );
}

static void Die( const char *fmt, ... ) {
	va_list ap;
	char buf[2048];

	va_start( ap, fmt );
	vsnprintf( buf, sizeof( buf ), fmt, ap );
	va_end( ap );
	Say( "%s\n", buf );
	exit( HELPER_FAILED );
}

/*
==============================================================================

Files, with UTF-8 names

==============================================================================
*/

#ifdef _WIN32
static wchar_t *Widen( const char *s ) {
	int n = MultiByteToWideChar( CP_UTF8, 0, s, -1, NULL, 0 );
	wchar_t *w;

	if ( n <= 0 ) {
		Die( "a name that isn't UTF-8" );
	}
	w = malloc( n * sizeof( *w ) );
	if ( !w ) {
		Die( "out of memory" );
	}
	MultiByteToWideChar( CP_UTF8, 0, s, -1, w, n );
	return w;
}

static char *Narrow( const wchar_t *w ) {
	int n = WideCharToMultiByte( CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL );
	char *s;

	if ( n <= 0 ) {
		Die( "a name that can't be UTF-8" );
	}
	s = malloc( n );
	if ( !s ) {
		Die( "out of memory" );
	}
	WideCharToMultiByte( CP_UTF8, 0, w, -1, s, n, NULL, NULL );
	return s;
}
#define PATH_SEP '\\'
#else
#define PATH_SEP '/'
#endif

static FILE *U_Open( const char *path, const char *mode ) {
#ifdef _WIN32
	wchar_t *w = Widen( path ), *m = Widen( mode );
	FILE *f = _wfopen( w, m );

	free( w );
	free( m );
	return f;
#else
	return fopen( path, mode );
#endif
}

static int U_Remove( const char *path ) {
#ifdef _WIN32
	wchar_t *w = Widen( path );
	int ok = DeleteFileW( w );

	free( w );
	return ok ? 0 : -1;
#else
	return remove( path );
#endif
}

// renames, replacing a file of the new name
static int U_Rename( const char *from, const char *to ) {
#ifdef _WIN32
	wchar_t *wf = Widen( from ), *wt = Widen( to );
	int ok = MoveFileExW( wf, wt, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH );

	free( wf );
	free( wt );
	return ok ? 0 : -1;
#else
	return rename( from, to );
#endif
}

// 1 a folder, 2 a file, 0 neither (or not there)
static int U_Kind( const char *path ) {
#ifdef _WIN32
	wchar_t *w = Widen( path );
	DWORD a = GetFileAttributesW( w );

	free( w );
	if ( a == INVALID_FILE_ATTRIBUTES ) {
		return 0;
	}
	return ( a & FILE_ATTRIBUTE_DIRECTORY ) ? 1 : 2;
#else
	struct stat st;

	if ( stat( path, &st ) ) {
		return 0;
	}
	return S_ISDIR( st.st_mode ) ? 1 : S_ISREG( st.st_mode ) ? 2 : 0;
#endif
}

static int64_t U_Size( FILE *f ) {
#ifdef _WIN32
	int64_t size;

	if ( _fseeki64( f, 0, SEEK_END ) ) {
		return -1;
	}
	size = _ftelli64( f );
	rewind( f );
	return size;
#else
	off_t size;

	if ( fseeko( f, 0, SEEK_END ) ) {
		return -1;
	}
	size = ftello( f );
	rewind( f );
	return size;
#endif
}

static int U_Seek( FILE *f, int64_t at ) {
#ifdef _WIN32
	return _fseeki64( f, at, SEEK_SET );
#else
	return fseeko( f, (off_t)at, SEEK_SET );
#endif
}

// free space on the disk that holds folder DIR, or -1 when not known
static int64_t U_FreeSpace( const char *dir ) {
#ifdef _WIN32
	wchar_t *w = Widen( dir );
	ULARGE_INTEGER avail;
	BOOL ok = GetDiskFreeSpaceExW( w, &avail, NULL, NULL );

	free( w );
	return ok ? (int64_t)avail.QuadPart : -1;
#else
	struct statvfs st;

	if ( statvfs( dir, &st ) ) {
		return -1;
	}
	return (int64_t)st.f_bavail * (int64_t)st.f_frsize;
#endif
}

static char *Join( const char *dir, const char *name ) {
	size_t dl = strlen( dir ), nl = strlen( name );
	char *s = malloc( dl + nl + 2 );

	if ( !s ) {
		Die( "out of memory" );
	}
	memcpy( s, dir, dl );
	if ( dl && dir[dl - 1] != '/' && dir[dl - 1] != '\\' ) {
		s[dl++] = PATH_SEP;
	}
	memcpy( s + dl, name, nl + 1 );
	return s;
}

static char *Dup( const char *s ) {
	char *d = malloc( strlen( s ) + 1 );

	if ( !d ) {
		Die( "out of memory" );
	}
	strcpy( d, s );
	return d;
}

// the folder part of a path ("" when it has none)
static char *DirOf( const char *path ) {
	char *d = Dup( path ), *p, *cut = NULL;

	for ( p = d; *p; p++ ) {
		if ( *p == '/' || *p == '\\' ) {
			cut = p;
		}
	}
	if ( !cut ) {
		d[0] = 0;
	} else if ( cut == d || ( cut == d + 2 && d[1] == ':' ) ) {
		cut[1] = 0;	// the root keeps its separator
	} else {
		*cut = 0;
	}
	return d;
}

static const char *BaseName( const char *path ) {
	const char *p, *b = path;

	for ( p = path; *p; p++ ) {
		if ( *p == '/' || *p == '\\' ) {
			b = p + 1;
		}
	}
	return b;
}

static int AsciiCaseEqual( const char *a, const char *b ) {
	for ( ; *a && *b; a++, b++ ) {
		if ( tolower( (unsigned char)*a ) != tolower( (unsigned char)*b ) ) {
			return 0;
		}
	}
	return !*a && !*b;
}

// the entry of folder DIR named NAME in any case (Windows doesn't care, a
// Linux test does), NULL when there is none: KIND 1 a folder, 2 a file
static char *FindInDir( const char *dir, const char *name, int kind ) {
	char *found = NULL;
#ifdef _WIN32
	char *pattern = Join( dir, "*" );
	wchar_t *w = Widen( pattern );
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW( w, &fd );

	free( w );
	free( pattern );
	if ( h == INVALID_HANDLE_VALUE ) {
		return NULL;
	}
	do {
		char *n = Narrow( fd.cFileName );
		int isdir = ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) != 0;

		if ( AsciiCaseEqual( n, name ) && isdir == ( kind == 1 ) ) {
			found = Join( dir, n );
		}
		free( n );
	} while ( !found && FindNextFileW( h, &fd ) );
	FindClose( h );
#else
	DIR *d = opendir( dir );
	struct dirent *e;

	if ( !d ) {
		return NULL;
	}
	while ( !found && ( e = readdir( d ) ) ) {
		if ( AsciiCaseEqual( e->d_name, name ) ) {
			char *p = Join( dir, e->d_name );

			if ( U_Kind( p ) == kind ) {
				found = p;
			} else {
				free( p );
			}
		}
	}
	closedir( d );
#endif
	return found;
}

static int ReadAll( const char *path, unsigned char **data, size_t *len, size_t max ) {
	FILE *f = U_Open( path, "rb" );
	int64_t size;

	*data = NULL;
	*len = 0;
	if ( !f ) {
		return -1;
	}
	size = U_Size( f );
	if ( size < 0 || (uint64_t)size > max ) {
		fclose( f );
		return size < 0 ? -1 : -2;
	}
	*data = malloc( (size_t)size + 1 );
	if ( !*data ) {
		fclose( f );
		return -1;
	}
	if ( size && fread( *data, 1, (size_t)size, f ) != (size_t)size ) {
		free( *data );
		*data = NULL;
		fclose( f );
		return -1;
	}
	( *data )[size] = 0;
	*len = (size_t)size;
	fclose( f );
	return 0;
}

static int WriteAll( const char *path, const void *data, size_t len ) {
	FILE *f = U_Open( path, "wb" );

	if ( !f ) {
		return -1;
	}
	if ( len && fwrite( data, 1, len, f ) != len ) {
		fclose( f );
		return -1;
	}
	return fclose( f ) ? -1 : 0;
}

// the report as the installer reads it
static void WriteReport( const char *path ) {
#ifdef _WIN32
	text_t crlf = { 0 };
	const char *p;
	wchar_t *w;
	int ok;

	for ( p = report.s ? report.s : ""; *p; p++ ) {
		if ( *p == '\n' ) {
			T_Add( &crlf, "\r", 1 );
		}
		T_Add( &crlf, p, 1 );
	}
	T_Reserve( &crlf, 0 );
	w = Widen( crlf.s );
	{
		size_t n = wcslen( w );
		wchar_t *bom = malloc( ( n + 1 ) * sizeof( *bom ) );

		if ( !bom ) {
			Die( "out of memory" );
		}
		bom[0] = 0xfeff;
		memcpy( bom + 1, w, n * sizeof( *w ) );
		ok = !WriteAll( path, bom, ( n + 1 ) * sizeof( *bom ) );
		free( bom );
	}
	free( w );
	T_Free( &crlf );
	if ( !ok ) {
		Die( "could not write %s", path );
	}
#else
	if ( WriteAll( path, report.s ? report.s : "", report.len ) ) {
		Die( "could not write %s", path );
	}
#endif
}

/*
==============================================================================

MD4 (RFC 1320), for the engine's checksum of a pk3 (Com_BlockChecksum)

==============================================================================
*/

#define MD4_F( x, y, z ) ( ( ( x ) & ( y ) ) | ( ~( x ) & ( z ) ) )
#define MD4_G( x, y, z ) ( ( ( x ) & ( y ) ) | ( ( x ) & ( z ) ) | ( ( y ) & ( z ) ) )
#define MD4_H( x, y, z ) ( ( x ) ^ ( y ) ^ ( z ) )
#define ROL( x, n ) ( ( ( x ) << ( n ) ) | ( ( x ) >> ( 32 - ( n ) ) ) )

static void MD4_Block( uint32_t st[4], const unsigned char *p ) {
	static const int r1[4] = { 3, 7, 11, 19 }, r2[4] = { 3, 5, 9, 13 }, r3[4] = { 3, 9, 11, 15 };
	static const int o3[16] = { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 };
	uint32_t x[16], a = st[0], b = st[1], c = st[2], d = st[3], t;
	int i;

	for ( i = 0; i < 16; i++ ) {
		x[i] = p[i * 4] | ( p[i * 4 + 1] << 8 ) | ( p[i * 4 + 2] << 16 ) | ( (uint32_t)p[i * 4 + 3] << 24 );
	}
	for ( i = 0; i < 16; i++ ) {
		t = a + MD4_F( b, c, d ) + x[i];
		a = d; d = c; c = b; b = ROL( t, r1[i % 4] );
	}
	for ( i = 0; i < 16; i++ ) {
		t = a + MD4_G( b, c, d ) + x[( i % 4 ) * 4 + i / 4] + 0x5a827999;
		a = d; d = c; c = b; b = ROL( t, r2[i % 4] );
	}
	for ( i = 0; i < 16; i++ ) {
		t = a + MD4_H( b, c, d ) + x[o3[i]] + 0x6ed9eba1;
		a = d; d = c; c = b; b = ROL( t, r3[i % 4] );
	}
	st[0] += a; st[1] += b; st[2] += c; st[3] += d;
}

// Com_BlockChecksum: the four words of the MD4, xored
static uint32_t BlockChecksum( const unsigned char *data, size_t len ) {
	uint32_t st[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
	unsigned char tail[128];
	size_t i, rest;
	uint64_t bits = (uint64_t)len * 8;

	for ( i = 0; i + 64 <= len; i += 64 ) {
		MD4_Block( st, data + i );
	}
	rest = len - i;
	memset( tail, 0, sizeof( tail ) );
	memcpy( tail, data + i, rest );
	tail[rest] = 0x80;
	rest = rest < 56 ? 64 : 128;
	for ( i = 0; i < 8; i++ ) {
		tail[rest - 8 + i] = (unsigned char)( bits >> ( 8 * i ) );
	}
	MD4_Block( st, tail );
	if ( rest == 128 ) {
		MD4_Block( st, tail + 64 );
	}
	return st[0] ^ st[1] ^ st[2] ^ st[3];
}

/*
==============================================================================

Zip files (pk3): the list of files at their end

==============================================================================
*/

typedef struct {
	const unsigned char *raw;	// the entry in the list
	size_t rawLen;
	uint16_t flags, method, nameLen;
	uint32_t crc, csize, usize, offset;
	const char *name;		// not ended: nameLen bytes
} zentry_t;

typedef struct {
	unsigned char *dir;		// the list, then the end record
	uint32_t dirSize, dirOffset;
	int count;
	zentry_t *e;
	int64_t fileSize;
	int64_t endPos;		// where the end record is
	int64_t before;		// bytes in front of the zip (unzip.c's byte_before_the_zipfile): the offsets count from there
} zipdir_t;

static uint16_t Get16( const unsigned char *p ) {
	return (uint16_t)( p[0] | ( p[1] << 8 ) );
}

static uint32_t Get32( const unsigned char *p ) {
	return p[0] | ( p[1] << 8 ) | ( p[2] << 16 ) | ( (uint32_t)p[3] << 24 );
}

static void Zip_Free( zipdir_t *z ) {
	free( z->dir );
	free( z->e );
	memset( z, 0, sizeof( *z ) );
}

// reads the list of files of an open zip as the engine's unzip.c reads it
// (unzOpenInternal); 0, or -1 with ERR
static int Zip_ReadDir( FILE *f, zipdir_t *z, char *err, size_t errSize ) {
	unsigned char *tail;
	size_t tailLen, at, i;
	int64_t size, tailStart, endPos;
	long end = -1;
	uint16_t count;
	uint32_t dirSize, dirOffset;

	memset( z, 0, sizeof( *z ) );
	size = U_Size( f );
	if ( size < 22 ) {
		snprintf( err, errSize, "it is not a zip file" );
		return -1;
	}
	z->fileSize = size;
	// the end record: the last "PK\5\6" that starts in the last 64 KB and 22
	// bytes, whatever its comment's length says (unz64local_SearchCentralDir)
	tailLen = size < 22 + 65535 ? (size_t)size : 22 + 65535;
	tailStart = size - (int64_t)tailLen;
	tail = malloc( tailLen );
	if ( !tail || U_Seek( f, tailStart ) || fread( tail, 1, tailLen, f ) != tailLen ) {
		free( tail );
		snprintf( err, errSize, "it could not be read" );
		return -1;
	}
	for ( at = tailLen - 4 + 1; at-- > 0; ) {
		if ( !memcmp( tail + at, "PK\5\6", 4 ) ) {
			end = (long)at;
			break;
		}
	}
	if ( end < 0 || (size_t)end + 22 > tailLen ) {
		free( tail );
		snprintf( err, errSize, "it is not a zip file (no end record)" );
		return -1;
	}
	endPos = tailStart + end;
	count = Get16( tail + end + 10 );
	dirSize = Get32( tail + end + 12 );
	dirOffset = Get32( tail + end + 16 );
	if ( Get16( tail + end + 4 ) || Get16( tail + end + 6 ) || Get16( tail + end + 8 ) != count ) {
		free( tail );
		snprintf( err, errSize, "it is a zip in several parts" );
		return -1;
	}
	if ( count == 0xffff || dirSize == 0xffffffff || dirOffset == 0xffffffff ) {
		free( tail );
		snprintf( err, errSize, "it is a ZIP64 zip, which no RtCW pak or WolfOSP pack is" );
		return -1;
	}
	free( tail );
	// the list ends where the end record starts: unzip.c takes any bytes
	// between them as bytes in front of the zip, and reads the list and the
	// files that much further on
	if ( (int64_t)dirOffset + dirSize > endPos ) {
		snprintf( err, errSize, "its list of files is not where it says" );
		return -1;
	}
	if ( dirSize > ( 64 << 20 ) ) {
		snprintf( err, errSize, "its list of files is too big" );
		return -1;
	}
	z->endPos = endPos;
	z->before = endPos - ( (int64_t)dirOffset + dirSize );
	z->dir = malloc( (size_t)dirSize + 22 + 1 );
	z->e = calloc( count ? count : 1, sizeof( *z->e ) );
	if ( !z->dir || !z->e || U_Seek( f, z->before + dirOffset ) ||
	     fread( z->dir, 1, (size_t)dirSize + 22, f ) != (size_t)dirSize + 22 ) {
		Zip_Free( z );
		snprintf( err, errSize, "its list of files could not be read" );
		return -1;
	}
	z->dirSize = dirSize;
	z->dirOffset = dirOffset;
	z->count = count;
	for ( at = 0, i = 0; i < count; i++ ) {
		unsigned char *p = z->dir + at;
		size_t len;

		if ( at + 46 > dirSize || memcmp( p, "PK\1\2", 4 ) ) {
			Zip_Free( z );
			snprintf( err, errSize, "its list of files breaks off after %u of %u", (unsigned)i, (unsigned)count );
			return -1;
		}
		len = 46 + (size_t)Get16( p + 28 ) + Get16( p + 30 ) + Get16( p + 32 );
		if ( at + len > dirSize ) {
			Zip_Free( z );
			snprintf( err, errSize, "its list of files breaks off after %u of %u", (unsigned)i, (unsigned)count );
			return -1;
		}
		z->e[i].raw = p;
		z->e[i].rawLen = len;
		z->e[i].flags = Get16( p + 8 );
		z->e[i].method = Get16( p + 10 );
		z->e[i].crc = Get32( p + 16 );
		z->e[i].csize = Get32( p + 20 );
		z->e[i].usize = Get32( p + 24 );
		z->e[i].nameLen = Get16( p + 28 );
		z->e[i].offset = Get32( p + 42 );
		z->e[i].name = (const char *)p + 46;
		at += len;
	}
	return 0;
}

// the engine's checksum of a pk3 (files.c FS_LoadZipFile): the MD4 of the
// CRCs of its files that aren't empty, as its list gives them
static uint32_t Zip_Checksum( const zipdir_t *z ) {
	unsigned char *buf = malloc( (size_t)z->count * 4 + 1 );
	size_t n = 0;
	int i;
	uint32_t sum;

	if ( !buf ) {
		Die( "out of memory" );
	}
	for ( i = 0; i < z->count; i++ ) {
		if ( z->e[i].usize > 0 ) {
			buf[n++] = (unsigned char)z->e[i].crc;
			buf[n++] = (unsigned char)( z->e[i].crc >> 8 );
			buf[n++] = (unsigned char)( z->e[i].crc >> 16 );
			buf[n++] = (unsigned char)( z->e[i].crc >> 24 );
		}
	}
	sum = BlockChecksum( buf, n );
	free( buf );
	return sum;
}

// a pk3's checksum, or -1 with ERR
static int PakChecksum( const char *path, uint32_t *sum, char *err, size_t errSize ) {
	FILE *f = U_Open( path, "rb" );
	zipdir_t z;

	if ( !f ) {
		snprintf( err, errSize, "it could not be opened" );
		return -1;
	}
	if ( Zip_ReadDir( f, &z, err, errSize ) ) {
		fclose( f );
		return -1;
	}
	*sum = Zip_Checksum( &z );
	Zip_Free( &z );
	fclose( f );
	return 0;
}

/*
==============================================================================

RtCW's pak files

==============================================================================
*/

enum {
	NEED_EXACT,	// WolfOSP doesn't start without it, nor with another one
	NEED,		// doesn't start without it; another one only warns
	WANT		// starts without it
};

// the checksums of pak0 and mp_pak0-5 are files.c's (pak_checksums,
// mppak_checksums); those of mp_bin and the map paks are RtCW 1.41's, as
// its patch and the Steam and GOG versions have them
static const struct {
	const char *name;
	uint32_t checksum;
	int need;
	const char *what;
} retailPaks[] = {
	{ "pak0.pk3", 1886207346u, NEED_EXACT, NULL },
	{ "mp_pak0.pk3", 764840216u, NEED, NULL },
	{ "mp_pak1.pk3", 3271408778u, NEED, NULL },
	{ "mp_pak2.pk3", 125907563u, NEED, NULL },
	{ "mp_pak3.pk3", 131270674u, NEED, NULL },
	{ "mp_pak4.pk3", 4157518497u, NEED, NULL },
	{ "mp_pak5.pk3", 2149774797u, NEED, NULL },
	{ "mp_bin.pk3", 4022537001u, WANT, "RtCW's own game and menus" },
	{ "mp_pakmaps0.pk3", 3141475498u, WANT, "mp_trenchtoast" },
	{ "mp_pakmaps1.pk3", 1789456988u, WANT, "mp_ice" },
	{ "mp_pakmaps2.pk3", 2901265978u, WANT, "mp_keep" },
	{ "mp_pakmaps3.pk3", 2648256446u, WANT, "mp_chateau" },
	{ "mp_pakmaps4.pk3", 536894334u, WANT, "mp_tram" },
	{ "mp_pakmaps5.pk3", 4282459832u, WANT, "mp_dam" },
	{ "mp_pakmaps6.pk3", 2031588061u, WANT, "mp_rocket" },
};

enum { PAK_OK, PAK_MISSING, PAK_OTHER, PAK_BAD };

typedef struct {
	char *path;
	int state;
	uint32_t checksum;
	char err[256];
} pakstate_t;

// the folder of DIR that holds RtCW's pk3 files: DIR/main (Main on
// Windows), or DIR itself; NULL when neither has one
static char *FindRetailMain( const char *dir ) {
	char *main;
	size_t i;

	if ( U_Kind( dir ) != 1 ) {
		return NULL;
	}
	main = FindInDir( dir, "main", 1 );
	if ( main ) {
		for ( i = 0; i < ARRAY_LEN( retailPaks ); i++ ) {
			char *p = FindInDir( main, retailPaks[i].name, 2 );

			if ( p ) {
				free( p );
				return main;
			}
		}
		free( main );
	}
	for ( i = 0; i < ARRAY_LEN( retailPaks ); i++ ) {
		char *p = FindInDir( dir, retailPaks[i].name, 2 );

		if ( p ) {
			free( p );
			return Dup( dir );
		}
	}
	return NULL;
}

static void CheckRetail( const char *main, pakstate_t *st ) {
	size_t i;

	for ( i = 0; i < ARRAY_LEN( retailPaks ); i++ ) {
		memset( &st[i], 0, sizeof( st[i] ) );
		st[i].path = FindInDir( main, retailPaks[i].name, 2 );
		if ( !st[i].path ) {
			st[i].state = PAK_MISSING;
		} else if ( PakChecksum( st[i].path, &st[i].checksum, st[i].err, sizeof( st[i].err ) ) ) {
			st[i].state = PAK_BAD;
		} else {
			st[i].state = st[i].checksum == retailPaks[i].checksum ? PAK_OK : PAK_OTHER;
		}
	}
}

static void ListNames( text_t *t, const pakstate_t *st, int state, int needMin, int needMax ) {
	size_t i;
	int n = 0;

	for ( i = 0; i < ARRAY_LEN( retailPaks ); i++ ) {
		if ( st[i].state == state && retailPaks[i].need >= needMin && retailPaks[i].need <= needMax ) {
			T_Printf( t, "%s%s", n++ ? ", " : "", retailPaks[i].name );
		}
	}
}

// the paks an RtCW not patched to 1.41 lacks (README-WolfOSP.txt):
// mp_pak3.pk3 on, the ones after it in retailPaks
static int IsPatchPak( size_t i ) {
	return i >= 4;
}

static int Cmd_Retail( const char *reportPath, const char *dir ) {
	pakstate_t st[ARRAY_LEN( retailPaks )];
	char *main = FindRetailMain( dir );
	int fatal = 0, warn = 0, missing = 0, missingPatch = 0, unpatched = 0;
	size_t i;
	text_t names = { 0 };

	if ( !main ) {
		Report( "No RtCW pak files in %s: choose the folder RtCW is installed in (it has a Main folder with pak0.pk3 and mp_pak0.pk3 in it).\n", dir );
		WriteReport( reportPath );
		return 3;
	}
	CheckRetail( main, st );
	for ( i = 0; i < ARRAY_LEN( retailPaks ); i++ ) {
		if ( st[i].state == PAK_MISSING ) {
			missing++;
			if ( IsPatchPak( i ) ) {
				missingPatch++;
			}
		}
		if ( retailPaks[i].need <= NEED && st[i].state != PAK_OK &&
		     ( st[i].state != PAK_OTHER || retailPaks[i].need == NEED_EXACT ) ) {
			fatal = 1;
		} else if ( st[i].state != PAK_OK ) {
			warn = 1;
		}
	}
	// an RtCW patched only so far: each patch brings the next mp_pak, so
	// the ones missing are the last of mp_pak3 to mp_pak5 (one missing
	// before one that is there: the files are gone, not the patch)
	for ( i = 4; i <= 6; i++ ) {
		if ( st[i].state == PAK_MISSING ) {
			unpatched = 1;
		} else if ( unpatched ) {
			unpatched = 0;
			break;
		}
	}
	Report( "RtCW's pak files in %s:\n", main );
	if ( !fatal && !warn ) {
		Report( "all %u are there, RtCW 1.41's.\n", (unsigned)ARRAY_LEN( retailPaks ) );
	}

	if ( missing ) {
		ListNames( &names, st, PAK_MISSING, NEED_EXACT, WANT );
		Report( "\nMissing: %s.\n", names.s );
		T_Free( &names );
		if ( unpatched && st[0].state != PAK_MISSING && st[1].state != PAK_MISSING ) {
			Report( "RtCW's patches bring %s: this RtCW doesn't look patched to 1.41. Install RtCW's 1.41 patch into it, then choose it again (RtCW from Steam or GOG is 1.41 already).\n",
				missingPatch < missing ? "some of these" : "these" );
		} else if ( missingPatch && st[0].state != PAK_MISSING && st[1].state != PAK_MISSING ) {
			Report( "RtCW's 1.41 patch brings %s: install it again, or copy them from an RtCW patched to 1.41 (RtCW from Steam or GOG has them).\n",
				missingPatch < missing ? "some of these" : "these" );
		}
	}
	for ( i = 0; i < ARRAY_LEN( retailPaks ); i++ ) {
		if ( st[i].state == PAK_BAD ) {
			Report( "\n%s can't be read: %s.\n", retailPaks[i].name, st[i].err );
		} else if ( st[i].state == PAK_OTHER ) {
			Report( "\n%s is not RtCW 1.41's (its checksum is %u, 1.41's %u)", retailPaks[i].name,
				(unsigned)st[i].checksum, (unsigned)retailPaks[i].checksum );
			if ( retailPaks[i].need == NEED_EXACT ) {
				Report( ": WolfOSP doesn't start with it. Copy it from your RtCW CD, or the Steam or GOG version.\n" );
			} else if ( retailPaks[i].need == NEED && !strcmp( retailPaks[i].name, "mp_pak0.pk3" ) ) {
				// mp_pak0 comes with RtCW, not its patches (files.c
				// FS_CheckMPPaks says so too)
				Report( ": WolfOSP starts, with a warning. Copy it from your RtCW CD, or the Steam or GOG version.\n" );
			} else if ( retailPaks[i].need == NEED ) {
				Report( ": WolfOSP starts, with a warning. Install RtCW's 1.41 patch.\n" );
			} else {
				Report( ".\n" );
			}
		}
	}
	if ( fatal ) {
		int n = 0;

		// the ones that made it fatal: pak0 not 1.41's, an mp_pak missing
		// or unreadable
		Report( "\nWolfOSP can't start without good copies of RtCW's " );
		for ( i = 0; i < ARRAY_LEN( retailPaks ); i++ ) {
			if ( retailPaks[i].need <= NEED && st[i].state != PAK_OK &&
			     ( st[i].state != PAK_OTHER || retailPaks[i].need == NEED_EXACT ) ) {
				Report( "%s%s", n++ ? ", " : "", retailPaks[i].name );
			}
		}
		Report( ".\n" );
	} else {
		int n = 0;

		for ( i = 0; i < ARRAY_LEN( retailPaks ); i++ ) {
			if ( retailPaks[i].need != WANT || st[i].state == PAK_OK ) {
				continue;
			}
			if ( !strcmp( retailPaks[i].name, "mp_bin.pk3" ) ) {
				Report( "\nWithout RtCW 1.41's mp_bin.pk3 WolfOSP plays OSP, but can't join a server that runs RtCW's own game or another mod.\n" );
			} else if ( st[i].state == PAK_MISSING || st[i].state == PAK_BAD ) {
				// (one that can't be read isn't loaded: files.c FS_LoadZipFile)
				Report( "%s%s", n++ ? ", " : "\nWithout the map paks you can't play their maps (", retailPaks[i].what );
			}
		}
		if ( n ) {
			Report( "), unless a server sends them.\n" );
		}
	}
	for ( i = 0; i < ARRAY_LEN( retailPaks ); i++ ) {
		free( st[i].path );
	}
	free( main );
	WriteReport( reportPath );
	return fatal ? 2 : warn ? 1 : 0;
}

// copies the pak SRC to DEST through DEST.tmp, which must have the
// checksum SUM before it replaces what DEST is (a file there stays when
// the copy is not right); 0, or -1 with ERR
static int CopyFile_( const char *src, const char *dest, int64_t size, uint32_t sum, char *err, size_t errSize ) {
	char *tmp = malloc( strlen( dest ) + 5 );
	FILE *in, *out;
	static unsigned char buf[1 << 20];
	size_t n;
	int64_t done = 0, nextSay = 64 << 20;
	int readFailed, writeFailed;
	uint32_t copySum;
	char sumErr[512];

	if ( !tmp ) {
		Die( "out of memory" );
	}
	sprintf( tmp, "%s.tmp", dest );
	in = U_Open( src, "rb" );
	if ( !in ) {
		snprintf( err, errSize, "can't read it" );
		free( tmp );
		return -1;
	}
	out = U_Open( tmp, "wb" );
	if ( !out ) {
		snprintf( err, errSize, "can't write %s", tmp );
		fclose( in );
		free( tmp );
		return -1;
	}
	while ( ( n = fread( buf, 1, sizeof( buf ), in ) ) > 0 ) {
		if ( fwrite( buf, 1, n, out ) != n ) {
			break;
		}
		done += (int64_t)n;
		if ( done >= nextSay && size > 0 ) {
			Say( "    %d%%\n", (int)( done * 100 / size ) );
			nextSay += 64 << 20;
		}
	}
	// out is closed first in any case: Windows doesn't delete an open file
	readFailed = ferror( in ) != 0;
	writeFailed = ferror( out ) != 0;
	writeFailed |= fclose( out ) != 0;
	fclose( in );
	if ( readFailed || writeFailed || done != size ) {
		U_Remove( tmp );
		snprintf( err, errSize, writeFailed ? "the copy failed (is the disk full?)" : "it could not be read whole" );
		free( tmp );
		return -1;
	}
	if ( PakChecksum( tmp, &copySum, sumErr, sizeof( sumErr ) ) || copySum != sum ) {
		U_Remove( tmp );
		snprintf( err, errSize, "the copy isn't the same as the file: not copied" );
		free( tmp );
		return -1;
	}
	if ( U_Rename( tmp, dest ) ) {
		U_Remove( tmp );
		snprintf( err, errSize, "can't replace %s", dest );
		free( tmp );
		return -1;
	}
	free( tmp );
	return 0;
}

static int Cmd_RetailCopy( const char *dir, const char *destMain, const char *listPath ) {
	pakstate_t st[ARRAY_LEN( retailPaks )];
	char *main = FindRetailMain( dir );
	size_t i;
	int failed = 0, skipped = 0;
	text_t list = { 0 };

	if ( !main ) {
		Say( "No RtCW pak files in the folder chosen: none copied.\n" );
		WriteAll( listPath, "", 0 );
		return 3;
	}
	if ( U_Kind( destMain ) != 1 ) {
		Die( "no folder %s", destMain );
	}
	CheckRetail( main, st );
	for ( i = 0; i < ARRAY_LEN( retailPaks ); i++ ) {
		char *dest, err[512];
		uint32_t sum;
		FILE *f;
		int64_t size;
		int existed;

		if ( st[i].state == PAK_MISSING ) {
			skipped++;
			continue;
		}
		// one WolfOSP doesn't start with is no use, nor one that can't be read
		if ( st[i].state == PAK_BAD || ( st[i].state == PAK_OTHER && retailPaks[i].need == NEED_EXACT ) ) {
			Say( "  %s: not copied, %s\n", retailPaks[i].name, st[i].state == PAK_BAD ? st[i].err : "not RtCW 1.41's" );
			skipped++;
			continue;
		}
		dest = Join( destMain, retailPaks[i].name );
		// there already (WolfOSP installed again), or RtCW 1.41's there
		// already, which another version from the folder chosen doesn't
		// replace (nor is it listed, so the uninstaller keeps it)
		if ( U_Kind( dest ) == 2 && !PakChecksum( dest, &sum, err, sizeof( err ) ) &&
		     ( sum == st[i].checksum || sum == retailPaks[i].checksum ) ) {
			Say( "  %s: there already%s\n", retailPaks[i].name, sum == st[i].checksum ? "" : " (RtCW 1.41's, kept)" );
			free( dest );
			continue;
		}
		// one there before, another version, is replaced but not listed:
		// the uninstaller removes only what this setup brought
		existed = U_Kind( dest ) == 2;
		f = U_Open( st[i].path, "rb" );
		size = f ? U_Size( f ) : -1;
		if ( f ) {
			fclose( f );
		}
		if ( size < ( 1 << 20 ) ) {
			Say( "  %s (%d KB)\n", retailPaks[i].name, size > 0 ? (int)( ( size + 1023 ) / 1024 ) : 0 );
		} else {
			Say( "  %s (%.1f MB)\n", retailPaks[i].name, size / 1048576.0 );
		}
		if ( size < 0 || CopyFile_( st[i].path, dest, size, st[i].checksum, err, sizeof( err ) ) ) {
			Say( "  %s: %s%s\n", retailPaks[i].name, size < 0 ? "can't read it" : err, existed ? " (the one there before is kept)" : "" );
			failed++;
		} else if ( existed ) {
			Say( "  %s: the one there before is replaced (the uninstaller removes it only if an earlier run of this setup copied the one before)\n", retailPaks[i].name );
		} else {
			T_Printf( &list, "%s\r\n", retailPaks[i].name );
		}
		free( dest );
	}
	if ( WriteAll( listPath, list.s ? list.s : "", list.len ) ) {
		Say( "could not write %s: the uninstaller won't know which pak files were copied\n", listPath );
	}
	T_Free( &list );
	for ( i = 0; i < ARRAY_LEN( retailPaks ); i++ ) {
		free( st[i].path );
	}
	free( main );
	if ( failed ) {
		Say( "%d pak file(s) could not be copied.\n", failed );
		return 2;
	}
	return skipped ? 1 : 0;
}

/*
==============================================================================

A pack against its key file (make-pakkey.py)

The key is the pack's list of files with an empty entry for each file in
front of it: the same list, byte for byte, but where each file starts.
A pk3 is that pack when its list is the key's, apart from those offsets,
and the data of each of its files has the size and CRC the list gives.

==============================================================================
*/

static int VerifyPack( const char *pk3Path, const char *keyPath, char *err, size_t errSize, int showProgress ) {
	FILE *pf = NULL, *kf = NULL;
	zipdir_t p, k;
	int i, ret = -1;
	int64_t total = 0, checked = 0, nextSay = 0;
	unsigned char *in = NULL, *out = NULL;
	const size_t inSize = 1 << 18, outSize = 1 << 18;
	char why[256];

	memset( &p, 0, sizeof( p ) );
	memset( &k, 0, sizeof( k ) );
	kf = U_Open( keyPath, "rb" );
	if ( !kf ) {
		snprintf( err, errSize, "its key file %s can't be read", keyPath );
		goto done;
	}
	if ( Zip_ReadDir( kf, &k, why, sizeof( why ) ) ) {
		snprintf( err, errSize, "its key file %s is damaged: %s", keyPath, why );
		goto done;
	}
	pf = U_Open( pk3Path, "rb" );
	if ( !pf ) {
		snprintf( err, errSize, "it can't be opened" );
		goto done;
	}
	if ( Zip_ReadDir( pf, &p, why, sizeof( why ) ) ) {
		snprintf( err, errSize, "%s", why );
		goto done;
	}
	if ( p.count != k.count || p.dirSize != k.dirSize || memcmp( p.dir + p.dirSize, k.dir + k.dirSize, 12 ) ||
	     Get16( p.dir + p.dirSize + 20 ) ) {
		snprintf( err, errSize, "it is not the pack its key file allows (another list of files)" );
		goto done;
	}
	// nothing between the list and the end record, nor after it: the
	// engine would read such a zip from another place
	if ( p.before || p.endPos + 22 != p.fileSize ) {
		snprintf( err, errSize, "it is not the pack its key file allows (it has more in it)" );
		goto done;
	}
	for ( i = 0; i < p.count; i++ ) {
		const zentry_t *a = &p.e[i], *b = &k.e[i];

		if ( a->rawLen != b->rawLen || memcmp( a->raw, b->raw, 42 ) || memcmp( a->raw + 46, b->raw + 46, a->rawLen - 46 ) ) {
			snprintf( err, errSize, "it is not the pack its key file allows (file %d of its list differs)", i + 1 );
			goto done;
		}
		total += a->csize;
	}

	// each file's data
	in = malloc( inSize );
	out = malloc( outSize );
	if ( !in || !out ) {
		Die( "out of memory" );
	}
	for ( i = 0; i < p.count; i++ ) {
		const zentry_t *e = &p.e[i];
		unsigned char lh[30];
		int64_t start, left;
		uint32_t crc = crc32( 0, NULL, 0 ), got = 0;
		z_stream zs;
		int zret = Z_OK;

		if ( e->flags & 1 ) {
			snprintf( err, errSize, "%.*s in it is encrypted", (int)e->nameLen, e->name );
			goto done;
		}
		if ( e->method != 0 && e->method != 8 ) {
			snprintf( err, errSize, "%.*s in it is compressed in a way RtCW doesn't read", (int)e->nameLen, e->name );
			goto done;
		}
		if ( (int64_t)e->offset + 30 > p.dirOffset || U_Seek( pf, e->offset ) || fread( lh, 1, 30, pf ) != 30 ||
		     memcmp( lh, "PK\3\4", 4 ) ) {
			snprintf( err, errSize, "the data of %.*s is not where its list says", (int)e->nameLen, e->name );
			goto done;
		}
		start = (int64_t)e->offset + 30 + Get16( lh + 26 ) + Get16( lh + 28 );
		if ( Get16( lh + 26 ) != e->nameLen || start + e->csize > p.dirOffset ) {
			snprintf( err, errSize, "the data of %.*s is not where its list says", (int)e->nameLen, e->name );
			goto done;
		}
		// the engine doesn't open a file whose header in front of it gives
		// another method, CRC or size than the list does (unzip.c
		// unz64local_CheckCurrentFileCoherencyHeader: unless bit 3 of the
		// header's flags says they come after the data)
		if ( Get16( lh + 8 ) != e->method ||
		     ( !( Get16( lh + 6 ) & 8 ) && ( Get32( lh + 14 ) != e->crc ||
			( Get32( lh + 18 ) != 0xffffffff && Get32( lh + 18 ) != e->csize ) ||
			( Get32( lh + 22 ) != 0xffffffff && Get32( lh + 22 ) != e->usize ) ) ) ) {
			snprintf( err, errSize, "%.*s in it is damaged (its header doesn't match the list)", (int)e->nameLen, e->name );
			goto done;
		}
		{
			char *n = malloc( e->nameLen + 1 );

			if ( !n || fread( n, 1, e->nameLen, pf ) != e->nameLen || memcmp( n, e->name, e->nameLen ) ) {
				free( n );
				snprintf( err, errSize, "the data of %.*s is not where its list says", (int)e->nameLen, e->name );
				goto done;
			}
			free( n );
		}
		if ( !e->csize && !e->usize && !e->crc ) {
			continue;	// an empty file, also one listed as deflated: nothing to read (unzip.c reads none)
		}
		if ( U_Seek( pf, start ) ) {
			snprintf( err, errSize, "it can't be read" );
			goto done;
		}
		memset( &zs, 0, sizeof( zs ) );
		if ( e->method == 8 && inflateInit2( &zs, -MAX_WBITS ) != Z_OK ) {
			Die( "out of memory" );
		}
		for ( left = e->csize; left > 0 || ( e->method == 8 && zret != Z_STREAM_END ); ) {
			size_t want = left > (int64_t)inSize ? inSize : (size_t)left, n;

			n = want ? fread( in, 1, want, pf ) : 0;
			if ( n != want ) {
				break;
			}
			left -= (int64_t)n;
			checked += (int64_t)n;
			if ( e->method == 0 ) {
				crc = crc32( crc, in, (uInt)n );
				got += (uint32_t)n;
				continue;
			}
			zs.next_in = in;
			zs.avail_in = (uInt)n;
			do {
				zs.next_out = out;
				zs.avail_out = (uInt)outSize;
				zret = inflate( &zs, Z_NO_FLUSH );
				if ( zret != Z_OK && zret != Z_STREAM_END && zret != Z_BUF_ERROR ) {
					break;
				}
				crc = crc32( crc, out, (uInt)( outSize - zs.avail_out ) );
				got += (uint32_t)( outSize - zs.avail_out );
			} while ( zs.avail_out == 0 && zret != Z_STREAM_END );
			if ( zret != Z_OK && zret != Z_STREAM_END && !( zret == Z_BUF_ERROR && left > 0 ) ) {
				break;
			}
			if ( !n && zret != Z_STREAM_END ) {
				break;	// no more data and the stream hasn't ended
			}
			if ( showProgress && total > ( 32 << 20 ) && checked >= nextSay ) {
				Say( "    checked %d%%\n", (int)( checked * 100 / total ) );
				nextSay = checked + total / 5;
			}
		}
		if ( e->method == 8 ) {
			inflateEnd( &zs );
		}
		if ( left > 0 || ( e->method == 8 && zret != Z_STREAM_END ) || got != e->usize || crc != e->crc ) {
			snprintf( err, errSize, "%.*s in it is damaged", (int)e->nameLen, e->name );
			goto done;
		}
	}
	ret = 0;
done:
	free( in );
	free( out );
	Zip_Free( &p );
	Zip_Free( &k );
	if ( pf ) {
		fclose( pf );
	}
	if ( kf ) {
		fclose( kf );
	}
	return ret;
}

static int Cmd_Verify( const char *pk3, const char *key ) {
	char err[512];

	if ( VerifyPack( pk3, key, err, sizeof( err ), 0 ) ) {
		Say( "%s: %s\n", BaseName( pk3 ), err );
		return 1;
	}
	Say( "%s: the pack its key file allows\n", BaseName( pk3 ) );
	return 0;
}

/*
==============================================================================

HTTPS

==============================================================================
*/

typedef struct {
	// called once a response's body begins (or, with none, once it is
	// over): -1 stops the request
	int ( *begin )( void *ctx, int status, int64_t length, int64_t rangeStart, int64_t rangeTotal );
	int ( *data )( void *ctx, const unsigned char *buf, size_t len );
	void *ctx;
} http_t;

static int IsHttps( const char *url ) {
	return !strncmp( url, "https://", 8 ) && url[8] && !strpbrk( url, " \t\r\n\"" );
}

// "bytes START-END/TOTAL"
static void ParseContentRange( const char *s, int64_t *start, int64_t *total ) {
	long long a, b, t;

	*start = *total = -1;
	while ( *s == ' ' ) {
		s++;
	}
	// "bytes START-END/*" when the server doesn't know the total
	if ( !strncmp( s, "bytes", 5 ) && sscanf( s + 5, " %lld-%lld", &a, &b ) == 2 ) {
		*start = a;
		s = strchr( s, '/' );
		if ( s && sscanf( s + 1, "%lld", &t ) == 1 ) {
			*total = t;
		}
	}
}

#ifdef _WIN32

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif

// why the secure connection failed: a request that fails with 12175
// (ERROR_WINHTTP_SECURE_FAILURE) gives it only through a status callback
static DWORD secureFailure;
// after a handshake that failed with TLS 1.3 on, the next try has it off
static int tls12Only;

static void CALLBACK Http_Status( HINTERNET handle, DWORD_PTR ctx, DWORD status, LPVOID info, DWORD infoLen ) {
	(void)handle;
	(void)ctx;
	if ( status == WINHTTP_CALLBACK_STATUS_SECURE_FAILURE && info && infoLen >= sizeof( DWORD ) ) {
		secureFailure = *(const DWORD *)info;
	}
}

static void WinHttpError( const char *what, char *err, size_t errSize ) {
	DWORD e = GetLastError();
	const char *why;

	if ( e == 12175 && ( secureFailure & 0x7fffffff ) ) {
		snprintf( err, errSize, "%s: %s (WinHTTP error 12175, %#lx)", what,
			secureFailure & WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID ?
				"the server's certificate is not valid at this PC's date: is the PC's clock right?" :
			secureFailure & WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA ?
				"Windows doesn't trust the server's certificate (Windows may lack the root certificate, or an antivirus or proxy that looks into secure connections is in the way)" :
			secureFailure & WINHTTP_CALLBACK_STATUS_FLAG_CERT_REV_FAILED ?
				"Windows couldn't check whether the server's certificate was revoked (is a firewall in the way?)" :
				"the server's certificate was not accepted",
			(unsigned long)secureFailure );
		return;
	}
	switch ( e ) {
	case 12002: why = "the server didn't answer in time"; break;
	case 12007: why = "the server's name could not be looked up: is this PC on the internet?"; break;
	case 12029: why = "no connection to the server could be made: is this PC on the internet, or is a firewall in the way?"; break;
	case 12030: why = "the connection broke off"; break;
	case 12037:	// ERROR_WINHTTP_SECURE_CERT_DATE_INVALID
		why = "the server's certificate is not valid at this PC's date: is the PC's clock right?"; break;
	case 12045:	// ERROR_WINHTTP_SECURE_INVALID_CA
		why = "Windows doesn't trust the server's certificate (Windows may lack the root certificate, or an antivirus or proxy that looks into secure connections is in the way)"; break;
	case 12057:	// ERROR_WINHTTP_SECURE_CERT_REV_FAILED
		why = "Windows couldn't check whether the server's certificate was revoked (is a firewall in the way?)"; break;
	case 12038: case 12169: case 12170: case 12179:	// CN_INVALID, INVALID_CERT, CERT_REVOKED, WRONG_USAGE
		why = "the server's certificate was not accepted (an antivirus or proxy that looks into secure connections may be in the way)"; break;
	case 12044: case 12187:	// ERROR_WINHTTP_CLIENT_AUTH_CERT_NEEDED (_PROXY)
		why = "the server or a proxy asked for a certificate of this PC's (an antivirus or proxy that looks into secure connections may be in the way)"; break;
	case 12157: case 12175: case 12188:	// SECURE_CHANNEL_ERROR, SECURE_FAILURE (_PROXY)
		// (a Windows that has TLS 1.3, tried without it too, is not Windows 7)
		why = tls12Only ? "the secure connection failed (an antivirus, proxy or firewall may be in the way)" :
			"the secure connection failed (TLS 1.2 may be off: on Windows 7 it needs Windows' update KB3140245)"; break;
	default: why = NULL;
	}
	if ( why ) {
		snprintf( err, errSize, "%s: %s (WinHTTP error %lu)", what, why, (unsigned long)e );
	} else {
		snprintf( err, errSize, "%s: WinHTTP error %lu", what, (unsigned long)e );
	}
}

static int64_t QueryNumber( HINTERNET request, DWORD what ) {
	wchar_t buf[64];
	DWORD len = sizeof( buf );

	if ( !WinHttpQueryHeaders( request, what, WINHTTP_HEADER_NAME_BY_INDEX, buf, &len, WINHTTP_NO_HEADER_INDEX ) ) {
		return -1;
	}
	return _wcstoi64( buf, NULL, 10 );
}

static int Http_Request( const char *url, int64_t from, int head, http_t *h, char *err, size_t errSize ) {
	wchar_t *wurl = Widen( url ), host[256], range[64];
	URL_COMPONENTSW uc;
	HINTERNET session = NULL, connect = NULL, request = NULL;
	DWORD protocols, status = 0, len;
	int64_t length, rangeStart = -1, rangeTotal = -1;
	static unsigned char buf[1 << 16];
	int ret = -1;

	memset( &uc, 0, sizeof( uc ) );
	uc.dwStructSize = sizeof( uc );
	uc.dwHostNameLength = (DWORD)-1;
	uc.dwUrlPathLength = (DWORD)-1;
	uc.dwExtraInfoLength = (DWORD)-1;
	if ( !IsHttps( url ) || !WinHttpCrackUrl( wurl, 0, 0, &uc ) || uc.nScheme != INTERNET_SCHEME_HTTPS ||
	     uc.dwHostNameLength == 0 || uc.dwHostNameLength >= ARRAY_LEN( host ) ) {
		snprintf( err, errSize, "%s is not an https address", url );
		goto done;
	}
	memcpy( host, uc.lpszHostName, uc.dwHostNameLength * sizeof( wchar_t ) );
	host[uc.dwHostNameLength] = 0;
again:
	secureFailure = 0;

	// the system's proxy settings (Windows 8.1 and later), else WinHTTP's own
	session = WinHttpOpen( L"WolfOSP-setup", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0 );
	if ( !session ) {
		session = WinHttpOpen( L"WolfOSP-setup", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0 );
	}
	if ( !session ) {
		WinHttpError( "WinHTTP can't start", err, errSize );
		goto done;
	}
	// TLS 1.2 and 1.3 (Windows 7 offers only TLS 1.0 unless asked); a
	// Windows that doesn't know 1.3 refuses the pair
	protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | ( tls12Only ? 0 : WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 );
	if ( !WinHttpSetOption( session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof( protocols ) ) ) {
		protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
		WinHttpSetOption( session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof( protocols ) );
	}
	WinHttpSetTimeouts( session, 30000, 30000, 30000, 60000 );
	connect = WinHttpConnect( session, host, uc.nPort, 0 );
	if ( !connect ) {
		WinHttpError( "no connection", err, errSize );
		goto done;
	}
	// the path and query: the rest of the address (redirects to http are
	// refused, WinHTTP's default)
	request = WinHttpOpenRequest( connect, head ? L"HEAD" : L"GET", uc.lpszUrlPath, NULL, WINHTTP_NO_REFERER,
		WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE );
	if ( !request ) {
		WinHttpError( "no request", err, errSize );
		goto done;
	}
	WinHttpSetStatusCallback( request, Http_Status, WINHTTP_CALLBACK_FLAG_SECURE_FAILURE, 0 );
	range[0] = 0;
	if ( from > 0 ) {
		swprintf( range, ARRAY_LEN( range ), L"Range: bytes=%lld-", (long long)from );
	}
	if ( !WinHttpSendRequest( request, range[0] ? range : WINHTTP_NO_ADDITIONAL_HEADERS, range[0] ? (DWORD)-1L : 0,
		WINHTTP_NO_REQUEST_DATA, 0, 0, 0 ) || !WinHttpReceiveResponse( request, NULL ) ) {
		// a handshake that failed with TLS 1.3 on, not over the
		// certificate: once more with TLS 1.2 alone (a middlebox that
		// doesn't know 1.3)
		if ( GetLastError() == 12175 && !tls12Only && ( protocols & WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 ) &&
		     !( secureFailure & 0x7fffffff ) ) {
			tls12Only = 1;
			WinHttpCloseHandle( request );
			WinHttpCloseHandle( connect );
			WinHttpCloseHandle( session );
			request = connect = session = NULL;
			goto again;
		}
		WinHttpError( "the download failed", err, errSize );
		goto done;
	}
	len = sizeof( status );
	if ( !WinHttpQueryHeaders( request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
		&status, &len, WINHTTP_NO_HEADER_INDEX ) ) {
		WinHttpError( "no answer", err, errSize );
		goto done;
	}
	length = QueryNumber( request, WINHTTP_QUERY_CONTENT_LENGTH );
	if ( status == 206 ) {
		wchar_t cr[128];
		char crs[128];

		len = sizeof( cr );
		if ( WinHttpQueryHeaders( request, WINHTTP_QUERY_CONTENT_RANGE, WINHTTP_HEADER_NAME_BY_INDEX, cr, &len, WINHTTP_NO_HEADER_INDEX ) &&
		     WideCharToMultiByte( CP_UTF8, 0, cr, -1, crs, sizeof( crs ), NULL, NULL ) > 0 ) {
			ParseContentRange( crs, &rangeStart, &rangeTotal );
		}
	}
	if ( h->begin( h->ctx, (int)status, length, rangeStart, rangeTotal ) ) {
		snprintf( err, errSize, "the server answered HTTP %lu%s", (unsigned long)status,
			status == 407 ? ": a proxy wants a login, which this setup can't give it (download the packs in a browser into Documents\\WolfOSP\\main: README, 3.)" : "" );
		goto done;
	}
	if ( !head ) {
		for ( ;; ) {
			DWORD avail = 0, got = 0;

			if ( !WinHttpQueryDataAvailable( request, &avail ) ) {
				WinHttpError( "the download broke off", err, errSize );
				goto done;
			}
			if ( !avail ) {
				break;
			}
			if ( avail > sizeof( buf ) ) {
				avail = sizeof( buf );
			}
			if ( !WinHttpReadData( request, buf, avail, &got ) ) {
				WinHttpError( "the download broke off", err, errSize );
				goto done;
			}
			if ( !got ) {
				break;
			}
			if ( h->data( h->ctx, buf, got ) ) {
				snprintf( err, errSize, "the file could not be written (is the disk full?)" );
				goto done;
			}
		}
	}
	ret = 0;
done:
	if ( request ) {
		WinHttpCloseHandle( request );
	}
	if ( connect ) {
		WinHttpCloseHandle( connect );
	}
	if ( session ) {
		WinHttpCloseHandle( session );
	}
	free( wurl );
	return ret;
}

#else	// libcurl, to test it

typedef struct {
	http_t *h;
	int begun, failed, status;
	int64_t length, rangeStart, rangeTotal;
	CURL *curl;
} curlctx_t;

static size_t Curl_Header( char *buf, size_t size, size_t n, void *p ) {
	curlctx_t *c = p;
	size_t len = size * n;
	char line[256];

	if ( len >= sizeof( line ) ) {
		return len;
	}
	memcpy( line, buf, len );
	line[len] = 0;
	if ( !strncmp( line, "HTTP/", 5 ) ) {	// a new response (after a redirect)
		c->status = atoi( strchr( line, ' ' ) ? strchr( line, ' ' ) + 1 : "0" );
		c->length = c->rangeStart = c->rangeTotal = -1;
	} else if ( !strncasecmp( line, "content-length:", 15 ) ) {
		c->length = strtoll( line + 15, NULL, 10 );
	} else if ( !strncasecmp( line, "content-range:", 14 ) ) {
		ParseContentRange( line + 14, &c->rangeStart, &c->rangeTotal );
	}
	return len;
}

static size_t Curl_Write( char *buf, size_t size, size_t n, void *p ) {
	curlctx_t *c = p;

	if ( !c->begun ) {
		c->begun = 1;
		if ( c->h->begin( c->h->ctx, c->status, c->length, c->rangeStart, c->rangeTotal ) ) {
			c->failed = 1;
			return 0;
		}
	}
	if ( c->h->data( c->h->ctx, (const unsigned char *)buf, size * n ) ) {
		c->failed = 2;
		return 0;
	}
	return size * n;
}

static int Http_Request( const char *url, int64_t from, int head, http_t *h, char *err, size_t errSize ) {
	curlctx_t c;
	CURLcode r;
	char range[64];

	memset( &c, 0, sizeof( c ) );
	c.h = h;
	c.length = c.rangeStart = c.rangeTotal = -1;
	if ( !IsHttps( url ) ) {
		snprintf( err, errSize, "%s is not an https address", url );
		return -1;
	}
	c.curl = curl_easy_init();
	if ( !c.curl ) {
		snprintf( err, errSize, "libcurl can't start" );
		return -1;
	}
	curl_easy_setopt( c.curl, CURLOPT_URL, url );
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
	curl_easy_setopt( c.curl, CURLOPT_PROTOCOLS, (long)CURLPROTO_HTTPS );
	curl_easy_setopt( c.curl, CURLOPT_REDIR_PROTOCOLS, (long)CURLPROTO_HTTPS );
#pragma GCC diagnostic pop
	curl_easy_setopt( c.curl, CURLOPT_FOLLOWLOCATION, 1L );
	curl_easy_setopt( c.curl, CURLOPT_MAXREDIRS, 5L );
	curl_easy_setopt( c.curl, CURLOPT_USERAGENT, "WolfOSP-setup" );
	// for tests only (this build never ships): a local server's certificate
	if ( getenv( "WOLFOSP_SETUP_TEST_CAINFO" ) ) {
		curl_easy_setopt( c.curl, CURLOPT_CAINFO, getenv( "WOLFOSP_SETUP_TEST_CAINFO" ) );
	}
	curl_easy_setopt( c.curl, CURLOPT_CONNECTTIMEOUT, 30L );
	curl_easy_setopt( c.curl, CURLOPT_LOW_SPEED_LIMIT, 1L );
	curl_easy_setopt( c.curl, CURLOPT_LOW_SPEED_TIME, 60L );
	curl_easy_setopt( c.curl, CURLOPT_HEADERFUNCTION, Curl_Header );
	curl_easy_setopt( c.curl, CURLOPT_HEADERDATA, &c );
	curl_easy_setopt( c.curl, CURLOPT_WRITEFUNCTION, Curl_Write );
	curl_easy_setopt( c.curl, CURLOPT_WRITEDATA, &c );
	if ( head ) {
		curl_easy_setopt( c.curl, CURLOPT_NOBODY, 1L );
	}
	if ( from > 0 ) {
		snprintf( range, sizeof( range ), "%lld-", (long long)from );
		curl_easy_setopt( c.curl, CURLOPT_RANGE, range );
	}
	r = curl_easy_perform( c.curl );
	curl_easy_cleanup( c.curl );
	if ( c.failed == 1 ) {
		snprintf( err, errSize, "the server answered HTTP %d", c.status );
		return -1;
	}
	if ( c.failed == 2 ) {
		snprintf( err, errSize, "the file could not be written (is the disk full?)" );
		return -1;
	}
	if ( r != CURLE_OK ) {
		snprintf( err, errSize, "the download failed: %s", curl_easy_strerror( r ) );
		return -1;
	}
	if ( !c.begun && h->begin( h->ctx, c.status, c.length, c.rangeStart, c.rangeTotal ) ) {
		snprintf( err, errSize, "the server answered HTTP %d", c.status );
		return -1;
	}
	return 0;
}

#endif

/*
==============================================================================

probe, fetch

==============================================================================
*/

typedef struct {
	int64_t length;
} probe_t;

static int Probe_Begin( void *ctx, int status, int64_t length, int64_t rangeStart, int64_t rangeTotal ) {
	probe_t *p = ctx;

	(void)rangeStart;
	(void)rangeTotal;
	if ( status != 200 ) {
		return -1;
	}
	p->length = length;
	return 0;
}

static int Probe_Data( void *ctx, const unsigned char *buf, size_t len ) {
	(void)ctx;
	(void)buf;
	(void)len;
	return 0;
}

static int Cmd_Probe( const char *reportPath, int count, char **urls ) {
	int i, failed = 0;
	char err[512];

	for ( i = 0; i < count; i++ ) {
		probe_t p = { -1 };
		http_t h = { Probe_Begin, Probe_Data, &p };

		err[0] = 0;
		// after a connection that failed, not the others: each would wait
		// as long
		if ( failed || Http_Request( urls[i], 0, 1, &h, err, sizeof( err ) ) || p.length < 0 ) {
			Report( "-1\n" );
			if ( err[0] && !strstr( err, "the server answered" ) ) {
				Say( "%s\n", err );
				failed = 1;
			}
		} else {
			Report( "%lld\n", (long long)p.length );
		}
	}
	WriteReport( reportPath );
	return failed;
}

typedef struct {
	const char *name, *part, *destDir;
	FILE *out;
	int64_t done, total, nextSay;
	char err[256];
} fetch_t;

static int Fetch_Begin( void *ctx, int status, int64_t length, int64_t rangeStart, int64_t rangeTotal ) {
	fetch_t *f = ctx;
	int64_t total, space;

	if ( status == 206 && f->done > 0 && rangeStart == f->done ) {
		// ("bytes N-M/*" gives none: the size it gave before, if any)
		total = rangeTotal > 0 ? rangeTotal : f->total;
	} else if ( status == 206 && f->done == 0 ) {
		snprintf( f->err, sizeof( f->err ), "the site sent a part of the file (from byte %lld) when the whole was asked for", (long long)rangeStart );
		return -1;
	} else if ( status == 206 ) {
		snprintf( f->err, sizeof( f->err ), "the site went on from another place than asked (byte %lld, not %lld)", (long long)rangeStart, (long long)f->done );
		return -1;
	} else if ( status == 200 ) {
		// the whole file (a server that doesn't resume sends it again)
		if ( f->done > 0 ) {
			fclose( f->out );
			f->out = U_Open( f->part, "wb" );
			f->done = 0;
			f->nextSay = 0;
			if ( !f->out ) {
				snprintf( f->err, sizeof( f->err ), "can't write %s", f->part );
				return -1;
			}
		}
		total = length;
	} else {
		return -1;
	}
	if ( total == 0 ) {
		snprintf( f->err, sizeof( f->err ), "the site sent an empty file" );
		return -1;
	}
	if ( total < 0 ) {
		snprintf( f->err, sizeof( f->err ), "the site didn't say how big the file is" );
		return -1;
	}
	if ( f->total > 0 && total != f->total ) {
		snprintf( f->err, sizeof( f->err ), "the file on the site changed while it came (%lld bytes, then %lld)", (long long)f->total, (long long)total );
		return -1;
	}
	if ( f->total <= 0 ) {
		f->total = total;
		space = U_FreeSpace( f->destDir );
		if ( space >= 0 && space < total - f->done + ( 16 << 20 ) ) {
			// (what is left of the pack, rounded up, and the 16 MB this
			// keeps free besides)
			snprintf( f->err, sizeof( f->err ), "the disk has %lld MB free, the pack needs %lld MB (and 16 MB more kept free)",
				(long long)( space >> 20 ), (long long)( ( total - f->done + ( 1 << 20 ) - 1 ) >> 20 ) );
			return -1;
		}
	}
	return 0;
}

static int Fetch_Data( void *ctx, const unsigned char *buf, size_t len ) {
	fetch_t *f = ctx;

	if ( f->done + (int64_t)len > f->total ) {
		snprintf( f->err, sizeof( f->err ), "the site sent more than the %lld bytes it said", (long long)f->total );
		return -1;
	}
	if ( fwrite( buf, 1, len, f->out ) != len ) {
		return -1;
	}
	f->done += (int64_t)len;
	if ( f->total > ( 1 << 20 ) && f->done >= f->nextSay ) {
		Say( "    %d%% (%.0f of %.0f MB)\n", (int)( f->done * 100 / f->total ), f->done / 1048576.0, f->total / 1048576.0 );
		f->nextSay = f->done + f->total / 10;
	}
	return 0;
}

static int Cmd_Fetch( const char *url, const char *key, const char *dest ) {
	fetch_t f;
	http_t h = { Fetch_Begin, Fetch_Data, &f };
	char err[512], *part, *destDir;
	int tries = 0, attempts = 0;
	int64_t best = 0;

	memset( &f, 0, sizeof( f ) );
	f.name = BaseName( dest );
	{
		// the key file first: without it no download can be checked
		FILE *kf = U_Open( key, "rb" );
		zipdir_t k;
		char why[256];

		memset( &k, 0, sizeof( k ) );
		if ( !kf || Zip_ReadDir( kf, &k, why, sizeof( why ) ) ) {
			Say( "  %s: its key file %s %s%s\n", f.name, key, kf ? "is damaged: " : "can't be read", kf ? why : "" );
			if ( kf ) {
				fclose( kf );
			}
			Zip_Free( &k );
			return 2;
		}
		fclose( kf );
		Zip_Free( &k );
	}
	if ( U_Kind( dest ) == 2 ) {
		// (a big pack takes a while to check: with progress lines)
		Say( "  %s: one is there already: checking it\n", f.name );
		if ( !VerifyPack( dest, key, err, sizeof( err ), 1 ) ) {
			Say( "  %s: there already, the pack this release's key file allows\n", f.name );
			return 0;
		}
		Say( "  %s: the one there is not the pack the key file allows (%s): downloading it\n", f.name, err );
	}
	destDir = DirOf( dest );
	if ( !destDir[0] ) {
		free( destDir );
		destDir = Dup( "." );
	}
	part = malloc( strlen( dest ) + 6 );
	if ( !part ) {
		Die( "out of memory" );
	}
	sprintf( part, "%s.part", dest );
	f.part = part;
	f.destDir = destDir;
	f.out = U_Open( part, "wb" );
	if ( !f.out ) {
		Say( "  %s: can't write %s\n", f.name, part );
		return 2;
	}
	Say( "  %s\n", f.name );
	for ( ;; ) {
		err[0] = f.err[0] = 0;
		Http_Request( url, f.done, 0, &h, err, sizeof( err ) );
		// all of it came (though the connection may have failed after the
		// last byte): the check below says whether it is right
		if ( !f.err[0] && f.total > 0 && f.done == f.total ) {
			break;
		}
		if ( !f.err[0] && !err[0] ) {
			// a body that ended short without an error
			snprintf( err, sizeof( err ), "the download ended after %lld of %lld bytes", (long long)f.done, (long long)f.total );
		}
		// a try that got no further than the furthest so far counts (a
		// server that doesn't resume starts from 0 each time: three of
		// those), and one that got less than 256 KB further too (20 of
		// those at most); one that got further doesn't, so that a line
		// that breaks off often still gets a large pack whole
		if ( f.done >= best + ( 256 << 10 ) ) {
			tries = 0;
		} else if ( f.done > best ) {
			tries = 0;
			attempts++;
		} else {
			tries++;
			attempts++;
		}
		if ( f.done > best ) {
			best = f.done;
		}
		// a server error or a full disk is not tried again; a connection
		// that broke off is, from where it stopped
		// (nor a certificate or secure connection that failed: it fails
		// again)
		if ( f.err[0] || !strncmp( err, "the server answered", 19 ) || !strncmp( err, "the file could not", 18 ) ||
		     strstr( err, "not an https" ) || strstr( err, "certificate" ) || strstr( err, "secure connection" ) ||
		     tries >= 3 || attempts >= 20 ) {
			Say( "  %s: %s\n", f.name, f.err[0] ? f.err : err );
			if ( f.out ) {
				fclose( f.out );
			}
			U_Remove( part );
			return 2;
		}
		Say( "  %s: %s; trying again\n", f.name, err );
#ifdef _WIN32
		Sleep( 3000 );
#else
		sleep( 3 );
#endif
	}
	if ( fclose( f.out ) ) {
		Say( "  %s: the file could not be written (is the disk full?)\n", f.name );
		U_Remove( part );
		return 2;
	}
	if ( VerifyPack( part, key, err, sizeof( err ), 1 ) ) {
		Say( "  %s: the download is not the pack WolfOSP allows: %s. Not kept.\n", f.name, err );
		U_Remove( part );
		return 2;
	}
	if ( U_Rename( part, dest ) ) {
		Say( "  %s: can't replace %s\n", f.name, dest );
		U_Remove( part );
		return 2;
	}
	Say( "  %s: downloaded and checked\n", f.name );
	free( part );
	free( destDir );
	return 0;
}

/*
==============================================================================

cfgcheck: a player's config, read as WolfOSP reads it

The file is split into commands as Cbuf_Execute splits it (cmd.c: at a
line end, at ; outside quotes, and around comments) and each command
into words as Cmd_TokenizeString2 does; the settings it makes are then
checked against what WolfOSP does with them (the source's file is named
at each check) and against the cvar rules of the server configs given
(sv_cvarguard.c's sv_cvar, as SV_CvarRuleBroken judges a client's
answer). A command that would fail or break a rule is changed or taken
out; one that only does something surprising is left as it is and told.
Everything else, the binds first, stays as the player wrote it.

==============================================================================
*/

#define CFG_MAX_FILE	( 16 << 20 )	// larger is no config
#define CFG_MAX_EXEC	131071		// MAX_CMD_BUFFER (cmd.c, 131072) less the \n Cbuf_InsertText adds: a larger file runs not at all
#define CFG_MAX_CMD	1023		// MAX_CMD_LINE - 1 (cmd.c)
#define CFG_MAX_VALUE	255		// MAX_CVAR_VALUE_STRING - 1 (q_shared.h)
#define CFG_MAX_TOKENS	256		// MAX_STRING_TOKENS
#define CFG_MAX_CVARS	1200		// of MAX_CVARS (cvar.c, 2048): the engine has some 550, OSP more

typedef struct {
	int start, end;		// the command in the text: [start, end)
	int core0, core1;	// from its first word to its last (with a closing quote)
	int ntok;
	char **tok;
	int unclosedQuote;	// its last word's quote isn't closed
	char *replace;		// what it becomes (NULL: as it is)
	int drop;		// taken out
	int lost;		// a bare "name value" that does nothing: the cvar isn't made yet (Cfg_FindLost)
} ccmd_t;

// a command longer than the engine reads, with what it makes of the rest:
// from where it starts to where the engine's reading goes on as usual
typedef struct {
	int start, resume;
} ccut_t;

typedef struct {
	char *s;		// the file's text, ended by a 0
	int len;
	ccmd_t *cmd;
	int ncmd;
	ccut_t *cuts;
	int ncuts;
	int *lineStart;		// where each line starts
	int nlines;
	char *joined;		// per line: in a command that a /* comment takes past a line's end
	char *endIn;		// per line: its line end is inside a command (in a /* comment)
	int starQuote;		// a /* comment with an odd number of quotes before its */ (-1: none)
	int starCmdStart;	// where the command of an unclosed /* starts
} cfg_t;

typedef struct {
	char name[32];
	int type;		// sv_cvarguard.c cvarRuleTypeNames' order
	float low, high;
	float values[8];
	int numValues;
	char text[64];
	const char *file;
} crule_t;

enum { RULE_IN, RULE_OUT, RULE_INCLUDE, RULE_EXCLUDE, RULE_IS };
static const char *const ruleTypeNames[] = { "in", "out", "include", "exclude", "is" };

static crule_t rules[256];
static int numRules;

// what the report says: a change or a note, about a command or the file
typedef struct {
	int line;	// 1 on (0: the file as a whole, first; LINE_END: at the end)
	int cmd;	// the command it is about, -1 none
	int note;	// told, not changed
	int order;
	char *added;	// a line added at the end
	char *text;
} centry_t;

#define LINE_END	0x7fffffff

static centry_t *entries;
static int numEntries, numChanges;

static int iortcw;		// the config is iortcw's or WolfOSP's (Cfg_CheckEngine)
static char **engineCvars;
static int numEngineCvars;
static char **latchedCvars;	// those of them that change only at the next start (CVAR_LATCH)
static int numLatchedCvars;
static char **removedCvars;
static int numRemovedCvars;

static int IsSpace( char c ) {
	return (signed char)c <= ' ';	// as the engine's signed char (bytes above 127 too)
}

static void Cfg_FreeCmds( cfg_t *c ) {
	int i, j;

	for ( i = 0; i < c->ncmd; i++ ) {
		for ( j = 0; j < c->cmd[i].ntok; j++ ) {
			free( c->cmd[i].tok[j] );
		}
		free( c->cmd[i].tok );
		free( c->cmd[i].replace );
	}
	free( c->cmd );
	c->cmd = NULL;
	c->ncmd = 0;
}

// Cmd_TokenizeString2 on text[start, end), keeping where the words are
static void Cfg_Tokenize( const char *s, int start, int end, ccmd_t *cmd ) {
	char *buf = malloc( end - start + 1 ), *text, *out;
	int base;

	if ( !buf ) {
		Die( "out of memory" );
	}
	memcpy( buf, s + start, end - start );
	buf[end - start] = 0;
	text = buf;
	base = start;
	cmd->tok = calloc( CFG_MAX_TOKENS, sizeof( char * ) );
	if ( !cmd->tok ) {
		Die( "out of memory" );
	}
	cmd->ntok = 0;
	cmd->core0 = cmd->core1 = -1;
	for ( ;; ) {
		char *word;

		if ( cmd->ntok == CFG_MAX_TOKENS ) {
			// the engine reads no more words (MAX_STRING_TOKENS): the rest
			// is the command's too, taken out or replaced with it
			cmd->core1 = end;
			break;
		}
		for ( ;; ) {
			while ( *text && IsSpace( *text ) ) {
				text++;
			}
			if ( !*text || ( text[0] == '/' && text[1] == '/' ) ) {
				goto done;
			}
			if ( text[0] == '/' && text[1] == '*' ) {
				while ( *text && ( text[0] != '*' || text[1] != '/' ) ) {
					text++;
				}
				if ( !*text ) {
					goto done;
				}
				text += 2;
			} else {
				break;
			}
		}
		if ( cmd->core0 < 0 ) {
			cmd->core0 = base + (int)( text - buf );
		}
		word = out = malloc( end - start + 1 );
		if ( !word ) {
			Die( "out of memory" );
		}
		if ( *text == '"' ) {
			text++;
			while ( *text && *text != '"' ) {
				*out++ = *text++;
			}
			*out = 0;
			cmd->tok[cmd->ntok++] = word;
			if ( !*text ) {
				cmd->unclosedQuote = 1;
				cmd->core1 = base + (int)( text - buf );
				goto done;
			}
			text++;
			cmd->core1 = base + (int)( text - buf );
			continue;
		}
		while ( !IsSpace( *text ) && *text ) {
			if ( text[0] == '"' || ( text[0] == '/' && ( text[1] == '/' || text[1] == '*' ) ) ) {
				break;
			}
			*out++ = *text++;
		}
		*out = 0;
		cmd->tok[cmd->ntok++] = word;
		cmd->core1 = base + (int)( text - buf );
		if ( !*text ) {
			break;
		}
	}
done:
	free( buf );
}

static int Cfg_LineOf( const cfg_t *c, int at );

// Cbuf_Execute's split of the text into commands; where an unclosed /*
// starts in *unclosedStar (-1 when none). A command longer than
// CFG_MAX_CMD is cut there, and the engine goes on one character after
// the cut (that character lost), not after the command's end: c->cuts
// gets each such command with what follows from it
static void Cfg_Split( cfg_t *c, int *unclosedStar ) {
	const char *text = c->s;
	int pos = 0, size = c->len, starAt = -1, cap = 0, cutStart = -1;
	int inStar = 0, inSlash = 0;

	Cfg_FreeCmds( c );
	free( c->cuts );
	c->cuts = NULL;
	c->ncuts = 0;
	free( c->joined );
	free( c->endIn );
	c->joined = calloc( c->nlines + 1, 1 );
	c->endIn = calloc( c->nlines + 1, 1 );
	if ( !c->joined || !c->endIn ) {
		Die( "out of memory" );
	}
	*unclosedStar = -1;
	c->starQuote = -1;
	c->starCmdStart = 0;
	while ( pos < size ) {
		int i, quotes = 0, n = size - pos;
		const char *t = text + pos;
		ccmd_t *cmd;

		for ( i = 0; i < n; i++ ) {
			if ( t[i] == '"' ) {
				quotes++;
			}
			if ( !( quotes & 1 ) ) {
				if ( i < n - 1 ) {
					if ( !inStar && t[i] == '/' && t[i + 1] == '/' ) {
						inSlash = 1;
					} else if ( !inSlash && t[i] == '/' && t[i + 1] == '*' ) {
						if ( !inStar ) {
							// (from its *: "/*/" is a comment, its */ the
							// /*'s * and a /, for both)
							const char *e = strstr( t + i + 1, "*/" );

							starAt = pos + i;
							c->starCmdStart = pos;
							// Cmd_TokenizeString2 ends the comment at its
							// first */; this split sees that only after an
							// even number of quotes
							if ( e && c->starQuote < 0 ) {
								const char *q;
								int odd = 0;

								for ( q = t + i + 2; q < e; q++ ) {
									odd ^= *q == '"';
								}
								if ( odd ) {
									c->starQuote = pos + i;
								}
							}
						}
						inStar = 1;
					} else if ( inStar && t[i] == '*' && t[i + 1] == '/' ) {
						inStar = 0;
						i++;
						break;
					}
				}
				if ( !inSlash && !inStar && t[i] == ';' ) {
					break;
				}
			}
			if ( !inStar && ( t[i] == '\n' || t[i] == '\r' ) ) {
				inSlash = 0;
				break;
			}
		}
		if ( i >= n && !inStar ) {
			inSlash = 0;	// the line end Cbuf_InsertText puts after the file ends a // comment
		}
		if ( c->ncmd == cap ) {
			cap = cap ? cap * 2 : 256;
			c->cmd = realloc( c->cmd, cap * sizeof( *c->cmd ) );
			if ( !c->cmd ) {
				Die( "out of memory" );
			}
		}
		cmd = &c->cmd[c->ncmd++];
		memset( cmd, 0, sizeof( *cmd ) );
		cmd->start = pos;
		cmd->end = pos + ( i > CFG_MAX_CMD ? CFG_MAX_CMD : i < n ? i : n );
		{
			// its lines, when a /* comment takes it past a line's end (with
			// words or without: a compact copy keeps them all)
			int l0 = Cfg_LineOf( c, cmd->start ), l1 = Cfg_LineOf( c, cmd->end > cmd->start ? cmd->end - 1 : cmd->start ), l;

			for ( l = l0; l1 > l0 && l <= l1; l++ ) {
				c->joined[l] = 1;
				if ( l < l1 ) {
					c->endIn[l] = 1;
				}
			}
		}
		Cfg_Tokenize( text, cmd->start, cmd->end, cmd );
		if ( !cmd->ntok ) {
			free( cmd->tok );
			c->ncmd--;
		}
		if ( i > CFG_MAX_CMD ) {
			// cut (i = MAX_CMD_LINE - 1, then i++ past the next character)
			if ( cutStart < 0 ) {
				cutStart = pos;
			}
			pos += CFG_MAX_CMD + 1;
			continue;
		}
		if ( cutStart >= 0 ) {
			// the rest of a cut command, and its end: the reading goes on
			// as usual after a ; or the / of a */, at a line's end
			c->cuts = realloc( c->cuts, ( c->ncuts + 1 ) * sizeof( *c->cuts ) );
			if ( !c->cuts ) {
				Die( "out of memory" );
			}
			c->cuts[c->ncuts].start = cutStart;
			c->cuts[c->ncuts].resume = i >= n ? size : t[i] == '\n' || t[i] == '\r' ? pos + i : pos + i + 1;
			c->ncuts++;
			cutStart = -1;
		}
		pos += i < n ? i + 1 : n;
	}
	if ( cutStart >= 0 ) {
		// cut at the file's end (its last line without a line end): the
		// same as with one, the engine's \n after it the character lost
		c->cuts = realloc( c->cuts, ( c->ncuts + 1 ) * sizeof( *c->cuts ) );
		if ( !c->cuts ) {
			Die( "out of memory" );
		}
		c->cuts[c->ncuts].start = cutStart;
		c->cuts[c->ncuts].resume = size;
		c->ncuts++;
	}
	if ( inStar ) {
		*unclosedStar = starAt;
	}
}

static int Cfg_LineOf( const cfg_t *c, int at ) {
	int lo = 0, hi = c->nlines - 1;

	while ( lo < hi ) {
		int mid = ( lo + hi + 1 ) / 2;

		if ( c->lineStart[mid] <= at ) {
			lo = mid;
		} else {
			hi = mid - 1;
		}
	}
	return lo;
}

static void Cfg_FindLines( cfg_t *c ) {
	int i, cap = 256;

	free( c->lineStart );
	c->lineStart = malloc( cap * sizeof( int ) );
	if ( !c->lineStart ) {
		Die( "out of memory" );
	}
	c->nlines = 0;
	c->lineStart[c->nlines++] = 0;
	for ( i = 0; i < c->len; i++ ) {
		if ( c->s[i] == '\n' || ( c->s[i] == '\r' && c->s[i + 1] != '\n' ) ) {
			if ( c->nlines == cap ) {
				cap *= 2;
				c->lineStart = realloc( c->lineStart, cap * sizeof( int ) );
				if ( !c->lineStart ) {
					Die( "out of memory" );
				}
			}
			c->lineStart[c->nlines++] = i + 1;
		}
	}
}

// text as the report shows it: short, in ASCII
static void ShowText( text_t *t, const char *s, int n ) {
	int i;

	for ( i = 0; i < n && i < 100; i++ ) {
		char ch = s[i];

		if ( (unsigned char)ch < ' ' || (unsigned char)ch > '~' ) {
			ch = '?';
		}
		T_Add( t, &ch, 1 );
	}
	if ( i < n ) {
		T_Puts( t, "..." );
	}
}

// a command written anew from its words, so that Cbuf_Execute and
// Cmd_TokenizeString2 read the same words back: each bare when it can be,
// else in quotes. 0 when it can't be (a word with a line end, which
// splits it, or longer than WolfOSP reads of a command). One character
// longer is right when that is the quote closing its last word: WolfOSP
// loses that character, the one after the 1023 it reads, and ends the
// word there all the same (a piece cut in a quote is 1023 with it open)
static int RebuildCommand( text_t *t, const ccmd_t *cmd ) {
	int k;

	for ( k = 0; k < cmd->ntok; k++ ) {
		const char *w = cmd->tok[k], *p;
		int quote = !*w || strstr( w, "//" ) || strstr( w, "/*" );

		for ( p = w; *p; p++ ) {
			if ( *p == '\n' || *p == '\r' ) {
				return 0;
			}
			if ( *(const signed char *)p <= ' ' || *p == ';' ) {
				quote = 1;
			}
		}
		T_Printf( t, quote ? "%s\"%s\"" : "%s%s", k ? " " : "", w );
	}
	return t->len <= CFG_MAX_CMD || ( t->len == CFG_MAX_CMD + 1 && t->s[t->len - 1] == '"' );
}

// a command as the report shows it: as the file has it, short, in ASCII
static void Cfg_Show( text_t *t, const cfg_t *c, const ccmd_t *cmd ) {
	ShowText( t, c->s + cmd->core0, cmd->core1 - cmd->core0 );
}

static void AddEntry( int line, int cmd, int note, const char *added, const char *text ) {
	centry_t *e;

	entries = realloc( entries, ( numEntries + 1 ) * sizeof( *entries ) );
	if ( !entries ) {
		Die( "out of memory" );
	}
	e = &entries[numEntries];
	e->line = line;
	e->cmd = cmd;
	e->note = note;
	e->order = numEntries++;
	e->added = added ? Dup( added ) : NULL;
	e->text = Dup( text );
	numChanges += !note;
}

// a change: to command CMD (REPLACE, or the command taken out: what it
// became is shown from the command at the end), or REPLACE added
static void Cfg_Change( const cfg_t *c, const ccmd_t *cmd, const char *replace, const char *why, ... ) {
	va_list ap;
	char buf[2048];

	va_start( ap, why );
	vsnprintf( buf, sizeof( buf ), why, ap );
	va_end( ap );
	if ( cmd ) {
		AddEntry( Cfg_LineOf( c, cmd->core0 ) + 1, (int)( cmd - c->cmd ), 0, NULL, buf );
	} else {
		AddEntry( LINE_END, -1, 0, replace, buf );
	}
}

static void Cfg_Note( const cfg_t *c, const ccmd_t *cmd, const char *why, ... ) {
	va_list ap;
	char buf[2048];

	va_start( ap, why );
	vsnprintf( buf, sizeof( buf ), why, ap );
	va_end( ap );
	if ( cmd ) {
		AddEntry( Cfg_LineOf( c, cmd->core0 ) + 1, (int)( cmd - c->cmd ), 1, NULL, buf );
	} else {
		AddEntry( LINE_END, -1, 1, NULL, buf );
	}
}

// about the file, not a command: LINE 0 for all of it
static void File_Entry( int line, int note, const char *fmt, ... ) {
	va_list ap;
	char buf[2048];

	va_start( ap, fmt );
	vsnprintf( buf, sizeof( buf ), fmt, ap );
	va_end( ap );
	AddEntry( line, -1, note, NULL, buf );
}

static int EntryCompare( const void *a, const void *b ) {
	const centry_t *x = a, *y = b;

	if ( x->line != y->line ) {
		return x->line < y->line ? -1 : 1;
	}
	return x->order - y->order;
}

// the changes (NOTE 0) or the notes in the report, by line, each
// command once with all that is said about it
static void Cfg_ReportEntries( const cfg_t *c, int note ) {
	text_t t = { 0 };
	char *done = calloc( c->ncmd + 1, 1 );
	int i, j;

	if ( !done ) {
		Die( "out of memory" );
	}
	for ( i = 0; i < numEntries; i++ ) {
		const centry_t *e = &entries[i];

		if ( e->note != note ) {
			continue;
		}
		if ( e->cmd >= 0 ) {
			const ccmd_t *cmd = &c->cmd[e->cmd];

			if ( done[e->cmd] ) {
				continue;
			}
			done[e->cmd] = 1;
			T_Printf( &t, "\nline %d: ", e->line );
			Cfg_Show( &t, c, cmd );
			if ( !note && cmd->drop == 2 ) {
				// changed, then taken out for the copy's size: only that
				T_Puts( &t, "\n  -> taken out\n  Set again further down: taken out so that the copy fits in what WolfOSP runs of a config (the last one stays).\n" );
				continue;
			}
			if ( !note ) {
				T_Puts( &t, "\n  -> " );
				if ( cmd->drop ) {
					T_Puts( &t, "taken out" );
				} else if ( cmd->replace ) {
					T_Puts( &t, cmd->replace );
				} else {
					Cfg_Show( &t, c, cmd );
					if ( cmd->unclosedQuote ) {
						T_Puts( &t, "\"" );
					}
				}
			}
			for ( j = i; j < numEntries; j++ ) {
				if ( entries[j].cmd == e->cmd && entries[j].note == note ) {
					T_Printf( &t, "\n  %s", entries[j].text );
				}
			}
			T_Puts( &t, "\n" );
		} else if ( e->added ) {
			T_Printf( &t, "\nadded: %s\n  %s\n", e->added, e->text );
		} else if ( e->line > 0 && e->line != LINE_END ) {
			T_Printf( &t, "\nline %d: %s\n", e->line, e->text );
		} else {
			T_Printf( &t, "\n%s\n", e->text );
		}
	}
	if ( t.len ) {
		T_Puts( &report, t.s );
	}
	T_Free( &t );
	free( done );
}

// Cmd_ArgsFrom: the words from FROM on, a space between
static char *JoinFrom( const ccmd_t *cmd, int from ) {
	text_t t = { 0 };
	int i;

	for ( i = from; i < cmd->ntok; i++ ) {
		if ( i > from ) {
			T_Puts( &t, " " );
		}
		T_Puts( &t, cmd->tok[i] );
	}
	if ( !t.s ) {
		T_Reserve( &t, 0 );
	}
	return t.s;
}

static char *Fmt( const char *fmt, ... ) {
	va_list ap;
	text_t t = { 0 };
	char buf[2048];

	va_start( ap, fmt );
	vsnprintf( buf, sizeof( buf ), fmt, ap );
	va_end( ap );
	T_Puts( &t, buf );
	return t.s;
}

/*
------------------------------------------------------------------------------
The settings the file makes
------------------------------------------------------------------------------
*/

typedef struct {
	char *name;	// as the file writes it
	char *value;
	int cmd;	// the command that gives it its value (-1: none, WolfOSP's own)
	int exists;	// made by the file at this point, and not unset
	char *first;	// the value it was made with, which reset gives back
	int firstCmd;
	int keepAll;	// a toggle, reset, unset or vstr reads it: no set of it is extra
	int verbs;	// Cfg_Write compacting: the flags kept of it (VerbFlag)
	int atWait;	// cmd as it was at the wait holding the rest back (delayCmd), with which the game starts
	char *atWaitValue;	// its value then (NULL: WolfOSP's own)
	int addAtWait;	// Cfg_SetTo: atWaitValue set before that wait (Cfg_AddedAt)
} cset_t;

static int delayCmd = -1;	// Cfg_DelayCmd, for the sets
static int atWaitPhase;	// checking the settings as they are at that wait (Cmd_CfgCheck)
static char **touched;	// the cvars a command after that wait sets, toggles, resets or unsets
static int numTouched;

static cset_t *sets;
static int numSets;

static int StrCaseEq( const char *a, const char *b ) {
	return AsciiCaseEqual( a, b );
}

static int Q_strnicmp( const char *a, const char *b, size_t n ) {
	for ( ; n; n--, a++, b++ ) {
		int d = tolower( (unsigned char)*a ) - tolower( (unsigned char)*b );

		if ( d || !*a ) {
			return d;
		}
	}
	return 0;
}

// a name's slot in the settings' hash index (case ignored, as
// Cvar_FindVar has them): the setting's number + 1, or 0 for none
static int *setIndex;
static int setIndexSize;

static unsigned NameHash( const char *s ) {
	unsigned h = 5381;

	for ( ; *s; s++ ) {
		h = h * 33 + (unsigned)tolower( (unsigned char)*s );
	}
	return h;
}

static int *SetSlot( const char *name ) {
	unsigned k;

	for ( k = NameHash( name ) & ( setIndexSize - 1 ); setIndex[k] && !StrCaseEq( sets[setIndex[k] - 1].name, name ); k = ( k + 1 ) & ( setIndexSize - 1 ) ) {
	}
	return &setIndex[k];
}

static cset_t *FindSet( const char *name ) {
	int *slot;

	if ( !setIndexSize ) {
		return NULL;
	}
	slot = SetSlot( name );
	return *slot ? &sets[*slot - 1] : NULL;
}

// a list LoadList read (sorted, case ignored)
static int CompareNames( const void *a, const void *b ) {
	const unsigned char *x = *(const unsigned char * const *)a, *y = *(const unsigned char * const *)b;

	for ( ; *x && tolower( *x ) == tolower( *y ); x++, y++ ) {
	}
	return tolower( *x ) - tolower( *y );
}

static int InList( char **list, int n, const char *name ) {
	return n && bsearch( &name, list, n, sizeof( *list ), CompareNames ) != NULL;
}

// commands the engine has when it reads the config (common.c Com_Init up
// to Com_ExecuteCfg: cvar.c, cmd.c, cl_keys.c, common.c, files.c)
static const char *const startCommands[] = {
	"set", "seta", "sets", "setu", "reset", "unset", "toggle", "print", "cvarlist", "cvar_modified",
	"cvar_restart", "exec", "execq", "vstr", "echo", "wait", "cmdlist", "bind", "unbind", "unbindall",
	"bindlist", "setenv", "quit", "changeVectors", "writeconfig", "game_restart", "error", "crash",
	"freeze", "path", "dir", "fdir", "touchFile", "which", NULL
};

static int IsStartCommand( const char *name ) {
	int i;

	for ( i = 0; startCommands[i]; i++ ) {
		if ( StrCaseEq( startCommands[i], name ) ) {
			return 1;
		}
	}
	return 0;
}

static int IsSetCommand( const char *name ) {
	return StrCaseEq( name, "set" ) || StrCaseEq( name, "seta" ) || StrCaseEq( name, "sets" ) || StrCaseEq( name, "setu" );
}

// the cvars WolfOSP makes before it runs the config (common.c Com_Init up
// to Com_ExecuteCfg: Cvar_Init, Com_InitZoneMemory, Com_InitJournaling,
// FS_InitFilesystem's fs_ ones): a line without set works for these
static const char *const earlyCvars[] = {
	"sv_cheats", "devdll", "com_zoneMegs", "journal", "developer", "com_standalone", "com_basegame",
	"com_homepath", NULL
};

// a setting WolfOSP or OSP makes later, once the game is up: the engine's
// (the list make-installer.sh takes from its source), the game's cg_ and ui_
static int IsKnownCvar( const char *name ) {
	int i;

	if ( IsStartCommand( name ) || !Q_strnicmp( name, "fs_", 3 ) ) {
		return 0;
	}
	for ( i = 0; earlyCvars[i]; i++ ) {
		if ( StrCaseEq( earlyCvars[i], name ) ) {
			return 0;
		}
	}
	return InList( engineCvars, numEngineCvars, name ) || !Q_strnicmp( name, "cg_", 3 ) || !Q_strnicmp( name, "ui_", 3 );
}

// which bare "NAME value" lines do nothing: those of a cvar no set
// command (or toggle) before it made, or an unset took away since (a bare
// one works once it is made: Cvar_Command). One pass, the names made in
// a hash set; again after commands are taken out
typedef struct {
	const char **names;
	char *made;
	int size;
} made_t;

static void Made_Init( made_t *m, int ncmd ) {
	m->size = 64;
	while ( m->size < 2 * ncmd + 64 ) {
		m->size *= 2;
	}
	m->names = calloc( m->size, sizeof( *m->names ) );
	m->made = calloc( m->size, 1 );
	if ( !m->names || !m->made ) {
		Die( "out of memory" );
	}
}

static void Made_Free( made_t *m ) {
	free( m->names );
	free( m->made );
}

static int Made_Slot( const made_t *m, const char *name ) {
	unsigned k;

	for ( k = NameHash( name ) & ( m->size - 1 ); m->names[k] && !StrCaseEq( m->names[k], name ); k = ( k + 1 ) & ( m->size - 1 ) ) {
	}
	return (int)k;
}

// a bare line: whether it is lost (cmd->lost)
static void Made_Look( const made_t *m, ccmd_t *cmd ) {
	int k;

	cmd->lost = 0;
	if ( !cmd->drop && cmd->ntok >= 2 && !IsSetCommand( cmd->tok[0] ) && IsKnownCvar( cmd->tok[0] ) ) {
		k = Made_Slot( m, cmd->tok[0] );
		cmd->lost = !m->names[k] || !m->made[k];
	}
}

// a command kept that makes a cvar or takes it away
static void Made_Record( made_t *m, const ccmd_t *cmd ) {
	int set, k;

	if ( cmd->drop ) {
		return;
	}
	if ( ( IsSetCommand( cmd->tok[0] ) && cmd->ntok >= 3 ) || ( StrCaseEq( cmd->tok[0], "toggle" ) && cmd->ntok >= 2 && cmd->ntok != 3 ) ) {
		set = 1;
	} else if ( StrCaseEq( cmd->tok[0], "unset" ) && cmd->ntok == 2 ) {
		set = 0;
	} else {
		return;
	}
	k = Made_Slot( m, cmd->tok[1] );
	m->names[k] = cmd->tok[1];
	m->made[k] = (char)set;
}

// (after the wait that holds the rest back, Cfg_DelayCmd, the lines run
// once the game is up, when its cvars are made: none of them is lost)
static void Cfg_FindLost( cfg_t *c, int delay ) {
	made_t m;
	int i;

	Made_Init( &m, c->ncmd );
	for ( i = 0; i < c->ncmd; i++ ) {
		if ( delay >= 0 && i > delay ) {
			c->cmd[i].lost = 0;
		} else {
			Made_Look( &m, &c->cmd[i] );
		}
		Made_Record( &m, &c->cmd[i] );
	}
	Made_Free( &m );
}

// the setting a command makes: NAME of set/seta/sets/setu NAME VALUE, or of
// a bare "NAME VALUE" of a cvar WolfOSP or OSP makes; *from: the value's
// first word, *lost: a bare one that does nothing (the cvar isn't made yet)
static const char *SettingOf( const cfg_t *c, int idx, int *from, int *lost ) {
	const ccmd_t *cmd = &c->cmd[idx];

	*lost = 0;
	if ( IsSetCommand( cmd->tok[0] ) && cmd->ntok >= 3 ) {
		*from = 2;
		return cmd->tok[1];
	}
	if ( cmd->ntok >= 2 && IsKnownCvar( cmd->tok[0] ) ) {
		*from = 1;
		*lost = cmd->lost;
		return cmd->tok[0];
	}
	return NULL;
}

// a cvar the game modules (cgame, ui, and the game when the player starts
// a server) register: they copy its value, and an error ends every game
// when it is longer than they hold (cvar.c Cvar_Update). Those of OSP's
// own modules and the RtCW ones it builds on (cg_main.c, ui_main.c,
// g_main.c cvarTable): cg_, ui_, g_, mp_, server1-16 and a few more; a
// setting of the player's own, such as a script for vstr, may be longer
static int IsModuleCvar( const char *name ) {
	static const char *const others[] = { "headModel", "ai_scriptName", "mod_url", "URL", NULL };
	int i;

	if ( !Q_strnicmp( name, "cg_", 3 ) || !Q_strnicmp( name, "ui_", 3 ) || !Q_strnicmp( name, "g_", 2 ) || !Q_strnicmp( name, "mp_", 3 ) ) {
		return 1;
	}
	if ( !Q_strnicmp( name, "server", 6 ) && name[6] ) {
		for ( i = 6; isdigit( (unsigned char)name[i] ); i++ ) {
		}
		if ( !name[i] ) {
			return 1;
		}
	}
	for ( i = 0; others[i]; i++ ) {
		if ( StrCaseEq( others[i], name ) ) {
			return 1;
		}
	}
	return 0;
}

// the longest of a command's words from FROM on
static size_t LongestFrom( const ccmd_t *cmd, int from ) {
	size_t most = 0;

	for ( ; from < cmd->ntok; from++ ) {
		if ( strlen( cmd->tok[from] ) > most ) {
			most = strlen( cmd->tok[from] );
		}
	}
	return most;
}

static cset_t *NewSet( const char *name ) {
	cset_t *s;

	sets = realloc( sets, ( numSets + 1 ) * sizeof( *sets ) );
	if ( !sets ) {
		Die( "out of memory" );
	}
	s = &sets[numSets++];
	memset( s, 0, sizeof( *s ) );
	s->name = Dup( name );
	s->cmd = -1;
	s->atWait = -1;
	if ( 2 * numSets > setIndexSize ) {
		int i;

		free( setIndex );
		setIndexSize = setIndexSize ? 2 * setIndexSize : 1024;
		setIndex = calloc( setIndexSize, sizeof( *setIndex ) );
		if ( !setIndex ) {
			Die( "out of memory" );
		}
		for ( i = 0; i < numSets; i++ ) {
			*SetSlot( sets[i].name ) = i + 1;
		}
	} else {
		*SetSlot( s->name ) = numSets;
	}
	return s;
}

// the settings' values as the file leaves them, as the engine works them
// out at the start. A cvar the file makes is a user cvar until WolfOSP
// makes its own after the config (which keeps the value): its reset value
// is the one it was made with (cvar.c Cvar_Get), unset takes it away
// (Cvar_Unset_f), toggle reads its value now ("" and 0 when not made yet:
// most of WolfOSP's are made only after the config)
static void Touch( const char *name ) {
	touched = realloc( touched, ( numTouched + 1 ) * sizeof( *touched ) );
	if ( !touched ) {
		Die( "out of memory" );
	}
	touched[numTouched++] = Dup( name );
}

static int TouchedAfterWait( const char *name ) {
	int i;

	for ( i = 0; i < numTouched; i++ ) {
		if ( StrCaseEq( touched[i], name ) ) {
			return 1;
		}
	}
	return 0;
}

// the wait that holds the rest of the file back until the game is up, or
// -1: a wait of 2 frames or more, or a second one (Cmd_Wait_f: no number,
// or one below 0, is 1). The config runs in Com_ExecuteCfg, and one frame
// waits only for autoexec.cfg, run next, before the rest runs; then
// Com_Init makes the hunk, sound and renderer (common.c), and the rest
// runs in the first frame. What these read at their start is what the
// settings were at that wait
static int Cfg_DelayCmd( const cfg_t *c ) {
	int i, ones = 0;

	for ( i = 0; i < c->ncmd; i++ ) {
		const ccmd_t *cmd = &c->cmd[i];
		int n;

		if ( cmd->drop || !StrCaseEq( cmd->tok[0], "wait" ) ) {
			continue;
		}
		n = cmd->ntok == 2 ? atoi( cmd->tok[1] ) : 1;
		if ( n < 0 ) {
			n = 1;
		}
		if ( n >= 2 || ( n == 1 && ones++ ) ) {
			return i;
		}
	}
	return -1;
}

static void Cfg_CollectSets( cfg_t *c ) {
	int i;

	delayCmd = Cfg_DelayCmd( c );
	Cfg_FindLost( c, delayCmd );
	for ( i = 0; i < numSets; i++ ) {
		free( sets[i].name );
		free( sets[i].value );
		free( sets[i].first );
		free( sets[i].atWaitValue );
	}
	free( sets );
	sets = NULL;
	numSets = 0;
	free( setIndex );
	setIndex = NULL;
	setIndexSize = 0;
	for ( i = 0; i < numTouched; i++ ) {
		free( touched[i] );
	}
	free( touched );
	touched = NULL;
	numTouched = 0;
	for ( i = 0; i < c->ncmd; i++ ) {
		const ccmd_t *cmd = &c->cmd[i];
		const char *name, *w = cmd->tok[0];
		char *value;
		int lost, from, k;
		cset_t *s;

		if ( i == delayCmd ) {
			for ( k = 0; k < numSets; k++ ) {
				sets[k].atWait = sets[k].cmd;
				sets[k].atWaitValue = sets[k].cmd >= 0 ? Dup( sets[k].value ) : NULL;
			}
		}
		if ( cmd->drop ) {
			continue;
		}
		if ( delayCmd >= 0 && i > delayCmd && cmd->ntok >= 2 ) {
			int from2, lost2;
			const char *n2 = SettingOf( c, i, &from2, &lost2 );

			if ( n2 ) {
				Touch( n2 );
			} else if ( StrCaseEq( w, "toggle" ) || StrCaseEq( w, "reset" ) || StrCaseEq( w, "unset" ) ) {
				Touch( cmd->tok[1] );
			}
		}
		// (each with one word after it, or it does nothing: Cvar_Reset_f,
		// Cvar_Unset_f, Cmd_Vstr_f)
		if ( ( StrCaseEq( w, "reset" ) || StrCaseEq( w, "unset" ) || StrCaseEq( w, "vstr" ) ) && cmd->ntok == 2 ) {
			s = FindSet( cmd->tok[1] );
			if ( !s || !s->exists ) {
				continue;	// (no such cvar yet: nothing happens)
			}
			s->keepAll = 1;
			if ( delayCmd >= 0 && i > delayCmd && IsKnownCvar( cmd->tok[1] ) && !StrCaseEq( w, "vstr" ) ) {
				// once the game is up WolfOSP has made it: it isn't the
				// player's to unset, and its reset is WolfOSP's own value
				// (cvar.c Cvar_Unset_f, Cvar_Get)
				if ( StrCaseEq( w, "reset" ) ) {
					s->cmd = -1;
				}
				continue;
			}
			if ( StrCaseEq( w, "reset" ) ) {
				free( s->value );
				s->value = Dup( s->first );
				s->cmd = s->firstCmd;
			} else if ( StrCaseEq( w, "unset" ) ) {
				s->exists = 0;
				s->cmd = -1;	// WolfOSP's own value, when it makes it
			}
			continue;
		}
		if ( StrCaseEq( w, "toggle" ) && cmd->ntok >= 2 ) {
			const char *cur;
			int k;

			if ( cmd->ntok == 3 ) {
				continue;	// "nothing to toggle to"
			}
			name = cmd->tok[1];
			s = FindSet( name );
			cur = s && s->exists ? s->value : "";
			if ( cmd->ntok == 2 ) {
				value = Dup( atof( cur ) == 0 ? "1" : "0" );	// !Cvar_VariableValue
			} else {
				for ( k = 2; k + 1 < cmd->ntok && strcmp( cur, cmd->tok[k] ); k++ ) {
				}
				value = Dup( cmd->tok[k + 1 < cmd->ntok ? k + 1 : 2] );
			}
			if ( !s ) {
				s = NewSet( name );
			}
			s->keepAll = 1;
		} else {
			name = SettingOf( c, i, &from, &lost );
			if ( !name ) {
				continue;
			}
			value = JoinFrom( cmd, from );
			s = FindSet( name );
			if ( !s ) {
				s = NewSet( name );
			}
		}
		if ( !s->exists ) {
			// made here (a bare one too: it is made a seta)
			s->exists = 1;
			free( s->first );
			s->first = Dup( value );
			s->firstCmd = i;
		}
		free( s->value );
		s->value = value;
		s->cmd = i;
	}
}

// the value a setting has: the file's last, or NULL for WolfOSP's own
static const char *SetValue( const char *name ) {
	cset_t *s = FindSet( name );

	if ( atWaitPhase ) {
		return s ? s->atWaitValue : NULL;	// (what the game starts with)
	}
	return s && s->cmd >= 0 ? s->value : NULL;
}

// a setting changed to VALUE: its last command rewritten, or one added
// a name a seta can be written with, bare, and that names what it did:
// no space (bytes above 127 are, to the engine), quote, ; or comment, and
// nothing cvar.c Cvar_ValidateString refuses (a \)
static int PlainName( const char *name ) {
	const char *p;

	for ( p = name; *p; p++ ) {
		if ( IsSpace( *p ) || *p == '"' || *p == ';' || *p == '\\' || ( p[0] == '/' && ( p[1] == '/' || p[1] == '*' ) ) ) {
			return 0;
		}
	}
	return *name != 0;
}

static void Cfg_SetTo( cfg_t *c, const char *name, const char *value, const char *why, ... ) {
	va_list ap;
	char buf[2048], *line;
	cset_t *s = FindSet( name );

	va_start( ap, why );
	vsnprintf( buf, sizeof( buf ), why, ap );
	va_end( ap );
	if ( atWaitPhase ) {
		// the value the game starts with, when the file sets it again
		// after the wait that holds the rest back (Cmd_CfgCheck): the
		// command that gives it then, or VALUE set before the wait
		int wline = Cfg_LineOf( c, c->cmd[delayCmd].core0 ) + 1;

		if ( !s ) {
			s = NewSet( name );
		}
		if ( s->atWait >= 0 ) {
			ccmd_t *cmd = &c->cmd[s->atWait];
			const char *verb = IsSetCommand( cmd->tok[0] ) ? cmd->tok[0] : "seta";

			line = Fmt( "%s %s \"%s\"", verb, s->name, value );
			Cfg_Change( c, cmd, line, "WolfOSP starts with this one%s: the lines after the wait on line %d run only once the game is up (cmd.c Cmd_Wait_f, common.c Com_Init). %s",
				InList( latchedCvars, numLatchedCvars, name ) ? ", and keeps it all the first game (it changes only at the next start)" : "", wline, buf );
			free( cmd->replace );
			cmd->replace = line;
			if ( s->cmd == s->atWait ) {
				free( s->value );
				s->value = Dup( value );
			}
		} else {
			line = Fmt( "seta %s \"%s\"", s->name, value );
			Cfg_Change( c, NULL, line, "The file sets it only after the wait on line %d, whose lines run only once the game is up (cmd.c Cmd_Wait_f, common.c Com_Init): WolfOSP would start without it. %s", wline, buf );
			free( line );
			s->addAtWait = 1;	// (Cfg_WriteAdded)
		}
		free( s->atWaitValue );
		s->atWaitValue = Dup( value );
		return;
	}
	if ( s && s->cmd >= 0 ) {
		ccmd_t *cmd = &c->cmd[s->cmd];
		const char *verb = IsSetCommand( cmd->tok[0] ) ? cmd->tok[0] : "seta";

		line = Fmt( "%s %s \"%s\"", verb, s->name, value );
		Cfg_Change( c, cmd, line, "%s", buf );
		free( cmd->replace );
		cmd->replace = line;
		free( s->value );
		s->value = Dup( value );
		if ( s->cmd == s->atWait ) {
			// (before the wait that holds the rest back: the game starts with it)
			free( s->atWaitValue );
			s->atWaitValue = Dup( value );
		}
	} else {
		line = Fmt( "seta %s \"%s\"", name, value );
		Cfg_Change( c, NULL, line, "%s", buf );
		if ( !s ) {
			s = NewSet( name );
		}
		free( s->value );
		s->value = Dup( value );
		if ( delayCmd >= 0 && TouchedAfterWait( name ) ) {
			// at the end: a line after the wait that holds the rest back
			// would take it back (a reset); what the game starts with is
			// checked as it is at the wait (atWaitPhase)
			s->cmd = -3;
		} else {
			// before that wait, or at the end without one (Cfg_Write): what
			// the game starts with too
			s->cmd = -2;
			free( s->atWaitValue );
			s->atWaitValue = Dup( value );
		}
		free( line );
	}
}

// Q_isanumber: all of it a number to strtod
static int IsANumber( const char *s ) {
	char *end;

	if ( !*s ) {
		return 0;
	}
	strtod( s, &end );
	return *end == 0;
}

// as atoi and atof read a cvar's text (cvar.c: integer, value)
static int IntOf( const char *s ) {
	return atoi( s );
}

static float FloatOf( const char *s ) {
	return (float)atof( s );
}

/*
------------------------------------------------------------------------------
Server rules (sv_cvarguard.c)
------------------------------------------------------------------------------
*/

// SV_IsNumber
static int RuleNumber( const char *s ) {
	const char *start = s;
	int digits = 0;

	if ( *s == '-' || *s == '+' ) {
		s++;
	}
	for ( ; isdigit( (unsigned char)*s ); s++ ) {
		digits++;
	}
	if ( *s == '.' ) {
		for ( s++; isdigit( (unsigned char)*s ); s++ ) {
			digits++;
		}
	}
	if ( !digits ) {
		return 0;
	}
	if ( *s == 'e' || *s == 'E' ) {
		s++;
		if ( *s == '-' || *s == '+' ) {
			s++;
		}
		if ( !isdigit( (unsigned char)*s ) ) {
			return 0;
		}
		while ( isdigit( (unsigned char)*s ) ) {
			s++;
		}
	}
	return !*s && fabs( atof( start ) ) <= 3.0e38;
}

// SV_ValidCvarRuleName
static int RuleName( const char *name ) {
	const char *s;

	if ( !*name || strlen( name ) >= 32 ) {
		return 0;
	}
	for ( s = name; *s; s++ ) {
		if ( !isalnum( (unsigned char)*s ) && *s != '_' ) {
			return 0;
		}
	}
	return 1;
}

static crule_t *FindRule( const char *name, const char *file ) {
	int i;

	for ( i = 0; i < numRules; i++ ) {
		if ( StrCaseEq( rules[i].name, name ) && rules[i].file == file ) {
			return &rules[i];
		}
	}
	return NULL;
}

// a server config's sv_cvar and sv_cvarClear lines, as SV_Cvar_f takes them
static void LoadRules( const char *path ) {
	unsigned char *data;
	size_t len;
	cfg_t c;
	int i, j, unclosed;
	const char *file = BaseName( path );

	if ( ReadAll( path, &data, &len, 1 << 20 ) ) {
		Die( "could not read %s", path );
	}
	memset( &c, 0, sizeof( c ) );
	c.s = (char *)data;
	c.len = (int)strlen( c.s );
	Cfg_Split( &c, &unclosed );
	for ( i = 0; i < c.ncmd; i++ ) {
		ccmd_t *cmd = &c.cmd[i];
		crule_t r, *slot;
		int type;

		if ( StrCaseEq( cmd->tok[0], "sv_cvarClear" ) ) {
			for ( j = 0; j < numRules; j++ ) {
				if ( rules[j].file == file && ( cmd->ntok < 2 || StrCaseEq( rules[j].name, cmd->tok[1] ) ) ) {
					rules[j] = rules[--numRules];
					j--;
				}
			}
			continue;
		}
		if ( !StrCaseEq( cmd->tok[0], "sv_cvar" ) || cmd->ntok < 4 ) {
			continue;
		}
		for ( type = 0; type < (int)ARRAY_LEN( ruleTypeNames ); type++ ) {
			if ( StrCaseEq( cmd->tok[2], ruleTypeNames[type] ) ) {
				break;
			}
		}
		if ( type == (int)ARRAY_LEN( ruleTypeNames ) || ( cmd->ntok > 5 && type != RULE_IS ) || !RuleName( cmd->tok[1] ) ) {
			continue;
		}
		memset( &r, 0, sizeof( r ) );
		snprintf( r.name, sizeof( r.name ), "%s", cmd->tok[1] );
		r.type = type;
		r.file = file;
		if ( type == RULE_IN || type == RULE_OUT ) {
			const char *v2 = cmd->ntok > 4 ? cmd->tok[4] : cmd->tok[3];

			if ( !RuleNumber( cmd->tok[3] ) || !RuleNumber( v2 ) ) {
				continue;
			}
			r.low = (float)atof( cmd->tok[3] );
			r.high = (float)atof( v2 );
			if ( r.low > r.high ) {
				float swap = r.low;

				r.low = r.high;
				r.high = swap;
			}
		} else if ( type == RULE_IS ) {
			if ( cmd->ntok - 3 > 8 ) {
				continue;
			}
			for ( j = 3; j < cmd->ntok; j++ ) {
				if ( !RuleNumber( cmd->tok[j] ) ) {
					break;
				}
				r.values[r.numValues++] = (float)atof( cmd->tok[j] );
			}
			if ( j < cmd->ntok ) {
				continue;
			}
		} else {
			const char *t;

			if ( cmd->ntok > 4 || !cmd->tok[3][0] || strlen( cmd->tok[3] ) >= sizeof( r.text ) ) {
				continue;
			}
			for ( t = cmd->tok[3]; *t; t++ ) {
				if ( *t == '"' || *t == '%' || (unsigned char)*t < ' ' || (unsigned char)*t > '~' ) {
					break;
				}
			}
			if ( *t ) {
				continue;
			}
			snprintf( r.text, sizeof( r.text ), "%s", cmd->tok[3] );
		}
		if ( ( StrCaseEq( r.name, "rate" ) || StrCaseEq( r.name, "snaps" ) ) && type != RULE_IN ) {
			continue;
		}
		slot = FindRule( r.name, file );
		if ( !slot ) {
			if ( numRules == (int)ARRAY_LEN( rules ) ) {
				continue;
			}
			slot = &rules[numRules++];
		}
		*slot = r;
	}
	Cfg_FreeCmds( &c );
	free( c.lineStart );
	free( data );
}

static int Q_stristr( const char *s, const char *find ) {
	size_t n = strlen( find ), i;

	for ( ; *s; s++ ) {
		for ( i = 0; i < n && s[i] && tolower( (unsigned char)s[i] ) == tolower( (unsigned char)find[i] ); i++ ) {
		}
		if ( i == n ) {
			return 1;
		}
	}
	return n == 0;
}

// SV_CvarRuleBroken, on what the client answers for TEXT (CL_CvarCheckAnswer)
static int RuleBroken( const crule_t *r, const char *text ) {
	float value = FloatOf( text );
	int integer = IntOf( text ), number, cut, i;
	char sent[64], *o;
	const char *p;

	number = isfinite( value ) && fabs( value ) <= 3.0e38;
	for ( p = text, o = sent; *p && o < sent + sizeof( sent ) - 1; p++ ) {
		*o++ = ( *p == '"' || *p == '%' || (unsigned char)*p < ' ' || (unsigned char)*p > '~' ) ? '?' : *p;
	}
	*o = 0;
	cut = *p != 0;
	switch ( r->type ) {
	case RULE_IN:
		return !number || !( value >= r->low && value <= r->high ) || integer < floor( r->low ) || integer > ceil( r->high );
	case RULE_OUT:
		return !number || ( value >= r->low && value <= r->high ) ||
			( r->low == floor( r->low ) && r->high == floor( r->high ) && integer >= r->low && integer <= r->high );
	case RULE_IS:
		for ( i = 0; i < r->numValues; i++ ) {
			if ( number && value == r->values[i] && integer >= floor( r->values[i] ) && integer <= ceil( r->values[i] ) ) {
				return 0;
			}
		}
		return 1;
	case RULE_INCLUDE:
		return !Q_stristr( sent, r->text );
	default:
		return cut || Q_stristr( sent, r->text );
	}
}

static void FormatNumber( char *buf, size_t size, float v ) {
	if ( v == floor( v ) && fabs( v ) < 1e9 ) {
		snprintf( buf, size, "%d", (int)v );
	} else {
		snprintf( buf, size, "%g", v );
	}
}

static void RuleText( char *buf, size_t size, const crule_t *r ) {
	char a[32], b[32];
	int i;
	size_t n;

	switch ( r->type ) {
	case RULE_IN:
	case RULE_OUT:
		FormatNumber( a, sizeof( a ), r->low );
		FormatNumber( b, sizeof( b ), r->high );
		snprintf( buf, size, "sv_cvar %.31s %s %s %s", r->name, ruleTypeNames[r->type], a, b );
		break;
	case RULE_IS:
		n = (size_t)snprintf( buf, size, "sv_cvar %s is", r->name );
		for ( i = 0; i < r->numValues && n < size; i++ ) {
			FormatNumber( a, sizeof( a ), r->values[i] );
			n += (size_t)snprintf( buf + n, size - n, " %s", a );
		}
		break;
	default:
		snprintf( buf, size, "sv_cvar %.31s %s %.63s", r->name, ruleTypeNames[r->type], r->text );
	}
}

/*
------------------------------------------------------------------------------
The checks
------------------------------------------------------------------------------
*/

// what the engine makes of a value before a server asks for it (cl_input.c
// CL_ClampMaxPackets and the cl_packetdup clamp; cvar.c Cvar_Validate for
// r_picmip, tr_init.c: 0 to 16, integral, default 1)
static const char *Effective( const char *name, const char *value, char *buf, size_t size ) {
	if ( StrCaseEq( name, "cl_maxpackets" ) ) {
		int v = IntOf( value );

		if ( v < 25 || v > 125 ) {
			snprintf( buf, size, "%d", v < 25 ? 25 : 125 );
			return buf;
		}
	} else if ( StrCaseEq( name, "cl_packetdup" ) ) {
		int v = IntOf( value );

		if ( v < 0 || v > 5 ) {
			snprintf( buf, size, "%d", v < 0 ? 0 : 5 );
			return buf;
		}
	} else if ( StrCaseEq( name, "r_picmip" ) ) {
		float f = IsANumber( value ) ? (float)atof( value ) : 1.0f;
		int changed = !IsANumber( value );

		if ( f != (int)f ) {
			f = (float)(int)f;
			changed = 1;
		}
		if ( f < 0 || f > 16 ) {
			f = f < 0 ? 0 : 16;
			changed = 1;
		}
		if ( changed ) {
			snprintf( buf, size, "%d", (int)f );
			return buf;
		}
	}
	return value;
}

static int SameRule( const crule_t *a, const crule_t *b ) {
	int i;

	if ( !StrCaseEq( a->name, b->name ) || a->type != b->type || a->low != b->low || a->high != b->high ||
	     a->numValues != b->numValues || strcmp( a->text, b->text ) ) {
		return 0;
	}
	for ( i = 0; i < a->numValues; i++ ) {
		if ( a->values[i] != b->values[i] ) {
			return 0;
		}
	}
	return 1;
}

static int SameRuleBefore( int i ) {
	int j;

	for ( j = 0; j < i; j++ ) {
		if ( SameRule( &rules[j], &rules[i] ) ) {
			return 1;
		}
	}
	return 0;
}

// the files that have rule I: "a.cfg", "a.cfg and b.cfg"
static const char *RuleFiles( int i ) {
	static char buf[512];
	int j, n = 0, count = 0;

	for ( j = i; j < numRules; j++ ) {
		count += SameRule( &rules[i], &rules[j] );
	}
	buf[0] = 0;
	for ( j = i; j < numRules; j++ ) {
		if ( SameRule( &rules[i], &rules[j] ) ) {
			size_t len = strlen( buf );

			snprintf( buf + len, sizeof( buf ) - len, "%s%s", n == 0 ? "" : n == count - 1 ? " and " : ", ", rules[j].file );
			n++;
		}
	}
	return buf;
}

static void Cfg_CheckRules( cfg_t *c ) {
	int pass, i;

	// twice: a value moved into one file's rule is checked against the other's
	for ( pass = 0; pass < 2; pass++ ) {
		for ( i = 0; i < numRules; i++ ) {
			const crule_t *r = &rules[i];
			cset_t *s = FindSet( r->name );
			const char *value, *files, *sv;
			char buf[64], rt[160], fixed[64];

			if ( !s || SameRuleBefore( i ) ) {
				continue;
			}
			if ( atWaitPhase ? !s->atWaitValue || s->cmd == s->atWait || !InList( latchedCvars, numLatchedCvars, r->name ) : s->cmd < 0 ) {
				// WolfOSP's and OSP's own values keep the rules; at the wait
				// that holds the rest back, only one that changes at the next
				// start is kept as it was then, all the first game
				continue;
			}
			files = RuleFiles( i );
			sv = atWaitPhase ? s->atWaitValue : s->value;
			value = Effective( r->name, sv, buf, sizeof( buf ) );
			if ( !RuleBroken( r, value ) ) {
				continue;
			}
			RuleText( rt, sizeof( rt ), r );
			if ( StrCaseEq( r->name, "rate" ) || StrCaseEq( r->name, "snaps" ) ) {
				if ( pass == 0 && !atWaitPhase ) {
					Cfg_Note( c, &c->cmd[s->cmd], "A server with %s holds you to that (%s): it doesn't kick for it.", files, rt );
				}
				continue;
			}
			if ( r->type == RULE_IN || r->type == RULE_IS ) {
				float v = FloatOf( value ), best = r->type == RULE_IS ? r->values[0] : r->low;
				int k;

				if ( !isfinite( v ) ) {
					v = r->low;
				}
				if ( r->type == RULE_IN ) {
					best = v < r->low ? r->low : v > r->high ? r->high : v;
					// the whole number the server also wants (floor(low) <= integer <= ceil(high))
					if ( best != (int)best && ( (int)best < floor( r->low ) || (int)best > ceil( r->high ) ) ) {
						best = r->low;
					}
				} else {
					for ( k = 0; k < r->numValues; k++ ) {
						if ( fabs( r->values[k] - v ) < fabs( best - v ) ) {
							best = r->values[k];
						}
					}
				}
				FormatNumber( fixed, sizeof( fixed ), best );
				if ( !RuleBroken( r, fixed ) ) {
					Cfg_SetTo( c, s->name, fixed, "Servers that run %s kick a player whose %s breaks their rule (%s)%s.",
						files, s->name, rt,
						value != sv ? Fmt( "; WolfOSP itself makes %s %s of it", s->name, value ) : "" );
					continue;
				}
			}
			if ( pass == 0 && ( !atWaitPhase || s->atWait >= 0 ) ) {
				Cfg_Note( c, &c->cmd[atWaitPhase ? s->atWait : s->cmd], "Breaks the rule of servers that run %s (%s): they kick for it. Change it yourself.", files, rt );
			}
		}
	}
}

static void Cfg_CheckSettings( cfg_t *c, int compress, int hdsound );

static void Cfg_CheckEngine( cfg_t *c, int compress, int hdsound ) {
	int i, waits = 0, waitedLong = 0, lostDropped;
	made_t made;

	// commands that do harm when a config runs them at the start (which
	// bare lines are lost follows what is taken out: the one before is
	// recorded as it was decided)
	Made_Init( &made, c->ncmd );
	for ( i = 0; i < c->ncmd; i++ ) {
		ccmd_t *cmd = &c->cmd[i];
		const char *w = cmd->tok[0];

		if ( i ) {
			Made_Record( &made, &c->cmd[i - 1] );
		}
		Made_Look( &made, cmd );
		if ( cmd->drop ) {
			continue;
		}
		if ( StrCaseEq( w, "quit" ) || StrCaseEq( w, "cvar_restart" ) || StrCaseEq( w, "game_restart" ) ) {
			Cfg_Change( c, cmd, NULL, "WolfOSP runs the config when it starts (common.c Com_ExecuteCfg): %s would %s.", w,
				StrCaseEq( w, "quit" ) ? "end the game at once" : StrCaseEq( w, "cvar_restart" ) ? "put every setting made before it back to WolfOSP's own" :
				"start the game folders again" );
			cmd->drop = 1;
		} else if ( StrCaseEq( w, "error" ) || StrCaseEq( w, "crash" ) || StrCaseEq( w, "freeze" ) ) {
			Cfg_Change( c, cmd, NULL, "It would stop the game at its start when WolfOSP is started with developer on, which is when it has %s (common.c Com_Init); otherwise it is an unknown command.", w );
			cmd->drop = 1;
		} else if ( ( StrCaseEq( w, "exec" ) || StrCaseEq( w, "execq" ) ) && cmd->ntok == 2 ) {
			Cfg_Note( c, cmd, "Copy %s into Documents\\WolfOSP\\osp too, where WolfOSP looks first (files.c), or its settings are missing.", cmd->tok[1] );
		} else if ( StrCaseEq( w, "toggle" ) && cmd->ntok >= 2 && cmd->ntok != 3 &&
			    ( StrCaseEq( cmd->tok[1], "dedicated" ) || StrCaseEq( cmd->tok[1], "com_gamename" ) ||
			      StrCaseEq( cmd->tok[1], "com_protocol" ) || StrCaseEq( cmd->tok[1], "com_legacyprotocol" ) ) ) {
			Cfg_Change( c, cmd, NULL, "It would set %s at the start, which WolfOSP takes from the config (common.c Com_Init)%s.", cmd->tok[1],
				StrCaseEq( cmd->tok[1], "dedicated" ) ? ": the game would start as a dedicated server, without a window" : ", and needs its own to find and join servers" );
			cmd->drop = 1;
		} else if ( StrCaseEq( w, "toggle" ) && cmd->ntok >= 4 && IsModuleCvar( cmd->tok[1] ) && LongestFrom( cmd, 2 ) > CFG_MAX_VALUE ) {
			Cfg_Change( c, cmd, NULL, "A value longer than the %d characters a game module's setting holds (q_shared.h MAX_CVAR_VALUE_STRING): OSP would leave every game at once with an error (cvar.c Cvar_Update).", CFG_MAX_VALUE );
			cmd->drop = 1;
		} else if ( StrCaseEq( w, "wait" ) ) {
			// Cmd_Wait_f: frames to wait (wait 0 none). Com_ExecuteCfg runs
			// the buffer once after the config and once after autoexec.cfg,
			// which goes in before what a wait left: one frame and the rest
			// runs after autoexec.cfg; more, or a second wait, and it runs
			// once the game is up
			int frames = cmd->ntok == 2 ? atoi( cmd->tok[1] ) : 1;

			if ( frames < 0 ) {
				frames = 1;
			}
			if ( frames > 0 && !waits && frames == 1 ) {
				Cfg_Note( c, cmd, "The lines after it run after autoexec.cfg (cmd.c Cmd_Wait_f, common.c Com_ExecuteCfg): what they set wins over autoexec.cfg's." );
			} else if ( frames > 0 && !waitedLong ) {
				// (after a wait of one frame autoexec.cfg has run already)
				Cfg_Note( c, cmd, "The lines after it%s run only once the game is up (cmd.c Cmd_Wait_f, common.c Com_ExecuteCfg): a latched setting among them (r_mode, com_hunkMegs, ...) applies only at the next start.",
					waits ? "" : ", and autoexec.cfg," );
				waitedLong = 1;
			}
			waits += frames > 0;
		} else if ( StrCaseEq( w, "vstr" ) && cmd->ntok == 2 ) {
			Cfg_Note( c, cmd, "Runs what %s holds as commands when the config is read (cmd.c Cmd_Vstr_f): this setup doesn't check those.", cmd->tok[1] );
		} else {
			// settings that do harm, whether with set or without: a bare
			// "name value" does nothing at the start, and is made a seta
			// further down, so such a one is taken out instead
			int from, lost;
			const char *name = SettingOf( c, i, &from, &lost );
			char *value, without[160];

			if ( !name ) {
				continue;
			}
			value = JoinFrom( cmd, from );
			snprintf( without, sizeof( without ), "Without set it does nothing (%s is made only after the config is read, common.c Com_Init); made a seta, ", name );
			// (dedicated 0 to 2, made after the config: a value not a number
			// becomes 0, one between two whole numbers the lower one, and
			// one from 2^31 on, inf too, 0: its (int) of the float is
			// INT_MIN there, below the least; cvar.c Cvar_Validate)
			if ( StrCaseEq( name, "dedicated" ) && IsANumber( value ) && FloatOf( value ) >= 1 && FloatOf( value ) < 2147483648.0f ) {
				Cfg_Change( c, cmd, NULL, "%s%s.", lost ? without : "",
					lost ? "the game would start as a dedicated server, without a window" :
					"The game would start as a dedicated server, without a window (common.c: dedicated is read after the config)" );
				cmd->drop = 1;
			} else if ( StrCaseEq( name, "com_gamename" ) || StrCaseEq( name, "com_protocol" ) || StrCaseEq( name, "com_legacyprotocol" ) ) {
				Cfg_Change( c, cmd, NULL, "%s%s", lost ? without : "", lost ? "it would take the place of WolfOSP's own, which it needs to find and join servers." :
					Fmt( "A config's %s is taken at the start (common.c), and WolfOSP needs its own to find and join servers.", name ) );
				cmd->drop = 1;
			} else if ( IsModuleCvar( name ) && strlen( value ) > CFG_MAX_VALUE ) {
				Cfg_Change( c, cmd, NULL, "%s%s than the %d characters a game module's setting holds (q_shared.h MAX_CVAR_VALUE_STRING): OSP would leave every game at once with an error (cvar.c Cvar_Update).",
					lost ? without : "", lost ? "its value is longer" : "A value longer", CFG_MAX_VALUE );
				cmd->drop = 1;
			}
			free( value );
		}
	}
	Made_Free( &made );
	Cfg_CollectSets( c );
	// a config iortcw or WolfOSP wrote (cl_renderer is theirs, not RtCW
	// 1.41's): what RtCW 1.41 had by default there is the player's choice
	iortcw = FindSet( "cl_renderer" ) != NULL;	// (before any is added)

	// "name value": lost at the start, when the setting isn't made yet
	// (each one: a toggle or reset may read an earlier one)
	lostDropped = 0;
	for ( i = 0; i < c->ncmd; i++ ) {
		ccmd_t *cmd = &c->cmd[i];
		const char *name;
		char *value, *line;
		int from, lost;

		if ( cmd->drop || !( name = SettingOf( c, i, &from, &lost ) ) || !lost ) {
			continue;
		}
		if ( !PlainName( name ) ) {
			continue;	// (no seta could name it as it is: it does nothing, as before)
		}
		value = JoinFrom( cmd, from );
		line = Fmt( "seta %s \"%s\"", name, value );
		if ( strlen( line ) > CFG_MAX_CMD ) {
			// (WolfOSP would cut the seta: the value cut, the rest a command)
			Cfg_Change( c, cmd, NULL, "Without set or seta the line is lost: WolfOSP reads the config before it makes %s (common.c Com_Init), and says \"Unknown command\". Made a seta it would be longer than the %d characters WolfOSP reads at once (cmd.c Cbuf_Execute), so it is taken out.",
				name, CFG_MAX_CMD );
			cmd->drop = 1;
			lostDropped = 1;
			free( line );
			free( value );
			continue;
		}
		Cfg_Change( c, cmd, line, "Without set or seta the line is lost: WolfOSP reads the config before it makes %s (common.c Com_Init), and says \"Unknown command\".", name );
		free( cmd->replace );
		cmd->replace = line;
		free( value );
	}
	if ( lostDropped ) {
		Cfg_CollectSets( c );	// (without what was taken out, which did nothing)
	}
	Cfg_CheckSettings( c, compress, hdsound );
}

// the settings WolfOSP fails or breaks with: as the file ends, and (with
// atWaitPhase, Cmd_CfgCheck) as they are when the game starts
static void Cfg_CheckSettings( cfg_t *c, int compress, int hdsound ) {
	const char *v;

	// the display (tr_init.c r_vidModes: -2 the desktop, -1 custom, 0 to 29)
	v = SetValue( "r_mode" );
	if ( v && ( IntOf( v ) < -2 || IntOf( v ) > 29 ) ) {
		Cfg_SetTo( c, "r_mode", "-2", "WolfOSP's modes are -2 to 29 (tr_init.c r_vidModes): with another it starts in a 640x480 window every time (sdl_glimp.c). -2 is the desktop's size, as a new install has it." );
	}
	v = SetValue( "r_mode" );
	if ( v && IntOf( v ) == -1 ) {
		const char *w = SetValue( "r_customwidth" ), *h = SetValue( "r_customheight" );

		if ( ( w && IntOf( w ) <= 0 ) || ( h && IntOf( h ) <= 0 ) ) {
			Cfg_SetTo( c, "r_mode", "-2", "r_mode -1 takes its size from r_customwidth and r_customheight (tr_init.c), and one of them isn't a size: the game would fall back to a 640x480 window. -2 is the desktop's size." );
		}
	}
	v = SetValue( "cl_renderer" );
	if ( v && !StrCaseEq( v, "opengl1" ) && !StrCaseEq( v, "rend2" ) ) {
		Cfg_SetTo( c, "cl_renderer", "opengl1", "WolfOSP has the renderers opengl1 and rend2 (renderer_mp_*): for another, it says it failed and takes opengl1 (cl_main.c CL_InitRef)." );
	}
	v = SetValue( "r_ext_compressed_textures" );
	if ( compress && ( !v || IntOf( v ) < 1 || ( IntOf( v ) == 1 && !iortcw ) ) ) {
		Cfg_SetTo( c, "r_ext_compressed_textures", "2", "%s 2 is BC7, which looks like no compression; a card without it uses S3TC (sdl_glimp.c).", v && IntOf( v ) == 1 ?
			"1 (RtCW 1.41's settings have it on) gives dark walls and the menus faint green and purple patches in WolfOSP (README-WolfOSP.txt 2.), and the HD texture packs need compression." :
			"The HD texture packs need texture compression, or the game can need more memory than Windows gives it (README-WolfOSP.txt 3.)." );
	} else if ( v && IntOf( v ) == 1 && !iortcw ) {
		Cfg_SetTo( c, "r_ext_compressed_textures", "0", "1 (RtCW 1.41's settings have it on) gives dark walls and the menus faint green and purple patches in WolfOSP (README-WolfOSP.txt 2.). 0 is no compression, as WolfOSP has it; the HD texture packs need 2 (README-WolfOSP.txt 3.)." );
	}

	// memory (common.c, snd_mem.c)
	v = SetValue( "com_hunkMegs" );
	if ( v && IntOf( v ) >= 1024 ) {
		Cfg_SetTo( c, "com_hunkMegs", "256", "%s MB can't be had in one piece by the 32-bit game, which then stops at its start (common.c: \"Hunk data failed to allocate\"). 256 is WolfOSP's own.", v );
	} else if ( atWaitPhase ) {
		// (the notes: on the last)
	} else if ( v && IntOf( v ) > 512 ) {
		Cfg_Note( c, &c->cmd[FindSet( "com_hunkMegs" )->cmd], "More than the 32-bit game may get in one piece, with the HD texture packs above all; WolfOSP's own is 256." );
	} else if ( v && IntOf( v ) < 128 ) {
		Cfg_Note( c, &c->cmd[FindSet( "com_hunkMegs" )->cmd], "WolfOSP takes 128, its least (common.c Com_InitHunkMemory)." );
	}
	v = SetValue( "com_soundMegs" );
	if ( v && ( IntOf( v ) <= 0 || IntOf( v ) > 128 ) ) {
		Cfg_SetTo( c, "com_soundMegs", "32", "WolfOSP's own sound mixer (without OpenAL, s_useOpenAL 0) takes com_soundMegs times 1536 blocks of 2 KB (snd_mem.c), and with %s it writes outside its memory or can't get it, and the game crashes. 32 is WolfOSP's own.", v );
	}

	// downloads: a server's OSP and maps (cl_main.c, README-WolfOSP.txt 3.),
	// as the file ends: the game asks once it is up
	v = atWaitPhase ? NULL : SetValue( "cl_allowDownload" );
	if ( v && !( IntOf( v ) & 1 ) && iortcw ) {
		Cfg_Note( c, &c->cmd[FindSet( "cl_allowDownload" )->cmd], "Downloads are off: you can't join a server whose OSP or maps you don't have (cl_main.c: \"Downloads are off in your game\"). /cl_allowDownload 1 turns them on." );
	} else if ( v && !( IntOf( v ) & 1 ) ) {
		char nv[16];

		snprintf( nv, sizeof( nv ), "%d", IntOf( v ) | 1 );
		Cfg_SetTo( c, "cl_allowDownload", nv, "With downloads off you can't join a server whose OSP or maps you don't have: WolfOSP says \"Downloads are off in your game\" (cl_main.c), and RtCW 1.41's settings often have them off (README-WolfOSP.txt 3.)." );
	}

	// the HD sound pack without OpenAL (README-WolfOSP.txt 3.; sdl_snd.c: 44 is 44100 Hz)
	v = SetValue( "s_useOpenAL" );
	if ( hdsound && v && IntOf( v ) == 0 ) {
		const char *k = SetValue( "s_khz" );

		if ( !k || IntOf( k ) != 44 ) {
			Cfg_SetTo( c, "s_khz", "44", "The HD sound pack needs 44 kHz without OpenAL (s_useOpenAL 0), or its extra treble comes out wrong (README-WolfOSP.txt 3.)." );
		}
	}

}

// what is only told, of the values as they end up
static void Cfg_CheckNotes( cfg_t *c ) {
	const char *v;
	int i;

	// what the game doesn't write back (common.c Com_WriteConfiguration)
	{
		text_t lines = { 0 };
		int n = 0;

		for ( i = 0; i < c->ncmd; i++ ) {
			const char *w = c->cmd[i].tok[0];

			if ( !c->cmd[i].drop && !c->cmd[i].replace && ( StrCaseEq( w, "exec" ) || StrCaseEq( w, "execq" ) || StrCaseEq( w, "vstr" ) ||
				StrCaseEq( w, "wait" ) || StrCaseEq( w, "echo" ) || StrCaseEq( w, "toggle" ) ) ) {
				if ( n < 12 ) {
					T_Printf( &lines, "%s%d", n ? ", " : "", Cfg_LineOf( c, c->cmd[i].core0 ) + 1 );
				} else if ( n == 12 ) {
					T_Puts( &lines, ", ..." );
				}
				n++;
			}
		}
		if ( n ) {
			Cfg_Note( c, NULL, "line%s %s: WolfOSP writes this file anew when it quits, with your keys and settings only (common.c Com_WriteConfiguration), so such lines are gone after the first game. Put them in an autoexec.cfg in Documents\\WolfOSP\\osp, which runs after it (common.c Com_ExecuteCfg).",
				n == 1 ? "" : "s", lines.s );
		}
		T_Free( &lines );
	}

	v = SetValue( "com_maxfps" );
	if ( v ) {
		const ccmd_t *cmd = &c->cmd[FindSet( "com_maxfps" )->cmd];
		int fps = IntOf( v );

		if ( fps <= 0 ) {
			Cfg_Note( c, cmd, "WolfOSP draws up to 1000 frames a second with it (common.c Com_Frame); its own is 125 (common.c)." );
		} else if ( fps > 1000 ) {
			Cfg_Note( c, cmd, "No frame limit: WolfOSP draws as fast as it can (common.c Com_Frame); its own is 125 (common.c)." );
		} else if ( fps < 40 ) {
			Cfg_Note( c, cmd, "Fewer frames than the 40 updates a second WolfOSP servers send by default: you won't see each one. WolfOSP's own is 125 (common.c)." );
		}
	}
	v = SetValue( "cl_maxpackets" );
	if ( v && ( IntOf( v ) < 25 || IntOf( v ) > 125 ) ) {
		Cfg_Note( c, &c->cmd[FindSet( "cl_maxpackets" )->cmd], "WolfOSP sends 25 to 125 packets a second, so it takes %d (cl_input.c CL_ClampMaxPackets).", IntOf( v ) < 25 ? 25 : 125 );
	}
	v = SetValue( "cl_timenudge" );
	if ( v && ( FloatOf( v ) < -30 || FloatOf( v ) > 0 ) ) {
		Cfg_Note( c, &c->cmd[FindSet( "cl_timenudge" )->cmd], "WolfOSP uses -30 to 0, so it plays as %d (cl_cgame.c).", FloatOf( v ) < -30 ? -30 : 0 );
	}
	v = SetValue( "rate" );
	if ( v && IntOf( v ) < 25000 ) {
		Cfg_Note( c, &c->cmd[FindSet( "rate" )->cmd], "A low rate holds back what a fast server sends; WolfOSP's own is 90000 (cl_main.c). Below 25000 WolfOSP also turns voice chat off (cl_main.c)." );
	}
	v = SetValue( "snaps" );
	if ( v && IntOf( v ) < 20 ) {
		Cfg_Note( c, &c->cmd[FindSet( "snaps" )->cmd], "Fewer updates a second than a WolfOSP server sends by default; WolfOSP's own is 40 (cl_main.c)." );
	}

	// settings WolfOSP doesn't have (cvars-removed.txt)
	{
		text_t names = { 0 };
		int n = 0;

		for ( i = 0; i < numSets; i++ ) {
			if ( sets[i].cmd >= 0 && InList( removedCvars, numRemovedCvars, sets[i].name ) &&
			     Q_strnicmp( sets[i].name, "cg_", 3 ) && Q_strnicmp( sets[i].name, "ui_", 3 ) ) {
				T_Printf( &names, "%s%s", n++ ? ", " : "", sets[i].name );
			}
		}
		if ( n && !iortcw ) {
			Cfg_Note( c, NULL, "%s do%s nothing in WolfOSP: iortcw took %s out (cvars-removed.txt in the source; r_customaspect is r_customPixelAspect now, r_stereo r_stereoEnabled). They stay, and do no harm.",
				names.s, n == 1 ? "es" : "", n == 1 ? "it" : "them" );
		}
		T_Free( &names );
	}
}

// the file as it will be written: lines with CRLF, the commands changed.
// FROM goes through the file: a command taken out with its words over
// several lines (Cmd_CfgCheck) joins what is left of them into one line
// the flag a set command gives its cvar, which stays with it (cmd.c
// Cvar_Set_f: seta archive, sets server info, setu user info; a bare line
// none). A bare one written as a seta gives archive
static int VerbFlag( const ccmd_t *cmd ) {
	const char *w = cmd->tok[0];

	if ( !IsSetCommand( w ) ) {
		return cmd->replace && !Q_strnicmp( cmd->replace, "seta ", 5 ) ? 1 : 0;
	}
	// (Cvar_Set_f looks at its 4th letter as written: SETA runs, but gives
	// no flag)
	return w[3] == 'a' ? 1 : w[3] == 's' ? 2 : w[3] == 'u' ? 4 : 0;
}

// the line before which the settings this setup adds go: that of the wait
// that holds the rest of the file back until the game is up (Cfg_DelayCmd:
// too late for a latched setting such as r_ext_compressed_textures), back
// to where no command goes on from the line before (a /* comment over
// lines); c->nlines when there is none, at the end. Nothing before it in
// the file sets them (Cfg_SetTo)
static int Cfg_AddedAt( const cfg_t *c ) {
	int i = Cfg_DelayCmd( c ), line;

	if ( i < 0 ) {
		return c->nlines;
	}
	line = Cfg_LineOf( c, c->cmd[i].start );
	while ( line > 0 && c->endIn[line - 1] ) {
		line--;
	}
	return line;
}

// the settings added before the wait that holds the rest back (Cfg_AddedAt),
// or with END those added at the end (Cfg_SetTo)
static void Cfg_WriteAdded( text_t *out, const char *eol, int end ) {
	int i;

	for ( i = 0; i < numSets; i++ ) {
		if ( end ? sets[i].cmd == -3 : sets[i].cmd == -2 || sets[i].addAtWait ) {
			T_Printf( out, "seta %s \"%s\"%s", sets[i].name, end || sets[i].cmd == -2 ? sets[i].value : sets[i].atWaitValue, eol );
		}
	}
}

// a line's end in the copy: EOL, but as the file has it inside a command
// (a /* comment over lines), which Windows' line ends would make longer:
// past what WolfOSP reads of a command, its rest would run
static void Cfg_WriteEnd( const cfg_t *c, text_t *out, int line, int lend, int le, const char *eol ) {
	if ( c->endIn[line] && le > lend ) {
		T_Add( out, c->s + lend, le - lend );
	} else {
		T_Puts( out, eol );
	}
}

// the commands as WolfOSP runs them, each its words (length-prefixed)
typedef struct {
	char **cmd;
	int n, cap;
} wlist_t;

static void WList_Add( wlist_t *l, char **tok, int ntok ) {
	text_t t = { 0 };
	int k;

	for ( k = 0; k < ntok; k++ ) {
		T_Printf( &t, "%d:", (int)strlen( tok[k] ) );
		T_Puts( &t, tok[k] );
	}
	T_Reserve( &t, 0 );
	if ( l->n == l->cap ) {
		l->cap = l->cap ? l->cap * 2 : 256;
		l->cmd = realloc( l->cmd, l->cap * sizeof( *l->cmd ) );
		if ( !l->cmd ) {
			Die( "out of memory" );
		}
	}
	l->cmd[l->n++] = t.s;
}

static void WList_Free( wlist_t *l ) {
	int i;

	for ( i = 0; i < l->n; i++ ) {
		free( l->cmd[i] );
	}
	free( l->cmd );
	memset( l, 0, sizeof( *l ) );
}

// the commands WolfOSP makes of the text S (and in SHOWN, when not NULL,
// how the one numbered WHICH reads)
static void WList_OfText( wlist_t *l, const char *s, int len, int which, text_t *shown ) {
	cfg_t v;
	int unclosed, i;

	memset( &v, 0, sizeof( v ) );
	v.s = malloc( len + 1 );
	if ( !v.s ) {
		Die( "out of memory" );
	}
	memcpy( v.s, s, len );
	v.s[len] = 0;
	v.len = len;
	Cfg_FindLines( &v );
	Cfg_Split( &v, &unclosed );
	for ( i = 0; i < v.ncmd; i++ ) {
		if ( shown && l->n == which ) {
			ShowText( shown, v.s + v.cmd[i].core0, v.cmd[i].core1 - v.cmd[i].core0 );
		}
		WList_Add( l, v.cmd[i].tok, v.cmd[i].ntok );
	}
	Cfg_FreeCmds( &v );
	free( v.cuts );
	free( v.joined );
	free( v.endIn );
	free( v.lineStart );
	free( v.s );
}

// 0 when WolfOSP runs of the copy OUT what it should, word for word: the
// commands kept, the changed ones as changed, and the settings added; else
// 1, and in SHOWN the copy's first command that is not so (or its end)
static void WList_AddAdded( wlist_t *l, int end ) {
	int i;

	for ( i = 0; i < numSets; i++ ) {
		if ( end ? sets[i].cmd == -3 : sets[i].cmd == -2 || sets[i].addAtWait ) {
			char *tok[3];

			tok[0] = "seta";
			tok[1] = sets[i].name;
			tok[2] = end || sets[i].cmd == -2 ? sets[i].value : sets[i].atWaitValue;
			WList_Add( l, tok, 3 );
		}
	}
}

static int Cfg_Verify( const cfg_t *c, const text_t *out, text_t *shown ) {
	wlist_t want = { 0 }, got = { 0 };
	int i, differ, addedAt = Cfg_AddedAt( c ), added = 0;

	for ( i = 0; i < c->ncmd; i++ ) {
		const ccmd_t *cmd = &c->cmd[i];

		if ( !added && addedAt < c->nlines && cmd->start >= c->lineStart[addedAt] ) {
			WList_AddAdded( &want, 0 );
			added = 1;
		}
		if ( cmd->drop ) {
			continue;
		}
		if ( cmd->replace ) {
			WList_OfText( &want, cmd->replace, (int)strlen( cmd->replace ), -1, NULL );
		} else {
			WList_Add( &want, cmd->tok, cmd->ntok );
		}
	}
	if ( !added ) {
		WList_AddAdded( &want, 0 );
	}
	WList_AddAdded( &want, 1 );
	WList_OfText( &got, out->s ? out->s : "", (int)out->len, -1, NULL );
	for ( i = 0; i < want.n && i < got.n && !strcmp( want.cmd[i], got.cmd[i] ); i++ ) {
	}
	differ = i < want.n || i < got.n;
	if ( differ ) {
		wlist_t again = { 0 };

		if ( i < got.n ) {
			WList_OfText( &again, out->s, (int)out->len, i, shown );
		} else if ( shown ) {
			T_Puts( shown, "(its end: commands missing)" );
		}
		WList_Free( &again );
	}
	WList_Free( &want );
	WList_Free( &got );
	return differ;
}

static void Cfg_Write( cfg_t *c, text_t *out, int compact, const char *eol ) {
	int line, i, ci = 0, from = 0, edited = 0, hasCmd = 0, keep = 0, addedAt;
	text_t t = { 0 };

	if ( compact ) {
		// a setting set again later: only the last stays, with the set
		// that made the cvar when the last is a line without set (which
		// works only once it is made), the last of each other flag it had
		// (Cvar_Set_f adds it to the cvar's), and the one the game starts
		// with when the last is after a wait that holds it back (with the
		// set that made the cvar, when that one is a line without set)
		for ( i = 0; i < numSets; i++ ) {
			sets[i].verbs = sets[i].cmd >= 0 ? VerbFlag( &c->cmd[sets[i].cmd] ) : 0;
		}
		for ( i = c->ncmd - 1; i >= 0; i-- ) {
			ccmd_t *cmd = &c->cmd[i];
			const char *name;
			cset_t *s;
			int from, lost, flag;

			if ( cmd->drop || !( name = SettingOf( c, i, &from, &lost ) ) ) {
				continue;
			}
			s = FindSet( name );
			if ( !s || s->keepAll || s->cmd == i ) {
				continue;
			}
			if ( i == s->atWait && s->cmd > delayCmd ) {
				s->verbs |= VerbFlag( cmd );
				continue;	// what the game starts with (Cfg_DelayCmd)
			}
			if ( i == s->firstCmd && s->cmd > i && !IsSetCommand( c->cmd[s->cmd].tok[0] ) && !c->cmd[s->cmd].lost ) {
				continue;
			}
			if ( i == s->firstCmd && s->cmd > delayCmd && s->atWait > i && !IsSetCommand( c->cmd[s->atWait].tok[0] ) && !c->cmd[s->atWait].lost ) {
				continue;	// (and so the one kept for the start, above)
			}
			flag = VerbFlag( cmd );
			if ( flag && !( s->verbs & flag ) && s->cmd > i ) {
				s->verbs |= flag;
				continue;
			}
			cmd->drop = 2;	// (2: for the size, Cfg_ReportEntries)
		}
	}
	addedAt = Cfg_AddedAt( c );	// (after compact's choice: a wait is no setting)
	for ( line = 0; line < c->nlines; line++ ) {
		int ls = c->lineStart[line], le = line + 1 < c->nlines ? c->lineStart[line + 1] : c->len, lend = le;

		if ( line == addedAt ) {
			Cfg_WriteAdded( out, eol, 0 );
		}

		while ( lend > ls && ( c->s[lend - 1] == '\n' || c->s[lend - 1] == '\r' ) ) {
			lend--;
		}
		if ( from < ls ) {
			from = ls;
		}
		keep |= c->joined[line];
		// the commands whose words start in this line, changed or taken out
		for ( ; ci < c->ncmd && c->cmd[ci].core0 < lend; ci++ ) {
			ccmd_t *cmd = &c->cmd[ci];
			int before = cmd->core0 - cmd->start;	// spaces before its words (all that can be there: */ ends a command)
			// cut there: the character after it is one WolfOSP loses (the
			// quote closing a piece cut inside it, Cmd_CfgCheck), which goes
			// with it when it is taken out or changed
			int cut = cmd->end - cmd->start == CFG_MAX_CMD && cmd->end < c->len && c->s[cmd->end] != '\n' && c->s[cmd->end] != '\r';

			hasCmd = 1;
			if ( !cmd->drop && !cmd->replace && !cmd->unclosedQuote ) {
				continue;
			}
			edited = 1;
			if ( !cmd->drop && cmd->replace && from <= cmd->start &&
			     before + (int)strlen( cmd->replace ) + ( cmd->end - cmd->core1 ) > CFG_MAX_CMD ) {
				// changed, too long with them: without them
				T_Add( &t, c->s + from, cmd->start - from );
				before = 0;
			} else {
				T_Add( &t, c->s + from, cmd->core0 - from );
			}
			if ( cmd->drop && Cfg_LineOf( c, cmd->core1 - 1 ) != line ) {
				// its words over several lines: all of it, to the / of the
				// */ that ends it
				from = cmd->end < c->len ? cmd->end + 1 : c->len;
			} else if ( cmd->drop ) {
				// with the ; after it (a comment after it stays)
				from = cut || ( cmd->end < lend && c->s[cmd->end] == ';' ) ? cmd->end + 1 : cmd->core1;
			} else if ( cmd->replace && cut ) {
				// (what follows the lost character is a command of its own)
				T_Puts( &t, cmd->replace );
				from = cmd->end + 1;
				if ( from < lend && c->s[from] != ';' ) {
					T_Puts( &t, ";" );
				}
			} else if ( cmd->replace ) {
				T_Puts( &t, cmd->replace );
				from = cmd->core1;
				// with what follows its words (a comment) longer than
				// WolfOSP reads of a command, which it would cut and run the
				// rest of: a ; ends it, and the comment is one of its own
				// (no longer than it was; the change has its quotes in pairs)
				if ( before + (int)strlen( cmd->replace ) + ( cmd->end - cmd->core1 ) > CFG_MAX_CMD ) {
					T_Puts( &t, ";" );
				}
			} else {
				// a quote not closed: closed at the end of the line, as WolfOSP reads it
				T_Add( &t, c->s + cmd->core0, cmd->core1 - cmd->core0 );
				T_Puts( &t, "\"" );
				from = cmd->core1;
			}
		}
		if ( from >= le && line + 1 < c->nlines ) {
			continue;	// this line's end was in what was taken out
		}
		if ( from < lend ) {
			T_Add( &t, c->s + from, lend - from );
		}
		if ( edited ) {
			const char *p;
			int blank = 1;

			for ( p = t.s; p && *p; p++ ) {
				if ( !IsSpace( *p ) && *p != ';' ) {
					blank = 0;
				}
			}
			if ( !blank ) {
				T_Add( out, t.s, t.len );
				Cfg_WriteEnd( c, out, line, lend, le, eol );
			}
		} else if ( !( compact && !hasCmd && !keep ) && ( lend > ls || line + 1 < c->nlines ) ) {
			// (compact: no comment or empty line, but the lines of a /*
			// comment that holds a line's end, whose */ ends a command)
			T_Add( out, t.s ? t.s : "", t.len );
			Cfg_WriteEnd( c, out, line, lend, le, eol );
		}
		T_Free( &t );
		edited = hasCmd = keep = 0;
		from = le;
	}
	if ( addedAt == c->nlines ) {
		Cfg_WriteAdded( out, eol, 0 );
	}
	Cfg_WriteAdded( out, eol, 1 );
}

// a list, a name a line (# a comment); with MARK, those with that word
// after them go to *MARKED too
static char **LoadList( const char *path, int *count, const char *mark, char ***marked, int *numMarked ) {
	unsigned char *data;
	size_t len;
	char **list = NULL, *p, *line, *rest;
	int n = 0;

	if ( ReadAll( path, &data, &len, 4 << 20 ) ) {
		Die( "could not read %s", path );
	}
	for ( line = (char *)data; line && *line; line = p ) {
		char *e;

		p = strpbrk( line, "\r\n" );
		if ( p ) {
			*p++ = 0;
		}
		while ( *line == ' ' || *line == '\t' ) {
			line++;
		}
		for ( e = line; *e && !isspace( (unsigned char)*e ); e++ ) {
		}
		rest = *e ? e + 1 : e;
		*e = 0;
		while ( *rest == ' ' || *rest == '\t' ) {
			rest++;
		}
		for ( e = rest; *e && !isspace( (unsigned char)*e ); e++ ) {
		}
		*e = 0;
		if ( *line && *line != '#' ) {
			list = realloc( list, ( n + 1 ) * sizeof( *list ) );
			if ( !list ) {
				Die( "out of memory" );
			}
			list[n++] = Dup( line );
			if ( mark && !strcmp( rest, mark ) ) {
				*marked = realloc( *marked, ( *numMarked + 1 ) * sizeof( **marked ) );
				if ( !*marked ) {
					Die( "out of memory" );
				}
				( *marked )[( *numMarked )++] = Dup( line );
			}
		}
	}
	free( data );
	if ( n ) {
		qsort( list, n, sizeof( *list ), CompareNames );	// for InList
	}
	if ( mark && *numMarked ) {
		qsort( *marked, *numMarked, sizeof( **marked ), CompareNames );
	}
	*count = n;
	return list;
}

// UTF-16 to Windows-1252 (a config saved by Notepad as "Unicode"): the
// file as it was before, when its characters were one byte each, which is
// how WolfOSP reads and shows them (a character of UTF-8 would be 2 to 4).
// One Windows-1252 hasn't is a ?. Returns how many those are
static int FromUtf16( text_t *out, const unsigned char *d, size_t len, int bigEndian ) {
	// Windows-1252's 0x80 to 0x9f (0: none; Windows gives the 5 it lacks
	// as the same number, U+0081 ...)
	static const unsigned short cp1252[32] = {
		0x20ac, 0x0081, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008d, 0x017d, 0x008f,
		0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x009d, 0x017e, 0x0178
	};
	size_t i;
	int k, lost = 0;

	for ( i = 0; i + 1 < len; i += 2 ) {
		unsigned u = bigEndian ? ( d[i] << 8 ) | d[i + 1] : d[i] | ( d[i + 1] << 8 );
		char b = '?';

		if ( u >= 0xd800 && u < 0xdc00 && i + 3 < len ) {
			unsigned lo = bigEndian ? ( d[i + 2] << 8 ) | d[i + 3] : d[i + 2] | ( d[i + 3] << 8 );

			if ( lo >= 0xdc00 && lo < 0xe000 ) {
				i += 2;	// (one character, beyond what 1252 has)
			}
		}
		if ( u < 0x80 || ( u >= 0xa0 && u < 0x100 ) ) {
			b = (char)u;
		} else {
			for ( k = 0; k < 32; k++ ) {
				if ( cp1252[k] == u ) {
					b = (char)( 0x80 + k );
					break;
				}
			}
		}
		lost += b == '?' && u != '?';
		T_Add( out, &b, 1 );
	}
	return lost;
}

static const char *UnicodeLost( int n ) {
	static char buf[128];

	if ( !n ) {
		return "";
	}
	snprintf( buf, sizeof( buf ), "; %d character%s it hasn't %s a ?", n, n == 1 ? "" : "s", n == 1 ? "is" : "are" );
	return buf;
}

// UTF-16 text without a byte order mark (little- or big-endian): its first
// characters (up to 512) are nearly all from ASCII and Latin-1, a zero byte
// and one that isn't, in that order
static int LooksUtf16( const unsigned char *d, size_t len, int bigEndian ) {
	size_t i, units = 0, plain = 0;

	if ( len < 4 || ( len & 1 ) ) {
		return 0;
	}
	for ( i = 0; i + 1 < len && units < 512; i += 2, units++ ) {
		unsigned char hi = bigEndian ? d[i] : d[i + 1], lo = bigEndian ? d[i + 1] : d[i];

		plain += hi == 0 && lo != 0;
	}
	return plain * 10 >= units * 9;
}

static int Cmd_CfgCheck( int argc, char **argv ) {
	const char *in = argv[0], *outPath = argv[1], *reportPath = argv[2];
	int compress = 0, hdsound = 0, i, unclosed, binary = 0, crOnly = 0, lf = 0, crlf = 0, ret, read;
	unsigned char *data;
	size_t len, ran;	// ran: what WolfOSP reads of it (up to a zero byte)
	text_t txt = { 0 }, out = { 0 };
	cfg_t c;
	const char *ruleFiles[16];
	int numRuleFiles = 0;

	for ( i = 3; i < argc; i++ ) {
		if ( !strcmp( argv[i], "--compress" ) ) {
			compress = 1;
		} else if ( !strcmp( argv[i], "--hdsound" ) ) {
			hdsound = 1;
		} else if ( !strcmp( argv[i], "--rules" ) && i + 1 < argc && numRuleFiles < (int)ARRAY_LEN( ruleFiles ) ) {
			ruleFiles[numRuleFiles++] = argv[++i];
			LoadRules( argv[i] );
		} else if ( !strcmp( argv[i], "--cvars" ) && i + 1 < argc ) {
			engineCvars = LoadList( argv[++i], &numEngineCvars, "latched", &latchedCvars, &numLatchedCvars );
		} else if ( !strcmp( argv[i], "--removed" ) && i + 1 < argc ) {
			removedCvars = LoadList( argv[++i], &numRemovedCvars, NULL, NULL, NULL );
		} else {
			return Usage();
		}
	}

	ret = ReadAll( in, &data, &len, CFG_MAX_FILE );
	if ( ret == -2 ) {
		Report( "%s is more than %d MB: not a config.\n", BaseName( in ), CFG_MAX_FILE >> 20 );
		WriteReport( reportPath );
		return 2;
	}
	if ( ret ) {
		Report( "%s can't be read.\n", in );
		WriteReport( reportPath );
		return 2;
	}

	ran = memchr( data, 0, len ) ? (size_t)( (unsigned char *)memchr( data, 0, len ) - data ) : len;
	// the text, as plain bytes
	if ( len >= 2 && ( ( data[0] == 0xff && data[1] == 0xfe ) || ( data[0] == 0xfe && data[1] == 0xff ) ) ) {
		int lost = FromUtf16( &txt, data + 2, len - 2, data[0] == 0xfe );

		File_Entry( 0, 0, "The file is UTF-16 (\"Unicode\") text, of which WolfOSP reads nothing (it stops at its first zero byte, cmd.c Cbuf_InsertText): the copy is plain text (Windows-1252, a byte for each character, as WolfOSP shows them)%s.", UnicodeLost( lost ) );
	} else if ( LooksUtf16( data, len, 0 ) || LooksUtf16( data, len, 1 ) ) {
		int lost = FromUtf16( &txt, data, len, LooksUtf16( data, len, 1 ) );

		File_Entry( 0, 0, "The file is UTF-16 (\"Unicode\") text without the mark that says so, of which WolfOSP reads nothing (it stops at its first zero byte, cmd.c Cbuf_InsertText): the copy is plain text (Windows-1252, a byte for each character, as WolfOSP shows them)%s.", UnicodeLost( lost ) );
	} else if ( len >= 3 && data[0] == 0xef && data[1] == 0xbb && data[2] == 0xbf ) {
		T_Add( &txt, (const char *)data + 3, len - 3 );
	} else {
		T_Add( &txt, (const char *)data, len );
	}
	free( data );
	T_Reserve( &txt, 0 );
	{
		size_t end = txt.len;

		while ( end > 0 && txt.s[end - 1] == 0 ) {
			end--;
		}
		if ( end == 0 && txt.len ) {
			Report( "%s holds only zero bytes: it is damaged (a game or computer that stopped while writing it leaves such a file). It is not used.\n", BaseName( in ) );
			WriteReport( reportPath );
			return 2;
		}
		if ( end < txt.len ) {
			File_Entry( 0, 0, "%d zero bytes at its end taken out: a game or computer that stopped while writing the file leaves them.", (int)( txt.len - end ) );
			txt.len = end;
			txt.s[end] = 0;
		}
	}
	if ( !txt.len ) {
		Report( "%s is empty. It is not used.\n", BaseName( in ) );
		WriteReport( reportPath );
		return 2;
	}
	// (up to a zero byte: what WolfOSP reads of it, taken in below)
	read = memchr( txt.s, 0, txt.len ) ? (int)( (char *)memchr( txt.s, 0, txt.len ) - txt.s ) : (int)txt.len;
	for ( i = 0; i < read; i++ ) {
		unsigned char b = (unsigned char)txt.s[i];

		if ( b < ' ' && b != '\t' && b != '\n' && b != '\r' ) {
			binary++;
		}
		if ( b == '\r' ) {
			if ( i + 1 < (int)txt.len && txt.s[i + 1] == '\n' ) {
				crlf++;
			} else {
				crOnly++;
			}
		} else if ( b == '\n' && ( i == 0 || txt.s[i - 1] != '\r' ) ) {
			lf++;
		}
	}
	if ( !read ) {
		Report( "%s starts with a zero byte, where WolfOSP stops reading a config (cmd.c Cbuf_InsertText): it reads nothing of it. It is not used.\n", BaseName( in ) );
		WriteReport( reportPath );
		return 2;
	}
	// (more than 16 control characters and 1%; before a zero byte, as in
	// any binary file, more than 5%)
	if ( ( binary > 16 && binary * 100 > read ) || ( read < (int)txt.len && binary * 20 > read ) ) {
		Report( "%s holds binary data (%d bytes that aren't text): it is not a config, or a damaged one. It is not used.\n", BaseName( in ), binary );
		WriteReport( reportPath );
		return 2;
	}
	if ( binary || read < (int)txt.len ) {
		// as WolfOSP reads it: up to the first zero byte (Cbuf_InsertText
		// takes the text as a C string). Other control characters stay: they
		// are spaces between words (Cmd_TokenizeString2: all up to ' ' is),
		// and kept as they are inside quotes
		int controls = 0, line = 1;

		for ( i = 0; i < (int)txt.len; i++ ) {
			unsigned char b = (unsigned char)txt.s[i];

			if ( b == 0 ) {
				File_Entry( line, 0, "a zero byte, where WolfOSP stops reading a config (cmd.c Cbuf_InsertText): what follows it (%d bytes), which it never read, is left out.",
					(int)txt.len - i - 1 );
				txt.len = (size_t)i;
				break;
			}
			if ( b == '\n' || ( b == '\r' && txt.s[i + 1] != '\n' ) ) {
				line++;
			} else if ( b < ' ' && b != '\t' && b != '\r' ) {
				controls++;
			}
		}
		txt.s[txt.len] = 0;
		if ( controls ) {
			File_Entry( 0, 1, "%d control character(s) in it, which stay: WolfOSP reads them as spaces between words, and as they are inside quotes (cmd.c Cmd_TokenizeString).", controls );
		}
	}
	if ( crOnly && !lf && !crlf ) {
		File_Entry( 0, 1, "Its lines end in CR only (an old Mac file): WolfOSP reads them so too (cmd.c); the copy has Windows' line ends." );
	}

	memset( &c, 0, sizeof( c ) );
	c.s = txt.s;
	c.len = (int)txt.len;
	Cfg_FindLines( &c );
	Cfg_Split( &c, &unclosed );
	while ( c.starQuote >= 0 ) {
		// a quote in a /* comment: Cbuf_Execute counts it, and doesn't see
		// the comment's */ after an odd number of them, so the lines after
		// it went into the same command; Cmd_TokenizeString2 skips the
		// comment to its */ and makes words of them. A quote in a comment
		// is no use: it becomes a '
		int at = c.starQuote, end = (int)( strstr( c.s + at + 1, "*/" ) - c.s ), j, quotes = 0;

		for ( j = at + 2; j < end; j++ ) {
			if ( c.s[j] == '"' ) {
				c.s[j] = '\'';
				quotes++;
			}
		}
		File_Entry( Cfg_LineOf( &c, at ) + 1, 0, "a /* comment with %d quote%s (\") in it: as WolfOSP splits the config into commands it counts %s, doesn't see the comment's */, and takes the lines after it into the same command (cmd.c Cbuf_Execute). %s ' now, so the comment ends at its */.",
			quotes, quotes == 1 ? "" : "s", quotes == 1 ? "it" : "them", quotes == 1 ? "It is a" : "They are" );
		Cfg_Split( &c, &unclosed );
	}
	while ( unclosed >= 0 ) {
		// what follows an unclosed /* is the player's too: the /* becomes //
		// (each one: a later one is open once this one is gone)
		int line = Cfg_LineOf( &c, unclosed ), lines = c.nlines;

		if ( lines > 1 && c.lineStart[lines - 1] == c.len ) {
			lines--;	// the file ends with a line end: no line after it
		}
		c.s[unclosed + 1] = '/';
		if ( c.len - c.starCmdStart > CFG_MAX_CMD ) {
			// (its command cut: the rest runs in pieces, read without the comment)
			File_Entry( line + 1, 0, "a /* comment that is never closed: WolfOSP read the lines after it (%d) as part of its command, which it cuts every 1023 characters (cmd.c Cbuf_Execute, MAX_CMD_LINE), so it ran them as commands in pieces of 1023 characters. It is a // comment now, so they are read line by line.",
				lines - line - 1 );
		} else {
			File_Entry( line + 1, 0, "a /* comment that is never closed: WolfOSP took every line after it for the comment (cmd.c Cbuf_Execute), %d of them. It is a // comment now, so they are read.",
				lines - line - 1 );
		}
		Cfg_Split( &c, &unclosed );
	}
	if ( c.ncuts ) {
		// a command (or comment) longer than the engine reads: written as
		// the commands it made of it, the first 1023 characters' and those
		// of what follows them, up to where its reading goes on as usual
		// (no comment or quote is open there). They run as they ran, and
		// get the checks below. Its line ends stay, so lines keep their
		// numbers
		text_t kept = { 0 };
		int k, j, from = 0;

		for ( k = 0; k < c.ncuts; k++ ) {
			int a = c.cuts[k].start, b = c.cuts[k].resume, made = 0, lost = 0;
			text_t shown = { 0 }, line = { 0 }, shownLine = { 0 };

			for ( j = 0; j < c.ncmd && ran <= CFG_MAX_EXEC; j++ ) {
				text_t one = { 0 };

				if ( c.cmd[j].start < a || c.cmd[j].start >= b ) {
					continue;
				}
				if ( !RebuildCommand( &one, &c.cmd[j] ) ) {
					lost++;
				} else {
					if ( made++ ) {
						T_Puts( &line, ";" );
					}
					T_Add( &line, one.s, one.len );
				}
				T_Free( &one );
			}
			if ( made && b < c.len && c.s[b] != '\n' && c.s[b] != '\r' ) {
				T_Puts( &line, ";" );	// the text after it stays a command of its own
			}
			if ( !lost && (int)line.len == b - a && !memcmp( line.s, c.s + a, b - a ) ) {
				// written so already (1023 characters and the quote that
				// closes them, which WolfOSP loses): nothing to change
				T_Free( &line );
				continue;
			}
			ShowText( &shown, c.s + a, b - a );
			ShowText( &shownLine, line.s ? line.s : "", (int)line.len );
			// (in a file WolfOSP never ran, too big, there is nothing to
			// keep: what the player wrote is taken out)
			File_Entry( Cfg_LineOf( &c, a ) + 1, 0, "%s\n  -> %s\n  Longer than the %d characters WolfOSP reads at once (cmd.c Cbuf_Execute, MAX_CMD_LINE): it cuts it there, and runs what follows its %dth character as commands of their own. %s%s",
				shown.s, made ? shownLine.s : "taken out", CFG_MAX_CMD, CFG_MAX_CMD + 1,
				ran > CFG_MAX_EXEC ? "WolfOSP never ran the file (too big), so it is taken out." :
				made ? "Written as the commands WolfOSP made of it, which run as they ran." : "WolfOSP made no command of it.",
				lost ? " One or more of them couldn't be written so (longer than WolfOSP reads, or with a line end in a word) and are taken out." : "" );
			T_Free( &shown );
			T_Free( &shownLine );
			T_Add( &kept, c.s + from, a - from );
			if ( line.len ) {
				T_Add( &kept, line.s, line.len );
			}
			T_Free( &line );
			for ( j = a; j < b; j++ ) {
				if ( c.s[j] == '\n' || c.s[j] == '\r' ) {
					T_Add( &kept, c.s + j, 1 );
				}
			}
			from = b;
		}
		T_Add( &kept, c.s + from, c.len - from );
		T_Reserve( &kept, 0 );
		kept.s[kept.len] = 0;
		T_Free( &txt );
		txt = kept;
		c.s = txt.s;
		c.len = (int)txt.len;
		Cfg_FindLines( &c );
		Cfg_Split( &c, &unclosed );
	}
	for ( i = 0; i < c.ncmd; i++ ) {
		ccmd_t *cmd = &c.cmd[i];

		if ( Cfg_LineOf( &c, cmd->core1 - 1 ) != Cfg_LineOf( &c, cmd->core0 ) ) {
			// only a quote inside a /* comment does that: the comment's */
			// is not seen in the quote, and the word goes on into the next
			// line, line end and all
			Cfg_Change( &c, cmd, NULL, "Its words run on into the next line (a quote inside a /* comment hides the */): WolfOSP reads one word with a line end in it, which a copy with Windows' line ends can't keep." );
			cmd->drop = 1;
		} else if ( cmd->unclosedQuote && ( cmd->end - cmd->start ) + 1 > CFG_MAX_CMD ) {
			// closed, it would be longer than WolfOSP reads of a command
			// (the quote the character it loses): left as it is, the same
			cmd->unclosedQuote = 0;
		} else if ( cmd->unclosedQuote ) {
			Cfg_Change( &c, cmd, NULL, "A quote that isn't closed: closed at the end of the line, where WolfOSP ends it too (cmd.c Cmd_TokenizeString)." );
		}
	}
	Cfg_CollectSets( &c );
	if ( numSets > CFG_MAX_CVARS ) {
		Report( "%s sets %d settings: far more than a player's config has (about 600), and WolfOSP stops when it has over %d (cvar.c MAX_CVARS). It is not used.\n", BaseName( in ), numSets, 2048 );
		WriteReport( reportPath );
		return 2;
	}
	Cfg_CheckEngine( &c, compress, hdsound );
	Cfg_CheckRules( &c );
	if ( delayCmd >= 0 ) {
		// what the game starts with: the settings as they are at the wait
		// that holds the rest back (Cfg_DelayCmd), which its hunk, sound and
		// renderer take, and keep all the first game when latched
		atWaitPhase = 1;
		Cfg_CheckSettings( &c, compress, hdsound );
		Cfg_CheckRules( &c );
		atWaitPhase = 0;
	}
	Cfg_CheckNotes( &c );

	// with Windows line ends; when that is over what WolfOSP runs, or it
	// would read some of it otherwise (Cfg_Verify), with Unix ones (which
	// it reads as well), then without comments and settings set twice, in
	// Windows' and then Unix line ends
	{
		static const struct { int compact; const char *eol; } ways[] = { { 0, "\r\n" }, { 0, "\n" }, { 1, "\r\n" }, { 1, "\n" } };
		int w, why[ARRAY_LEN( ways )] = { 0 }, otherwise = 0;	// 1 too big, 2 read otherwise
		text_t shown = { 0 };

		for ( w = 0; w < (int)ARRAY_LEN( ways ); w++ ) {
			T_Free( &out );
			Cfg_Write( &c, &out, ways[w].compact, ways[w].eol );
			if ( out.len > CFG_MAX_EXEC ) {
				why[w] = 1;
				continue;
			}
			if ( Cfg_Verify( &c, &out, shown.len ? NULL : &shown ) ) {
				why[w] = 2;
				otherwise = 1;
				continue;
			}
			break;
		}
		if ( w == (int)ARRAY_LEN( ways ) && otherwise ) {
			// (what this setup writes must run as it says: never so far)
			Report( "This setup couldn't write a copy of %s that WolfOSP runs as this report says: in it WolfOSP would run \"%s\" otherwise. It is not used.\n",
				BaseName( in ), shown.s ? shown.s : "" );
			WriteReport( reportPath );
			return 2;
		}
		T_Free( &shown );
		if ( w == (int)ARRAY_LEN( ways ) ) {
			Report( "%s is %d KB even without its comments and settings set twice: WolfOSP runs no config over %d KB (cmd.c MAX_CMD_BUFFER). It is not used.\n",
				BaseName( in ), (int)( ( out.len + 1023 ) >> 10 ), (int)( ( CFG_MAX_EXEC + 1 ) >> 10 ) );
			WriteReport( reportPath );
			return 2;
		}
		if ( ran > CFG_MAX_EXEC && ways[w].compact ) {
			File_Entry( 0, 0, "The file is %d KB, over the %d KB WolfOSP runs of a config (cmd.c MAX_CMD_BUFFER): it ran none of it. Its comments, empty lines and settings set twice are taken out.",
				(int)( ( ran + 1023 ) >> 10 ), (int)( ( CFG_MAX_EXEC + 1 ) >> 10 ) );
		} else if ( ran > CFG_MAX_EXEC ) {
			// smaller without what was taken out (a byte order mark, zero
			// bytes, over-long lines): the copy runs, the file never did
			File_Entry( 0, 0, "The file is %d KB, over the %d KB WolfOSP runs of a config (cmd.c MAX_CMD_BUFFER): it ran none of it. The copy is %d KB, so WolfOSP runs it, with the changes listed here.",
				(int)( ( ran + 1023 ) >> 10 ), (int)( ( CFG_MAX_EXEC + 1 ) >> 10 ), (int)( ( out.len + 1023 ) >> 10 ) );
		} else if ( ways[w].compact && why[0] == 1 && why[1] == 1 ) {
			File_Entry( 0, 0, "With its changes and Windows line ends the copy would be over the %d KB WolfOSP runs of a config (cmd.c MAX_CMD_BUFFER), and it would run none of it: its comments, empty lines and settings set twice are taken out.",
				(int)( ( CFG_MAX_EXEC + 1 ) >> 10 ) );
		} else if ( ways[w].compact ) {
			File_Entry( 0, 0, "Written with its comments, WolfOSP would run some of its commands otherwise (or the copy would be over the %d KB it runs of a config): its comments, empty lines and settings set twice are taken out.",
				(int)( ( CFG_MAX_EXEC + 1 ) >> 10 ) );
		}
		if ( !strcmp( ways[w].eol, "\n" ) ) {
			File_Entry( 0, 0, "%s line ends (CR LF) %s: its lines end in LF alone, as on Linux, which WolfOSP reads as well.",
				ways[w].compact ? "Even so, with Windows'" : "With Windows'",
				why[w - 1] == 2 ? "WolfOSP would run some of its commands otherwise" :
				Fmt( "the copy would be over the %d KB WolfOSP runs of a config", (int)( ( CFG_MAX_EXEC + 1 ) >> 10 ) ) );
		}
	}
	if ( WriteAll( outPath, out.s ? out.s : "", out.len ) ) {
		Die( "could not write %s", outPath );
	}

	{
		int binds = 0;

		for ( i = 0; i < c.ncmd; i++ ) {
			if ( StrCaseEq( c.cmd[i].tok[0], "bind" ) && !c.cmd[i].drop ) {
				binds++;
			}
		}
		Report( "%s: %d keys bound, %d settings.\n", BaseName( in ), binds, numSets );
		for ( i = 0; i < numRuleFiles; i++ ) {
			Report( "%s%s", i == 0 ? "Checked against the cvar rules of " : i == numRuleFiles - 1 ? " and " : ", ", BaseName( ruleFiles[i] ) );
		}
		if ( numRuleFiles ) {
			Report( " (OSP's sample server configs).\n" );
		}
	}
	if ( numEntries ) {
		qsort( entries, numEntries, sizeof( *entries ), EntryCompare );
	}
	if ( numChanges ) {
		Report( "\nCHANGED\n" );
		Cfg_ReportEntries( &c, 0 );
	} else {
		Report( "\nNothing needed changing.\n" );
	}
	if ( numEntries > numChanges ) {
		Report( "\nTOLD, NOT CHANGED\n" );
		Cfg_ReportEntries( &c, 1 );
	}
	WriteReport( reportPath );
	return numChanges ? 1 : 0;
}

/*
==============================================================================

main

==============================================================================
*/

static int Usage( void ) {
	Say( "usage:\n"
		"  wolfosp-setup-helper retail REPORT DIR\n"
		"  wolfosp-setup-helper retail-copy DIR MAIN LIST\n"
		"  wolfosp-setup-helper cfgcheck IN OUT REPORT [--compress] [--hdsound] [--rules SERVER.cfg]... [--cvars LIST] [--removed LIST]\n"
		"  wolfosp-setup-helper probe REPORT URL...\n"
		"  wolfosp-setup-helper fetch URL PAKKEY DEST\n"
		"  wolfosp-setup-helper verify PK3 PAKKEY\n" );
	return HELPER_FAILED;
}

static int Main( int argc, char **argv ) {
	if ( argc >= 2 ) {
		const char *cmd = argv[1];

		if ( !strcmp( cmd, "retail" ) && argc == 4 ) {
			return Cmd_Retail( argv[2], argv[3] );
		}
		if ( !strcmp( cmd, "retail-copy" ) && argc == 5 ) {
			return Cmd_RetailCopy( argv[2], argv[3], argv[4] );
		}
		if ( !strcmp( cmd, "cfgcheck" ) && argc >= 5 ) {
			return Cmd_CfgCheck( argc - 2, argv + 2 );
		}
		if ( !strcmp( cmd, "probe" ) && argc >= 4 ) {
			return Cmd_Probe( argv[2], argc - 3, argv + 3 );
		}
		if ( !strcmp( cmd, "fetch" ) && argc == 5 ) {
			return Cmd_Fetch( argv[2], argv[3], argv[4] );
		}
		if ( !strcmp( cmd, "verify" ) && argc == 4 ) {
			return Cmd_Verify( argv[2], argv[3] );
		}
	}
	return Usage();
}

#ifdef _WIN32
int wmain( int argc, wchar_t **wargv ) {
	char **argv = malloc( ( argc + 1 ) * sizeof( *argv ) );
	int i;

	if ( !argv ) {
		return HELPER_FAILED;
	}
	for ( i = 0; i < argc; i++ ) {
		argv[i] = Narrow( wargv[i] );
	}
	argv[argc] = NULL;
	return Main( argc, argv );
}
#else
int main( int argc, char **argv ) {
	return Main( argc, argv );
}
#endif
