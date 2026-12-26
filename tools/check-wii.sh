#!/usr/bin/env bash
# Isolated builds prevent stale AUTOPLAY objects from entering the retail DOL.
set -euo pipefail
cd "$(dirname "$0")/.."
export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
export DEVKITPPC=${DEVKITPPC:-$DEVKITPRO/devkitPPC}
export PATH="$DEVKITPRO/tools/bin:$PATH"
bash tools/test-weapons.sh
mkdir -p dist
work=$(mktemp -d wii-check-XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
build_variant() {
    local name=$1 flags=$2
    make -j"${JOBS:-4}" BUILD="$work" TARGET="$work/$name" EXTRA_CFLAGS="$flags"
    test -s "$work/$name.dol"
    cp "$work/$name.dol" "dist/$name.dol"
}
build_variant boot ""
rm -f "$work"/*.o "$work"/*.d
build_variant boss-rush-demo-park-4p "-DAUTOPLAY -DAUTOPLAY_BOSS=4 -DAUTOPLAY_PLAYERS=4"
