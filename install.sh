#!/usr/bin/env bash
# Builds the Ocarina of Time port and installs it for Modern64.
#
#   ./install.sh path/to/oot.z64   # first install, or switch to another ROM
#   ./install.sh                   # rebuild/reinstall (reuses the ROM)
#
# Any N64 cartridge release of the game works (USA, Japan or Europe, any
# revision: see tools/versions.tsv). The game is built for that ROM.
#
# Installs to ~/.local/share/modern64/oot/ ($XDG_DATA_HOME/modern64/oot if
# set). That folder is also the game's data folder, so it holds:
#   oot                    the game
#   play.sh                launcher (or run ./play.sh from this repository)
#   oot.n64.*.z64          your ROM, as the game stores it (e.g. oot.n64.us.1.0.z64)
#   saves/                 save data
#
# You supply the ROM: it's used to generate the recompiled code (see
# tools/generate.sh) and is never committed or redistributed.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
INSTALL_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/modern64/oot"
BUILD_DIR="$ROOT/build"
die() { echo "error: $*" >&2; exit 1; }
step() { echo; echo "==> $*"; }
have() { command -v "$1" >/dev/null 2>&1; }

if [[ $# -gt 1 || "${1:-}" == "-h" || "${1:-}" == "--help" ]]; then
    sed -n '2,15p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
    exit 0
fi
ROM="${1:-}"

# --- Requirements -------------------------------------------------------------
missing=()
for tool in git make cmake python3; do
    have "$tool" || missing+=("$tool")
done
have cc || have gcc || have clang || missing+=("a C/C++ compiler (clang or gcc)")
have mips64-elf-nm || have mips-linux-gnu-nm || have mips64-linux-gnu-nm ||
    missing+=("MIPS binutils (mips64-elf or mips-linux-gnu)")
[[ ${#missing[@]} -eq 0 ]] || die "missing requirements: ${missing[*]} (see README.md)"

if [[ -n "$ROM" ]]; then
    [[ -f "$ROM" ]] || die "ROM not found: $ROM"
elif [[ ! -f "$ROOT/build-tools/rom.env" ]]; then
    die "no ROM given. Usage: ./install.sh path/to/oot.z64"
fi

cd "$ROOT"

# --- Submodules ---------------------------------------------------------------
if [[ ! -f lib/N64ModernRuntime/CMakeLists.txt || ! -f lib/rt64/CMakeLists.txt ]]; then
    step "Fetching submodules"
    git submodule update --init --recursive
fi

# --- Generate the recompiled code (checks the ROM) -----------------------------
step "Generating recompiled code"
tools/generate.sh ${ROM:+"$ROM"}

# --- Build ----------------------------------------------------------------------
step "Building the port"
if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    args=(-DCMAKE_BUILD_TYPE=Release)
    have ninja && args+=(-G Ninja)
    have clang && have clang++ && args+=(-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++)
    cmake -S "$ROOT" -B "$BUILD_DIR" "${args[@]}"
fi
cmake --build "$BUILD_DIR" --parallel

# --- Install ----------------------------------------------------------------------
step "Installing to $INSTALL_DIR"
cmake --install "$BUILD_DIR" --prefix "$INSTALL_DIR" --component oot --strip
# generate.sh has verified the ROM and recorded which one it generated for;
# store it where the game looks for it, so it starts without needing --rom.
# The name must match recomp::GameEntry::stored_filename(): the game id plus
# ".z64".
# shellcheck source=/dev/null
. "$ROOT/build-tools/rom.env"
STORED_ROM="$INSTALL_DIR/$GAME_ID.z64"
if ! cmp -s "$BASEROM" "$STORED_ROM" 2>/dev/null; then
    install -m 644 "$BASEROM" "$STORED_ROM"
fi

echo
echo "Installed for $NAME. Play with:"
echo "    ./play.sh"
echo "or  $INSTALL_DIR/play.sh"
