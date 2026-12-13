libjpeg-turbo 3.2.1 in WolfOSP
==============================

This folder holds part of libjpeg-turbo 3.2.1, from its release source:

    https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/3.2.1/libjpeg-turbo-3.2.1.tar.gz
    sha256 c27ad72a68da151177929aa969ae773a2da5ac2af9ce946079314fdac8cece7f

None of the files taken from it are changed. WolfOSP's Makefile builds the
library from plain C, without SIMD, for the renderers' JPEG loader and
JPEG screenshots (tr_image_jpg.c).

Added (not in the release source): src/jconfig.h and src/jversion.h, as
libjpeg-turbo's CMake makes them from jconfig.h.in and jversion.h.in for
this build, and src/jconfigint.h, written for GCC and Clang on the
Makefile's targets (its own note says how it differs from what CMake
makes for one compiler and target).

Kept, and nothing else: LICENSE.md and README.ijg, which hold the terms
the library is under, and the library's own .c and .h files in src/ and
src/wrapper/: those the Makefile builds and those they include.

Left out is all the rest, among it: simd/; TurboJPEG (turbojpeg*.c and
.h, tj*.c, jdatadst-tj.c and jdatasrc-tj.c); the programs (cjpeg, djpeg,
jpegtran, rdjpgcom, wrjpgcom) and their files (the rd*/wr* image readers
and writers, also those in src/wrapper/, with its template.c; cdjpeg,
transupp, spng/ and md5/); example.c and the test programs; the *.in
templates, jconfig.txt and libjpeg.map.in; the CMake files; and the
docs, fuzz/, jna/, release/, sharedlib/, test/, testimages/ and win/
folders.
