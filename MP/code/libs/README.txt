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
