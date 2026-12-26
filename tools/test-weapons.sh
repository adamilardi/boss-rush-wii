#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp)
trap 'rm -f "$out"' EXIT
gcc -O2 -Itools/sim -Isource -o "$out" tools/sim/weapons_test.c tools/sim/art_stub.c \
    source/{game,input,weapons,weapon_mesh,gfx,park_world,megajaw_mesh,boss_park}.c -lm
"$out"
gcc -O2 -Itools/sim -Isource -o "$out" tools/sim/park_test.c tools/sim/art_stub.c \
    source/{game,weapons,weapon_mesh,gfx,park_world,megajaw_mesh}.c -lm
"$out"
gcc -O2 -Itools/sim -Isource -o "$out" tools/sim/stage_test.c tools/sim/art_stub.c \
    source/{game,input,weapons,weapon_mesh,gfx,park_world,megajaw_mesh}.c -lm
"$out"
