#!/bin/sh
# fratio-watch.sh <appid> <W> <H> <style> <pid>: reshape the game's floating screen while <pid> (the game) runs, then
# put everything back. The fallback for when the fratio program isn't running: fratio-run.sh starts it only then.
# (It was wide-watch.sh while this was Wide Mode.) Log: /tmp/fratio-watch-<appid>.log
# fratio-watch.sh tidy: only put the stretch setting back if a run was cut off before it could.
#
# Steam's gamescope draws every library game into one 16:9 picture (1280x720 on the Frame) and makes the game's panel
# from that picture, so a 32:9 game gets black above and below it. Two ways round it, both leave the game in Steam's
# own gamescope (controller, theater mode and the Steam menu stay normal):
#   stretch  tell gamescope to stretch the game to fill the picture (squeezing it sideways), then tell SteamVR each
#            texel of that panel is W/H / (16/9) times as wide as it is tall, which un-squeezes it: a 32:9 panel.
#   band     leave the picture alone and make gamescope's black backing see-through.
APP=$1; W=$2; H=$3; STYLE=$4; GAMEPID=$5
DIR=$(dirname "$(readlink -f "$0")")
# The stretch setting is one for the whole Frame, so its value from before any wide game is kept here until it is put
# back. If a run is cut off (2026-12-11: Steam killed the helper when Hollow Knight quit from its own menu, and every
# game stayed stretched), the next start or "tidy" finds this file and puts that value back.
ORIGFILE=/tmp/fratio-scaler.orig   # the fratio program reads the same note
[ -f /tmp/wide-mode-scaler.orig ] && [ ! -f "$ORIGFILE" ] && mv /tmp/wide-mode-scaler.orig "$ORIGFILE"
[ "$APP" = tidy ] && { STYLE=stretch; APP=tidy; }
LOG="/tmp/fratio-watch-$APP.log"
KEY="valve.steam.desktopgame.$APP"
SCALER=GAMESCOPE_NEW_SCALING_SCALER
exec >> "$LOG" 2>&1
say() { echo "$(date +%T) $*"; }
panel() { "$DIR/widepanel" "$@" 2>&1; }
say "watch app $APP ${W}x${H} style $STYLE game pid $GAMEPID"

# Steam's own X display: the one whose root carries GAMESCOPE_FOCUSED_APP.
SD=""
for d in :0 :1 :2; do
  if DISPLAY=$d xprop -root GAMESCOPE_FOCUSED_APP 2>/dev/null | grep -q "="; then SD=$d; break; fi
done
[ -z "$SD" ] && SD=:0
say "Steam display $SD"
getscaler() { DISPLAY=$SD xprop -root $SCALER 2>/dev/null | sed -n 's/.*= *//p'; }
setscaler() { DISPLAY=$SD xprop -root -f $SCALER 32c -set $SCALER "$1"; }
if [ -f "$ORIGFILE" ]; then
  ORIG_SCALER=$(cat "$ORIGFILE"); [ "$ORIG_SCALER" = none ] && ORIG_SCALER=""
  say "a cut-off run left the stretch setting on; the value from before it is ${ORIG_SCALER:-none set} (now $(getscaler))"
else
  ORIG_SCALER=$(getscaler)
  echo "${ORIG_SCALER:-none}" > "$ORIGFILE"
fi
say "scaler before: ${ORIG_SCALER:-none set}"

# Texel aspect that turns the 16:9 picture back into the game's shape.
[ "$APP" != tidy ] && ASPECT=$(awk -v w="$W" -v h="$H" 'BEGIN { printf "%.4f", (w / h) / (16 / 9) }')

cleanup() {
  if [ "$STYLE" = stretch ]; then
    if [ -n "$ORIG_SCALER" ]; then setscaler "$ORIG_SCALER"; else DISPLAY=$SD xprop -root -remove $SCALER; fi
    rm -f "$ORIGFILE"
    say "scaler put back: $(getscaler)"
  fi
  if [ "$STYLE" = band ]; then gamescopectl vr_transparent_backing 0 >/dev/null 2>&1; say "backing black again"; fi
  say "done"
  exit 0
}
trap cleanup INT TERM HUP
[ "$APP" = tidy ] && cleanup

alive() { kill -0 "$GAMEPID" 2>/dev/null; }

# One SteamVR connection for the whole session: widepanel waits for the game's panel, sets the stretch (its on-up
# command, so nothing changes before the panel exists), un-squeezes and widens the panel once, re-asserts the shape
# and exits when the panel goes or the game ends. Until 2026-12-12 this script ran widepanel twice every 2 s, and
# every run was a new SteamVR app: it reloaded the controller bindings 125 times a minute.
UP=/tmp/fratio-watch-$APP.up; rm -f "$UP"
if [ "$STYLE" = stretch ]; then
  ONUP="DISPLAY=$SD xprop -root -f $SCALER 32c -set $SCALER 4; touch $UP"; A=$ASPECT
else
  ONUP="gamescopectl vr_transparent_backing 1 >/dev/null 2>&1; touch $UP"; A=0
fi
"$DIR/widepanel" watch "$KEY" "$A" "$GAMEPID" "$ONUP" &
WP=$!
trap 'kill $WP 2>/dev/null; cleanup' INT TERM HUP

fights=0; said=0
while kill -0 $WP 2>/dev/null; do
  sleep 2
  [ -f "$UP" ] || continue
  if [ $said = 0 ]; then said=1; [ "$STYLE" = stretch ] && say "scaler stretch: $(getscaler)"; [ "$STYLE" = band ] && say "backing see-through"; fi
  if [ "$STYLE" = stretch ]; then
    s=$(getscaler)
    if [ "$s" != 4 ]; then fights=$((fights + 1)); say "scaler changed to '${s}' by someone else (time $fights), setting stretch again"; setscaler 4; fi
  fi
done
wait $WP 2>/dev/null; say "panel watcher finished (exit $?)"
rm -f "$UP"
cleanup
