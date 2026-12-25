#!/bin/bash
# Makes WolfOSP's release zips from this checkout and an OSP release zip:
#
#   MP/misc/osp/make-release.sh OSP-RELEASE.zip [OUT-DIR]
#
# gives OUT-DIR/WolfOSP-<version>-linux-i386.zip and -win32.zip, and the
# Windows installer WolfOSP-<version>-win32-setup.exe, which installs the
# win32 zip's files (misc/osp/installer/make-installer.sh; OUT-DIR:
# MP/build/wolfosp-release by default), named and dated from
# MP/wolfosp-version.mk. Each holds the client, the dedicated server and the
# renderers (and the DLLs they need on Windows), OSP's osp/ folder from the
# OSP zip (without its ospstats/: the server has the uploader built in),
# WolfOSP's server config, start script and script for wolfosp.com's demo
# links, README and licence, and in licences/ those of the libraries in it
# (misc/osp/licences-README.txt). No RtCW data: a main/ for RtCW's pak
# files, with only the key files of the texture and sound packs this
# release's servers allow (misc/osp/*.pakkey; make-pakkey.py).
#
# It builds Linux i386 (make) and win32 (cross-make-mingw.sh, so MinGW's
# i686-w64-mingw32 tools must be on the PATH, and makensis, NSIS 3, for the
# installer; nasm for libjpeg-turbo's SIMD code) in OUT-DIR/wolfosp-release-work
# (emptied each run; a failed run leaves its logs there), from scratch and
# without the git suffix on the version, with the Makefile's own settings
# (none from the environment, and no Makefile.local), ships WolfOSP's
# binaries stripped (as "make copyfiles" installs them), and refuses to:
#   - build a checkout with changes to its files (commit them first), or
#     with a Makefile.local;
#   - package an OSP zip whose client modules (cgame, ui) aren't signed with
#     a key this engine has built in (wolfosp-sign.py signs them), or that
#     lacks a platform's client or server modules.
# The version's files (WolfOSP's, not OSP's) carry the release date.
set -e
umask 022
# unzip and zip turn file times to and from local time: in one zone, every
# machine makes the same zip of the same files
export TZ=UTC

die() { echo "make-release: $*" >&2; exit 1; }

[ $# -ge 1 ] && [ $# -le 2 ] || die "usage: make-release.sh OSP-RELEASE.zip [OUT-DIR]"
OSPZIP=$(readlink -f "$1") || die "$1: not found"
[ -f "$OSPZIP" ] || die "$1: not found"
MP=$(cd "$(dirname "$0")/../.." && pwd)
OUT=$(mkdir -p "${2:-$MP/build/wolfosp-release}" && cd "${2:-$MP/build/wolfosp-release}" && pwd)
# make takes file names apart at spaces and reads $ # : % = and quotes
for p in "$MP" "$OUT"; do
	case "$p" in *[!A-Za-z0-9._/+-]*) die "$p: the build needs a path of letters, digits and . _ / + - only" ;; esac
done
# (without nasm the Makefile only warns)
for t in make python3 zip unzip git strip nasm; do
	command -v $t > /dev/null || die "$t is needed"
done
command -v i686-w64-mingw32-strip > /dev/null || die "MinGW's i686-w64-mingw32 tools are needed on the PATH"
command -v makensis > /dev/null || die "makensis (NSIS 3) is needed for the Windows installer"

VERSION=$(sed -n 's/^WOLFOSP_VERSION *= *//p' "$MP/wolfosp-version.mk")
DATE=$(sed -n 's/^WOLFOSP_DATE *= *//p' "$MP/wolfosp-version.mk")
[ -n "$VERSION" ] && [ -n "$DATE" ] || die "no WOLFOSP_VERSION or WOLFOSP_DATE in wolfosp-version.mk"
# (both go into file names and, quoted by the Makefile, the compiler's command line)
[[ $VERSION =~ ^[A-Za-z0-9.+-]+$ ]] || die "WOLFOSP_VERSION $VERSION: letters, digits and . + - only"
[[ $DATE =~ ^[0-9]{4}-[0-9]{2}-[0-9]{2}$ ]] && date -d "$DATE" > /dev/null 2>&1 || \
	die "WOLFOSP_DATE $DATE is not a date (YYYY-MM-DD)"

cd "$MP"
git update-index -q --refresh
git diff --quiet HEAD -- || die "the checkout has changes: commit them first (git status)"
[ ! -e Makefile.local ] || die "$MP/Makefile.local changes what the Makefile builds: move it away for a release"
echo "WolfOSP $VERSION ($DATE), from $(git log -1 --format='%h %s')"

# the work folder: only one this script made (its marker file there) is
# emptied, never a folder of the user's that has the name. The marker stays
# (an emptying cut short leaves the folder still the script's), and the
# folder is made writable first (a run cut short just after the unzip
# below may have left a read-only folder of the OSP zip's).
WORK=$OUT/wolfosp-release-work
if [ -e "$WORK" ]; then
	[ -f "$WORK/.make-release" ] || die "$WORK was not made by make-release.sh: move it away"
	chmod -R u+rwx "$WORK"
	find "$WORK" -mindepth 1 -maxdepth 1 ! -name .make-release -exec rm -rf {} +
else
	mkdir "$WORK"
	touch "$WORK/.make-release"
fi
# no zips of an earlier run under this run's names if this one fails
rm -f "$OUT/WolfOSP-$VERSION-linux-i386.zip" "$OUT/WolfOSP-$VERSION-win32.zip" "$OUT/WolfOSP-$VERSION-win32-setup.exe" "$OUT/WolfOSP-$VERSION-SHA256SUMS"

# --- OSP's files, and the signatures of its client modules
unzip -q "$OSPZIP" -d "$WORK/osp-zip"
# unzip gives files and folders the zip's modes, which may be read-only or
# unreadable: the script reads them, removes ospstats/ and takes files out
# of osp/ (the packages get modes of their own)
chmod -R u+rwX "$WORK/osp-zip"
[ -d "$WORK/osp-zip/osp" ] || die "$1 has no osp/ folder at its top"
rm -rf "$WORK/osp-zip/ospstats"
# unzip makes a zip's symbolic links links, which cp -a keeps and zip follows:
# the release would carry whatever file on this machine one names
links=$(cd "$WORK/osp-zip" && find . -type l | sed 's|^\./||' | LC_ALL=C sort)
[ -z "$links" ] || die "$1 holds $(printf '%s\n' "$links" | wc -l) symbolic link(s), not packaged: $(printf '%s\n' "$links" | head -5 | tr '\n' ' ')"
for f in "$WORK/osp-zip"/*; do
	[ "$(basename "$f")" = osp ] || die "$1 holds $(basename "$f") next to osp/: not packaged without a look"
done
python3 - "$MP" "$WORK/osp-zip/osp" <<'EOF' || die "OSP's client modules are not all signed for this engine"
import os, re, subprocess, sys, zipfile
mp, osp = sys.argv[1], sys.argv[2]
src = open(os.path.join(mp, 'code', 'qcommon', 'files.c')).read()
m = re.search(r'wolfosp_module_keys\[\]\[32\]\s*=\s*\{(.*?)\n\};', src, re.S)
keys = [''.join(re.findall(r'0x([0-9a-fA-F]{2})', k)) for k in re.findall(r'\{([^{}]*)\}', m.group(1))] if m else []
if not keys or any(len(k) != 64 for k in keys):
    sys.exit('no public key found in files.c (wolfosp_module_keys)')
need = {'cgame.mp.i386.so', 'ui.mp.i386.so', 'cgame_mp_x86.dll', 'ui_mp_x86.dll'}
signed, bad = set(), []
for name in sorted(os.listdir(osp)):
    if not name.lower().endswith('.pk3'):
        continue
    path = os.path.join(osp, name)
    with zipfile.ZipFile(path) as z:
        mods = [n for n in z.namelist() if '/' not in n and n.lower().endswith(('.so', '.dll'))]
    if not mods:
        continue
    ok = any(subprocess.run([sys.executable, os.path.join(mp, 'misc', 'osp', 'wolfosp-sign.py'), 'verify', k, path],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0 for k in keys)
    print('  osp/%s: %s (%s)' % (name, 'signed' if ok else 'NOT SIGNED', ', '.join(mods)))
    if ok:
        signed.update(m.lower() for m in mods)
    else:
        bad.append(name)
if bad:
    sys.exit('not signed with this engine\'s key: %s (sign it with wolfosp-sign.py, or remove it)' % ', '.join(bad))
if need - signed:
    sys.exit('no signed pk3 holds %s' % ', '.join(sorted(need - signed)))
EOF
for f in qagame.mp.i386.so qagame_mp_x86.dll; do
	[ -f "$WORK/osp-zip/osp/$f" ] || die "$1 has no osp/$f"
done
[ -f "$WORK/osp-zip/osp/stopwatch-pub-server.cfg" ] || \
	echo "make-release: warning: $1 has no osp/stopwatch-pub-server.cfg, which wolfosp-server.cfg runs" >&2
# 1.0.5's wolfosp-server.cfg holds the engine's settings; OSP 0.9.6's and
# older sample configs set them again, after it, with the old values
grep -qiE '^[[:space:]]*(sv_cvar|set[a-z]?[[:space:]]+sv_minrate)[[:space:]]' "$WORK"/osp-zip/osp/stopwatch-*-server.cfg 2>/dev/null && \
	echo "make-release: warning: $1's sample configs set the engine's settings (sv_cvar, sv_minrate) that wolfosp-server.cfg holds: OSP 0.9.6 or older?" >&2

# --- the libraries' licences: misc/osp/licences-README.txt (licences/README.txt
# in the packages) names each library and its file there, from its folder in
# code/. It must name the version of each library code/ holds.
named() {	# named <library> <version>: licences-README.txt names that version
	[[ $2 =~ ^[0-9]+(\.[0-9]+)+$ ]] || die "found no version of $1 in code/ (got '$2')"
	# as a whole: zlib 1.4 is not in "zlib 1.41" or "zlib 1.4.1", but in "zlib 1.4."
	local re="(^|[^[:alnum:]])$1 ${2//./\\.}([^[:alnum:].]|\.([^[:alnum:]]|\$)|\$)"
	grep -qiE "$re" misc/osp/licences-README.txt || die "misc/osp/licences-README.txt doesn't name $1 $2 (code/ has it)"
}
lic() {	# lic <list> <name in licences/> <glob>: the one file the glob matches; a
	# library folder's version (code/<library>-<version>/) must be named
	local -n list=$1
	local m d
	m=$(compgen -G "$3") && [ "$(wc -l <<< "$m")" -eq 1 ] && [ -f "$m" ] || \
		die "$3: wanted one file, found $(printf '%s' "$m" | grep -c .)"
	list+=("$2=$m")
	d=${m#code/}
	d=${d%%/*}
	case $d in
	*-[0-9]*) named "${d%-*}" "${d##*-}" ;;
	esac
}
LIC_BOTH=()
lic LIC_BOTH zlib.txt 'code/zlib-*/LICENSE'
lic LIC_BOTH libjpeg-turbo.txt 'code/libjpeg-turbo-*/README.ijg'
lic LIC_BOTH libogg.txt 'code/libogg-*/COPYING'
lic LIC_BOTH libvorbis.txt 'code/libvorbis-*/COPYING'
lic LIC_BOTH opus.txt 'code/opus-[0-9]*/COPYING'
lic LIC_BOTH opusfile.txt 'code/opusfile-*/COPYING'
lic LIC_BOTH freetype.txt 'code/freetype-*/docs/FTL.TXT'
lic LIC_BOTH freetype-bdf.txt 'code/freetype-*/src/bdf/README'
lic LIC_BOTH freetype-pcf.txt 'code/freetype-*/src/pcf/README'
lic LIC_BOTH snd-adpcm.txt code/client/COPYING-adpcm.txt
lic LIC_BOTH rsa-md5.txt code/qcommon/COPYING-pbmd5.txt
lic LIC_BOTH bc7enc_rdo.txt code/bc7enc_rdo/LICENSE
lic LIC_BOTH vulkan-headers.txt code/renderer_vk/vulkan/LICENSE.txt
LIC_WIN32=()
lic LIC_WIN32 sdl.txt code/SDL2/LICENSE.txt
lic LIC_WIN32 sdl-yuv2rgb.txt code/SDL2/LICENSE-yuv2rgb.txt
lic LIC_WIN32 openal-soft.txt code/AL/COPYING
lic LIC_WIN32 openal-soft-bsd.txt code/AL/BSD-3Clause
lic LIC_WIN32 openal-soft-pffft.txt code/AL/LICENSE-pffft
lic LIC_WIN32 openal-soft-winpthreads.txt code/AL/COPYING-winpthreads.txt
lic LIC_WIN32 curl.txt 'code/curl-*/COPYING'
lic LIC_WIN32 curl-inet.txt 'code/curl-*/COPYING-inet.txt'
lic LIC_WIN32 mingw-w64-runtime.txt code/libs/win32/COPYING.MinGW-w64-runtime.txt
named SDL "$(sed -n 's/^#define SDL_\(MAJOR_VERSION\|MINOR_VERSION\|PATCHLEVEL\) *\([0-9]*\).*/\2/p' code/SDL2/include/SDL_version.h | paste -sd.)"
named "OpenAL Soft" "$(grep -aoE 'ALSOFT [0-9]+\.[0-9]+\.[0-9]+' code/libs/win32/OpenAL32.dll | head -1 | cut -d' ' -f2)"
named Vulkan-Headers "$(sed -n 's/^#define VK_HEADER_VERSION_COMPLETE VK_MAKE_API_VERSION(0, *\([0-9]*\), *\([0-9]*\), *VK_HEADER_VERSION).*/\1.\2/p' code/renderer_vk/vulkan/vulkan_core.h).$(sed -n 's/^#define VK_HEADER_VERSION \([0-9]*\).*/\1/p' code/renderer_vk/vulkan/vulkan_core.h)"

# --- the builds: from scratch, without the git suffix
# The Makefile takes any variable from the environment (CFLAGS, CC, ARCH,
# PLATFORM, VERSION, USE_*, BUILD_* and the rest): the builds get none of it,
# only the PATH, make's -j, and for the Linux build the compiler's search
# paths (a 32-bit build may need them; MinGW's compilers would read the
# Linux headers and libraries through them)
# make's -j from MAKEFLAGS, as make reads it: -jN, -j N, --jobs=N, --jobs N,
# in -kjN, or in a first word without its dash (kj8); the last one counts.
# A -j with no number, no limit, gets one job per core instead.
jobs=
flags=" $MAKEFLAGS "
if [[ $flags =~ ^\ *([A-Za-z][A-Za-z0-9]*)\ (.*)$ ]]; then
	flags=" -${BASH_REMATCH[1]} ${BASH_REMATCH[2]}"
fi
if [[ $flags =~ ^.*\ (-[A-Za-z]*j|--jobs)(=?\ *([0-9]+))?\  ]]; then
	jobs=-j${BASH_REMATCH[3]:-$(getconf _NPROCESSORS_ONLN)}
fi
build_env() {	# build_env <host|cross> <command...>
	local v vars=()
	if [ "$1" = host ]; then
		for v in CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH LIBRARY_PATH; do
			[ -z "${!v}" ] || vars+=("$v=${!v}")
		done
	fi
	shift
	[ -z "$TMPDIR" ] || vars+=("TMPDIR=$TMPDIR")
	[ -z "$jobs" ] || vars+=("MAKEFLAGS=$jobs")
	env -i PATH="$PATH" HOME="$HOME" LC_ALL=C "${vars[@]}" "$@"
}
echo "building Linux i386 (log: $WORK/linux.log)"
build_env host make release GIT_REV= BUILD_DIR="$WORK/build" > "$WORK/linux.log" 2>&1 || die "the Linux build failed: $WORK/linux.log"
echo "building win32 (log: $WORK/win32.log)"
build_env cross ./cross-make-mingw.sh release GIT_REV= BUILD_DIR="$WORK/build" > "$WORK/win32.log" 2>&1 || die "the win32 build failed: $WORK/win32.log"
LIN=$WORK/build/release-linux-x86
WIN=$WORK/build/release-mingw32-x86

# --- a package: stage DIR, then the zip
crlf() { sed -i 's/\r*$/\r/' "$@"; }
stage() {	# stage <dir> <eol: lf|crlf> <osp server module to leave out> <licences: both|win32> <files...>
	local dir=$1 eol=$2 other=$3 lic=$4 f
	shift 4
	mkdir -p "$dir"
	# a main/ for RtCW's pak files, which the zip can't carry
	mkdir "$dir/main"
	for f in $(git ls-files 'misc/osp/*.pakkey'); do
		cp "$f" "$dir/main/"
	done
	cp -a "$WORK/osp-zip/osp" "$dir/osp"
	rm -f "$dir/osp/$other"
	for f in "$@"; do
		cp "$f" "$dir/"
	done
	cp misc/osp/wolfosp-server.cfg "$dir/osp/"
	cp COPYING.txt "$dir/"
	mkdir "$dir/licences"
	cp misc/osp/licences-README.txt "$dir/licences/README.txt"
	local lics=("${LIC_BOTH[@]}")
	if [ "$lic" = win32 ]; then
		lics+=("${LIC_WIN32[@]}")
	fi
	for f in "${lics[@]}"; do
		cp "${f#*=}" "$dir/licences/${f%%=*}"
	done
	for f in misc/osp/README-WolfOSP{,.de,.es}.txt; do
		sed -e "s/@WOLFOSP_VERSION@/$VERSION/g" -e "s/@WOLFOSP_DATE@/$DATE/g" "$f" > "$dir/${f##*/}"
	done
	if [ "$eol" = crlf ]; then
		# the byte order mark tells an older Windows' Notepad that they are UTF-8
		sed -i '1s/^/\xEF\xBB\xBF/' "$dir"/README-WolfOSP.{de,es}.txt
		crlf "$dir"/README-WolfOSP*.txt "$dir/COPYING.txt" "$dir/osp/wolfosp-server.cfg" "$dir"/licences/*
	fi
	# WolfOSP's files carry the release date; OSP's keep theirs. Every
	# folder gets the release date too: osp/ has changed, and unzip dates
	# a folder the OSP zip has no entry for by the clock. So every build
	# gives the same zip.
	for f in "$dir"/* "$dir"/main/* "$dir"/licences/* "$dir/osp/wolfosp-server.cfg"; do
		[ ! -f "$f" ] || touch -d "$DATE 12:00" "$f"
	done
	find "$dir" -type d -exec touch -d "$DATE 12:00" {} +
	# no write access but the owner's (unzip applies these modes as they are)
	find "$dir" -type d -exec chmod 755 {} +
	find "$dir" -type f -exec chmod 644 {} +
}
pack() {	# pack <dir> <zip>
	rm -f "$2"
	( cd "$1" && find . -mindepth 1 | sed 's|^\./||' | LC_ALL=C sort | zip -q -X -@ "$2" )
	echo "  $2"
}

L=$WORK/linux
built=(WolfOSP.x86 WolfOSPded.x86 renderer_mp_{opengl1,rend2,vulkan}_i386.so)
stage "$L" lf qagame_mp_x86.dll both "${built[@]/#/$LIN/}" misc/osp/wolfosp-server.sh misc/osp/wolfosp-demo-links.sh
chmod 755 "$L/WolfOSP.x86" "$L/WolfOSPded.x86" "$L/wolfosp-server.sh" "$L/wolfosp-demo-links.sh"
# stripped, keeping the release date (-p)
strip -p "${built[@]/#/$L/}"

W=$WORK/win32
built=(WolfOSP.x86.exe WolfOSPded.x86.exe renderer_mp_{opengl1,rend2,vulkan}_x86.dll)
stage "$W" crlf qagame.mp.i386.so win32 \
	"${built[@]/#/$WIN/}" "$WIN/SDL2.dll" "$WIN/OpenAL32.dll" misc/osp/wolfosp-server.bat misc/osp/wolfosp-demo-links.cmd
# Stripped, keeping the release date. Not only for size: SDL 2.0.18's
# libSDL2main.a carried DWARF 5 debug sections, which an older MinGW ld
# (2.35, Debian 11's) put first in the exe, at address 0, and Windows wouldn't
# run that exe ("This app can't run on your PC"); code/libs/win32's own build
# (SDL 2.32.10) has none, but a library with such sections may come back.
# SDL2.dll and OpenAL32.dll ship as the repository has them.
i686-w64-mingw32-strip -p "${built[@]/#/$W/}"

echo "packages:"
pack "$L" "$OUT/WolfOSP-$VERSION-linux-i386.zip"
pack "$W" "$OUT/WolfOSP-$VERSION-win32.zip"
touch -d "$DATE 12:00" "$OUT/WolfOSP-$VERSION-linux-i386.zip" "$OUT/WolfOSP-$VERSION-win32.zip"
# the installer, from the very files of the win32 zip (its helper is built
# with MinGW, so with nothing of the environment, as the win32 build)
build_env cross misc/osp/installer/make-installer.sh "$W" "$OUT/WolfOSP-$VERSION-win32-setup.exe" "$WORK/installer" || \
	die "the installer could not be made: $WORK/installer has its logs"
# checksums to publish next to them (sha256sum -c)
( cd "$OUT" && sha256sum "WolfOSP-$VERSION-linux-i386.zip" "WolfOSP-$VERSION-win32.zip" "WolfOSP-$VERSION-win32-setup.exe" \
	> "WolfOSP-$VERSION-SHA256SUMS" )
echo "  $OUT/WolfOSP-$VERSION-SHA256SUMS"
