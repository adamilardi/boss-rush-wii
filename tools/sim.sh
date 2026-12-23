#!/usr/bin/env bash
# Native balance sim (no Wii needed): tools/sim.sh <boss index> <seeds> [players]
set -euo pipefail
cd "$(dirname "$0")/.."
gcc -O2 -w -Itools/sim -Isource -o /tmp/boss-sim tools/sim/sim.c tools/sim/art_stub.c source/game.c source/weapons.c source/gfx.c source/park_world.c source/megajaw_mesh.c source/bosses.c source/boss_*.c -Wl,--wrap=game_damage_team -lm
/tmp/boss-sim "$@"
