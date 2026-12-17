#!/bin/sh
# Wide Mode for Hollow Knight on this Frame: p1xel8ted's "Hollow Knight Ultra-Wide" (BepInEx) + a 2560x720 screen.
# Everything it changes is written down first; ~/fratio/hollow-knight/put-back.sh undoes all of it.
#   sh install.sh [WxH]      default 2560x720 (32:9)
APP=367520
SIZE=${1:-2560x720}; W=${SIZE%x*}; H=${SIZE#*x}
WM=$HOME/fratio; HKW=$WM/hollow-knight; STATE=$HKW/state
STEAM=$HOME/.local/share/Steam
J="env -u LD_LIBRARY_PATH -u LD_PRELOAD python3 -I $WM/steamjs.py"
mkdir -p "$STATE"
say() { echo "$*"; echo "$(date '+%F %T') $*" >> "$HKW/install_log.txt"; }

# Where Hollow Knight is installed (any Steam library, SD card included).
G=""
for lib in $(sed -n 's/.*"path"[[:space:]]*"\(.*\)".*/\1/p' "$STEAM/steamapps/libraryfolders.vdf" 2>/dev/null) "$STEAM"; do
  if [ -f "$lib/steamapps/appmanifest_$APP.acf" ]; then
    d=$(sed -n 's/.*"installdir"[[:space:]]*"\(.*\)".*/\1/p' "$lib/steamapps/appmanifest_$APP.acf")
    G="$lib/steamapps/common/$d"; MANIFEST="$lib/steamapps/appmanifest_$APP.acf"; LIB=$lib; break
  fi
done
if [ -z "$G" ] || [ ! -d "$G" ]; then say "Hollow Knight is not installed on this Frame."; exit 2; fi
say "Hollow Knight: $G (build $(sed -n 's/.*"buildid"[[:space:]]*"\(.*\)".*/\1/p' "$MANIFEST"))"
if pgrep -f "[h]ollow_knight" >/dev/null; then say "Hollow Knight is running: close it first."; exit 3; fi

if [ -f "$G/hollow_knight.x86_64" ]; then KIND=native; PKG=$WM/pkg/hk_native.tar.gz
elif [ -f "$G/hollow_knight.exe" ]; then KIND=proton; PKG=$WM/pkg/hk_proton.tar.gz
else say "Can't tell which Hollow Knight this is (no hollow_knight.x86_64 or .exe)."; exit 4; fi
say "build type: $KIND"
echo "$G" > "$STATE/gamedir"; echo "$KIND" > "$STATE/kind"

# 1. The mod's files. Note what's added; back up anything it would replace (normally nothing).
if [ ! -f "$STATE/added.txt" ]; then
  : > "$STATE/added.txt"; mkdir -p "$STATE/originals"
  tar -tzf "$PKG" | while read -r f; do
    case "$f" in */) continue ;; esac
    if [ -e "$G/$f" ]; then mkdir -p "$STATE/originals/$(dirname "$f")"; cp -p "$G/$f" "$STATE/originals/$f"; echo "replaced: $f" >> "$HKW/install_log.txt"
    else echo "$f" >> "$STATE/added.txt"; fi
  done
fi
tar -xzf "$PKG" -C "$G" && say "mod files in place ($(wc -l < "$STATE/added.txt") added)"
[ -f "$G/run_bepinex.sh" ] && chmod +x "$G/run_bepinex.sh"

# 2. The game's own screen settings, if it has run here before (backed up once).
if [ "$KIND" = native ]; then PREFS="$HOME/.config/unity3d/Team Cherry/Hollow Knight/prefs"
else PREFS="$LIB/steamapps/compatdata/$APP/pfx/user.reg"; [ -f "$PREFS" ] || PREFS="$STEAM/steamapps/compatdata/$APP/pfx/user.reg"; fi
echo "$PREFS" > "$STATE/prefs_path"
if [ -f "$PREFS" ]; then
  [ -f "$STATE/prefs.orig" ] || cp -p "$PREFS" "$STATE/prefs.orig"
  python3 -I "$HKW/prefs.py" set "$KIND" "$PREFS" "$W" "$H" | sed 's/^/  /'
else
  say "no saved screen settings yet (fine: the game will pick the ${W}x${H} screen it's given)"
fi

# 3. Steam: the screen size the game is given, and the launch options that start the mod and the panel helper.
if [ ! -f "$STATE/steam.orig" ]; then
  { echo "res=$($J "SteamClient.Apps.GetResolutionOverrideForApp($APP)")"
    echo "opts=$($J "new Promise(r=>{const h=SteamClient.Apps.RegisterForAppDetails($APP,d=>{h.unregister();r(d.strLaunchOptions)});setTimeout(()=>r(null),5000)})")"; } > "$STATE/steam.orig"
fi
say "Steam before: $(tr '\n' ' ' < "$STATE/steam.orig")"
$J "SteamClient.Apps.SetAppResolutionOverride($APP, \"${W}x${H}\")" >/dev/null
$J "SteamClient.Apps.SetAppLaunchOptions($APP, \"FRATIO=${W}x${H} $WM/fratio-run.sh %command%\")" >/dev/null
sleep 1
say "Steam now: res=$($J "SteamClient.Apps.GetResolutionOverrideForApp($APP)") opts=$($J "new Promise(r=>{const h=SteamClient.Apps.RegisterForAppDetails($APP,d=>{h.unregister();r(d.strLaunchOptions)});setTimeout(()=>r(null),5000)})")"
say "Installed. Undo: sh $HKW/put-back.sh"
