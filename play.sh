#!/usr/bin/env bash
# Runs the installed Ocarina of Time port (see install.sh).
#
#   ./play.sh                # play
#   ./play.sh --fullscreen   # any arguments are passed to the game
#
# install.sh puts a copy of this script next to the game, so it works from the
# repository or from the install folder.
set -euo pipefail

INSTALL_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/modern64/oot"

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if [[ -x "$here/oot" && -f "$here/oot" ]]; then
    game="$here/oot"
else
    game="$INSTALL_DIR/oot"
fi

if [[ ! -x "$game" ]]; then
    echo "error: the game isn't installed ($game not found). Run ./install.sh first." >&2
    exit 1
fi

# Run from the install folder so anything the game reads relative to its
# working directory is found there.
cd "$(dirname "$game")"
exec "$game" "$@"
