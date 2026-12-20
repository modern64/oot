#!/usr/bin/env bash
# Generates the recompiled game code from your own ROM.
#
#   tools/generate.sh [path/to/oot.z64]
#
# Any N64 cartridge release works (see tools/versions.tsv). Without a ROM it
# regenerates for the ROM used last time.
#
# 1. Identifies the ROM and builds the decomp for its version (extracting
#    assets from the ROM the first time) to get a matching ELF with full
#    symbols.
# 2. Builds the host tools N64Recomp and RSPRecomp.
# 3. Writes the recompiler configs for that version (tools/version_config.py)
#    and recompiles the game code (boot, code and every overlay) into
#    RecompiledFuncs/, and the audio and JPEG microcode into rsp/.
#
# The output is plain C/C++ that doesn't depend on the platform, so it can
# be generated once on the host and then cross-compiled for any target.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TOOLS_BUILD="$ROOT/build-tools"
READELF="$(command -v mips64-elf-readelf || command -v mips-linux-gnu-readelf || command -v mips64-linux-gnu-readelf || true)"
NM="$(command -v mips64-elf-nm || command -v mips-linux-gnu-nm || command -v mips64-linux-gnu-nm || true)"
JOBS="$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)"

die() { echo "error: $*" >&2; exit 1; }

[[ -n "$READELF" && -n "$NM" ]] || die "no MIPS binutils found (mips64-elf-* / mips-linux-gnu-*)"
mkdir -p "$TOOLS_BUILD"

# --- ROM ---------------------------------------------------------------------
# The ROM generated for last is recorded here (also read by install.sh).
ROM_ENV="$TOOLS_BUILD/rom.env"
if [[ $# -ge 1 ]]; then
    ROM="$1"
    [[ -f "$ROM" ]] || die "ROM not found: $ROM"
elif [[ -f "$ROM_ENV" ]]; then
    # shellcheck source=/dev/null
    ROM="$(. "$ROM_ENV" && echo "$BASEROM")"
    [[ -f "$ROM" ]] || die "the ROM used last time ($ROM) is gone. Usage: tools/generate.sh path/to/oot.z64"
else
    die "no ROM given. Usage: tools/generate.sh path/to/oot.z64"
fi

sha1="$(sha1sum "$ROM" | cut -d' ' -f1)"
entry="$(awk -F'\t' -v s="$sha1" '$1 == s' "$ROOT/tools/versions.tsv")"
[[ -n "$entry" ]] ||
    die "$ROM isn't a supported Ocarina of Time ROM (sha1 $sha1). It must be one of the N64 cartridge releases listed in tools/versions.tsv, in .z64 (big-endian) format."
IFS=$'\t' read -r _ XXH3 VERSION REGION GAME_ID NAME <<< "$entry"
echo "==> $NAME: decomp version $VERSION, region $REGION"

BASEROM="$ROOT/decomp/baseroms/$VERSION/baserom.z64"
EXTRACTED="$ROOT/decomp/extracted/$VERSION"
BUILD="$ROOT/decomp/build/$VERSION"
ELF="decomp/build/$VERSION/oot-$VERSION.elf"

# The decomp builds the US and Japanese releases of a revision from the same
# baserom path, extracted/ and build/ folders, so start those over when the
# ROM changes. The stamp records which ROM they were made from.
STAMP="$TOOLS_BUILD/decomp-$VERSION.sha1"
if [[ "$(cat "$STAMP" 2>/dev/null)" != "$sha1" ]]; then
    if [[ -e "$EXTRACTED" || -e "$BUILD" ]]; then
        echo "==> Clearing the decomp's $VERSION build (made from a different ROM)"
        rm -rf "$EXTRACTED" "$BUILD"
    fi
fi
if [[ "$(realpath "$ROM")" != "$(realpath -m "$BASEROM")" ]]; then
    cp -f "$ROM" "$BASEROM"
fi

{
    echo "# Written by tools/generate.sh: the ROM the generated code is for."
    echo "BASEROM='$BASEROM'"
    echo "VERSION='$VERSION'"
    echo "REGION='$REGION'"
    echo "GAME_ID='$GAME_ID'"
    echo "NAME='$NAME'"
} > "$ROM_ENV"

# --- Decomp ELF --------------------------------------------------------------
echo "==> Building decomp ($VERSION $REGION)"
# `setup` extracts assets (and the RSP microcode) from the ROM; it is only
# needed once per ROM.
if [[ ! -f "$EXTRACTED/incbin/aspMainText" ]]; then
    make -C "$ROOT/decomp" setup VERSION="$VERSION" REGION="$REGION" -j"$JOBS"
fi
make -C "$ROOT/decomp" VERSION="$VERSION" REGION="$REGION" -j"$JOBS"
echo "$sha1" > "$STAMP"

# --- Host tools --------------------------------------------------------------
echo "==> Building N64Recomp and RSPRecomp"
cmake -S "$ROOT/lib/N64ModernRuntime/N64Recomp" -B "$TOOLS_BUILD" \
    -DCMAKE_BUILD_TYPE=Release ${CMAKE_GENERATOR:+-G "$CMAKE_GENERATOR"} > /dev/null
cmake --build "$TOOLS_BUILD" --target N64RecompCLI RSPRecomp -j"$JOBS"

# --- Recompile ---------------------------------------------------------------
echo "==> Recompiling game code"
cd "$ROOT"
# Start clean so files from an earlier run with different splits don't linger,
# but keep the previous output to compare against (see keep_unchanged below).
PREV="$TOOLS_BUILD/previous"
rm -rf "$PREV"
mkdir -p "$PREV/rsp"
[[ -d RecompiledFuncs ]] && mv RecompiledFuncs "$PREV/RecompiledFuncs"
cp -p rsp/*.cpp "$PREV/rsp/" 2>/dev/null || true
mkdir -p RecompiledFuncs rsp

# Gives each regenerated file whose contents didn't change its previous
# timestamp, so the build only recompiles what actually changed.
keep_unchanged() { # <new dir> <previous dir>
    local new old
    for new in "$1"/*; do
        old="$2/$(basename "$new")"
        if [[ -f "$old" ]] && cmp -s "$new" "$old"; then
            touch -r "$old" "$new"
        fi
    done
}

# Overlays: every executable `..ovl_*` section. The game relocates them to
# wherever it allocates them, so N64Recomp must treat them as relocatable.
# (Data-only overlays such as ovl_map_mark_data are relocated by hand by the
# game, through their linked addresses, so they stay absolute.)
"$READELF" -S -W "$ELF" | sed 's/^ *\[ *[0-9]*\] //' |
    awk '$1 ~ /^\.\.ovl_/ && $1 !~ /\.bss$/ && $7 ~ /X/ { print $1 }' > "$TOOLS_BUILD/overlays.txt"

# The full config for this version: oot.toml plus the static functions (only
# recorded in .mdebug) and everything that depends on addresses.
python3 tools/mdebug_static_funcs.py "$ELF" > "$TOOLS_BUILD/static_funcs.toml"
python3 tools/version_config.py n64recomp "$ELF" oot.toml "$TOOLS_BUILD/static_funcs.toml" "$TOOLS_BUILD/oot.toml" "$VERSION"
"$TOOLS_BUILD/N64Recomp" "$TOOLS_BUILD/oot.toml"

# Section `..makerom.ent` (the entry point) becomes identifiers like
# `section_4_makerom.ent_funcs`; make them valid C.
sed -i -E 's/(section_[0-9]+_[A-Za-z0-9_]*)\.([A-Za-z0-9_]*_(funcs|relocs))/\1_\2/g' \
    RecompiledFuncs/recomp_overlays.inl

# Addresses of game symbols the port's C++ code needs (src/), and which ROM
# the code is for.
{
    echo "// Generated by tools/generate.sh from the decomp ELF."
    echo "#pragma once"
    for sym in _codeSegmentStart _n64ddSegmentStart; do
        addr="$("$NM" "$ELF" | awk -v s="$sym" '$3 == s { print $1 }')"
        [[ -n "$addr" ]] || die "symbol $sym not found in the decomp ELF"
        echo "#define OOT_SYM_${sym} 0x${addr}u"
    done
} > RecompiledFuncs/oot_symbols.h
{
    echo "// Generated by tools/generate.sh: the ROM the recompiled code is for."
    echo "#pragma once"
    echo "#define OOT_ROM_XXH3 0x${XXH3}ULL"
    echo "#define OOT_GAME_ID \"$GAME_ID\""
    echo "#define OOT_ROM_NAME \"$NAME\""
} > RecompiledFuncs/oot_version.h

echo "==> Recompiling RSP microcode"
python3 tools/version_config.py rsp "$EXTRACTED" "$TOOLS_BUILD"
"$TOOLS_BUILD/RSPRecomp" "$TOOLS_BUILD/aspMain.toml"
"$TOOLS_BUILD/RSPRecomp" "$TOOLS_BUILD/njpgdspMain.toml"

keep_unchanged RecompiledFuncs "$PREV/RecompiledFuncs"
keep_unchanged rsp "$PREV/rsp"
rm -rf "$PREV"

echo "==> Done: code generated for $NAME. Now build the port:"
echo "    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release"
echo "    cmake --build build"
