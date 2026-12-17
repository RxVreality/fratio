#!/bin/sh
# Wide Mode for games that already draw wide screens by themselves, with no mod (Risk of Rain 2, BioShock Infinite).
# It gives the game a WxH screen (Steam's per-game resolution), starts the panel helper through wide-run.sh, and
# changes the screen size the game saved in its own settings, if it saved one. Everything is written down first.
#   sh builtin.sh install <appid> [WxH]     default 2560x720 (32:9)
#   sh builtin.sh undo    <appid>           puts all of it back
#   sh builtin.sh check   <appid>           what's set now and what the last run left in the logs
CMD=$1; APP=$2; SIZE=${3:-2560x720}; W=${SIZE%x*}; H=${SIZE#*x}
[ -n "$APP" ] || { echo "usage: sh builtin.sh install|undo|check <appid> [WxH]"; exit 1; }
WM=$HOME/fratio; GW=$WM/builtin/$APP; STATE=$GW/state
STEAM=$HOME/.local/share/Steam
J="env -u LD_LIBRARY_PATH -u LD_PRELOAD python3 -I $WM/steamjs.py"
OPTS="new Promise(r=>{const h=SteamClient.Apps.RegisterForAppDetails($APP,d=>{h.unregister();r(d.strLaunchOptions)});setTimeout(()=>r(null),5000)})"
SCREEN="python3 -I $WM/builtin/gamescreen.py"
mkdir -p "$GW"
say() { echo "$*"; echo "$(date '+%F %T') $*" >> "$GW/log.txt"; }

# Where the game is installed (any Steam library, SD card included) and its Proton prefix.
G=""; NAME=""
for lib in $(sed -n 's/.*"path"[[:space:]]*"\(.*\)".*/\1/p' "$STEAM/steamapps/libraryfolders.vdf" 2>/dev/null) "$STEAM"; do
  M="$lib/steamapps/appmanifest_$APP.acf"
  if [ -f "$M" ]; then
    d=$(sed -n 's/.*"installdir"[[:space:]]*"\(.*\)".*/\1/p' "$M"); NAME=$(sed -n 's/.*"name"[[:space:]]*"\(.*\)".*/\1/p' "$M")
    G="$lib/steamapps/common/$d"; LIB=$lib; break
  fi
done
[ -n "$G" ] && [ -d "$G" ] || { say "app $APP is not installed on this Frame."; exit 2; }
PFX="$LIB/steamapps/compatdata/$APP/pfx"; [ -d "$PFX" ] || PFX="$STEAM/steamapps/compatdata/$APP/pfx"
running() { pgrep -af "common[/\\\\]$d[/\\\\]" | grep -v -E "builtin.sh|pgrep" >/dev/null; }

case "$CMD" in
install)
  say "$NAME ($APP): $G"
  running && { say "$NAME is running: close it first."; exit 3; }
  mkdir -p "$STATE"
  # 1. The screen size the game saved in its own settings, if any.
  $SCREEN save "$APP" "$G" "$PFX" "$STATE/screen.json" | sed 's/^/  /'
  $SCREEN set "$APP" "$G" "$PFX" "$W" "$H" | sed 's/^/  /'
  # 2. Steam: the screen size the game is given, and the launch options that start the panel helper.
  if [ ! -f "$STATE/steam.orig" ]; then
    { echo "res=$($J "SteamClient.Apps.GetResolutionOverrideForApp($APP)")"; echo "opts=$($J "$OPTS")"; } > "$STATE/steam.orig"
  fi
  say "Steam before: $(tr '\n' ' ' < "$STATE/steam.orig")"
  $J "SteamClient.Apps.SetAppResolutionOverride($APP, \"${W}x${H}\")" >/dev/null
  $J "SteamClient.Apps.SetAppLaunchOptions($APP, \"FRATIO=${W}x${H} $WM/fratio-run.sh %command%\")" >/dev/null
  sleep 1
  say "Steam now: res=$($J "SteamClient.Apps.GetResolutionOverrideForApp($APP)") opts=$($J "$OPTS")"
  say "Installed. Undo: sh $WM/builtin/builtin.sh undo $APP"
  ;;
undo)
  [ -f "$STATE/steam.orig" ] || { echo "$NAME: nothing to put back."; exit 0; }
  running && { echo "Close $NAME first."; exit 3; }
  $SCREEN restore "$APP" "$G" "$PFX" "$STATE/screen.json" | sed 's/^/  /'
  RES=$(sed -n 's/^res=//p' "$STATE/steam.orig" | tr -d '"'); OLD=$(sed -n 's/^opts=//p' "$STATE/steam.orig")
  [ -z "$RES" ] && RES=Default
  $J "SteamClient.Apps.SetAppResolutionOverride($APP, \"$RES\")" >/dev/null
  case "$OLD" in \"*) $J "SteamClient.Apps.SetAppLaunchOptions($APP, $OLD)" >/dev/null ;;
                 *) $J "SteamClient.Apps.SetAppLaunchOptions($APP, \"\")" >/dev/null ;; esac
  sh "$WM/fratio-watch.sh" tidy   # the Frame-wide stretch setting, in case a run was cut off before putting it back
  mv "$STATE" "$GW/state.undone.$(date +%Y%m%d-%H%M%S)"
  say "$NAME is back to normal: res=$($J "SteamClient.Apps.GetResolutionOverrideForApp($APP)") opts=$($J "$OPTS")"
  ;;
check)
  echo "== $NAME ($APP)  $G"
  echo "Wide Mode: $([ -f "$STATE/steam.orig" ] && echo on || echo off)"
  echo "Steam screen: $($J "SteamClient.Apps.GetResolutionOverrideForApp($APP)")"
  echo "launch options: $($J "$OPTS")"
  $SCREEN show "$APP" "$G" "$PFX" | sed 's/^/saved: /'
  echo "running: $(running && echo yes || echo no)   headset: $(sh "$WM/worn.sh")"
  echo "stretch setting: $(DISPLAY=:0 xprop -root GAMESCOPE_NEW_SCALING_SCALER 2>&1 | sed 's/.*= *//')"
  echo "== launcher (/tmp/wide-run-$APP.log)"; tail -5 "/tmp/wide-run-$APP.log" 2>/dev/null | cut -c1-300
  echo "== panel helper (/tmp/wide-watch-$APP.log)"; tail -20 "/tmp/wide-watch-$APP.log" 2>/dev/null | cut -c1-300
  echo "== controller handed to the game?"
  grep -a -E "app: $APP" "$STEAM/logs/controller.txt" 2>/dev/null | tail -2 | cut -c1-200
  ;;
*) echo "usage: sh builtin.sh install|undo|check <appid> [WxH]"; exit 1 ;;
esac
