libjpeg-turbo 3.2.1 in WolfOSP
==============================

This folder holds part of libjpeg-turbo 3.2.1, from its release source:

    https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/3.2.1/libjpeg-turbo-3.2.1.tar.gz
    sha256 c27ad72a68da151177929aa969ae773a2da5ac2af9ce946079314fdac8cece7f

None of the files taken from it are changed. WolfOSP's Makefile builds the
library for the renderers' JPEG loader and JPEG screenshots
(tr_image_jpg.c): from plain C, and on 32-bit x86 Linux and Windows also
with its SIMD code (simd/, MMX, SSE2 and AVX2, picked at run time),
assembled with NASM (USE_JPEG_SIMD=0 builds without it).

Added (not in the release source): src/jconfig.h and src/jversion.h, as
libjpeg-turbo's CMake makes them from jconfig.h.in and jversion.h.in for
this build, and src/jconfigint.h, written for GCC and Clang on the
Makefile's targets (its own note says how it differs from what CMake
makes for one compiler and target). jconfig.h and jconfigint.h turn
WITH_SIMD on, and set SIMD_ARCHITECTURE to I386, when the Makefile
defines WOLFOSP_JPEG_SIMD.

Kept, and nothing else: LICENSE.md and README.ijg, which hold the terms
the library is under (the SIMD code is under the zlib License, as
LICENSE.md says), the library's own .c and .h files in src/ and
src/wrapper/, and from simd/ jsimd.c with the headers it includes, i386/
(all of it: the .asm files the Makefile assembles and the *ext*.asm files
they include) and from nasm/ the four .inc files they include
(jsimdcfg.inc as the release ships it, made from jsimdcfg.inc.h).

Left out is all the rest, among it: the rest of simd/ (the other
architectures, jsimdcfg.inc.h, simdcoverage.c, the CMake file);
TurboJPEG (turbojpeg*.c and .h, tj*.c, jdatadst-tj.c and jdatasrc-tj.c);
the programs (cjpeg, djpeg, jpegtran, rdjpgcom, wrjpgcom) and their
files (the rd*/wr* image readers and writers, also those in
src/wrapper/, with its template.c; cdjpeg, transupp, spng/ and md5/);
example.c and the test programs; the *.in templates, jconfig.txt and
libjpeg.map.in; the CMake files; and the docs, fuzz/, jna/, release/,
sharedlib/, test/, testimages/ and win/ folders.
