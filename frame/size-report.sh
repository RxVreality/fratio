#!/bin/sh
# Why didn't a game draw the size Fratio gave it? Prints what the last start left behind: Fratio's launch wrapper, the
# screen follower's log, what it learned, and the size the game saved itself. Only reads; starts and changes nothing.
#   sh ~/fratio/size-report.sh <appid>        right after playing (the wrapper's log is gone after a restart)
APP=$1
case "$APP" in ''|*[!0-9]*) echo "usage: sh size-report.sh <appid>"; exit 1 ;; esac
DIR=$(dirname "$(readlink -f "$0")"); D=$DIR/app/data
STEAM=${FRATIO_STEAM_ROOT:-$HOME/.local/share/Steam}
echo "== Fratio's launch wrapper"
cat "/tmp/fratio-run-$APP.log" 2>/dev/null || echo "no log: the game wasn't started through Fratio since the Frame was turned on"
MAN=; PFX=
for lib in "$STEAM" $(sed -n 's/.*"path"[[:space:]]*"\(.*\)".*/\1/p' "$STEAM/steamapps/libraryfolders.vdf" 2>/dev/null); do
  [ -f "$lib/steamapps/appmanifest_$APP.acf" ] && MAN=$lib/steamapps/appmanifest_$APP.acf
  [ -d "$lib/steamapps/compatdata/$APP/pfx" ] && PFX=$lib/steamapps/compatdata/$APP/pfx
done
NAME=$(sed -n 's/.*"name"[[:space:]]*"\(.*\)".*/\1/p' "$MAN" 2>/dev/null)
echo "== Fratio's log about ${NAME:-$APP}"
{ [ -n "$NAME" ] && grep -F "$NAME" "$D/fratio.log" 2>/dev/null; } | tail -40
echo "== the last lines of Fratio's log"; tail -15 "$D/fratio.log" 2>/dev/null
echo "== learned (fills / inside)"; grep "^$APP/" "$D/learned.txt" 2>/dev/null || echo "nothing"
echo "== sessions (appid, start, minutes, drew, screen)"; grep "^$APP	" "$D/sessions.txt" 2>/dev/null | tail -8
echo "== on screen now"; cat "$D/live.txt" 2>/dev/null
echo "== the size the game saved"
[ -n "$PFX" ] || { echo "no Proton folder for this game"; exit 0; }
grep -a -E '^\[Software.*\]|"(Screenmanager|.*[Rr]esolution)[^"]*"=' "$PFX/user.reg" 2>/dev/null |
  awk '/^\[/ {s=$0; next} {if (s != "") print s; s=""; print "  " $0}'
U=$PFX/drive_c/users/steamuser
find "$U/AppData" "$U/Documents" "$U/Saved Games" -type f -size -2000k 2>/dev/null \
  ! -path '*/Microsoft/*' ! -path '*/Temp/*' ! -path '*/SAVEGAMES/*' | head -200 | while IFS= read -r f; do
  hits=$(grep -a -n -i -o -E '[a-z_]*(resolution|viewport[xy]|screen_?(width|height)|fullscreen)[a-z_"]* ?[:=].{0,40}|(1280|1720|2560) ?[x*] ?(720|800)' "$f" 2>/dev/null | tr -cd '[:print:]\n' | head -12)
  case "$f" in */PERSISTENT/*) ;; *) [ -n "$hits" ] || continue ;; esac   # Cairn's settings are in there, readable or not
  echo "-- ${f#"$U"/} ($(wc -c < "$f") bytes, $(date -r "$f" '+%F %T'))"
  [ -n "$hits" ] && echo "$hits"
done
