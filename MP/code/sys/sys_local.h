/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

#include <signal.h>

#include "../qcommon/q_shared.h"
#include "../qcommon/qcommon.h"

#ifndef DEDICATED
#ifdef USE_LOCAL_HEADERS
#	include "SDL_version.h"
#else
#	include <SDL_version.h>
#endif

// Require a minimum version of SDL
// (WolfOSP: 2.0.9 for SDL_CreateThreadWithStackSize, client/cl_texenc.c)
#define MINSDL_MAJOR 2
#define MINSDL_MINOR 0
#define MINSDL_PATCH 9
#endif

// Console
void CON_Shutdown( void );
void CON_Init( void );
char *CON_Input( void );
void CON_Print( const char *message );

unsigned int CON_LogSize( void );
unsigned int CON_LogWrite( const char *in );
unsigned int CON_LogRead( char *out, unsigned int outSize );

#ifdef __APPLE__
char *Sys_StripAppBundle( char *pwd );
#endif

void Sys_GLimpSafeInit( void );
void Sys_GLimpInit( void );
void Sys_PlatformInit( void );
void Sys_PlatformExit( void );
#ifdef _WIN32
const char *Sys_NextArgument( void );
#endif
void Sys_SigHandler( int signal ) __attribute__ ((noreturn));
// WolfOSP: see Sys_QuitSignal
extern volatile sig_atomic_t sys_quitSignal;	// the first signal to quit
#define SYS_HANG_SECONDS 10						// what a game that hangs gets to end
#ifndef _WIN32
void Sys_QuitSignal( int sig );
void Sys_HangSignal( int sig );
#endif
void Sys_ErrorDialog( const char *error );

// WolfOSP: sys_demolink.c
typedef enum
{
	DEMOLINK_FIRST,
	DEMOLINK_PASSED,
	DEMOLINK_FAILED
} demoLinkPass_t;

demoLinkPass_t Sys_DemoLinkPass( int number );
qboolean Sys_DemoLinkListen( void );
void Sys_DemoLinkStop( void );
void Sys_AnsiColorPrint( const char *msg );

qboolean Sys_PIDIsRunning( int pid );
