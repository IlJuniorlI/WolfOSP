WolfOSP @WOLFOSP_VERSION@ (@WOLFOSP_DATE@)
==========================

WolfOSP is a Return to Castle Wolfenstein engine made to run OSP 0.9.8,
built from iortcw, with servers above 20 ticks a second, cvar rules in
place of PunkBuster's and movement the same at any frame rate, set up for
OSP out of the box, with OSP's round stats uploader for rtcwPro's stats
site built into the server.

It plays RtCW multiplayer (protocol 61, as iortcw, and 60 for RtCW 1.41),
lists its servers on the RtCW master server, and needs RtCW 1.41's game
data. Its version is its own, and the OSP version a package carries keeps
its own number and date. OSP 0.9.8 needs WolfOSP 1.0.6 or newer, as it comes
from the website below, for servers and players both.

Website: https://www.wolfosp.com
Source: https://github.com/IlJuniorlI/WolfOSP


1. What is in the zip
---------------------

    WolfOSP.x86 / .x86.exe          the game (client), Linux / Windows
    WolfOSPded.x86 / .x86.exe       the dedicated server
    renderer_mp_*                   the client's renderers
    SDL2.dll, OpenAL32.dll          (Windows) the libraries the game uses
    main/                           RtCW's pak files go here (2.), and key files (4.)
    osp/                            OSP 0.9.8: its modules, pk3 files,
                                    sample configs and docs (osp/README.txt)
    osp/wolfosp-@WOLFOSP_VERSION@.dat           belongs to this release: leave it there
    osp/wolfosp-server.cfg          the server config the start scripts run
    wolfosp-server.sh / .bat        start a dedicated server
    wolfosp-demo-links.sh / .cmd    a click on a demo on wolfosp.com plays it
                                    here ("Demos from wolfosp.com", 3.)
    README-WolfOSP.txt              this file
    README-WolfOSP.de.txt, .es.txt  this file in German and in Spanish
    COPYING.txt                     the licence
    licences/                       the licences of the libraries in it

There is no RtCW game data in it. The Windows installer,
WolfOSP-@WOLFOSP_VERSION@-win32-setup.exe, installs the win32 zip's files (2.).


2. Installing
-------------

On Windows, WolfOSP needs Windows Vista or newer, and the installer does
what follows for you. It installs WolfOSP for your Windows user, without
administrator rights, into %LOCALAPPDATA%\Programs\WolfOSP unless you
choose another folder (a new or empty one, or an earlier WolfOSP's: not
RtCW's own, nor one with another program in it), with shortcuts and an
uninstaller (Windows' Apps list). Leave it in that folder: don't move its
files into RtCW's. Then it:

  - copies RtCW 1.41's pak files from your RtCW into WolfOSP's main
    folder. It finds the Steam and GOG versions and the usual folders of
    the CD version, or you choose the folder. It says which files are
    missing or not 1.41's: an RtCW not patched to 1.41 lacks mp_pak3.pk3 to
    mp_pak5.pk3, mp_bin.pk3 and the mp_pakmaps. It holds none of them
    itself. A file of another version in WolfOSP's main folder already is
    kept as <name>.bak.
  - can start you with the settings of an older config (wolfconfig_mp.cfg
    in an RtCW, OSP or iortcw folder). It goes through the config line by
    line: a setting WolfOSP fails with gets WolfOSP's own value, the
    network settings become WolfOSP's own (snaps 40, cl_maxpackets 125,
    rate 90000, cl_timenudge 0) and com_maxfps below 125 becomes 125.
    Everything else, your keys first, stays as it is; it shows you what
    it changed. If the config has an r_mode other than -2, which may not
    behave the same in WolfOSP as in RtCW, it asks whether to use
    Automatic (Native), your desktop's resolution (r_mode -2, 3.),
    instead; No keeps yours.
    The fixed config goes into Documents\WolfOSP\osp\ as
    wolfconfig_mp.cfg, next to wolfconfig_mp-setup-report.txt (what was
    changed) and wolfconfig_mp.cfg.original (the config you chose, which
    itself stays as it is). A wolfconfig_mp.cfg there already is kept as
    wolfconfig_mp.cfg.<date>-<time>.bak. With no config chosen it puts
    a new player's there, so that WolfOSP doesn't take an older one
    unchecked (see below); in place of one that can't be used, it checks
    your WolfOSP settings there (or else puts a new player's), so that
    the HD packs' settings are in all the same.
  - can download the HD packs (3.) from https://download.wolfosp.com/packs/
    into Documents\WolfOSP\main\, each kept only when it is the pack this
    release's key file allows, and turns texture compression on for the
    texture packs, the ones it downloads and those there already
    (r_ext_compressed_textures 2, 3.), and for the sound pack sets 44 kHz
    when OpenAL is off (s_khz 44 with s_useOpenAL 0, 3.). If the downloads
    take too long, "Skip the downloads" goes on without them; run the
    installer again to get them later.
  - lets a click on a demo on wolfosp.com play it in WolfOSP, for your
    Windows user ("Demos from wolfosp.com", 3.), unless you untick "Play
    demos from wolfosp.com"; run again unticked, it takes this folder's
    demo links away.

Installed over an earlier WolfOSP, it replaces that one's files as unzipping
over it does, osp/wolfosp-server.cfg and OSP's sample configs too: if you
changed them, save yours first, or keep your configs in the home folder
(4.); 1.0.5 moved the engine's settings from OSP's sample configs into
wolfosp-server.cfg (see "To upgrade" below). Your WolfOSP settings stay
unless you choose others, and are checked in the same way, r_mode question
included; when that changes them, the config as it was is kept as a .bak
file (above). Quit WolfOSP before it installs (it asks you to).
The uninstaller removes WolfOSP's files, and the demo links when they lead
to this folder. Then it asks two things, and No, the default, keeps what is
there:
  - whether to move the RtCW files the installer copied to the Recycle
    Bin too. If you don't have the RtCW they came from any more, they may
    be your only copy. It keeps them without asking when another program
    (RtCW, for example) is in the folder.
  - whether to move Documents\WolfOSP to the Recycle Bin too, with your
    settings, OSP player id (5.5), downloads, HD packs and a server's API
    key for the stats site (5.4). It doesn't ask when another WolfOSP is
    installed in that folder.
The installer isn't signed, so Windows may warn before it starts it ("More
info", then "Run anyway").

Without the installer, or on Linux, it goes like this.

WolfOSP needs RtCW 1.41's pak files (pak0.pk3, mp_pak0.pk3 to mp_pak5.pk3,
mp_bin.pk3 and the mp_pakmaps) in its main/ folder. They come from your own
RtCW: an install patched to 1.41, or the Steam or GOG version. Unzip
WolfOSP into a folder of its own and copy these pk3 files from RtCW's main/
(Main/ on Windows, and in Steam's and GOG's files) into WolfOSP's main/.
Copy them, don't move them: RtCW needs them too. Don't unzip it into RtCW's
folder: it would replace files of the same name there, stock OSP's and
iortcw's.

WolfOSP keeps its settings, downloads and logs in a home folder of its
own, so it can sit next to RtCW or iortcw without sharing theirs:

    Linux     ~/.WolfOSP
    Windows   Documents\WolfOSP

Your settings are in osp/wolfconfig_mp.cfg in that folder. The game makes
the file at the first start. It takes over the settings of an older
wolfconfig_mp.cfg if it finds one: in the folder you installed WolfOSP in
(osp/, else main/) or, on Windows, in Steam's or GOG's RtCW folder. If not,
you get the default settings (3.). From then on only the file in the home
folder counts. Edit it while the game isn't running: the game saves your
settings over it.

Each game folder has its own settings. The first time you join a server
that uses another one (RtCW's own game uses main), your current settings
are copied to it, unless it has a wolfconfig_mp.cfg already. After that a
change in one doesn't reach the other.

It starts in OSP (fs_game osp). On a server that runs no mod it plays RtCW's
own game, on one that runs an older OSP (0.9 or later) it plays that OSP,
and on one that runs another mod it plays that mod when its client modules
are signed for WolfOSP (3.; otherwise it can't join). It comes back to OSP
after it disconnects. OSP's server list shows only OSP servers: join others
with /connect and the address.

Linux: WolfOSP is 32-bit (OSP's modules are), so a 64-bit system needs
the 32-bit libraries. On Debian or Ubuntu, for example:

    sudo dpkg --add-architecture i386
    sudo apt update
    sudo apt install libc6:i386                      (the server)
    sudo apt install libsdl2-2.0-0:i386 libopenal1:i386 libgl1:i386 libstdc++6:i386
                                                     (the game, too)
    sudo apt install libcurl4:i386                   (round stats, 5., demos
                                                     from wolfosp.com, 3.,
                                                     and the game's downloads
                                                     by HTTP; on Ubuntu 24.04
                                                     libcurl4t64:i386)

To upgrade from an earlier WolfOSP, unzip this whole zip over the old folder
(one you unzipped into RtCW's folder, as this README said before 1.0.5, can
stay there and is upgraded the same way). Stop the server and the game first,
and start them again after it. Players keep their settings, which are in the
home folder. The zip brings its own osp/wolfosp-server.cfg, OSP sample
configs and start scripts: if you changed them, save yours first, or keep
your configs in the server's home folder (4.), where no zip replaces them.
1.0.5 moved the engine's settings (sv_fps, rates, pings and timeouts,
sv_pure, downloads, the cvar rules) from OSP's sample configs into
osp/wolfosp-server.cfg, some with new values: your own copy of either file
runs in place of the new one, so take those settings out of your copies of
OSP's configs, and if you have your own wolfosp-server.cfg, make it again
from a copy of the new one.

1.0.6 brings OSP 0.9.8, and the two belong together. A server with OSP 0.9.8
runs only on the official WolfOSP 1.0.6 or newer, and takes only players who
have it too. So tell your players to install WolfOSP 1.0.6 from the website:
a server can send them OSP and maps, but not WolfOSP itself. A message tells
them when they come with an older one. With 1.0.6 they can still play on
servers that have an older OSP.

If you have your own wolfosp-server.cfg, set sv_allowDownload 9 in it, as the
new one does: players then stay on the server and in their team while they
download a map (4.).

From 1.0.6 on WolfOSP starts with the game's own sound system, not with
OpenAL. If you have played WolfOSP before, your settings keep OpenAL. To
change over, type /s_useOpenAL 0 and /snd_restart, or turn OpenAL off on the
menu's Sound page. With the HD sound pack type /seta s_khz 44 first.

OSP 0.9.8's modules are in osp-bin14.pk3: copy it to your download site, too,
if you have one (sv_dlURL). WolfOSP uses only the newest OSP release's
osp-bin, so an older one can stay: a server doesn't ask its players for it.
The server's console names it when a map starts; it can be deleted.

What follows is for those who come from 1.0.4 or older.

A server that sends round stats (5.) needs one more step: its API key and
its rounds go into a folder of its own (5.6).

A server on another port than 27960, or with a net_ip, also when it is the
only one, has new names for its logs, ban list, saved settings and process
id file, with the port in them ("Several servers on one machine", 4.). It
takes over the bans and settings by itself; a script that reads the old
files needs the new names. And sv_banFile can't lead out of the game folder
any more: a ban list kept outside it, which 1.0.4 read but never wrote, has
to move into the game folder.

OpenAL, the sound system in use with s_useOpenAL 1, now plays as loud as
the other one. If you had raised s_alGain because it was faint, set it back:
/s_alGain 1.

With its default renderer 1.0 ignored r_ext_compressed_textures, and
settings taken over from RtCW 1.41 have it on. If dark walls or the menus
have faint green and purple patches after the upgrade, type
/r_ext_compressed_textures 0 (or 2, see 3.) in the console, then
/vid_restart.


3. Playing
----------

Start WolfOSP.x86 (Linux) or WolfOSP.x86.exe (Windows). The README.md
of the source tells the settings for fast servers: on a server above
sv_fps 20 set cl_maxpackets 125 and com_maxfps 125, which applies when you
start the game again, also when set with OSP's /forcefps (new installs
start with both, snaps 40 and rate 90000).

If the game found no older config (2.), you get RtCW's own keys and these
for OSP:

    F3  ready                F7   accuracy rankings (+wtopshots)
    F5  not ready            F8   show and save your stats (statsdump)
    F6  weapon stats         F9   record a demo (autoRecord)
        (+wstats)            F10  stop recording
                             F12  screenshot named by map and time

Change them with bind in the console. OSP's controls menu has them too,
except ready, not ready and stop recording.

WolfOSP has no centerview (RtCW binds it to END), which set the view level
in one keypress: the command only says it isn't available, whatever a
server allows.

r_fullbright (the world without its shadows) works only with sv_cheats 1:
devmap and demos.

A new install starts fullscreen at the desktop's resolution (r_mode -2,
r_fullscreen 1); a saved config keeps its own. The menu's Options, System
has the other sizes, up to 2560x1600 (the right mouse button goes back one
in the list), and Automatic (Native), the desktop's. In the console that is
r_mode (26 is 1920x1080, 18 is 1280x720), then vid_restart; for a size that
isn't in the list, r_mode -1 (Custom) with r_customwidth and
r_customheight. For a window, also set r_fullscreen 0 and a size smaller
than the desktop. The menu's quality presets keep the size, but turn
fullscreen on. In fullscreen r_displayRefresh sets the refresh rate
(r_displayRefresh 120, then vid_restart; 0 is the desktop's), and the
console says which one it got.

OSP's client modules (cgame and ui) come in OSP's client pk3, from this
zip or from a server's downloads. WolfOSP runs them only when the pk3 holds
a valid WolfOSP signature for them, or when they are exactly those of a
release it knows: RtCW 1.41's mp_bin.pk3, OSP 0.9's osp-bin07.pk3, and OSP
0.9.1's osp-bin08.pk3 as rebuilt on 2026-12-09. A module that was changed, or
one from anyone else, is not run. A server that still has the first
OSP 0.9.1 can't be joined until its admin installs the rebuilt one. The
modules are checked each time they are loaded, and taken from their pk3: a
cgame or ui file lying loose in a game folder is not loaded.

Joining a server whose cgame isn't trusted fails, and the game says why, for
example:
    "cgame_mp_x86.dll in osp/osp-bin14.pk3 has a WolfOSP signature that
    doesn't match it (it was changed after it was signed, or signed with
    another key), so WolfOSP does not run it: this server can't be
    joined"
    "... is not signed for WolfOSP (the pak has no wolfosp.sig), ..."
The server runs an OSP that isn't OSP's release for WolfOSP: tell its
admin. (When OSP's ui isn't trusted, the menus are RtCW's own, from main,
so the message can be shown.) On a server with sv_pure 0, and in demos, your
own pk3 files count: when the first one holding a cgame isn't trusted, the
game folder's other pk3 files are looked in for one that is.

A cgame or ui built as a QVM (vm/cgame.mp.qvm, vm/ui.mp.qvm) is never run,
loose or in a pk3. A server whose mod has its cgame in a pk3 only as a QVM,
or only for another system (a Windows dll and no Linux one, say), can't be
joined, unless another pk3 of that game folder holds a trusted cgame; the
game says why, for example:
    "vm/cgame.mp.qvm in <folder>/<file>.pk3 is a QVM, which WolfOSP does
    not run: this server can't be joined"
    "cgame_mp_x86.dll in <folder>/<file>.pk3 is for another system, and the
    pk3 has no cgame.mp.i386.so: this server can't be joined"
Such a ui is passed over for the next trusted one: for a mod with no other
trusted ui, RtCW's own menus.

RtCW's own game and menus come from RtCW 1.41's main/mp_bin.pk3. OSP
doesn't need it, so WolfOSP starts without it. Then you can't join a server
that uses another game folder than osp, unless you have menus for that
folder already: you are back at OSP's menu, with the reason:
    "This server's game folder is main, not osp: to join it you need
    RtCW 1.41's main/mp_bin.pk3, which is missing: copy it from RtCW
    1.41's main folder"
A pure server with another version of OSP, whose files you don't have,
can't be joined either when automatic downloads are off: the message names
the files and says how to turn downloads on. With cl_allowDownload 1, the
default, they are downloaded, if the server allows it (sv_allowDownload 1
or 9). The same goes for maps. Settings taken over from RtCW 1.41 can have
cl_allowDownload at 0.

A server with an older OSP (0.9 or later) sends you its osp-bin pk3 that way,
into the home folder's osp/. It is used only on the servers that need it;
everywhere else, the main menu included, the newest is used. A pk3 named like
a newer osp-bin whose modules WolfOSP doesn't run is not taken for a newer
OSP.

The packs of sharper textures and clearer sounds are separate downloads,
from https://download.wolfosp.com/packs/ (the Windows installer can download
them for you, 2.). Put a pack's pk3 in the main/ folder of your home folder
(~/.WolfOSP/main/ or Documents\WolfOSP\main\), where maps from a server's
downloads go too. On a server with sv_pure 1 it works only when the server
allows it (4.). The pack of RtCW's own textures, mp_zhires_stock.pk3, was
rebuilt for 1.0.3: a server of 1.0.3 or later allows only the rebuilt one,
so download it again if you have the older one.

The texture packs need texture compression, or the game can need more memory
than Windows gives it (4 GB to a 32-bit program on 64-bit Windows, 2 GB on
32-bit Windows). Type one of these in the console, then /vid_restart:

    /r_ext_compressed_textures 2    BC7: looks like no compression
    /r_ext_compressed_textures 1    S3TC: dark smooth walls and menus get
                                    faint green and purple patches.

In the menu (Options, System) they are Compress Textures' "Yes (high
quality)" and "Yes".

2 needs a graphics card from about 2010 or later; an older card uses 1
instead. On most AMD and Intel cards on Linux (Mesa's drivers), 2 needs
WolfOSP's own compressor (r_textureEncoder 1, the default): Mesa's would
blur small text, so with r_textureEncoder 0 the game uses 1 there (with the
rend2 renderer, set 1 yourself then).

Maps take some seconds longer to load with the texture packs, the first
time: WolfOSP keeps the compressed textures in the home folder's texcache
folder (up to 2 GB, r_textureCacheMB), and later loads take them from
there. /texcache_info tells how full it is, /texcache_clear empties it
(deleting the folder does too), /r_textureCache 0 turns it off.

The sound pack's sounds are 44 kHz, and the game's own sound system, the
default, plays 22: type /s_khz 44 and /snd_restart, or the pack's extra treble
comes out wrong. OpenAL (/s_useOpenAL 1 and /snd_restart) doesn't need that.

The game has three renderers: opengl1 (the default), rend2 and vulkan. To
change to one, type its name in the console, for example:

    /cl_renderer rend2
    /vid_restart

rend2 is made for newer graphics cards and needs more from them. With it,
/rend2_preset performance, balanced, quality or ultra sets it up in one go.
/rend2_preset alone shows what each sets. quality and ultra also give the
maps a sun (or moon) with shadows, where the map's sky has one; without a
preset that is /r_forceSun 1, /r_sunlightMode 2 and /vid_restart. Only ultra,
or /r_terrainLit 1 and /vid_restart, also lights the ground of maps like
mp_beach and mp_dam with it, which makes that ground brighter than the walls
on night maps. ultra also shades corners softly, where walls meet walls and
floors (/r_ssao 1 and /vid_restart). All of this is off by default.

vulkan draws the game as opengl1 does, through Vulkan 1.2 instead of OpenGL,
and needs a graphics card and driver with Vulkan 1.2 (most cards from about
2016 on, with an up-to-date driver). On Linux the game, which is 32-bit,
needs the 32-bit Vulkan libraries too; on Debian or Ubuntu, for example:

    sudo apt install libvulkan1:i386 mesa-vulkan-drivers:i386
                                         (AMD and Intel cards; with an
                                         NVIDIA card, its driver's 32-bit
                                         libraries)

It has no multisampling (/r_ext_multisample does nothing there), and
/r_swapInterval 2 or more waits for the screen as 1 does.

If Vulkan 1.2 can't run, the console says why in yellow, and the game uses
opengl1 and saves that. If the game stops with an error while Vulkan starts,
its next start uses opengl1 (but a cl_renderer set on the command line or in
autoexec.cfg wins). If it crashes there, answer Yes to 'start with "safe"
video settings' at the next start: that sets opengl1 too.

With more than one graphics card, /r_vkDevice chooses one, then /vid_restart:
0, the default, takes the best; 1, 2, ... the first, the second, ... (the
console lists them as Vulkan starts).

The texture packs need no compression with Vulkan, and it has no effect
there: the textures are kept on the graphics card, not in the game's memory.
All packs take about 0.8 GB of the card's memory on mp_beach; on a card with
less the console says so, and the rest goes to slower memory.

/r_vkStats 1 prints a line a second on what the frames cost (frame rate, the
card's time, card memory; with cheats also what the scene holds): useful in a
report about its speed.

/r_wolffog 0 takes the fog away on maps like mp_village and mp_assault, in
all three renderers, and /r_wolffog 1 brings it back. A server may want the
fog for everyone (sv_cvar); /violations shows its rules.

Playing demos

Start a demo from the menu (VIEW DEMOS), with /demo and its name, or with a
click on wolfosp.com (below). A window lists the keys; BACKSPACE hides it
and brings it back. The main ones:

    P                pause, and go on
    LEFT, RIGHT      10 seconds back, on
    DOWN, UP         1 minute back, on
    PGUP, PGDN       the kill before, the next one
    K                whose kills: everybody's, or the watched player's
    END              the timeline with the mouse: click on a moment, or drag
    MOUSE1, MOUSE2   the next player, the one before
    ENTER            fly around freely, and back (your activate key)

In a demo a player recorded you see only those the server showed them; one of
a whole round, recorded by a server, has everybody. The keys work only while
a demo plays. After /cl_demoPlayer 0 demos play without pause and jumps.

Demos from wolfosp.com

A demo on https://www.wolfosp.com can be played in WolfOSP with one click:
WolfOSP starts, downloads the demo and plays it. If it runs already, the
demo plays there. A match isn't interrupted: WolfOSP says that the demo
starts when you have left the server. The console does the same: /webdemo
123 plays the demo whose page has ?demo=123 in its address.

The Windows installer sets the click up unless you untick "Play demos from
wolfosp.com", for your Windows user only, and the uninstaller takes it away.
With the zip, run wolfosp-demo-links.cmd (Windows) or
./wolfosp-demo-links.sh (Linux; it needs xdg-utils) once, and again after
you moved the folder. The .cmd asks whether to set it up or take it away;
./wolfosp-demo-links.sh remove takes it away. Your browser asks before it
opens WolfOSP, unless you let it always do so for wolfosp.com.

The demos are kept in the home folder's osp/demos/wolfosp/, the last 20 of
them: copy one you want to keep to osp/demos/. You need the map a demo was
played on; WolfOSP says which when it is missing. The website keeps demos
for 90 days. On Linux WolfOSP needs the 32-bit libcurl for them (2.).
A link can only name a demo of wolfosp.com by its number: nothing else in
it is used, and the demo comes from https://www.wolfosp.com only.


4. Running a server
-------------------

    ./wolfosp-server.sh                   (Linux)
    wolfosp-server.bat                    (Windows)

start the dedicated server on UDP port 27960, listed on the master server
(dedicated 2), with osp/wolfosp-server.cfg, which runs OSP's sample
stopwatch-pub-server.cfg. Arguments go to the server before the config,
for example ./wolfosp-server.sh +set net_port 27961.

The configs:

  - osp/wolfosp-server.cfg: the engine's settings, the same on every kind of
    server: ticks, snapshots and bandwidth (sv_fps 40, sv_snapsMin 20,
    sv_minRate 25000, sv_maxRate 90000), WolfOSP's download site (sv_dlURL),
    sv_pure, the cvar rules (sv_cvar), the stats uploader (5.), whose
    folder, key file and address must be set before the first map loads, and
    the demos the server records (below).
  - OSP's sample configs (osp/stopwatch-pub-server.cfg,
    osp/stopwatch-comp-server.cfg): hostname, passwords, slots, round stats
    on or off (sv_ospStats, 5.3), g_log, the map rotation and OSP's own
    settings (g_antilag 2 and the rest).
    Edit the one wolfosp-server.cfg runs, or copy it and change the exec
    line. OSP's settings are in osp/Docs/osp-wolf-ServerSettings.txt; the
    engine's (sv_fps, sv_snapsMin, sv_cvar and the rest) in the source's
    README.md.

A config you change goes in the server's home folder (~/.WolfOSP/osp/ or
Documents\WolfOSP\osp\), or next to the one it replaces.

Keep sv_pure 1 (wolfosp-server.cfg sets it): players then run OSP's client
modules from the server's pk3 files. With sv_allowDownload 9 (set there too)
they get the pk3 files they lack from WolfOSP's download site (sv_dlURL in
wolfosp-server.cfg), or from the server when the site doesn't have them, and
stay on the server in their team meanwhile. With 1 they leave it while the
site sends a file ("disconnected") and come back as spectators. The engine
sends only the pk3 files the server runs on, nothing else from its folders
(RtCW 1.41 let players download any file the server could read:
CVE-2006-2082, fixed in iortcw).

A pack of textures or sounds works on a pure server only when the server
allows it. A dedicated server needs just the pack's key file for that,
NAME.pakkey, in its main/ folder: a small file with the pack's file names
and checksums (make-pakkey.py in the source's MP/misc/osp makes it from the
pk3). It allows that very pack and no other version of it. Someone who hosts
a game from the menu needs the pk3 itself. Players without the pack play as
before and aren't asked to download it. This zip's main/ has the keys of
five packs:

    mp_zhires_stock.pakkey       RtCW's own textures, sharper
    mp_zhires_hud.pakkey         RtCW's HUD and menu images, sharper
    mp_zhires_crosshairs.pakkey  RtCW's crosshairs, sharper
    mp_zhires_custom.pakkey      the textures of 22 custom maps, sharper
    mp_zhdsound.pakkey           RtCW's own sounds with clearer treble. Each
                                 keeps its length and loudness, but
                                 footsteps and reloads stand out a little
                                 more next to dull noise.

Delete a key file to not allow its pack on your server. For the textures of
custom maps, keep the key file in the same main/ folder as the maps' pk3
files: a map in osp/ goes before everything in main/, the packs too, and the
home folder's main/ goes before the installed one.

The server runs at sv_fps 40 by default, and wolfosp-server.cfg sets 40 too:
for another value, change that line (README.md, "Running a server above
sv_fps 20").

With OSP 0.9.8 only players with the official WolfOSP 1.0.6 or newer can
join, with OSP 0.9.3 to 0.9.7 those with any WolfOSP: OSP turns others away,
and tells them where to get WolfOSP. With an older OSP, or RtCW's own game,
players on RtCW 1.41 and iortcw can join too. iortcw 1.51 itself refuses to
run client modules that aren't on its own list, which has OSP 0.83's and
0.9's but not 0.9.1's, so on a 0.9.1 server its players are kicked ("Unpure
client detected"); WolfOSP plays there.

A Linux server runs well in screen or tmux, or as a systemd service (as the
user the game files belong to, never as root):

    [Unit]
    Description=WolfOSP server
    After=network-online.target
    Wants=network-online.target

    [Service]
    User=wolf
    WorkingDirectory=/home/wolf/wolfosp
    ExecStart=/home/wolf/wolfosp/wolfosp-server.sh
    Restart=on-failure
    SuccessExitStatus=1

    [Install]
    WantedBy=multi-user.target

(The server ends with 1 when it is told to, by systemctl stop or kill, and
with 2 or 3 after a crash or an error, when systemd starts it again.)

Demos recorded by the server

The server can record every round by itself. Both kinds are off by default
and have a line in osp/wolfosp-server.cfg:

    sv_autoRecordMatch 1     the whole round in one demo, with every player
    sv_autoRecordDemo 1      a demo of each player, as they saw it

svrecord and svstoprecord (with a player, a client number or all) start and
stop the second kind at any time. The players are told in the chat what is
recorded. Voice chat is in none of them, and neither are team chat and
private messages (with sv_demoTeamChat 1 the players' demos have those that
the player got).

The files are in the server's home folder, in a folder for its port, with
OSP osp/svdemos/27960/; to play one, copy it to a game's osp/demos/ folder.
They are deleted after 7 days (sv_demoKeepDays), and the oldest first when
the folder gets to 5 GB (sv_demoMaxMB). A round of 10 minutes with 12 players
takes about 4 MB as a whole and 60 MB for the demos of all players. The
server can send them to a stats site that takes demos (5.3). The source's
README.md has the rest.

Several servers on one machine

They can run from one folder. Start each with a net_port of its own or, on a
machine with several addresses, with a net_ip. Each keeps files of its own,
with its port in their names. For a server on port 27961 they are, in the
server's home folder (~/.WolfOSP or Documents\WolfOSP):

    osp/wolfconfig_server_27961.cfg    saved settings: those the engine keeps
                                       (sv_hostname and others) or that were
                                       set with seta, and RtCW's bans (addip)
    osp/serverbans_27961.dat           bans (banaddr); if sv_banFile has
                                       another name, that file as it is
    osp/osp_stopwatch_pub_27961.log    OSP's log: g_log's name and the port
    osp/rtcwconsole_27961.log          the console's log (logfile 1 or 2)
    osp/WolfOSP_server_27961.pid       its process id, while it runs
    osp/svdemos/27961/                 the demos it records
    ospstats/27961/                    its round stats and API key (5.6)

With a net_ip, and always with IPv6 only (net_enabled 2 on the command line),
the address is in the name, too: serverbans_203.0.113.5_27960.dat. Otherwise
the server on port 27960 has the names without a port (serverbans.dat), but
for the two folders.

Up to 1.0.4 all servers of a folder had the old names, so one's bans and
settings undid the other's. The first time a server on another port starts,
it takes over the bans and saved settings from the old files, and says so. It
leaves those files as they are and writes only its own from then on. (Without
a file of its own, or with an empty one, it does so again: to clear its bans
use flushbans, don't delete the file.) Its logs begin anew under the new
names: change programs that read them.

Servers still run the same configs, which set the name, the passwords and the
like after the command line has. So give the second one copies of its own,
here in WolfOSP's folder on Linux (on Windows, copy wolfosp-server.bat and the
configs the same way):

    mkdir -p ~/.WolfOSP/osp
    cp wolfosp-server.sh wolfosp-server2.sh
    cp osp/wolfosp-server.cfg ~/.WolfOSP/osp/wolfosp-server2.cfg
    cp osp/stopwatch-pub-server.cfg ~/.WolfOSP/osp/my-server2.cfg
    sed -i 's/27960/27961/; s/server.cfg$/server2.cfg/' wolfosp-server2.sh
    cd ~/.WolfOSP/osp
    sed -i 's/^exec .*/exec my-server2.cfg/' wolfosp-server2.cfg

The two sed lines put the port and the config into the script, and
my-server2.cfg into that config's last line. Set the second server's name and
passwords in my-server2.cfg, and start it with wolfosp-server2.sh.

Good to know:

  - If the port is taken, the server takes the next free one and says so, in
    yellow. It then shares its bans, saved settings and console log with any
    server here that asks for the same port: give each a net_port of its own.
  - Servers in containers with one home folder and the same port share all
    these files: give each a home folder or a port of its own.
  - For one ban list on purpose, give sv_banFile the same other name on each
    server (a file in the game folder, without ..). A server reads the file
    when it starts and at rehashbans, and writes its whole list at each
    change: so change it on one server only, then run rehashbans on the
    others.
  - The game's list of servers on the local network asks ports 27960 to
    27963 only, and the question may not reach a server with a net_ip.
    Players can join those with /connect or from the internet list.
  - Servers know nothing of each other's rounds: one may send demos to a
    stats site while a round is played on another, each with up to
    sv_ospStatsDemoSpeed.


5. Round stats for rtcwPro's stats site
---------------------------------------

The server can send each OSP round's stats to rtcwPro's stats site, as
rtcwPro's stats files, with each player under their OSP id (5.5). It is
built into the server: no other tool is needed.

It reads OSP's log lines as the game writes them; it doesn't read the log
file, so a log rotated or replaced while the server runs loses nothing.
The server never waits for the stats site: files are sent in the
background, one a second at most, as rounds end.

5.1 What is sent

For each round played to the end (not warmup, not a round cut short by a map
change or restart): the server's name, address and country, the map, the
round's times, the winner; for each player with a player id (5.5) their
kills, deaths, damage, accuracy, revives, objectives and the rest of OSP's
stats, per weapon too; and the round's events (kills, revives, dynamite,
objectives, players leaving). In stopwatch, the second round's file holds
both rounds, as on rtcwPro servers; a second round is sent only when the
server saw its first round (so don't turn sv_ospStats or g_log off during a
stopwatch match).

OSP doesn't record some things rtcwPro servers send, so they are left out:
where players stood and looked when killed, class changes, flags and
documents, poison kills.

5.2 What you need

  - An API key for rtcwPro's stats site. Ask rtcwPro's maintainers: the
    rounds go into their database, so it's their call. Tell them the exact
    server name you'll use (sv_ospStatsServerName) and ask them to add the
    server: the site keeps servers by name. Each server needs a key of its
    own, also when several run on one machine. Without a key the rounds are
    saved and wait in the server's data folder (5.6).
  - Linux: the 32-bit libcurl (2.). Without it the server says so, and keeps
    its rounds until it can send them. Windows: nothing (it is built in).
  - sv_pure 1, so players run OSP's client from the server, which gives
    them a player id. (OSP's log, g_log, is needed too: OSP's sample configs
    set it, and the server calls it osp_stats.log if it has no name.)

5.3 Settings

sv_ospStats turns round stats on (1) and off (0). OSP's sample comp config
sets it to 1, and its pub config to 0. wolfosp-server.cfg's last line runs
one of them, which sets it last: set it in that OSP config, not in
wolfosp-server.cfg. For a match server, run stopwatch-comp-server.cfg; a
public server with an API key (5.4) sets 1 in stopwatch-pub-server.cfg. OSP's
comp and pub settings leave it alone, so a vote or a referee doesn't change
it (OSP 0.9.6's set it in stopwatch: comp 1, pub 0).

Turned on during a match, it saves rounds from the next match on; turned off
during a round, it throws that round's stats away.

The other settings are in osp/wolfosp-server.cfg, commented out. Set them
there, before the first map loads:

    sv_ospStats              1 to save and send rounds (default 0; in OSP's
                             sample config, above)
    sv_ospStatsServerName    the server's name on the site; keep it the same
                             ("" uses sv_hostname)
    sv_ospStatsServerIp      ip:port players connect to (optional)
    sv_ospStatsCountry       two-letter country code (optional)
    sv_ospStatsGametypes     game types to send (default "5,6,7": 5 objective,
                             6 stopwatch, 7 checkpoint)
    sv_ospStatsMinPlayers    least players with an id for a round to be sent
                             (default 6; the site keeps no round under 5)
    sv_ospStatsMinRoundSecs  shorter rounds are not sent (default 60)
    sv_ospStatsDir           the folder that holds the server's data folder
                             (5.6; default "ospstats", in the home folder:
                             ~/.WolfOSP/ospstats or
                             Documents\WolfOSP\ospstats);
                             a full path, or a path in the home folder
    sv_ospStatsKeyFile       the API key's file (default "api_key.txt", in the
                             server's data folder); a full path, or a path in
                             it
    sv_ospStatsSend          0 to save rounds and send none (they wait in the
                             outbox and go once it is 1, without their demos)
    sv_ospStatsRetryMinutes  how long to wait after the site didn't take a
                             file (default 10)
    sv_ospStatsKeepSentDays  how long to keep copies of sent rounds (default
                             30; 0 keeps them)
    sv_ospStatsTimeout       seconds a request may take (default 30); for a
                             demo, how long its sending may stand still (at
                             least 120: the site checks it before it answers)
    sv_ospStatsSendMatchDemo
                             1 to send the demo of the whole round, too (4.;
                             default 0), to a site that takes demos:
                             rtcwPro's doesn't. A demo over 64 MB isn't
                             sent, of either kind: a player's gets there
                             after about 45 minutes with 12 players at
                             sv_fps 125, the round's after more than two
                             hours. Only match servers (3 or 6 a team) may
                             send demos to wolfosp.com: a public server's key
                             sends none
    sv_ospStatsSendPlayerDemos
                             1 to send the demos of the players (default 0)
    sv_ospStatsDemoSpeed     the most that sending demos takes, in KB a second
                             (default 500; 0: no limit)
    sv_ospStatsUrl           the site's address, filled in. Set it only to
                             test or for another site, in quotes: https://, or
                             http:// to this machine only

The server reads them at every map start, so a change takes effect at the
next map or map_restart. sv_ospStatsDir, sv_ospStatsKeyFile and
sv_ospStatsUrl are fixed when the server loads its first map, so no one
who changes cvars later (by rcon, say) can send the key elsewhere: change
them in the config, and start the server again. Set them with set, not
seta: one set with seta is kept in the server's saved settings
(wolfconfig_server.cfg or, on port 27961, wolfconfig_server_27961.cfg)
and would be used at every start, whoever set it, so the server then
saves no rounds until its seta line is taken out of that file. An
invalid setting is said in the console, and rounds are then not saved
until it is fixed.

5.4 The API key

Put the key, and nothing else, in the key file: api_key.txt in the
server's data folder (5.6), so ~/.WolfOSP/ospstats/27960/api_key.txt or
Documents\WolfOSP\ospstats\27960\api_key.txt for a server on port 27960
(make the folder if the server hasn't yet). It is never a cvar, so rcon and
the game can't read it, and the server never prints it (an answer from the
site that holds it has it replaced by ***). The file is read each time a
file is sent: a new key takes effect without a restart. On Linux keep the
file readable by the server's user only:

    chmod 600 ~/.WolfOSP/ospstats/27960/api_key.txt

Don't put the data folder or the key file in a game folder (main, osp or
another mod's). Players can't download them from WolfOSP (4.), but the
console's exec (rcon's too) can read a file there, and a game folder tends
to get copied, shared, or handed out by a web server for fast downloads
(sv_dlURL). So the server sends no round with a key file kept in a game
folder (it says so; move the file and start the server again), warns
about a data folder in one, and refuses a game_restart into a folder
that holds either, its own or another server's (as "game_restart
ospstats" would with the defaults), or that has no game in it: no pk3
and no game module. Nor should another mod's folder hold a key.

5.5 Player ids

The site keeps each player's stats under a player id: their OSP id. OSP's
client (from 0.9.3 on) makes a random key the first time it loads a map and
keeps it in osp/ospkey.dat; the server logs only a hash of it (the public
id, 32 hex digits starting with 05900590), and that is what is sent.

The cl_guid is not used: WolfOSP makes it from the CD key (as PunkBuster
does), so players who share a key send the same one, and their rounds would
add up under one id. So OSP rounds don't join the rounds a player has on
the site under their cl_guid (from rtcwPro servers).

Limits: ids can be faked by someone who edits their files or their client
(they are good for stats, not for bans); a player who deletes
osp/ospkey.dat or moves to another computer gets a new OSP id, and one
whose osp folder can't be written to gets a new one each time the game
starts; two players with the same OSP id at the same time are both left
out that round; players without an OSP id (old OSP clients, bots) are left
out of the file. OSP adds up a player's numbers over the rounds it doesn't
reset them in between; the server takes off what the player had at the end
of the round before, and leaves out a player whose numbers also hold a
round it didn't see.

5.6 The data folder

Each server has a data folder of its own in sv_ospStatsDir, named after its
port: ospstats/27960. One that has an address of its own (net_ip) has that in
the name too: ospstats/203.0.113.5_27960. ospstats_check says which it is,
and so does the console as the first map loads, when round stats are on.
(With IPv6 only, net_enabled 2, the address is always in it, with - for each
colon: ospstats/0--_27960 for any address.) In it are:

    api_key.txt    the API key (5.4)
    outbox/        rounds waiting to be sent, and files set aside (below)
    sent/          sent rounds, kept sv_ospStatsKeepSentDays from when sent
    state.json     when to send again, after the site asked to wait or didn't
                   answer, and how often a file got an answer that wasn't
                   the site's (below)
    demos/         for a site that takes demos: which ones are still to go
    ospstats.lock  held by the server that sends from the folder
    replay/        ospstats_replay's files (5.7), never sent

When the site doesn't answer, answers with an error that isn't about the
file (a server error, HTTP 5xx; the key refused, HTTP 403; a wrong address;
a redirect) or says it couldn't store the file ("FAILED ..."), nothing is
sent for sv_ospStatsRetryMinutes; when it answers "too many requests" (HTTP
429), nothing for as long as it asks (30 s to an hour). An error about the
file itself (HTTP 400, 413, 422) holds back only that file, for
sv_ospStatsRetryMinutes; one too large for the site (HTTP 413) is set aside
(below), if it went as more than 1 MiB (the site's limit; a proxy with a
lower one isn't the file's fault, so a smaller file is only held back).
A file that can't be opened just then (another program has it open) is
held back as long.
Rounds that end meanwhile wait in outbox/. The waits and each file's count
of answers that weren't the site's are kept in state.json, so a restart
keeps them too (no wait longer than an hour, or sv_ospStatsRetryMinutes if
longer, in case the clock was wrong when it was set).

Files set aside, in outbox/, not sent again:

    NAME.rejected  the site put the file aside as malformed ("UPLOADED
                   intake_dlq/...")
    NAME.toolarge  too large for the site (HTTP 413), and sent as more than
                   1 MiB
    NAME.bad       not a round's stats, or damaged
    NAME.unknown   three answers that weren't the site's (a proxy's or a
                   network's login page, a wrong address): the site may have
                   stored it, and sending it on would store it again each time

To send one again, rename it back to NAME (ending in .json).

With several servers on one machine (4.), each has its folder, with its own
key in it, and sends its own rounds:

    ./wolfosp-server.sh +set net_port 27960      ospstats/27960/api_key.txt
    ./wolfosp-server.sh +set net_port 27961      ospstats/27961/api_key.txt

On a machine with two addresses, two servers can have the same port, each
with a net_ip:

    ./wolfosp-server.sh +set net_ip 203.0.113.5
                                     ospstats/203.0.113.5_27960/api_key.txt
    ./wolfosp-server.sh +set net_ip 203.0.113.6
                                     ospstats/203.0.113.6_27960/api_key.txt

The other settings are each server's own too, such as the site
(sv_ospStatsUrl) and how fast demos go there (sv_ospStatsDemoSpeed): two
servers that send at once take twice that.

Up to 1.0.4 all was in ospstats (sv_ospStatsDir) itself, for all servers. The
server takes nothing from there, as it can't know whose it is, and says in
the console what it found: a key there isn't used, and rounds that wait there
aren't sent. Its new rounds wait in its own folder until that has a key. So
after the upgrade, with the server off (27960 is its port, or its address and
port, as above):

    cd ~/.WolfOSP/ospstats
    mkdir -p 27960/outbox 27960/sent
    mv api_key.txt state.json 27960/
    mv outbox/* 27960/outbox/
    mv sent/* 27960/sent/

(mv says so when there is no such file: that's fine.) The waiting rounds
then go to the site once. If several servers used the folder, all of it goes
to the one whose key it is, as the site had their rounds with that key, too;
each of the others needs a key of its own (5.2).

The same when a server gets another port or address: what is in the old
folder stays there, and isn't sent until a server has that port again. With
the server off, rename the folder, ospstats/27960 to ospstats/27970. If there
is an ospstats/27970 already, as the server has run on that port, move the
files into it instead: api_key.txt and state.json, and those in outbox, sent
and demos into its folders of the same names.

A state.json that can't be read is moved aside, as state.json.damaged, and
started anew (the waits): a server shouldn't stop saving rounds over its
bookkeeping. The game never waits for the disk: a round's stats file is put
through to it right after it was saved, state.json in the system's own time, so
a crash of the machine may leave state.json damaged or missing.

5.7 Commands

    ospstats_check
        What the server does with its rounds: the data folder and whether
        this server sends from it, the site, whether a key is there (its
        length only), the settings, libcurl, and how many files wait (and
        until when) or were set aside.

    ospstats_replay <log file>
        Reads a finished log in the osp folder as the server would have, and
        saves its rounds in the data folder's replay/outbox, never sent: to
        see what a log would give, or what the console says about its
        rounds. Given g_log's name, it reads this server's own log, the one
        with the port in its name (4.). It changes nothing of the server's
        own.

The console says, for each round, whether it was saved (and with how many
players), or why not; and for each file, whether it was sent.

5.8 Troubleshooting

"no API key in ...: rounds are kept in ... and not sent"
    Put the key in that file (5.4). The rounds go once it is there.

"the stats site refused the API key (HTTP 403)"
    The key is wrong or was withdrawn. Fix the file; the waiting rounds go
    when the wait ends (sv_ospStatsRetryMinutes at most).

"libcurl.so.4 cannot be loaded: install libcurl (the 32-bit one, ...)"
    Linux: install the 32-bit libcurl (2.), then start the server again.

"could not reach ... (SSL certificate problem ...)"
    The machine's certificates are missing or out of date (Linux: the
    ca-certificates package), or something between the server and the site
    answers for it. Windows: the server may need to reach the certificate
    authorities' revocation lists (outgoing HTTP, port 80).

"the API key and 3 round(s) waiting to be sent in ... are not used ..."
    They are from before 1.0.5. Move them into the server's folder (5.6).

"this server asked for port 27960 and got 27961 ..."
    Another program had the port. The round stats go by the port the server
    has, so give it a free one (+set net_port) on its command line (4.).
    Rounds it saved meanwhile wait in ospstats/27961 (5.6).

"the server has another address or port now ..."
    The network was started again with another net_port or net_ip. The round
    stats stay in the folder they were in until the server starts again
    (5.6).

"another server sends from the data folder ..."
    Another server holds the folder's lock (5.6): one with the same folder
    and the same port, so in a container of its own, for example. This
    server saves its rounds there and leaves the sending to it, with its
    key. Give each server another port, or another folder.

"... not sent: N players with a player id (sv_ospStatsMinPlayers ...)"
    Too few players with an id. Lower sv_ospStatsMinPlayers only if the site
    keeps such rounds (rtcwPro's doesn't below 5).

"N player(s) without a player id left out"
    Bots, or players on an OSP client older than 0.9.3, which sends no OSP
    key: with sv_pure 1 players need the server's own OSP client.

"... the second round of a stopwatch match whose first round was not seen"
(or "... wasn't sent")
    The server started, or sv_ospStats was turned on, during the match, or
    the first round wasn't saved (see its line before). The second round's
    file would hold both rounds, so it isn't sent alone.

"N player(s) left out: their OSP stats also hold a round not seen ..."
    See 5.5.

"... put the file aside as malformed ..."
    The site couldn't read the file (5.6). Please report it, with the file,
    at https://github.com/IlJuniorlI/WolfOSP/issues.

"no round stats on this map: g_log (OSP's log file) is not set"
    sv_ospStats was turned on as the map started (OSP 0.9.6's comp settings
    do), too late for its log. The next map start gives g_log a name. Set
    g_log in the config to have the stats from the first map on.

"a new sv_ospStats... takes effect when the server starts again"
    See 5.3.


6. Building
-----------

See the source's README.md and HOWTO-Build.txt: make builds Linux i386,
./cross-make-mingw.sh win32 (from Linux, with MinGW). OSP's client pk3 is
signed for WolfOSP with MP/misc/osp/wolfosp-sign.py and the WolfOSP
signing key, which only WolfOSP's maintainers hold. A release is made
with MP/misc/osp/make-release.sh from an OSP release zip; it makes the
Windows installer too (MP/misc/osp/installer, with NSIS 3's makensis).
MP/wolfosp-version.mk holds the version and date, and lists what to
change for a new version.
