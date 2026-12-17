#!/bin/sh
# What Wide Mode for Hollow Knight looks like on this Frame right now, and what the last run left in the logs.
APP=367520
WM=$HOME/fratio; HKW=$WM/hollow-knight; STATE=$HKW/state
STEAM=$HOME/.local/share/Steam
J="env -u LD_LIBRARY_PATH -u LD_PRELOAD python3 -I $WM/steamjs.py"
G=$(cat "$STATE/gamedir" 2>/dev/null); KIND=$(cat "$STATE/kind" 2>/dev/null)
echo "== setup"
echo "game: ${G:-not installed by Wide Mode} ($KIND)"
echo "Steam screen: $($J "SteamClient.Apps.GetResolutionOverrideForApp($APP)")"
echo "launch options: $($J "new Promise(r=>{const h=SteamClient.Apps.RegisterForAppDetails($APP,d=>{h.unregister();r(d.strLaunchOptions)});setTimeout(()=>r(null),5000)})")"
[ -n "$G" ] && ls "$G/BepInEx/plugins" 2>/dev/null | sed 's/^/plugin: /'
P=$(cat "$STATE/prefs_path" 2>/dev/null); [ -f "$P" ] && python3 -I "$HKW/prefs.py" show "$KIND" "$P" | sed 's/^/prefs: /'
echo "== running now"
pgrep -af "[h]ollow_knight" | cut -c1-160 || echo "not running"
echo "headset: $(sh "$WM/worn.sh")"
echo "== launcher (/tmp/wide-run-$APP.log)"; tail -6 "/tmp/wide-run-$APP.log" 2>/dev/null | cut -c1-300
echo "== panel helper (/tmp/wide-watch-$APP.log)"; tail -25 "/tmp/wide-watch-$APP.log" 2>/dev/null | cut -c1-300
if [ -n "$G" ]; then
  echo "== BepInEx"; grep -a -E "Loading|Loaded|Chainloader|Error|Exception|Ultra|Resolution|resolution" "$G/BepInEx/LogOutput.log" 2>/dev/null | head -25 | cut -c1-220
fi
echo "== game log (screen)"
for L in "$HOME/.config/unity3d/Team Cherry/Hollow Knight/Player.log" \
         "$STEAM/steamapps/compatdata/$APP/pfx/drive_c/users/steamuser/AppData/LocalLow/Team Cherry/Hollow Knight/Player.log"; do
  [ -f "$L" ] && { echo "$L"; grep -a -i -E "resolution|screen|display|fullscreen|vulkan|opengl|renderer|Initialize engine" "$L" | head -12 | cut -c1-200; }
done
echo "== controller handed to the game?"
grep -a -E "activation.*$APP|$APP.*activation|app: $APP" "$STEAM/logs/controller.txt" 2>/dev/null | tail -4 | cut -c1-200
