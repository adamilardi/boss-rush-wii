#!/usr/bin/env bash
# Boots a .dol in Dolphin under Xvfb and records a short clip with ffmpeg x11grab.
# Usage: tools/dolphin_clip.sh <file.dol> <start_secs> <clip_secs> <out.mp4> [fps]
set -u
DOL=$1; START=$2; LEN=$3; OUT=$4; FPS=${5:-20}
DISP=:77
pgrep -f "Xvfb $DISP" >/dev/null || { Xvfb $DISP -screen 0 800x600x24 >/tmp/xvfb77.log 2>&1 & sleep 1; }
export DISPLAY=$DISP LIBGL_ALWAYS_SOFTWARE=1
mkdir -p /tmp/dolphin-user "$(dirname "$OUT")"
timeout $((START + LEN + 8)) dolphin-emu-nogui -u /tmp/dolphin-user -p x11 -v OGL -a HLE \
  -C Dolphin.Analytics.PermissionAsked=True -C SYSCONF.IPL.AR=False -C GFX.Settings.AspectRatio=2 \
  -C Dolphin.Display.RenderWindowWidth=640 -C Dolphin.Display.RenderWindowHeight=480 \
  -C Dolphin.Display.RenderWindowXPos=0 -C Dolphin.Display.RenderWindowYPos=0 \
  -e "$DOL" > /tmp/dolphin-clip.log 2>&1 &
PID=$!
sleep "$START"
ffmpeg -loglevel error -y -f x11grab -framerate "$FPS" -video_size 640x480 -i "$DISP+0,0" -t "$LEN" \
  -vf "crop=624:464:8:8,scale=480:-2" -c:v libx264 -preset slow -crf 30 -pix_fmt yuv420p -movflags +faststart -an "$OUT"
kill $PID 2>/dev/null; wait $PID 2>/dev/null
ls -l "$OUT"
