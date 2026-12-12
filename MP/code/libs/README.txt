Prebuilt libraries
==================

WolfOSP ships for Linux i386 and win32 (OSP's modules are 32-bit), so only
win32/ and linux32/ are kept current; win64/, linux64/ and macosx/ hold
what iortcw had. Each library below was built from its release source with
Debian 11's toolchain (GCC 10.2, MinGW-w64 8.0 with GCC 10.2 and the win32
thread model, binutils 2.35), on 2026-12-12, except OpenAL32.dll (its
section says why and with what). The libraries' licences are in the
matching source or header folder of code/; the release zips carry them in
licences/, with misc/osp/licences-README.txt, which must name each
library's version (make-release.sh checks). WolfOSP's Windows programs
and DLLs, SDL2.dll and OpenAL32.dll among them, also carry some of the
MinGW-w64 runtime, whose notices are in win32/COPYING.MinGW-w64-runtime.txt
(the same text for its 8.0 and 10.0), and the Windows zip carries them too.


win32/libcurl.a: curl 8.24.0, static, Schannel
----------------------------------------------
Source: https://curl.se/download/curl-8.24.0.tar.gz
  sha256 879678355aba249bff88332d297dae28c606dbd435720faa52d166c2abf15ef4
  (signed by Daniel Stenberg, key 27EDEAF22F3ABCEB50DB9A125CC908FDB71E12C2)
Headers: code/curl-8.24.0/include (licences: code/curl-8.24.0/COPYING, and
COPYING-inet.txt for lib/curlx/inet_pton.c and inet_ntop.c)

Only the protocols the engine allows (CURLOPT_PROTOCOLS in cl_curl.c and
sv_ospcurl.c): HTTP, HTTPS, FTP, FTPS. No zlib, IDN, HTTP/2 or SSH. Curl
needs Windows Vista or newer.

  configure --host=i686-w64-mingw32 --disable-shared --enable-static \
    --with-schannel --without-libpsl --without-zlib --without-brotli \
    --without-zstd --without-libidn2 --without-winidn --without-nghttp2 \
    --without-libssh2 --without-librtmp --disable-dict --disable-file \
    --disable-gopher --disable-imap --disable-ldap --disable-ldaps \
    --disable-mqtt --disable-pop3 --disable-rtsp --disable-smb --disable-smtp \
    --disable-telnet --disable-tftp --disable-ipfs --disable-websockets \
    --disable-docs --disable-manual --disable-dependency-tracking \
    CPPFLAGS=-D_WIN32_WINNT=0x0600 CFLAGS=-O2
  make -C lib        (lib/.libs/libcurl.a)

It links with -lsecur32 -lbcrypt -lcrypt32 -lws2_32 -liphlpapi (the
Makefile's CURL_WIN32_LIBS and LIBS).


win32/SDL2.dll, libSDL2.dll.a, libSDL2main.a: SDL 2.32.10
---------------------------------------------------------
Source: https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz
  sha256 5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165
  (signed by Sam Lantinga, key 1528635D8053A57F77D1E08630A59377A7763BE6)
Headers: code/SDL2/include (licences: code/SDL2/LICENSE.txt, and
LICENSE-yuv2rgb.txt for src/video/yuv2rgb)

  configure --host=i686-w64-mingw32 CFLAGS=-O2
  make       (build/.libs/SDL2.dll, libSDL2.dll.a, libSDL2main.a)
  i686-w64-mingw32-strip --strip-unneeded SDL2.dll
  i686-w64-mingw32-strip -g libSDL2main.a

Audio: WASAPI, DirectSound, winmm (and disk, dummy). Video: OpenGL,
OpenGL ES, Vulkan, Direct3D 9 and 11. It needs only Windows' own DLLs
(the same ones SDL's own 2.0.18 build needed).


linux32/libSDL2-2.0.so.0.3200.10, libSDL2main.a: SDL 2.32.10
------------------------------------------------------------
The same source. The client links it (soname libSDL2-2.0.so.0) but the
Linux package doesn't ship it: players use their system's SDL2 (README:
Installing). The engine calls only SDL functions that 2.0.14 already has.

Built with gcc -m32 and the headers of Debian 11's i386 packages
libasound2-dev, libpulse-dev, libx11-dev, libxext-dev, libxcursor-dev,
libxi-dev, libxfixes-dev, libxrandr-dev, libxss-dev, libxkbcommon-dev,
libdbus-1-dev, libudev-dev, libgl-dev, libglx-dev, libegl-dev, libgles-dev
(unpacked with dpkg -x into SYSROOT; SDL loads those libraries at run
time):

  PKG_CONFIG_LIBDIR=SYSROOT/usr/lib/i386-linux-gnu/pkgconfig:SYSROOT/usr/share/pkgconfig \
  PKG_CONFIG_SYSROOT_DIR=SYSROOT \
  configure --host=i686-pc-linux-gnu --build=x86_64-pc-linux-gnu \
    CC="gcc -m32" CFLAGS=-O2 CPPFLAGS=-ISYSROOT/usr/include \
    LDFLAGS="-LSYSROOT/usr/lib/i386-linux-gnu -L/usr/lib/i386-linux-gnu" \
    --x-includes=SYSROOT/usr/include --x-libraries=SYSROOT/usr/lib/i386-linux-gnu \
    --disable-video-wayland --disable-video-kmsdrm --disable-pipewire \
    --disable-jack --disable-sndio --disable-esd --disable-arts --disable-nas \
    --disable-fusionsound --disable-libsamplerate --disable-video-rpi
  make       (build/.libs/libSDL2-2.0.so.0.3200.10, libSDL2main.a)
  strip --strip-unneeded libSDL2-2.0.so.0.3200.10; strip -g libSDL2main.a

Audio: ALSA, PulseAudio (PipeWire's too), OSS. Video: X11 (with Xcursor,
XInput2, Xfixes, XRandR, XScreenSaver, XShape), OpenGL (GLX and EGL),
OpenGL ES, Vulkan. glibc 2.29, as the engine.


win32/OpenAL32.dll: OpenAL Soft 1.24.3
--------------------------------------
Source: https://openal-soft.org/openal-releases/openal-soft-1.24.3.tar.bz2
  sha256 cb5e6197a1c0da0edcf2a81024953cc8fa8545c3b9474e48c852af709d587892
  (the same file as the GitHub release's; the project doesn't sign them)
Headers: code/AL (licences: code/AL/COPYING, the LGPL 2 of the library;
BSD-3Clause and LICENSE-pffft for parts of it; COPYING-winpthreads.txt for
the winpthreads linked in)

Not 1.25.x: from 1.25.0 OpenAL Soft needs C++20 (std::bit_cast,
<source_location>), which GCC 10 doesn't have. 1.24.3 needs C++17 and
std::thread, so it was built with Debian 11's other MinGW GCC 10.2, the
one with the posix thread model (gcc-mingw-w64-i686-posix and
g++-mingw-w64-i686-posix 10.2.1-6+24.2), over Debian 12's MinGW-w64 10.0
headers and libraries (mingw-w64-i686-dev 10.0.0-3: 8.0 lacks
IAudioClient3 and the spatial audio interfaces of the WASAPI backend), and
Debian 11's backported CMake 3.25.1 (3.18 doesn't know C_STANDARD 17). The
packages were checked against Debian's signed indexes and unpacked with
dpkg -x over a copy of the toolchain above (TC). The C++ runtime, libgcc
and winpthreads are linked in statically.

  toolchain.cmake:
    set(CMAKE_SYSTEM_NAME Windows)
    set(CMAKE_SYSTEM_PROCESSOR i686)
    set(CMAKE_C_COMPILER TC/bin/i686-w64-mingw32-gcc)     (the posix ones)
    set(CMAKE_CXX_COMPILER TC/bin/i686-w64-mingw32-g++)
    set(CMAKE_RC_COMPILER TC/bin/i686-w64-mingw32-windres)
    set(CMAKE_FIND_ROOT_PATH TC/usr/i686-w64-mingw32)
    set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
    set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
    set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)

  cmake -DCMAKE_TOOLCHAIN_FILE=toolchain.cmake \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS=-faligned-new=8 \
    -DALSOFT_UTILS=OFF -DALSOFT_EXAMPLES=OFF -DALSOFT_TESTS=OFF \
    -DALSOFT_UPDATE_BUILD_VERSION=OFF -DALSOFT_STATIC_LIBGCC=ON \
    -DALSOFT_STATIC_STDCXX=ON -DALSOFT_STATIC_WINPTHREAD=ON \
    -DALSOFT_REQUIRE_WINMM=ON -DALSOFT_REQUIRE_DSOUND=ON \
    -DALSOFT_REQUIRE_WASAPI=ON -DALSOFT_BACKEND_PIPEWIRE=OFF \
    -DALSOFT_BACKEND_PULSEAUDIO=OFF -DALSOFT_BACKEND_JACK=OFF \
    -DALSOFT_BACKEND_PORTAUDIO=OFF -DALSOFT_BACKEND_SDL2=OFF \
    -DALSOFT_BACKEND_SDL3=OFF openal-soft-1.24.3
  make       (OpenAL32.dll)
  i686-w64-mingw32-strip OpenAL32.dll

-faligned-new=8 is 1.25.0's fix for 32-bit MinGW, whose operator new only
gives 8-byte alignment while GCC assumes 16 (1.24.3 covers only some of the
structs that need it). Backends: WASAPI, DirectSound, WinMM (and wave file,
null); SSE up to SSE4.1, chosen at run time, SSE2 code throughout; the
default HRTF built in. It needs Windows Vista or newer: besides the DLLs
1.21.1 needed (kernel32, user32, shell32, ole32, winmm, msvcrt) it uses
avrt.dll.
