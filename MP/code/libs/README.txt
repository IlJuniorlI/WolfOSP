Prebuilt libraries
==================

WolfOSP ships for Linux i386 and win32 (OSP's modules are 32-bit), so only
win32/ and linux32/ are kept current; win64/, linux64/ and macosx/ hold
what iortcw had. Each library below was built from its release source with
Debian 11's toolchain (GCC 10.2, MinGW-w64 8.0 with GCC 10.2 and the win32
thread model, binutils 2.35), on 2026-12-12. Their licences are in the
matching source or header folder of code/.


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
Installing), which needs only the SDL functions of 2.0.14 the engine calls.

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
