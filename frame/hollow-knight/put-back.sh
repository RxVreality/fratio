#!/bin/sh
# Undo Wide Mode for Hollow Knight on this Frame: removes the mod's files, puts back anything it replaced, the game's
# screen settings, and Steam's screen size and launch options for the game.
APP=367520
WM=$HOME/fratio; HKW=$WM/hollow-knight; STATE=$HKW/state
J="env -u LD_LIBRARY_PATH -u LD_PRELOAD python3 -I $WM/steamjs.py"
[ -f "$STATE/gamedir" ] || { echo "Nothing to put back."; exit 0; }
if pgrep -f "[h]ollow_knight" >/dev/null; then echo "Close Hollow Knight first."; exit 3; fi
G=$(cat "$STATE/gamedir")
# Files the mod added, plus what BepInEx made by itself (cache, logs, plugin settings).
while read -r f; do rm -f "$G/$f"; done < "$STATE/added.txt"
rm -rf "$G/BepInEx" "$G/doorstop_config.ini" "$G/winhttp.dll" "$G/libdoorstop.so" "$G/run_bepinex.sh" "$G/.doorstop_version"
[ -d "$STATE/originals" ] && cp -rp "$STATE/originals/." "$G/"
if [ -f "$STATE/prefs.orig" ]; then cp -p "$STATE/prefs.orig" "$(cat "$STATE/prefs_path")"; fi
RES=$(sed -n 's/^res=//p' "$STATE/steam.orig" | tr -d '"'); OPTS=$(sed -n 's/^opts=//p' "$STATE/steam.orig")
[ -z "$RES" ] && RES=Default
$J "SteamClient.Apps.SetAppResolutionOverride($APP, \"$RES\")" >/dev/null
$J "SteamClient.Apps.SetAppLaunchOptions($APP, $OPTS)" >/dev/null 2>&1 || $J "SteamClient.Apps.SetAppLaunchOptions($APP, \"\")" >/dev/null
sh "$WM/fratio-watch.sh" tidy   # the Frame-wide stretch setting, in case a run was cut off before putting it back
mv "$STATE" "$HKW/state.undone.$(date +%Y%m%d-%H%M%S)"
echo "Hollow Knight is back to normal."
