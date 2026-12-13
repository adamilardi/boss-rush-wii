#!/usr/bin/env bash
# Hardware-close Dolphin run: same screenshots as dolphin_test.sh, but with
# accuracy settings instead of speed settings, to surface timing/audio bugs
# that the fast profile hides. Usage:
#   tools/dolphin_hwtest.sh <file.dol> <seconds> <interval> <outprefix> [jit|interp]
#
# What changes vs dolphin_test.sh, and why:
#   -a LLE                    low-level DSP emulation: the Wii audio mixer
#                             (ASND voices, loop seams, voice stealing) runs
#                             through the emulated DSP instead of a high-level
#                             shortcut. This is the setting that matters most
#                             for checking music/SFX levels and glitches.
#   GPUDeterminismMode=2      GPU work is synchronized deterministically
#                             (full mode): frame pacing follows the emulated
#                             GPU/CPU sync points instead of racing ahead.
#   Core.SyncOnSkipIdle=False CPU does not skip ahead when the game idles at
#                             VI; busy-wait loops cost real emulated time.
#   CPUCore: jit (default) uses the JIT with the sync modes above. "interp"
#                             switches to the CPU interpreter (CPUCore=2):
#                             timing-faithful but slower than real time.
# Measured on the dev host (Kraken demo): accurate-jit runs at roughly
# half wall-clock speed, interp at roughly quarter speed. That slowdown is
# the host struggling with determinism sync, not the game - present-rate
# (the FPS readout) drops accordingly. Use short runs; watch for hangs,
# audio glitches and wrong-speed behaviour, not lap times.
# Still NOT hardware: no Wii Remote IR/BT latency or rumble (use Dolphin's
# Bluetooth passthrough with a real remote + sensor bar for that), the JIT at
# 100% never reproduces a real 486 MHz Broadway's speed ceiling, and the host
# audio backend adds its own latency. For those, boot the .dol on a real Wii
# from the SD card zip (dist/../boss-rush-wii-sd.zip -> SD:/apps/bossrush/).
set -u
DOL=$1; SECS=${2:-60}; EVERY=${3:-10}; OUT=${4:-test-out/hwshot}; MODE=${5:-jit}
DISP=:77
pgrep -f "Xvfb $DISP" >/dev/null || { Xvfb $DISP -screen 0 800x600x24 >/tmp/xvfb77.log 2>&1 & sleep 1; }
export DISPLAY=$DISP LIBGL_ALWAYS_SOFTWARE=1
mkdir -p /tmp/dolphin-user "$(dirname "$OUT")"
CPUCORE=1
[ "$MODE" = "interp" ] && CPUCORE=2
timeout $((SECS + 10)) dolphin-emu-nogui -u /tmp/dolphin-user -p x11 -v OGL -a LLE \
  -C Dolphin.Analytics.PermissionAsked=True -C SYSCONF.IPL.AR=False -C GFX.Settings.AspectRatio=2 \
  -C Dolphin.Display.RenderWindowWidth=640 -C Dolphin.Display.RenderWindowHeight=480 \
  -C Dolphin.Display.RenderWindowXPos=0 -C Dolphin.Display.RenderWindowYPos=0 \
  -C Core.GPUDeterminismMode=2 -C Core.SyncOnSkipIdle=False -C Core.CPUCore=$CPUCORE \
  -e "$DOL" > "${OUT}-dolphin.log" 2>&1 &
PID=$!
for ((t = EVERY; t <= SECS; t += EVERY)); do
  sleep "$EVERY"
  kill -0 $PID 2>/dev/null || { echo "dolphin exited early at ~${t}s"; break; }
  if command -v import >/dev/null 2>&1; then
    import -window root -crop 640x480+0+0 "${OUT}-$(printf %03d $t).png"
  else
    scrot -a 0,0,640,480 "${OUT}-$(printf %03d $t).png"
  fi
done
kill $PID 2>/dev/null; wait $PID 2>/dev/null
echo done
