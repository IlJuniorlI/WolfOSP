![WolfOSP logo](MP/misc/wolf128.png)

## WolfOSP

**WolfOSP** is a Return to Castle Wolfenstein engine made to run OSP 0.9.8,
built from iortcw. Its own README is
[MP/misc/osp/README-WolfOSP.txt](MP/misc/osp/README-WolfOSP.txt)
(also in [German](MP/misc/osp/README-WolfOSP.de.txt) and
[Spanish](MP/misc/osp/README-WolfOSP.es.txt)).

### Quick Start Guide

  1. Install Return to Castle Wolfenstein patched to 1.41 (or use the Steam or GOG version), and remember its installation folder.
  2. Download the latest WolfOSP release for your system from https://www.wolfosp.com.
  3. On Windows, the installer (`WolfOSP-<version>-win32-setup.exe`) does the rest for you: it installs WolfOSP and copies RtCW's pak files into it. Or, on Windows or Linux, extract the zip into a folder of its own (not RtCW's) and copy (don't move) these files from RtCW's main folder (Main on Windows and in Steam's and GOG's files) into WolfOSP's main folder: **pak0.pk3, mp_bin.pk3, mp_pak0.pk3, mp_pak1.pk3, mp_pak2.pk3, mp_pak3.pk3, mp_pak4.pk3, mp_pak5.pk3, mp_pakmaps0.pk3, mp_pakmaps1.pk3, mp_pakmaps2.pk3, mp_pakmaps3.pk3, mp_pakmaps4.pk3, mp_pakmaps5.pk3, and mp_pakmaps6.pk3**.
  4. Start WolfOSP.x86.exe (Windows) or WolfOSP.x86 (Linux). WolfOSP is 32-bit, so 64-bit Linux needs the 32-bit libraries: see "Installing" in its README.

### Features

WolfOSP runs servers above 20 ticks a second, has cvar rules in place of
PunkBuster's and movement the same at any frame rate, and can send OSP's
round stats to rtcwPro's stats site. From iortcw it has:

  * SDL backend
  * OpenAL sound API support (multiple speaker support and better sound
    quality)
  * x86_64 builds (OSP's modules need the 32-bit ones)
  * VoIP support, both in-game and external support through Mumble.
  * MinGW compilation support on Windows and cross compilation support on Linux
  * AVI video capture of demos
  * Much improved console autocompletion
  * Persistent console history
  * Colorized terminal output
  * Optional Ogg Vorbis support
  * Much improved QVM tools
  * Support for various esoteric operating systems
  * cl_guid support
  * HTTP/FTP download redirection (using cURL)
  * Multiuser support on Windows systems (user specific game data
    is stored in "Documents\WolfOSP")
  * PNG support
  * Many, many bug fixes

The map editor and associated compiling tools are not included. We suggest you use a modern copy from http://icculus.org/gtkradiant/.

The original id software readme that accompanied the RTCW source release is named README.txt and is contained within the MP source tree. This tree builds the multiplayer game only: the single-player game (SP) is not part of it.

### Compilation and installation

##### For *nix
  1. Change to the directory containing this readme.
  2. Run 'make'.

The 32-bit x86 builds (Linux, and Windows with MinGW) also need NASM (see HOWTO-Build.txt).

A build folder left from a WolfOSP older than 1.0.3, whose libraries were in other folders, needs 'make clean' once ('./cross-make-mingw.sh clean' for the Windows build): otherwise make stops with "No rule to make target" for a file of an old library folder. So does any later update that moves a library to a new folder.

##### For Windows,
  1. Please refer to the HOWTO-Build.txt file contained within this repository.

##### For Mac OS X, building a Universal Binary
(OSP's modules are for Linux i386 and Windows x86 only, so WolfOSP on a Mac can't play OSP.)
(These steps are iortcw's and untested with WolfOSP, whose code needs macOS 10.12 and its SDK, or newer ones.)

  1. Install MacOSX SDK packages from XCode.  For maximum compatibility, use XCode 3.2.6 on 10.6 Snow Leopard with MacOSX10.5sdk.
  2. Change to the directory containing the game source you wish to build.
  3. Run './make-macosx-ub.sh'
  4. Copy the resulting WolfOSP.app in build/release-darwin-universal to your /Applications/WolfOSP folder.

##### Installation, for *nix
  1. Set the COPYDIR variable in the shell to be where you installed RTCW
     to. By default it will be /usr/local/games/wolf if you haven't set it.
     This is the path as used by the original Linux RTCW installer and subsequent point releases.
  2. Run 'make copyfiles'.

OSP 0.9.8 and later run only on the official WolfOSP from https://www.wolfosp.com, on servers and for players. A WolfOSP you build yourself plays on servers with an older OSP, with RtCW's own game and with other mods.

It is also possible to cross compile for Windows under *nix and Cygwin using MinGW. Your distribution may have mingw32 packages available. You will need to install 'mingw-w64', and 'nasm' for the 32-bit build.

Thereafter, cross compiling is simply a case running:

'PLATFORM=mingw32 ARCH=x86 make' in place of 'make'.

(ARCH may also be set to x86_64.)

The following variables may be set, either on the command line or in
Makefile.local:

  * CFLAGS              - use this for custom CFLAGS
  * V                   - set to show cc command line when building
  * DEFAULT_BASEDIR     - extra path to search for main and such
  * BUILD_SERVER        - build the 'WolfOSPded' server binary
  * BUILD_CLIENT        - build the 'WolfOSP' client binary
  * BUILD_BASEGAME      - build the 'main' binaries
  * BUILD_GAME_SO       - build the game shared libraries
  * BUILD_GAME_QVM      - build the game qvms
  * BUILD_STANDALONE    - build binaries suited for stand-alone games
  * SERVERBIN           - rename the 'WolfOSPded' server binary
  * CLIENTBIN           - rename the 'WolfOSP' client binary
  * USE_RENDERER_DLOPEN - build and use the renderer in a library
  * BUILD_RENDERER_REND2  - build the rend2 renderer library (with USE_RENDERER_DLOPEN=0:
                          a second client, WolfOSP_rend2, with rend2 built in)
  * BUILD_RENDERER_VULKAN - build the Vulkan renderer library (with USE_RENDERER_DLOPEN)
  * USE_YACC            - use yacc to update code/tools/lcc/lburg/gram.c
  * BASEGAME            - rename 'main'
  * BASEGAME_CFLAGS     - custom CFLAGS for basegame
  * USE_OPENAL          - use OpenAL where available
  * USE_OPENAL_DLOPEN   - link with OpenAL at runtime
  * USE_CURL            - use libcurl for http/ftp download support
  * USE_CURL_DLOPEN     - link with libcurl at runtime
  * USE_CODEC_VORBIS    - enable Ogg Vorbis support
  * USE_CODEC_OPUS      - enable Ogg Opus support
  * USE_MUMBLE          - enable Mumble support
  * USE_VOIP            - enable built-in VoIP support
  * USE_PBMD5           - make cl_guid as Punkbuster does (see "cl_guid Support" below)
  * USE_INTERNAL_LIBS   - build internal libraries instead of dynamically linking against system libraries; this just sets the default for USE_INTERNAL_OPUS etc. and USE_LOCAL_HEADERS
  * USE_FREETYPE        - enable FreeType support for rendering fonts
  * USE_INTERNAL_ZLIB   - build and link against internal zlib
  * USE_INTERNAL_JPEG   - build and link against internal JPEG library
  * USE_JPEG_SIMD       - build the internal JPEG library with its SIMD code, on 32-bit x86 Linux and Windows (needs NASM)
  * USE_INTERNAL_OGG    - build and link against internal ogg library
  * USE_INTERNAL_OPUS   - build and link against internal opus/opusfile libraries
  * USE_INTERNAL_VORBIS  - build and link against internal Vorbis library
  * USE_LOCAL_HEADERS   - use headers contained within this source tree instead of system ones
  * DEBUG_CFLAGS        - C compiler flags to use for building debug version
  * COPYDIR             - the target installation directory
  * TEMPDIR             - specify user defined directory for temp files

The defaults for these variables differ depending on the target platform.

##### Bundled libraries

USE_INTERNAL_* and USE_LOCAL_HEADERS build these from code/, each folder with its licence:

  * zlib 1.4 (with its minizip), code/zlib-1.4
  * libjpeg-turbo 3.2.1, with its SIMD code for 32-bit x86 only, code/libjpeg-turbo-3.2.1
  * libogg 1.3.6, libvorbis 1.3.7, opus 1.6.1, opusfile 0.12
  * FreeType 2.15.0, code/freetype-2.15.0
  * the bc7enc and rgbcx texture encoders of bc7enc_rdo (commit b9438627), code/bc7enc_rdo (always built in)
  * headers of curl 8.24.0 (code/curl-8.24.0), SDL 2.32.10 (code/SDL2) and OpenAL Soft 1.24.3 (code/AL)
  * the Vulkan headers 1.3.236, code/renderer_vk/vulkan (for the Vulkan renderer, which loads Vulkan through SDL at run time)

code/libs/win32 holds the prebuilt SDL 2.32.10 (SDL2.dll), OpenAL Soft 1.24.3 (OpenAL32.dll, which the game loads at run time) and static libcurl 8.24.0 the Windows build uses, and code/libs/linux32 the SDL 2.32.10 the Linux i386 build links with; code/libs/README.txt says how each was built. The win64, linux64 and macosx folders still hold iortcw's older libraries.


### Console

#### New cvars
* cg_fixedAspect ( 0 ) - Use aspect corrected HUD/UI ( 0 = Off, 1 = 4:3 style, 2 = Widescreen style )
* cl_fixedAspect ( 0 ) - For the game's own cgame and ui, which don't have cg_fixedAspect: on a wide screen, keep the HUD and menus in 4:3 in the middle and widen the view ( 0 = Off, 1 = On ). Leave cg_fov at 90 with it
* cg_fixedAspectFOV ( 1 ) - Use aspect correct FOV when using cg_fixedAspect cvar ( 0 = Off - Use cg_fov, 1 = Automatic FOV based on resolution )
* cg_smoothFixedPhysics ( 1 ) - On servers with g_decoupleFps (movement in fixed 8 ms steps), blend the view between the steps so it moves evenly at any frame rate

* cl_autoRecordDemo ( 0 ) - record a new demo on each map change
* cl_aviFrameRate ( 25 )- the framerate to use when capturing video
* cl_aviMotionJpeg ( 1 ) - use the mjpeg codec when capturing video
* cl_demoPlayer ( 1 ) - The demo player with pause, jumps back and forward and a timeline, for mods that use it (OSP 0.9.8 and later; its help window, BACKSPACE, has the keys). Set to 0 to play demos as before. It applies to the next demo
* cl_demoPlayerVersion (read only) - tells the mod that the client has the demo player
* cl_guidServerUniq ( 1 ) - makes cl_guid unique for each server (builds with USE_PBMD5=0 only; WolfOSP's own builds make PunkBuster's cl_guid)
* cl_cURLLib - filename of cURL library to load
* cl_renderer ( opengl1 ) - the renderer: opengl1, vulkan (the same look, through Vulkan 1.2) or rend2 (for newer graphics cards, with its own settings: rend2-readme.md). It applies after vid_restart
* cl_consoleKeys - space delimited list of key names or characters that toggle the console
* cl_mouseAccelStyle ( 0 )- Set to 1 for QuakeLive mouse acceleration behaviour, 0 for standard
* cl_mouseAccelOffset ( 5 ) - Tuning the acceleration curve, see below
* cl_netcaps (read only) - What the client supports, published in its userinfo: 1 = servers above sv_fps 20, 2 = answers the server's cvar rules, 4 = WolfOSP, an engine made for OSP, 8 = WolfOSP 1.0.6 or newer, which OSP 0.9.8 or newer needs

* con_autochat ( 1 ) - Set to 0 to disable sending console input text as chat when there is not a slash at the beginning
* con_autoclear ( 1 ) - Set to 0 to disable clearing console input text when console is closed
* g_decoupleFps ( 0 ) - Set to 1 to run every player's movement in fixed 8 ms steps (pmove_fixed 1, pmove_msec 8), so it no longer depends on frame rate. Applies at the next map load or map_restart; setting it back to 0 restores the pmove_fixed and pmove_msec it replaced
* g_decoupleSaved (read only) - The pmove_fixed and pmove_msec values g_decoupleFps replaced

* in_availableJoysticks (read only) - list of available joysticks; empty while in_joystick is 0
* in_keyboardDebug - print keyboard debug info
 
* j_forward - Joystick analogue to m_forward, for forward movement speed/direction.
* j_side - Joystick analogue to m_side, for side movement speed/direction.
* j_up - Joystick up movement speed/direction.
* j_pitch - Joystick analogue to m_pitch, for pitch rotation speed/direction.
* j_yaw - Joystick analogue to m_yaw, for yaw rotation speed/direction.
* j_forward_axis - Selects which joystick axis controls forward/back.
* j_side_axis - Selects which joystick axis controls left/right.
* j_up_axis - Selects which joystick axis controls up/down.
* j_pitch_axis - Selects which joystick axis controls pitch.
* j_yaw_axis - Selects which joystick axis controls yaw.

* s_useOpenAL ( 0 ) - 1 = use the OpenAL sound backend if available, in place of the SDL backend
* s_alPrecache ( 1 ) - cache OpenAL sounds before use
* s_alGain ( 1.0 ) - how loud OpenAL plays, on top of s_volume and s_musicvolume; with 1.0 sounds, music and voices are as loud as with the SDL backend, with 2.0 twice that (one's own sounds and those of the menus get no louder than at about 1.2 with s_volume 1 and 1.5 with 0.8)
* s_alSources ( 128 ) - the total number of sources to allocate
* s_alDopplerFactor ( 1.0 ) - the value passed to alDopplerFactor
* s_alDopplerSpeed ( 9000 ) - the value passed to alDopplerVelocity
* s_alDriver - which OpenAL library to use
* s_alDevice - which OpenAL device to use
* s_alAvailableDevices - list of available OpenAL devices
* s_alInputDevice - which OpenAL input device to use
* s_alAvailableInputDevices - list of available OpenAL input devices
* s_alHrtf ( 0 ) - 1 = OpenAL's HRTF, 3D sound for headphones. Without it OpenAL is told not to turn it on by itself. With OpenAL Soft 1.22 or older (some Linux systems) an hrtf = true or false in your own alsoft.ini ( Linux: ~/.alsoftrc ) goes first; the console and s_info say whether it is on
* s_alStereo ( 1 ) - 1 = OpenAL plays plain stereo, as the SDL backend does, also to a device that reports 5.1 or 7.1 (as many headsets with virtual surround do); 0 = it plays to the speaker layout the system reports, for real 5.1 or 7.1 speakers. Needs OpenAL Soft 1.22 or newer (the Windows zip has 1.24.3); with 1.22 a channels setting in your own alsoft.ini goes first. s_info shows the output rate, layout, resampler and HRTF. Applies after snd_restart

* s_sdlBits - SDL bit resolution
* s_khz ( 22 ) - SDL sample rate in kHz: 11, 22 or 44. OSP's menu sets it too (Sound Quality). RTCW's sounds are at 22; a pack of 44 kHz sounds needs 44. It applies after snd_restart (with OpenAL the rate is the sound device's)
* s_sdlSpeed ( 0 ) - SDL sample rate in Hz, in place of s_khz's
* s_sdlChannels - SDL number of channels
* s_sdlDevSamps - SDL DMA buffer size override
* s_sdlMixSamps - SDL mix buffer size override

* s_backend - read only, indicates the current sound backend

* s_muteWhenMinimized - mute sound when minimized
* s_muteWhenUnfocused - mute sound when window is unfocused

* sv_cvarAnnounce ( 1 ) - Say in everyone's chat when a player is warned or kicked for breaking the server's cvar rules, with the rules they broke (see "Cvar rules" below); 0 = only the player is told of warnings
* sv_cvarEnforce ( 1 ) - Set to 0 to only watch the server's cvar rules: violations lists who breaks them, but no one is warned or kicked
* sv_cvarGrace ( 30 ) - Seconds per connection (given back when the rules change) a player may break the server's cvar rules before the kick, up to 86400; 0 kicks at once
* sv_cvarUnchecked ( 1 ) - Set to 0 to have clients that can't report their cvars (RTCW 1.41, older iortcw) break the rules while a rule names a cvar other than rate and snaps
* sv_dlRate - bandwidth allotted to PK3 file downloads via UDP, in kbyte/s
* sv_dlURL - the base of the HTTP or FTP site that holds custom pk3 files for your server
* sv_ospStats ( 0 ) - Set to 1 to save OSP's rounds as stats files for rtcwPro's stats site and send them there (see "Round stats for rtcwPro's site" below). It reads OSP's log, and sets g_log to osp_stats.log if it is empty. OSP's sample configs set it: 1 in the comp one, 0 in the pub one (OSP 0.9.6's comp and pub settings set it too, in stopwatch; 0.9.7's leave it to the configs)
* sv_ospStatsServerName, sv_ospStatsServerIp, sv_ospStatsCountry - The server's name ("" uses sv_hostname), address and two-letter country, as the stats files give them
* sv_ospStatsGametypes ( 5,6,7 ), sv_ospStatsMinPlayers ( 6 ), sv_ospStatsMinRoundSecs ( 60 ) - Which rounds are saved: game types, least players with a player id, shortest round in seconds
* sv_ospStatsDir ( ospstats ) - The folder for the stats data, in the home path unless a full path. Each server has a data folder of its own in it, named after its port (ospstats/27960). Fixed when the first map loads
* sv_ospStatsKeyFile ( api_key.txt ) - The file that holds the stats site's API key, in the server's data folder unless a full path (ospstats/27960/api_key.txt); fixed when the first map loads. The key is never a cvar and is never printed
* sv_ospStatsUrl - The stats site's address (rtcwPro's, filled in): https, or http to this machine only; fixed when the first map loads
* sv_ospStatsSend ( 1 ), sv_ospStatsTimeout ( 30 ), sv_ospStatsRetryMinutes ( 10 ), sv_ospStatsKeepSentDays ( 30 ) - Set Send to 0 to save rounds and send none; seconds a request may take (a demo: may stand still, at least 120, as the site checks it before it answers); minutes to wait after the site didn't take a file; days to keep sent files (0 keeps them)
* sv_ospStatsSendMatchDemo ( 0 ), sv_ospStatsSendPlayerDemos ( 0 ) - For a stats site that takes demos: set to 1 to send it, after each round, the demo of the whole round, or those of its players (see "Round stats for rtcwPro's site" below). Read when a map loads
* sv_ospStatsDemoSpeed ( 500 ) - The most bandwidth sending them takes, in KB a second, for each server; 0 = no limit. Read when a map loads
* sv_autoRecordDemo ( 0 ) - Set to 1 and the server records a demo of every player in every round (see "Demos recorded by the server" below)
* sv_autoRecordMatch ( 0 ) - Set to 1 and it records a demo of every round as a whole, with all players in it
* sv_demoTeamChat ( 0 ) - Set to 1 to keep the team chat and the private messages a player got in the demos of the players. Such demos are never sent to a stats site
* sv_demoKeepDays ( 7 ) - Delete the server's demos, and the mod's text files beside them, this many days after they ended; 0 keeps them
* sv_demoMaxMB ( 5120 ) - The most those files take, in MB, for each server: the oldest go first; 0 = no limit
* sv_demoInfo ( 0 ) - Set to 1 to add lines of text to the demos that playing one doesn't show: which messages the player got, and what the game module has to say about a player (its shots, say)
* sv_demoInfoCall (read only) - The number of the call with which the game module adds them, and those of its own text file (G_DEMO_INFO in game/g_public.h)
* sv_forceNameUniq ( 0 ) - 2 = every player's name ends in the last 8 digits of their cl_guid (the client number without one, or with the same as another's), so no two are the same and no one can take another's; 1 = only for players with no name of their own: an empty one, WolfPlayer or UnnamedPlayer
* sv_maxclientsPerIP ( 0 ) - How many players can be on from one address (from one /64 network with IPv6; on the LAN each computer counts for itself, on a Windows server only by its local IPv6 address), counting those still connecting and not bots; 0 = no limit. Players behind one router or VPN share an address. With 1, a player whose game crashed can have to wait until their old place times out (sv_timeout)
* sv_snapshotThreads ( 0 ) - (dedicated servers only) How many more cores (up to 7) help the server pack the snapshots for its players. With 64 players at sv_fps 40 and 3 helpers they all get theirs in a quarter less time, and the slowest rounds take about half as long; it costs more processor time, about two fifths more (79% of a core instead of 57% on an AMD EPYC 7302, in a test of 19 December). 1 helper gains little, and few players gain nothing. Only for a server whose machine has cores to spare: when another program takes a core from a helper, the server waits for it
* sv_snapsMin ( 20 ) - Minimum snapshots per second for every client, whatever its snaps asks for; at most sv_fps; 0 = off

* com_ansiColor - enable use of ANSI escape codes in the terminal
* com_altivec - enable use of altivec on PowerPC systems
* com_standalone (read only) - If set to 1, RTCW is running in standalone mode
* com_basegame - Use a different base than main. If no original RTCW pak files are found, this will enable running in standalone mode
* com_homepath - Specify name that is to be appended to the home path
* com_legacyprotocol - Specify protocol version number for legacy RTCW 1.4 protocol, see "Network protocols" section below (startup only)
* com_legacyversion - Use vanilla RTCW 1.41 version string for game server browser visibility
* com_maxfpsUnfocused - Maximum frames per second when unfocused
* com_maxfpsMinimized - Maximum frames per second when minimized
* com_busyWait - Will use a busy loop to wait for rendering next frame when set to non-zero value
* com_pipefile - Specify filename to create a named pipe through which other processes can control the server while it is running. ( Nonfunctional on Windows. )
* com_gamename - Gamename sent to master server in getservers[Ext] query and infoResponse "gamename" infostring value. Also used for filtering local network games.
* com_protocol - Specify protocol version number for the current protocol, see "Network protocols" section below (startup only)

* sv_banFile - Name of the file that is used for storing the server bans. serverbans.dat is serverbans_27961.dat for a dedicated server on port 27961, see "Several servers on one machine"; any other name is used as it is, in the game folder; it can't lead out of it. Blank lines and ones starting with # are skipped; banaddr, bandel and the others write the file anew from the bans it holds, without them, so keep notes elsewhere
* sv_netcaps (read only) - What the server supports, published in its serverinfo: 1 = sv_fps above 20, 2 = cvar rules, 4 = WolfOSP, an engine made for OSP, 8 = WolfOSP 1.0.6 or newer, which OSP 0.9.8 or newer needs

* net_ip6 - IPv6 address to bind to
* net_port6 - port to bind to using the ipv6 address
* net_mcast6addr - multicast address to use for scanning for IPv6 servers on the local network
* net_mcast6iface - outgoing interface to use for scan
* net_enabled - enable networking, bitmask. Add up number for option to enable it:

	Enable IPv4 networking:    1

	Enable IPv6 networking:    2

	Prioritize IPv6 over IPv4: 4

	Disable multicast support: 8


* r_allowResize - make window resizable
* r_allowSoftwareGL ( 0 ) - vulkan only: 1 = also use a Vulkan driver that draws on the CPU (lavapipe), which is slow. It isn't saved, and applies after vid_restart
* r_ext_texture_filter_anisotropic - anisotropic texture filtering
* r_ext_compressed_textures ( 0 ) - compress textures: 1 = S3TC, 2 = BC7, which looks better, if the graphics card has it. It applies after vid_restart
* r_gamma - rend2 applies it to the finished picture, HUD and menus included, when the card's own gamma isn't used (r_ignorehwgamma 1, or it can't be set). It works at once
* r_hdrLight ( 0 ) - rend2 only: 1 = show the light of the maps at its full strength, so floors and walls near lamps and fires are up to four times as strong as white. It needs r_hdr 1 and applies after vid_restart
* r_textureCache ( 1 ) - keep the compressed textures (r_ext_compressed_textures) in the home folder's texcache folder, so later loads take them from there instead of compressing them again; 0 = off
* r_textureCacheMB ( 2048 ) - the most the texture cache holds, in MB (64 to 65536); the files used longest ago go first. All game folders share the cache, but each has its own setting. It stops filling when the disk has less than 256 MB free
* r_textureEncoder ( 1 ) - compress the textures (r_ext_compressed_textures) on the CPU, in several threads, instead of leaving it to the graphics driver: they look closer to the originals, and the first load of a map is faster (slower with r_ext_compressed_textures 1 and 4 CPU threads or fewer); 0 = the driver does it, as on a CPU without SSE2
* r_textureEncoderThreads ( 0 ) - the most threads r_textureEncoder uses, the game's own counted; 0 = one less than the CPU has, at most 16
* r_terrainLit ( 0 ) - rend2 only: 1 = light the ground of maps with RTCW's blended terrain like the rest of the world. It applies at the next map or vid_restart
* r_vkDevice ( 0 ) - vulkan only: which graphics card to use: 0 = the best, 1, 2, ... as the console lists them when Vulkan starts. It applies after vid_restart
* r_vkStats ( 0 ) - vulkan only: 1 = print the frame rate, frame times and the card's memory use once a second
* r_wolffog ( 1 ) - 0 = no RTCW fog on the maps (mp_village, mp_assault and others), in all three renderers; saved in the config. No longer a cheat: a server that wants the fog for everyone adds sv_cvar r_wolffog in 1 and sv_cvar r_uifullscreen in 0 (the old way to the same, which lasts until the next map)
* r_zProj - distance of observer camera to projection plane in quake3 standard units
* r_greyscale - desaturate textures, useful for anaglyph, supports values in the range of 0 to 1
* r_stereoEnabled - enable stereo rendering for techniques like shutter glasses (untested)
* r_anaglyphMode - Enable rendering of anaglyph images

	red-cyan glasses:    1
	red-blue:            2
	red-green:           3
	green-magenta:       4
    
	To swap the colors for left and right eye just add 4 to the value for the wanted color combination. For red-blue and red-green you probably want to enable r_greyscale

* r_stereoSeparation - Control eye separation. Resulting separation is r_zProj divided by this value in quake3 standard units. See also http://wiki.ioquake3.org/Stereo_Rendering for more information
* r_marksOnTriangleMeshes - Support impact marks on md3 models, MOD developers should increase the mark triangle limits in cg_marks.c if they intend to use this.
* r_sdlDriver - read only, indicates the SDL driver backend being used
* r_noborder - Remove window decoration from window managers, like borders and titlebar.
* r_screenshotJpegQuality - Controls quality of jpeg screenshots captured using screenshotJPEG
* r_aviMotionJpegQuality - Controls quality of video capture when cl_aviMotionJpeg is enabled
* r_mode -2 - This new video mode automatically uses the desktop resolution.
* r_displayRefresh ( 0 ) - The refresh rate in fullscreen, in Hz. 0 uses the desktop's. The display gets the lowest rate it lists for the resolution that isn't under this one, or its highest when all are; the console says which when the game starts ( "Fullscreen at 1024 x 768, 120 Hz" ). It is kept in the config and applies after vid_restart. A custom resolution made in the graphics driver's settings works when it has the same width and height as the game's

#### New commands
* video [filename]- start video capture (use with demo command)
* stopvideo - stop video capture
* stopmusic - stop background music
* demo_seek ( time ) - jump in the demo that plays: demo_seek 12:30 or demo_seek 750 goes to that moment, demo_seek +10 and demo_seek -10 ten seconds on and back. Only with cl_demoPlayer 1 and a mod that uses it
* demo_pause - let the demo stand still, and go on. As demo_seek
* webdemo ( number ) - download a demo of https://www.wolfosp.com and play it: webdemo 123 plays the one whose page has ?demo=123 in its address. While you are on a server it waits until you have left. The last 20 are kept in demos/wolfosp. A click on the website does the same, once it is set up (see "Demos from wolfosp.com" in the README of WolfOSP's zips)
* minimize - Minimize the game and show desktop
* rend2_preset [ performance | balanced | quality | ultra ] - (rend2 only) set the renderer up in one go and restart the video; alone, it lists the settings of each and your own
* togglemenu - causes escape key event for opening/closing menu, or going to a previous menu. works in binds, even in UI
* print - print out the contents of a cvar
* unset - unset a user created cvar
* banaddr ( range ) - ban an IP address range from joining a game on this server, valid ( range ) is either playernum or CIDR notation address range.
* exceptaddr ( range ) - exempt an IP address range from a ban.
* bandel ( range ) - delete ban (either range or ban number)
* exceptdel ( range ) - delete exception (either range or exception number)
* listbans - list all currently active bans and exceptions
* rehashbans - reload the banlist from sv_banFile
* flushbans - delete all bans
* net_restart - restart network subsystem to change latched settings
* game_restart [ fs_game ] - Switch to another mod, or start the one in use anew; its players are dropped
* which ( filename/path ) - print out the path on disk to a loaded item
* texcache_clear - delete the texture cache's files (see r_textureCache)
* texcache_info - where the texture cache is, and how full
* execq ( filename ) - quiet exec command, doesn't print "execing file.cfg"
* kicknum ( client number ) - kick a client by number, same as clientkick command
* netstats - (server) for each client over the last 5 seconds: snapshots/s, snapshots held back by the rate and sent whole, packets and KB/s each way, rate, snaps and ping
* kickall - kick all clients, similar to "kick all" ( but kicks everyone even if someone is named "all" )
* kickbots - kick all bots, similar to "kick allbots" (but kicks all bots even if someone is named "allbots")
* tell ( client num ) msg - send message to a single client (new to server)
* cvar_modified [filter] - list modified cvars, can filter results (such as "r*" for renderer cvars) like cvarlist which lists all cvars
* addbot random - the bot name "random" now selects a random bot
* sv_cvar [ name in|out|include|exclude value [ value2 ] | name is value ... ] - (server) add a cvar rule players must keep, or list the rules
* sv_cvarClear [ name ] - (server) remove a cvar rule, or all of them
* violations - in a player's console, list the server's cvar rules with the player's own values; in the server console or by rcon, list the players breaking them
* svrecord ( player, client number or all ) - (server) record a demo of a player, or of all, from now on until they leave, also between the rounds; without one, list who is recorded
* svstoprecord ( player, client number or all ) - (server) end it. With sv_autoRecordDemo 1 the player is recorded again on the next map, or when they come back
* ospstats_check - (server) what the server does with OSP's round stats: the data folder, the stats site, whether an API key is set (its length only), the settings, libcurl, and the files waiting or set aside
* ospstats_replay ( log file ) - (server) read a finished OSP log as the server would have, saving its rounds in the data folder's replay/outbox, which is never sent

#### README for Users

###### Settings for players on fast servers

On a server above sv_fps 20, set:

	com_maxfps 125      // applies after a restart, also when set by OSP's /forcefps
	cl_maxpackets 125   // 25 to 125
	snaps 125
	rate 90000          // more counts only up to the server's sv_maxRate (90000 by default; 0: up to 250000)

New installs start with com_maxfps 125, cl_maxpackets 125, snaps 40 and rate 90000; saved configs keep their values. When you connect to a server whose sv_fps your settings can't keep up with, the console says which of them to change. The main menu's LAN/CABLE/xDSL connection type sets rate 90000 and cl_maxpackets 125; the in-game System menu's sets only the rate.

On a steady connection the client keeps its clock where it is. RtCW's moved it 1 or 2 ms forward or back 20 times a second, and everything drawn skipped a little each time, which showed at high frame rates. The price is a little more delay: what you see is a few ms older than with RtCW's clock, up to about 10 ms after lag spikes or lost packets.

###### Using shared libraries instead of qvm:

To force RTCW-MP to use shared libraries, run it with the following
  parameters: +set vm_game 0 (WolfOSP never runs a cgame or ui qvm)

###### Movement at any frame rate (g_decoupleFps)

As in RTCW 1.41, a player's movement depends on their frame rate: at 125 or 333 fps they jump higher than at 76. A server that sets

	set g_decoupleFps 1     // movement in fixed 8 ms steps, the same at any frame rate

runs everyone's movement in fixed 8 ms steps (it sets pmove_fixed 1 and pmove_msec 8 when the next map loads), so everyone moves the same at any frame rate, as at 125 fps without it. Setting it back to 0 restores the server's own pmove_fixed and pmove_msec. Sniper rifle kick and aim spread also work in the same 8 ms steps, as at 125 fps. It suits servers above sv_fps 20, such as 125 Hz ones, whose players run 125 fps or more; it works at any sv_fps.

Players can then run any com_maxfps. Clients from this version blend the view between the steps (cg_smoothFixedPhysics 1, the default), so motion looks smooth above 125 fps; older clients follow the fixed steps too, but above 125 fps their own movement on screen moves in steps.

g_decoupleFps is part of the game code: mods (fs_game) that ship their own game code need their own support for it.

###### Help! WolfOSP won't give me an fps of X anymore when setting com_maxfps!

WolfOSP uses the select() system call to wait for the rendering of the next frame when com_maxfps was hit. This will improve your CPU load considerably in these cases. However, not all systems may support a granularity for its timing functions that is required to perform this waiting correctly. For instance, WolfOSP tells select() to wait 2 milliseconds, but really it can only wait for a multiple of 5ms, i.e. 5, 10, 15, 20... ms. In this case you can always revert back to the old behaviour by setting the cvar:

com_busyWait 1

###### Running a server above sv_fps 20

sv_fps is how many times a second the server runs the game and can send snapshots. It can be 20 to 125 (default 40). A new value applies when the next map loads or on map_restart, and serverinfo shows the value in use. A map's config (mapcfgs/<map>.cfg) runs as that map loads, after its sv_fps is fixed, so an sv_fps set there applies from the next map load or map_restart. Game timing (fire rates, flames, gas, smoke, objects sinking, timers) stays the same at any sv_fps; at ticks that don't divide 50 ms, such as 60 or 125, some timers end up to one tick late.

A player gets at most one snapshot per tick: as many per second as their snaps asks for, or sv_snapsMin if that is higher, as far as their rate allows. The server takes a rate up to 250000; sv_maxRate (90000 by default) lowers that cap, and sv_minRate (25000 by default) raises low rates; 0 turns either off, and sv_minRate wins over a lower sv_maxRate. sv_snapsMin (20 by default) raises low snaps: set to sv_fps, it and sv_minRate give older clients, which ask for 20 snapshots/s and a rate of 25000 or less, the server's full snapshot rate. A server or game that ran 1.0.4 or older keeps the values it saved (0, unless its config set them) until they are set: osp/wolfosp-server.cfg sets them, a game hosted from the menu keeps its saved values.

Recommended settings for 125 Hz:

	set sv_fps 125          // 8 ms ticks
	set sv_snapsMin 125     // a snapshot every tick for every player, whatever their snaps
	set sv_minRate 90000    // every snapshot with up to about 30 players in view
	set sv_maxRate 0        // a player's own higher rate counts too, up to 250000

OSP leaves sv_fps to the server's config since 0.9.7. OSP 0.9.3 to 0.9.6 set 40 in their sample configs, and in stopwatch with their comp and pub settings too, when the server starts, at a game type change, and when a vote or a referee loads them; it applied at the next map_restart or map load.

Bandwidth: each player gets up to sv_fps snapshots a second, and each holds the players and objects in their view. Measured with 12 players moving in view: about 40-46 KB/s for each player at 125 Hz, 12.5 at 40 and 6.4 at 20; with 63 in view, 184 KB/s at 125 Hz, 61 at 40 and 31 at 20. In a round, not everyone is in view all the time: with OSP on mp_beach, everyone on the run and firing, a player got on average 10 KB/s at 40 Hz and 30 at 125 with 12 players, 23 and 65 with 32, and 39 and 78 with 62 (there a rate of 90000 holds most of them back, to 87 snapshots a second on average). The server's upload is the sum over its players. Each player sends up to 125 packets a second, about 7.5 KB/s.

Server CPU: with test players that run about, shoot and send 125 packets a second each, on one core of an AMD EPYC 7302 and Linux, the server used 11% of the core with 12 players at 40 Hz, 32% with 32, 63% with 64, and 67% with 64 at 125, where a rate of 90000 held them to about 96 snapshots a second. An empty server uses under 1%.

Round trip: the server compresses each snapshot against one the player has acknowledged, out of the last 32 it sent. When a player's round trip is longer than about 29 snapshots (about 230 ms at 125 snapshots a second, 725 ms at 40, 1.45 s at 20), every snapshot goes out whole, at about twice the size (85 KB/s instead of 46 with 12 players in view); a player whose rate can't carry that gets fewer snapshots.

The netstats command shows, for each player, the snapshots and packets per second each way, KB/s, snapshots held back by the rate or sent whole, rate, snaps and ping.

###### Demos recorded by the server (sv_autoRecordMatch, sv_autoRecordDemo, svrecord)

The server can record two kinds of demo, each with a switch of its own. Both are off by default:

* sv_autoRecordMatch 1: the whole round in one demo. It has every player in it, wherever they are, with their health, stamina, charge and the ammunition of the weapon in their hands, and is made for a program that shows a match from above or from any place, such as wolfosp.com's. In the game it plays too: with the client files of OSP 0.9.7 or newer it starts on the first player who is alive, the attack key and MOUSE2 go to the next and the previous player, and the activate key flies the camera (osp/Docs/osp-wolf-DemoControls.txt; since OSP 0.9.8 also with pause, jumps and a timeline); with RtCW's own client files and older OSP you look on from where the map shows itself between two rounds. The scores key shows the table, with RtCW's own client files within 2 seconds. (In RtCW and OSP: in other mods it stays empty.)
* sv_autoRecordDemo 1: a normal demo of each player, made of what the server sent them, as if they had recorded it themselves. It shows a player's game as they saw it. svrecord and svstoprecord start and stop it for one player or all at any time, also between the rounds.

Voice chat is in none of them, and neither are team chat and private messages. (Known are those of RtCW, OSP, rtcwPro and shrubmod.) With sv_demoTeamChat 1 the demos of the players that begin from then on have those that the player got; the round's never has them. Bots aren't recorded: the server sends them nothing. The players are told by a line in the chat what is recorded.

Each round has files of its own: they begin at most 5 seconds before it, at the end of the countdown, and end with it, at most 5 seconds later. When the countdown is stopped, its files are deleted. Warmup isn't recorded, unless svrecord asks for it. A player who leaves and comes back gets another file. In a mod without RtCW's gamestate cvar a round is a whole map, or goes from one map_restart to the next.

The files are in the server's home folder, in the folder svdemos of the game's, and there in one for each server, named after its port: ~/.WolfOSP/osp/svdemos/27960 or Documents\WolfOSP\osp\svdemos\27960 with OSP. A server that has an address of its own (net_ip) has that in the name too: svdemos/203.0.113.5_27960. Their names give the date and time the round's recording began, the map, r1 or r2 for a stopwatch round, then match, or the client number and the player, so the files of one round stand together:

	sv-20261224-201530-mp_beach-r1-match.dm_60
	sv-20261224-201530-mp_beach-r1-03-Player.dm_60

To play one, copy it to the demos folder of the game folder and use the demo command: demo sv-20261224-201530-mp_beach-r1-03-Player. WolfOSP plays them, and so does iortcw 1.51c; they are made for RtCW 1.41 too.

What it costs, measured with test players who run and shoot all the time:

* Disk: the demo of the round takes about 0.4 MB a minute with 12 players and 2 with 62, at any sv_fps. Those of the players take about 0.5 MB a minute for each with 12 players at 40 Hz (60 MB for all in 10 minutes), 1.5 at 125, and with 62 players 1.9 at 40 Hz (1.2 GB for all in 10 minutes).
* Server time: with both kinds about 0.1 ms of a tick that takes 1.3 ms (12 players at 40 Hz), and 0.2 of 7 ms with 62 players. Sending them to a stats site runs beside the game, at a lower priority. Only on a machine with a single processor that the server fills can a tick begin up to 6 ms late.
* Memory: about 4 MB with 62 players, and while a demo is sent to a stats site, its size.
* The players: nothing. The server sends them the same as without it.

Old files are deleted when a new one begins, and when sv_demoMaxMB is reached: those that ended more than sv_demoKeepDays ago, then the oldest until the folder is under sv_demoMaxMB again. Each server looks after its own folder only: several servers on one machine can take that much each, and the folder of a port that no server has any more stays as it is. Only plain files with such a name are deleted, so to keep a demo, move it or give it a name that doesn't begin with sv-. When the disk has less than 100 MB left, can't be written or doesn't keep up, or when the files being recorded fill sv_demoMaxMB on their own, the recording stops until the next round, map or svrecord, with a warning in the console. The demos play up to there.

Players can't download the files from the server. If a web server offers the game folder for downloads (sv_dlURL), make sure that it doesn't offer svdemos, above all with sv_demoTeamChat 1.

The server never waits for the disk: a thread of its own writes the files, in pieces of 64 KB or every 10 seconds. A server that crashes loses the last seconds of them, and, in the 5 seconds after a round, the sending of that round's demos.

For programs that read the round's demo: what the game tells only the player is in fields of each player's entity (numbers 0 to 63) that RtCW and OSP don't use there. "Byte 0" is the lowest, and names like ps.leanf are those of RtCW's source. Only the health is there with other mods too.

	dl_intensity    health
	time            byte 0: stamina, from 1 (none) to 101 (all of it); 0: not known, and neither is what follows here
	                byte 1: how far the aim spreads, 0 to 255 (ps.aimSpreadScale)
	                byte 2: the weapon's heat, 0 to 255 (ps.curWeapHeat)
	time2           the rounds in the weapon in their hands (the low 16 bits) and those they have beside these (the high 16 bits), both with a sign
	origin2[0]      how far they lean, times 8 (ps.leanf)
	origin2[1]      what is left of a lit grenade's time, in ms; with dynamite it counts up from 5000 (ps.grenadeTimeLeft)
	angles2[0]      the hint under the crosshair (ps.serverCursorHint)
	angles2[2]      its value, such as how much of something is done, 0 to 255 (ps.serverCursorHintVal)
	effect1Time     the last hit they took, from byte 0 to byte 3: ps.damageEvent, which is another with each hit, damageYaw, damagePitch, damageCount. With a damageCount of 0 it is no hit (all four are 0 after a respawn), and the hit that kills isn't there
	effect2Time     the server time their charge counts from (ps.classWeaponTime). It is full when the charge time of their class (g_medicChargeTime and the like) has passed since then

The scores are the game's own server command, scores, at the beginning, every 2 seconds and when the round is over: the number of players in it (32 at most), the score of the axis and of the allies, and 8 numbers for each player, spectators too: client number, score, ping (-1 for who still loads the map), minutes on this map, 0, powerups, class (0 soldier, 1 medic, 2 engineer, 3 lieutenant), and respawns left (-1 without a limit, -2 for who is out). With another mod than RtCW and OSP there are none.

With sv_demoInfo 1 a message in the file can have lines of text behind it. A demo player stops reading a message at its end mark (svc_EOF), so it doesn't see them. Behind that mark come the lines, each ended by a line feed, then their length in bytes (2 bytes, the low one first) and the letters WOSP, with which the message ends. They belong to the time the message was sent. The lines are:

	wolfosp 1           first in each file: the version of the lines
	ack 4711 125300     the player told at server time 125300 (ms) that message 4711 is the last they got: the numbers are those of the messages in the demo
	game 125325 TEXT    what the game module said about the player at that server time

A mod adds its text with the system call that sv_demoInfoCall holds the number of: ( int clientNum, const char *text ). It returns 1 when the text goes into a demo of that player and 0 when there is none, or sv_demoInfo is 0. With a null pointer as the text it only tells which, so that a mod needn't make a text for nothing. The text goes into that player's demo only, and is never sent to anyone. Line breaks, tabs and other control characters in it become spaces, and it is cut at about 1000 characters. A demo begins with the first snapshot of a player in the game and ends before the map does, so a text in GAME_CLIENT_BEGIN when they come in, or in GAME_SHUTDOWN at the end of a map, goes nowhere. At the map_restart with which a round begins the demo goes on, and has both. The round's own demo has no such lines. When sv_demoInfoCall is empty or 0 the engine doesn't have the call, and using it would end the game with an error.

For what is about no single player there is a text file of the whole round. A mod adds lines to it with the same call and clientNum -1. It needs neither sv_demoInfo nor a demo: whether there is such a file is up to the mod, and so is a switch for it. The file stands beside the round's demos, is written by the same thread, and goes by sv_demoKeepDays and sv_demoMaxMB as they do:

	sv-20261224-201530-mp_beach-r1-shots.txt

It is for the round only, as the demos are: the call returns 1 from at most 5 seconds before the round to at most 5 seconds after, and 0 outside of that, so a mod should ask each time (with a null pointer) and not keep the answer. It returns 0 too while the server loads or restarts a map, that is in GAME_SHUTDOWN, GAME_INIT and the first frames after it, even at the map_restart with which a round begins: a heading belongs before the first line, not in GAME_INIT. When the countdown is stopped the file is deleted. Its lines, each ended by a line feed:

	wolfosp 1           the first one
	game 125325 TEXT    what the game module said at that server time
	lost 12             12 of those lines are missing at this place: the disk didn't keep up, or there was no memory
	end                 the last one
	stopped             or this: no more could be written, and the console says why

Without one of the last two the server crashed, or was ended while the disk didn't keep up, or the disk had no room for that word either. When the disk is too slow for the demos, they stop, but this file goes on with what there is room for. After the disk was full it stops with them, until the next round, map or svrecord. What comes after a svrecord that tries again, or after 1 GB, is in a second file, with -2 behind shots. The engine adds nothing about the players to it and never sends it anywhere. 1000 lines of 240 characters a second take 0.02 to 0.03 ms of a tick at 40 Hz, and 14 MB a minute.

###### Several servers on one machine

Dedicated servers can run from one folder, each with a net_port (or net_ip) of its own on the command line. Each has its own files, with its port in their names: on port 27961 wolfconfig_server_27961.cfg (saved settings, RtCW's bans), serverbans_27961.dat (sv_banFile, unless it has another name), rtcwconsole_27961.log (logfile), WolfOSP_server_27961.pid, and the game's log, whose name the engine makes from g_log (osp_match.log is osp_match_27961.log). With a net_ip, and always with IPv6 only (net_enabled 2 on the command line), the address is in it too: serverbans_203.0.113.5_27960.dat. Otherwise a server on port 27960 has the names without a port, but svdemos/27960 and ospstats/27960. Up to 1.0.4 all had the same files: a server on another port takes over the bans and settings from them at its first start, and leaves them as they are. See MP/misc/osp/README-WolfOSP.txt, "Several servers on one machine".

###### A server that nobody is on

After 12 hours on one map, once nobody has been on for 10 minutes, the server loads the map again ("Nobody is on: loading ... again to set the clock back" in its console): its clock begins at 0 then, and the effects of a mod stay exact. The map rotation goes on from where it was.

###### Round stats for rtcwPro's site (sv_ospStats)

With sv_ospStats 1 the server saves each OSP round's stats as rtcwPro's stats files, with each player under their OSP id (never the cl_guid, which players who share a CD key share), and sends them to rtcwPro's stats site in the background: the server never waits for the site. It reads OSP's log lines as the game writes them (g_log, which gets the name osp_stats.log if it has none). The API key goes in a file (sv_ospStatsKeyFile), never in a cvar. Each server has a data folder and a key of its own, by its port: ospstats/27960/api_key.txt; 1.0.4 and before had one for all, which has to be moved by hand. MP/misc/osp/README-WolfOSP.txt tells how to set it up: the settings, the key, the data folder, and what the console says.

A stats site can take the demos of the rounds as well. rtcwPro's doesn't, and gets none. For one that does, such as wolfosp.com, set sv_ospStatsUrl to its address, which ends in /submit, and the kinds of demo to send:

	set sv_autoRecordMatch 1
	set sv_ospStatsSendMatchDemo 1      // the whole round
	set sv_autoRecordDemo 1
	set sv_ospStatsSendPlayerDemos 1    // its players' own

The round's stats go first. For any site but rtcwPro's whose address ends in /submit, they also say which demos follow, the server's version, how long the round was played (without pauses), and where players were killed and from where. The demos go to /demo instead of /submit at the same address, one at a time, none begins while someone plays a round on this server (it doesn't know of other servers on the machine), and with at most sv_ospStatsDemoSpeed. A round's stats wait until the demo that is being sent is through. What isn't sent yet waits in the data folder's demos, also while the server is off, and goes only to the address its round went to. A demo that the site doesn't take is tried 8 times, over about a day, and the others don't wait for it, unless the site is down or doesn't know the round. When the server gets another port, and you rename its folder in ospstats (see README-WolfOSP.txt), leave the old one in svdemos where it is until those demos are sent. Not sent are: demos of a round whose stats aren't sent, those of rounds played while sv_ospStatsSend was 0 (their stats go later, without them), those with team chat in them (sv_demoTeamChat 1), those of players without an OSP id or without stats in the round, all but the longest of a player who left and came back, those svrecord asked for or svstoprecord ended, and those over 64 MB (about 45 minutes of a player's game with 12 players at 125 Hz; the demo of the round reaches that after more than two hours with 12 players). Of a round's demos the round's own goes first. Only match servers (3 or 6 players a team) may send demos to wolfosp.com: a server whose API key is a public server's (it begins with wo_pub_) sends none. The lines of text of sv_demoInfo are left out. Anyone can watch or download the demos on such a site, and the players are told so in the chat. The files stay in svdemos as long as the settings there say, so keep them for a few days at least. ospstats_check shows what is sent and how many rounds have demos waiting.

###### Using HTTP/FTP Download Support (Server)
You can enable redirected downloads on your server even if it's not
a WolfOSP server.  You simply need to use the 'sets' command to put
the sv_dlURL cvar into your SERVERINFO string and ensure sv_allowDownload is set to 1, or to 9 (1 + 8, as OSP's wolfosp-server.cfg does): with 9 a player stays on the server, in their team, while the site sends a file; with 1 they leave it ("disconnected") and come back as a spectator

sv_dlURL is the base of the URL that contains your custom .pk3 files
the client will append both fs_game and the filename to the end of
this value.  For example, if you have sv_dlURL set to
"http://yoursite.org", fs_game is "main", and the client is
missing "test.pk3", it will attempt to download from the URL
"http://yoursite.org/main/test.pk3"

Put every custom pk3 of the server there, also those in its OSP folder. A file that the site doesn't have, or has in another version, comes from the game server instead, as does every file when the site doesn't answer: slower, and only with sv_allowDownload's 1 set and its 4 not. Players who still use WolfOSP 1.0.1 or older, or iortcw, can't join then.

* sv_allowDownload's value is now a bitmask made up of the following flags:

	1 - ENABLE

	2 - do not use HTTP/FTP downloads
    
  	4 - do not use UDP downloads
    
	8 - do not ask the client to disconnect when using HTTP/FTP ( WolfOSP 1.0 and iortcw can end a long download with the error "a reliable command was cycled out" )

OSP 0.9.5 and older set sv_allowDownload back to 1 in stopwatch with their sample configs ( server_autoconfig 1 or 2 ): when the server starts, when the game type changes and when comp or pub settings are loaded. Set another value after the line that loads the first map there. OSP 0.9.6 leaves it alone.


Server operators who are concerned about potential "leeching" from their HTTP servers from other game servers can make use of the HTTP_REFERER that WolfOSP clients send, which is "ioQ3://{SERVER_IP}:{SERVER_PORT}". For example, Apache's mod_rewrite can restrict access based on HTTP_REFERER.

On a sidenote, downloading via UDP has been improved and yields higher data rates now. You can configure the maximum bandwidth for UDP downloads via the cvar sv_dlRate. Due to system-specific limits the download rate is capped at about 1 Mbyte/s per client, so curl downloading may still be faster.

###### Using HTTP/FTP Download Support (Client)
Simply setting cl_allowDownload to 1 will enable HTTP/FTP downloads
assuming WolfOSP was built with USE_CURL=1 (the default).

* Like sv_allowDownload, cl_allowDownload also uses a bitmask value supporting the following flags:
	1 - ENABLE
	2 - do not use HTTP/FTP downloads
	4 - do not use UDP downloads

When WolfOSP is built with USE_CURL_DLOPEN=1 (the default, except on Windows, where libcurl is linked in), it will use the value of the cvar cl_cURLLib as the filename of the cURL library to dynamically load.

###### Cvar rules (sv_cvar)

A server can hold players' cvars to values it chooses, as PunkBuster's pb_sv_cvar did:

	sv_cvar <name> <in|out|include|exclude> <value> [value2]
	sv_cvar <name> is <value> [value ...]

in: a number from value to value2 (or exactly value); out: a number outside that range; is: one of the numbers given, up to 8 (PunkBuster had no such rule); include, exclude: the value contains, or doesn't contain, the text (case doesn't matter). A new rule for a cvar replaces the old one. sv_cvar alone lists the rules, sv_cvarClear <name> removes one, and sv_cvarClear removes them all. There can be 64 rules. Put them in server.cfg: they last across map changes, until the server quits. For example:

	sv_cvar rate in 40000 90000
	sv_cvar snaps in 20 40
	sv_cvar cl_maxpackets in 30 125
	sv_cvar cl_timenudge in -50 0
	sv_cvar com_maxfps is 125 250
	sv_cvar r_wolffog in 1
	sv_cvar r_uifullscreen in 0

The last two keep the maps' fog for everyone (r_wolffog).

com_maxfps only changes when the game restarts, so a player who breaks a rule on it has to restart the game to fix it.

The server clamps rate and snaps to their rule itself (only in works for them); then sv_maxRate, sv_minRate and sv_snapsMin apply (90000, 25000 and 20 by default) and snaps stops at sv_fps, so a rule can't hold a player below sv_minRate or sv_snapsMin, nor above sv_maxRate or sv_fps. For other cvars it asks the player's client when the player enters the game, when the rules change and every 30 s, and the client reports every value a checked cvar takes, even for one frame. A player who breaks a rule is warned on screen, with the time left, and kicked if they don't fix it in time: sv_cvarGrace seconds (default 30) per connection, used up while they break a rule and at least 5 s each time, and given back when the rules change. A cl_maxpackets rule (in or is) is measured too: fewer packets per second than half its lowest number for 10 s breaks it.

With sv_cvarAnnounce 1 (the default) everyone is told in the chat, too, with the rules broken: "console: Name was warned for breaking the server's cvar rules: r_picmip" when a player starts breaking them, and "console: Name was kicked for breaking the server's cvar rules: cl_maxpackets, r_picmip" at the kick. A player who goes on breaking them isn't named again, unless the rules change. One who keeps them and breaks them again is, at most every 5 s ("was warned 3 more times"). With 0 only the player is told of warnings, and a kick has only its own line. Nothing is said while the rules are only watched (sv_cvarEnforce 0).

With sv_cvarEnforce 0 the server only watches the rules: it still clamps rate and snaps, asks clients and measures the packet rate, and violations lists who breaks the rules, but it warns and kicks no one and uses up no grace. The server console says when a player starts and stops breaking the rules, at most once a minute for each player, so that flipping a cvar back and forth can't flood it (a change in between is told when the minute is up, if it still holds), and not again after a map change. Set back to 1 (the default), it warns whoever breaks the rules at once, with the grace they had left, and kicks one with none left. This is for trying rules out on a live server, or stopping the kicks for a while, without clearing them.

Clients older than this version (RTCW 1.41, older iortcw) can't report their cvars. With sv_cvarUnchecked 1 (the default) they play, held only to rate, snaps and the packet rate; with sv_cvarUnchecked 0 they break the rules while a rule names another cvar. Demos recorded on a server with rules hold its questions, and older clients print "Unknown client game command: cvarcheck" for each one when they play such a demo.

Players type /violations to see each rule with their own value and what is allowed: green "ok" for the ones they keep, and the broken ones last, in yellow, with the time left to fix them. violations in the server console or by rcon lists the players breaking the rules, each with the time left and every rule they break.

A rule on a cvar the player's client doesn't have, or doesn't report (read-only ones such as cl_guid, net_ ones, and ones holding passwords, keys, addresses or paths), is never broken: /violations shows the player's value as unknown.

Clients report their own cvars, and a modified client can report anything: the rules keep honest players to the server's settings, they are not an anti-cheat.

###### Multiuser Support on Windows systems
On Windows, all user specific files such as autogenerated configuration, demos, videos, screenshots, and autodownloaded pk3s are now saved in a directory specific to the user who is running WolfOSP.

WolfOSP needs Windows Vista or newer, where this is a directory like:
"C:\Users\%USERNAME%\Documents\WolfOSP"

You can revert to the old single-user behaviour by setting the fs_homepath cvar to the directory where WolfOSP is installed.  For example:

	WolfOSP.x86.exe +set fs_homepath "c:\WolfOSP"
    
Note that this cvar MUST be set as a command line parameter.

###### SDL Keyboard Differences
WolfOSP clients have different keyboard behaviour compared to the original RTCW clients.

SDL > 1.2.9 does not support disabling dead key recognition. In order to send dead key characters ( e.g. ~, ', `, and ^ ), you must key a Space ( or sometimes the same character again ) after the character to send it on many international keyboard layouts.

The SDL client supports many more keys than the original RTCW client. For example the keys: "Windows", "SysReq", "ScrollLock", and "Break". For non-US keyboards, all of the so called "World" keys are now supported as well as F13, F14, F15, and the country-specific mode/meta keys.

The key under Escape, left of 1, opens the console on every keyboard, as in RTCW 1.41, as long as cl_consoleKeys names ~ or ` ( the default does ). In chat ( say and team say ) and in a console line that already has text, it types what your keyboard has there, if that is an ASCII character: ^ on a German keyboard, so you can type ^1 for a color ( but ` and ~ open or close the console there too ). To type it in the menus or in the limbo menu's chat, or to bind it, set cl_consoleKeys to other keys.

On some keyboards that key is a dead key ( ^ on a German one ). WolfOSP drops the dead key when the console opens or closes, so that it doesn't change the first letter you type. RTCW doesn't support non-ASCII text entry.

To use other keys for the console, set the cvar cl_consoleKeys. This is a space delimited list of key names that will toggle the console. The key names are the usual RTCW names e.g. "~", "`", "c", "BACKSPACE", "PAUSE", "WINDOWS" etc. It's also possible to use ASCII characters, by hexadecimal number. Some example values for cl_consoleKeys:

    "~ ` 0x7e 0x60"           Toggle on ~ or ` (the default)
    "WINDOWS"                 Toggle on the Windows key
    "c"                       Toggle on the c key
    "0x43"                    Toggle on the C character (Shift-c)
    "PAUSE F1 PGUP"           Toggle on the Pause, F1 or Page Up keys

Note that when you elect a set of console keys or characters, they cannot then be used for binding, nor will they generate characters when entering text. Also, in addition to the nominated console keys, Shift-ESC is hard coded to always toggle the console.

QuakeLive mouse acceleration ( patch and this text written by TTimo from id )...I've been using an experimental mouse acceleration code for a while, and decided to make it available to everyone. Don't be too worried if you don't understand the explanations below, this is mostly intended for advanced players:


To enable it, set cl_mouseAccelStyle 1 ( 0 is the default/legacy behavior ) New style is controlled with 3 cvars:

* sensitivity
* cl_mouseAccel
* cl_mouseAccelOffset


The old code ( cl_mouseAccelStyle 0 ) can be difficult to calibrate because if you have a base sensitivity setup, as soon as you set a non zero acceleration your base sensitivity at low speeds will change as well. The other problem with style 0 is that you are stuck on a square ( power of two ) acceleration curve.

The new code tries to solve both problems:

Once you setup your sensitivity to feel comfortable and accurate enough for low mouse deltas with no acceleration ( cl_mouseAccel 0 ), you can start increasing cl_mouseAccel and tweaking cl_mouseAccelOffset to get the amplification you want for high deltas with little effect on low mouse deltas.


cl_mouseAccel is a power value. Should be >= 1, 2 will be the same power curve as style 0. The higher the value, the faster the amplification grows with the mouse delta.


cl_mouseAccelOffset sets how much base mouse delta will be doubled by
acceleration. The closer to zero you bring it, the more acceleration will happen at low speeds. This is also very useful if you are changing to a new mouse with higher dpi, if you go from 500 to 1000 dpi, you can divide your cl_mouseAccelOffset by two to keep the same overall 'feel' ( you will likely gain in precision when you do that, but that is not related to mouse acceleration ).


Mouse acceleration is tricky to configure, and when you do you'll have to re-learn your aiming. But you will find that it's very much worth it in the long run.


If you try the new acceleration code and start using it, I'd be very interested by your feedback.


###### README for Developers

* 64-bit mods


If you wish to compile external mods as shared libraries on a 64bit platform, and the mod source is derived from the id RTCW SDK, you will need to modify the interface code a little. Open the files ending in _syscalls.c and change every instance of int to intptr_t in the declaration of the syscall function pointer and the dllEntry function. Also find the vmMain function for each module ( usually in cg_main.c g_main.c etc. ) and similarly replace the return value in the prototype with intptr_t (arg0, arg1, ...stay int).



Add the following code snippet to q_shared.h:

```c
#ifdef Q3_VM
typedef int intptr_t;
#else
#include <stdint.h>
#endif
```

* Creating standalone games


Have you finished the daunting task of removing all dependencies on the RTCW game data? You probably now want to give your users the opportunity to play the game without owning a copy of RTCW, which consequently means removing cd-key and authentication server checks. 


WolfOSP's code can also be the base of your own game project.


However, before you start compiling your own version of WolfOSP, you have to ask yourself: Have we changed or will we need to change anything of importance in the engine?


If your answer to this question is "no", it probably makes no sense to build your own binaries. Instead, you can just use WolfOSP's release binaries. Just make sure the game is called with:

    +set com_basegame <yournewbase>
    
in any links/scripts you install for your users to start the game. The binary must not detect any original RTCW game pak files. If this
condition is met, the game will set com_standalone to 1 and is then running in stand alone mode.
  
  
If you want the engine to use a different directory in your homepath than "Documents\WolfOSP" on Windows or ".WolfOSP" on Linux, then set a new name at startup by adding
  
    +set com_homepath <homedirname>
  
to the command line. You can also control which game name to use when talking to the master server:
  
    +set com_gamename <gamename>
  
So clients requesting a server list will only receive servers that have a matching game name.
  
Example line:
  
    +set com_basegame basefoo +set com_homepath .foo
    +set com_gamename foo


If you really changed parts that would make vanilla WolfOSP incompatible with your mod, we have included another way to conveniently build a stand-alone binary. Just run make with the option BUILD_STANDALONE=1. Don't forget to edit the PRODUCT_NAME and subsequent #defines in qcommon/q_shared.h with information appropriate for your project.


WolfOSP is free of charge, but that does not mean that you have no obligations to fulfill. As soon as you start distributing your game with an engine based on its sources, you must fully comply with the requirements as stated in the GPL. That includes making sources and modifications you made to the engine as well as the game-code used to compile the .qvm/.so files for the game logic freely available to everyone. Furthermore, note that the "RTCW Game Source License" prohibits distribution of mods that are intended to operate on a version of RTCW not sanctioned by id software.


This means that if you're creating a standalone game, you cannot use said license on any portion of the product. As the only other license this code has been released under is the GPL, this is the only option.


This does NOT mean that you cannot market this game commercially. The GPL does not prohibit commercial exploitation and all assets (e.g. textures, sounds, maps) created by yourself are your property and can be sold like every other game you find in stores.


###### Network protocols
There are now two cvars that give you some degree of freedom over the reported protocol versions between clients and servers:

	"com_protocol"
and

	"com_legacyprotocol"
    
The reason for this is that some standalone games increased the protocol number even though nothing really changed in their protocol and the engine is still fully compatible.

In order to harden the network protocol against UDP spoofing attacks a new network protocol was introduced that defends against such attacks.

Unfortunately, this protocol will be incompatible to the original RTCW 1.4 which is the latest official release from id.


Luckily, WolfOSP has backwards compatibility, on the client as well as on the server. This means WolfOSP players can play on old servers just as WolfOSP servers are able to service old clients.

The cvar "com_protocol" denotes the protocol version for the new hardened protocol, whereas the "com_legacyprotocol" cvar denotes the protocol version for the legacy protocol.

If the value for "com_protocol" and "com_legacyprotocol" is identical, then the legacy protocol is always used. If "com_legacyprotocol" is set to 0, then support for the legacy protocol is disabled.
  
Mods that use a standalone engine obviously do not require dual protocol support, and it is turned off if the engine is compiled with STANDALONE per default. If you desire backwards compatibility to older versions of your game you can still enable it in q_shared.h by defining

	LEGACY_PROTOCOL


###### cl_guid Support
cl_guid is a cvar which is part of the client's USERINFO string.  Its value is a 32 character string made up of [A-F] and [0-9] characters. This value is pseudo-unique for every player. Id's RTCW client also sets cl_guid, but only if Punkbuster is enabled on the client. WolfOSP's builds (USE_PBMD5=1, the default) calculate cl_guid as Punkbuster does, from the CD key, so your cl_guid should match what it is in Id's client. A player without a valid CD key gets the same hash of the random bytes of their wkey file in the home folder (of new random bytes for one run when that file can't be read), so players without a key don't all send one cl_guid. It is the same on every server. (A build with USE_PBMD5=0 makes iortcw's cl_guid instead, from the wkey file, and another one for each server with cl_guidServerUniq 1, the default.)

The purpose of cl_guid is to add an identifier for each player on
a server. This value can be reset by the client at any time so it's not useful for blocking access.  However, it can have at least two uses in your mod's game code:

1) improve logging to allow statistical tools to index players by more than just name
2) granting some weak admin rights to players without requiring passwords

###### PNG support
WolfOSP supports the use of PNG (Portable Network Graphic) images as
textures. It should be noted that the use of such images in a map will result in missing placeholder textures where the map is used with the id RTCW client.

Recent versions of GtkRadiant and q3map2 support PNG images without
modification. However GtkRadiant is not aware that PNG textures are supported by WolfOSP. To change this behaviour open the file 'q3.game' in the 'games' directory of the GtkRadiant base directory with an editor and change the line:

    texturetypes="tga jpg"

  to

    texturetypes="tga jpg png"

Restart GtkRadiant and PNG textures are now available.

### Credits
WolfOSP is built from iortcw, which comes from ioquake3 and id Software's
RTCW source. It also has work from:

  * CNQ3 (https://bitbucket.org/CPMADevs/cnq3): the demo player's pause, jumps and timeline (the idea, from its new demo player by Gian 'myT' Schellenbaum)
  * ET: Legacy (https://www.etlegacy.com): a fix for a way to crash a server (560812cc, by RNGesus);
    sounds that now come from another pk3 are loaded again (a2510aaa, by JoAllg)
  * ioquake3 (https://ioquake3.org): a check that belongs to that server fix (1e309787); the light of the maps at its full strength in rend2 (the idea, from its r_floatLightmap)
  * Morgan McGuire, Michael Mara and David Luebke (Scalable Ambient Obscurance, High Performance Graphics 2012): the way rend2's corner shading (r_ssao) is worked out
  * Oliver Mattausch, Daniel Scherzer and Michael Wimmer (High-Quality Screen-Space Ambient Occlusion using Temporal Coherence, 2010): how that shading is kept from frame to frame, so it doesn't flicker as one moves
  * quake3e (https://github.com/ec-/Quake3e): more of that server fix; a server that nobody is on sets its clock back after 12 hours (a3d0a71); sv_maxclientsPerIP (dd54330); the light glows of opengl1 and rend2 don't have the game wait for the card (the idea, from its Vulkan renderer)
  * Unity (https://unity.com): the lower limit in rend2's formula for shine, which keeps players from flaring up white at some angles
  * WolfPro (https://github.com/snappas/WolfPro): frames on Windows start evenly (Com_FrameSleepUntil, by snappas); the clock set back as in quake3e; sv_maxclientsPerIP; CNQ3's demo player in an RtCW game (the idea)
  * Yuwen Wu (Accurate Normal Reconstruction from Depth Buffer, 2021): how the corner shading finds the direction of a surface from the depth
