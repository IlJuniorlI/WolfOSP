The libraries in WolfOSP, and their licences
============================================

WolfOSP is under the GNU General Public License version 3 (COPYING.txt,
next to the game). Its programs are built with the libraries and code
below, whose licences ask a package of programs to carry their notices:
they are in this folder. WolfOSP's source is at
https://github.com/IlJuniorlI/WolfOSP: it has the source of the libraries
both packages build in, and for the prebuilt ones of the Windows package
their headers, licences and how they were built (MP/code/libs/README.txt).


In both packages
----------------

zlib 1.4, with its minizip (in the game and the server, for pk3 files):
zlib.txt

libjpeg-turbo 3.2.1 (in the renderers, for jpg textures and screenshots):
libjpeg-turbo.txt. Its SIMD code is under the zlib License, which asks for
no notice with programs.
    This software is based in part on the work of the Independent JPEG
    Group.

libogg 1.3.6, libvorbis 1.3.7, opus 1.6.1 and opusfile 0.12 (in the game,
for ogg and opus sounds and voice chat): libogg.txt, libvorbis.txt,
opus.txt, opusfile.txt

FreeType 2.15.0 (in the renderers, for fonts): freetype.txt, the FreeType
Project License (FreeType may be used under the GNU GPL instead), and
freetype-bdf.txt and freetype-pcf.txt for its BDF and PCF drivers (the
first also for its fthash.c).
    Portions of this software are copyright (C) 2026 The FreeType
    Project (https://freetype.org). All rights reserved. This software is
    based in part on the work of the FreeType Team.

The Intel/DVI ADPCM coder and decoder (built into the game, from iortcw,
whose sound code no longer uses it), copyright 1992 Stichting Mathematisch
Centrum, Amsterdam: snd-adpcm.txt

An MD5 derived from the RSA Data Security, Inc. MD5 Message Digest
Algorithm (in the game, which makes its cl_guid with it): rsa-md5.txt

The bc7enc and rgbcx encoders of bc7enc_rdo, commit b9438627 (in the
game, which compresses textures with them): bc7enc_rdo.txt, the MIT
licence (they may be used as public domain instead). Its words on
bc7e.ispc and LodePNG are about files WolfOSP doesn't have.

The Vulkan headers of Vulkan-Headers 1.3.236, copyright 2014-2022 The
Khronos Group Inc. (in the Vulkan renderer, renderer_mp_vulkan):
vulkan-headers.txt, the Apache License version 2.0


In the Windows package only
---------------------------

SDL 2.32.10 (SDL2.dll): sdl.txt, and sdl-yuv2rgb.txt for its YUV
conversion. Its hidapi is used under hidapi's original licence, which
asks nothing of a program.

OpenAL Soft 1.24.3 (OpenAL32.dll): openal-soft.txt, the GNU Library
General Public License version 2; parts of it are under the terms in
openal-soft-bsd.txt and openal-soft-pffft.txt, and the winpthreads
library linked into it under those in openal-soft-winpthreads.txt.
OpenAL32.dll was built, unchanged, from OpenAL Soft's release source
    https://openal-soft.org/openal-releases/openal-soft-1.24.3.tar.bz2
    sha256 cb5e6197a1c0da0edcf2a81024953cc8fa8545c3b9474e48c852af709d587892
in the way MP/code/libs/README.txt in WolfOSP's source describes. WolfOSP's
release page on GitHub has that source too, beside the zips. Another
OpenAL32.dll (another version of OpenAL Soft, say) can take its place.

curl 8.24.0 (in the game, for downloads, and in the server, for OSP's
stats uploads): curl.txt, and curl-inet.txt for its inet_pton.c and
inet_ntop.c.

The MinGW-w64 runtime (in WolfOSP's programs and DLLs of the Windows
package, which are built with MinGW-w64; OSP's osp/qagame_mp_x86.dll is
OSP's own): mingw-w64-runtime.txt


The Windows installer
---------------------

WolfOSP-<version>-win32-setup.exe installs the files of the Windows
package, this folder with them. It is made with NSIS 3
(https://nsis.sourceforge.io), whose code in it is under the zlib/libpng
licence, but for its LZMA decompressor, under the Common Public License
1.0 with NSIS's exception for the programs it is built into; the source
of both is at that address. Its helper (wolfosp-setup-helper.exe, run
from the installer's temporary folder and not installed) is WolfOSP's
own, under the GNU GPL, built with zlib and the MinGW-w64 runtime:
zlib.txt, mingw-w64-runtime.txt.
