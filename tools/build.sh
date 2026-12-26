#!/usr/bin/env bash
# Builds boot.dol (release) and boss-rush-demo.dol (autoplay test build),
# then packs the SD-card zip. Usage: tools/build.sh [output.zip]
set -euo pipefail
cd "$(dirname "$0")/.."
export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
export DEVKITPPC=${DEVKITPPC:-$DEVKITPRO/devkitPPC}
export PATH=$DEVKITPRO/tools/bin:$PATH
ZIP=${1:-$(pwd)/../boss-rush-wii-sd.zip}
mkdir -p dist
make clean >/dev/null
make EXTRA_CFLAGS=-DAUTOPLAY
cp boss-rush.dol dist/boss-rush-demo.dol            # bots fight the Kraken
make clean >/dev/null
make EXTRA_CFLAGS="-DAUTOPLAY -DAUTOPLAY_BOSS=1"
cp boss-rush.dol dist/boss-rush-demo-megajaw.dol    # bots fight Megajaw
make clean >/dev/null
make EXTRA_CFLAGS="-DAUTOPLAY -DAUTOPLAY_BOSS=2"
cp boss-rush.dol dist/boss-rush-demo-grindz.dol     # bots fight Old Man Grindz
make clean >/dev/null
make EXTRA_CFLAGS="-DAUTOPLAY -DAUTOPLAY_BOSS=3"
cp boss-rush.dol dist/boss-rush-demo-robot.dol      # bots drive Street Sweep and fight the Mega Robot
touch source/main.c
make EXTRA_CFLAGS="-DAUTOPLAY -DAUTOPLAY_BOSS=4"
cp boss-rush.dol dist/boss-rush-demo-park.dol      # bots walk Corona Park: vendors to the shark
touch source/main.c
make EXTRA_CFLAGS="-DAUTOPLAY -DAUTOPLAY_BOSS=6"
cp boss-rush.dol dist/boss-rush-demo-bagel.dol     # bots play Forest Hills Bagel Invasion
touch source/main.c
make EXTRA_CFLAGS="-DAUTOPLAY -DAUTOPLAY_BOSS=7"
cp boss-rush.dol dist/boss-rush-demo-produce.dol   # bots play Hunts Point Grouch
make clean >/dev/null
make EXTRA_CFLAGS="-DAUTOPLAY -DAUTOPLAY_BOSS=8"   # 8 = BOSS_COUNT = BOSS RUSH entry
cp boss-rush.dol dist/boss-rush-demo-rush.dol
make clean >/dev/null
make
cp boss-rush.dol dist/boot.dol
cp boss-rush.dol sd/apps/bossrush/boot.dol
rm -f "$ZIP"
(cd sd && zip -r -X "$ZIP" apps/bossrush/boot.dol apps/bossrush/meta.xml apps/bossrush/icon.png)
echo "built: dist/boot.dol dist/boss-rush-demo.dol $ZIP"
