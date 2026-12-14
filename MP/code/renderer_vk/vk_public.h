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

// vk_public.h -- what sdl_glimp.c calls in the Vulkan renderer. Include it
// after SDL.h and tr_local.h.

#ifndef VK_PUBLIC_H
#define VK_PUBLIC_H

// create and destroy everything for the window; VK_Init says why it failed in REASON
qboolean	VK_Init( SDL_Window *window, char *reason, int reasonSize );
void		VK_Shutdown( void );

// glSwapBuffers
void		VK_EndFrame( void );

// what the OpenGL layer says it has
qboolean	VKGL_ExtensionSupported( const char *name );
void		*VKGL_GetProcAddress( const char *name );

// the OpenGL 1.x functions the opengl1 renderer calls
#define GLE( ret, name, ... ) ret APIENTRY vkgl_##name( __VA_ARGS__ );
QGL_1_1_PROCS;
QGL_1_1_FIXED_FUNCTION_PROCS;
QGL_DESKTOP_1_1_PROCS;
QGL_DESKTOP_1_1_FIXED_FUNCTION_PROCS;
#undef GLE

#endif // VK_PUBLIC_H
