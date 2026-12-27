#!/bin/sh
# Fratio's launch wrapper (it was wide-run.sh while this was Wide Mode). The game runs the normal way, in Steam's own
# gamescope, so the controller, theater mode and the Steam menu all behave as usual. The fratio program (it starts with
# SteamVR) shapes the game's floating screen to what the game draws; this wrapper only does what has to happen as the
# game starts: a mod loader, the wake fix, the fast core.
#
# Steam launch options (Fratio's dashboard tab writes them; only games in its game book need them):
#   FRATIO=2560x720 /home/steamos/fratio/fratio-run.sh %command%
#   FRATIO      the game's screen size (Steam's resolution override for the game is set to the same size)
#   FRATIO_STYLE  stretch (default) or band, only used when the fratio program isn't running (see fratio-watch.sh);
#                 off: no screen changes (mod loader only)
#   FRATIO_WAKEFIX, FRATIO_FASTCORE  see below
# The Wide Mode names (WIDE=, WIDE_STYLE=, WIDE_WAKEFIX=, WIDE_FASTCORE=) still work.
#
# It also starts a game's mod loader if one is installed in the game's folder:
#   BepInEx for Linux (run_bepinex.sh) for native Linux games, BepInEx for Windows (winhttp.dll) under Proton.
DIR=$(dirname "$(readlink -f "$0")")
APP="${SteamAppId:-0}"
SIZE="${FRATIO:-${WIDE:-2560x720}}"
W=${SIZE%x*}; H=${SIZE#*x}
STYLE="${FRATIO_STYLE:-${WIDE_STYLE:-stretch}}"
LOG="${FRATIO_LOG_DIR:-/tmp}/fratio-run-$APP.log"   # FRATIO_LOG_DIR: only the tests set it
echo "$(date '+%F %T') start app $APP size ${W}x${H} style $STYLE" > "$LOG"
echo "command: $*" >> "$LOG"

# The game's install folder: the LAST argument inside steamapps/common/<folder> (Proton and the Steam Linux Runtime
# live in steamapps/common too, but come before the game's own program).
GAMEDIR=""
for a in "$@"; do
  case "$a" in
    */steamapps/common/Proton*|*/steamapps/common/SteamLinuxRuntime*|*/steamapps/common/Steamworks*) ;;
    */steamapps/common/*)
      rest=${a#*/steamapps/common/}; GAMEDIR="${a%%/steamapps/common/*}/steamapps/common/${rest%%/*}" ;;
  esac
done
[ -z "$GAMEDIR" ] && [ -d "$PWD" ] && case "$PWD" in */steamapps/common/*) GAMEDIR="$PWD" ;; esac
echo "game folder: ${GAMEDIR:-unknown}" >> "$LOG"

# The screen: the fratio program follows the game by itself. Only if it isn't running (not installed, or SteamVR
# didn't start it), the old per-game helper does it for this game. It runs as its own user service, outside the game's
# process group: Steam kills everything in that group when a game quits from its own menu, which on 2026-12-11 killed
# the helper before it could put the stretch setting back.
if pgrep -x fratio >/dev/null 2>&1; then
  echo "screen: the fratio program follows this game" >> "$LOG"
elif [ "$STYLE" != off ] && [ "$APP" != 0 ]; then
  echo "screen: fratio isn't running, so fratio-watch.sh looks after this game" >> "$LOG"
  if ! env -u LD_PRELOAD -u LD_LIBRARY_PATH systemd-run --user --collect --quiet --unit="fratio-watch-$APP-$$" \
       "$DIR/fratio-watch.sh" "$APP" "$W" "$H" "$STYLE" "$$" >> "$LOG" 2>&1; then
    echo "systemd-run failed, starting the helper in the game's group" >> "$LOG"
    env -u LD_PRELOAD -u LD_LIBRARY_PATH setsid nohup "$DIR/fratio-watch.sh" "$APP" "$W" "$H" "$STYLE" "$$" >/dev/null 2>&1 &
  fi
fi

PROTON=0
for a in "$@"; do case "$a" in */proton|*/proton\ *|*/Proton*/proton) PROTON=1 ;; esac; done

# The game's engine, from its files, and the size on its own command line, so it draws the size Fratio gives it even
# if it saved another one. The same rules as engine_of() in app/fratio.py.
#   FRATIO_ENGINE_ARGS  auto (default);  0 off
has() { for f in "$@"; do [ -e "$f" ] && return 0; done; return 1; }
engine_of() {
  d=$1
  [ -n "$d" ] && [ -d "$d" ] || return 0
  if has "$d"/UnityPlayer.dll "$d"/UnityPlayer.so "$d"/*_Data/globalgamemanagers; then echo unity; return 0; fi
  if has "$d"/Engine/Binaries "$d"/Engine/Config "$d"/*/Binaries/Win64/*-Shipping.exe; then echo unreal; return 0; fi
  if has "$d"/bin/engine.dll "$d"/bin/engine.so "$d"/bin/engine_client.so "$d"/game/bin/win64/engine2.dll; then echo source; return 0; fi
  for p in "$d"/*.pck; do  # Godot: game.pck next to game.exe (other engines' .pck files are sound banks)
    [ -e "$p" ] && has "${p%.pck}.exe" "${p%.pck}.x86_64" "${p%.pck}.arm64" && { echo godot; return 0; }
  done
  return 0
}
EA="${FRATIO_ENGINE_ARGS:-auto}"
ENGINE=$(engine_of "$GAMEDIR")
if [ "$EA" != 0 ] && [ -n "$ENGINE" ]; then
  case "$ENGINE" in
    unity)  set -- "$@" -screen-width "$W" -screen-height "$H" -screen-fullscreen 1 ;;
    unreal) set -- "$@" "-ResX=$W" "-ResY=$H" ;;
    source) set -- "$@" -w "$W" -h "$H" ;;
    godot)  set -- "$@" --resolution "${W}x${H}" ;;
  esac
  echo "engine: $ENGINE, size ${W}x${H} added to its command line" >> "$LOG"
else
  echo "engine: ${ENGINE:-not one Fratio knows}${ENGINE:+ (size on its command line off)}" >> "$LOG"
fi

# A game in the game book may need its saved screen size written again at every start (see at_start in app/fratio.py).
# Given 10 seconds at most, and the game starts whatever happens here.
if [ "$STYLE" != off ] && [ -f "$DIR/app/fratio.py" ] && grep -q "\"appid\": $APP," "$DIR/app/games.json" 2>/dev/null; then
  env -u LD_PRELOAD -u LD_LIBRARY_PATH timeout 10 python3 -I "$DIR/app/fratio.py" launch "$APP" "${W}x${H}" >> "$LOG" 2>&1 ||
    echo "saved size: couldn't be checked" >> "$LOG"
fi

# Fast core (perf/fastcore.sh): for CPU-bound games listed in perf/fastcore.list (one appid a line), keep the game's
# main thread alone on the Frame's fastest core. Risk of Rain 2 in a run: 37 -> 44 fps (2026-12-12).
#   FRATIO_FASTCORE  auto (default) on for listed games;  1 always;  0 off
FC="${FRATIO_FASTCORE:-${WIDE_FASTCORE:-auto}}"
EXE0=""
for a in "$@"; do case "$a" in *.exe|*.EXE) EXE0=$a ;; esac; done
if [ "$APP" != 0 ] && [ -n "$EXE0" ] && [ "$FC" != 0 ] && [ -f "$DIR/perf/fastcore.sh" ] && \
   { [ "$FC" = 1 ] || grep -qx "$APP" "$DIR/perf/fastcore.list" 2>/dev/null; }; then
  env -u LD_PRELOAD -u LD_LIBRARY_PATH systemd-run --user --collect --quiet --unit="fastcore-$APP-$$" \
    sh "$DIR/perf/fastcore.sh" "$APP" "${EXE0##*/}" >> "$LOG" 2>&1 && echo "fast core: on (log /tmp/fastcore-$APP.log)" >> "$LOG"
fi

# Wake fix for 32-bit Windows games (wakefix/wakefix.c). Without it such games can freeze for exactly 5 seconds at a
# time on the Frame, or hang, because a wake-up between two of the game's threads gets lost (measured in BioShock
# Infinite, 2026-12-12: frozen about half the time without it, no freezes with it).
#   FRATIO_WAKEFIX  auto (default) on when the game's .exe is a 32-bit program;  1 always on;  0 off
EXE=""
for a in "$@"; do case "$a" in *.exe|*.EXE) EXE=$a ;; esac; done
is32() {
  [ -f "$1" ] || return 1
  off=$(od -An -tu4 -j60 -N4 "$1" 2>/dev/null | tr -d ' '); [ -n "$off" ] || return 1
  [ "$(od -An -tx2 -j$((off + 4)) -N2 "$1" 2>/dev/null | tr -d ' ')" = 014c ]
}
FIX="${FRATIO_WAKEFIX:-${WIDE_WAKEFIX:-auto}}"
if [ "$PROTON" = 1 ] && [ "$FIX" != 0 ] && [ "$FIX" != off ] && [ -f "$DIR/wakefix/wakefix.so" ]; then
  if [ "$FIX" = 1 ] || is32 "$EXE"; then
    export LD_PRELOAD="$DIR/wakefix/wakefix.so${LD_PRELOAD:+:$LD_PRELOAD}"
    echo "wake fix: on ($([ "$FIX" = 1 ] && echo asked for || echo 32-bit game))" >> "$LOG"
  else
    echo "wake fix: not needed (64-bit game)" >> "$LOG"
  fi
else
  echo "wake fix: off" >> "$LOG"
fi

if [ -n "$GAMEDIR" ] && [ -f "$GAMEDIR/winhttp.dll" ] && [ "$PROTON" = 1 ]; then
  export WINEDLLOVERRIDES="winhttp=n,b${WINEDLLOVERRIDES:+;$WINEDLLOVERRIDES}"
  echo "mod loader: BepInEx for Windows (WINEDLLOVERRIDES=$WINEDLLOVERRIDES)" >> "$LOG"
  exec "$@"
fi
if [ -n "$GAMEDIR" ] && [ -f "$GAMEDIR/run_bepinex.sh" ] && [ "$PROTON" = 0 ]; then
  echo "mod loader: BepInEx for Linux (run_bepinex.sh)" >> "$LOG"
  # run_bepinex.sh slots itself in right before the game's program (inside Steam's runtime), using $PWD to find it.
  cd "$GAMEDIR" && exec "$GAMEDIR/run_bepinex.sh" "$@"
fi
echo "mod loader: none" >> "$LOG"
exec "$@"
