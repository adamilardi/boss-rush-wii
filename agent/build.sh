#!/usr/bin/env bash
# Build the Wii network agent (agent/boot.dol) through the devkitPro
# wii_rules, exactly like the game. Needs devkitPPC + libogc + libfat.
set -euo pipefail
cd "$(dirname "$0")"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export DEVKITPPC="${DEVKITPPC:-$DEVKITPRO/devkitPPC}"
export PATH="$DEVKITPPC/bin:$DEVKITPRO/tools/bin:$PATH"
make clean
make
ls -la boot.dol
