#!/bin/sh
# Tests the "fix" method (fixes from the AnyAspectRatio catalog) against a pretend Steam library in a throwaway
# folder: no real game, Steam or setting is touched, and nothing is downloaded (FRATIO_FIX_DIR holds the zips).
# A pretend game gets a fix that adds files, replaces one game file and keeps its size in an ini; 21:9, 32:9, 16:10, 16:9 and
# the master switch must leave every file and Steam value exactly as found. Also: a fix in a sub-folder with a
# ratio setting merged into the person's own WINEDLLOVERRIDES, a bad checksum, and an unknown game version.
#   sh tests/fix_test.sh            (run from the app folder, on Linux)
APPDIR=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d /tmp/wm-fix.XXXXXX)
command -v cygpath >/dev/null && T=$(cygpath -m "$T")   # Git Bash on a Windows PC: a path Windows Python reads too
PY=${PY:-python3}
trap 'rm -rf "$T"' EXIT
fails=0
ok() { echo "ok    $1"; }
bad() { echo "FAIL  $1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }

S=$T/steam; WM=$T/wm; H=$T/home; Z=$T/zips
mkdir -p "$S/steamapps/common" "$WM" "$H" "$Z"
printf '"libraryfolders"\n{\n\t"0" { "path"\t\t"%s" }\n}\n' "$S" > "$S/steamapps/libraryfolders.vdf"
man() { printf '"AppState"\n{\n\t"appid"\t\t"%s"\n\t"installdir"\t\t"%s"\n}\n' "$1" "$2" > "$S/steamapps/appmanifest_$1.acf"; mkdir -p "$S/steamapps/common/$2"; }
man 1001 "Pretend Game"; man 1002 "Pretend Unreal"; man 1003 "Wrong Version"

G1="$S/steamapps/common/Pretend Game"; echo exe > "$G1/Game.exe"; mkdir -p "$G1/Game_Data/Managed"
echo original-assembly > "$G1/Game_Data/Managed/Assembly-CSharp.dll"; echo saves > "$G1/save.dat"
G2="$S/steamapps/common/Pretend Unreal"; mkdir -p "$G2/Game/Binaries/Win64"; echo exe > "$G2/Game/Binaries/Win64/Game-Win64-Shipping.exe"
echo exe > "$S/steamapps/common/Wrong Version/Other.exe"

# The fix zips, as AnyAspectRatio packs them (one with a top folder inside, to check that's found too).
$PY - "$Z" <<'EOF'
import hashlib, json, os, sys, zipfile
z = sys.argv[1]
def make(name, files):
    p = os.path.join(z, name)
    with zipfile.ZipFile(p, "w") as f:
        for n, data in files.items():
            f.writestr(n, data)
    h = hashlib.sha256(open(p, "rb").read()).hexdigest()
    os.rename(p, os.path.join(z, h + ".zip"))
    return h
a = make("a.zip", {"dinput8.dll": "loader", "Game_ARFix.asi": "fix", "Game_ARFix.ini": "[Resolution]\r\nWidth = 3840 ; your width\r\nHeight = 2160\r\n[Other]\r\nWidth = 5\r\n",
                   "Game_Data/Managed/Assembly-CSharp.dll": "patched-assembly"})
b = make("b.zip", {"UnrealFix/winhttp.dll": "loader", "UnrealFix/Unreal_ARFix.ini": "[Aspect]\nRatioW=16\nRatioH=9\n"})
json.dump({"a": a, "b": b}, open(os.path.join(z, "hashes.json"), "w"))
EOF
HA=$($PY -c "import json;print(json.load(open('$Z/hashes.json'))['a'])"); HB=$($PY -c "import json;print(json.load(open('$Z/hashes.json'))['b'])")
cat > "$T/games.json" <<EOF
{"shapes": {"16:9": null, "16:10": "1280x800", "21:9": "1720x720", "32:9": "2560x720"}, "games": [
 {"appid": 1001, "name": "Pretend Game", "method": "fix", "sizes": {"32:9": "untested", "21:9": "untested", "16:10": "untested"},
  "fix": {"name": "Pretend fix", "author": "Someone", "download": "https://example.invalid/a.zip", "sha256": "$HA",
          "destination": "", "files": ["dinput8.dll", "Game_ARFix.asi", "Game_ARFix.ini", "Game_Data/Managed/Assembly-CSharp.dll"],
          "executable": "Game.exe", "ini_file": "Game_ARFix.ini",
          "ini_resolution": [{"section": "Resolution", "width": "Width", "height": "Height", "kind": "pixels"}],
          "wine_dll_overrides": ["dinput8=n,b"]}},
 {"appid": 1002, "name": "Pretend Unreal", "method": "fix", "sizes": {"32:9": "untested", "16:10": "untested"},
  "fix": {"name": "Unreal fix", "author": "Someone", "download": "https://example.invalid/b.zip", "sha256": "$HB",
          "destination": "Game/Binaries/Win64", "files": ["Game/Binaries/Win64/winhttp.dll", "Game/Binaries/Win64/Unreal_ARFix.ini"],
          "executable": "Game/Binaries/Win64/Game-Win64-Shipping.exe", "executable_alternatives": ["Game.exe"],
          "ini_file": "Game/Binaries/Win64/Unreal_ARFix.ini",
          "ini_resolution": [{"section": "Aspect", "width": "RatioW", "height": "RatioH", "kind": "ratio"}],
          "wine_dll_overrides": ["winhttp=n,b"]}},
 {"appid": 1003, "name": "Wrong Version", "method": "fix", "sizes": {"32:9": "untested"},
  "fix": {"name": "x", "author": "x", "download": "https://example.invalid/c.zip", "sha256": "00", "files": ["x.dll"],
          "executable": "Game.exe", "wine_dll_overrides": []}}]}
EOF
printf '{"1001": {"res": "Default", "opts": ""}, "1002": {"res": "Default", "opts": "WINEDLLOVERRIDES=\\"xinput1_3=n,b\\" %%command%% -dx11"}, "1003": {"res": "Default", "opts": ""}}' > "$T/steam.json"
cp "$T/steam.json" "$T/steam.found.json"

export HOME=$H FRATIO_WM=$WM FRATIO_STEAM_ROOT=$S FRATIO_APP_DATA=$T/data FRATIO_FAKE_STEAM=$T/steam.json FRATIO_GAMES=$T/games.json FRATIO_FIX_DIR=$Z
A="$PY -I $APPDIR/fratio.py"
tree() { (cd "$T" && find steam -type f -exec sha256sum {} + | sort -k2); }
samesteam() { $PY -c "import json,sys; sys.exit(json.load(open('$T/steam.json')) != json.load(open('$T/steam.found.json')))"; }
steamval() { $PY -c "import json,sys; d=json.load(open('$T/steam.json')); print(d['$1']['$2'])"; }
tree > "$T/found.tree"

echo "--- status"
$A status > "$T/st.txt"; cut -c1-140 "$T/st.txt"
check "3 games, all installed, nothing changed" "[ \$(awk -F'\t' '\$1==\"game\" && \$4==1' $T/st.txt | wc -l) -eq 3 ] && tree | cmp -s - $T/found.tree"
check "unknown game version is not ready" "awk -F'\t' '\$1==\"game\" && \$2==1003 {print \$6, \$9}' $T/st.txt | grep -q \"^0 This version of the game isn't one the fix knows\""

echo "--- Pretend Game: 21:9"
$A set 1001 21:9 | grep -E '^(msg|error)'
check "fix files in place" "[ -f '$G1/dinput8.dll' ] && [ -f '$G1/Game_ARFix.asi' ] && grep -q patched-assembly '$G1/Game_Data/Managed/Assembly-CSharp.dll'"
check "fix ini at 1720x720, comment and other section kept" "grep -q 'Width = 1720 ; your width' '$G1/Game_ARFix.ini' && grep -q 'Height = 720' '$G1/Game_ARFix.ini' && grep -q 'Width = 5' '$G1/Game_ARFix.ini'"
check "ini line endings kept" "\$PY -c \"import sys; sys.exit(b'Height = 720\\\\r\\\\n' not in open(sys.argv[1], 'rb').read())\" '$G1/Game_ARFix.ini'"
check "Steam: 1720x720 and the DLL override" "[ \"\$(steamval 1001 res)\" = 1720x720 ] && [ \"\$(steamval 1001 opts)\" = 'WINEDLLOVERRIDES=\"dinput8=n,b\" FRATIO=1720x720 $WM/fratio-run.sh %command%' ]"
check "status reads 21:9" "$A status | awk -F'\t' '\$1==\"game\" && \$2==1001 {print \$7}' | grep -qx 21:9"
echo "--- 32:9 (a size change keeps the fix, changes its ini)"
$A set 1001 32:9 | grep -E '^(msg|error)'
check "fix ini at 2560x720" "grep -q 'Width = 2560 ; your width' '$G1/Game_ARFix.ini' && grep -q 'Height = 720' '$G1/Game_ARFix.ini'"
check "original assembly still kept aside" "[ -f '$T/data/state/1001/fix_originals/Game_Data/Managed/Assembly-CSharp.dll' ]"
echo "--- 16:10 (the Steam Deck's shape: same fix, its ini at 1280x800)"
$A set 1001 16:10 | grep -E '^(msg|error)'
check "fix ini at 1280x800" "grep -q '^Width = 1280 ; your width' '$G1/Game_ARFix.ini' && grep -q '^Height = 800' '$G1/Game_ARFix.ini'"
check "Steam: 1280x800" "[ \"\$(steamval 1001 res)\" = 1280x800 ] && steamval 1001 opts | grep -q 'FRATIO=1280x800'"
check "status reads 16:10" "$A status | awk -F'\t' '\$1==\"game\" && \$2==1001 {print \$7}' | grep -qx 16:10"
echo "--- 16:9"
$A set 1001 16:9 | grep -E '^(msg|error)'
check "Pretend Game files exactly as found" "tree | cmp -s - $T/found.tree"
check "Steam exactly as found" "samesteam"

echo "--- Pretend Unreal: fix in a sub-folder, ratio setting, the person's own WINEDLLOVERRIDES"
$A set 1002 32:9 | grep -E '^(msg|error)'
check "found inside the zip's top folder" "[ -f '$G2/Game/Binaries/Win64/winhttp.dll' ]"
check "ratio written as 32:9" "grep -q '^RatioW=32' '$G2/Game/Binaries/Win64/Unreal_ARFix.ini' && grep -q '^RatioH=9' '$G2/Game/Binaries/Win64/Unreal_ARFix.ini'"
check "DLL override merged into theirs" "[ \"\$(steamval 1002 opts)\" = 'WINEDLLOVERRIDES=\"xinput1_3=n,b;winhttp=n,b\" FRATIO=2560x720 $WM/fratio-run.sh %command% -dx11' ]"
$A set 1002 16:10 | grep -E '^(msg|error)'
check "ratio written as 8:5 (16:10)" "grep -q '^RatioW=8' '$G2/Game/Binaries/Win64/Unreal_ARFix.ini' && grep -q '^RatioH=5' '$G2/Game/Binaries/Win64/Unreal_ARFix.ini'"
$A set 1002 16:9 | grep -E '^(msg|error)'
check "their launch options back exactly" "samesteam"
check "files exactly as found (empty fix folders gone)" "tree | cmp -s - $T/found.tree && [ -d '$G2/Game/Binaries/Win64' ]"

echo "--- master switch"
$A set 1001 32:9 >/dev/null; $A set 1002 32:9 >/dev/null
$A master off | grep -E '^(msg|error)'
check "master off: files and Steam as found" "tree | cmp -s - $T/found.tree && samesteam"
$A master on | grep -E '^(msg|error)'
check "master on: both wide again" "[ \"\$(steamval 1001 res)\" = 2560x720 ] && [ \"\$(steamval 1002 res)\" = 2560x720 ] && [ -f '$G1/dinput8.dll' ]"
$A set 1001 16:9 >/dev/null; $A set 1002 16:9 >/dev/null
check "and back: as found" "tree | cmp -s - $T/found.tree && samesteam"

echo "--- a game that holds its picture at 16:9 itself (code_change, the book's own A Short Hike entry)"
man 1055540 "A Short Hike"; G4="$S/steamapps/common/A Short Hike"; M="$G4/AShortHike_Data/Managed"; mkdir -p "$M"
D="$M/Assembly-CSharp.dll"
# The bytes around the change are the real game's (build 20289045); the last sum is its other 9 / 16, never to be touched.
OLD=0203036b22000010415a22000080415b283a05000a28810800062a; REST=66027b011900046b22000010415a22000080415b283a05000a2a
make_dll() { $PY -c "import sys; open(sys.argv[1],'wb').write(b'x' * 20 + b'\x6e' + bytes.fromhex('$OLD$REST') + sys.argv[2].encode())" "$D" "$1"; }
wide() { $PY -c "
import struct, sys
d = open(sys.argv[1], 'rb').read(); c = d[21:48]
rest = d[:21] == b'x' * 20 + b'\x6e' and d[48:] == bytes.fromhex('$REST') + sys.argv[2].encode()
code = c[:6] + c[10:] == bytes.fromhex('000002036b22' + '5a69036b220000103f5a6928810800062a')
print(round(struct.unpack('<f', c[6:10])[0], 4), code and rest)" "$D" "$1"; }
$PY - "$T/games.json" "$APPDIR/games.json" "$T/steam.json" "$T/steam.found.json" <<'EOF'
import json, sys
t, book, st, found = sys.argv[1:5]
d = json.load(open(t)); d["games"].append(next(g for g in json.load(open(book, encoding="utf-8"))["games"] if g["appid"] == 1055540))
json.dump(d, open(t, "w"))
for f in (st, found):
    d = json.load(open(f)); d["1055540"] = {"res": "Default", "opts": ""}; json.dump(d, open(f, "w"))
EOF
make_dll v1; tree > "$T/found.tree"
$A set 1055540 32:9 | grep -E '^(msg|error)'
check "32:9: twice as wide, everything else the same" "[ \"\$(wide v1)\" = '2.0 True' ]"
$A set 1055540 21:9 >/dev/null
check "21:9: 1.34 times as wide (1720x720)" "[ \"\$(wide v1)\" = '1.3438 True' ] && [ \"\$(steamval 1055540 res)\" = 1720x720 ]"
$A set 1055540 16:10 >/dev/null
check "16:10: 0.9 times as wide" "[ \"\$(wide v1)\" = '0.9 True' ]"
$A launch 1055540 2560x720
check "a start at another size sets it, marked as filling the shape" "[ \"\$(wide v1)\" = '2.0 True' ] && [ -f $T/data/fills_wide/1055540 ]"
$A launch 1055540 2560x720 | grep -q already && ok "the next start changes nothing" || bad "the next start changes nothing"
$A set 1055540 16:9 | grep -E '^(msg|error)'
check "16:9: files and Steam as found" "tree | cmp -s - $T/found.tree && samesteam"
$A set 1055540 32:9 >/dev/null; make_dll update2; $A launch 1055540 2560x720 >/dev/null
check "after a game update the next start changes it again" "[ \"\$(wide update2)\" = '2.0 True' ]"
make_dll update3; tree > "$T/found.tree"; $A set 1055540 16:9 >/dev/null
check "16:9 after an update Fratio hasn't touched: the new file is left alone" "tree | cmp -s - $T/found.tree && samesteam"
$A set 1055540 32:9 >/dev/null; printf 'another version, no such number' > "$D"; tree > "$T/found.tree"
$A launch 1055540 2560x720
check "a version it doesn't know: file left alone, not marked as filling" "tree | cmp -s - $T/found.tree && [ ! -e $T/data/fills_wide/1055540 ]"
$A set 1055540 16:9 >/dev/null
$A set 1055540 32:9 | grep -q "isn't one the wide fix knows" && ok "and picking a shape says so" || bad "and picking a shape says so"
check "nothing changed" "tree | cmp -s - $T/found.tree && samesteam"

echo "--- a fix that doesn't match its checksum is refused"
rm -rf "$T/data/cache"; printf 'tampered' >> "$Z/$HA.zip"
$A set 1001 32:9 | grep -q "didn't match its checksum" && ok "bad checksum refused" || bad "bad checksum refused"
check "nothing changed" "tree | cmp -s - $T/found.tree && samesteam"

echo
[ $fails -eq 0 ] && echo "ALL PASSED" || echo "$fails FAILED"
exit $fails
