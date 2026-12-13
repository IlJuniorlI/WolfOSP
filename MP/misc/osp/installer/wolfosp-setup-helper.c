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
    cfgcheck IN OUT REPORT [--compress] [--hdsound] [--removed LIST]
        Checks a player's config (wolfconfig_mp.cfg) for WolfOSP, line by
        line, and writes it to OUT: a setting WolfOSP doesn't take is set to
        WolfOSP's own, the network settings become WolfOSP's own (snaps 40,
        cl_maxpackets 125, rate 90000, cl_timenudge 0) and com_maxfps below
        125 is 125; wait, toggle, reset, unset, quit, the restarts and lines
        longer than WolfOSP reads are taken out. The binds and other
        settings stay. REPORT says what was changed and why, and what only
        needs telling. --compress also turns texture compression on
        (r_ext_compressed_textures 2, which the HD texture packs need);
        --hdsound sets what the HD sound pack needs without OpenAL.
        --removed: cvars-removed.txt. Exit status: 0 nothing changed (OUT
        is IN with CRLF line ends), 1 changed (LF line ends when CRLF would
        make OUT more than WolfOSP runs of a config), 2 not a config WolfOSP
        can use (over 128 KB, binary, empty; OUT not written).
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

cfgcheck: a player's config, line by line

Each line on its own: its commands, split at a ; outside quotes, up to a
// outside quotes (a comment, which stays). A setting (set, seta, sets,
setu, or a bare "name value"), its value in quotes or not, of one of the
cvars Cfg_Fix knows, whose value WolfOSP doesn't take, is set to WolfOSP's
own; the network settings become WolfOSP's own. wait, toggle, reset,
unset, quit and the restarts are taken out, and so is a line longer than
WolfOSP reads of a command. Everything else, the binds first, stays as it
is.

==============================================================================
*/

#define CFG_MAX_FILE	( 16 << 20 )	// larger is no config
#define CFG_MAX_EXEC	131071		// MAX_CMD_BUFFER (cmd.c, 131072) less the \n Cbuf_InsertText adds: a larger file runs not at all
#define CFG_MAX_LINE	1023		// MAX_CMD_LINE - 1 (cmd.c): a longer command is cut there
#define CFG_MAX_VALUE	255		// MAX_CVAR_VALUE_STRING - 1 (q_shared.h)
#define LINE_END	0x7fffffff	// (the report: added at the end)

// a command of a line: [start, end) in it, without the spaces around it;
// next: where the line's next command starts (after its ;)
typedef struct {
	int line, start, end, next;
	char *first;	// its first word
	char *verb;	// set, seta, sets or setu as written; NULL for a bare "name value"
	char *name;	// the cvar it sets (NULL: no setting)
	char *value;	// its value, without quotes
	char *fixed;	// the value it is set to (NULL: as it is)
	int drop;	// taken out
} ccmd_t;

// what the report says: a change or a note, about a line (0: the file)
typedef struct {
	int line, note, order;
	char *added;	// a setting added at the end
	char *text;
} centry_t;

static char **cfgLines;	// the file's lines, without their ends
static char **newLines;	// as the copy has them (NULL: taken out)
static char *longLine;	// per line: longer than WolfOSP reads, taken out
static int numLines;
static ccmd_t *cmds;
static int numCmds;
static centry_t *entries;
static int numEntries, numChanges;
static int iortcw;		// written by iortcw or WolfOSP (it sets cl_renderer)
static char **removedCvars;
static int numRemovedCvars;

static int IsSpace( char c ) {
	return c == ' ' || c == '\t' || ( c > 0 && c < ' ' && c != '\n' && c != '\r' );
}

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

static char *Fmt( const char *fmt, ... ) {
	va_list ap;
	text_t t = { 0 };
	char buf[4096];

	va_start( ap, fmt );
	vsnprintf( buf, sizeof( buf ), fmt, ap );
	va_end( ap );
	T_Puts( &t, buf );
	return t.s;
}

static char *DupN( const char *s, int n ) {
	char *d = malloc( n + 1 );

	if ( !d ) {
		Die( "out of memory" );
	}
	memcpy( d, s, n );
	d[n] = 0;
	return d;
}

static int CompareNames( const void *a, const void *b ) {
	const char *x = *(const char *const *)a, *y = *(const char *const *)b;

	for ( ; *x && tolower( (unsigned char)*x ) == tolower( (unsigned char)*y ); x++, y++ ) {
	}
	return tolower( (unsigned char)*x ) - tolower( (unsigned char)*y );
}

static int InList( char **list, int n, const char *name ) {
	return n && bsearch( &name, list, n, sizeof( *list ), CompareNames ) != NULL;
}

// a list, a name a line (# a comment)
static char **LoadList( const char *path, int *count ) {
	unsigned char *data;
	size_t len;
	char **list = NULL, *p, *line;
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
		*e = 0;
		if ( *line && *line != '#' ) {
			list = realloc( list, ( n + 1 ) * sizeof( *list ) );
			if ( !list ) {
				Die( "out of memory" );
			}
			list[n++] = Dup( line );
		}
	}
	free( data );
	if ( n ) {
		qsort( list, n, sizeof( *list ), CompareNames );	// for InList
	}
	*count = n;
	return list;
}

// a cvar of OSP's game modules (cg_main.c, ui_main.c, g_main.c
// cvarTable): cg_, ui_, g_, mp_, server1-16 and a few more. A value longer
// than they hold ends every game with an error (cvar.c Cvar_Update)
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

static void AddEntryV( int line, int note, const char *added, const char *fmt, va_list ap ) {
	char buf[4096];
	centry_t *e;

	vsnprintf( buf, sizeof( buf ), fmt, ap );
	entries = realloc( entries, ( numEntries + 1 ) * sizeof( *entries ) );
	if ( !entries ) {
		Die( "out of memory" );
	}
	e = &entries[numEntries];
	e->line = line;
	e->note = note;
	e->order = numEntries++;
	e->added = added ? Dup( added ) : NULL;
	e->text = Dup( buf );
	numChanges += !note;
}

// a change (NOTE 0) or a note about line LINE (1 on; 0 the file as a whole)
static void Entry( int line, int note, const char *fmt, ... ) {
	va_list ap;

	va_start( ap, fmt );
	AddEntryV( line, note, NULL, fmt, ap );
	va_end( ap );
}

static int EntryCompare( const void *a, const void *b ) {
	const centry_t *x = a, *y = b;

	if ( x->line != y->line ) {
		return x->line < y->line ? -1 : 1;
	}
	return x->order - y->order;
}

// text as the report shows it: short, in ASCII
static void ShowText( text_t *t, const char *s ) {
	int i;

	for ( i = 0; s[i] && i < 100; i++ ) {
		char ch = s[i];

		if ( (unsigned char)ch < ' ' || (unsigned char)ch > '~' ) {
			ch = '?';
		}
		T_Add( t, &ch, 1 );
	}
	if ( s[i] ) {
		T_Puts( t, "..." );
	}
}

static void Cfg_ReportEntries( int note ) {
	text_t t = { 0 };
	int i, j;

	for ( i = 0; i < numEntries; i = j ) {
		const centry_t *e = &entries[i];

		for ( j = i + 1; j < numEntries && entries[j].line == e->line && e->line > 0 && e->line != LINE_END; j++ ) {
		}
		if ( e->note != note ) {
			// (a line's changes and notes: those of this part only)
			int k;

			for ( k = i; k < j && entries[k].note != note; k++ ) {
			}
			if ( k == j ) {
				continue;
			}
		}
		if ( e->line == LINE_END ) {
			if ( e->note == note ) {
				T_Printf( &t, "\nadded: %s\n  %s\n", e->added, e->text );
			}
		} else if ( e->line <= 0 ) {
			if ( e->note == note ) {
				T_Printf( &t, "\n%s\n", e->text );
			}
		} else {
			int k;

			T_Printf( &t, "\nline %d: ", e->line );
			ShowText( &t, cfgLines[e->line - 1] );
			if ( !note ) {
				T_Puts( &t, "\n  -> " );
				if ( newLines[e->line - 1] ) {
					ShowText( &t, newLines[e->line - 1] );
				} else {
					T_Puts( &t, "taken out" );
				}
			}
			for ( k = i; k < j; k++ ) {
				if ( entries[k].note == note ) {
					T_Printf( &t, "\n  %s", entries[k].text );
				}
			}
			T_Puts( &t, "\n" );
		}
	}
	if ( t.len ) {
		T_Puts( &report, t.s );
	}
	T_Free( &t );
}

// a word at *P (before END): in quotes (to the next quote, or END) or to
// a space; NULL at END
static char *Cfg_Word( const char *s, int *p, int end ) {
	int a;

	while ( *p < end && IsSpace( s[*p] ) ) {
		( *p )++;
	}
	if ( *p >= end ) {
		return NULL;
	}
	if ( s[*p] == '"' ) {
		a = ++( *p );
		while ( *p < end && s[*p] != '"' ) {
			( *p )++;
		}
		return DupN( s + a, ( *p )++ - a );
	}
	a = *p;
	while ( *p < end && !IsSpace( s[*p] ) ) {
		( *p )++;
	}
	return DupN( s + a, *p - a );
}

static int IsSetVerb( const char *w ) {
	return StrCaseEq( w, "set" ) || StrCaseEq( w, "seta" ) || StrCaseEq( w, "sets" ) || StrCaseEq( w, "setu" );
}

static void Cfg_AddCmd( int line, int start, int end, int next ) {
	const char *s = cfgLines[line];
	ccmd_t *cmd;
	int p = start;

	cmds = realloc( cmds, ( numCmds + 1 ) * sizeof( *cmds ) );
	if ( !cmds ) {
		Die( "out of memory" );
	}
	cmd = &cmds[numCmds++];
	memset( cmd, 0, sizeof( *cmd ) );
	cmd->line = line;
	cmd->start = start;
	cmd->end = end;
	cmd->next = next;
	cmd->first = Cfg_Word( s, &p, end );
	if ( IsSetVerb( cmd->first ) ) {
		cmd->verb = cmd->first;
		cmd->name = Cfg_Word( s, &p, end );
	} else {
		cmd->name = Dup( cmd->first );
	}
	while ( p < end && IsSpace( s[p] ) ) {
		p++;
	}
	if ( !cmd->name || p >= end ) {
		free( cmd->name );
		cmd->name = NULL;	// (no value: no setting)
		return;
	}
	if ( s[p] == '"' ) {
		cmd->value = Cfg_Word( s, &p, end );
	} else {
		cmd->value = DupN( s + p, end - p );
	}
}

// a line's commands (Cbuf_Execute: a ; outside quotes ends one, a //
// outside them starts a comment to the line's end)
static void Cfg_ParseLine( int line ) {
	const char *s = cfgLines[line];
	int n = (int)strlen( s ), i = 0;

	while ( i < n ) {
		int a = i, e, quoted = 0;

		for ( ; i < n; i++ ) {
			if ( s[i] == '"' ) {
				quoted ^= 1;
			} else if ( !quoted && s[i] == ';' ) {
				break;
			} else if ( !quoted && s[i] == '/' && s[i + 1] == '/' ) {
				n = i;	// (the comment stays as it is)
				break;
			}
		}
		e = i;
		while ( a < e && IsSpace( s[a] ) ) {
			a++;
		}
		while ( e > a && IsSpace( s[e - 1] ) ) {
			e--;
		}
		if ( i < n && s[i] == ';' ) {
			i++;
		}
		if ( e > a ) {
			Cfg_AddCmd( line, a, e, i );
		}
	}
}

// the last value the file gives NAME, as the copy has it (NULL: none)
static const char *Cfg_Last( const char *name, int *at ) {
	int i;

	for ( i = numCmds - 1; i >= 0; i-- ) {
		if ( !cmds[i].drop && cmds[i].name && StrCaseEq( cmds[i].name, name ) ) {
			if ( at ) {
				*at = cmds[i].line + 1;
			}
			return cmds[i].fixed ? cmds[i].fixed : cmds[i].value;
		}
	}
	return NULL;
}

// the commands a config doesn't need, taken out
static const char *Cfg_Unwanted( const char *w ) {
	size_t len = strlen( w );

	if ( StrCaseEq( w, "wait" ) ) {
		return "A wait holds back the lines after it (cmd.c Cmd_Wait_f), some until the game is up, when settings among them apply late or only at the next start. A config needs none; the waits in your binds stay.";
	}
	if ( StrCaseEq( w, "toggle" ) || StrCaseEq( w, "reset" ) || StrCaseEq( w, "unset" ) ) {
		return "It changes a setting again each time the config runs, and WolfOSP never writes one into this file (common.c Com_WriteConfiguration): the setting keeps what the lines before it give it.";
	}
	if ( StrCaseEq( w, "quit" ) ) {
		return "WolfOSP runs the config when it starts (common.c Com_ExecuteCfg): quit would end the game at once.";
	}
	if ( StrCaseEq( w, "cvar_restart" ) ) {
		return "WolfOSP runs the config when it starts (common.c Com_ExecuteCfg): cvar_restart would put every setting made before it back to WolfOSP's own.";
	}
	if ( len > 8 && StrCaseEq( w + len - 8, "_restart" ) ) {
		return "WolfOSP runs the config when it starts, and takes its settings then (common.c Com_ExecuteCfg): a config needs no restart.";
	}
	return NULL;
}

// a setting's value WolfOSP doesn't take: the value to set it to, with
// *WHY (into BUF), or "" to take it out; NULL when it is good
static const char *Cfg_Fix( const ccmd_t *cmd, int compress, int hdsound, char *buf, size_t size, char *why, size_t whySize ) {
	static const struct { const char *name, *value, *why; } net[] = {
		{ "snaps", "40", "a WolfOSP server sends 40 updates a second unless it is set otherwise (sv_fps), and snaps 40 takes them all" },
		{ "cl_maxpackets", "125", "125 packets a second, the most WolfOSP sends (cl_input.c CL_ClampMaxPackets), so your moves reach the server as you make them" },
		{ "rate", "90000", "90000 bytes a second, so a server doesn't hold back the updates it sends you" },
		{ "cl_timenudge", "0", "0, so what you see isn't shifted in time (cl_cgame.c)" },
	};
	const char *n = cmd->name, *v = cmd->value;
	int i = atoi( v ), k;

	for ( k = 0; k < (int)ARRAY_LEN( net ); k++ ) {
		if ( StrCaseEq( n, net[k].name ) ) {
			if ( i == atoi( net[k].value ) ) {
				return NULL;	// (read as a whole number: cvar.c, sv_client.c)
			}
			snprintf( why, whySize, "The installer sets every player's %s to WolfOSP's own (cl_main.c): %s.", net[k].name, net[k].why );
			return net[k].value;
		}
	}
	if ( StrCaseEq( n, "r_mode" ) ) {
		const char *w = Cfg_Last( "r_customwidth", NULL ), *h = Cfg_Last( "r_customheight", NULL );

		if ( i < -2 || i > 29 ) {
			snprintf( why, whySize, "WolfOSP's modes are -2 to 29 (tr_init.c r_vidModes): with another it starts in a 640x480 window every time (sdl_glimp.c). -2 is the desktop's size, as a new install has it." );
			return "-2";
		}
		if ( i == -1 && ( ( w && atoi( w ) <= 0 ) || ( h && atoi( h ) <= 0 ) ) ) {
			snprintf( why, whySize, "r_mode -1 takes its size from r_customwidth and r_customheight (tr_init.c), and one of them isn't a size: the game would fall back to a 640x480 window. -2 is the desktop's size." );
			return "-2";
		}
	} else if ( StrCaseEq( n, "cl_renderer" ) ) {
		if ( !StrCaseEq( v, "opengl1" ) && !StrCaseEq( v, "rend2" ) ) {
			snprintf( why, whySize, "WolfOSP has the renderers opengl1 and rend2 (renderer_mp_*): for another, it says it failed and takes opengl1 (cl_main.c CL_InitRef)." );
			return "opengl1";
		}
	} else if ( StrCaseEq( n, "r_ext_compressed_textures" ) ) {
		if ( compress && ( i < 1 || ( i == 1 && !iortcw ) ) ) {
			snprintf( why, whySize, "%s 2 is BC7, which looks like no compression; a card without it uses S3TC (sdl_glimp.c).", i == 1 ?
				"1 (RtCW 1.41's settings have it on) gives dark walls and the menus faint green and purple patches in WolfOSP (README-WolfOSP.txt 2.), and the HD texture packs need compression." :
				"The HD texture packs need texture compression, or the game can need more memory than Windows gives it (README-WolfOSP.txt 3.)." );
			return "2";
		}
		if ( !compress && i == 1 && !iortcw ) {
			snprintf( why, whySize, "1 (RtCW 1.41's settings have it on) gives dark walls and the menus faint green and purple patches in WolfOSP (README-WolfOSP.txt 2.). 0 is no compression, as WolfOSP has it; the HD texture packs need 2 (README-WolfOSP.txt 3.)." );
			return "0";
		}
	} else if ( StrCaseEq( n, "com_hunkMegs" ) ) {
		if ( i >= 1024 ) {
			snprintf( why, whySize, "%d MB can't be had in one piece by the 32-bit game, which then stops at its start (common.c: \"Hunk data failed to allocate\"). 256 is WolfOSP's own.", i );
			return "256";
		}
	} else if ( StrCaseEq( n, "com_soundMegs" ) ) {
		if ( i <= 0 || i > 128 ) {
			snprintf( why, whySize, "WolfOSP's own sound mixer (without OpenAL, s_useOpenAL 0) takes com_soundMegs times 1536 blocks of 2 KB (snd_mem.c), and with %d it writes outside its memory or can't get it, and the game crashes. 32 is WolfOSP's own.", i );
			return "32";
		}
	} else if ( StrCaseEq( n, "cl_allowDownload" ) ) {
		if ( !( i & 1 ) && !iortcw ) {
			snprintf( buf, size, "%d", i | 1 );
			snprintf( why, whySize, "With downloads off you can't join a server whose OSP or maps you don't have: WolfOSP says \"Downloads are off in your game\" (cl_main.c), and RtCW 1.41's settings often have them off (README-WolfOSP.txt 3.)." );
			return buf;
		}
	} else if ( StrCaseEq( n, "s_khz" ) ) {
		const char *al = Cfg_Last( "s_useOpenAL", NULL );

		if ( hdsound && al && atoi( al ) == 0 && i != 44 ) {
			snprintf( why, whySize, "The HD sound pack needs 44 kHz without OpenAL (s_useOpenAL 0), or its extra treble comes out wrong (README-WolfOSP.txt 3.)." );
			return "44";
		}
	} else if ( StrCaseEq( n, "com_maxfps" ) ) {
		if ( i > 0 && i < 125 ) {
			snprintf( why, whySize, "With fewer frames a second WolfOSP also sends fewer packets, one a frame at most (cl_input.c CL_SendCmd), so cl_maxpackets 125 isn't reached. 125 is WolfOSP's own (common.c), and WolfOSP's movement is the same at any frame rate." );
			return "125";
		}
	} else if ( StrCaseEq( n, "dedicated" ) ) {
		if ( i != 0 ) {
			snprintf( why, whySize, "The game would start as a dedicated server, without a window (common.c: dedicated is read after the config). 0 is WolfOSP's own." );
			return "0";
		}
	} else if ( StrCaseEq( n, "com_gamename" ) || StrCaseEq( n, "com_protocol" ) || StrCaseEq( n, "com_legacyprotocol" ) ) {
		snprintf( why, whySize, "A config's %s is taken at the start (common.c), and WolfOSP needs its own to find and join servers.", n );
		return "";
	} else if ( IsModuleCvar( n ) && strlen( v ) > CFG_MAX_VALUE ) {
		snprintf( why, whySize, "A value longer than the %d characters a game module's setting holds (q_shared.h MAX_CVAR_VALUE_STRING): OSP would leave every game at once with an error (cvar.c Cvar_Update).", CFG_MAX_VALUE );
		return "";
	}
	return NULL;
}

// a setting the file doesn't give, added at the end
static void Cfg_Add( const char *name, const char *value, const char *why ) {
	char *line = Fmt( "seta %s \"%s\"", name, value );

	entries = realloc( entries, ( numEntries + 1 ) * sizeof( *entries ) );
	if ( !entries ) {
		Die( "out of memory" );
	}
	entries[numEntries].line = LINE_END;
	entries[numEntries].note = 0;
	entries[numEntries].order = numEntries;
	entries[numEntries].added = line;
	entries[numEntries].text = Dup( why );
	numEntries++;
	numChanges++;
}

static void Cfg_Check( int compress, int hdsound ) {
	char buf[32], why[2048];
	const char *v;
	int i, at;

	iortcw = Cfg_Last( "cl_renderer", NULL ) != NULL;	// (written by iortcw or WolfOSP: RtCW 1.41's defaults there are the player's choice)
	for ( i = 0; i < numCmds; i++ ) {
		ccmd_t *cmd = &cmds[i];
		const char *reason = cmd->first ? Cfg_Unwanted( cmd->first ) : NULL;
		const char *to;

		if ( reason ) {
			cmd->drop = 1;
			Entry( cmd->line + 1, 0, "%s: %s", cmd->first, reason );
			continue;
		}
		if ( !cmd->name || !( to = Cfg_Fix( cmd, compress, hdsound, buf, sizeof( buf ), why, sizeof( why ) ) ) ) {
			continue;
		}
		if ( !*to ) {
			cmd->drop = 1;
			Entry( cmd->line + 1, 0, "%s: %s", cmd->name, why );
		} else {
			cmd->fixed = Dup( to );
			Entry( cmd->line + 1, 0, "%s %s: %s", cmd->name, to, why );
		}
	}

	// what the packs need, when the file doesn't set it
	if ( compress && !Cfg_Last( "r_ext_compressed_textures", NULL ) ) {
		Cfg_Add( "r_ext_compressed_textures", "2", "The HD texture packs need texture compression, or the game can need more memory than Windows gives it (README-WolfOSP.txt 3.). 2 is BC7, which looks like no compression; a card without it uses S3TC (sdl_glimp.c)." );
	}
	v = Cfg_Last( "s_useOpenAL", NULL );
	if ( hdsound && v && atoi( v ) == 0 && !Cfg_Last( "s_khz", NULL ) ) {
		Cfg_Add( "s_khz", "44", "The HD sound pack needs 44 kHz without OpenAL (s_useOpenAL 0), or its extra treble comes out wrong (README-WolfOSP.txt 3.)." );
	}

	// told, not changed: of the values as the copy has them
	v = Cfg_Last( "com_hunkMegs", &at );
	if ( v && atoi( v ) > 512 ) {
		Entry( at, 1, "More than the 32-bit game may get in one piece, with the HD texture packs above all; WolfOSP's own is 256." );
	} else if ( v && atoi( v ) < 128 ) {
		Entry( at, 1, "WolfOSP takes 128, its least (common.c Com_InitHunkMemory)." );
	}
	v = Cfg_Last( "com_maxfps", &at );
	if ( v && atoi( v ) <= 0 ) {
		Entry( at, 1, "WolfOSP draws up to 1000 frames a second with it (common.c Com_Frame); its own is 125 (common.c)." );
	} else if ( v && atoi( v ) > 1000 ) {
		Entry( at, 1, "No frame limit: WolfOSP draws as fast as it can (common.c Com_Frame); its own is 125 (common.c)." );
	}
	v = Cfg_Last( "cl_allowDownload", &at );
	if ( v && !( atoi( v ) & 1 ) && iortcw ) {
		Entry( at, 1, "Downloads are off: you can't join a server whose OSP or maps you don't have (cl_main.c: \"Downloads are off in your game\"). /cl_allowDownload 1 turns them on." );
	}
	if ( !iortcw ) {
		// settings WolfOSP doesn't have (cvars-removed.txt)
		text_t names = { 0 };
		int n = 0, j;

		for ( i = 0; i < numCmds; i++ ) {
			const char *name = cmds[i].name;

			if ( cmds[i].drop || !name || !InList( removedCvars, numRemovedCvars, name ) ||
			     !Q_strnicmp( name, "cg_", 3 ) || !Q_strnicmp( name, "ui_", 3 ) ) {
				continue;
			}
			for ( j = 0; j < i && !( cmds[j].name && !cmds[j].drop && StrCaseEq( cmds[j].name, name ) ); j++ ) {
			}
			if ( j == i ) {
				T_Printf( &names, "%s%s", n++ ? ", " : "", name );
			}
		}
		if ( n ) {
			Entry( 0, 1, "%s do%s nothing in WolfOSP: iortcw took %s out (cvars-removed.txt in the source; r_customaspect is r_customPixelAspect now, r_stereo r_stereoEnabled). They stay, and do no harm.",
				names.s, n == 1 ? "es" : "", n == 1 ? "it" : "them" );
		}
		T_Free( &names );
	}
}

// the copy's lines: each command changed or taken out (with its ;), a
// line with nothing left (but spaces and ;) taken out
static void Cfg_MakeLines( void ) {
	int line, i = 0;

	newLines = calloc( numLines + 1, sizeof( *newLines ) );
	if ( !newLines ) {
		Die( "out of memory" );
	}
	for ( line = 0; line < numLines; line++ ) {
		const char *s = cfgLines[line];
		text_t t = { 0 };
		int from = 0, edited = 0;
		const char *p;

		if ( longLine[line] ) {
			continue;	// (NULL: taken out)
		}
		for ( ; i < numCmds && cmds[i].line == line; i++ ) {
			const ccmd_t *cmd = &cmds[i];

			if ( !cmd->drop && !cmd->fixed ) {
				continue;
			}
			edited = 1;
			T_Add( &t, s + from, cmd->start - from );
			if ( cmd->drop ) {
				// with its ; and the spaces after it
				for ( from = cmd->next; s[from] && IsSpace( s[from] ); from++ ) {
				}
			} else {
				T_Printf( &t, "%s %s \"%s\"", cmd->verb ? cmd->verb : "seta", cmd->name, cmd->fixed );
				from = cmd->end;
			}
		}
		T_Puts( &t, s + from );
		if ( !edited ) {
			T_Free( &t );
			newLines[line] = Dup( s );
			continue;
		}
		for ( p = t.s; p && *p && ( IsSpace( *p ) || *p == ';' ); p++ ) {
		}
		if ( p && *p ) {
			newLines[line] = t.s;
		} else {
			T_Free( &t );
		}
	}
}

static void Cfg_Write( text_t *out, const char *eol ) {
	int i;

	for ( i = 0; i < numLines; i++ ) {
		if ( newLines[i] ) {
			T_Printf( out, "%s%s", newLines[i], eol );
		}
	}
	for ( i = 0; i < numEntries; i++ ) {
		if ( entries[i].added ) {
			T_Printf( out, "%s%s", entries[i].added, eol );
		}
	}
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
	int compress = 0, hdsound = 0, i, binary = 0, crOnly = 0, lf = 0, crlf = 0, ret, read, binds = 0, settings = 0;
	unsigned char *data;
	size_t len;
	text_t txt = { 0 }, out = { 0 };

	for ( i = 3; i < argc; i++ ) {
		if ( !strcmp( argv[i], "--compress" ) ) {
			compress = 1;
		} else if ( !strcmp( argv[i], "--hdsound" ) ) {
			hdsound = 1;
		} else if ( !strcmp( argv[i], "--removed" ) && i + 1 < argc ) {
			removedCvars = LoadList( argv[++i], &numRemovedCvars );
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

	// the text, as plain bytes
	if ( len >= 2 && ( ( data[0] == 0xff && data[1] == 0xfe ) || ( data[0] == 0xfe && data[1] == 0xff ) ) ) {
		int lost = FromUtf16( &txt, data + 2, len - 2, data[0] == 0xfe );

		Entry( 0, 0, "The file is UTF-16 (\"Unicode\") text, which WolfOSP can't read (it stops at its first zero byte, cmd.c Cbuf_InsertText): the copy is plain text (Windows-1252, a byte for each character, as WolfOSP shows them)%s.", UnicodeLost( lost ) );
	} else if ( LooksUtf16( data, len, 0 ) || LooksUtf16( data, len, 1 ) ) {
		int lost = FromUtf16( &txt, data, len, LooksUtf16( data, len, 1 ) );

		Entry( 0, 0, "The file is UTF-16 (\"Unicode\") text without the mark that says so, which WolfOSP can't read (it stops at its first zero byte, cmd.c Cbuf_InsertText): the copy is plain text (Windows-1252, a byte for each character, as WolfOSP shows them)%s.", UnicodeLost( lost ) );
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
			Entry( 0, 0, "%d zero bytes at its end taken out: a game or computer that stopped while writing the file leaves them.", (int)( txt.len - end ) );
			txt.len = end;
			txt.s[end] = 0;
		}
	}
	if ( !txt.len ) {
		Report( "%s is empty. It is not used.\n", BaseName( in ) );
		WriteReport( reportPath );
		return 2;
	}
	// up to a zero byte: what WolfOSP reads of it (Cbuf_InsertText takes
	// the text as a C string)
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
	if ( read < (int)txt.len ) {
		int line = 1;

		for ( i = 0; i < read; i++ ) {
			line += txt.s[i] == '\n' || ( txt.s[i] == '\r' && txt.s[i + 1] != '\n' );
		}
		Entry( 0, 0, "line %d: a zero byte, where WolfOSP stops reading a config (cmd.c Cbuf_InsertText): what follows it (%d bytes), which it never read, is left out.", line, (int)txt.len - read - 1 );
		txt.len = (size_t)read;
		txt.s[read] = 0;
	}
	if ( txt.len > CFG_MAX_EXEC ) {
		Report( "%s is %d KB: WolfOSP runs no config over %d KB (cmd.c MAX_CMD_BUFFER), so it ran none of it. It is not used.\n",
			BaseName( in ), (int)( ( txt.len + 1023 ) >> 10 ), ( CFG_MAX_EXEC + 1 ) >> 10 );
		WriteReport( reportPath );
		return 2;
	}
	if ( crOnly && !lf && !crlf ) {
		Entry( 0, 1, "Its lines end in CR only (an old Mac file): WolfOSP reads them so too (cmd.c); the copy has Windows' line ends." );
	}

	// the lines (at CR LF, LF or CR), and their commands
	{
		char *p = txt.s, *e = txt.s + txt.len;

		while ( p < e ) {
			char *q = p;

			while ( q < e && *q != '\n' && *q != '\r' ) {
				q++;
			}
			cfgLines = realloc( cfgLines, ( numLines + 1 ) * sizeof( *cfgLines ) );
			if ( !cfgLines ) {
				Die( "out of memory" );
			}
			cfgLines[numLines++] = DupN( p, (int)( q - p ) );
			p = q < e && *q == '\r' && q + 1 < e && q[1] == '\n' ? q + 2 : q + 1;
		}
	}
	longLine = calloc( numLines + 1, 1 );
	if ( !longLine ) {
		Die( "out of memory" );
	}
	for ( i = 0; i < numLines; i++ ) {
		if ( strlen( cfgLines[i] ) > CFG_MAX_LINE ) {
			longLine[i] = 1;
			Entry( i + 1, 0, "Longer than the %d characters WolfOSP reads at once (cmd.c Cbuf_Execute, MAX_CMD_LINE): it cuts it there, and runs what follows as commands of their own. It is taken out.", CFG_MAX_LINE );
		} else {
			Cfg_ParseLine( i );
		}
	}

	Cfg_Check( compress, hdsound );
	Cfg_MakeLines();

	// with Windows line ends; when that is over what WolfOSP runs, with
	// Unix ones (which it reads as well)
	Cfg_Write( &out, "\r\n" );
	if ( !out.len ) {
		// (all of it taken out: the installer then puts another in its place)
		Report( "Nothing of %s is left once what WolfOSP doesn't need is taken out. It is not used.\n", BaseName( in ) );
		WriteReport( reportPath );
		return 2;
	}
	if ( out.len > CFG_MAX_EXEC ) {
		T_Free( &out );
		Cfg_Write( &out, "\n" );
		if ( out.len > CFG_MAX_EXEC ) {
			Report( "With its changes the copy of %s would be %d KB: WolfOSP runs no config over %d KB (cmd.c MAX_CMD_BUFFER). It is not used.\n",
				BaseName( in ), (int)( ( out.len + 1023 ) >> 10 ), ( CFG_MAX_EXEC + 1 ) >> 10 );
			WriteReport( reportPath );
			return 2;
		}
		Entry( 0, 0, "With Windows' line ends (CR LF) the copy would be over the %d KB WolfOSP runs of a config: its lines end in LF alone, as on Linux, which WolfOSP reads as well.", ( CFG_MAX_EXEC + 1 ) >> 10 );
	}
	if ( WriteAll( outPath, out.s ? out.s : "", out.len ) ) {
		Die( "could not write %s", outPath );
	}

	for ( i = 0; i < numCmds; i++ ) {
		if ( cmds[i].drop || !cmds[i].first ) {
			continue;
		}
		binds += StrCaseEq( cmds[i].first, "bind" );
		settings += cmds[i].verb != NULL;
	}
	Report( "%s: %d keys bound, %d settings.\n", BaseName( in ), binds, settings );
	if ( numEntries ) {
		qsort( entries, numEntries, sizeof( *entries ), EntryCompare );
	}
	if ( numChanges ) {
		Report( "\nCHANGED\n" );
		Cfg_ReportEntries( 0 );
	} else {
		Report( "\nNothing needed changing.\n" );
	}
	if ( numEntries > numChanges ) {
		Report( "\nTOLD, NOT CHANGED\n" );
		Cfg_ReportEntries( 1 );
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
		"  wolfosp-setup-helper cfgcheck IN OUT REPORT [--compress] [--hdsound] [--removed LIST]\n"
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
