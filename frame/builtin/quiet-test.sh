#!/bin/sh
# Start a game from here with nobody wearing the Frame, sound muted, check the picture size and the panel helper,
# then close it through Steam and check everything was put back. Refuses if the headset is on.
#   sh quiet-test.sh <appid> [seconds to let it run, default 75]
APP=$1; RUN=${2:-75}
WM=$HOME/fratio
J="env -u LD_LIBRARY_PATH -u LD_PRELOAD python3 -I $WM/steamjs.py"
[ "$(sh "$WM/worn.sh")" = "not worn" ] || { echo "headset is on (or unknown): not starting anything"; exit 3; }
MUTED=$(wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null | grep -c MUTED)
wpctl set-mute @DEFAULT_AUDIO_SINK@ 1 && echo "sound muted (was muted: $MUTED)"
unmute() { [ "$MUTED" = 0 ] && wpctl set-mute @DEFAULT_AUDIO_SINK@ 0 && echo "sound back on"; }
trap unmute EXIT INT TERM
rm -f "/tmp/wide-watch-$APP.log.prev"; [ -f "/tmp/wide-watch-$APP.log" ] && mv "/tmp/wide-watch-$APP.log" "/tmp/wide-watch-$APP.log.prev"
echo "$(date +%T) starting $APP"
$J "SteamClient.Apps.RunGame('$APP', '', -1, 100)" >/dev/null
i=0; until grep -q -E "texel|aspect" "/tmp/wide-watch-$APP.log" 2>/dev/null || [ $i -ge 180 ]; do sleep 2; i=$((i+2)); done
echo "$(date +%T) panel helper after ${i}s:"; cut -c1-200 "/tmp/wide-watch-$APP.log" 2>/dev/null | tail -12
sleep "$RUN"
echo "== windows on the game's screen"
for d in 0 1; do DISPLAY=:$d xwininfo -root -tree 2>/dev/null | grep -E "[0-9]+x[0-9]+\+" | grep -v -E "has no name|\(\"Steam\"|steamwebhelper" | head -6 | sed "s/^/:$d /"; done
echo "stretch setting: $(DISPLAY=:0 xprop -root GAMESCOPE_NEW_SCALING_SCALER 2>&1 | sed 's/.*= *//')"
echo "$(date +%T) closing through Steam"
$J "SteamClient.Apps.TerminateApp('$APP', false)" >/dev/null
i=0; until tail -1 "/tmp/wide-watch-$APP.log" 2>/dev/null | grep -q done || [ $i -ge 60 ]; do sleep 2; i=$((i+2)); done
echo "$(date +%T) after closing (${i}s):"; tail -5 "/tmp/wide-watch-$APP.log" | cut -c1-200
echo "stretch setting: $(DISPLAY=:0 xprop -root GAMESCOPE_NEW_SCALING_SCALER 2>&1 | sed 's/.*= *//')"
echo "leftover file: $(cat /tmp/fratio-scaler.orig 2>&1 | head -1)"
echo "launcher log:"; cut -c1-200 "/tmp/wide-run-$APP.log" | head -6
