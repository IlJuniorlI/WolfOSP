#!/bin/bash
# Makes WolfOSP's Windows installer from the folder make-release.sh stages
# the win32 zip from:
#
#   MP/misc/osp/installer/make-installer.sh STAGE OUT.exe WORK
#
# The installer (wolfosp-setup.nsi) installs exactly STAGE's files, the
# zip's, and on top of that, as the player chooses: copies RtCW's pak files
# from their RtCW into main/, puts their own config, checked for WolfOSP,
# into Documents\WolfOSP\osp\, and downloads the HD packs whose key files
# STAGE's main/ holds from PACK_URL into Documents\WolfOSP\main\, each
# checked against its key file. It holds no RtCW file.
#
# WORK (made, or emptied when this script made it) gets the helper
# (wolfosp-setup-helper.c, built with MinGW and the zlib of code/) and the
# parts of the script made from STAGE: the lists of files to install and
# uninstall, a section per pack, the config a new player starts with
# (common.c's com_newPlayerCfg), the engine's cvars and the server configs
# whose cvar rules (sv_cvar) the config is checked against. The version
# and date are MP/wolfosp-version.mk's. Needs makensis (NSIS 3) and
# MinGW's i686-w64-mingw32-gcc on the PATH, and python3.
#
# PACK_URL (environment, for tests): where the packs are, ending in /
# (default https://download.wolfmp.info/wolfosp/, the owner's site).
set -e
umask 022
export TZ=UTC
# the same order of files (globs) on any machine
export LC_ALL=C

die() { echo "make-installer: $*" >&2; exit 1; }

[ $# -eq 3 ] || die "usage: make-installer.sh STAGE OUT.exe WORK"
HERE=$(cd "$(dirname "$0")" && pwd)
MP=$(cd "$HERE/../../.." && pwd)
[ -d "$1" ] || die "$1: no such folder"
STAGE=$(cd "$1" && pwd)
[ -d "$(dirname "$2")" ] || die "$(dirname "$2"): no such folder"
OUTEXE=$(cd "$(dirname "$2")" && pwd)/$(basename "$2")
case "$OUTEXE" in *.exe) ;; *) die "$2: the installer's name must end in .exe" ;; esac
PACK_URL=${PACK_URL:-https://download.wolfmp.info/wolfosp/}
[[ $PACK_URL =~ ^https://[A-Za-z0-9.-]+(:[0-9]+)?(/[A-Za-z0-9._~%/-]*)?/$ ]] || \
	die "PACK_URL $PACK_URL: an https address ending in /, of letters, digits and . _ ~ % / - only"
# makensis reads $ and quotes in what it is given, and the generated
# script quotes every path
for p in "$STAGE" "$OUTEXE" "$MP"; do
	case "$p" in *[!A-Za-z0-9._/+-]*) die "$p: the build needs a path of letters, digits and . _ / + - only" ;; esac
done
for t in makensis i686-w64-mingw32-gcc python3; do
	command -v $t > /dev/null || die "$t is needed"
done
makensis -VERSION | grep -q '^v3\.' || die "makensis is not NSIS 3 ($(makensis -VERSION))"
locale -a 2>/dev/null | grep -qix 'c\.utf-\?8' || die "no C.UTF-8 locale, which makensis needs for names outside ASCII"

VERSION=$(sed -n 's/^WOLFOSP_VERSION *= *//p' "$MP/wolfosp-version.mk")
DATE=$(sed -n 's/^WOLFOSP_DATE *= *//p' "$MP/wolfosp-version.mk")
[[ $VERSION =~ ^[A-Za-z0-9.+-]+$ ]] || die "WOLFOSP_VERSION '$VERSION': letters, digits and . + - only"
[[ $DATE =~ ^[0-9]{4}-[0-9]{2}-[0-9]{2}$ ]] || die "WOLFOSP_DATE '$DATE' is not a date"
# Windows' file version: four numbers (1.0.2 is 1.0.2.0; what isn't a
# number is left out)
VIVERSION=$(echo "$VERSION" | grep -oE '[0-9]+' | head -4 | paste -sd.)
while [ "$(echo "$VIVERSION" | tr -cd . | wc -c)" -lt 3 ]; do
	VIVERSION=$VIVERSION.0
done

for f in WolfOSP.x86.exe COPYING.txt README-WolfOSP.txt main osp; do
	[ -e "$STAGE/$f" ] || die "$STAGE has no $f: not a staged win32 package"
done

WORK=$(mkdir -p "$3" && cd "$3" && pwd)
case "$WORK" in *[!A-Za-z0-9._/+-]*) die "$WORK: the build needs a path of letters, digits and . _ / + - only" ;; esac
if [ -n "$(ls -A "$WORK")" ]; then
	[ -f "$WORK/.make-installer" ] || die "$WORK is not empty and was not made by make-installer.sh"
	find "$WORK" -mindepth 1 -maxdepth 1 ! -name .make-installer -exec rm -rf {} +
fi
touch "$WORK/.make-installer"

# --- the helper: what it builds in, and how, as the engine's win32 build
# (zlib for the packs' check, WinHTTP for downloads; no timestamp in the exe,
# so every build makes the same file)
Z=$MP/code/zlib-1.4
i686-w64-mingw32-gcc -std=gnu99 -O2 -Wall -municode -DNO_GZIP -I"$Z" \
	-o "$WORK/wolfosp-setup-helper.exe" "$HERE/wolfosp-setup-helper.c" \
	"$Z/adler32.c" "$Z/crc32.c" "$Z/inffast.c" "$Z/inflate.c" "$Z/inftrees.c" "$Z/zutil.c" \
	-static -s -lwinhttp -Wl,--no-insert-timestamp -Wl,--disable-auto-image-base \
	> "$WORK/helper.log" 2>&1 || { cat "$WORK/helper.log" >&2; die "the helper didn't build"; }

# --- what a new player starts with (common.c com_newPlayerCfg): the config
# the installer writes when the player brings none but a texture pack needs
# compression on, so they get these keys all the same
python3 - "$MP/code/qcommon/common.c" "$WORK/newplayer.cfg" <<'EOF' || die "no com_newPlayerCfg in common.c"
import ast, re, sys
src = open(sys.argv[1]).read()
m = re.search(r'static const char com_newPlayerCfg\[\] =\s*((?:"(?:[^"\\]|\\.)*"\s*)+);', src)
if not m:
    sys.exit(1)
text = ''.join(ast.literal_eval('"%s"' % p) for p in re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1)))
if not text.strip():
    sys.exit(1)
with open(sys.argv[2], 'w', newline='') as f:
    f.write('// WolfOSP\'s keys for OSP, as a new player gets them\r\n')
    f.write(text.replace('\n', '\r\n'))
EOF

# --- the licence page's text: COPYING.txt, and what the installer itself
# is built with (licences-README.txt); COPYING.txt has Windows-1252 quotes,
# which makensis reads only as Unicode with a byte order mark (the installed
# COPYING.txt is the zip's)
python3 - "$STAGE/COPYING.txt" "$WORK/licence.txt" <<'EOF' || die "could not read $STAGE/COPYING.txt"
import sys
text = open(sys.argv[1], 'rb').read().decode('cp1252').replace('\r\n', '\n')
text = ('WolfOSP is under the GNU General Public License version 3, below. The\n'
        'licences of the libraries in it are in the licences folder it installs.\n'
        '\n'
        'This installer is made with NSIS (https://nsis.sourceforge.io), whose code\n'
        'in it is under the zlib/libpng licence, but for its LZMA decompressor,\n'
        'under the Common Public License 1.0 with NSIS\'s exception; the source of\n'
        'both is at that address. NSIS comes without any warranty, and its\n'
        'authors are not liable for any damages arising from its use.\n'
        '\n' + '=' * 75 + '\n\n' + text)
open(sys.argv[2], 'wb').write(b'\xff\xfe' + text.replace('\n', '\r\n').encode('utf-16-le'))
EOF

# --- the engine's cvars, for the config's check: a "name value" line
# without set or seta is lost for these at the game's start (the config
# runs before they are made), and a latched one ("latched" after it, a
# CVAR_LATCH of any Cvar_Get of it) keeps the value the game started with
# until the next start; and the cvars iortcw took out
python3 - "$MP/code" "$WORK/cvars.txt" <<'EOF' || die "could not list the engine's cvars"
import os, re, sys
code, out = sys.argv[1], sys.argv[2]
names, latched = set(), set()
for d in ('client', 'qcommon', 'server', 'renderer', 'rend2', 'sdl', 'sys', 'botlib'):
    for root, ds, fs in os.walk(os.path.join(code, d)):
        for f in fs:
            if f.endswith(('.c', '.cpp')):
                src = open(os.path.join(root, f), encoding='latin-1').read()
                names.update(re.findall(r'Cvar_Get\s*\(\s*"([A-Za-z0-9_]+)"', src))
                for m in re.finditer(r'Cvar_Get\s*\(\s*"([A-Za-z0-9_]+)"(.*?)\)\s*;', src, re.S):
                    if 'CVAR_LATCH' in m.group(2):
                        latched.add(m.group(1))
if len(names) < 300 or len(latched) < 50 or 'r_picmip' not in latched:
    sys.exit('only %d cvars (%d latched) found' % (len(names), len(latched)))
with open(out, 'w', newline='\r\n') as f:
    f.write('# made by make-installer.sh: the cvars of the engine\'s source\n')
    for n in sorted(names, key=lambda n: (n.lower(), n)):
        f.write(n + (' latched' if n in latched else '') + '\n')
EOF
[ -f "$MP/../cvars-removed.txt" ] || die "no cvars-removed.txt beside MP/"
cp "$MP/../cvars-removed.txt" "$WORK/cvars-removed.txt"

# --- the server configs whose cvar rules a player's config is checked against
RULES=()
for p in "$STAGE"/osp/*.cfg; do
	[ -f "$p" ] || continue
	f=${p##*/}
	if grep -qiE '^[[:space:]]*(set[as]?[[:space:]]+)?sv_cvar[[:space:]]' "$STAGE/osp/$f"; then
		RULES+=("$f")
	fi
done
[ ${#RULES[@]} -gt 0 ] || die "no config in $STAGE/osp sets cvar rules (sv_cvar): what would players be checked against?"

# --- the installer's parts made from STAGE
python3 - "$STAGE" "$WORK" "${RULES[@]}" <<'EOF' || die "could not list $STAGE"
import os, sys
stage, work, rules = sys.argv[1], sys.argv[2], sys.argv[3:]

def win(p):
    return p.replace('/', '\\')

files, dirs = [], []
for root, ds, fs in os.walk(stage):
    ds.sort()
    rel = os.path.relpath(root, stage)
    rel = '' if rel == '.' else rel
    if rel:
        dirs.append(rel)
    for f in sorted(fs):
        files.append(os.path.join(rel, f) if rel else f)
for p in files + dirs:
    if any(c in p for c in '"$`\r\n') or os.path.islink(os.path.join(stage, p)):
        sys.exit('%s: not a name the installer script can hold' % p)

with open(os.path.join(work, 'files.nsh'), 'w', newline='\r\n') as out:
    out.write('; made by make-installer.sh: the files of the win32 zip\n')
    last = None
    for p in files:
        d = os.path.dirname(p)
        if d != last:
            out.write('SetOutPath "$INSTDIR%s"\n' % ('\\' + win(d) if d else ''))
            last = d
        out.write('File "%s"\n' % win(os.path.join(stage, p)))
    # folders the zip has with nothing in them
    for d in dirs:
        out.write('CreateDirectory "$INSTDIR\\%s"\n' % win(d))
    out.write('SetOutPath "$INSTDIR"\n')

with open(os.path.join(work, 'uninstall.nsh'), 'w', newline='\r\n') as out:
    out.write('; made by make-installer.sh: the files of the win32 zip\n')
    out.write('; ($R1 1: one that is there could not be removed, in use)\n')
    out.write('ClearErrors\n')
    for p in files:
        out.write('Delete "$INSTDIR\\%s"\n' % win(p))
    out.write('${If} ${Errors}\n  StrCpy $R1 1\n${EndIf}\n')
    for d in sorted(dirs, key=lambda d: -d.count('/')):
        out.write('RMDir "$INSTDIR\\%s"\n' % win(d))

with open(os.path.join(work, 'rules.nsh'), 'w', newline='\r\n') as out:
    out.write('; made by make-installer.sh: the server configs with cvar rules\n')
    out.write('!macro EXTRACT_RULES\n')
    out.write('  SetOutPath "$PLUGINSDIR\\rules"\n')
    for r in rules:
        out.write('  File "%s"\n' % win(os.path.join(stage, 'osp', r)))
    out.write('!macroend\n')
    out.write('!define RULES_ARGS `%s`\n' % ' '.join('--rules "$PLUGINSDIR\\rules\\%s"' % r for r in rules))
EOF

# --- the packs: one section each, for the key files the zip's main/ holds.
# Each pack needs its line here (a new key file stops the build until it
# has one): name, title on the installer's list, its description there,
# whether it is a texture pack (texture compression on, README 3.)
pack_info() {
	case $1 in
	mp_zhires_stock) echo "RtCW's textures, sharper|RtCW's own textures, sharper (needs texture compression, which the installer turns on).|1" ;;
	mp_zhires_hud) echo "HUD and menus, sharper|RtCW's HUD and menu images, sharper.|1" ;;
	mp_zhires_crosshairs) echo "Crosshairs, sharper|RtCW's crosshairs, sharper.|1" ;;
	mp_zhires_custom) echo "Custom maps' textures, sharper|The textures of 22 custom maps, sharper (needs texture compression, which the installer turns on).|1" ;;
	mp_zhdsound) echo "Sounds, clearer|RtCW's own sounds with clearer treble. Each keeps its length and loudness, but footsteps and reloads stand out a little more.|0" ;;
	*) return 1 ;;
	esac
}
PACKS=()
for p in "$STAGE"/main/*.pakkey; do
	[ -f "$p" ] || continue
	f=${p##*/}
	n=${f%.pakkey}
	[[ $n =~ ^[A-Za-z0-9_-]+$ ]] || die "$f: a pack name of letters, digits, _ and - only"
	pack_info "$n" > /dev/null || die "$f: no title for this pack in make-installer.sh's pack_info: add one"
	PACKS+=("$n")
done
{
	echo "; made by make-installer.sh: the HD packs"
	i=0
	for n in "${PACKS[@]}"; do
		i=$((i + 1))
		IFS='|' read -r title desc tex <<< "$(pack_info "$n")"
		echo "!define PACK${i}_NAME \"$n\""
		echo "!define PACK${i}_TITLE \"$title\""
		echo "!define PACK${i}_DESC \"$desc\""
		echo "!define PACK${i}_TEXTURES $tex"
		echo "Section /o \"\${PACK${i}_TITLE}\" SecPack$i"
		echo "  StrCpy \$R0 \"$n\""
		echo "  Call FetchPack"
		echo "SectionEnd"
	done
	echo "!define PACK_COUNT $i"
} > "$WORK/packs.nsh"
# and what goes with them, apart: these are used where sections can't be made
{
	echo "; made by make-installer.sh: the HD packs"
	echo "!macro PACK_DESCRIPTIONS"
	for i in $(seq 1 ${#PACKS[@]}); do
		echo "  !insertmacro MUI_DESCRIPTION_TEXT \${SecPack$i} \"\${PACK${i}_DESC}\""
	done
	echo "!macroend"
	printf '!define PACK_URL_ARGS `'
	for n in "${PACKS[@]}"; do
		printf ' "${PACK_URL}%s.pk3"' "$n"
	done
	printf '`\n'
	# \$R1: the line of the probe's report (the size, -1 if not known), \$R2 the pack's number
	echo "!macro PACK_SIZE_SET"
	for i in $(seq 1 ${#PACKS[@]}); do
		echo "  \${If} \$R2 = $i"
		echo "    !insertmacro SetPackSize \${SecPack$i} \"\${PACK${i}_TITLE}\""
		echo "  \${EndIf}"
	done
	echo "!macroend"
	# \$R0 set to 1 when a texture pack is chosen or there already (in
	# the home folder's main or the install's: the game loads it from
	# either), \$R1 the same for the sound pack
	echo "!macro PACKS_CHOSEN"
	echo "  StrCpy \$R0 0"
	echo "  StrCpy \$R1 0"
	for i in $(seq 1 ${#PACKS[@]}); do
		n=${PACKS[$((i - 1))]}
		IFS='|' read -r title desc tex <<< "$(pack_info "$n")"
		if [ "$tex" = 1 ]; then
			r=R0
		elif [ "$n" = mp_zhdsound ]; then
			r=R1
		else
			continue
		fi
		echo "  \${If} \${SectionIsSelected} \${SecPack$i}"
		echo "  \${OrIf} \${FileExists} \"\$HomeDir\\main\\$n.pk3\""
		echo "  \${OrIf} \${FileExists} \"\$INSTDIR\\main\\$n.pk3\""
		echo "    StrCpy \$$r 1"
		echo "  \${EndIf}"
	done
	echo "!macroend"
} > "$WORK/packs-more.nsh"

# --- the installer: every file in it dated as the release, so that each
# build makes the same installer (NSIS keeps the files' times)
find "$WORK" -type f -exec touch -d "$DATE 12:00" {} +
# (in a UTF-8 locale: under C, makensis crashes on a name outside ASCII)
LC_ALL=C.UTF-8 makensis -V2 -WX -NOCD -INPUTCHARSET UTF8 \
	"-DVERSION=$VERSION" "-DVIVERSION=$VIVERSION" "-DDATE=$DATE" \
	"-DSTAGE=$STAGE" "-DWORK=$WORK" "-DOUTFILE=$OUTEXE" "-DPACK_URL=$PACK_URL" \
	"-DICON=$MP/misc/wolf.ico" \
	"$HERE/wolfosp-setup.nsi" > "$WORK/makensis.log" 2>&1 || { cat "$WORK/makensis.log" >&2; die "makensis failed"; }
touch -d "$DATE 12:00" "$OUTEXE"
echo "  $OUTEXE"
