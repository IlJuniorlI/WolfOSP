/*
===========================================================================

Return to Castle Wolfenstein multiplayer GPL Source Code
Copyright (C) 1999-2010 id Software LLC, a ZeniMax Media company. 

This file is part of the Return to Castle Wolfenstein multiplayer GPL Source Code (RTCW MP Source Code).  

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


/*****************************************************************************
 * name:		files.c
 *
 * desc:		handle based filesystem for Quake III Arena
 *
 *
 *****************************************************************************/


#include "q_shared.h"
#include "qcommon.h"
#include "../zlib-1.4/unzip.h"
#if defined( __linux__ ) && defined( __i386__ )
#include <elf.h>
#endif

/*
=============================================================================

QUAKE3 FILESYSTEM

All of Quake's data access is through a hierarchical file system, but the contents of
the file system can be transparently merged from several sources.

A "qpath" is a reference to game file data.  MAX_ZPATH is 256 characters, which must include
a terminating zero. "..", "\\", and ":" are explicitly illegal in qpaths to prevent any
references outside the quake directory system.

The "base path" is the path to the directory holding all the game directories and usually
the executable.  It defaults to ".", but can be overridden with a "+set fs_basepath c:\quake3"
command line to allow code debugging in a different directory.  Basepath cannot
be modified at all after startup.  Any files that are created (demos, screenshots,
etc) will be created relative to the base path, so base path should usually be writable.

The "home path" is the path used for all write access. On win32 systems we have "base path"
== "home path", but on *nix systems the base installation is usually readonly, and
"home path" points to ~/.q3a or similar

The user can also install custom mods and content in "home path", so it should be searched
along with "home path" and "cd path" for game content.


The "base game" is the directory under the paths where data comes from by default, and
can be either "baseq3" or "demoq3".

The "current game" may be the same as the base game, or it may be the name of another
directory under the paths that should be searched for files before looking in the base game.
This is the basis for addons.

Clients automatically set the game directory after receiving a gamestate from a server,
so only servers need to worry about +set fs_game.

No other directories outside of the base game and current game will ever be referenced by
filesystem functions.

To save disk space and speed loading, directory trees can be collapsed into zip files.
The files use a ".pk3" extension to prevent users from unzipping them accidentally, but
otherwise the are simply normal uncompressed zip files.  A game directory can have multiple
zip files of the form "pak0.pk3", "pak1.pk3", etc.  Zip files are searched in decending order
from the highest number to the lowest, and will always take precedence over the filesystem.
This allows a pk3 distributed as a patch to override all existing data.

Because we will have updated executables freely available online, there is no point to
trying to restrict demo / oem versions of the game with code changes.  Demo / oem versions
should be exactly the same executables as release versions, but with different data that
automatically restricts where game media can come from to prevent add-ons from working.

File search order: when FS_FOpenFileRead gets called it will go through the fs_searchpaths
structure and stop on the first successful hit. fs_searchpaths is built with successive
calls to FS_AddGameDirectory

Additionaly, we search in several subdirectories:
current game is the current mode
base game is a variable to allow mods based on other mods
(such as baseq3 + missionpack content combination in a mod for instance)
BASEGAME is the hardcoded base game ("baseq3")

e.g. the qpath "sound/newstuff/test.wav" would be searched for in the following places:

home path + current game's zip files
home path + current game's directory
base path + current game's zip files
base path + current game's directory
cd path + current game's zip files
cd path + current game's directory

home path + base game's zip file
home path + base game's directory
base path + base game's zip file
base path + base game's directory
cd path + base game's zip file
cd path + base game's directory

home path + BASEGAME's zip file
home path + BASEGAME's directory
base path + BASEGAME's zip file
base path + BASEGAME's directory
cd path + BASEGAME's zip file
cd path + BASEGAME's directory

server download, to be written to home path + current game's directory


The filesystem can be safely shutdown and reinitialized with different
basedir / cddir / game combinations, but all other subsystems that rely on it
(sound, video) must also be forced to restart.

Because the same files are loaded by both the clip model (CM_) and renderer (TR_)
subsystems, a simple single-file caching scheme is used.  The CM_ subsystems will
load the file with a request to cache.  Only one file will be kept cached at a time,
so any models that are going to be referenced by both subsystems should alternate
between the CM_ load function and the ref load function.

TODO: A qpath that starts with a leading slash will always refer to the base game, even if another
game is currently active.  This allows character models, skins, and sounds to be downloaded
to a common directory no matter which game is active.

How to prevent downloading zip files?
Pass pk3 file names in systeminfo, and download before FS_Restart()?

Aborting a download disconnects the client from the server.

How to mark files as downloadable?  Commercial add-ons won't be downloadable.

Non-commercial downloads will want to download the entire zip file.
the game would have to be reset to actually read the zip in

Auto-update information

Path separators

Casing

  separate server gamedir and client gamedir, so if the user starts
  a local game after having connected to a network game, it won't stick
  with the network game.

  allow menu options for game selection?

Read / write config to floppy option.

Different version coexistance?

When building a pak file, make sure a wolfconfig.cfg isn't present in it,
or configs will never get loaded from disk!

  todo:

  downloading (outside fs?)
  game directory passing and restarting

=============================================================================

*/

// TTimo: moved to qcommon.h
// NOTE: could really do with a cvar
//#define	BASEGAME			"main"
//#define DEMOGAME            "demomain"

// every time a new demo pk3 file is built, this checksum must be updated.
// the easiest way to get it is to just run the game and see what it spits out
//DHM - Nerve :: Wolf Multiplayer demo checksum
// NOTE TTimo: always needs the 'u' for unsigned int (gcc)
#ifndef STANDALONE
#define DEMO_PAK0_CHECKSUM   2031778175u

static const unsigned int pak_checksums[] = {
	1886207346u
};

static const unsigned int mppak_checksums[] = {
	764840216u,
	-1023558518u,
	125907563u,
	131270674u,
	-137448799u,
	2149774797u
};

#ifndef DEDICATED
// WolfOSP: a pk3's cgame or ui (a .so or .dll at its top level) is run only
// when it is one of these releases' own, by its SHA-512, or the pk3 holds
// wolfosp.sig with a signature for it by one of the keys below. iortcw's
// list of known paks' checksums is not used: a pak's checksum is taken from
// the CRCs its zip directory lists, which whoever makes the zip writes, so a
// pak can show a known pak's checksum and hold other files. See
// FS_CL_ExtractTrustedFromPakFile. (A qvm cgame or ui is never run: see
// FS_UncheckedModuleAllowed.)
static const struct {
	const char *release;
	const char *name;
	byte sha512[64];
} wolfosp_known_modules[] = {
	// RtCW 1.41's mp_bin.pk3: the game of a server that runs no mod, and the
	// menus when OSP's ui isn't trusted
	{ "RtCW 1.41", "cgame_mp_x86.dll", {
		0x96, 0xc4, 0x54, 0xad, 0xe3, 0x27, 0xd6, 0x69, 0xaa, 0x47, 0xfb, 0xdb, 0x86, 0xd4, 0x25, 0x1e,
		0xe3, 0xae, 0x2b, 0x1f, 0x27, 0xcc, 0xa9, 0xff, 0xc1, 0xe0, 0x88, 0xcc, 0x24, 0x6e, 0xdd, 0x92,
		0x09, 0xc3, 0xa0, 0xfd, 0x85, 0x8b, 0xb6, 0x11, 0xf9, 0x5b, 0x42, 0x8a, 0x68, 0x9d, 0x2f, 0x83,
		0x05, 0x08, 0xd4, 0xa9, 0x86, 0x45, 0xa5, 0xad, 0x69, 0x50, 0x0b, 0xd8, 0x85, 0x0e, 0x1b, 0x89 } },
	{ "RtCW 1.41", "ui_mp_x86.dll", {
		0x74, 0x02, 0xce, 0xe7, 0x72, 0x9b, 0x7f, 0x13, 0xd9, 0xf1, 0x69, 0x00, 0x3f, 0x53, 0xbb, 0x54,
		0x31, 0xd4, 0xc8, 0x8b, 0x7f, 0x49, 0x24, 0x94, 0x77, 0xbb, 0xc7, 0xe2, 0xae, 0x15, 0xbd, 0x06,
		0x75, 0xc8, 0xd6, 0x66, 0xcd, 0x4c, 0x81, 0x04, 0x66, 0x30, 0x1a, 0x88, 0xfe, 0x7c, 0xca, 0x5a,
		0x39, 0x55, 0xfc, 0xf8, 0x96, 0x3d, 0xfb, 0x3b, 0xad, 0xd1, 0xbf, 0x81, 0xca, 0x05, 0xcb, 0x5c } },
	{ "RtCW 1.41", "cgame.mp.i386.so", {
		0x65, 0xbb, 0xc1, 0x27, 0x02, 0x76, 0x4b, 0x50, 0x91, 0x14, 0x2c, 0x49, 0x82, 0x91, 0xd9, 0x0c,
		0x98, 0x46, 0x39, 0x03, 0x18, 0xf1, 0xee, 0x4e, 0x8b, 0x0f, 0x73, 0x1d, 0xa9, 0x47, 0x74, 0x67,
		0xd8, 0xed, 0xa9, 0xc1, 0xf0, 0x36, 0xae, 0x1a, 0xa9, 0x04, 0x90, 0x42, 0xd5, 0x3f, 0x51, 0xca,
		0x5c, 0x3c, 0x6a, 0x74, 0xe8, 0xa8, 0xba, 0xdd, 0xef, 0x39, 0x34, 0x4b, 0xc7, 0xa0, 0x9e, 0xca } },
	{ "RtCW 1.41", "ui.mp.i386.so", {
		0xf3, 0xcf, 0x3b, 0xfc, 0x0e, 0x4d, 0x18, 0xe1, 0xf1, 0x08, 0xeb, 0xde, 0x0d, 0x46, 0x22, 0x84,
		0x09, 0x96, 0x70, 0xa5, 0x21, 0xdd, 0xe9, 0xda, 0xbb, 0x6f, 0xb0, 0x90, 0x49, 0x7a, 0x8f, 0xe5,
		0x6d, 0x2a, 0xb4, 0x4f, 0x7d, 0xf8, 0x7e, 0xe0, 0x28, 0x13, 0xc8, 0x77, 0xab, 0x3f, 0xe7, 0x62,
		0x61, 0x51, 0xd1, 0x12, 0x86, 0xe7, 0x16, 0x04, 0x6e, 0x0b, 0xfb, 0x45, 0x25, 0xa8, 0xbf, 0xe2 } },
	// OSP 0.9's osp-bin07.pk3
	{ "OSP 0.9", "cgame_mp_x86.dll", {
		0x35, 0x8d, 0xf5, 0xd1, 0x24, 0x00, 0x8f, 0xc1, 0x7a, 0x2b, 0x4d, 0x25, 0x59, 0xa9, 0xb4, 0x74,
		0x05, 0x33, 0xe4, 0xa7, 0x70, 0x97, 0xd5, 0xfe, 0x61, 0x42, 0x70, 0x2f, 0xaf, 0x89, 0xdd, 0xc3,
		0x46, 0x4f, 0x1d, 0x19, 0x52, 0x22, 0x0d, 0x88, 0xd2, 0xc2, 0x85, 0x0f, 0x8c, 0x74, 0xb3, 0x9c,
		0xb0, 0x6a, 0x32, 0x7a, 0x43, 0x13, 0xf5, 0x4f, 0x3f, 0x9e, 0x4b, 0xbf, 0xe6, 0xaa, 0x5e, 0x58 } },
	{ "OSP 0.9", "ui_mp_x86.dll", {
		0xc8, 0xb0, 0x06, 0x1c, 0xb4, 0xa1, 0x6b, 0xe6, 0xe1, 0x8f, 0x39, 0x33, 0x58, 0xb6, 0xe2, 0xc2,
		0xbb, 0xd1, 0xb4, 0xca, 0xf3, 0xa9, 0x1b, 0x64, 0x59, 0x40, 0xcd, 0x1a, 0x50, 0x9e, 0x38, 0x54,
		0xb1, 0xef, 0xf4, 0x26, 0x66, 0x88, 0xda, 0x33, 0x0c, 0x3f, 0x47, 0xe6, 0xc6, 0x9a, 0xbc, 0x31,
		0x15, 0xd8, 0x0d, 0x58, 0x50, 0x32, 0xb1, 0x8a, 0x3c, 0xa4, 0x91, 0xb2, 0xea, 0xcc, 0xa5, 0xf5 } },
	{ "OSP 0.9", "cgame.mp.i386.so", {
		0xa5, 0x15, 0x31, 0x81, 0xc8, 0x70, 0x58, 0x54, 0x1f, 0x8d, 0xd0, 0xbb, 0x8d, 0xaf, 0xff, 0x0e,
		0xcd, 0x34, 0xf1, 0x7b, 0x18, 0x88, 0x1b, 0xfa, 0x1a, 0xec, 0x5b, 0x9c, 0xa1, 0xfe, 0xb4, 0x74,
		0x0e, 0xb1, 0x01, 0xbd, 0xda, 0x0b, 0x89, 0x0f, 0xc6, 0x96, 0x07, 0xcb, 0x15, 0xcb, 0xa0, 0x10,
		0x0a, 0x62, 0x44, 0xae, 0x12, 0xba, 0x43, 0xf7, 0xd6, 0x96, 0x7b, 0x29, 0x8d, 0x00, 0x8e, 0x15 } },
	{ "OSP 0.9", "ui.mp.i386.so", {
		0x9e, 0xc3, 0x00, 0x9c, 0x86, 0xa7, 0x03, 0x9e, 0x1c, 0xdb, 0x07, 0x27, 0x48, 0x51, 0xe2, 0x56,
		0xdb, 0xc3, 0x97, 0x51, 0xe4, 0x50, 0xc2, 0x0f, 0x4d, 0x88, 0x23, 0xd0, 0x6b, 0x3c, 0xf1, 0x67,
		0xce, 0x1b, 0xee, 0x2a, 0xf9, 0xff, 0x6a, 0x5a, 0x97, 0x0b, 0x8f, 0xa7, 0xf0, 0x32, 0x61, 0x25,
		0xe3, 0x95, 0x14, 0x4b, 0xb6, 0x07, 0x1b, 0x57, 0x5f, 0xa1, 0xd0, 0x6b, 0xa2, 0x2a, 0x2a, 0x99 } },
	// OSP 0.9.1's osp-bin08.pk3 as rebuilt on 2026-12-09 (the first one isn't run)
	{ "OSP 0.9.1", "cgame_mp_x86.dll", {
		0xc1, 0xa7, 0xa7, 0x5b, 0xe6, 0x57, 0x38, 0xf4, 0xac, 0x83, 0xa1, 0x88, 0xb2, 0xff, 0x44, 0x93,
		0xdb, 0x9b, 0x73, 0x4e, 0x52, 0xd4, 0x60, 0xe1, 0x9d, 0x35, 0x28, 0x24, 0xb9, 0x84, 0x81, 0xb9,
		0x84, 0x42, 0x2b, 0xe2, 0xfd, 0x35, 0x1d, 0xfb, 0x97, 0x5f, 0xdb, 0x90, 0xb1, 0x47, 0x27, 0x87,
		0x82, 0x10, 0xee, 0x5d, 0x60, 0x72, 0x85, 0xcf, 0x3c, 0x77, 0xb4, 0x28, 0x3e, 0x6c, 0x29, 0xfa } },
	{ "OSP 0.9.1", "ui_mp_x86.dll", {
		0xe6, 0x4c, 0xc7, 0x8e, 0xae, 0xf8, 0x15, 0x5a, 0x48, 0xe7, 0xcc, 0x9d, 0x09, 0xfb, 0x0b, 0x01,
		0xd5, 0x84, 0xf3, 0x7e, 0xfa, 0xeb, 0x93, 0x4e, 0xda, 0x1b, 0x41, 0x61, 0xda, 0x0f, 0x39, 0x71,
		0xcd, 0xd6, 0xe4, 0x88, 0x27, 0x9c, 0xaf, 0xd4, 0xda, 0xb0, 0x95, 0x16, 0x68, 0x02, 0xca, 0xc9,
		0xe7, 0xcb, 0xfa, 0xe9, 0x61, 0x1c, 0xc3, 0x52, 0x37, 0xc9, 0xd8, 0xac, 0x46, 0x07, 0x39, 0xea } },
	{ "OSP 0.9.1", "cgame.mp.i386.so", {
		0x67, 0x1e, 0xac, 0x05, 0x79, 0xd1, 0x4d, 0xba, 0x7e, 0x80, 0x63, 0xad, 0x2d, 0x28, 0x32, 0xa0,
		0x39, 0xcd, 0x77, 0xf3, 0x0c, 0xc7, 0x29, 0x96, 0xe1, 0x94, 0xb2, 0x20, 0x0b, 0x91, 0x8d, 0x16,
		0x42, 0x15, 0xa4, 0xb5, 0xd1, 0x94, 0xd4, 0x5e, 0x5e, 0x97, 0xd6, 0xc1, 0x77, 0x60, 0xbe, 0x5a,
		0xc0, 0xf7, 0x1a, 0xb3, 0x0b, 0x62, 0x55, 0xd0, 0xe2, 0xe2, 0x8c, 0xdb, 0x85, 0xf0, 0x95, 0xb4 } },
	{ "OSP 0.9.1", "ui.mp.i386.so", {
		0x57, 0x6b, 0x95, 0x12, 0x5c, 0x63, 0xbd, 0x47, 0xc0, 0xe6, 0xfc, 0x10, 0x89, 0xf8, 0xe3, 0xec,
		0xe8, 0x07, 0xd5, 0x0a, 0xc2, 0x78, 0xaa, 0x30, 0x5d, 0xc9, 0xd9, 0x85, 0x56, 0x6f, 0x79, 0x0e,
		0x58, 0x8d, 0xaa, 0xf2, 0x19, 0x55, 0x26, 0x11, 0x72, 0x06, 0x87, 0x5f, 0x8a, 0x77, 0xfd, 0x39,
		0xdb, 0xb1, 0xa6, 0xb6, 0xc2, 0xc5, 0x48, 0x37, 0x32, 0x51, 0x35, 0x33, 0x93, 0x65, 0xac, 0x90 } }
};

// The Ed25519 public keys of WolfOSP's module signatures. OSP's releases
// are signed this way, so a new one needs no new engine. The private keys
// are kept outside the source tree; misc/osp/wolfosp-sign.py makes keys
// and signs pk3s.
static const byte wolfosp_module_keys[][32] = {
	// WolfOSP signing key 1, made 2026-12-07
	{ 0x0b, 0x53, 0xc6, 0x52, 0xb4, 0x7e, 0x96, 0x65, 0xb0, 0xa7, 0xee, 0xeb, 0x09, 0xaf, 0x25, 0x71,
	  0xff, 0x7c, 0xe2, 0x8b, 0x1b, 0xef, 0x26, 0xc6, 0x10, 0xe0, 0xfe, 0xbb, 0x32, 0xf3, 0xd0, 0x76 }
};
#endif

#endif

#define MAX_SEARCH_PATHS    4096
#define MAX_FILEHASH_SIZE   1024

typedef struct fileInPack_s {
	char                    *name;      // name of the file
	unsigned long pos;                  // file info position in zip
	unsigned long			len;		// uncompress file size
	unsigned long			crc;		// WolfOSP: the zip's CRC-32 of it (FS_FileSource)
	qboolean				damaged;	// WolfOSP: what was read isn't what crc says (FS_NoteDamaged)
	struct  fileInPack_s*   next;       // next file in the hash
} fileInPack_t;

typedef struct {
	char pakPathname[MAX_OSPATH];		    // c:\quake3\baseq3
	char pakFilename[MAX_OSPATH];               // c:\quake3\baseq3\pak0.pk3
	char pakBasename[MAX_OSPATH];               // pak0
	char pakGamename[MAX_OSPATH];               // baseq3
	unzFile handle;                             // handle to zip file
	int checksum;                               // regular checksum
	int pure_checksum;                          // checksum for pure
	int numfiles;                               // number of files in pk3
	int referenced;                             // referenced file flags
	int hashSize;                               // hash table size (power of 2)
	fileInPack_t*   *hashTable;                 // hash table
	fileInPack_t*   buildBuffer;                // buffer with the filenames etc.
	qboolean unused;                            // WolfOSP: an osp-bin not used (FS_PickOspBins)
	int ospRelease;                             // WolfOSP: for an osp-bin, 1 when it is an OSP release
	                                            // (FS_OspBinRelease), -1 when not, 0 not yet looked at
} pack_t;

typedef struct {
	char path[MAX_OSPATH];              // c:\quake3
	char		fullpath[MAX_OSPATH];		// c:\quake3\baseq3
	char gamedir[MAX_OSPATH];           // baseq3
	qboolean	allowUnzippedDLLs;		// whether to load unzipped dlls from directory
} directory_t;

typedef struct searchpath_s {
	struct searchpath_s *next;

	pack_t      *pack;      // only one of pack / dir will be non NULL
	directory_t *dir;
} searchpath_t;

static char fs_gamedir[MAX_OSPATH];         // this will be a single file name with no separators
static cvar_t      *fs_debug;
static cvar_t      *fs_homepath;

#ifdef __APPLE__
// Also search the .app bundle for .pk3 files
static  cvar_t          *fs_apppath;
#endif

#ifndef STANDALONE
static	cvar_t		*fs_steampath;
static	cvar_t		*fs_gogpath;
#endif

static cvar_t      *fs_basepath;
static cvar_t      *fs_basegame;
static cvar_t      *fs_gamedirvar;
static searchpath_t    *fs_searchpaths;
static int fs_readCount;                    // total bytes read
static int fs_loadCount;                    // total files read
static int fs_loadStack;                    // total files in memory
static int fs_packFiles = 0;                    // total number of files in packs

static int fs_checksumFeed;

typedef union qfile_gus {
	FILE*       o;
	unzFile z;
} qfile_gut;

typedef struct qfile_us {
	qfile_gut file;
	qboolean unique;
} qfile_ut;

typedef struct {
	qfile_ut handleFiles;
	qboolean handleSync;
	qboolean writeFailed;	// WolfOSP: FS_Write said so
	qboolean noMemory;		// WolfOSP: to unpack the file of a pk3
	int fileSize;
	int zipFilePos;
	int zipFileLen;
	qboolean zipFile;
	char name[MAX_ZPATH];
} fileHandleData_t;

static fileHandleData_t fsh[MAX_FILE_HANDLES];

// TTimo - show_bug.cgi?id=540
// wether we did a reorder on the current search path when joining the server
static qboolean fs_reordered;

// never load anything from pk3 files that are not present at the server when pure
// ex: when fs_numServerPaks != 0, FS_FOpenFileRead won't load anything outside of pk3 except .cfg .menu .game .dat
static int fs_numServerPaks = 0;
static int fs_serverPaks[MAX_SEARCH_PATHS];                     // checksums

// only used for autodownload, to make sure the client has at least
// all the pk3 files that are referenced at the server side
static int fs_numServerReferencedPaks;
static int fs_serverReferencedPaks[MAX_SEARCH_PATHS];               // checksums
static char     *fs_serverReferencedPakNames[MAX_SEARCH_PATHS];     // pk3 names

// last valid game folder used
char lastValidBase[MAX_OSPATH];
char lastValidComBaseGame[MAX_OSPATH];
char lastValidFsBaseGame[MAX_OSPATH];
char lastValidGame[MAX_OSPATH];

#ifdef FS_MISSING
FILE*       missingFiles = NULL;
#endif

/* C99 defines __func__ */
#if __STDC_VERSION__ < 199901L
#  if __GNUC__ >= 2 || _MSC_VER >= 1300
#    define __func__ __FUNCTION__
#  else
#    define __func__ "(unknown)"
#  endif
#endif

/*
==============
FS_Initialized
==============
*/

qboolean FS_Initialized( void ) {
	return ( fs_searchpaths != NULL );
}

/*
=================
FS_PakIsPure
=================
*/
qboolean FS_PakIsPure( pack_t *pack ) {
	int i;

	// WolfOSP: nothing is taken from an osp-bin that isn't used
	if ( pack->unused ) {
		return qfalse;
	}

	if ( fs_numServerPaks ) {
		for ( i = 0 ; i < fs_numServerPaks ; i++ ) {
			// FIXME: also use hashed file names
			// NOTE TTimo: a pk3 with same checksum but different name would be validated too
			//   I don't see this as allowing for any exploit, it would only happen if the client does manips of its file names 'not a bug'
			if ( pack->checksum == fs_serverPaks[i] ) {
				return qtrue;       // on the approved list
			}
		}
		return qfalse;  // not on the pure server pak list
	}
	return qtrue;
}


/*
=================
FS_LoadStack
return load stack
=================
*/
int FS_LoadStack( void ) {
	return fs_loadStack;
}

/*
================
return a hash value for the filename
================
*/
static long FS_HashFileName( const char *fname, int hashSize ) {
	int i;
	long hash;
	char letter;

	hash = 0;
	i = 0;
	while ( fname[i] != '\0' ) {
		letter = tolower( fname[i] );
		if ( letter == '.' ) {
			break;                          // don't include extension
		}
		if ( letter == '\\' ) {
			letter = '/';                   // damn path names
		}
		if ( letter == PATH_SEP ) {
			letter = '/';                           // damn path names
		}
		hash += (long)( letter ) * ( i + 119 );
		i++;
	}
	hash = ( hash ^ ( hash >> 10 ) ^ ( hash >> 20 ) );
	hash &= ( hashSize - 1 );
	return hash;
}

static fileHandle_t FS_HandleForFile( void ) {
	int i;

	for ( i = 1 ; i < MAX_FILE_HANDLES ; i++ ) {
		if ( fsh[i].handleFiles.file.o == NULL ) {
			return i;
		}
	}
	Com_Error( ERR_DROP, "FS_HandleForFile: none free" );
	return 0;
}

static FILE *FS_FileForHandle( fileHandle_t f ) {
	if ( f < 1 || f >= MAX_FILE_HANDLES ) {
		Com_Error( ERR_DROP, "FS_FileForHandle: out of range" );
	}
	if ( fsh[f].zipFile == qtrue ) {
		Com_Error( ERR_DROP, "FS_FileForHandle: can't get FILE on zip file" );
	}
	if ( !fsh[f].handleFiles.file.o ) {
		Com_Error( ERR_DROP, "FS_FileForHandle: NULL" );
	}

	return fsh[f].handleFiles.file.o;
}

void    FS_ForceFlush( fileHandle_t f ) {
	FILE *file;

	file = FS_FileForHandle( f );
	setvbuf( file, NULL, _IONBF, 0 );
}

/*
============
FS_WriteFailed

WolfOSP: whether something written to F so far didn't get on the disk
============
*/
qboolean FS_WriteFailed( fileHandle_t f ) {
	return ferror( FS_FileForHandle( f ) ) != 0;
}

/*
============
FS_DiskFull

WolfOSP: whether the disk the home folder is on has no room left: a file of
settings, emptied to be written again, would stay empty or be cut short there
============
*/
// more than any of them takes (servercache.dat, 1 MB)
#define DISK_MIN_ROOM	( 2 << 20 )

qboolean FS_DiskFull( void ) {
	long long avail = Sys_DiskFree( fs_homepath->string );

	return avail >= 0 && avail < DISK_MIN_ROOM;
}

/*
================
FS_fplength
================
*/

long FS_fplength(FILE *h)
{
	long		pos;
	long		end;

	pos = ftell(h);
	fseek(h, 0, SEEK_END);
	end = ftell(h);
	fseek(h, pos, SEEK_SET);

	return end;
}

/*
================
FS_filelength

If this is called on a non-unique FILE (from a pak file),
it will return the size of the pak file, not the expected
size of the file.
================
*/
long FS_filelength(fileHandle_t f)
{
	FILE	*h;

	h = FS_FileForHandle(f);
	
	if(h == NULL)
	        return -1;
        else
	        return FS_fplength(h);
}

/*
====================
FS_ReplaceSeparators

Fix things up differently for win/unix/mac
====================
*/
static void FS_ReplaceSeparators( char *path ) {
	char    *s;
	qboolean lastCharWasSep = qfalse;

	for ( s = path ; *s ; s++ ) {
		if ( *s == '/' || *s == '\\' ) {
			if ( !lastCharWasSep ) {
				*s = PATH_SEP;
				lastCharWasSep = qtrue;
			} else {
				memmove (s, s + 1, strlen (s));
			}
		} else {
			lastCharWasSep = qfalse;
		}
	}
}

/*
===================
FS_BuildOSPath

Qpath may have either forward or backwards slashes
===================
*/
char *FS_BuildOSPath( const char *base, const char *game, const char *qpath ) {
	char temp[MAX_OSPATH];
	static char ospath[2][MAX_OSPATH];
	static int toggle;

	toggle ^= 1;        // flip-flop to allow two returns without clash

	if ( !game || !game[0] ) {
		game = fs_gamedir;
	}

	Com_sprintf( temp, sizeof( temp ), "/%s/%s", game, qpath );
	FS_ReplaceSeparators( temp );
	Com_sprintf( ospath[toggle], sizeof( ospath[0] ), "%s%s", base, temp );

	return ospath[toggle];
}


/*
============
FS_CreatePath

Creates any directories needed to store the given filename

WolfOSP: one that can't be made (a full disk) ends the game at its start only,
where the home path is wrong; later it's the file that can't be written
============
*/
qboolean FS_CreatePath( char *OSPath ) {
	char    *ofs;
	char	path[MAX_OSPATH];

	// make absolutely sure that it can't back up the path
	// FIXME: is c: allowed???
	if ( strstr( OSPath, ".." ) || strstr( OSPath, "::" ) ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: refusing to create relative path \"%s\"\n", OSPath );
		return qtrue;
	}

	Q_strncpyz( path, OSPath, sizeof( path ) );
	FS_ReplaceSeparators( path );

	// Skip creation of the root directory as it will always be there
	ofs = strchr( path, PATH_SEP );
	if ( ofs != NULL ) {
		ofs++;
	}

	for (; ofs != NULL && *ofs ; ofs++) {
		if (*ofs == PATH_SEP) {
			// create the directory
			*ofs = 0;
			if (!Sys_Mkdir (path)) {
				if ( com_fullyInitialized ) {
					Com_Printf( S_COLOR_YELLOW "WARNING: the folder %s can't be made. Is the disk full?\n", path );
					return qtrue;
				}
				Com_Error( ERR_FATAL, "FS_CreatePath: failed to create path \"%s\"",
					path );
			}
			*ofs = PATH_SEP;
		}
	}
	return qfalse;
}

/*
=================
FS_CheckFilenameIsMutable

ERR_FATAL if trying to maniuplate a file with the platform library, QVM, or pk3 extension
=================
 */
static void FS_CheckFilenameIsMutable( const char *filename,
		const char *function )
{
	// Check if the filename ends with the library, QVM, or pk3 extension
	if( Sys_DllExtension( filename )
		|| COM_CompareExtension( filename, ".qvm" )
		|| COM_CompareExtension( filename, ".pk3" ) )
	{
		Com_Error( ERR_FATAL, "%s: Not allowed to manipulate '%s' due "
			"to %s extension", function, filename, COM_GetExtension( filename ) );
	}
}

/*
===========
FS_Remove

===========
*/
void FS_Remove( const char *osPath ) {
	FS_CheckFilenameIsMutable( osPath, __func__ );

	remove( osPath );
}

/*
===========
FS_HomeRemove

===========
*/
void FS_HomeRemove( const char *homePath ) {
	FS_CheckFilenameIsMutable( homePath, __func__ );

	remove( FS_BuildOSPath( fs_homepath->string,
			fs_gamedir, homePath ) );
}

/*
================
FS_FileInPathExists

Tests if path and file exists
================
*/
qboolean FS_FileInPathExists(const char *testpath)
{
	FILE *filep;

	filep = Sys_FOpen(testpath, "rb");	

	if(filep)
	{
		fclose(filep);
		return qtrue;
	}
	
	return qfalse;
}

/*
================
FS_FileExists

Tests if the file exists in the current gamedir, this DOES NOT
search the paths.  This is to determine if opening a file to write
(which always goes into the current gamedir) will cause any overwrites.
NOTE TTimo: this goes with FS_FOpenFileWrite for opening the file afterwards
================
*/
qboolean FS_FileExists(const char *file)
{
	return FS_FileInPathExists(FS_BuildOSPath(fs_homepath->string, fs_gamedir, file));
}

/*
================
FS_FileInGameDir

Tests if the file exists loose in the current gamedir, in the home folder or
any install folder, not in the main folder behind it
================
*/
qboolean FS_FileInGameDir( const char *file )
{
	searchpath_t *search;

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		if ( search->dir && !Q_stricmp( search->dir->gamedir, fs_gamedir )
			 && FS_FileInPathExists( FS_BuildOSPath( search->dir->path, search->dir->gamedir, file ) ) ) {
			return qtrue;
		}
	}

	return qfalse;
}

/*
================
FS_SV_FileExists

Tests if the file exists 
================
*/
qboolean FS_SV_FileExists( const char *file )
{
	char *testpath;

	testpath = FS_BuildOSPath( fs_homepath->string, file, "");
	testpath[strlen(testpath)-1] = '\0';

	return FS_FileInPathExists(testpath);
}

/*
===========
FS_SV_FOpenFileWrite

===========
*/
fileHandle_t FS_SV_FOpenFileWrite( const char *filename ) {
	char *ospath;
	fileHandle_t	f;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	ospath = FS_BuildOSPath( fs_homepath->string, filename, "" );
	ospath[strlen(ospath)-1] = '\0';

	f = FS_HandleForFile();
	fsh[f].zipFile = qfalse;

	if ( fs_debug->integer ) {
		Com_Printf( "FS_SV_FOpenFileWrite: %s\n", ospath );
	}

	// WolfOSP: on again (iortcw had it off for its dll extraction, which
	// no longer writes through here): nothing may write a dll, qvm or pk3
	FS_CheckFilenameIsMutable( ospath, __func__ );

	if( FS_CreatePath( ospath ) ) {
		return 0;
	}

	Com_DPrintf( "writing to: %s\n", ospath );
	fsh[f].handleFiles.file.o = Sys_FOpen( ospath, "wb" );

	Q_strncpyz( fsh[f].name, filename, sizeof( fsh[f].name ) );

	fsh[f].handleSync = qfalse;
	if (!fsh[f].handleFiles.file.o) {
		f = 0;
	}
	return f;
}

/*
===========
FS_SV_FOpenFileRead
Search for a file somewhere below the home path then base path
in that order
===========
*/
long FS_SV_FOpenFileRead( const char *filename, fileHandle_t *fp ) {
	char *ospath;
	fileHandle_t f = 0;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	f = FS_HandleForFile();
	fsh[f].zipFile = qfalse;

	Q_strncpyz( fsh[f].name, filename, sizeof( fsh[f].name ) );

	// don't let sound stutter
//	S_ClearSoundBuffer();

	// search homepath
	ospath = FS_BuildOSPath( fs_homepath->string, filename, "" );
	// remove trailing slash
	ospath[strlen( ospath ) - 1] = '\0';

	if ( fs_debug->integer ) {
		Com_Printf( "FS_SV_FOpenFileRead (fs_homepath): %s\n", ospath );
	}

	fsh[f].handleFiles.file.o = Sys_FOpen( ospath, "rb" );
	fsh[f].handleSync = qfalse;
	if (!fsh[f].handleFiles.file.o)
	{
		// If fs_homepath == fs_basepath, don't bother
		if (Q_stricmp(fs_homepath->string,fs_basepath->string))
		{
			// search basepath
			ospath = FS_BuildOSPath( fs_basepath->string, filename, "" );
			ospath[strlen(ospath)-1] = '\0';

			if ( fs_debug->integer )
			{
				Com_Printf( "FS_SV_FOpenFileRead (fs_basepath): %s\n", ospath );
			}

			fsh[f].handleFiles.file.o = Sys_FOpen( ospath, "rb" );
			fsh[f].handleSync = qfalse;
		}

#ifndef STANDALONE
		// Check fs_steampath
		if (!fsh[f].handleFiles.file.o && fs_steampath->string[0])
		{
			ospath = FS_BuildOSPath( fs_steampath->string, filename, "" );
			ospath[strlen(ospath)-1] = '\0';

			if ( fs_debug->integer )
			{
				Com_Printf( "FS_SV_FOpenFileRead (fs_steampath): %s\n", ospath );
			}

			fsh[f].handleFiles.file.o = Sys_FOpen( ospath, "rb" );
			fsh[f].handleSync = qfalse;
		}

		// Check fs_gogpath
		if (!fsh[f].handleFiles.file.o && fs_gogpath->string[0])
		{
			ospath = FS_BuildOSPath( fs_gogpath->string, filename, "" );
			ospath[strlen(ospath)-1] = '\0';

			if ( fs_debug->integer )
			{
				Com_Printf( "FS_SV_FOpenFileRead (fs_gogpath): %s\n", ospath );
			}

			fsh[f].handleFiles.file.o = Sys_FOpen( ospath, "rb" );
			fsh[f].handleSync = qfalse;
		}
#endif


		if ( !fsh[f].handleFiles.file.o )
		{
			f = 0;
		}
	}

	*fp = f;
	if ( f ) {
		return FS_filelength( f );
	}
	return -1;
}


/*
===========
FS_SV_Rename

===========
*/
void FS_SV_Rename( const char *from, const char *to, qboolean safe ) {
	char            *from_ospath, *to_ospath;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	// don't let sound stutter
//	S_ClearSoundBuffer();

	from_ospath = FS_BuildOSPath( fs_homepath->string, from, "" );
	to_ospath = FS_BuildOSPath( fs_homepath->string, to, "" );
	from_ospath[strlen( from_ospath ) - 1] = '\0';
	to_ospath[strlen( to_ospath ) - 1] = '\0';

	if ( fs_debug->integer ) {
		Com_Printf( "FS_SV_Rename: %s --> %s\n", from_ospath, to_ospath );
	}

	if ( safe ) {
		FS_CheckFilenameIsMutable( to_ospath, __func__ );
	} else if ( !COM_CompareExtension( to_ospath, ".pk3" ) ) {
		// WolfOSP: a finished download (nothing else comes here)
		Com_Error( ERR_DROP, "%s is not a pk3 file", to );
	}

	rename(from_ospath, to_ospath);
}




/*
===========
FS_Rename

===========
*/
void FS_Rename( const char *from, const char *to ) {
	char            *from_ospath, *to_ospath;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	// don't let sound stutter
//	S_ClearSoundBuffer();

	from_ospath = FS_BuildOSPath( fs_homepath->string, fs_gamedir, from );
	to_ospath = FS_BuildOSPath( fs_homepath->string, fs_gamedir, to );

	if ( fs_debug->integer ) {
		Com_Printf( "FS_Rename: %s --> %s\n", from_ospath, to_ospath );
	}

	FS_CheckFilenameIsMutable( to_ospath, __func__ );

	rename(from_ospath, to_ospath);
}

/*
==============
FS_FCloseFile

If the FILE pointer is an open pak file, leave it open.

For some reason, other dll's can't just cal fclose()
on files returned by FS_FOpenFile...
==============
*/
void FS_FCloseFile( fileHandle_t f ) {
	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	if ( fsh[f].zipFile == qtrue ) {
		unzCloseCurrentFile( fsh[f].handleFiles.file.z );
		if ( fsh[f].handleFiles.unique ) {
			unzClose( fsh[f].handleFiles.file.z );
		}
		Com_Memset( &fsh[f], 0, sizeof( fsh[f] ) );
		return;
	}

	// we didn't find it as a pak, so close it as a unique file
	if ( fsh[f].handleFiles.file.o ) {
		fclose( fsh[f].handleFiles.file.o );
	}
	Com_Memset( &fsh[f], 0, sizeof( fsh[f] ) );
}

/*
===========
FS_FOpenFileWrite

===========
*/
fileHandle_t FS_FOpenFileWrite( const char *filename ) {
	char            *ospath;
	fileHandle_t f;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	f = FS_HandleForFile();
	fsh[f].zipFile = qfalse;

	ospath = FS_BuildOSPath( fs_homepath->string, fs_gamedir, filename );

	if ( fs_debug->integer ) {
		Com_Printf( "FS_FOpenFileWrite: %s\n", ospath );
	}

	// WolfOSP: on again (iortcw had it off for its dll extraction, which
	// no longer writes through here): a game module, a qvm say, may not
	// write a dll, qvm or pk3 that a later start would load
	FS_CheckFilenameIsMutable( ospath, __func__ );

	if ( FS_CreatePath( ospath ) ) {
		return 0;
	}

	// enabling the following line causes a recursive function call loop
	// when running with +set logfile 1 +set developer 1
	//Com_DPrintf( "writing to: %s\n", ospath );
	fsh[f].handleFiles.file.o = Sys_FOpen( ospath, "wb" );

	Q_strncpyz( fsh[f].name, filename, sizeof( fsh[f].name ) );

	fsh[f].handleSync = qfalse;
	if ( !fsh[f].handleFiles.file.o ) {
		f = 0;
	}
	return f;
}

/*
===========
FS_FOpenFileAppend

===========
*/
fileHandle_t FS_FOpenFileAppend( const char *filename ) {
	char            *ospath;
	fileHandle_t f;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	f = FS_HandleForFile();
	fsh[f].zipFile = qfalse;

	Q_strncpyz( fsh[f].name, filename, sizeof( fsh[f].name ) );

	// don't let sound stutter
//	S_ClearSoundBuffer();

	ospath = FS_BuildOSPath( fs_homepath->string, fs_gamedir, filename );

	if ( fs_debug->integer ) {
		Com_Printf( "FS_FOpenFileAppend: %s\n", ospath );
	}

	FS_CheckFilenameIsMutable( ospath, __func__ );

	if ( FS_CreatePath( ospath ) ) {
		return 0;
	}

	fsh[f].handleFiles.file.o = Sys_FOpen( ospath, "ab" );
	fsh[f].handleSync = qfalse;
	if ( !fsh[f].handleFiles.file.o ) {
		f = 0;
	}
	return f;
}

/*
===========
FS_FCreateOpenPipeFile

===========
*/
fileHandle_t FS_FCreateOpenPipeFile( const char *filename ) {
	char	    		*ospath;
	FILE					*fifo;
	fileHandle_t	f;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	f = FS_HandleForFile();
	fsh[f].zipFile = qfalse;

	Q_strncpyz( fsh[f].name, filename, sizeof( fsh[f].name ) );

	// don't let sound stutter
//	S_ClearSoundBuffer();

	ospath = FS_BuildOSPath( fs_homepath->string, fs_gamedir, filename );

	if ( fs_debug->integer ) {
		Com_Printf( "FS_FCreateOpenPipeFile: %s\n", ospath );
	}

	FS_CheckFilenameIsMutable( ospath, __func__ );

	fifo = Sys_Mkfifo( ospath );
	if( fifo ) {
		fsh[f].handleFiles.file.o = fifo;
		fsh[f].handleSync = qfalse;
	}
	else
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: Could not create new com_pipefile at %s. "
			"com_pipefile will not be used.\n", ospath );
		f = 0;
	}

	return f;
}

/*
===========
FS_FilenameCompare

Ignore case and seprator char distinctions
===========
*/
qboolean FS_FilenameCompare( const char *s1, const char *s2 ) {
	int c1, c2;

	do {
		c1 = *s1++;
		c2 = *s2++;

		if ( c1 >= 'a' && c1 <= 'z' ) {
			c1 -= ( 'a' - 'A' );
		}
		if ( c2 >= 'a' && c2 <= 'z' ) {
			c2 -= ( 'a' - 'A' );
		}

		if ( c1 == '\\' || c1 == ':' ) {
			c1 = '/';
		}
		if ( c2 == '\\' || c2 == ':' ) {
			c2 = '/';
		}

		if ( c1 != c2 ) {
			return qtrue;      // strings not equal
		}
	} while ( c1 );

	return qfalse;       // strings are equal
}

/*
===========
FS_IsExt

Return qtrue if ext matches file extension filename
===========
*/

qboolean FS_IsExt(const char *filename, const char *ext, int namelen)
{
	int extlen;

	extlen = strlen(ext);

	if(extlen > namelen)
		return qfalse;

	filename += namelen - extlen;

	return !Q_stricmp(filename, ext);
}

/*
===========
FS_IsDemoExt

Return qtrue if filename has a demo extension
===========
*/

qboolean FS_IsDemoExt(const char *filename, int namelen)
{
	char *ext_test;
	int index, protocol;

	ext_test = strrchr(filename, '.');
	if(ext_test && !Q_stricmpn(ext_test + 1, DEMOEXT, ARRAY_LEN(DEMOEXT) - 1))
	{
		protocol = atoi(ext_test + ARRAY_LEN(DEMOEXT));

		if(protocol == com_protocol->integer)
			return qtrue;

#ifdef LEGACY_PROTOCOL
                if(protocol == com_legacyprotocol->integer)
                        return qtrue;
#endif

		for(index = 0; demo_protocols[index]; index++)
		{
			if(demo_protocols[index] == protocol)
			return qtrue;
		}
	}

	return qfalse;
}

/*
===========
FS_ShiftedStrStr
===========
*/
char *FS_ShiftedStrStr( const char *string, const char *substring, int shift ) {
	char buf[MAX_STRING_TOKENS];
	int i;

	for ( i = 0; substring[i]; i++ ) {
		buf[i] = substring[i] + shift;
	}
	buf[i] = '\0';
	return strstr( string, buf );
}

/*
==========
FS_ShiftStr
perform simple string shifting to avoid scanning from the exe
==========
*/
char *FS_ShiftStr( const char *string, int shift ) {
	static char buf[MAX_STRING_CHARS];
	int i,l;

	l = strlen( string );
	for ( i = 0; i < l; i++ ) {
		buf[i] = string[i] + shift;
	}
	buf[i] = '\0';
	return buf;
}


/*
===========
FS_MarkPakReferenced

Marks PAK as used for FILENAME, read from it: the pure checks and the
downloads go by the pk3s used. WolfOSP: out of FS_FOpenFileReadDir, for
FS_FileSource too.
===========
*/
static void FS_MarkPakReferenced( pack_t *pak, const char *filename ) {
	int len = strlen( filename );

	// Mark the pak as having been referenced and mark specifics on cgame and ui.
	// Shaders, txt, and arena files by themselves do not count as a reference as 
	// these are loaded from all pk3s 
	if (!(pak->referenced & FS_GENERAL_REF))
	{
		if(!FS_IsExt(filename, ".shader", len) &&
		   !FS_IsExt(filename, ".txt", len) &&
		   !FS_IsExt(filename, ".cfg", len) &&
		   !FS_IsExt(filename, ".config", len) &&
		   !FS_IsExt(filename, ".bot", len) &&
		   !FS_IsExt(filename, ".arena", len) &&
		   !FS_IsExt(filename, ".menu", len) &&
//		   Q_stricmp(filename, "vm/qagame.qvm") != 0 && // Commented out for now
		   !strstr(filename, "levelshots"))
		{
			pak->referenced |= FS_GENERAL_REF;
		}
	}

	if(strstr(filename, Sys_GetDLLName( "cgame" )))
		pak->referenced |= FS_CGAME_REF;

	if(strstr(filename, Sys_GetDLLName( "ui" )))
		pak->referenced |= FS_UI_REF;

	if(strstr(filename, "cgame.mp.qvm"))
		pak->referenced |= FS_CGAME_REF;

	if(strstr(filename, "ui.mp.qvm"))
		pak->referenced |= FS_UI_REF;
}

/*
===========
FS_FindInPack

WolfOSP: FILENAME's entry in PACK, case and separator insensitive, or NULL
===========
*/
static fileInPack_t *FS_FindInPack( const pack_t *pack, const char *filename ) {
	fileInPack_t *pakFile = pack->hashTable[FS_HashFileName( filename, pack->hashSize )];

	while ( pakFile && FS_FilenameCompare( pakFile->name, filename ) ) {
		pakFile = pakFile->next;
	}
	return pakFile;
}

/*
===========
FS_RefusedName

WolfOSP: whether FILENAME, without a leading slash, is never read: one that
could back up the path (the searchpaths guarantee that something is always
prepended, so "c:" and "//limbo" are no worry), or, once the game has started,
the CD key's file, which is only for the functions made for it
===========
*/
static qboolean FS_RefusedName( const char *filename ) {
	return strstr( filename, ".." ) || strstr( filename, "::" ) ||
		( com_fullyInitialized && strstr( filename, "rtcwkey" ) );
}

/*
===========
FS_PureReadsFolder

WolfOSP: whether a pure server lets FILENAME be read from a folder, not only
from its pk3s
===========
*/
static qboolean FS_PureReadsFolder( const char *filename ) {
	int len = strlen( filename );

	return FS_IsExt( filename, ".cfg", len ) ||		// for config files
		FS_IsExt( filename, ".menu", len ) ||		// menu files
		FS_IsExt( filename, ".game", len ) ||		// menu files
		FS_IsExt( filename, ".dat", len ) ||		// for journal files
		FS_IsDemoExt( filename, len );				// demos
}

/*
===========
FS_FOpenFileReadDir

Tries opening file "filename" in searchpath "search"
Returns filesize and an open FILE pointer.
===========
*/
// see FS_FOpenFileRead_Filtered
static int fs_filter_flag = 0;

long FS_FOpenFileReadDir(const char *filename, searchpath_t *search, fileHandle_t *file, qboolean uniqueFILE, qboolean unpure)
{
	pack_t		*pak;
	fileInPack_t	*pakFile;
	directory_t	*dir;
	char		*netpath;
	FILE		*filep;
	int			len;
	int			err;

	if(filename == NULL)
		Com_Error(ERR_FATAL, "FS_FOpenFileRead: NULL 'filename' parameter passed");

	// qpaths are not supposed to have a leading slash
	if(filename[0] == '/' || filename[0] == '\\')
		filename++;

	if(FS_RefusedName(filename))
	{
		if(file == NULL)
			return qfalse;

		*file = 0;
		return -1;
	}

	// WolfOSP: an osp-bin that isn't used (FS_PickOspBins) holds nothing,
	// also for a look whether a file is there, and when the caller reads
	// unpure too (unpure qtrue)
	if(search->pack && search->pack->unused)
	{
		if(file == NULL)
			return qfalse;

		*file = 0;
		return -1;
	}

	if(file == NULL)
	{
		// just wants to see if file is there

		// is the element a pak file?
		if(search->pack)
		{
			pakFile = FS_FindInPack(search->pack, filename);

			if(pakFile && !(fs_filter_flag & FS_EXCLUDE_PK3))
			{
				// It's not nice, but legacy code depends
				// on positive value if file exists no matter
				// what size
				return pakFile->len ? pakFile->len : 1;
			}
		}
		else if(search->dir && !(fs_filter_flag & FS_EXCLUDE_DIR))
		{
			dir = search->dir;
		
			netpath = FS_BuildOSPath(dir->path, dir->gamedir, filename);
			filep = Sys_FOpen(netpath, "rb");

			if(filep)
			{
			        len = FS_fplength(filep);
				fclose(filep);
				
				if(len)
        				return len;
                                else
                                        return 1;
			}
		}
		
		return 0;
	}

	*file = FS_HandleForFile();
	fsh[*file].handleFiles.unique = uniqueFILE;
	
	// is the element a pak file?
	if(search->pack)
	{
		pak = search->pack;
		pakFile = FS_FindInPack(pak, filename);

		// disregard if it doesn't match one of the allowed pure pak files
		if(pakFile && !(fs_filter_flag & FS_EXCLUDE_PK3) && (unpure || FS_PakIsPure(pak)))
		{
			len = strlen(filename);

			FS_MarkPakReferenced( pak, filename );

			// DHM -- Nerve :: Don't allow singleplayer maps to be loaded from pak0
			if ( Q_stricmp( filename + len - 4, ".bsp" ) == 0 &&
				 Q_stricmp( pak->pakBasename, "pak0" ) == 0 ) {

				*file = 0;
				return -1;
			}

			if(uniqueFILE)
			{
				// open a new file on the pakfile
				fsh[*file].handleFiles.file.z = unzOpen(pak->pakFilename);

				if(fsh[*file].handleFiles.file.z == NULL)
					Com_Error(ERR_FATAL, "Couldn't open %s", pak->pakFilename);
			}
			else
				fsh[*file].handleFiles.file.z = pak->handle;

			Q_strncpyz(fsh[*file].name, filename, sizeof(fsh[*file].name));
			fsh[*file].zipFile = qtrue;

			// set the file position in the zip file (also sets the current file info)
			unzSetOffset(fsh[*file].handleFiles.file.z, pakFile->pos);

			// open the file in the zip
			err = unzOpenCurrentFile(fsh[*file].handleFiles.file.z);
			fsh[*file].noMemory = err == Z_MEM_ERROR || err == UNZ_INTERNALERROR;
			fsh[*file].zipFilePos = pakFile->pos;
			fsh[*file].zipFileLen = pakFile->len;

			if(fs_debug->integer)
			{
				Com_Printf("FS_FOpenFileRead: %s (found in '%s')\n",
					filename, pak->pakFilename);
			}

			return pakFile->len;
		}
	}
	else if(search->dir && !(fs_filter_flag & FS_EXCLUDE_DIR))
	{
		// check a file in the directory tree

		// if we are running restricted, the only files we
		// will allow to come from the directory are .cfg files
		// FIXME TTimo I'm not sure about the fs_numServerPaks test
		// if you are using FS_ReadFile to find out if a file exists,
		//   this test can make the search fail although the file is in the directory
		// I had the problem on https://zerowing.idsoftware.com/bugzilla/show_bug.cgi?id=8
		// turned out I used FS_FileExists instead
		if(!unpure && fs_numServerPaks && !FS_PureReadsFolder(filename))
		{
			*file = 0;
			return -1;
		}

		dir = search->dir;

		netpath = FS_BuildOSPath(dir->path, dir->gamedir, filename);
		filep = Sys_FOpen(netpath, "rb");

		if (filep == NULL)
		{
			*file = 0;
                        return -1;
		}

		Q_strncpyz(fsh[*file].name, filename, sizeof(fsh[*file].name));
		fsh[*file].zipFile = qfalse;
		
		if(fs_debug->integer)
		{
			Com_Printf("FS_FOpenFileRead: %s (found in '%s%c%s')\n", filename,
				dir->path, PATH_SEP, dir->gamedir);
		}

		fsh[*file].handleFiles.file.o = filep;
		return FS_fplength(filep);
	}

	*file = 0;
	return -1;
}

/*
===========
FS_FOpenFileRead

Finds the file in the search path.
Returns filesize and an open FILE pointer.
Used for streaming data out of either a
separate file or a ZIP file.
===========
*/
long FS_FOpenFileRead(const char *filename, fileHandle_t *file, qboolean uniqueFILE)
{
	searchpath_t *search;
	long len;
	qboolean isLocalConfig, isStartConfig;

	if(!fs_searchpaths)
		Com_Error(ERR_FATAL, "Filesystem call made without initialization");

	isLocalConfig = !strcmp(filename, "autoexec.cfg") || !strcmp(filename, Q3CONFIG_CFG) || !strcmp(filename, Com_ConfigFile());
	// WolfOSP: and default.cfg and language.cfg, which the game runs at every
	// start and game folder change too (Com_ExecuteCfg), only outside of pk3
	// files or in RtCW's own: any other can be a server's download
	isStartConfig = !Q_stricmp(com_basegame->string, BASEGAME) &&
		(!Q_stricmp(filename, "default.cfg") || !Q_stricmp(filename, "language.cfg"));
	for(search = fs_searchpaths; search; search = search->next)
	{
		// autoexec.cfg and wolfconfig_mp.cfg can only be loaded outside of pk3 files.
		if (isLocalConfig && search->pack)
			continue;
		if (isStartConfig && search->pack && !FS_idPak(va("%s/%s", search->pack->pakGamename,
				search->pack->pakBasename), BASEGAME, NUM_ID_PAKS))
			continue;

	        len = FS_FOpenFileReadDir(filename, search, file, uniqueFILE, qfalse);
	        
	        if(file == NULL)
	        {
	                if(len > 0)
	                        return len;
	        }
	        else
	        {
	                if(len >= 0 && *file)
	                        return len;
	        }
	        
	}
	
#ifdef FS_MISSING
	if(missingFiles)
		fprintf(missingFiles, "%s\n", filename);
#endif

	if(file)
	{
		*file = 0;
		return -1;
	}
	else
	{
		// When file is NULL, we're querying the existance of the file
		// If we've got here, it doesn't exist
		return 0;
	}
}

int FS_FOpenFileRead_Filtered( const char *qpath, fileHandle_t *file, qboolean uniqueFILE, int filter_flag ) {
	int ret;

	fs_filter_flag = filter_flag;
	ret = FS_FOpenFileRead( qpath, file, uniqueFILE );
	fs_filter_flag = 0;

	return ret;
}

/*
=================
FS_FindVM

Find a suitable VM file in search path order.

In each searchpath try:
 - open DLL file
 - open QVM file if QVM loading enabled (WolfOSP: a qagame's only, see
   FS_UncheckedModuleAllowed)

write found DLL or QVM to "found" and return VMI_NATIVE if DLL, VMI_COMPILED if QVM
Return the searchpath in "startSearch".
=================
*/

#if !defined( DEDICATED ) && !defined( STANDALONE )
static qboolean FS_CL_ExtractTrustedFromPakFile( searchpath_t *search, const char *fullpath, const char *filename );
#endif

// WolfOSP: why the last module search turned a module down ("" when none)
static char fs_moduleRefusal[MAX_STRING_CHARS];

/*
=================
FS_UncheckedModuleAllowed

WolfOSP: a cgame or ui is run only as a dll from a pak (a known
release's, or signed), checked and extracted again every time it is
loaded: never a dll found loose in a game folder, which may be one an
earlier OSP extracted there (an OSP update would then not take effect at
the menus, or on a server that isn't pure), or one something else put
there, which no one checked; and never a qvm, loose or in a pak (OSP has
none). A qagame, the server's own, may be loose, as OSP ships it, or a qvm.
=================
*/
static qboolean FS_UncheckedModuleAllowed( const char *name ) {
#ifndef STANDALONE
	return !Q_stricmp( name, "qagame" );
#else
	return qtrue;
#endif
}

const char *FS_ModuleRefusal( void ) {
	return fs_moduleRefusal;
}

#ifndef DEDICATED
/*
=================
FS_StockModulesProblem

WolfOSP: why RtCW 1.41's own cgame and ui, the game and menus of a server
that doesn't run OSP, can't be run from main/mp_bin.pk3
=================
*/
const char *FS_StockModulesProblem( void ) {
	searchpath_t *search;

	for ( search = fs_searchpaths; search; search = search->next ) {
		if ( search->pack && !Q_stricmp( search->pack->pakGamename, BASEGAME )
				&& !Q_stricmp( search->pack->pakBasename, "mp_bin" ) ) {
			if ( !FS_PakIsPure( search->pack ) ) {
				return "is not one of the files this pure server allows";
			}
			return "can't be loaded (the console says why)";
		}
	}
	return "is missing: copy it from RtCW 1.41's main folder";
}
#endif

// the game folder a search path is in
static const char *FS_SearchGameName( const searchpath_t *search ) {
	return search->pack ? search->pack->pakGamename : search->dir->gamedir;
}

/*
=================
FS_PakAnySystemDll

WolfOSP: the first dll of the module in a pak's root for any system,
this one's included (name_mp_<arch>.dll, name.mp.<arch>.so or .dylib),
or NULL. FS_FindVM asks it of a pak that holds none for this system;
the dedicated and STANDALONE FS_OspBinRelease asks whether a pak holds
the module at all.
=================
*/
static const char *FS_PakAnySystemDll( const pack_t *pack, const char *name ) {
	char winPrefix[MAX_QPATH], unixPrefix[MAX_QPATH];
	int i;

	Com_sprintf( winPrefix, sizeof( winPrefix ), "%s_mp_", name );
	Com_sprintf( unixPrefix, sizeof( unixPrefix ), "%s.mp.", name );

	for ( i = 0; i < pack->numfiles; i++ ) {
		const char *file = pack->buildBuffer[i].name;

		if ( !file || strchr( file, '/' ) ) {
			continue;
		}
		if ( ( !Q_stricmpn( file, winPrefix, strlen( winPrefix ) ) && COM_CompareExtension( file, ".dll" ) )
				|| ( !Q_stricmpn( file, unixPrefix, strlen( unixPrefix ) )
				&& ( COM_CompareExtension( file, ".so" ) || COM_CompareExtension( file, ".dylib" ) ) ) ) {
			return file;
		}
	}
	return NULL;
}

/*
=================
FS_RefuseUnloadedDll

WolfOSP: a cgame dll that FS_FindVM took from a pak (a known release's,
or signed) and that the system then could not load is, like a cgame that
isn't trusted, not swapped for another folder's (main's stock one, which
can't play the server's game). qtrue, with FS_ModuleRefusal saying why,
when the module search is to stop there.
=================
*/
qboolean FS_RefuseUnloadedDll( void *startSearch, const char *name, const char *dllPath ) {
#ifndef STANDALONE
	searchpath_t *search = startSearch;

	if ( Q_stricmp( name, "cgame" ) || !search || !search->pack ) {
		return qfalse;
	}
	Com_sprintf( fs_moduleRefusal, sizeof( fs_moduleRefusal ), "%s in %s/%s.pk3 cannot be loaded "
		"from %s (the console says why)", Sys_GetDLLName( name ), search->pack->pakGamename,
		search->pack->pakBasename, dllPath );
	return qtrue;
#else
	return qfalse;
#endif
}

#ifndef DEDICATED
/*
=================
FS_PakMayHoldModule

WolfOSP: whether a module no one checked may be run from a pk3. One in the home
folder may be a server's download. A normal client runs none at all: its cgame
and ui are checked (FS_CL_ExtractTrustedFromPakFile), and a qagame comes as a
file of its own.
=================
*/
static qboolean FS_PakMayHoldModule( const pack_t *pack ) {
#ifdef STANDALONE
	int len = strlen( fs_homepath->string );

	while ( len > 0 && ( fs_homepath->string[len - 1] == '/' || fs_homepath->string[len - 1] == '\\' ) ) {
		len--;
	}
	if ( len > 0 && !Q_stricmpn( pack->pakFilename, fs_homepath->string, len )
			&& ( pack->pakFilename[len] == '/' || pack->pakFilename[len] == '\\' ) ) {
		return qfalse;
	}
	return qtrue;
#else
	return qfalse;
#endif
}
#endif

int FS_FindVM(void **startSearch, char *found, int foundlen, const char *name, qboolean unpure, int enableQvm)
{
	searchpath_t *search, *lastSearch;
	directory_t *dir;
	pack_t *pack;
	char dllName[MAX_OSPATH], qvmName[MAX_OSPATH];
	char *netpath;
	// WolfOSP: a cgame turned down only if the rest of its game folder
	// holds no trusted one (with no pure server, or one a pak holds only as
	// a qvm or for another system), and why
	searchpath_t *refused = NULL;
	char refusal[MAX_STRING_CHARS];

	if(!fs_searchpaths)
		Com_Error(ERR_FATAL, "Filesystem call made without initialization");

	// WolfOSP: also when qvms aren't enabled, as a cgame that comes as a
	// qvm only is turned down
	Com_sprintf(qvmName, sizeof(qvmName), "vm/%s.mp.qvm", name);

	Q_strncpyz(dllName, Sys_GetDLLName(name), sizeof(dllName));

	lastSearch = *startSearch;
	if(*startSearch == NULL)
	{
		search = fs_searchpaths;
		fs_moduleRefusal[0] = 0;
	}
	else
		search = lastSearch->next;
        
	while(search)
	{
		// WolfOSP: the rest of the folder that held a cgame that isn't
		// trusted has no trusted one either
		if(refused && Q_stricmp(FS_SearchGameName(search), FS_SearchGameName(refused)))
			break;

		if(search->dir && (unpure || !Q_stricmp(name, "qagame")))
		{
			dir = search->dir;

			netpath = FS_BuildOSPath(dir->path, dir->gamedir, dllName);

			if(enableQvm && FS_UncheckedModuleAllowed(name)
					&& FS_FOpenFileReadDir(qvmName, search, NULL, qfalse, unpure) > 0)
			{
				*startSearch = search;
				return VMI_COMPILED;
			}

			if(dir->allowUnzippedDLLs && FS_UncheckedModuleAllowed(name) && FS_FileInPathExists(netpath))
			{
				Q_strncpyz(found, netpath, foundlen);
				*startSearch = search;
				
				return VMI_NATIVE;
			}
		}
		else if(search->pack)
		{
			pack = search->pack;

		        if(lastSearch && lastSearch->pack)
		        {
		                // make sure we only try loading one VM file per game dir
		                // i.e. if VM from pak7.pk3 fails we won't try one from pak6.pk3
		                
		                if(!FS_FilenameCompare(lastSearch->pack->pakPathname, pack->pakPathname))
                                {
                                        search = search->next;
                                        continue;
                                }
		        }

			if(enableQvm && FS_UncheckedModuleAllowed(name)
#ifndef DEDICATED
					&& FS_PakMayHoldModule(pack)
#endif
					&& FS_FOpenFileReadDir(qvmName, search, NULL, qfalse, unpure) > 0)
			{
				*startSearch = search;

				return VMI_COMPILED;
			}

#ifndef DEDICATED
			// extract the dlls from the mp_bin.pk3 so
			// that they can be referenced
			if (Q_stricmp(name, "qagame"))
			{
				netpath = FS_BuildOSPath(fs_homepath->string, pack->pakGamename, dllName);
#ifndef STANDALONE
				// WolfOSP: a pak's dll is looked at only in a pak the
				// server lists when it is pure (FS_PakIsPure: FS_ReadFileDir
				// checks that, FS_FOpenFileReadDir without a handle doesn't),
				// and extracted only when it is trusted
				qboolean pure = FS_PakIsPure(pack), trusted = qfalse;

				if (pure && FS_FOpenFileReadDir(dllName, search, NULL, qfalse, unpure) > 0)
				{
					trusted = FS_CL_ExtractTrustedFromPakFile(search, netpath, dllName);

					// and a cgame that isn't trusted, or can't be extracted,
					// is not swapped for another folder's (main's stock one,
					// which can't play the server's game): the client is
					// turned away, and says why. A ui is: the menus must
					// show why.
					if (!trusted && !Q_stricmp(name, "cgame"))
					{
						// A pure server's paks are the server's choice, and
						// the first dll is the one; with none (sv_pure 0, a
						// demo) the folder's other paks may hold a trusted
						// one, so the first refusal stands only if none does
						if (fs_numServerPaks)
						{
							*startSearch = search;
							return FS_VM_REFUSED;
						}
						if (!refused)
						{
							refused = search;
							Q_strncpyz(refusal, fs_moduleRefusal, sizeof(refusal));
						}
					}
				}
				// A cgame or ui that a pak holds only as a qvm
				// (FS_UncheckedModuleAllowed), or only for another system,
				// is not run, as if it weren't there; but then, with no
				// other pak of the folder holding a trusted dll, a cgame
				// isn't taken from another folder either (main's stock one
				// can't play the mod's game): the client is turned away,
				// and says why
				else if (pure)
				{
					const char *other = NULL;
					char why[MAX_STRING_CHARS];

					if (FS_FOpenFileReadDir(qvmName, search, NULL, qfalse, unpure) > 0)
					{
						other = qvmName;
						Q_strncpyz(why, "is a QVM, which WolfOSP does not run", sizeof(why));
					}
					else if ((other = FS_PakAnySystemDll(pack, name)) != NULL)
						Com_sprintf(why, sizeof(why), "is for another system, and the pk3 has no %s", dllName);

					if (other)
					{
						Com_Printf(S_COLOR_YELLOW "%s in %s %s\n", other, pack->pakFilename, why);
						if (!refused && !Q_stricmp(name, "cgame"))
						{
							refused = search;
							Com_sprintf(refusal, sizeof(refusal), "%s in %s/%s.pk3 %s", other,
								pack->pakGamename, pack->pakBasename, why);
						}
					}
				}

				if (trusted)
#else
				if (FS_PakMayHoldModule(pack)
						&& FS_FOpenFileReadDir(dllName, search, NULL, qfalse, unpure) > 0
						&& FS_CL_ExtractFromPakFile(search, netpath, dllName, NULL))
#endif
				{
					Com_Printf( "Loading %s dll from %s\n", name, pack->pakFilename );
					Q_strncpyz(found, netpath, foundlen);
					*startSearch = search;
					fs_moduleRefusal[0] = 0;

					return VMI_NATIVE;
				}
			}
#endif
		}
		
		search = search->next;
	}

	if(refused)
	{
		Q_strncpyz(fs_moduleRefusal, refusal, sizeof(fs_moduleRefusal));
		*startSearch = refused;
		return FS_VM_REFUSED;
	}

	return -1;
}

// TTimo
// relevant to client only
#if !defined( DEDICATED )
#if defined( __linux__ ) && defined( __i386__ )
/*
=================
FS_AddStackHeader

WolfOSP: a copy of an i386 module with the program header that says its stack
needn't be executable (PT_GNU_STACK), or NULL when it has one or isn't a
module of that kind. The compilers of 2001 and 2002 wrote none, so RtCW
1.41's and OSP 0.9's modules count as needing an executable stack, which they
don't, and glibc 2.41 and later refuse to load them. The program headers,
with the new one, go at the end: the rest of the file stays as it was.
=================
*/
static byte *FS_AddStackHeader( const byte *data, int *length ) {
	Elf32_Ehdr eh;
	Elf32_Phdr ph;
	byte *out;
	int i, size, end;

	if ( *length < sizeof( eh ) ) {
		return NULL;
	}
	memcpy( &eh, data, sizeof( eh ) );
	size = eh.e_phnum * sizeof( ph );
	if ( memcmp( eh.e_ident, ELFMAG, SELFMAG ) || eh.e_ident[EI_CLASS] != ELFCLASS32
			|| eh.e_ident[EI_DATA] != ELFDATA2LSB || eh.e_phentsize != sizeof( ph )
			|| eh.e_phoff > *length || size > *length - eh.e_phoff ) {
		return NULL;
	}
	for ( i = 0; i < eh.e_phnum; i++ ) {
		memcpy( &ph, data + eh.e_phoff + i * sizeof( ph ), sizeof( ph ) );
		// with a PT_PHDR the headers must stay where they are
		if ( ph.p_type == PT_GNU_STACK || ph.p_type == PT_PHDR ) {
			return NULL;
		}
	}

	// a page of its own: in the last one of a segment, the headers would be
	// cleared with the module's uninitialized data
	end = PAD( *length, 4096 );
	out = Z_Malloc( end + size + sizeof( ph ) );	// zeroed
	memcpy( out, data, *length );
	memcpy( out + end, data + eh.e_phoff, size );
	memset( &ph, 0, sizeof( ph ) );
	ph.p_type = PT_GNU_STACK;
	ph.p_flags = PF_R | PF_W;
	ph.p_align = 16;
	memcpy( out + end + size, &ph, sizeof( ph ) );
	eh.e_phoff = end;
	eh.e_phnum++;
	memcpy( out, &eh, sizeof( eh ) );
	*length = end + size + sizeof( ph );
	return out;
}
#endif

/*
==================
FS_CL_WriteIfChanged

Makes the file at fullpath hold the length bytes at data, leaving it alone
when it already does (a loaded dll may be locked). -1 when that fails, 0
when the file already held them, 1 when it was written.
==================
*/
static int FS_CL_WriteIfChanged( const char *fullpath, const byte *data, int length ) {
	char path[MAX_OSPATH];
	FILE *f;
	byte *old;
	long oldLength;
	qboolean same;
	size_t n;

	// if we have a local file, we need to compare the two
	f = Sys_FOpen( fullpath, "rb" );
	if ( f ) {
		same = qfalse;
		fseek( f, 0, SEEK_END );
		oldLength = ftell( f );
		fseek( f, 0, SEEK_SET );
		if ( oldLength == length ) {
			old = Z_Malloc( length + 1 );
			same = fread( old, 1, length, f ) == (size_t)length
				&& !memcmp( old, data, length );
			Z_Free( old );
		}
		fclose( f );
		if ( same ) {
			return 0;
		}
	}

	// write fullpath itself, the file the caller loads
	Com_DPrintf( "FS_CL_WriteIfChanged: writing '%s'\n", fullpath );
	Q_strncpyz( path, fullpath, sizeof( path ) );
	if ( FS_CreatePath( path ) ) {
		return -1;
	}
#ifndef _WIN32
	// a new file, not new bytes in the old one: another WolfOSP that had it
	// loaded crashed. Windows doesn't let a loaded one be written
	remove( fullpath );
#endif
	f = Sys_FOpen( fullpath, "wb" );
	if ( !f ) {
		Com_Printf( S_COLOR_YELLOW "Failed to open %s\n", fullpath );
		return -1;
	}
	n = fwrite( data, 1, length, f );
	if ( fclose( f ) != 0 || n != (size_t)length ) {
		Com_Printf( S_COLOR_YELLOW "Failed to write %s\n", fullpath );
		remove( fullpath );
		return -1;
	}
	return 1;
}

/*
==================
FS_CL_WriteExtracted

Writes a dll taken from a pak to fullpath: FS_CL_WriteIfChanged, with the
header old Linux modules need to load on newer systems
==================
*/
static int FS_CL_WriteExtracted( const char *fullpath, const byte *data, int length ) {
#if defined( __linux__ ) && defined( __i386__ )
	byte *fixed = FS_AddStackHeader( data, &length );

	if ( fixed ) {
		int written = FS_CL_WriteIfChanged( fullpath, fixed, length );

		Z_Free( fixed );
		return written;
	}
#endif
	return FS_CL_WriteIfChanged( fullpath, data, length );
}

/*
==================
FS_CL_ExtractFromPakFile

NERVE - SMF - Extracts the latest file from a pak file.

Compares packed file against extracted file. If no differences, does not copy.
This is necessary for exe/dlls which may or may not be locked.

NOTE TTimo:
  fullpath gives the full OS path to the dll that will potentially be loaded
	on win32 it's always in fs_basepath/<fs_game>/
	on linux it can be in fs_homepath/<fs_game>/ or fs_basepath/<fs_game>/
  the dll is extracted to fullpath itself if needed (FS_FindVM passes
  fs_homepath/<the pak's game folder>/<dll>)

  the return value doesn't tell wether file was extracted or not, it just says wether it's ok to continue
  (i.e. either the right file was extracted successfully, or it was already present)

  cvar_lastVersion is the optional name of a CVAR_ARCHIVE used to store the wolf version for the last extracted .so
  show_bug.cgi?id=463

==================
*/
qboolean FS_CL_ExtractFromPakFile( void *searchpath, const char *fullpath, const char *filename, const char *cvar_lastVersion ) {
	int srcLength;
	unsigned char   *srcData;
	int written;

	// read in compressed file
	srcLength = FS_ReadFileDir(filename, searchpath, qfalse, (void **)&srcData);

	// if its not in the pak, we bail
	if ( srcLength == -1 ) {
		return qfalse;
	}

	written = FS_CL_WriteExtracted( fullpath, srcData, srcLength );
	FS_FreeFile( srcData );

	if ( written < 0 ) {
		return qfalse;
	}

#ifdef __linux__
	// show_bug.cgi?id=463
	// need to keep track of what versions we extract
	if ( written && cvar_lastVersion ) {
		Cvar_Set( cvar_lastVersion, Cvar_VariableString( "version" ) );
	}
#endif

	return qtrue;
}

#ifndef STANDALONE
#define WOLFOSP_SIG_FILE	"wolfosp.sig"
#define WOLFOSP_SIG_HEADER	"WolfOSP signatures 1"
// what is signed: this, a 0 byte, the module's name, a 0 byte, its contents
#define WOLFOSP_SIG_PREFIX	"WolfOSP module 1"
// no game module comes near this (OSP's are under 2 MB); it stops a bad pak
// from making the client read a huge file to find it isn't trusted
#define WOLFOSP_MAX_MODULE	( 16 * 1024 * 1024 )
// a signature file holds a line for each module (two lines for OSP); this is
// far above that, and stops a bad pak from making the client read a huge one
#define WOLFOSP_SIG_MAX_FILE	( 64 * 1024 )

static int FS_HexDigit( char c ) {
	if ( c >= '0' && c <= '9' ) {
		return c - '0';
	}
	if ( c >= 'a' && c <= 'f' ) {
		return c - 'a' + 10;
	}
	if ( c >= 'A' && c <= 'F' ) {
		return c - 'A' + 10;
	}
	return -1;
}

/*
==================
FS_CL_FindModuleSignature

Looks in a wolfosp.sig text for filename's line: "NAME HEX-SIGNATURE" (NAME
matched without case). On success puts NAME as written there, which is what
was signed, in name and the signature in sig.
==================
*/
static qboolean FS_CL_FindModuleSignature( const char *text, const char *filename, char *name, int nameSize, byte *sig ) {
	const char *line, *p, *end;
	char word[MAX_QPATH];
	int len, i, hi, lo;

	// the first line says what the file is
	len = strlen( WOLFOSP_SIG_HEADER );
	if ( Q_strncmp( text, WOLFOSP_SIG_HEADER, len )
			|| ( text[len] != '\n' && text[len] != '\r' ) ) {
		return qfalse;
	}

	for ( line = strchr( text, '\n' ); line; line = strchr( line, '\n' ) ) {
		line++;
		p = line;
		while ( *p == ' ' || *p == '\t' ) {
			p++;
		}
		for ( end = p; *end && *end != ' ' && *end != '\t' && *end != '\r' && *end != '\n'; end++ ) {
		}
		if ( end == p || end - p >= sizeof( word ) || end - p >= nameSize ) {
			continue;
		}
		Com_Memcpy( word, p, end - p );
		word[end - p] = 0;
		if ( Q_stricmp( word, filename ) ) {
			continue;
		}

		p = end;
		while ( *p == ' ' || *p == '\t' ) {
			p++;
		}
		for ( i = 0; i < 64; i++ ) {
			hi = FS_HexDigit( p[i * 2] );
			lo = hi < 0 ? -1 : FS_HexDigit( p[i * 2 + 1] );
			if ( lo < 0 ) {
				break;
			}
			sig[i] = ( hi << 4 ) | lo;
		}
		end = p + i * 2;
		if ( i < 64 || ( *end && *end != ' ' && *end != '\t' && *end != '\r' && *end != '\n' ) ) {
			continue;
		}

		Q_strncpyz( name, word, nameSize );
		return qtrue;
	}
	return qfalse;
}

/*
==================
FS_CL_KnownModuleRelease

WolfOSP: the release (of wolfosp_known_modules) whose module filename
the len bytes at data are, or NULL.
==================
*/
static const char *FS_CL_KnownModuleRelease( const char *filename, const byte *data, int len ) {
	byte hash[64];
	int i;

	Com_SHA512( hash, data, len );
	for ( i = 0; i < ARRAY_LEN( wolfosp_known_modules ); i++ ) {
		if ( !Q_stricmp( filename, wolfosp_known_modules[i].name )
				&& !memcmp( hash, wolfosp_known_modules[i].sha512, sizeof( hash ) ) ) {
			return wolfosp_known_modules[i].release;
		}
	}
	return NULL;
}

/*
==================
FS_CL_IsSignedModule

WolfOSP: qtrue when the pak's wolfosp.sig holds a signature for the
module filename, the len bytes at data, by one of wolfosp_module_keys.
Otherwise adds why to fs_moduleRefusal (and, unless quiet, mostly says it
in the console). The signature file is read from the pak whether or not a
pure server lists it: the caller decides whether the pak may be used.
==================
*/
static qboolean FS_CL_IsSignedModule( searchpath_t *search, const char *filename, const byte *data, int len, qboolean quiet ) {
	char *text;
	char name[MAX_QPATH];
	byte sig[64];
	byte *msg;
	int msgLength, prefixLength, nameLength, i;
	long textLength;
	qboolean good;

	textLength = FS_ReadFileDir( WOLFOSP_SIG_FILE, search, qtrue, NULL );
	if ( textLength == -1 ) {
		if ( !quiet ) {
			Com_Printf( "%s in %s: it is from no release WolfOSP knows and the pak has no %s, so it "
				"is not loaded\n", filename, search->pack->pakFilename, WOLFOSP_SIG_FILE );
		}
		Q_strcat( fs_moduleRefusal, sizeof( fs_moduleRefusal ), "is not signed for WolfOSP (the pak has no "
			WOLFOSP_SIG_FILE "), so WolfOSP does not run it" );
		return qfalse;
	}
	if ( textLength < 0 || textLength > WOLFOSP_SIG_MAX_FILE ) {
		if ( !quiet ) {
			Com_Printf( S_COLOR_YELLOW "%s in %s: its %s is too large, so it is not loaded\n",
				filename, search->pack->pakFilename, WOLFOSP_SIG_FILE );
		}
		Q_strcat( fs_moduleRefusal, sizeof( fs_moduleRefusal ), "is not signed for WolfOSP (the pak's "
			WOLFOSP_SIG_FILE " is too large), so WolfOSP does not run it" );
		return qfalse;
	}
	if ( FS_ReadFileDir( WOLFOSP_SIG_FILE, search, qtrue, (void **)&text ) < 0 ) {
		Q_strcat( fs_moduleRefusal, sizeof( fs_moduleRefusal ), "cannot be checked (its pak's "
			WOLFOSP_SIG_FILE " cannot be read)" );
		return qfalse;
	}
	good = FS_CL_FindModuleSignature( text, filename, name, sizeof( name ), sig );
	FS_FreeFile( text );
	if ( !good ) {
		if ( !quiet ) {
			Com_Printf( S_COLOR_YELLOW "%s in %s: %s has no signature for it, so it is not loaded\n",
				filename, search->pack->pakFilename, WOLFOSP_SIG_FILE );
		}
		Q_strcat( fs_moduleRefusal, sizeof( fs_moduleRefusal ), "is not signed for WolfOSP (the pak's "
			WOLFOSP_SIG_FILE " has no signature for it), so WolfOSP does not run it" );
		return qfalse;
	}

	prefixLength = strlen( WOLFOSP_SIG_PREFIX ) + 1;
	nameLength = strlen( name ) + 1;
	msgLength = prefixLength + nameLength + len;
	msg = malloc( msgLength );
	if ( !msg ) {
		Q_strcat( fs_moduleRefusal, sizeof( fs_moduleRefusal ), "cannot be checked (out of memory)" );
		return qfalse;
	}
	Com_Memcpy( msg, WOLFOSP_SIG_PREFIX, prefixLength );
	Com_Memcpy( msg + prefixLength, name, nameLength );
	Com_Memcpy( msg + prefixLength + nameLength, data, len );

	good = qfalse;
	for ( i = 0; i < ARRAY_LEN( wolfosp_module_keys ) && !good; i++ ) {
		good = Ed25519_Verify( sig, msg, msgLength, wolfosp_module_keys[i] );
	}
	free( msg );

	if ( !good ) {
		if ( !quiet ) {
			Com_Printf( S_COLOR_YELLOW "%s in %s: its signature doesn't match it, so it is not loaded\n",
				filename, search->pack->pakFilename );
		}
		Q_strcat( fs_moduleRefusal, sizeof( fs_moduleRefusal ), "has a WolfOSP signature that doesn't "
			"match it (it was changed after it was signed, or signed with another key), so WolfOSP "
			"does not run it" );
		return qfalse;
	}

	if ( !quiet ) {
		Com_Printf( "%s in %s is signed for WolfOSP\n", filename, search->pack->pakFilename );
	}
	return qtrue;
}

/*
==================
FS_CL_ExtractTrustedFromPakFile

WolfOSP: FS_CL_ExtractFromPakFile for a trusted module only. Extracts
filename, a cgame or ui dll at the pak's top level, to fullpath only when it
is from a release WolfOSP knows (FS_CL_KnownModuleRelease) or signed for
WolfOSP (FS_CL_IsSignedModule). The bytes checked are the bytes written, but
for the header an old Linux module may get (FS_AddStackHeader).
Otherwise fs_moduleRefusal says why.
==================
*/
static qboolean FS_CL_ExtractTrustedFromPakFile( searchpath_t *search, const char *fullpath, const char *filename ) {
	byte *data;
	int dataLength, written;
	const char *release;

	Com_sprintf( fs_moduleRefusal, sizeof( fs_moduleRefusal ), "%s in %s/%s.pk3 ", filename,
		search->pack->pakGamename, search->pack->pakBasename );
	dataLength = FS_ReadFileDir( filename, search, qfalse, NULL );
	if ( dataLength < 0 || dataLength > WOLFOSP_MAX_MODULE ) {
		Q_strcat( fs_moduleRefusal, sizeof( fs_moduleRefusal ), "cannot be read, or is too large" );
		return qfalse;
	}
	dataLength = FS_ReadFileDir( filename, search, qfalse, (void **)&data );
	if ( dataLength < 0 ) {
		Q_strcat( fs_moduleRefusal, sizeof( fs_moduleRefusal ), "cannot be read" );
		return qfalse;
	}

	release = FS_CL_KnownModuleRelease( filename, data, dataLength );
	if ( release ) {
		Com_Printf( "%s in %s is %s's\n", filename, search->pack->pakFilename, release );
	} else if ( !FS_CL_IsSignedModule( search, filename, data, dataLength, qfalse ) ) {
		FS_FreeFile( data );
		return qfalse;
	}

	written = FS_CL_WriteExtracted( fullpath, data, dataLength );
	FS_FreeFile( data );
	if ( written < 0 ) {
		Q_strcat( fs_moduleRefusal, sizeof( fs_moduleRefusal ), va( "cannot be written to %s", fullpath ) );
		return qfalse;
	}
	fs_moduleRefusal[0] = 0;
	return qtrue;
}

/*
==================
FS_CL_PakModuleTrusted

WolfOSP: whether a pak's dll filename would be run, checked as
FS_CL_ExtractTrustedFromPakFile checks it, but quietly, without extracting
it, and leaving the pak as it was: not marked as read from (it is asked
while the paks are sorted, before a server's game reads from them), used
or not, and fs_moduleRefusal as it was.
==================
*/
static qboolean FS_CL_PakModuleTrusted( searchpath_t *search, const char *filename ) {
	pack_t *pack = search->pack;
	char refusal[MAX_STRING_CHARS];
	int referenced = pack->referenced;
	qboolean unused = pack->unused, trusted = qfalse;
	long dataLength;
	byte *data;

	Q_strncpyz( refusal, fs_moduleRefusal, sizeof( refusal ) );
	pack->unused = qfalse;

	dataLength = FS_ReadFileDir( filename, search, qtrue, NULL );
	if ( dataLength > 0 && dataLength <= WOLFOSP_MAX_MODULE
			&& FS_ReadFileDir( filename, search, qtrue, (void **)&data ) == dataLength ) {
		trusted = FS_CL_KnownModuleRelease( filename, data, dataLength )
			|| FS_CL_IsSignedModule( search, filename, data, dataLength, qtrue );
		FS_FreeFile( data );
	}

	pack->unused = unused;
	pack->referenced = referenced;
	Q_strncpyz( fs_moduleRefusal, refusal, sizeof( fs_moduleRefusal ) );
	return trusted;
}
#endif

#endif

/*
==============
FS_Delete
TTimo - this was not in the 1.30 filesystem code
using fs_homepath for the file to remove
==============
*/
int FS_Delete( char *filename ) {
#if 0 // Stub...not used in MP
	char *ospath;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization\n" );
	}

	if ( !filename || filename[0] == 0 ) {
		return 0;
	}

	// for safety, only allow deletion from the save directory
	if ( Q_strncmp( filename, "save/", 5 ) != 0 ) {
		return 0;
	}

	ospath = FS_BuildOSPath( fs_homepath->string, fs_gamedir, filename );

	if ( remove( ospath ) != -1 ) {  // success
		return 1;
	}
#endif

	return 0;
}

/*
=================
FS_Read

Properly handles partial reads
=================
*/
int FS_Read( void *buffer, int len, fileHandle_t f ) {
	int block, remaining;
	int read;
	byte    *buf;
	int tries;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	if ( !f ) {
		return 0;
	}

	buf = (byte *)buffer;
	fs_readCount += len;

	if ( fsh[f].zipFile == qfalse ) {
		remaining = len;
		tries = 0;
		while ( remaining ) {
			block = remaining;
			read = fread( buf, 1, block, fsh[f].handleFiles.file.o );
			if ( read == 0 ) {
				// we might have been trying to read from a CD, which
				// sometimes returns a 0 read on windows
				if ( !tries ) {
					tries = 1;
				} else {
					return len - remaining;   //Com_Error (ERR_FATAL, "FS_Read: 0 bytes read");
				}
			}

			if ( read == -1 ) {
				Com_Error( ERR_FATAL, "FS_Read: -1 bytes read" );
			}

			remaining -= read;
			buf += read;
		}
		return len;
	} else {
		read = unzReadCurrentFile( fsh[f].handleFiles.file.z, buffer, len );
		// zlib takes part of its memory only now, not when the file is opened
		if ( read == Z_MEM_ERROR ) {
			fsh[f].noMemory = qtrue;
		}
		return read;
	}
}

/*
=================
FS_Write

Properly handles partial writes
=================
*/
int FS_Write( const void *buffer, int len, fileHandle_t h ) {
	int block, remaining;
	int written;
	byte    *buf;
	int tries;
	FILE    *f;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	if ( !h ) {
		return 0;
	}

	f = FS_FileForHandle( h );
	buf = (byte *)buffer;

	remaining = len;
	tries = 0;
	while ( remaining ) {
		block = remaining;
		written = fwrite( buf, 1, block, f );
		if ( written == 0 ) {
			if ( !tries ) {
				tries = 1;
			} else {
				// WolfOSP: said once for a file, until a write to it works
				// again: this goes into the log file too, which may be the one
				if ( !fsh[h].writeFailed ) {
					fsh[h].writeFailed = qtrue;
					Com_Printf( S_COLOR_YELLOW "WARNING: %s can't be written. Is the disk full?\n", fsh[h].name );
				}
				return 0;
			}
		}

		if ( written == -1 ) {
			Com_Printf( S_COLOR_YELLOW "FS_Write: -1 bytes written\n" );
			return 0;
		}

		remaining -= written;
		buf += written;
	}
	fsh[h].writeFailed = qfalse;
	if ( fsh[h].handleSync ) {
		fflush( f );
	}
	return len;
}

void QDECL FS_Printf( fileHandle_t h, const char *fmt, ... ) {
	va_list argptr;
	char msg[MAXPRINTMSG];

	va_start( argptr,fmt );
	Q_vsnprintf( msg, sizeof( msg ), fmt, argptr );
	va_end( argptr );

	FS_Write( msg, strlen( msg ), h );
}

#define PK3_SEEK_BUFFER_SIZE 65536

/*
=================
FS_Seek

=================
*/
int FS_Seek( fileHandle_t f, long offset, int origin ) {
	int		_origin;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
		return -1;
	}

	if (fsh[f].zipFile == qtrue) {
		//FIXME: this is really, really crappy
		//(but better than what was here before)
		byte	buffer[PK3_SEEK_BUFFER_SIZE];
		int		remainder;
		int		currentPosition = FS_FTell( f );

		// change negative offsets into FS_SEEK_SET
		if ( offset < 0 ) {
			switch( origin ) {
				case FS_SEEK_END:
					remainder = fsh[f].zipFileLen + offset;
					break;

				case FS_SEEK_CUR:
					remainder = currentPosition + offset;
					break;

				case FS_SEEK_SET:
				default:
					remainder = 0;
					break;
			}

			if ( remainder < 0 ) {
				remainder = 0;
			}

			origin = FS_SEEK_SET;
		} else {
			if ( origin == FS_SEEK_END ) {
				remainder = fsh[f].zipFileLen - currentPosition + offset;
			} else {
				remainder = offset;
			}
		}

		switch( origin ) {
			case FS_SEEK_SET:
				if ( remainder == currentPosition ) {
					return offset;
				}
				unzSetOffset(fsh[f].handleFiles.file.z, fsh[f].zipFilePos);
				unzOpenCurrentFile(fsh[f].handleFiles.file.z);
				//fallthrough

			case FS_SEEK_END:
			case FS_SEEK_CUR:
				while( remainder > PK3_SEEK_BUFFER_SIZE ) {
					FS_Read( buffer, PK3_SEEK_BUFFER_SIZE, f );
					remainder -= PK3_SEEK_BUFFER_SIZE;
				}
				FS_Read( buffer, remainder, f );
				return offset;

			default:
				Com_Error( ERR_FATAL, "Bad origin in FS_Seek" );
				return -1;
		}
	} else {
		FILE *file;
		file = FS_FileForHandle(f);
		switch( origin ) {
		case FS_SEEK_CUR:
			_origin = SEEK_CUR;
			break;
		case FS_SEEK_END:
			_origin = SEEK_END;
			break;
		case FS_SEEK_SET:
			_origin = SEEK_SET;
			break;
		default:
			Com_Error( ERR_FATAL, "Bad origin in FS_Seek" );
			break;
		}

		return fseek( file, offset, _origin );
	}
}


/*
======================================================================================

CONVENIENCE FUNCTIONS FOR ENTIRE FILES

======================================================================================
*/

int FS_FileIsInPAK( const char *filename, int *pChecksum ) {
	searchpath_t    *search;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	if ( !filename ) {
		Com_Error( ERR_FATAL, "FS_FOpenFileRead: NULL 'filename' parameter passed" );
	}

	// qpaths are not supposed to have a leading slash
	if ( filename[0] == '/' || filename[0] == '\\' ) {
		filename++;
	}

	// make absolutely sure that it can't back up the path.
	// The searchpaths do guarantee that something will always
	// be prepended, so we don't need to worry about "c:" or "//limbo"
	if ( strstr( filename, ".." ) || strstr( filename, "::" ) ) {
		return -1;
	}

	//
	// search through the path, one element at a time
	//

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		// disregard if it doesn't match one of the allowed pure pak files
		if ( search->pack && FS_FindInPack( search->pack, filename ) && FS_PakIsPure( search->pack ) ) {
			if ( pChecksum ) {
				*pChecksum = search->pack->pure_checksum;
			}
			return 1;
		}
	}
	return -1;
}

/*
============
FS_FindSource

WolfOSP: the search path that FS_ReadFile would read FILENAME from, without
opening it, NULL for none; PAKFILE is its entry there, NULL in a folder
============
*/
static searchpath_t *FS_FindSource( const char *filename, fileInPack_t **pakFile ) {
	searchpath_t    *search;
	FILE            *filep;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	if ( filename[0] == '/' || filename[0] == '\\' ) {
		filename++;
	}

	*pakFile = NULL;
	if ( FS_RefusedName( filename ) ) {
		return NULL;
	}

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		if ( search->pack ) {
			*pakFile = search->pack->unused ? NULL : FS_FindInPack( search->pack, filename );
			if ( *pakFile && FS_PakIsPure( search->pack ) ) {
				return search;
			}
			*pakFile = NULL;
		} else if ( search->dir && ( !fs_numServerPaks || FS_PureReadsFolder( filename ) ) ) {
			filep = Sys_FOpen( FS_BuildOSPath( search->dir->path, search->dir->gamedir, filename ), "rb" );
			if ( filep ) {
				fclose( filep );
				return search;
			}
		}
	}
	return NULL;
}

/*
============
FS_FileSource

WolfOSP: where FS_ReadFile would read the image FILENAME from, without opening
it: 1 = a pk3, with the file's size and the zip's CRC-32 of its contents set in
LEN and CRC, the pk3's checksum (of all its files' CRC-32s) in PAK, and the pk3
marked as used as reading the file would mark it; 0 = a folder; -1 = nowhere.
The renderers' texture cache keys an image by it, so a cached image's file isn't
read. Also 0: a file that FS_ReadFile found damaged, so its image isn't kept. (A
zip with forged CRC-32s is found by that too; and PAK ties a cached image to the
whole pk3.)
============
*/
int FS_FileSource( const char *filename, int *len, unsigned *crc, int *pak ) {
	fileInPack_t    *pakFile;
	searchpath_t    *search = FS_FindSource( filename, &pakFile );

	if ( !search ) {
		return -1;
	}
	if ( !pakFile ) {
		return 0;
	}
	FS_MarkPakReferenced( search->pack, pakFile->name );
	if ( pakFile->damaged ) {
		return 0;
	}
	*len = pakFile->len;
	*crc = pakFile->crc;
	*pak = search->pack->checksum;
	return 1;
}

/*
============
FS_FilePak

WolfOSP: the checksum of the pk3 that FILENAME would be read from, 0 = from a
folder, -1 = it is nowhere. The pk3 isn't marked as used.
============
*/
int FS_FilePak( const char *filename ) {
	fileInPack_t    *pakFile;
	searchpath_t    *search = FS_FindSource( filename, &pakFile );

	return !search ? -1 : pakFile ? search->pack->checksum : 0;
}

/*
============
FS_NoteDamaged

WolfOSP: marks the file of a pk3 that H has just read, and says so, the first
time: its contents aren't what the zip says they are
============
*/
static void FS_NoteDamaged( fileHandle_t h ) {
	searchpath_t *search;
	fileInPack_t *pakFile;

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		if ( search->pack && search->pack->handle == fsh[h].handleFiles.file.z ) {
			pakFile = FS_FindInPack( search->pack, fsh[h].name );
			if ( pakFile && !pakFile->damaged ) {
				pakFile->damaged = qtrue;
				Com_Printf( S_COLOR_YELLOW "WARNING: %s in %s is damaged: replace the pk3\n", pakFile->name, search->pack->pakFilename );
			}
			return;
		}
	}
}

/*
============
FS_ReadFileDir

Filename are relative to the quake search path
a null buffer will just return the file length without loading
If searchPath is non-NULL search only in that specific search path
============
*/
long FS_ReadFileDir(const char *qpath, void *searchPath, qboolean unpure, void **buffer)
{
	fileHandle_t	h;
	searchpath_t	*search;
	byte*			buf;
	qboolean		isConfig;
	long				len;
	int				r;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	if ( !qpath || !qpath[0] ) {
		Com_Error( ERR_FATAL, "FS_ReadFile with empty name" );
	}

	buf = NULL;	// quiet compiler warning

	// if this is a .cfg file and we are playing back a journal, read
	// it from the journal file
	if ( strstr( qpath, ".cfg" ) ) {
		isConfig = qtrue;
		if ( com_journal && com_journal->integer == 2 ) {
			Com_DPrintf( "Loading %s from journal file.\n", qpath );
			r = FS_Read( &len, sizeof( len ), com_journalDataFile );
			if ( r != sizeof( len ) ) {
				if (buffer != NULL) *buffer = NULL;
				return -1;
			}
			// if the file didn't exist when the journal was created
			if (!len) {
				if (buffer == NULL) {
					return 1;			// hack for old journal files
				}
				*buffer = NULL;
				return -1;
			}
			if (buffer == NULL) {
				return len;
			}

			buf = Hunk_AllocateTempMemory(len+1);
			*buffer = buf;

			r = FS_Read( buf, len, com_journalDataFile );
			if ( r != len ) {
				Com_Error( ERR_FATAL, "Read from journalDataFile failed" );
			}

			fs_loadCount++;
			fs_loadStack++;

			// guarantee that it will have a trailing 0 for string operations
			buf[len] = 0;

			return len;
		}
	} else {
		isConfig = qfalse;
	}

	search = searchPath;

	if(search == NULL)
	{
		// look for it in the filesystem or pack files
		len = FS_FOpenFileRead(qpath, &h, qfalse);
        }
	else
	{
		// look for it in a specific search path only
		len = FS_FOpenFileReadDir(qpath, search, &h, qfalse, unpure);
	}

	if ( h == 0 ) {
		if ( buffer ) {
			*buffer = NULL;
		}
		// if we are journalling and it is a config file, write a zero to the journal file
		if ( isConfig && com_journal && com_journal->integer == 1 ) {
			Com_DPrintf( "Writing zero for %s to journal file.\n", qpath );
			len = 0;
			FS_Write( &len, sizeof( len ), com_journalDataFile );
			FS_Flush( com_journalDataFile );
		}
		return -1;
	}
	
	if ( !buffer ) {
		if ( isConfig && com_journal && com_journal->integer == 1 ) {
			Com_DPrintf( "Writing len for %s to journal file.\n", qpath );
			FS_Write( &len, sizeof( len ), com_journalDataFile );
			FS_Flush( com_journalDataFile );
		}
		FS_FCloseFile( h);
		return len;
	}

	fs_loadCount++;
	fs_loadStack++;

	buf = Hunk_AllocateTempMemory(len+1);
	*buffer = buf;

	r = FS_Read (buf, len, h);
	if ( r < len ) {
		// WolfOSP: one in a pk3 that can't be unpacked is empty, not what
		// another file left in that memory
		r = MAX( r, 0 );
		Com_Memset( buf + r, 0, len - r );
	}

	// guarantee that it will have a trailing 0 for string operations
	buf[len] = 0;
	// WolfOSP: unzCloseCurrentFile says whether the contents had their CRC-32
	if ( fsh[h].zipFile && ( r != len || unzCloseCurrentFile( fsh[h].handleFiles.file.z ) == UNZ_CRCERROR ) ) {
		if ( fsh[h].noMemory ) {
			Com_Printf( S_COLOR_YELLOW "WARNING: not enough memory to read %s\n", qpath );
		} else {
			FS_NoteDamaged( h );
		}
	}
	FS_FCloseFile( h );

	// if we are journalling and it is a config file, write it to the journal file
	if ( isConfig && com_journal && com_journal->integer == 1 ) {
		Com_DPrintf( "Writing %s to journal file.\n", qpath );
		FS_Write( &len, sizeof( len ), com_journalDataFile );
		FS_Write( buf, len, com_journalDataFile );
		FS_Flush( com_journalDataFile );
	}
	return len;
}

/*
============
FS_ReadFile

Filename are relative to the quake search path
a null buffer will just return the file length without loading
============
*/
long FS_ReadFile(const char *qpath, void **buffer)
{
	return FS_ReadFileDir(qpath, NULL, qfalse, buffer);
}

/*
=============
FS_FreeFile
=============
*/
void FS_FreeFile( void *buffer ) {
	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}
	if ( !buffer ) {
		Com_Error( ERR_FATAL, "FS_FreeFile( NULL )" );
	}
	fs_loadStack--;

	Hunk_FreeTempMemory( buffer );

	// if all of our temp files are free, clear all of our space
	if ( fs_loadStack == 0 ) {
		Hunk_ClearTempMemory();
	}
}

/*
============
FS_WriteFile

Filenames are relative to the quake search path
============
*/
void FS_WriteFile( const char *qpath, const void *buffer, int size ) {
	fileHandle_t f;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	if ( !qpath || !buffer ) {
		Com_Error( ERR_FATAL, "FS_WriteFile: NULL parameter" );
	}

	f = FS_FOpenFileWrite( qpath );
	if ( !f ) {
		Com_Printf( S_COLOR_YELLOW "Failed to open %s\n", qpath );
		return;
	}

	// WolfOSP: a buffered write doesn't tell of a full disk
	FS_ForceFlush( f );

	FS_Write( buffer, size, f );

	FS_FCloseFile( f );
}



/*
==========================================================================

ZIP FILE LOADING

==========================================================================
*/

// WolfOSP: while FS_LoadZipFile goes through a pk3's list of files, minizip
// reads it through these, in pieces of 64 KB. It seeks before every file it
// looks at, twice in each of the two passes, and reads a few bytes at a time:
// 36000 seeks for RtCW with the HD packs. Windows' C library reads from the
// file again after each of them.
static struct {
	voidpf file;			// the pk3 being looked through, NULL when none is
	ZPOS64_T size, pos;		// its size, and where minizip is in it
	ZPOS64_T start;			// what DATA holds of it
	uLong len;
	byte data[0x10000];
} fs_zipList;
static zlib_filefunc64_def fs_zipFuncs;		// minizip's own

static uLong ZCALLBACK FS_ZipRead( voidpf opaque, voidpf file, void *buf, uLong size ) {
	uLong done, n;

	if ( file != fs_zipList.file ) {
		return fs_zipFuncs.zread_file( opaque, file, buf, size );
	}
	for ( done = 0; done < size && fs_zipList.pos < fs_zipList.size; done += n ) {
		if ( fs_zipList.pos < fs_zipList.start || fs_zipList.pos >= fs_zipList.start + fs_zipList.len ) {
			// near the end all of it, as the list is there
			fs_zipList.start = fs_zipList.pos;
			if ( fs_zipList.size - fs_zipList.start < sizeof( fs_zipList.data ) ) {
				fs_zipList.start = fs_zipList.size > sizeof( fs_zipList.data ) ? fs_zipList.size - sizeof( fs_zipList.data ) : 0;
			}
			fs_zipList.len = 0;
			if ( fs_zipFuncs.zseek64_file( opaque, file, fs_zipList.start, ZLIB_FILEFUNC_SEEK_SET ) == 0 ) {
				fs_zipList.len = fs_zipFuncs.zread_file( opaque, file, fs_zipList.data, sizeof( fs_zipList.data ) );
			}
			if ( fs_zipList.pos >= fs_zipList.start + fs_zipList.len ) {
				break;
			}
		}
		n = MIN( size - done, fs_zipList.start + fs_zipList.len - fs_zipList.pos );
		Com_Memcpy( (byte *)buf + done, fs_zipList.data + ( fs_zipList.pos - fs_zipList.start ), n );
		fs_zipList.pos += n;
	}
	return done;
}

static long ZCALLBACK FS_ZipSeek( voidpf opaque, voidpf file, ZPOS64_T offset, int origin ) {
	if ( file != fs_zipList.file ) {
		return fs_zipFuncs.zseek64_file( opaque, file, offset, origin );
	}
	if ( origin == ZLIB_FILEFUNC_SEEK_CUR ) {
		offset += fs_zipList.pos;
	} else if ( origin == ZLIB_FILEFUNC_SEEK_END ) {
		offset += fs_zipList.size;
	}
	fs_zipList.pos = offset;
	return 0;
}

static ZPOS64_T ZCALLBACK FS_ZipTell( voidpf opaque, voidpf file ) {
	return file == fs_zipList.file ? fs_zipList.pos : fs_zipFuncs.ztell64_file( opaque, file );
}

static voidpf ZCALLBACK FS_ZipOpen( voidpf opaque, const void *name, int mode ) {
	voidpf file = fs_zipFuncs.zopen64_file( opaque, name, mode );

	if ( file && fs_zipFuncs.zseek64_file( opaque, file, 0, ZLIB_FILEFUNC_SEEK_END ) == 0 ) {
		fs_zipList.file = file;
		fs_zipList.size = fs_zipFuncs.ztell64_file( opaque, file );
		fs_zipList.pos = fs_zipList.start = fs_zipList.len = 0;
	}
	return file;
}

static int ZCALLBACK FS_ZipClose( voidpf opaque, voidpf file ) {
	if ( file == fs_zipList.file ) {
		fs_zipList.file = NULL;
	}
	return fs_zipFuncs.zclose_file( opaque, file );
}

/*
=================
FS_LoadZipFile

Creates a new pak_t in the search chain for the contents
of a zip file.
=================
*/
static pack_t *FS_LoadZipFile(const char *zipfile, const char *basename ) {
	fileInPack_t    *buildBuffer;
	pack_t          *pack;
	unzFile uf;
	int err;
	unz_global_info gi;
	char filename_inzip[MAX_ZPATH];
	unz_file_info file_info;
	int i, len, numfiles;
	long hash;
	int fs_numHeaderLongs;
	int             *fs_headerLongs;
	char            *namePtr, *nameEnd;
	zlib_filefunc64_def funcs;

	fs_numHeaderLongs = 0;

	fill_fopen64_filefunc( &fs_zipFuncs );
	funcs = fs_zipFuncs;
	funcs.zopen64_file = FS_ZipOpen;
	funcs.zread_file = FS_ZipRead;
	funcs.ztell64_file = FS_ZipTell;
	funcs.zseek64_file = FS_ZipSeek;
	funcs.zclose_file = FS_ZipClose;
	uf = unzOpen2_64( zipfile, &funcs );
	err = unzGetGlobalInfo( uf,&gi );

	if ( err != UNZ_OK ) {
		// WolfOSP: not for a download's check (FS_CompareZipChecksum)
		if ( *basename ) {
			Com_Printf( S_COLOR_YELLOW "%s isn't loaded: it can't be opened, or isn't a whole pk3\n", zipfile );
		}
		return NULL;
	}

	// unzGetCurrentFileInfo doesn't end a name that is too long
	filename_inzip[sizeof( filename_inzip ) - 1] = 0;

	// go by the files that are there, not by the number the zip gives: a
	// server can send any pk3, and a wrong number made the buffers too small
	len = 0;
	unzGoToFirstFile( uf );
	for ( numfiles = 0; numfiles < gi.number_entry; numfiles++ )
	{
		err = unzGetCurrentFileInfo( uf, &file_info, filename_inzip, sizeof( filename_inzip ) - 1, NULL, 0, NULL, 0 );
		if ( err != UNZ_OK ) {
			// a broken entry in its list (minizip from zlib 1.4 also refuses a
			// broken extra field, which 1.2.11's went past), or fewer files
			// than it says: only the files before it are loaded, which changes
			// the pk3's checksum
			Com_Printf( S_COLOR_YELLOW "WARNING: %s: its list of files breaks off after %d of the %lu it gives: only those are loaded\n",
				zipfile, numfiles, (unsigned long)gi.number_entry );
			break;
		}
		// nor by any length it gives for a file: 2 GB or more is a negative
		// int, and the file's buffer was too small. No real one has 1 GB.
		if ( file_info.uncompressed_size >= 0x40000000 ) {
			Com_Printf( S_COLOR_YELLOW "WARNING: %s is not loaded: it says that its %s has 1 GB or more\n", zipfile, filename_inzip );
			unzClose( uf );
			return NULL;
		}
		len += strlen( filename_inzip ) + 1;
		unzGoToNextFile( uf );
	}

	// WolfOSP: a list that would fill the zone (no real pk3's is near this)
	// ended the game at every start
	if ( numfiles * sizeof( fileInPack_t ) + len > 0x800000 ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: %s is not loaded: it has too many files (%d)\n", zipfile, numfiles );
		unzClose( uf );
		return NULL;
	}

	buildBuffer = Z_Malloc( ( numfiles * sizeof( fileInPack_t ) ) + len );
	namePtr = ( (char *) buildBuffer ) + numfiles * sizeof( fileInPack_t );
	fs_headerLongs = Z_Malloc( ( numfiles + 1 ) * sizeof(int) );
	fs_headerLongs[ fs_numHeaderLongs++ ] = LittleLong( fs_checksumFeed );

	// get the hash table size from the number of files in the zip
	// because lots of custom pk3 files have less than 32 or 64 files
	for ( i = 1; i <= MAX_FILEHASH_SIZE; i <<= 1 ) {
		if ( i > numfiles ) {
			break;
		}
	}

	pack = Z_Malloc( sizeof( pack_t ) + i * sizeof( fileInPack_t * ) );
	pack->hashSize = i;
	pack->hashTable = ( fileInPack_t ** )( ( (char *) pack ) + sizeof( pack_t ) );
	for ( i = 0; i < pack->hashSize; i++ ) {
		pack->hashTable[i] = NULL;
	}

	Q_strncpyz( pack->pakFilename, zipfile, sizeof( pack->pakFilename ) );
	Q_strncpyz( pack->pakBasename, basename, sizeof( pack->pakBasename ) );

	// strip .pk3 if needed
	if ( strlen( pack->pakBasename ) > 4 && !Q_stricmp( pack->pakBasename + strlen( pack->pakBasename ) - 4, ".pk3" ) ) {
		pack->pakBasename[strlen( pack->pakBasename ) - 4] = 0;
	}
#ifdef DEDICATED
	// or a key file's .pakkey (FS_AddGameDirectory)
	if ( COM_CompareExtension( pack->pakBasename, ".pakkey" ) ) {
		COM_StripExtension( pack->pakBasename, pack->pakBasename, sizeof( pack->pakBasename ) );
	}
#endif

	pack->handle = uf;
	unzGoToFirstFile( uf );

	nameEnd = namePtr + len;
	for ( i = 0; i < numfiles; i++ )
	{
		err = unzGetCurrentFileInfo( uf, &file_info, filename_inzip, sizeof( filename_inzip ) - 1, NULL, 0, NULL, 0 );
		// WolfOSP: no more than the pass above made room for, should the
		// file have changed since: a longer name was written past the buffer
		if ( err != UNZ_OK || strlen( filename_inzip ) + 1 > nameEnd - namePtr ||
			file_info.uncompressed_size >= 0x40000000 ) {
			break;
		}
		if ( file_info.uncompressed_size > 0 ) {
			fs_headerLongs[fs_numHeaderLongs++] = LittleLong( file_info.crc );
		}
		Q_strlwr( filename_inzip );
		hash = FS_HashFileName( filename_inzip, pack->hashSize );
		buildBuffer[i].name = namePtr;
		strcpy( buildBuffer[i].name, filename_inzip );
		namePtr += strlen( filename_inzip ) + 1;
		// store the file position in the zip
		buildBuffer[i].pos = unzGetOffset(uf);
		buildBuffer[i].len = file_info.uncompressed_size;
		buildBuffer[i].crc = file_info.crc;
		buildBuffer[i].next = pack->hashTable[hash];
		pack->hashTable[hash] = &buildBuffer[i];
		unzGoToNextFile( uf );
	}
	fs_zipList.file = NULL;	// (minizip always seeks before it reads on)
	pack->numfiles = i;	// WolfOSP: the files filled in (see above)
	fs_packFiles += pack->numfiles;

	pack->checksum = Com_BlockChecksum( &fs_headerLongs[ 1 ], sizeof(*fs_headerLongs) * ( fs_numHeaderLongs - 1 ) );
	pack->pure_checksum = Com_BlockChecksum( fs_headerLongs, sizeof(*fs_headerLongs) * fs_numHeaderLongs );
	pack->checksum = LittleLong( pack->checksum );
	pack->pure_checksum = LittleLong( pack->pure_checksum );

	Z_Free( fs_headerLongs );

	pack->buildBuffer = buildBuffer;
	return pack;
}

/*
=================
FS_FreePak

Frees a pak structure and releases all associated resources
=================
*/

static void FS_FreePak(pack_t *thepak)
{
	unzClose(thepak->handle);
	Z_Free(thepak->buildBuffer);
	Z_Free(thepak);
}

/*
=================
FS_CompareZipChecksum

Is the given pak file the one that the server has under remoteName?
=================
*/
qboolean FS_CompareZipChecksum(const char *zipfile, const char *remoteName)
{
	pack_t *thepak;
	searchpath_t *sp;
	int index, checksum;
	
	thepak = FS_LoadZipFile(zipfile, "");
	
	if(!thepak)
		return qfalse;
	
	checksum = thepak->checksum;
	FS_FreePak(thepak);
	
	// WolfOSP: one that we have already leaves the file still missing, and it
	// would be downloaded again without end
	for(sp = fs_searchpaths; sp; sp = sp->next)
	{
		if(sp->pack && sp->pack->checksum == checksum)
			return qfalse;
	}

	for(index = 0; index < fs_numServerReferencedPaks; index++)
	{
		if(checksum == fs_serverReferencedPaks[index]
			&& !strcmp(va("%s.pk3", fs_serverReferencedPakNames[index]), remoteName))
			return qtrue;
	}
	
	return qfalse;
}

/*
============
FS_OnDisk

WolfOSP: whether FILENAME can still be read after FS_Restart: on Linux a pk3
that was deleted or written over can be read until then, as it is open. Its
list is read again.
============
*/
qboolean FS_OnDisk( const char *filename ) {
	fileInPack_t    *pakFile;
	searchpath_t    *search = FS_FindSource( filename, &pakFile );
	pack_t          *pack;

	if ( !search || !pakFile ) {
		return search != NULL;
	}
	pack = FS_LoadZipFile( search->pack->pakFilename, "" );
	if ( !pack ) {
		return qfalse;
	}
	pakFile = FS_FindInPack( pack, filename );
	FS_FreePak( pack );
	return pakFile != NULL;
}

/*
=================================================================================

DIRECTORY SCANNING FUNCTIONS

=================================================================================
*/

#define MAX_FOUND_FILES 0x1000

static int FS_ReturnPath( const char *zname, char *zpath, int *depth ) {
	int len, at, newdep;

	newdep = 0;
	zpath[0] = 0;
	len = 0;
	at = 0;

	while ( zname[at] != 0 )
	{
		if ( zname[at] == '/' || zname[at] == '\\' ) {
			len = at;
			newdep++;
		}
		at++;
	}
	strcpy( zpath, zname );
	zpath[len] = 0;
	*depth = newdep;

	return len;
}

/*
==================
FS_AddFileToList
==================
*/
static int FS_AddFileToList( char *name, char *list[MAX_FOUND_FILES], int nfiles ) {
	int i;

	if ( nfiles == MAX_FOUND_FILES - 1 ) {
		return nfiles;
	}
	for ( i = 0 ; i < nfiles ; i++ ) {
		if ( !Q_stricmp( name, list[i] ) ) {
			return nfiles;      // already in list
		}
	}
	list[nfiles] = CopyString( name );
	nfiles++;

	return nfiles;
}

/*
===============
FS_ListFilteredFiles

Returns a uniqued list of files that match the given criteria
from all search paths
===============
*/
char **FS_ListFilteredFiles( const char *path, const char *extension, char *filter, int *numfiles, qboolean allowNonPureFilesOnDisk ) {
	int nfiles;
	char            **listCopy;
	char            *list[MAX_FOUND_FILES];
	searchpath_t    *search;
	int i;
	int pathLength;
	int extensionLength;
	int length, pathDepth, temp;
	pack_t          *pak;
	fileInPack_t    *buildBuffer;
	char zpath[MAX_ZPATH];

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	// WolfOSP: nor of a path longer than zpath
	if ( !path || strlen( path ) >= sizeof( zpath ) ) {
		*numfiles = 0;
		return NULL;
	}
	if ( !extension ) {
		extension = "";
	}

	pathLength = strlen( path );
	if ( pathLength && ( path[pathLength - 1] == '\\' || path[pathLength - 1] == '/' ) ) {
		pathLength--;
	}
	extensionLength = strlen( extension );
	nfiles = 0;
	FS_ReturnPath( path, zpath, &pathDepth );

	//
	// search through the path, one element at a time, adding to list
	//
	for ( search = fs_searchpaths ; search ; search = search->next ) {
		// is the element a pak file?
		if ( search->pack ) {

			//ZOID:  If we are pure, don't search for files on paks that
			// aren't on the pure list
			if ( !FS_PakIsPure( search->pack ) ) {
				continue;
			}

			// look through all the pak file elements
			pak = search->pack;
			buildBuffer = pak->buildBuffer;
			for ( i = 0; i < pak->numfiles; i++ ) {
				char    *name;
				int zpathLen, depth;

				// check for directory match
				name = buildBuffer[i].name;
				//
				if ( filter ) {
					// case insensitive
					if ( !Com_FilterPath( filter, name, qfalse ) ) {
						continue;
					}
					// unique the match
					nfiles = FS_AddFileToList( name, list, nfiles );
				} else {

					zpathLen = FS_ReturnPath( name, zpath, &depth );

					if ( ( depth - pathDepth ) > 2 || pathLength > zpathLen || Q_stricmpn( name, path, pathLength ) ) {
						continue;
					}

					// check for extension match
					length = strlen( name );
					if ( length < extensionLength ) {
						continue;
					}

					if ( Q_stricmp( name + length - extensionLength, extension ) ) {
						continue;
					}
					// unique the match

					temp = pathLength;
					if ( pathLength ) {
						temp++;     // include the '/'
					}
					nfiles = FS_AddFileToList( name + temp, list, nfiles );
				}
			}
		} else if ( search->dir ) { // scan for files in the filesystem
			char    *netpath;
			int numSysFiles;
			char    **sysFiles;
			char    *name;

			// don't scan directories for files if we are pure or restricted
			if ( fs_numServerPaks && !allowNonPureFilesOnDisk ) {
				continue;
			} else {
				netpath = FS_BuildOSPath( search->dir->path, search->dir->gamedir, path );
				sysFiles = Sys_ListFiles( netpath, extension, filter, &numSysFiles, qfalse );
				for ( i = 0 ; i < numSysFiles ; i++ ) {
					// unique the match
					name = sysFiles[i];
					nfiles = FS_AddFileToList( name, list, nfiles );
				}
				Sys_FreeFileList( sysFiles );
			}
		}
	}

	// return a copy of the list
	*numfiles = nfiles;

	if ( !nfiles ) {
		return NULL;
	}

	listCopy = Z_Malloc( ( nfiles + 1 ) * sizeof( *listCopy ) );
	for ( i = 0 ; i < nfiles ; i++ ) {
		listCopy[i] = list[i];
	}
	listCopy[i] = NULL;

	return listCopy;
}

/*
=================
FS_ListFiles
=================
*/
char **FS_ListFiles( const char *path, const char *extension, int *numfiles ) {
	return FS_ListFilteredFiles( path, extension, NULL, numfiles, qfalse );
}

/*
=================
FS_FreeFileList
=================
*/
void FS_FreeFileList( char **list ) {
	int i;

	if ( !fs_searchpaths ) {
		Com_Error( ERR_FATAL, "Filesystem call made without initialization" );
	}

	if ( !list ) {
		return;
	}

	for ( i = 0 ; list[i] ; i++ ) {
		Z_Free( list[i] );
	}

	Z_Free( list );
}


/*
================
FS_GetFileList
================
*/
int FS_GetFileList(  const char *path, const char *extension, char *listbuf, int bufsize ) {
	int nFiles, i, nTotal, nLen;
	char **pFiles = NULL;

	*listbuf = 0;
	nFiles = 0;
	nTotal = 0;

	if ( Q_stricmp( path, "$modlist" ) == 0 ) {
		return FS_GetModList( listbuf, bufsize );
	}

	pFiles = FS_ListFiles( path, extension, &nFiles );

	for ( i = 0; i < nFiles; i++ ) {
		nLen = strlen( pFiles[i] ) + 1;
		if ( nTotal + nLen + 1 < bufsize ) {
			strcpy( listbuf, pFiles[i] );
			listbuf += nLen;
			nTotal += nLen;
		} else {
			nFiles = i;
			break;
		}
	}

	FS_FreeFileList( pFiles );

	return nFiles;
}

/*
=======================
Sys_ConcatenateFileLists

mkv: Naive implementation. Concatenates three lists into a
     new list, and frees the old lists from the heap.

FIXME TTimo those two should move to common.c next to Sys_ListFiles
=======================
 */
static unsigned int Sys_CountFileList(char **list)
{
	int i = 0;

	if (list)
	{
		while (*list)
		{
			list++;
			i++;
		}
	}
	return i;
}

static char** Sys_ConcatenateFileLists( char **list0, char **list1 )
{
	int totalLength = 0;
	char** cat = NULL, **dst, **src;

	totalLength += Sys_CountFileList(list0);
	totalLength += Sys_CountFileList(list1);

	/* Create new list. */
	dst = cat = Z_Malloc( ( totalLength + 1 ) * sizeof( char* ) );

	/* Copy over lists. */
	if (list0)
	{
		for (src = list0; *src; src++, dst++)
			*dst = *src;
	}
	if (list1)
	{
		for (src = list1; *src; src++, dst++)
			*dst = *src;
	}

	// Terminate the list
	*dst = NULL;

	// Free our old lists.
	// NOTE: not freeing their content, it's been merged in dst and still being used
	if (list0) Z_Free( list0 );
	if (list1) Z_Free( list1 );

	return cat;
}

/*
================
FS_GetModDescription
================
*/
void FS_GetModDescription( const char *modDir, char *description, int descriptionLen ) {
	fileHandle_t	descHandle;
	char			descPath[MAX_QPATH];
	int				nDescLen;
	FILE			*file;

	Com_sprintf( descPath, sizeof ( descPath ), "%s%cdescription.txt", modDir, PATH_SEP );
	nDescLen = FS_SV_FOpenFileRead( descPath, &descHandle );

	if ( nDescLen > 0 ) {
		file = FS_FileForHandle(descHandle);
		Com_Memset( description, 0, descriptionLen );
		nDescLen = fread(description, 1, descriptionLen - 1, file);
		if (nDescLen >= 0) {
			description[nDescLen] = '\0';
		}
	} else {
		Q_strncpyz( description, modDir, descriptionLen );
	}

	if ( descHandle ) {
		FS_FCloseFile( descHandle );
	}
}

/*
================
FS_GetModList

Returns a list of mod directory names
A mod directory is a peer to baseq3 with a pk3 in it
The directories are searched in base path, cd path and home path
================
*/
int	FS_GetModList( char *listbuf, int bufsize ) {
	int		nMods, i, j, nTotal, nLen, nPaks, nPotential, nDescLen;
	char **pFiles = NULL;
	char **pPaks = NULL;
	char *name, *path;
	char description[MAX_OSPATH];

	int dummy;
	char **pFiles0 = NULL;
	char **pFiles1 = NULL;
#ifndef STANDALONE
	char **pFiles2 = NULL;
	char **pFiles3 = NULL;
	char **pFiles4 = NULL;
	char **pFiles5 = NULL;
#endif

	qboolean bDrop = qfalse;

	*listbuf = 0;
	nMods = nTotal = 0;

	pFiles0 = Sys_ListFiles( fs_homepath->string, NULL, NULL, &dummy, qtrue );
	pFiles1 = Sys_ListFiles( fs_basepath->string, NULL, NULL, &dummy, qtrue );
#ifndef STANDALONE
	pFiles2 = Sys_ListFiles( fs_steampath->string, NULL, NULL, &dummy, qtrue );
	pFiles3 = Sys_ListFiles( fs_gogpath->string, NULL, NULL, &dummy, qtrue );
#endif
	// we searched for mods in up to four paths
	// it is likely that we have duplicate names now, which we will cleanup below
#ifndef STANDALONE
	pFiles4 = Sys_ConcatenateFileLists( pFiles0, pFiles1 );
	pFiles5 = Sys_ConcatenateFileLists( pFiles2, pFiles3 );
	pFiles = Sys_ConcatenateFileLists( pFiles4, pFiles5 );
#else
	pFiles = Sys_ConcatenateFileLists( pFiles0, pFiles1 );
#endif

	nPotential = Sys_CountFileList(pFiles);

	for ( i = 0 ; i < nPotential ; i++ ) {
		name = pFiles[i];
		// NOTE: cleaner would involve more changes
		// ignore duplicate mod directories
		if (i!=0) {
			bDrop = qfalse;
			for(j=0; j<i; j++)
			{
				if (Q_stricmp(pFiles[j],name)==0) {
					// this one can be dropped
					bDrop = qtrue;
					break;
				}
			}
		}
		if (bDrop) {
			continue;
		}
		// we drop "baseq3" "." and ".."
		if (Q_stricmp(name, com_basegame->string) && Q_stricmpn(name, ".", 1)) {
			// now we need to find some .pk3 files to validate the mod
			// NOTE TTimo: (actually I'm not sure why .. what if it's a mod under developement with no .pk3?)
			// we didn't keep the information when we merged the directory names, as to what OS Path it was found under
			//   so it could be in base path, cd path or home path
			//   we will try each three of them here (yes, it's a bit messy)
			path = FS_BuildOSPath( fs_basepath->string, name, "" );
			nPaks = 0;
			pPaks = Sys_ListFiles(path, ".pk3", NULL, &nPaks, qfalse); 
			Sys_FreeFileList( pPaks ); // we only use Sys_ListFiles to check wether .pk3 files are present

			/* try on home path */
			if ( nPaks <= 0 )
			{
				path = FS_BuildOSPath( fs_homepath->string, name, "" );
				nPaks = 0;
				pPaks = Sys_ListFiles( path, ".pk3", NULL, &nPaks, qfalse );
				Sys_FreeFileList( pPaks );
			}

#ifndef STANDALONE
			/* try on steam path */
			if ( nPaks <= 0 )
			{
				path = FS_BuildOSPath( fs_steampath->string, name, "" );
				nPaks = 0;
				pPaks = Sys_ListFiles( path, ".pk3", NULL, &nPaks, qfalse );
				Sys_FreeFileList( pPaks );
			}

			/* try on gog path */
			if ( nPaks <= 0 )
			{
				path = FS_BuildOSPath( fs_gogpath->string, name, "" );
				nPaks = 0;
				pPaks = Sys_ListFiles( path, ".pk3", NULL, &nPaks, qfalse );
				Sys_FreeFileList( pPaks );
			}
#endif

			if (nPaks > 0) {
				nLen = strlen(name) + 1;
				// nLen is the length of the mod path
				// we need to see if there is a description available
				FS_GetModDescription( name, description, sizeof( description ) );
				nDescLen = strlen(description) + 1;

				if (nTotal + nLen + 1 + nDescLen + 1 < bufsize) {
					strcpy(listbuf, name);
					listbuf += nLen;
					strcpy(listbuf, description);
					listbuf += nDescLen;
					nTotal += nLen + nDescLen;
					nMods++;
				}
				else {
					break;
				}
			}
		}
	}
	Sys_FreeFileList( pFiles );

	return nMods;
}




//============================================================================

/*
================
FS_Dir_f
================
*/
void FS_Dir_f( void ) {
	char    *path;
	char    *extension;
	char    **dirnames;
	int ndirs;
	int i;

	if ( Cmd_Argc() < 2 || Cmd_Argc() > 3 ) {
		Com_Printf( "usage: dir <directory> [extension]\n" );
		return;
	}

	if ( Cmd_Argc() == 2 ) {
		path = Cmd_Argv( 1 );
		extension = "";
	} else {
		path = Cmd_Argv( 1 );
		extension = Cmd_Argv( 2 );
	}

	Com_Printf( "Directory of %s %s\n", path, extension );
	Com_Printf( "---------------\n" );

	dirnames = FS_ListFiles( path, extension, &ndirs );

	for ( i = 0; i < ndirs; i++ ) {
		Com_Printf( "%s\n", dirnames[i] );
	}
	FS_FreeFileList( dirnames );
}

/*
===========
FS_ConvertPath
===========
*/
void FS_ConvertPath( char *s ) {
	while ( *s ) {
		if ( *s == '\\' || *s == ':' ) {
			*s = '/';
		}
		s++;
	}
}

/*
===========
FS_PathCmp

Ignore case and seprator char distinctions
===========
*/
int FS_PathCmp( const char *s1, const char *s2 ) {
	int c1, c2;

	do {
		c1 = *s1++;
		c2 = *s2++;

		if ( c1 >= 'a' && c1 <= 'z' ) {
			c1 -= ( 'a' - 'A' );
		}
		if ( c2 >= 'a' && c2 <= 'z' ) {
			c2 -= ( 'a' - 'A' );
		}

		if ( c1 == '\\' || c1 == ':' ) {
			c1 = '/';
		}
		if ( c2 == '\\' || c2 == ':' ) {
			c2 = '/';
		}

		if ( c1 < c2 ) {
			return -1;      // strings not equal
		}
		if ( c1 > c2 ) {
			return 1;
		}
	} while ( c1 );

	return 0;       // strings are equal
}

/*
================
FS_SortFileList
================
*/
void FS_SortFileList( char **filelist, int numfiles ) {
	int i, j, k, numsortedfiles;
	char **sortedlist;

	sortedlist = Z_Malloc( ( numfiles + 1 ) * sizeof( *sortedlist ) );
	sortedlist[0] = NULL;
	numsortedfiles = 0;
	for ( i = 0; i < numfiles; i++ ) {
		for ( j = 0; j < numsortedfiles; j++ ) {
			if ( FS_PathCmp( filelist[i], sortedlist[j] ) < 0 ) {
				break;
			}
		}
		for ( k = numsortedfiles; k > j; k-- ) {
			sortedlist[k] = sortedlist[k - 1];
		}
		sortedlist[j] = filelist[i];
		numsortedfiles++;
	}
	Com_Memcpy( filelist, sortedlist, numfiles * sizeof( *filelist ) );
	Z_Free( sortedlist );
}

/*
================
FS_NewDir_f
================
*/
void FS_NewDir_f( void ) {
	char    *filter;
	char    **dirnames;
	int ndirs;
	int i;

	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "usage: fdir <filter>\n" );
		Com_Printf( "example: fdir *q3dm*.bsp\n" );
		return;
	}

	filter = Cmd_Argv( 1 );

	Com_Printf( "---------------\n" );

	dirnames = FS_ListFilteredFiles( "", "", filter, &ndirs, qfalse );

	FS_SortFileList( dirnames, ndirs );

	for ( i = 0; i < ndirs; i++ ) {
		FS_ConvertPath( dirnames[i] );
		Com_Printf( "%s\n", dirnames[i] );
	}
	Com_Printf( "%d files listed\n", ndirs );
	FS_FreeFileList( dirnames );
}

/*
============
FS_Path_f

============
*/
void FS_Path_f( void ) {
	searchpath_t    *s;
	int i;

	Com_Printf( "Current search path:\n" );
	for ( s = fs_searchpaths; s; s = s->next ) {
		if ( s->pack ) {
			Com_Printf( "%s (%i files)\n", s->pack->pakFilename, s->pack->numfiles );
			if ( s->pack->unused ) {
				Com_Printf( "    not used: only the newest osp-bin, or the server's, is\n" );
			} else if ( fs_numServerPaks ) {
				if ( !FS_PakIsPure( s->pack ) ) {
					Com_Printf( "    not on the pure list\n" );
				} else {
					Com_Printf( "    on the pure list\n" );
				}
			}
		} else {
			Com_Printf ("%s%c%s\n", s->dir->path, PATH_SEP, s->dir->gamedir );
		}
	}

	Com_Printf( "\n" );
	for ( i = 1 ; i < MAX_FILE_HANDLES ; i++ ) {
		if ( fsh[i].handleFiles.file.o ) {
			Com_Printf( "handle %i: %s\n", i, fsh[i].name );
		}
	}
}

/*
============
FS_TouchFile_f
============
*/
void FS_TouchFile_f( void ) {
	fileHandle_t f;

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "Usage: touchFile <file>\n" );
		return;
	}

	FS_FOpenFileRead( Cmd_Argv( 1 ), &f, qfalse );
	if ( f ) {
		FS_FCloseFile( f );
	}
}

/*
============
FS_Which
============
*/

qboolean FS_Which(const char *filename, void *searchPath)
{
	searchpath_t *search = searchPath;

	if(FS_FOpenFileReadDir(filename, search, NULL, qfalse, qfalse) > 0)
	{
		if(search->pack)
		{
			Com_Printf("File \"%s\" found in \"%s\"\n", filename, search->pack->pakFilename);
			return qtrue;
		}
		else if(search->dir)
		{
			Com_Printf( "File \"%s\" found at \"%s\"\n", filename, search->dir->fullpath);
			return qtrue;
		}
	}

	return qfalse;
}

/*
============
FS_Which_f
============
*/
void FS_Which_f( void ) {
	searchpath_t	*search;
	char		*filename;

	filename = Cmd_Argv(1);

	if ( !filename[0] ) {
		Com_Printf( "Usage: which <file>\n" );
		return;
	}

	// qpaths are not supposed to have a leading slash
	if ( filename[0] == '/' || filename[0] == '\\' ) {
		filename++;
	}

	// just wants to see if file is there
	for(search = fs_searchpaths; search; search = search->next)
	{
		if(FS_Which(filename, search))
			return;
	}

	Com_Printf("File not found: \"%s\"\n", filename);
}

//===========================================================================


// JPW NERVE KLUDGE: "mp_pak*" gets sorted after "pak*", as if it were "zz_pak*"
// (WolfOSP: the names themselves stay as they are)
static int QDECL paksort( const void *a, const void *b ) {
	const char *name[2] = { *(char **)a, *(char **)b };
	char as[2][MAX_OSPATH];
	int i;

	for ( i = 0 ; i < 2 ; i++ ) {
		Q_strncpyz( as[i], name[i], sizeof( as[i] ) );
		if ( !Q_strncmp( as[i], "mp_", 3 ) ) {
			memcpy( as[i], "zz", 2 );
		}
	}
	i = FS_PathCmp( as[0], as[1] );
	return i ? i : FS_PathCmp( name[0], name[1] );
}

/*
================
FS_SkippedPak

Whether a pk3 called FILE is never loaded: the singleplayer game's (JPW NERVE)
and, WolfOSP, the zz_* that RtCW's sorting never found either. Were one loaded,
players on older versions would download it again and again.
================
*/
static qboolean FS_SkippedPak( const char *file ) {
	return !Q_strncmp( file, "sp_", 3 ) || !Q_strncmp( file, "zz_", 3 );
}

/*
================
FS_AddGameDirectory

Sets fs_gamedir, adds the directory to the head of the path,
then loads the zip headers
================
*/
#define MAX_PAKFILES    1024
void FS_AddGameDirectory( const char *path, const char *dir, qboolean allowUnzippedDLLs ) {
	searchpath_t    *sp;
	int i;
	searchpath_t    *search;
	pack_t          *pak;
	char            curpath[MAX_OSPATH + 1], *pakfile;
	int numfiles;
	char            **pakfiles;
	char            *sorted[MAX_PAKFILES];
#ifdef DEDICATED
	char            **keyfiles = NULL;
	int numkeys = 0;
#endif

	// find all pak files in this directory
	Q_strncpyz(curpath, FS_BuildOSPath(path, dir, ""), sizeof(curpath));
	curpath[strlen(curpath) - 1] = '\0';	// strip the trailing slash

	// this fixes the case where fs_basepath is the same as fs_cdpath
	// which happens on full installs
	for ( sp = fs_searchpaths ; sp ; sp = sp->next ) {
		if ( sp->dir && !Q_stricmp( sp->dir->path, path ) && !Q_stricmp( sp->dir->gamedir, dir ) ) {
			return;         // we've already got this one
		}
	}

	Q_strncpyz( fs_gamedir, dir, sizeof( fs_gamedir ) );

	// find all pak files in this directory
	pakfile = FS_BuildOSPath( path, dir, "" );
	pakfile[ strlen( pakfile ) - 1 ] = 0; // strip the trailing slash

	pakfiles = Sys_ListFiles( pakfile, ".pk3", NULL, &numfiles, qfalse );

	// sort them so that later alphabetic matches override
	// earlier ones.  This makes pak1.pk3 override pak0.pk3
	if ( numfiles > MAX_PAKFILES ) {
		numfiles = MAX_PAKFILES;
	}
	for ( i = 0 ; i < numfiles ; i++ ) {
		if ( pakfiles ) {
			sorted[i] = pakfiles[i];
		}
	}

#ifdef DEDICATED
	// WolfOSP: a key file, NAME.pakkey, stands in for a NAME.pk3 that only
	// players need (a texture pack). It has the pak's file names and checksums
	// but not the files (MP/misc/osp/make-pakkey.py), which puts the pak on a
	// pure server's list. Only a dedicated server reads it, as a client would
	// take the files for broken ones, and only in main: of the mod's folder
	// players are asked to download every pak they lack
	if ( !Q_stricmp( dir, BASEGAME ) ) {
		keyfiles = Sys_ListFiles( curpath, ".pakkey", NULL, &numkeys, qfalse );
		for ( i = 0 ; i < numkeys && numfiles < MAX_PAKFILES ; i++ ) {
			sorted[numfiles++] = keyfiles[i];
		}
	}
#endif

	qsort( sorted, numfiles, sizeof(char*), paksort );

	for ( i = 0 ; i < numfiles ; i++ ) {
		if ( !Q_strncmp( sorted[i], "zz_", 3 ) ) {
			Com_Printf( S_COLOR_YELLOW "%s isn't loaded: RtCW never loads a pk3 named zz_, give it another name\n",
				FS_BuildOSPath( path, dir, sorted[i] ) );
		}
		if ( !FS_SkippedPak( sorted[i] ) ) {
			pakfile = FS_BuildOSPath( path, dir, sorted[i] );
			if ( ( pak = FS_LoadZipFile( pakfile, sorted[i] ) ) == 0 ) {
				continue;
			}
			Q_strncpyz(pak->pakPathname, curpath, sizeof(pak->pakPathname));
			// store the game name for downloading
			strcpy( pak->pakGamename, dir );

			search = Z_Malloc( sizeof( searchpath_t ) );
			search->pack = pak;
			search->next = fs_searchpaths;
			fs_searchpaths = search;
		}
	}

	// done
	Sys_FreeFileList( pakfiles );
#ifdef DEDICATED
	Sys_FreeFileList( keyfiles );
#endif

	//
	// add the directory to the search path
	//
	search = Z_Malloc (sizeof(searchpath_t));
	search->dir = Z_Malloc( sizeof( *search->dir ) );

	Q_strncpyz(search->dir->path, path, sizeof(search->dir->path));
	Q_strncpyz(search->dir->fullpath, curpath, sizeof(search->dir->fullpath));
	Q_strncpyz(search->dir->gamedir, dir, sizeof(search->dir->gamedir));
	search->dir->allowUnzippedDLLs = allowUnzippedDLLs;

	search->next = fs_searchpaths;
	fs_searchpaths = search;
}

/*
================
FS_idPak
================
*/
qboolean FS_idPak(char *pak, char *base, int numPaks) {
	int i;

	if ( !FS_FilenameCompare( pak, va( "%s/mp_bin", base ) ) ) {
		return qtrue;
	}

	for ( i = 0; i < NUM_ID_PAKS; i++ ) {
		if ( !FS_FilenameCompare( pak, va( "%s/mp_bin%d", base, i ) ) ) {
			break;
		}
		if ( !FS_FilenameCompare( pak, va( "%s/pak%d", base, i ) ) ) {
			break;
		}
// JPW NERVE -- this fn prevents external sources from downloading/overwriting official files, so exclude both SP and MP files from this list as well
		if ( !FS_FilenameCompare( pak, va( "%s/mp_pak%d",base,i ) ) ) {
			break;
		}
		if ( !FS_FilenameCompare( pak, va( "%s/sp_pak%d",base,i + 1) ) ) {
			break;
		}
// jpw
	}
	if ( i < numPaks ) {
		return qtrue;
	}
	return qfalse;
}

/*
================
FS_BadWindowsName

WolfOSP: whether Windows has no file or folder called NAME (up to a '/'): for a
character no name may have, or as it is one of its devices ("con", also
"com1.pk3.tmp")
================
*/
static qboolean FS_BadWindowsName( const char *name ) {
	static const char *const devices[] = { "con", "prn", "aux", "nul", "conin$", "conout$" };
	const char *c;
	int len = strcspn( name, "./" ), i;

	for ( c = name ; *c && *c != '/' ; c++ ) {
		if ( (unsigned char)*c < ' ' || strchr( ":*?<>|\"", *c ) ) {
			return qtrue;
		}
	}

	while ( len > 0 && name[len - 1] == ' ' ) {
		len--;
	}
	if ( len == 4 && name[3] >= '0' && name[3] <= '9' ) {
		return !Q_stricmpn( name, "com", 3 ) || !Q_stricmpn( name, "lpt", 3 );
	}
	for ( i = 0 ; i < ARRAY_LEN( devices ) ; i++ ) {
		if ( len == strlen( devices[i] ) && !Q_stricmpn( name, devices[i], len ) ) {
			return qtrue;
		}
	}
	return qfalse;
}

/*
================
FS_InvalidPakName

WolfOSP: a server names the pk3 files a client gets from it, and the client
saves them under these names. True for any but "folder/file"; for one with the
@ that stands between the names in the list of downloads; for one too long:
cut off, it would lose its .pk3 and become any file the server likes; for one
no file can have on every system, or that would never be loaded; and for one
that doesn't arrive as it is (a space parts the names, a '%' or a letter
outside ASCII becomes a '.', no info string takes a ';').
================
*/
static qboolean FS_InvalidPakName( const char *name ) {
	// the most a name gets added (FS_ComparePaks, CL_BeginDownload)
	int len = strlen( name ) + strlen( ".12345678.pk3.tmp" );
	const char *file = strchr( name, '/' ), *c;

	for ( c = name ; *c ; c++ ) {
		if ( *c <= ' ' || *c > '~' || *c == '%' || *c == ';' ) {
			return qtrue;
		}
	}
	// (Windows leaves out the dots at the end of a folder's name)
	if ( !file || file == name || file[-1] == '.' || !file[1] || strchr( file + 1, '/' ) ) {
		return qtrue;
	}
	return strpbrk( name, "\\@" ) || strstr( name, ".." ) || FS_BadWindowsName( name ) || FS_BadWindowsName( file + 1 )
		|| FS_SkippedPak( file + 1 ) || len >= MAX_ZPATH
		|| strlen( fs_homepath->string ) + 1 + len >= MAX_OSPATH;
}

/*
================
FS_InvalidGameDir

return true if path is a reference to current directory or directory traversal
or a sub-directory
================
*/
qboolean FS_InvalidGameDir( const char *gamedir ) {
	int len = strlen( gamedir );

	if ( !strcmp( gamedir, "." ) || !strcmp( gamedir, ".." )
		|| strchr( gamedir, '/' ) || strchr( gamedir, '\\' ) ) {
		return qtrue;
	}
	// WolfOSP: a name the game's buffers hold whole (MAX_QPATH: cl_oldGame,
	// CL_ParseGamestate's oldGame, the bans' game folder in sv_init.c)
	if ( len >= MAX_QPATH ) {
		return qtrue;
	}
#ifdef _WIN32
	// WolfOSP: with a ':', or a dot or space at the end, the name reaches a
	// folder under another name ("osp::$INDEX_ALLOCATION" and "osp." are osp);
	// the others can't be made, which would end the game
	if ( FS_BadWindowsName( gamedir ) || ( len && ( gamedir[len - 1] == '.' || gamedir[len - 1] == ' ' ) ) ) {
		return qtrue;
	}
#endif

	return qfalse;
}

/*
================
FS_LocalGameDir

WolfOSP: puts a server's game folder NAME (SIZE: of its buffer) into the
letters the folder has here: "OSP", as a Windows server may call it, is the
player's osp. The folder in use comes first. Of others, in the install and the
home folder, one with pk3s comes before one without, then the installed one
before the home folder's, then the very name.
================
*/
void FS_LocalGameDir( char *name, int size ) {
	const char *paths[2];
	char found[MAX_QPATH];
	char **dirs, **paks;
	int i, j, rank, best = -1, numDirs, numPaks;

	if ( !*name ) {
		return;
	}
	if ( !Q_stricmp( name, fs_gamedirvar->string ) ) {
		Q_strncpyz( name, fs_gamedirvar->string, size );
		return;
	}
	paths[0] = fs_basepath->string;
	paths[1] = fs_homepath->string;
	for ( i = 0 ; i < ARRAY_LEN( paths ) ; i++ ) {
		numDirs = 0;
		dirs = Sys_ListFiles( paths[i], "/", NULL, &numDirs, qtrue );
		for ( j = 0 ; j < numDirs ; j++ ) {
			if ( Q_stricmp( dirs[j], name ) ) {
				continue;
			}
			numPaks = 0;
			paks = Sys_ListFiles( FS_BuildOSPath( paths[i], dirs[j], "" ), ".pk3", NULL, &numPaks, qfalse );
			Sys_FreeFileList( paks );
			rank = ( numPaks ? 4 : 0 ) + ( i ? 0 : 2 ) + ( strcmp( dirs[j], name ) ? 0 : 1 );
			if ( rank > best ) {
				best = rank;
				Q_strncpyz( found, dirs[j], sizeof( found ) );
			}
		}
		Sys_FreeFileList( dirs );
	}
	if ( best >= 0 ) {
		Q_strncpyz( name, found, size );
	}
}

/*
================
FS_LocalPakName

WolfOSP: the name a pk3 of the server's gets here: its folder in the letters
of ours (FS_LocalGameDir), or the file went to a folder the game doesn't look
in. NULL if this game doesn't load the folder (the server's fs_basegame): the
pk3 would still be missing after its download, and be downloaded again without
end.
================
*/
static const char *FS_LocalPakName( const char *name ) {
	const char *const folders[] = { fs_gamedirvar->string, fs_basegame->string, com_basegame->string, BASEGAME };
	static char local[MAX_ZPATH];
	int i, len;

	for ( i = 0 ; i < ARRAY_LEN( folders ) ; i++ ) {
		len = strlen( folders[i] );
		if ( len && !Q_stricmpn( name, folders[i], len ) && name[len] == '/' ) {
			Q_strncpyz( local, name, sizeof( local ) );
			Com_Memcpy( local, folders[i], len );
			return local;
		}
	}
	return NULL;
}

/*
================
FS_ComparePaks

----------------
dlstring == qtrue

Returns a list of pak files that we should download from the server. They all get stored
in the current gamedir and an FS_Restart will be fired up after we download them all.

The string is the format:

@remotename@localname [repeat]

static int		fs_numServerReferencedPaks;
static int		fs_serverReferencedPaks[MAX_SEARCH_PATHS];
static char		*fs_serverReferencedPakNames[MAX_SEARCH_PATHS];

----------------
dlstring == qfalse

we are not interested in a download string format, we want something human-readable
(this is used for diagnostics while connecting to a pure server)

================
*/
qboolean FS_ComparePaks( char *neededpaks, int len, qboolean dlstring ) {
	searchpath_t    *sp;
	qboolean havepak;
	char *origpos = neededpaks;
	const char *localName;
	int i;

	if ( !fs_numServerReferencedPaks )
		return qfalse; // Server didn't send any pack information along

	*neededpaks = 0;

	for ( i = 0 ; i < fs_numServerReferencedPaks ; i++ )
	{
		// Ok, see if we have this pak file
		havepak = qfalse;

		// never autodownload any of the id paks
		if(FS_idPak(fs_serverReferencedPakNames[i], BASEGAME, NUM_ID_PAKS))
		{
			continue;
		}

		// Make sure the server cannot make us write to non-quake3 directories.
		if(FS_InvalidPakName(fs_serverReferencedPakNames[i]))
		{
			Com_Printf(S_COLOR_YELLOW "WARNING: Invalid download name %s\n", fs_serverReferencedPakNames[i]);
			continue;
		}

		for ( sp = fs_searchpaths ; sp ; sp = sp->next ) {
			if ( sp->pack && sp->pack->checksum == fs_serverReferencedPaks[i] ) {
				havepak = qtrue; // This is it!
				break;
			}
		}

		if ( !havepak && fs_serverReferencedPakNames[i] && *fs_serverReferencedPakNames[i] ) {
			// Don't got it
			localName = FS_LocalPakName( fs_serverReferencedPakNames[i] );
			if ( !localName ) {
				Com_Printf( S_COLOR_YELLOW "WARNING: %s.pk3 of the server's is missing, and is not downloaded: "
					"this game doesn't load its folder\n", fs_serverReferencedPakNames[i] );
				continue;
			}

			if ( dlstring ) {
				// We need this to make sure we won't hit the end of the buffer or the server could
				// overwrite non-pk3 files on clients by writing so much crap into neededpaks that
				// Q_strcat cuts off the .pk3 extension.

				origpos += strlen(origpos);

				// Remote name
				Q_strcat( neededpaks, len, "@" );
				Q_strcat( neededpaks, len, fs_serverReferencedPakNames[i] );
				Q_strcat( neededpaks, len, ".pk3" );

				// Local name
				Q_strcat( neededpaks, len, "@" );
				// Do we have one with the same name?
				if ( FS_SV_FileExists( va( "%s.pk3", localName ) ) ) {
					char st[MAX_ZPATH];
					// We already have one called this, we need to download it to another name
					// Make something up with the checksum in it
					Com_sprintf( st, sizeof( st ), "%s.%08x.pk3", localName, fs_serverReferencedPaks[i] );
					Q_strcat( neededpaks, len, st );
				} else
				{
					Q_strcat( neededpaks, len, localName );
					Q_strcat( neededpaks, len, ".pk3" );
				}

				// Find out whether it might have overflowed the buffer and don't add this file to the
				// list if that is the case.
				if(strlen(origpos) + (origpos - neededpaks) >= len - 1)
				{
					*origpos = '\0';
					break;
				}
			} else
			{
				Q_strcat( neededpaks, len, fs_serverReferencedPakNames[i] );
				Q_strcat( neededpaks, len, ".pk3" );
				// Do we have one with the same name?
				if ( FS_SV_FileExists( va( "%s.pk3", localName ) ) ) {
					Q_strcat( neededpaks, len, " (local file exists with wrong checksum)" );
				}
				Q_strcat( neededpaks, len, "\n" );
			}
		}
	}

	if ( *neededpaks ) {
		Com_Printf( "Need paks: %s\n", neededpaks );
		return qtrue;
	}

	return qfalse; // We have them all
}

/*
================
FS_Shutdown

Frees all resources.
================
*/
void FS_Shutdown( qboolean closemfp ) {
	searchpath_t    *p, *next;
	int i;

	for ( i = 0; i < MAX_FILE_HANDLES; i++ ) {
		if ( fsh[i].fileSize ) {
			FS_FCloseFile( i );
		}
	}

	// free everything
	for ( p = fs_searchpaths ; p ; p = next ) {
		next = p->next;

		if(p->pack)
			FS_FreePak(p->pack);
		if (p->dir)
			Z_Free(p->dir);

		Z_Free(p);
	}

	// any FS_ calls will now be an error until reinitialized
	fs_searchpaths = NULL;

	Cmd_RemoveCommand( "path" );
	Cmd_RemoveCommand( "dir" );
	Cmd_RemoveCommand( "fdir" );
	Cmd_RemoveCommand( "touchFile" );
	Cmd_RemoveCommand( "which" );

#ifdef FS_MISSING
	if ( closemfp ) {
		fclose( missingFiles );
	}
#endif
}

/*
================
FS_ReorderPurePaks
NOTE TTimo: the reordering that happens here is not reflected in the cvars (\cvarlist *pak*)
  this can lead to misleading situations, see show_bug.cgi?id=540
================
*/
static void FS_ReorderPurePaks( void ) {
	searchpath_t *s;
	int i;
	searchpath_t **p_insert_index, // for linked list reordering
	**p_previous;     // when doing the scan

	fs_reordered = qfalse;

	// only relevant when connected to pure server
	if ( !fs_numServerPaks ) {
		return;
	}

	p_insert_index = &fs_searchpaths; // we insert in order at the beginning of the list
	for ( i = 0 ; i < fs_numServerPaks ; i++ ) {
		p_previous = p_insert_index; // track the pointer-to-current-item
		for ( s = *p_insert_index; s; s = s->next ) { // the part of the list before p_insert_index has been sorted already
			if ( s->pack && fs_serverPaks[i] == s->pack->checksum ) {
				fs_reordered = qtrue;
				// move this element to the insert list
				*p_previous = s->next;
				s->next = *p_insert_index;
				*p_insert_index = s;
				// increment insert list
				p_insert_index = &s->next;
				break; // iterate to next server pack
			}
			p_previous = &s->next;
		}
	}

}

static void FS_PickOspBins( void );

/*
================
FS_Startup
================
*/
static void FS_Startup( const char *gameName ) {
	const char *homePath;

	Com_Printf( "----- FS_Startup -----\n" );

	fs_packFiles = 0;

	fs_debug = Cvar_Get( "fs_debug", "0", 0 );
	fs_basepath = Cvar_Get ("fs_basepath", Sys_DefaultInstallPath(), CVAR_INIT|CVAR_PROTECTED );
	fs_basegame = Cvar_Get( "fs_basegame", "", CVAR_INIT|CVAR_PROTECTED );
	homePath = Sys_DefaultHomePath();
	if (!homePath || !homePath[0]) {
		homePath = fs_basepath->string;
	}
	fs_homepath = Cvar_Get ("fs_homepath", homePath, CVAR_INIT|CVAR_PROTECTED );
	fs_gamedirvar = Cvar_Get( "fs_game", DEFAULT_FSGAME, CVAR_INIT | CVAR_SYSTEMINFO );

	if (!gameName[0]) {
		Cvar_ForceReset( "com_basegame" );
		gameName = com_basegame->string;
	}

	if (!FS_FilenameCompare(fs_gamedirvar->string, gameName)) {
		// This is the standard base game. Servers and clients should
		// use "" and not the standard basegame name because this messes
		// up pak file negotiation and lots of other stuff
		// (WolfOSP: "", not fs_game's default, which is a mod's folder)
		Cvar_Set( "fs_game", "" );
	}

	if (FS_InvalidGameDir(gameName)) {
		Com_Error( ERR_DROP, "Invalid com_basegame '%s'", gameName );
	}
	if (FS_InvalidGameDir(fs_basegame->string)) {
		Com_Error( ERR_DROP, "Invalid fs_basegame '%s'", fs_basegame->string );
	}
	if (FS_InvalidGameDir(fs_gamedirvar->string)) {
		Com_Error( ERR_DROP, "Invalid fs_game '%s'", fs_gamedirvar->string );
	}

	// add search path elements in reverse priority order
#ifndef STANDALONE
	fs_gogpath = Cvar_Get ("fs_gogpath", Sys_GogPath(), CVAR_INIT|CVAR_PROTECTED );
	if (fs_gogpath->string[0]) {
		FS_AddGameDirectory( fs_gogpath->string, gameName, qtrue );
	}

	fs_steampath = Cvar_Get ("fs_steampath", Sys_SteamPath(), CVAR_INIT|CVAR_PROTECTED );
	if (fs_steampath->string[0]) {
		FS_AddGameDirectory( fs_steampath->string, gameName, qtrue );
	}
#endif

	if ( fs_basepath->string[0] ) {
		FS_AddGameDirectory( fs_basepath->string, gameName, qtrue );
	}

#ifdef __APPLE__
	fs_apppath = Cvar_Get ("fs_apppath", Sys_DefaultAppPath(), CVAR_INIT|CVAR_PROTECTED );
	// Make MacOSX also include the base path included with the .app bundle
	if (fs_apppath->string[0])
		FS_AddGameDirectory(fs_apppath->string, gameName, qtrue);
#endif
	
	// NOTE: same filtering below for mods and basegame
	if (fs_homepath->string[0] && Q_stricmp(fs_homepath->string,fs_basepath->string)) {
		FS_CreatePath ( fs_homepath->string );
		FS_AddGameDirectory( fs_homepath->string, gameName, qtrue );
	}

	// check for additional base game so mods can be based upon other mods
	if ( fs_basegame->string[0] && Q_stricmp( fs_basegame->string, gameName ) ) {
#ifndef STANDALONE
		if (fs_gogpath->string[0]) {
			FS_AddGameDirectory( fs_gogpath->string, fs_basegame->string, qtrue );
		}

		if ( fs_steampath->string[0] ) {
			FS_AddGameDirectory( fs_steampath->string, fs_basegame->string, qtrue );
		}
#endif

		if ( fs_basepath->string[0] ) {
			FS_AddGameDirectory( fs_basepath->string, fs_basegame->string, qtrue );
		}

		if ( fs_homepath->string[0] && Q_stricmp( fs_homepath->string,fs_basepath->string ) ) {
			FS_AddGameDirectory( fs_homepath->string, fs_basegame->string, qtrue );
		}
	}

	// check for additional game folder for mods
	if ( fs_gamedirvar->string[0] && Q_stricmp( fs_gamedirvar->string, gameName ) ) {
#ifndef STANDALONE
		if (fs_gogpath->string[0]) {
			FS_AddGameDirectory( fs_gogpath->string, fs_gamedirvar->string, qtrue );
		}

		if ( fs_steampath->string[0] ) {
			FS_AddGameDirectory( fs_steampath->string, fs_gamedirvar->string, qtrue );
		}
#endif

		if ( fs_basepath->string[0] ) {
			FS_AddGameDirectory( fs_basepath->string, fs_gamedirvar->string, qtrue );
		}

		if ( fs_homepath->string[0] && Q_stricmp( fs_homepath->string,fs_basepath->string ) ) {
			FS_AddGameDirectory( fs_homepath->string, fs_gamedirvar->string, qtrue );
		}
	}

#ifndef STANDALONE
	if (!com_standalone->integer) {
		Com_ReadCDKey(BASEGAME);
		if (fs_gamedirvar->string[0]) {
			Com_AppendCDKey(fs_gamedirvar->string);
		}
	}
#endif

	// add our commands
	Cmd_AddCommand( "path", FS_Path_f );
	Cmd_AddCommand( "dir", FS_Dir_f );
	Cmd_AddCommand( "fdir", FS_NewDir_f );
	Cmd_AddCommand( "touchFile", FS_TouchFile_f );
	Cmd_AddCommand ("which", FS_Which_f );

	FS_PickOspBins();

	// show_bug.cgi?id=506
	// reorder the pure pk3 files according to server order
	FS_ReorderPurePaks();

	// print the current search paths
	FS_Path_f();

	fs_gamedirvar->modified = qfalse; // We just loaded, it's not modified

	Com_Printf( "----------------------\n" );

#ifdef FS_MISSING
	if ( missingFiles == NULL ) {
		missingFiles = Sys_FOpen( "\\missing.txt", "ab" );
	}
#endif
	Com_Printf( "%d files in pk3 files\n", fs_packFiles );
}

#ifndef STANDALONE
/*
===================
FS_CheckMPPaks

Check whether any of the original id pak files is present,
and start up in standalone mode, if there are none and a
different com_basegame was set.
Note: If you're building a game that doesn't depend on the
RTCW media mp_pak0.pk3, you'll want to remove this by defining
STANDALONE in q_shared.h
===================
*/
static void FS_CheckMPPaks( void )
{
	searchpath_t	*path;
	pack_t		*curpack;
	const char	*pakBasename;
	unsigned int foundPak = 0;

	for( path = fs_searchpaths; path; path = path->next )
	{
		if(!path->pack)
			continue;
		
		curpack = path->pack;
		pakBasename = curpack->pakBasename;

		if(!Q_stricmpn( curpack->pakGamename, BASEGAME, MAX_OSPATH )
			&& strlen(pakBasename) == 7 && !Q_stricmpn( pakBasename, "mp_pak", 6 )
			&& pakBasename[6] >= '0' && pakBasename[6] <= '0' + NUM_MP_PAKS - 1)
		{
			if( curpack->checksum != mppak_checksums[pakBasename[6]-'0'] )
			{
				if(pakBasename[6] == '0')
				{
					Com_Printf("\n\n"
						"**************************************************\n"
						"WARNING: " BASEGAME "/mp_pak0.pk3 is present but its checksum (%u)\n"
						"is not correct. Please re-copy mp_pak0.pk3 from your\n"
						"legitimate RTCW CDROM.\n"
						"**************************************************\n\n\n",
						curpack->checksum );
				}
				else
				{
					Com_Printf("\n\n"
						"**************************************************\n"
						"WARNING: " BASEGAME "/mp_pak%d.pk3 is present but its checksum (%u)\n"
						"is not correct. Please re-install the point release\n"
						"**************************************************\n\n\n",
						pakBasename[6]-'0', curpack->checksum );
				}
			}

			foundPak |= 1<<(pakBasename[6]-'0');
		}
		else
		{
			int index;
			
			// Finally check whether this pak's checksum is listed because the user tried
			// to trick us by renaming the file, and set foundPak's highest bit to indicate this case.
			
			for(index = 0; index < ARRAY_LEN(mppak_checksums); index++)
			{
				if(curpack->checksum == mppak_checksums[index])
				{
					Com_Printf("\n\n"
						"**************************************************\n"
						"WARNING: %s is renamed pak file %s%cmp_pak%d.pk3\n"
						"Running in standalone mode won't work\n"
						"Please rename, or remove this file\n"
						"**************************************************\n\n\n",
						curpack->pakFilename, BASEGAME, PATH_SEP, index);


					foundPak |= 0x80000000;
				}
			}

		}
	}

	if(!foundPak && Q_stricmp(com_basegame->string, BASEGAME))
	{
		Cvar_Set("com_standalone", "1");
	}
	else
		Cvar_Set("com_standalone", "0");


	if(!com_standalone->integer && (foundPak & 0x3f) != 0x3f)
	{
		char errorText[MAX_STRING_CHARS] = "";
		char missingPaks[MAX_STRING_CHARS] = "";
		int i = 0;

		if((foundPak & 0x3f) != 0x3f)
		{
			for( i = 0; i < NUM_MP_PAKS; i++ ) {
				if ( !( foundPak & ( 1 << i ) ) ) {
					Q_strcat( missingPaks, sizeof( missingPaks ), va( "mp_pak%d.pk3 ", i ) );
				}
			}

			Q_strcat( errorText, sizeof( errorText ),
				va( "\n\nPoint Release files are missing: %s \n"
				"Please re-install the 1.41 point release.\n\n", missingPaks ) );
		}

		Com_Error(ERR_FATAL, "%s", errorText);
	}
}


/*
===================
FS_CheckPak0

Check whether any of the original id pak files is present,
and start up in standalone mode, if there are none and a
different com_basegame was set.
Note: If you're building a game that doesn't depend on the
RTCW media pak0.pk3, you'll want to remove this by defining
STANDALONE in q_shared.h
===================
*/
static void FS_CheckPak0( void )
{
	searchpath_t	*path;
	pack_t		*curpack;
	const char	*pakBasename;
	qboolean founddemo = qfalse;
	unsigned int foundPak = 0;

	for( path = fs_searchpaths; path; path = path->next )
	{
		if(!path->pack)
			continue;
		
		curpack = path->pack;
		pakBasename = curpack->pakBasename;

		if(!Q_stricmpn( curpack->pakGamename, "demomain", MAX_OSPATH )
			&& !Q_stricmpn( pakBasename, "pak0", MAX_OSPATH ))
		{
			if(curpack->checksum == DEMO_PAK0_CHECKSUM)
				founddemo = qtrue;
		}

		else if(!Q_stricmpn( curpack->pakGamename, BASEGAME, MAX_OSPATH )
			&& strlen(pakBasename) == 4 && !Q_stricmpn( pakBasename, "pak", 3 )
			&& pakBasename[3] >= '0' && pakBasename[3] <= '0' + NUM_ID_PAKS - 1)
		{
			if( curpack->checksum != pak_checksums[pakBasename[3]-'0'] )
			{
				if(pakBasename[3] == '0')
				{
					Com_Error( ERR_FATAL, BASEGAME "/pak0.pk3 is present but its checksum (%u) is not correct. "
						"Please re-copy pak0.pk3 from your legitimate RTCW CDROM.", curpack->checksum );
				}
				/*
				else
				{
					Com_Printf("\n\n"
						"**************************************************\n"
						"WARNING: " BASEGAME "/pak%d.pk3 is present but its checksum (%u)\n"
						"is not correct. Please re-install the point release\n"
						"**************************************************\n\n\n",
						pakBasename[3]-'0', curpack->checksum );
				}
				*/
			}

			foundPak |= 1<<(pakBasename[3]-'0');
		}
		else
		{
			int index;
			
			// Finally check whether this pak's checksum is listed because the user tried
			// to trick us by renaming the file, and set foundPak's highest bit to indicate this case.
			
			for(index = 0; index < ARRAY_LEN(pak_checksums); index++)
			{
				if(curpack->checksum == pak_checksums[index])
				{
					Com_Printf("\n\n"
						"**************************************************\n"
						"WARNING: %s is renamed pak file %s%cpak%d.pk3\n"
						"Running in standalone mode won't work\n"
						"Please rename, or remove this file\n"
						"**************************************************\n\n\n",
						curpack->pakFilename, BASEGAME, PATH_SEP, index);


					foundPak |= 0x80000000;
				}
			}
		}
	}

	if(!foundPak && Q_stricmp(com_basegame->string, BASEGAME))
	{
		Cvar_Set("com_standalone", "1");
	}
	else
		Cvar_Set("com_standalone", "0");

	if(!com_standalone->integer)
	{
		if(!(foundPak & 0x01))
		{
			if(founddemo)
			{
				Com_Printf( "\n\n"
					"**************************************************\n"
					"WARNING: It looks like you're using pak0.pk3\n"
					"from the demo. This may work fine, but it is not\n"
					"guaranteed or supported.\n"
					"**************************************************\n\n\n" );
				
				foundPak |= 0x01;
			}
		}
	}


	if(!com_standalone->integer && (foundPak & 0x01) != 0x01)
	{
		char errorText[MAX_STRING_CHARS] = "";

		if((foundPak & 0x01) != 0x01)
		{
			Q_strcat(errorText, sizeof(errorText),
				"\n\n\"pak0.pk3\" is missing. Please copy it\n"
				"from your legitimate RTCW CDROM.\n\n");
		}

		Q_strcat(errorText, sizeof(errorText),
			va("Also check that your WolfOSP executable is in\n"
				"the correct place and that every file\n"
				"in the \"%s\" directory is present and readable.\n\n", BASEGAME));

		Com_Error(ERR_FATAL, "%s", errorText);
	}

	if(!founddemo)
		FS_CheckMPPaks();
	
}
#endif

/*
=====================
FS_LoadedPakChecksums

Returns a space separated string containing the checksums of all loaded pk3 files.
Servers with sv_pure set will get this string and pass it to clients.
=====================
*/
const char *FS_LoadedPakChecksums( void ) {
	static char info[BIG_INFO_STRING];
	searchpath_t    *search;

	info[0] = 0;

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		// is the element a pak file? (WolfOSP: one that is used)
		if ( !search->pack || search->pack->unused ) {
			continue;
		}

		Q_strcat( info, sizeof( info ), va( "%i ", search->pack->checksum ) );
	}

	return info;
}

/*
=====================
FS_LoadedPakNames

Returns a space separated string containing the names of all loaded pk3 files.
=====================
*/
const char *FS_LoadedPakNames( void ) {
	static char info[BIG_INFO_STRING];
	searchpath_t    *search;

	info[0] = 0;

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		// is the element a pak file? (WolfOSP: one that is used)
		if ( !search->pack || search->pack->unused ) {
			continue;
		}

		if ( *info ) {
			Q_strcat( info, sizeof( info ), " " );
		}
		Q_strcat( info, sizeof( info ), search->pack->pakBasename );
	}

	return info;
}

/*
=====================
FS_LoadedPakPureChecksums

Returns a space separated string containing the pure checksums of all loaded pk3 files.
Servers with sv_pure use these checksums to compare with the checksums the clients send
back to the server.
=====================
*/
const char *FS_LoadedPakPureChecksums( void ) {
	static char info[BIG_INFO_STRING];
	searchpath_t    *search;

	info[0] = 0;

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		// is the element a pak file? (WolfOSP: one that is used)
		if ( !search->pack || search->pack->unused ) {
			continue;
		}

		Q_strcat( info, sizeof( info ), va( "%i ", search->pack->pure_checksum ) );
	}

	return info;
}

/*
=====================
FS_RequiredPak

Whether the players need PACK (NULL: not a pk3): all pk3s of the fs_game
folder, and the referenced ones of the base game's
WolfOSP: that are used
=====================
*/
static qboolean FS_RequiredPak( const pack_t *pack ) {
	return pack && !pack->unused &&
		( pack->referenced || Q_stricmpn( pack->pakGamename, com_basegame->string, strlen( com_basegame->string ) ) );
}

/*
=====================
FS_PakFoundByName

WolfOSP: whether the server finds a pk3 that is asked for as NAME.pk3: on Linux
not one called NAME.PK3
=====================
*/
static qboolean FS_PakFoundByName( const pack_t *pack ) {
#ifndef _WIN32
	if ( COM_CompareExtension( pack->pakFilename, ".pk3" ) && strcmp( COM_GetExtension( pack->pakFilename ), "pk3" ) ) {
		return qfalse;
	}
#endif
	return qtrue;
}

/*
=====================
FS_PakNotOffered

WolfOSP: why the players aren't told of a pk3 they need (NULL if they are):
what can't be downloaded kept out everyone who lacks it. "" for a copy of one
they are told of
=====================
*/
static const char *FS_PakNotOffered( const pack_t *pack ) {
	const searchpath_t *search;
	const pack_t *first;

	if ( FS_InvalidPakName( va( "%s/%s", pack->pakGamename, pack->pakBasename ) ) ) {
		return "it can't be downloaded under this name";
	}
	if ( !FS_PakFoundByName( pack ) ) {
		return "its name must end in .pk3, in small letters";
	}
	// of two with one name, in the home folder and the install, the one found
	// first is sent (a key file isn't)
	for ( search = fs_searchpaths ; search && search->pack != pack ; search = search->next ) {
		first = search->pack;
		if ( !first || strcmp( first->pakGamename, pack->pakGamename ) || strcmp( first->pakBasename, pack->pakBasename ) ||
			 COM_CompareExtension( first->pakFilename, ".pakkey" ) || !FS_PakFoundByName( first ) ) {
			continue;
		}
		if ( first->checksum != pack->checksum ) {
			return va( "they get %s", first->pakFilename );
		}
		if ( FS_RequiredPak( first ) ) {
			return "";
		}
	}
	return NULL;
}

/*
=====================
FS_ReferencedPakChecksums

Returns a space separated string containing the checksums of all referenced pk3 files.
The server will send this to the clients so they can check which files should be auto-downloaded.
=====================
*/
const char *FS_ReferencedPakChecksums( void ) {
	static char info[BIG_INFO_STRING];
	searchpath_t *search;

	info[0] = 0;

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		if ( FS_RequiredPak( search->pack ) && !FS_PakNotOffered( search->pack ) ) {
			Q_strcat( info, sizeof( info ), va( "%i ", search->pack->checksum ) );
		}
	}

	return info;
}

/*
=====================
FS_ReferencedPakNames

Returns a space separated string containing the names of all referenced pk3 files.
The server will send this to the clients so they can check which files should be auto-downloaded.
=====================
*/
const char *FS_ReferencedPakNames( void ) {
	static char info[BIG_INFO_STRING];
	searchpath_t    *search;

	info[0] = 0;

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		if ( FS_RequiredPak( search->pack ) && !FS_PakNotOffered( search->pack ) ) {
			if (*info) {
				Q_strcat(info, sizeof( info ), " " );
			}
			Q_strcat( info, sizeof( info ), search->pack->pakGamename );
			Q_strcat( info, sizeof( info ), "/" );
			Q_strcat( info, sizeof( info ), search->pack->pakBasename );
		}
	}

	return info;
}

/*
=====================
FS_OspBinVersion

The number in an osp-binXX.pk3's name, 0 for any other pk3
=====================
*/
static int FS_OspBinVersion( const pack_t *pack ) {
	static const char prefix[] = "osp-bin";
	int version;

	if ( !pack || Q_stricmp( pack->pakGamename, fs_gamedir ) || Q_stricmpn( pack->pakBasename, prefix, strlen( prefix ) ) ) {
		return 0;
	}

	version = atoi( pack->pakBasename + strlen( prefix ) );
	return MAX( version, 0 );
}

/*
=====================
FS_PakNamedByServer

Whether the server lists the pak, as a pak it is pure with or as one its
clients need
=====================
*/
static qboolean FS_PakNamedByServer( const pack_t *pack ) {
	int i;

	for ( i = 0 ; i < fs_numServerPaks ; i++ ) {
		if ( pack->checksum == fs_serverPaks[i] ) {
			return qtrue;
		}
	}

	for ( i = 0 ; i < fs_numServerReferencedPaks ; i++ ) {
		if ( pack->checksum == fs_serverReferencedPaks[i] ) {
			return qtrue;
		}
	}

	return qfalse;
}

/*
=====================
FS_OspBinRelease

WolfOSP: whether an osp-bin is an OSP release: one that holds a cgame and a
ui, which a client must also be willing to run (FS_CL_PakModuleTrusted). Any
other pak under such a name (someone's own build, or a pak a server sent) is
an ordinary pak, not taken for a newer OSP, which would set the release
aside, its menus and game code with it.

Looked at once for each pak file (of the last 32): the answers are kept
across file system restarts (a remote server's every map restarts it), by
the pak's path and checksum, so its modules aren't read again for every
map. FS_PickOspBins looks at the paks while joining a server, so leaving
it, inside Com_Error, finds them looked at already (but for a pak that
arrived while joining, if the player leaves before the restart that loads
it, and then the player's own one, if it was the only one until then).
=====================
*/
#define MAX_OSPBIN_ANSWERS 32
static struct {
	char path[MAX_OSPATH];
	int checksum;
	qboolean release;
} fs_ospBinAnswers[MAX_OSPBIN_ANSWERS];
static int fs_numOspBinAnswers;

static qboolean FS_OspBinRelease( searchpath_t *search ) {
	pack_t *pack = search->pack;
	qboolean release;
	int i, numAnswers;

	if ( pack->ospRelease ) {
		return pack->ospRelease > 0;
	}

	numAnswers = MIN( fs_numOspBinAnswers, MAX_OSPBIN_ANSWERS );
	for ( i = 0 ; i < numAnswers ; i++ ) {
		if ( fs_ospBinAnswers[i].checksum == pack->checksum && !strcmp( fs_ospBinAnswers[i].path, pack->pakFilename ) ) {
			break;
		}
	}

	if ( i < numAnswers ) {
		release = fs_ospBinAnswers[i].release;
	} else {
#if !defined( DEDICATED ) && !defined( STANDALONE )
		release = FS_CL_PakModuleTrusted( search, Sys_GetDLLName( "cgame" ) )
			&& FS_CL_PakModuleTrusted( search, Sys_GetDLLName( "ui" ) );
#else
		release = FS_PakAnySystemDll( pack, "cgame" ) && FS_PakAnySystemDll( pack, "ui" );
#endif
		i = fs_numOspBinAnswers++ % MAX_OSPBIN_ANSWERS;
		Q_strncpyz( fs_ospBinAnswers[i].path, pack->pakFilename, sizeof( fs_ospBinAnswers[i].path ) );
		fs_ospBinAnswers[i].checksum = pack->checksum;
		fs_ospBinAnswers[i].release = release;
	}

	pack->ospRelease = release ? 1 : -1;
	return release;
}

/*
=====================
FS_NewestOspBin

WolfOSP: the number of the newest osp-bin that is an OSP release, of all or
of those the server names, 0 if none. A pak's modules are looked at only
when it would be the newest, so every osp-bin numbered above the newest
release has been, and is not one.
=====================
*/
static int FS_NewestOspBin( qboolean named ) {
	searchpath_t *search, *newest;
	int version, newestVersion;

	do {
		newest = NULL;
		newestVersion = 0;
		for ( search = fs_searchpaths ; search ; search = search->next ) {
			version = FS_OspBinVersion( search->pack );
			if ( version > newestVersion && search->pack->ospRelease >= 0
					&& ( !named || FS_PakNamedByServer( search->pack ) ) ) {
				newest = search;
				newestVersion = version;
			}
		}
	} while ( newest && !FS_OspBinRelease( newest ) );

	return newestVersion;
}

/*
=====================
FS_PickOspBins

WolfOSP: each OSP brings its menus and client modules in an osp-bin under a
new name, so an upgrade leaves the last one in the game folder, and a server
of an older OSP sends its own into the home folder. They hold the same files,
and the home folder's paks come first: an older osp-bin there gave the main
menu, and a server told its players that they need every osp-bin it had.

Only the newest OSP release (FS_OspBinRelease) of the game folder is used,
or, on a server that lists osp-bins, the newest it lists: an older OSP's
server needs its own, and a server that still has an older one beside the
newest lists both. A pure server checks the client's cgame and ui against
the first osp-bin in its own order, which the client takes over
(FS_ReorderPurePaks), so there all it lists stay used. An osp-bin numbered
above the newest release isn't one: it is an ordinary pak.

The others are marked unused: nothing is read from them and no list names
them, but they stay in the search path, so a later server's list can still
pick one, and one that is there isn't downloaded again.
=====================
*/
static void FS_PickOspBins( void ) {
	searchpath_t *search;
	qboolean pureNamed = qfalse;
	int newest, newestNamed, numOspBins = 0;

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		if ( !FS_OspBinVersion( search->pack ) ) {
			continue;
		}
		numOspBins++;
		if ( fs_numServerPaks && FS_PakNamedByServer( search->pack ) ) {
			pureNamed = qtrue;
		}
	}
	// the only osp-bin is used whatever it is, the OSP release, the one a
	// server names or an ordinary pak, so its modules needn't be read and
	// their signatures checked for that (a tenth of a second at every
	// start): they are when they are loaded
	if ( numOspBins < 2 ) {
		return;
	}
	// also when a pure server's list decides, so that the paks are looked
	// at while joining, not while leaving (FS_OspBinRelease)
	newest = FS_NewestOspBin( qfalse );
	newestNamed = FS_NewestOspBin( qtrue );

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		int version = FS_OspBinVersion( search->pack );

		if ( !version ) {
			continue;
		}

		if ( pureNamed ) {
			search->pack->unused = !FS_PakNamedByServer( search->pack );
		} else if ( version > newest ) {
			search->pack->unused = qfalse;
		} else if ( newestNamed ) {
			search->pack->unused = version != newestNamed || !FS_PakNamedByServer( search->pack );
		} else {
			search->pack->unused = version < newest;
		}
	}
}

/*
=====================
FS_NotePaks

WolfOSP: names the osp-bins a server doesn't use, which can be deleted, and
the pk3s its players aren't offered (FS_PakNotOffered)
=====================
*/
void FS_NotePaks( void ) {
	searchpath_t *search;
	const char *why;

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		if ( search->pack && search->pack->unused ) {
			Com_Printf( "%s is not used: it is from an older OSP. It can be deleted.\n", search->pack->pakFilename );
		} else if ( FS_RequiredPak( search->pack ) && ( why = FS_PakNotOffered( search->pack ) ) != NULL && *why ) {
			Com_Printf( S_COLOR_YELLOW "%s isn't offered to the players who lack it: %s\n", search->pack->pakFilename, why );
		}
	}
}


/*
=====================
FS_ReferencedPakPureChecksums

Returns a space separated string containing the pure checksums of all referenced pk3 files.
Servers with sv_pure set will get this string back from clients for pure validation

The string has a specific order, "cgame ui @ ref1 ref2 ref3 ..."
=====================
*/
const char *FS_ReferencedPakPureChecksums( void ) {
	static char info[BIG_INFO_STRING];
	searchpath_t    *search;
	int nFlags, numPaks, checksum;

	info[0] = 0;

	checksum = fs_checksumFeed;

	numPaks = 0;
	for ( nFlags = FS_CGAME_REF; nFlags; nFlags = nFlags >> 1 ) {
		if ( nFlags & FS_GENERAL_REF ) {
			// add a delimter between must haves and general refs
			//Q_strcat(info, sizeof(info), "@ ");
			info[strlen( info ) + 1] = '\0';
			info[strlen( info ) + 2] = '\0';
			info[strlen( info )] = '@';
			info[strlen( info )] = ' ';
		}
		for ( search = fs_searchpaths ; search ; search = search->next ) {
			// is the element a pak file and has it been referenced based on flag?
			// (WolfOSP: an osp-bin that isn't used may hold marks from when it was)
			if ( search->pack && !search->pack->unused && ( search->pack->referenced & nFlags ) ) {
				Q_strcat( info, sizeof( info ), va( "%i ", search->pack->pure_checksum ) );
				if ( nFlags & ( FS_CGAME_REF | FS_UI_REF ) ) {
					break;
				}
				checksum ^= search->pack->pure_checksum;
				numPaks++;
			}
		}
	}
	// last checksum is the encoded number of referenced pk3s
	checksum ^= numPaks;
	Q_strcat( info, sizeof( info ), va( "%i ", checksum ) );

	return info;
}


/*
=====================
FS_ClearPakReferences
=====================
*/
void FS_ClearPakReferences( int flags ) {
	searchpath_t *search;

	if ( !flags ) {
		flags = -1;
	}
	for ( search = fs_searchpaths; search; search = search->next ) {
		// is the element a pak file and has it been referenced?
		if ( search->pack ) {
			search->pack->referenced &= ~flags;
		}
	}
}


/*
=====================
FS_ParsePakSums

The checksums in LIST go to SUMS, at most MAX; returns how many.
WolfOSP: not with Cmd_TokenizeString, which stops at MAX_STRING_TOKENS: the
last of a server's pk3s, pak0 with them, were lost
=====================
*/
int FS_ParsePakSums( const char *list, int *sums, int max ) {
	char *p = (char *)list;
	const char *token;
	int num;

	for ( num = 0; num < max && *( token = COM_Parse( &p ) ); num++ ) {
		sums[num] = atoi( token );
	}
	return num;
}

/*
=====================
FS_PureServerSetLoadedPaks

If the string is empty, all data sources will be allowed.
If not empty, only pk3 files that match one of the space
separated checksums will be checked for files, with the
exception of .cfg and .dat files.
=====================
*/
void FS_PureServerSetLoadedPaks( const char *pakSums ) {
	fs_numServerPaks = FS_ParsePakSums( pakSums, fs_serverPaks, MAX_SEARCH_PATHS );

	if ( fs_numServerPaks ) {
		Com_DPrintf( "Connected to a pure server.\n" );
	} else
	{
		if ( fs_reordered ) {
			// show_bug.cgi?id=540
			// force a restart to make sure the search order will be correct
			Com_DPrintf( "FS search reorder is required\n" );
			FS_Restart( fs_checksumFeed );
			return;
		}
	}

	FS_PickOspBins();
}

/*
=====================
FS_PureServerSetReferencedPaks

The checksums and names of the pk3 files referenced at the server
are sent to the client and stored here. The client will use these
checksums to see if any pk3 files need to be auto-downloaded.
=====================
*/
void FS_PureServerSetReferencedPaks( const char *pakSums, const char *pakNames ) {
	char *names = (char *)pakNames;
	const char *name;
	int i, c;

	c = FS_ParsePakSums( pakSums, fs_serverReferencedPaks, MAX_SEARCH_PATHS );

	for (i = 0 ; i < ARRAY_LEN(fs_serverReferencedPakNames); i++)
	{
		if(fs_serverReferencedPakNames[i])
			Z_Free( fs_serverReferencedPakNames[i] );

		fs_serverReferencedPakNames[i] = NULL;
	}

	// ensure that there are as many checksums as there are pak names.
	for ( i = 0 ; i < c && *( name = COM_Parse( &names ) ) ; i++ ) {
		fs_serverReferencedPakNames[i] = CopyString( name );
	}
	fs_numServerReferencedPaks = i;

	FS_PickOspBins();
}

/*
================
FS_InitFilesystem

Called only at inital startup, not when the filesystem
is resetting due to a game change
================
*/
void FS_InitFilesystem( void ) {
	// allow command line parms to override our defaults
	// we have to specially handle this, because normal command
	// line variable sets don't happen until after the filesystem
	// has already been initialized
	Com_StartupVariable("fs_basepath");
	Com_StartupVariable("fs_homepath");
	Com_StartupVariable("fs_game");

	// try to start up normally
	FS_Startup(com_basegame->string);

#ifndef STANDALONE
#ifndef UPDATE_SERVER
	FS_CheckPak0( );
#endif
#endif

#ifndef UPDATE_SERVER
	// if we can't find default.cfg, assume that the paths are
	// busted and error out now, rather than getting an unreadable
	// graphics screen when the font fails to load
	if ( FS_ReadFile( "default.cfg", NULL ) <= 0 ) {
		// TTimo - added some verbosity, 'couldn't load default.cfg' confuses the hell out of users
		Com_Error( ERR_FATAL, "Couldn't load default.cfg - I am missing essential files - verify your installation?" );
	}
#endif

	Q_strncpyz( lastValidBase, fs_basepath->string, sizeof( lastValidBase ) );
	Q_strncpyz( lastValidComBaseGame, com_basegame->string, sizeof( lastValidComBaseGame ) );
	Q_strncpyz( lastValidFsBaseGame, fs_basegame->string, sizeof( lastValidFsBaseGame ) );
	Q_strncpyz( lastValidGame, fs_gamedirvar->string, sizeof( lastValidGame ) );
}


/*
================
FS_Restart
================
*/
void FS_Restart( int checksumFeed ) {
	const char *lastGameDir;

	// free anything we currently have loaded
	FS_Shutdown( qfalse );

	// set the checksum feed
	fs_checksumFeed = checksumFeed;

	// clear pak references
	FS_ClearPakReferences( 0 );

	// try to start up normally
	FS_Startup(com_basegame->string);

#ifndef STANDALONE
	FS_CheckPak0( );
#endif

	// if we can't find default.cfg, assume that the paths are
	// busted and error out now, rather than getting an unreadable
	// graphics screen when the font fails to load
	if ( FS_ReadFile( "default.cfg", NULL ) <= 0 ) {
		// this might happen when connecting to a pure server not using BASEGAME/pak0.pk3
		// (for instance a TA demo server)
		if ( lastValidBase[0] ) {
			FS_PureServerSetLoadedPaks( "" );
			Cvar_Set( "fs_basepath", lastValidBase );
			Cvar_Set( "com_basegame", lastValidComBaseGame );
			Cvar_Set( "fs_basegame", lastValidFsBaseGame );
			Cvar_Set( "fs_game", lastValidGame );
			lastValidBase[0] = '\0';
			lastValidComBaseGame[0] = '\0';
			lastValidFsBaseGame[0] = '\0';
			lastValidGame[0] = '\0';
			FS_Restart( checksumFeed );
			Com_Error( ERR_DROP, "Invalid game folder" );
			return;
		}
		Com_Error( ERR_FATAL, "Couldn't load default.cfg" );
	}

	lastGameDir = ( lastValidGame[0] ) ? lastValidGame : lastValidComBaseGame;

	if ( Q_stricmp( FS_GetCurrentGameDir(), lastGameDir ) ) {
		Sys_RemovePIDFile( lastGameDir );
		Sys_InitPIDFile( FS_GetCurrentGameDir() );

		// skip the wolfconfig.cfg if "safe" is on the command line
		if ( !Com_SafeMode() ) {
			Com_ExecConfig(EXEC_APPEND);
		}
	}

	Q_strncpyz( lastValidBase, fs_basepath->string, sizeof( lastValidBase ) );
	Q_strncpyz( lastValidComBaseGame, com_basegame->string, sizeof( lastValidComBaseGame ) );
	Q_strncpyz( lastValidFsBaseGame, fs_basegame->string, sizeof( lastValidFsBaseGame ) );
	Q_strncpyz( lastValidGame, fs_gamedirvar->string, sizeof( lastValidGame ) );

}

/*
=================
FS_ConditionalRestart

Restart if necessary
Return qtrue if restarting due to game directory changed, qfalse otherwise
=================
*/
qboolean FS_ConditionalRestart(int checksumFeed, qboolean disconnect)
{
	if(fs_gamedirvar->modified)
	{
		if(FS_FilenameCompare(lastValidGame, fs_gamedirvar->string) &&
		   (*lastValidGame || FS_FilenameCompare(fs_gamedirvar->string, com_basegame->string)) &&
		   (*fs_gamedirvar->string || FS_FilenameCompare(lastValidGame, com_basegame->string)))
		{
			Com_GameRestart(checksumFeed, disconnect);
			return qtrue;
		}
		else
			fs_gamedirvar->modified = qfalse;
	}
	
	if(checksumFeed != fs_checksumFeed)
		FS_Restart(checksumFeed);
	else if(fs_numServerPaks && !fs_reordered)
		FS_ReorderPurePaks();
	
	return qfalse;
}

/*
========================================================================================

Handle based file calls for virtual machines

========================================================================================
*/

int	FS_FOpenFileByMode( const char *qpath, fileHandle_t *f, fsMode_t mode ) {
	int r;
	qboolean sync;

	sync = qfalse;

	switch( mode ) {
		case FS_READ:
			r = FS_FOpenFileRead( qpath, f, qtrue );
			break;
		case FS_WRITE:
			*f = FS_FOpenFileWrite( qpath );
			r = 0;
			if (*f == 0) {
				r = -1;
			}
			break;
		case FS_APPEND_SYNC:
			sync = qtrue;
		case FS_APPEND:
			*f = FS_FOpenFileAppend( qpath );
			r = 0;
			if (*f == 0) {
				r = -1;
			}
			break;
		default:
			Com_Error( ERR_FATAL, "FS_FOpenFileByMode: bad mode" );
			return -1;
	}

	if (!f) {
		return r;
	}

	if ( *f ) {
		fsh[*f].fileSize = r;
	}
	fsh[*f].handleSync = sync;

	return r;
}

int     FS_FTell( fileHandle_t f ) {
	int pos;
	if ( fsh[f].zipFile == qtrue ) {
		pos = unztell( fsh[f].handleFiles.file.z );
	} else {
		pos = ftell( fsh[f].handleFiles.file.o );
	}
	return pos;
}

void    FS_Flush( fileHandle_t f ) {
	fflush( fsh[f].handleFiles.file.o );
}

void	FS_FilenameCompletion( const char *dir, const char *ext,
		qboolean stripExt, void(*callback)(const char *s), qboolean allowNonPureFilesOnDisk ) {
	char	**filenames;
	int		nfiles;
	int		i;
	char	filename[ MAX_STRING_CHARS ];

	filenames = FS_ListFilteredFiles( dir, ext, NULL, &nfiles, allowNonPureFilesOnDisk );

	FS_SortFileList( filenames, nfiles );

	for( i = 0; i < nfiles; i++ ) {
		FS_ConvertPath( filenames[ i ] );
		Q_strncpyz( filename, filenames[ i ], MAX_STRING_CHARS );

		if( stripExt ) {
			COM_StripExtension(filename, filename, sizeof(filename));
		}

		callback( filename );
	}
	FS_FreeFileList( filenames );
}

const char *FS_GetCurrentGameDir(void)
{
	if(fs_gamedirvar->string[0])
		return fs_gamedirvar->string;

	return com_basegame->string;
}

// CVE-2006-2082
// compared requested pak against the names as we built them in FS_ReferencedPakNames
qboolean FS_VerifyPak( const char *pak ) {
	char teststring[ BIG_INFO_STRING ];
	searchpath_t    *search;

	for ( search = fs_searchpaths ; search ; search = search->next ) {
		if ( search->pack && !search->pack->unused ) {
			Q_strncpyz( teststring, search->pack->pakGamename, sizeof( teststring ) );
			Q_strcat( teststring, sizeof( teststring ), "/" );
			Q_strcat( teststring, sizeof( teststring ), search->pack->pakBasename );
			Q_strcat( teststring, sizeof( teststring ), ".pk3" );
			if ( !Q_stricmp( teststring, pak ) ) {
				return qtrue;
			}
		}
	}
	return qfalse;
}


