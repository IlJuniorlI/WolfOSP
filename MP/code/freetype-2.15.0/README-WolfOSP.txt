FreeType 2.15.0 in WolfOSP
==========================

This folder holds part of FreeType 2.15.0, from its release source:

    https://download.savannah.gnu.org/releases/freetype/freetype-2.15.0.tar.gz
    sha256 9186627467a616d9a9e3e574748ac0c45fa77398e6364edef3041a8ba8d92f64

WolfOSP's Makefile builds it for the renderers' font loader (tr_font.c),
without FreeType's own build files.

Changed: include/freetype/config/ftmodule.h, the list of modules for a
build without FreeType's makefiles, leaves out the HVF driver and the
SDF, bitmap SDF and OT-SVG renderers (2.15.0's list has them). Nothing
else taken from the release source is changed.

Kept, and nothing else: LICENSE.TXT, and docs/FTL.TXT and docs/GPLv2.TXT,
the two licences FreeType is under (LICENSE.TXT says which applies); the
.c and .h files of include/; and the .c and .h files of the src/ modules
autofit, base, bdf, bzip2, cache, cff, cid, gxvalid, gzip, lzw, otvalid,
pcf, pfr, psaux, pshinter, psnames, raster, sfnt, smooth, truetype,
type1, type42 and winfonts, with src/bdf/README and src/pcf/README, which
hold the terms of the BDF and PCF drivers, and src/gzip/README.freetype
and src/gzip/patches/freetype-zlib.diff, which say how FreeType changed
the zlib source in src/gzip/.

Left out is all the rest, among it: the src/ modules dlg, hvf, sdf, svg
and tools; FreeType's build files (makefiles, configure, autogen.sh,
CMake, meson, MSBuild, mkfile, modules.cfg, vms_make.com and the
modules' module.mk and rules.mk); builds/, devel/, objs/, subprojects/
and tests/; the other docs and READMEs (README, README.git, ChangeLog);
and files such as autofit's afblue.cin, .dat and .hin, from which its
afblue.c and .h are made, and base/ftver.rc.

src/gxvalid/ and src/otvalid/ are kept but not built, and src/bzip2/
builds only a stub that answers that bzip2 isn't supported, as bzip2
support is off.
