#!/bin/sh
# Tests fratio.py against a pretend Steam library in a throwaway folder: no real game, Steam or setting is touched.
# Builds four pretend games as they were on the Frame on 2026-12-12 (all wide, three with notes from the earlier
# scripts, Hades on its old launcher), then switches each one to 16:9 and back and checks that every file and
# Steam value is exactly as it was. Hades moves off its old launcher to its fix (checked on its own). Also a fresh game with the person's own launch options, and the master switch.
#   sh tests/sandbox_test.sh            (run from the app folder)
APPDIR=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d /tmp/wm-sandbox.XXXXXX)
command -v cygpath >/dev/null && T=$(cygpath -m "$T")   # Git Bash on a Windows PC: a path Windows Python reads too
PY=${PY:-python3}
trap 'rm -rf "$T"' EXIT
fails=0
ok() { echo "ok    $1"; }
bad() { echo "FAIL  $1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }

S=$T/steam; SD=$T/sd; WM=$T/wm; H=$T/home
mkdir -p "$S/steamapps/common" "$SD/steamapps/common" "$WM" "$H"
cat > "$S/steamapps/libraryfolders.vdf" <<EOF
"libraryfolders"
{
	"0" { "path"		"$S" }
	"1" { "path"		"$SD" }
}
EOF
man() { printf '"AppState"\n{\n\t"appid"\t\t"%s"\n\t"name"\t\t"%s"\n\t"installdir"\t\t"%s"\n}\n' "$2" "$3" "$3" > "$1/steamapps/appmanifest_$2.acf"; mkdir -p "$1/steamapps/common/$3"; }
man "$SD" 367520 "Hollow Knight"; man "$S" 1145360 Hades; man "$SD" 632360 "Risk of Rain 2 sandbox"; man "$S" 8870 "BioShock Infinite"

# A Short Hike's program file, for the launch fix's test: the game's own code that Fratio changes (code_change).
mkdir -p "$SD/steamapps/common/A Short Hike/AShortHike_Data/Managed"
$PY -c "import sys; open(sys.argv[1], 'wb').write(bytes.fromhex('6e0203036b22000010415a22000080415b283a05000a28810800062a'))" "$SD/steamapps/common/A Short Hike/AShortHike_Data/Managed/Assembly-CSharp.dll"

# Hollow Knight: Proton build, mod in place, settings at 2560x720, notes from hollow-knight/install.sh
HK="$SD/steamapps/common/Hollow Knight"; echo exe > "$HK/hollow_knight.exe"
tar -xzf "$APPDIR/mods/hollow-knight/hk_proton.tar.gz" -C "$HK"
mkdir -p "$HK/BepInEx/cache"; echo "plugin settings changed by hand" > "$HK/BepInEx/config/p1xel8ted.hollowknight.ultrawide.cfg"
echo log > "$HK/BepInEx/LogOutput.log"; echo cache > "$HK/BepInEx/cache/chainloader_typeloader.dat"
P="$SD/steamapps/compatdata/367520/pfx"; mkdir -p "$P"
reg() { printf 'WINE REGISTRY Version 2\r\n\r\n[Software\\\\Team Cherry\\\\Hollow Knight] 1733000000\r\n"Screenmanager Resolution Width_h182942802"=dword:%08x\r\n"Screenmanager Resolution Height_h2627697771"=dword:%08x\r\n"Screenmanager Fullscreen mode_h3630240806"=dword:00000001\r\n"unrelated_h1"=dword:00000005\r\n\r\n[Software\\\\Wine] 1\r\n"x"="y"\r\n' "$1" "$2"; }
reg 2560 720 > "$P/user.reg"
mkdir -p "$WM/hollow-knight/state"; reg 1280 720 > "$WM/hollow-knight/state/prefs.orig"
echo "$P/user.reg" > "$WM/hollow-knight/state/prefs_path"; echo proton > "$WM/hollow-knight/state/kind"; echo "$HK" > "$WM/hollow-knight/state/gamedir"
tar -tzf "$APPDIR/mods/hollow-knight/hk_proton.tar.gz" | grep -v '/$' > "$WM/hollow-knight/state/added.txt"
printf 'res="Default"\nopts=\n' > "$WM/hollow-knight/state/steam.orig"; mkdir -p "$WM/hollow-knight/state/originals"

# Hades: its own launcher, patched files, originals kept in wide-mode/hades/originals
HD="$S/steamapps/common/Hades"; mkdir -p "$HD/x64" "$HD/Content/Game" "$HD/Content/Mods/Hephaistos" "$WM/hades/originals/x64" "$WM/hades/originals/Content/Game"
echo patched-dll > "$HD/x64/EngineWin64s.dll"; echo patched-gui > "$HD/Content/Game/GUI.sjson"; echo mod > "$HD/Content/Mods/Hephaistos/hephaistos.lua"
echo orig-dll > "$WM/hades/originals/x64/EngineWin64s.dll"; echo orig-gui > "$WM/hades/originals/Content/Game/GUI.sjson"; echo old > "$WM/hades/originals/Profile1.sjson"
mkdir -p "$HD/x64Vk" "$HD/x86"; for d in x64 x64Vk x86; do echo exe > "$HD/$d/Hades.exe"; done
# Hades' fix (AnyAspectRatio's) as a pretend zip with the real one's layout, and a copy of the game book that points at it.
Z=$T/zips; mkdir -p "$Z"
$PY - "$Z" "$APPDIR/games.json" "$T/games.json" <<'PYEOF'
import hashlib, json, os, sys, zipfile
z, book, out = sys.argv[1:4]
p = os.path.join(z, "hades.zip")
with zipfile.ZipFile(p, "w") as f:
    for d in ("x64", "x64Vk", "x86"):
        f.writestr(d + "/winmm.dll", "asi loader"); f.writestr(d + "/Hades_ARFix.asi", "fix")
        f.writestr(d + "/Hades_ARFix.ini", "[HUD]\r\nWidth = 0\r\nHeight = 0\r\n")
    f.writestr("README.md", "readme"); f.writestr("LICENSE-Ultimate-ASI-Loader.txt", "MIT")
h = hashlib.sha256(open(p, "rb").read()).hexdigest()
os.rename(p, os.path.join(z, h + ".zip"))
b = json.load(open(book, encoding="utf-8"))
for g in b["games"]:
    if g["appid"] == 1145360:
        g["fix"]["sha256"] = h
json.dump(b, open(out, "w", encoding="utf-8"))
PYEOF
HP="$S/steamapps/compatdata/1145360/pfx/drive_c/users/steamuser/Documents/Saved Games/Hades"; mkdir -p "$HP"
printf '{\n  WindowHeight = 720\n  Y = 720\n  X = 2560\n  WindowWidth = 2560\n}\n' > "$HP/Profile1.sjson"

# Risk of Rain 2 and BioShock: built-in, notes from builtin.sh
R="$SD/steamapps/common/Risk of Rain 2 sandbox/Risk of Rain 2_Data/Config"; mkdir -p "$R"
printf 'fps_max 90\nresolution 2560x720x60\nvsync 0\n' > "$R/config.cfg"
mkdir -p "$SD/steamapps/compatdata/632360/pfx"; printf '[Software\\\\Hopoo Games, LLC\\\\Risk of Rain 2] 1\n"Screenmanager Resolution Width_h1"=dword:00000a00\n"Screenmanager Resolution Height_h2"=dword:000002d0\n' > "$SD/steamapps/compatdata/632360/pfx/user.reg"
mkdir -p "$WM/builtin/632360/state"; printf 'res="Default"\nopts=""\n' > "$WM/builtin/632360/state/steam.orig"
printf '{"%s": null, "%s": null}' "$SD/steamapps/common/Risk of Rain 2 sandbox/Risk of Rain 2_Data/Config/config.cfg" "$SD/steamapps/compatdata/632360/pfx/user.reg" > "$WM/builtin/632360/state/screen.json"
B="$S/steamapps/compatdata/8870/pfx/drive_c/users/steamuser/Documents/My Games/BioShock Infinite/XGame/Config"; mkdir -p "$B"
printf '[SystemSettings]\r\nResX=2560\r\nResY=720\r\nFullscreen=True\r\n' > "$B/XEngine.ini"
printf '[Options]\r\nResolutionX=2560\r\nResolutionY=720\r\n' > "$B/XUserOptions.ini"
mkdir -p "$WM/builtin/8870/state"; printf 'res="Default"\nopts=""\n' > "$WM/builtin/8870/state/steam.orig"
printf '{"%s": [1280, 720], "%s": [1280, 720]}' "$B/XEngine.ini" "$B/XUserOptions.ini" > "$WM/builtin/8870/state/screen.json"

V2="WIDE=2560x720 $WM/wide-run.sh %command%"
cat > "$T/steam.json" <<EOF
{"367520": {"res": "2560x720", "opts": "$V2"}, "632360": {"res": "2560x720", "opts": "$V2"},
 "8870": {"res": "2560x720", "opts": "$V2"},
 "1145360": {"res": "2560x720", "opts": "WIDE_NAME=Hades $WM/wide-launch.sh 2560 720 %command%"}}
EOF
cp "$T/steam.json" "$T/steam.found.json"

export HOME=$H FRATIO_WM=$WM FRATIO_STEAM_ROOT=$S FRATIO_APP_DATA=$T/data FRATIO_FAKE_STEAM=$T/steam.json FRATIO_GAMES=$T/games.json FRATIO_FIX_DIR=$Z
A="$PY -I $APPDIR/fratio.py"
# Risk of Rain 2's notes say it had no saved screen size before Wide Mode, Fratio's old name (as on the real Frame), so 16:9 takes its
# saved size out and the game picks the screen it's given; those two files are checked on their own below.
tree() { (cd "$T" && find steam sd -type f ! -path "*632360*" ! -path "*Risk of Rain*" ! -path "*/common/Hades/*" -exec sha256sum {} + | sort -k2); }
# Launch options Fratio rewrote use its new names (FRATIO=, fratio-run.sh); read as the old ones they must be the same.
# Hades' game folder and launch options are checked on their own: it moves from its old launcher to its fix.
samesteam() { $PY -c "import json,sys; n=lambda p: {k: v for k, v in json.loads(open(p).read().replace('FRATIO=', 'WIDE=').replace('fratio-run.sh', 'wide-run.sh')).items() if k != '1145360'}; sys.exit(n('$T/steam.json') != n('$T/steam.found.json'))"; }
tree > "$T/found.tree"
field() { $A status | awk -F'\t' -v id="$1" -v n="$2" '$1=="game" && $2==id {print $n}'; }
steamval() { $PY -c "import json,sys; d=json.load(open('$T/steam.json')); print(d['$1']['$2'])"; }

check "the sizes every game starts at: 720 high, 21:9 1720 wide, 32:9 2560 wide" "$PY -c \"import json; s=json.load(open('$APPDIR/games.json'))['shapes']; exit((s['21:9'], s['32:9']) != ('1720x720', '2560x720'))\""
echo "--- status as found"
$A status > "$T/st.txt"; cat "$T/st.txt" | cut -c1-150
check "4 games, all installed" "[ \$(awk -F'\t' '\$1==\"game\" && \$4==1' $T/st.txt | wc -l) -eq 4 ]"
check "all four read as 32:9" "[ \$(awk -F'\t' '\$1==\"game\" && \$7==\"32:9\"' $T/st.txt | wc -l) -eq 4 ]"
check "Hades offers 21:9 and 16:10 (its fix)" "grep -q \"\$(printf 'size\t1145360\t21:9\tuntested')\" $T/st.txt && grep -q \"\$(printf 'size\t1145360\t16:10\tuntested')\" $T/st.txt"
check "status changed nothing" "tree | cmp -s - $T/found.tree && samesteam"

for id in 8870 367520 1145360 632360; do
  echo "--- $id: 21:9 (if offered), 16:9, back to 32:9"
  if [ "$(awk -F'\t' -v id=$id '$1=="size" && $2==id && $3=="21:9" {print $4}' "$T/st.txt")" != no ]; then
    $A set $id 21:9 | grep -E '^(msg|error)'
    check "$id: 21:9 in Steam" "[ \"\$(steamval $id res)\" = 1720x720 ] && steamval $id opts | grep -q 'FRATIO=1720x720 .*fratio-run.sh'"
  fi
  [ $id = 1145360 ] && check "Hades moved off its old launcher: original files, the fix, Steam's own gamescope" "grep -q orig-dll '$HD/x64/EngineWin64s.dll' && [ ! -e '$HD/Content/Mods/Hephaistos' ] && [ -f '$HD/x64/winmm.dll' ] && [ -f '$HD/x64Vk/Hades_ARFix.asi' ] && [ -f '$HD/x86/winmm.dll' ] && [ \"\$(steamval 1145360 opts)\" = 'WINEDLLOVERRIDES=\"winmm=n,b\" FRATIO=1720x720 $WM/fratio-run.sh %command%' ] && grep -q 'WindowWidth = 1720' '$HP/Profile1.sjson' && [ -f '$T/data/state/1145360/wide_files/Content/Mods/Hephaistos/hephaistos.lua' ]"
  $A set $id 16:9 | grep -E '^(msg|error)'
  [ $id = 632360 ] && check "632360: 16:9 no saved screen size, as before Wide Mode" "! grep -q '^resolution' '$R/config.cfg' && ! grep -q 'Resolution Width' '$SD/steamapps/compatdata/632360/pfx/user.reg' && grep -q 'fps_max 90' '$R/config.cfg'"
  check "$id: 16:9 Steam screen Default" "[ \"\$(steamval $id res)\" = Default ]"
  check "$id: 16:9 launch options empty" "[ -z \"\$(steamval $id opts)\" ]"
  $A set $id 32:9 | grep -E '^(msg|error)'
done
echo "--- details at 16:9 were checked above; now everything should be exactly as found"
check "every game file exactly as found" "tree | diff $T/found.tree - >$T/diff.txt"
check "Steam exactly as found" "samesteam"
[ -s "$T/diff.txt" ] && cat "$T/diff.txt"
check "old notes moved aside, not deleted" "[ -d \"\$(ls -d $WM/hollow-knight/state.moved-to-app.* 2>/dev/null | head -1)\" ]"

echo "--- 16:9 details (BioShock, Hollow Knight, Hades)"
$A set 8870 16:9 >/dev/null; $A set 367520 16:9 >/dev/null; $A set 1145360 16:9 >/dev/null
check "BioShock ini back to 1280x720" "grep -q 'ResX=1280' '$B/XEngine.ini' && grep -q 'ResolutionX=1280' '$B/XUserOptions.ini'"
check "BioShock ini line endings kept" "grep -q \"\$(printf 'ResX=1280\r')\" '$B/XEngine.ini'"
check "Hollow Knight mod gone" "[ ! -e '$HK/BepInEx' ] && [ ! -e '$HK/winhttp.dll' ] && [ ! -e '$HK/doorstop_config.ini' ] && [ -f '$HK/hollow_knight.exe' ]"
check "Hollow Knight screen 1280" "grep -q 'Width_h182942802\"=dword:00000500' '$P/user.reg' && grep -q unrelated_h1 '$P/user.reg'"
check "Hades original files, no fix" "grep -q orig-dll '$HD/x64/EngineWin64s.dll' && [ ! -e '$HD/Content/Mods' ] && [ ! -e '$HD/x64/winmm.dll' ] && [ ! -e '$HD/x86/Hades_ARFix.ini' ] && [ -f '$HD/x64/Hades.exe' ] && grep -q 'WindowWidth = 1280' '$HP/Profile1.sjson' && grep -q 'WindowHeight = 720' '$HP/Profile1.sjson'"
$A set 8870 32:9 >/dev/null; $A set 367520 32:9 >/dev/null; $A set 1145360 32:9 >/dev/null
check "and back: files exactly as found" "tree | cmp -s - $T/found.tree"
check "and back: Hades at 32:9 with its fix" "[ -f '$HD/x64/winmm.dll' ] && grep -q orig-dll '$HD/x64/EngineWin64s.dll' && [ \"\$(steamval 1145360 res)\" = 2560x720 ] && grep -q 'X = 2560' '$HP/Profile1.sjson'"
check "and back: plugin settings changed by hand kept" "grep -q 'changed by hand' '$HK/BepInEx/config/p1xel8ted.hollowknight.ultrawide.cfg'"

echo "--- master switch"
$A master off | grep -E '^(msg|error|master)'
check "master off: all Steam values normal" "[ \$(grep -c '2560x720' $T/steam.json) -eq 0 ]"
check "master off: shapes remembered" "[ \"\$(field 8870 8)\" = 32:9 ]"
$A set 8870 21:9 | grep -q "Fratio is off" && ok "picking a shape while off is refused" || bad "picking a shape while off is refused"
$A master on | grep -E '^(msg|error|master)'
check "master on: Steam exactly as found" "samesteam"
check "master on: files exactly as found" "tree | cmp -s - $T/found.tree"

echo "--- a fresh game with the person's own launch options"
$PY - "$T/steam.json" <<'EOF'
import json, sys; d = json.load(open(sys.argv[1])); d["8870"] = {"res": "Default", "opts": "PROTON_LOG=1 %command% -nostartupmovies"}
json.dump(d, open(sys.argv[1], "w"))
EOF
rm -rf "$T/data/state/8870"
$A set 8870 32:9 | grep -E '^(msg|error)'
check "their options kept around ours" "[ \"\$(steamval 8870 opts)\" = \"PROTON_LOG=1 FRATIO=2560x720 $WM/fratio-run.sh %command% -nostartupmovies\" ]"
$A set 8870 16:9 | grep -E '^(msg|error)'
check "16:9 gives them back exactly" "[ \"\$(steamval 8870 opts)\" = 'PROTON_LOG=1 %command% -nostartupmovies' ] && [ \"\$(steamval 8870 res)\" = Default ]"

echo "--- a running game is left alone"
mkdir -p "$S/steamapps/common/BioShock Infinite/bin"; cp /bin/sleep "$S/steamapps/common/BioShock Infinite/bin/game"
"$S/steamapps/common/BioShock Infinite/bin/game" 30 & GP=$!
sleep 0.5
$A set 8870 32:9 | grep -q "is running" && ok "refused while running" || bad "refused while running"
check "status says running" "[ \"\$(field 8870 5)\" = 1 ]"
kill $GP

echo "--- 16:10, the Steam Deck's shape, on a game with saved settings"
$A set 8870 16:10 | grep -E '^(msg|error)'
check "BioShock ini at 1280x800" "grep -q 'ResX=1280' '$B/XEngine.ini' && grep -q 'ResY=800' '$B/XEngine.ini' && grep -q 'ResolutionY=800' '$B/XUserOptions.ini'"
check "Steam: 1280x800, Fratio's launch options" "[ \"\$(steamval 8870 res)\" = 1280x800 ] && steamval 8870 opts | grep -q 'FRATIO=1280x800'"
$A set 8870 16:9 >/dev/null

echo "--- a game that saves its size by itself (BioShock: Legacy Edition): one .ini section only, and again at every start"
man "$S" 409710 "BioShock Remastered"; man "$SD" 1588550 Cairn
L="$S/steamapps/compatdata/409710/pfx/drive_c/users/steamuser/AppData/Roaming/BioshockHD/Bioshock"; mkdir -p "$L"
lini() { for c in WinDrv.WindowsClient XeDrv.XenonClient; do printf '[%s]\r\nWindowedViewportX=%s\r\nWindowedViewportY=%s\r\nFullscreenViewportX=%s\r\nFullscreenViewportY=%s\r\nMenuViewportX=640\r\n\r\n' $c "$1" "$2" "$1" "$2"; [ $c = WinDrv.WindowsClient ] && set -- 1280 720; done; }
lini 1920 1080 > "$L/Bioshock.ini"; cp "$L/Bioshock.ini" "$T/lini.found"
$PY - "$T/steam.json" <<'EOF'
import json, sys; d = json.load(open(sys.argv[1]))
d["409710"] = {"res": "Default", "opts": ""}; d["1588550"] = {"res": "Default", "opts": ""}
json.dump(d, open(sys.argv[1], "w"))
EOF
$A set 409710 32:9 | grep -E '^(msg|error)'
lini 2560 720 > "$T/lini.wide"
check "32:9 in the PC section, the console one and the line endings untouched" "cmp -s '$L/Bioshock.ini' $T/lini.wide"
lini 1280 720 > "$L/Bioshock.ini"   # the game saved another size as it closed
mkdir -p "$WM/app"; cp "$APPDIR/fratio.py" "$WM/app/"; cp "$T/games.json" "$WM/app/games.json"
RUNSH=$APPDIR/../frame/fratio-run.sh; [ -f "$RUNSH" ] || RUNSH=$APPDIR/../fratio-run.sh   # installed, it is next to the app folder
start() { cp "$RUNSH" "$WM/"; printf '#!/bin/sh\nexit 0\n' > "$WM/fratio-watch.sh"; FRATIO_LOG_DIR=$T SteamAppId=$1 FRATIO=$2 sh "$WM/fratio-run.sh" sh -c 'echo STARTED'; }
check "the wrapper starts the game" "[ \"\$(start 409710 2560x720)\" = STARTED ]"
check "and it's 32:9 again at the next start" "cmp -s '$L/Bioshock.ini' $T/lini.wide && grep -q 'saved size: was' $T/fratio-run-409710.log"
check "a start leaves the note that the game fills the shape" "[ -f $T/data/fills_wide/409710 ]"
check "a third start changes nothing" "[ \"\$(start 409710 2560x720)\" = STARTED ] && cmp -s '$L/Bioshock.ini' $T/lini.wide && grep -q 'saved size: already' $T/fratio-run-409710.log"
cp "$B/XEngine.ini" "$T/xe"; start 8870 2560x720 >/dev/null
check "a game not marked at_start is left alone at its start" "cmp -s '$B/XEngine.ini' $T/xe && [ ! -e $T/data/fills_wide/8870 ]"
rm -f "$WM/app/fratio.py"; echo 'raise SystemExit(3)' > "$WM/app/fratio.py"
check "a broken helper never stops the game" "[ \"\$(start 409710 2560x720)\" = STARTED ]"
rm -rf "$WM/app"
$A set 409710 16:9 | grep -E '^(msg|error)'
check "16:9 puts the .ini back exactly" "cmp -s '$L/Bioshock.ini' $T/lini.found"
C="$SD/steamapps/compatdata/1588550/pfx/drive_c/users/steamuser/Saved Games/TheGameBakers/Cairn_RETAIL/PERSISTENT/PLAYER"; mkdir -p "$C"
# Cairn keeps a size per graphics card (the PC's comes along through Steam Cloud); only the Frame's may change.
gpu() { printf '  %s:\r\n    windowed: false\r\n    resolutionWidth: %s\r\n    resolutionHeight: %s\r\n    frameRate:\r\n      limit: 60\r\n    IsValid: true\r\n' "$1" "$2" "$3"; }
cairn() { printf 'version: 3\r\nvideoSettingsPerGpu:\r\n'; gpu "NVIDIA GeForce RTX 4070 SUPER" 5120 1440; gpu "Turnip Adreno (TM) 750" "$1" "$2"; gpu "Another GPU" 3840 2160; printf 'videoSettings:\r\n  windowed: false\r\n  resolutionWidth: 0\r\n  resolutionHeight: 0\r\n  IsValid: false\r\n'; }
cairn 1280 720 > "$C/CONFIGURATION.TXT"
$A set 1588550 21:9 | grep -E '^(msg|error)'
cairn 1720 720 > "$T/cairn.wide"
check "Cairn (on the SD card) at 21:9: only the Frame's own block, line endings kept" "[ \"\$(steamval 1588550 res)\" = 1720x720 ] && cmp -s \"\$C/CONFIGURATION.TXT\" $T/cairn.wide"
cairn 1280 720 > "$C/CONFIGURATION.TXT"; $A launch 1588550 1720x720   # the cloud brought the old size back
check "and again at its next start, marked as filling the shape" "cmp -s \"\$C/CONFIGURATION.TXT\" $T/cairn.wide && [ -f $T/data/fills_wide/1588550 ]"
$A set 1588550 32:9 >/dev/null; cairn 2560 720 > "$T/cairn.wide"
check "32:9 too" "cmp -s \"\$C/CONFIGURATION.TXT\" $T/cairn.wide"
$A set 1588550 16:9 >/dev/null; cairn 1280 720 > "$T/cairn.normal"
check "16:9: the file exactly as it was" "cmp -s \"\$C/CONFIGURATION.TXT\" $T/cairn.normal"
{ printf 'videoSettingsPerGpu:\r\n'; gpu "NVIDIA GeForce RTX 4070 SUPER" 5120 1440; printf 'videoSettings:\r\n  resolutionWidth: 0\r\n'; } > "$C/CONFIGURATION.TXT"; cp "$C/CONFIGURATION.TXT" "$T/cairn.pc"
$A launch 1588550 1720x720
check "no block for the Frame yet: nothing written" "cmp -s \"\$C/CONFIGURATION.TXT\" $T/cairn.pc"
rm -rf "$S/steamapps/appmanifest_409710.acf" "$SD/steamapps/appmanifest_1588550.acf"

echo "--- Severed Steel: Unreal, but it goes to the r.setres in its own Settings.ini whatever its command line says"
man "$S" 1227690 "Severed Steel"
$PY - "$T/steam.json" <<'EOF'
import json, sys; d = json.load(open(sys.argv[1])); d["1227690"] = {"res": "Default", "opts": ""}
json.dump(d, open(sys.argv[1], "w"))
EOF
V="$S/steamapps/compatdata/1227690/pfx/drive_c/users/steamuser/AppData/Local/ThankYouVeryCool/Saved/Config/WindowsNoEditor"
$A set 1227690 21:9 | grep -E '^(msg|error)'
$A launch 1227690 1720x720 > "$T/sev.out"
check "never started: nothing to write yet, nothing made up" "grep -q 'not saved yet' $T/sev.out && [ ! -e '$V' ]"
mkdir -p "$V"; sev() { printf '[Settings]\r\nr.setres=%s\r\nr.VSync=0\r\n' "$1"; }
sev 1280x720f > "$V/Settings.ini"; $A launch 1227690 1720x720; sev 1720x720f > "$T/sev.wide"
check "the next start is 1720x720, the f and everything else kept" "cmp -s '$V/Settings.ini' $T/sev.wide"
$A set 1227690 32:9 >/dev/null; sev 2560x720f > "$T/sev.wide"
check "32:9: 2560x720" "cmp -s '$V/Settings.ini' $T/sev.wide"
$A set 1227690 16:9 >/dev/null; sev 1280x720f > "$T/sev.normal"
echo "after 16:9: $(tr -d '\r' < "$V/Settings.ini" | tr '\n' ' ')"
check "16:9: 1280x720 again" "cmp -s '$V/Settings.ini' $T/sev.normal"
rm -rf "$S/steamapps/appmanifest_1227690.acf" "$S/steamapps/compatdata/1227690"

echo "--- plain games: any other game installed here (Steam's screen size and Fratio's launch wrapper)"
man "$S" 2379780 Balatro; man "$S" 211440 "Adventures of Shuggy"
$PY - "$T/steam.json" <<'EOF'
import json, sys; d = json.load(open(sys.argv[1]))
d["2379780"] = {"res": "Default", "opts": "MANGOHUD=1 %command%"}; d["211440"] = {"res": "1280x800", "opts": ""}
json.dump(d, open(sys.argv[1], "w"))
EOF
$A status > "$T/st2.txt"
check "Balatro listed (verified, installed)" "grep -q \"\$(printf 'game\t2379780\tBalatro\t1')\" $T/st2.txt"
check "Balatro offers 16:10, 21:9, 32:9 (draws ultrawide)" "grep -q \"\$(printf 'size\t2379780\t16:10\tuntested')\" $T/st2.txt && grep -q \"\$(printf 'size\t2379780\t32:9\tuntested')\" $T/st2.txt"
check "Shuggy offers 16:10 only (no ultrawide)" "grep -q \"\$(printf 'size\t211440\t16:10\tuntested')\" $T/st2.txt && grep -q \"\$(printf 'size\t211440\t32:9\tno')\" $T/st2.txt"
check "a size the person set in Steam themselves isn't read as Fratio's" "[ \"\$(awk -F'\t' '\$1==\"game\" && \$2==211440 {print \$7}' $T/st2.txt)\" = 16:9 ]"
check "games not installed here aren't listed" "! grep -q \"\$(printf 'game\t1147940\t')\" $T/st2.txt"
$A set 2379780 16:10 | grep -E '^(msg|error)'
check "Balatro: Steam 1280x800, the wrapper inside their own launch options" "[ \"\$(steamval 2379780 res)\" = 1280x800 ] && [ \"\$(steamval 2379780 opts)\" = \"MANGOHUD=1 FRATIO=1280x800 $WM/fratio-run.sh %command%\" ]"
check "status reads 16:10" "[ \"\$(field 2379780 7)\" = 16:10 ]"
$A set 2379780 32:9 >/dev/null
check "32:9: Steam 2560x720" "[ \"\$(steamval 2379780 res)\" = 2560x720 ] && [ \"\$(field 2379780 7)\" = 32:9 ]"
$A set 211440 32:9 | grep -q "can't do 32:9" && ok "Shuggy 32:9 refused" || bad "Shuggy 32:9 refused"
$A master off >/dev/null
check "master off: Balatro back to Default, choice kept" "[ \"\$(steamval 2379780 res)\" = Default ] && [ \"\$(field 2379780 8)\" = 32:9 ]"
check "master off: the person's own 1280x800 on Shuggy left alone" "[ \"\$(steamval 211440 res)\" = 1280x800 ]"
$A master on >/dev/null
check "master on: Balatro 32:9 again" "[ \"\$(steamval 2379780 res)\" = 2560x720 ]"
$A set 2379780 16:9 | grep -E '^(msg|error)'
check "16:9: Balatro exactly as found" "[ \"\$(steamval 2379780 res)\" = Default ] && [ \"\$(steamval 2379780 opts)\" = 'MANGOHUD=1 %command%' ]"

echo "--- Every game: one shape for every game that can do it, the ones picked by hand too"
mkdir -p "$S/steamapps/common/Proton 11.0"; printf '"AppState"\n{\n\t"appid"\t\t"2805730"\n\t"name"\t\t"Proton 11.0"\n\t"installdir"\t\t"Proton 11.0"\n}\n' > "$S/steamapps/appmanifest_2805730.acf"
$A status > "$T/st3.txt"
check "Steam's own tools aren't listed" "! grep -q \"\$(printf 'game\t2805730\t')\" $T/st3.txt"
man "$S" 4343430 "Some VR Game"
$PY - "$T/steam.json" <<'EOF'
import json, sys; d = json.load(open(sys.argv[1])); d["4343430"] = {"res": "Default", "opts": "", "vr_only": True}
json.dump(d, open(sys.argv[1], "w"))
EOF
check "a game Steam says is VR only isn't listed" "! $A status | grep -q \"\$(printf 'game\t4343430\t')\""
$A default 16:10 | grep -E '^(msg|error)'
check "Balatro and Shuggy at 16:10" "[ \"\$(steamval 2379780 res)\" = 1280x800 ] && [ \"\$(steamval 211440 res)\" = 1280x800 ] && steamval 211440 opts | grep -q 'FRATIO=1280x800'"
check "BioShock (back to normal above) follows it: 16:10" "[ \"\$(steamval 8870 res)\" = 1280x800 ]"
check "Hollow Knight and Hades, set to 32:9 by hand: 16:10 too, with their saved sizes" "[ \"\$(steamval 367520 res)\" = 1280x800 ] && [ \"\$(steamval 1145360 res)\" = 1280x800 ] && grep -q 'WindowHeight = 800' '$HP/Profile1.sjson'"
check "status says the every-game shape" "$A status | grep -q \"\$(printf 'default\t16:10\t')\""
$A default 32:9 | grep -E '^(msg|error)'
check "32:9: Balatro (PCGamingWiki: ultrawide) 2560x720" "[ \"\$(steamval 2379780 res)\" = 2560x720 ]"
check "32:9: Shuggy (no ultrawide) back to exactly as found: its own 1280x800, no launch options" "[ \"\$(steamval 211440 res)\" = 1280x800 ] && [ -z \"\$(steamval 211440 opts)\" ] && [ \"\$(field 211440 7)\" = 16:9 ]"
$A default 21:9 | grep -E '^(msg|error)'
$A set 2379780 16:10 >/dev/null
echo "--- a game installed later gets the every-game shape at the next sync"
man "$S" 4242420 "New Unity Game"; touch "$S/steamapps/common/New Unity Game/UnityPlayer.dll"
$A sync | grep -E '^(msg|error)'
check "the new Unity game at 21:9 (its engine draws wider by itself)" "steamval 4242420 res 2>/dev/null | grep -qx 1720x720"
check "a game picked by hand since then keeps its shape" "[ \"\$(steamval 2379780 res)\" = 1280x800 ]"
check "and a second sync changes nothing" "[ -z \"\$($A sync)\" ]"
$A set 2379780 21:9 >/dev/null
$A default 16:10 >/dev/null
check "a game set by hand to what Every game had follows it again" "[ \"\$(steamval 2379780 res)\" = 1280x800 ]"
$A set 211440 16:9 >/dev/null; $A set 211440 16:10 >/dev/null; $A set 2379780 21:9 >/dev/null; $A default 21:9 >/dev/null
check "a game that can't do the new shape goes back to normal (Shuggy at 21:9)" "[ \"\$(field 211440 7)\" = 16:9 ]"
$A default 16:9 >/dev/null; $A set 211440 16:10 >/dev/null; $A default 32:9 >/dev/null
check "  but keeps a shape picked for it by hand" "[ \"\$(field 211440 7)\" = 16:10 ]"
echo "--- one game's trouble doesn't stop the others"
mv "$T/data/state/8870" "$T/data/state/8870.away"; echo x > "$T/data/state/8870"
$A default 16:10 | grep -E '^(msg|error)' > "$T/one.txt"; cat "$T/one.txt"
check "BioShock's notes can't be written: it's named, the others are 16:10" "grep -q \"didn't work for BioShock Infinite\" $T/one.txt && [ \"\$(steamval 367520 res)\" = 1280x800 ] && [ \"\$(steamval 4242420 res)\" = 1280x800 ]"
rm "$T/data/state/8870"; mv "$T/data/state/8870.away" "$T/data/state/8870"
$A sync | grep -E '^(msg|error)'
check "  and it gets it at the next sync" "[ \"\$(steamval 8870 res)\" = 1280x800 ]"
$A default 16:9 | grep -E '^(msg|error)'
check "Every game 16:9: every game back to normal, Shuggy to its own 1280x800" "[ \"\$(steamval 4242420 res)\" = Default ] && [ \"\$(steamval 8870 res)\" = Default ] && [ \"\$(steamval 367520 res)\" = Default ] && [ \"\$(steamval 1145360 res)\" = Default ] && [ \"\$(steamval 211440 res)\" = 1280x800 ]"
check "Balatro back to exactly as found" "[ \"\$(steamval 2379780 res)\" = Default ] && [ \"\$(steamval 2379780 opts)\" = 'MANGOHUD=1 %command%' ]"

echo "--- community reports: straight to the community board, no account"
FB=${BOARD:-}   # BOARD=http://127.0.0.1:8787 tests against a running copy of the real board (wrangler dev)
if [ -z "$FB" ]; then   # otherwise a pretend board on this machine
  PORT=$((20000 + $$ % 20000)); FB=http://127.0.0.1:$PORT
  $PY "$APPDIR/tests/fake_board.py" "$PORT" "$T/board" & FBPID=$!
  trap 'kill $FBPID 2>/dev/null; rm -rf "$T"' EXIT
  for i in 1 2 3 4 5 6 7 8 9 10; do $PY -c "import urllib.request as u; u.urlopen('$FB/community.json', timeout=1)" 2>/dev/null && break; sleep 0.3; done
fi
comm() { printf '{"built": "", "url": "%s", "report": {"kind": "board", "url": "%s", "page": "%s"}, "games": {}}\n' "${1:+$1/community.json}" "${1:+$1/api/report}" "${1:+$1/}" > "$T/community.json"; }
comm "$FB"; export FRATIO_COMMUNITY=$T/community.json
waiting() { ls "$T"/data/outbox/*.json 2>/dev/null | wc -l | tr -d ' '; }
printf '2379780\t%s\t12.0\t2560x720\tshaped\n' "$(( $(date +%s) - 900 ))" > "$T/data/sessions.txt"
check "after a 12-minute session the tab asks about Balatro" "$A status | grep -q \"\$(printf 'ask\t2379780\tBalatro\t')\""
$A report 2379780 32:9 right smooth fine yes | grep -E '^(msg|error)' | tee "$T/msg.txt"
check "the report is kept on the Frame, with Fratio's facts" "grep -q '\"drew\": \"2560x720\"' $T/data/reports/*-2379780.json && grep -q '\"picture\": \"right\"' $T/data/reports/*-2379780.json"
check "it went straight to the board: the person is told, nothing waits" "grep -q 'is on the community board' $T/msg.txt && [ \$(waiting) = 0 ] && grep -q '\"sent\"' $T/data/reports/*-2379780.json"
check "this Frame's random id was made once (32 hex)" "grep -qx '[0-9a-f]\{32\}' $T/data/install-id"
if [ -n "$FBPID" ]; then
  check "the board got the answers, Fratio's facts and the random id; no time, no file path" "$PY -c \"import json, sys; r = [json.loads(l) for l in open(sys.argv[1])][-1]; sys.exit(not (r['picture'] == 'right' and r['drew'] == '2560x720' and r['fratio'] and r['who'] == open(sys.argv[2]).read().strip() and 'time' not in r and not any('/' in str(v) for v in r.values())))\" $T/board/got.jsonl $T/data/install-id"
fi
check "after the report the tab stops asking, and shows yours" "! $A status | grep -q '^ask' && $A status | grep -q \"\$(printf 'mine\t2379780\t32:9\tLooks right, smooth')\""
check "the card shows the board's sums right after (fetched again after a report)" "$A status | grep -q \"\$(printf 'community\t2379780\t32:9\t1 report: looks right, mostly smooth')\""
$A report 2379780 32:9 right smooth skip skip first ingame,wrongsize "It's  \$HOME, \"quoted\"" | grep -E '^(msg|error)'
if [ -n "$FBPID" ]; then
  check "what went wrong, the first time and a note go too" "$PY -c \"import json, sys; r = [json.loads(l) for l in open(sys.argv[1])][-1]; sys.exit(not (r['issues'] == 'wrongsize ingame' and r['opened'] == 'first' and r['note'] == 'It\\x27s \\x24HOME, \\x22quoted\\x22'))\" $T/board/got.jsonl"
  check "  the sums count them, never the note" "$PY -c \"import json, urllib.request as u; b = u.urlopen('$FB/community.json').read().decode(); c = json.loads(b)['games']['2379780']['32:9']; exit(c['issues'] != {'wrongsize': 1, 'ingame': 1} or c['opened'] != {'first': 1} or 'quoted' in b)\""
fi
$A report 2379780 32:9 right smooth skip skip skip sideways | grep -q "Unknown answer" && ok "an unknown problem is refused" || bad "an unknown problem is refused"
$A report 2379780 32:9 sideways smooth fine yes | grep -q "Unknown answer" && ok "an unknown answer is refused" || bad "an unknown answer is refused"

echo "--- offline: the report waits on the Frame and goes later"
ID=$(cat "$T/data/install-id")
comm http://127.0.0.1:9   # nothing answers there
$A report 2379780 21:9 bars ok skip skip | grep -E '^(msg|error)' | tee "$T/msg.txt"
check "offline: the person is told it's saved and goes later; it waits in the outbox" "grep -q 'sends it to the community board as soon as it can' $T/msg.txt && [ \$(waiting) = 1 ]"
check "the Frame's id stays the same" "[ \"\$(cat $T/data/install-id)\" = '$ID' ]"
comm "$FB"
$A status >/dev/null
check "status doesn't try again within 15 minutes" "[ \$(waiting) = 1 ]"
touch -d '20 minutes ago' "$T/data/outbox/.tried"
$A status >/dev/null
check "15 minutes later status sends it" "[ \$(waiting) = 0 ]"
comm ""
$A report 2379780 16:10 right ok skip skip | grep -E '^(msg|error)'
check "no board address yet: the report waits" "[ \$(waiting) = 1 ]"
comm "$FB"
$A send | grep -E '^(msg|error)'
check "fratio.py send sends what waits" "[ \$(waiting) = 0 ]"
echo "--- only what Fratio saw, and only from a Frame"
n0=$(ls "$T/data/reports" | wc -l)
FRATIO_FAKE_HEADSET="Quest 3|steamos vr 0.0" $A report 2379780 32:9 right smooth fine yes | grep -q "only go from a Steam Frame" && ok "another headset can't report" || bad "another headset can't report"
check "  and nothing was kept or sent" "[ \$(ls $T/data/reports | wc -l) = $n0 ] && [ \$(waiting) = 0 ]"
$A report 2379780 16:10 right ok skip skip | grep -q "saw Balatro draw 2560x720, not 16:10" && ok "looks right at a shape it didn't draw: the person is told it won't count" || bad "looks right at a shape it didn't draw: the person is told it won't count"
$A report 1145360 32:9 right ok skip skip | grep -q "hasn't seen you play Hades yet" && ok "a game never played here: the person is told it won't count" || bad "a game never played here: the person is told it won't count"
printf 'app=1145360\nname=Hades\ndraws=2560x720\nlook=2\nsince=%s\n' "$(( $(date +%s) - 300 ))" > "$T/data/live.txt"
$A report 1145360 32:9 right ok skip skip | grep -E '^(msg|error)' | tee "$T/msg.txt"
check "the same game while it's on screen: counts" "grep -q 'is on the community board' $T/msg.txt && grep -q '\"minutes\": 5' \$(ls $T/data/reports/*-1145360.json | tail -1)"
rm -f "$T/data/live.txt"
echo '{"appid": 1}' > "$T/data/outbox/20000101-000000-1.json"
$A send | grep -E '^(msg|error)'
check "a report the board refuses is put aside, not tried forever" "[ -f $T/data/outbox/refused/20000101-000000-1.json ] && [ \$(waiting) = 0 ]"

echo "--- the same sums from the open data (tools/build_community.py)"
$PY "$APPDIR/tools/build_community.py" --reports "$T/data/reports" --out "$T/mine.json"
check "this Frame's own reports added up: Balatro at 32:9" "$PY -c \"import json; c=json.load(open('$T/mine.json'))['games']['2379780']; exit(c['32:9']['picture'] != {'right': 1} or c['21:9']['picture'] != {'bars': 1})\""
cat > "$T/reports.jsonl" <<'EOF'
{"id": 1, "who": "aaaa", "appid": 2379780, "game": "Balatro", "shape": "32:9", "picture": "stretched", "ran": "choppy", "hud": "skip", "controls": "skip"}
{"id": 2, "who": "aaaa", "appid": 2379780, "game": "Balatro", "shape": "32:9", "picture": "right", "ran": "smooth", "hud": "fine", "controls": "yes"}
{"id": 3, "who": "bbbb", "appid": 2379780, "game": "Balatro", "shape": "32:9", "picture": "bars", "ran": "ok", "hud": "skip", "controls": "skip"}
EOF
printf '{"built": "", "url": "", "report": {"kind": "board", "url": "", "page": ""}, "games": {}}\n' > "$T/open.json"
$PY "$APPDIR/tools/build_community.py" --jsonl "$T/reports.jsonl" --out "$T/open.json"
check "the board's reports.jsonl: each Frame's newest counts once" "FRATIO_COMMUNITY=$T/open.json $A status | grep -q \"\$(printf 'community\t2379780\t32:9\t1 of 2 say it looks right')\""

echo "--- a game that crashes as it starts: Fix launch and Undo fix"
man "$SD" 1055540 "A Short Hike"; touch "$SD/steamapps/common/A Short Hike/UnityPlayer.so"
tool() { $PY -c "import json; print(json.load(open('$T/steam.json')).get('1055540', {}).get('tool', ''))"; }
fixstate() { $A status | awk -F'\t' '$1=="launchfix" && $2==1055540 {print $3}'; }
check "A Short Hike needs its launch fix, and its card says so" "[ \"\$(fixstate)\" = needed ] && field 1055540 9 | grep -q 'crashes as it starts'"
check "  looking changed nothing" "[ -z \"\$(tool)\" ]"
$A launchfix 1055540 on | grep -E '^(msg|error)'
check "Fix launch: Proton picked in Steam" "[ \"\$(tool)\" = proton_11 ] && [ \"\$(fixstate)\" = fixed ]"
$A set 1055540 32:9 >/dev/null
check "  a shape goes on top of it" "[ \"\$(steamval 1055540 res)\" = 2560x720 ] && [ \"\$(tool)\" = proton_11 ]"
$A set 1055540 16:9 >/dev/null
check "  16:9 leaves the fix alone" "[ \"\$(steamval 1055540 res)\" = Default ] && [ \"\$(tool)\" = proton_11 ]"
$A launchfix 1055540 off | grep -E '^(msg|error)'
check "Undo fix: as it was" "[ -z \"\$(tool)\" ] && [ \"\$(fixstate)\" = needed ]"
$PY - "$T/steam.json" <<'PYEOF'
import json, sys
d = json.load(open(sys.argv[1])); d["1055540"]["tool"] = "proton_experimental"; json.dump(d, open(sys.argv[1], "w"))
PYEOF
check "a Proton the person picked: no button, nothing to undo" "[ \"\$(fixstate)\" = own ] && $A launchfix 1055540 off | grep -q '^error' && [ \"\$(tool)\" = proton_experimental ]"
check "a game with no launch fix is refused" "$A launchfix 2379780 on | grep -q '^error'"
mkdir -p "$S/config"
cat > "$S/config/config.vdf" <<'EOF'
"InstallConfigStore"
{
	"1055540"
	{
		"name"		"not this one"
	}
	"CompatToolMapping"
	{
		"2656245251"
		{
			"name"		"SteamLinuxRuntime_4-arm64"
			"config"		""
			"priority"		"250"
		}
		"1055540"
		{
			"name"		"proton_11"
			"config"		""
			"priority"		"250"
		}
		"620"
		{
			"name"		""
		}
	}
	"Other"
	{
		"7" { "name"		"x" }
	}
}
EOF
check "Steam's own file is read right" "$PY -I -c \"
import importlib.util as u
s = u.spec_from_file_location('f', '$APPDIR/fratio.py'); m = u.module_from_spec(s); s.loader.exec_module(m)
st = m.Steam(); st.fake = None
exit(st.tools() != {2656245251: 'SteamLinuxRuntime_4-arm64', 1055540: 'proton_11'})\""

echo "--- log"
$A log 5 | cut -c1-160
echo
[ $fails -eq 0 ] && echo "ALL PASSED" || echo "$fails FAILED"
exit $fails
