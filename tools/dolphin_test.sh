#!/usr/bin/env bash
# Boots a .dol in Dolphin under Xvfb and grabs screenshots every N seconds.
# Usage: tools/dolphin_test.sh <file.dol> <seconds> <interval> <outprefix>
set -u
DOL=$1; SECS=${2:-60}; EVERY=${3:-10}; OUT=${4:-test-out/shot}
DISP=:77
pgrep -f "Xvfb $DISP" >/dev/null || { Xvfb $DISP -screen 0 800x600x24 >/tmp/xvfb77.log 2>&1 & sleep 1; }
export DISPLAY=$DISP LIBGL_ALWAYS_SOFTWARE=1
mkdir -p /tmp/dolphin-user "$(dirname "$OUT")"
timeout $((SECS + 5)) dolphin-emu-nogui -u /tmp/dolphin-user -p x11 -v OGL -a HLE \
  -C Dolphin.Analytics.PermissionAsked=True -C SYSCONF.IPL.AR=False -C GFX.Settings.AspectRatio=2 \
  -C Dolphin.Display.RenderWindowWidth=640 -C Dolphin.Display.RenderWindowHeight=480 \
  -C Dolphin.Display.RenderWindowXPos=0 -C Dolphin.Display.RenderWindowYPos=0 \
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
