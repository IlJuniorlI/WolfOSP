#!/bin/sh
# Compiles gl1.vert and gl1.frag into ../vk_spirv.c with glslangValidator
# (from glslang, https://github.com/KhronosGroup/glslang). Run it after
# changing a shader and commit vk_spirv.c with it: builds don't need glslang.
set -e
cd "$(dirname "$0")"
GLSLANG=${GLSLANG:-glslangValidator}
OUT=../vk_spirv.c
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

for s in vert frag; do
	# glslangValidator prints its errors on stdout: shown when it fails
	if ! "$GLSLANG" -V --target-env vulkan1.2 -o "$TMP/gl1.$s.spv" "gl1.$s" > "$TMP/log"; then
		cat "$TMP/log" >&2
		exit 1
	fi
done

{
	echo "// vk_spirv.c -- made by glsl/compile.sh from glsl/gl1.vert and glsl/gl1.frag; don't edit"
	echo
	echo "#include <stddef.h>"
	echo "#include <stdint.h>"
	for s in vert frag; do
		echo
		echo "const uint32_t vk_spirv_gl1_$s[] = {"
		od -An -v -tx4 -w16 "$TMP/gl1.$s.spv" | sed -e 's/^ *//' -e 's/ \+/, 0x/g' -e 's/^/\t0x/' -e 's/$/,/'
		echo "};"
		echo "const size_t vk_spirv_gl1_${s}_size = sizeof( vk_spirv_gl1_$s );"
	done
} > "$OUT"
echo "wrote $OUT"
