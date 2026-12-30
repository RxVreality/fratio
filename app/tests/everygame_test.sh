#!/bin/sh
# Tests Every game (one shape for all games) with the real program: a pretend SteamVR (fake_steamvr.cpp) and a pretend
# Steam library, with games set by hand to three other shapes, as on a real Frame on 2026-12-30. The shapes at the top are
# pressed and every game's size in the pretend Steam is checked. Nothing real is touched and nothing goes online.
#   sh tests/everygame_test.sh     (from the app folder, after build.sh; needs g++ and cairo)
# EVERYGAME_TEST_SHOTS=folder also keeps pictures of the tab.
APPDIR=$(cd "$(dirname "$0")/.." && pwd)
if pgrep -x fratio >/dev/null 2>&1; then echo "Fratio is running here: not now."; exit 2; fi
T=$(mktemp -d /tmp/fratio-every.XXXXXX)
FP=; GP=
trap 'kill $FP $GP 2>/dev/null; sleep 0.5; rm -rf "$T"' EXIT
fails=0
ok() { echo "ok    $1"; }
bad() { echo "FAIL  $1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }
wait_for() {   # what, seconds, condition
  n=0
  while ! eval "$3"; do n=$((n + 1)); [ $n -gt $(($2 * 5)) ] && { bad "$1"; return 1; }; sleep 0.2; done
  ok "$1"
}
click() { echo "$1 $2" > "$FAKE_STEAMVR/click.new"; mv "$FAKE_STEAMVR/click.new" "$FAKE_STEAMVR/click"; }
shot() { [ -z "${EVERYGAME_TEST_SHOTS:-}" ] || { sleep 0.5; cp "$FAKE_STEAMVR/tab.png" "$EVERYGAME_TEST_SHOTS/$1.png"; }; }

export FAKE_STEAMVR=$T/steamvr VR_OVERRIDE=$T/steamvr HOME=$T/home VR_CONFIG_PATH=$T/steamvr VR_LOG_PATH=$T/steamvr
export XDG_RUNTIME_DIR=$T/run VK_ICD_FILENAMES=/dev/null VK_DRIVER_FILES=/dev/null   # no GPU: pictures come plain
export SYSTEM_LD_LIBRARY_PATH=${LD_LIBRARY_PATH:-} FRATIO_NO_UPDATE_CHECK=1
unset DISPLAY
S=$T/steam
mkdir -p "$T/home" "$T/run" "$T/wm/app/data" "$S/steamapps/common"
for a in linux64 linuxarm64; do mkdir -p "$FAKE_STEAMVR/bin/$a"; done
# shellcheck disable=SC2046
g++ -O1 -std=c++17 -shared -fPIC -Wall "$APPDIR/tests/fake_steamvr.cpp" -I "$APPDIR/third_party/openvr" \
  $(pkg-config --cflags --libs cairo) -o "$FAKE_STEAMVR/bin/linux64/vrclient.so" || exit 1
cp "$FAKE_STEAMVR/bin/linux64/vrclient.so" "$FAKE_STEAMVR/bin/linuxarm64/"
echo 1 > "$FAKE_STEAMVR/apps"

# Fratio's own files and the games: some set by hand, one that needs a mod for it, one that can't be wide, one whose fix
# doesn't know this version, two of Steam's own tools and a VR game
tar -C "$APPDIR" -cf - --exclude=./data --exclude=./third_party --exclude=./src . | tar -C "$T/wm/app" -xf -
printf '"libraryfolders"\n{\n\t"0" { "path"\t\t"%s" }\n}\n' "$S" > "$S/steamapps/libraryfolders.vdf"
man() { printf '"AppState"\n{\n\t"appid"\t\t"%s"\n\t"name"\t\t"%s"\n\t"installdir"\t\t"%s"\n}\n' "$1" "$2" "$2" > "$S/steamapps/appmanifest_$1.acf"; mkdir -p "$S/steamapps/common/$2"; }
man 1055540 "A Short Hike"; man 211440 "Adventures of Shuggy"; man 945360 "Among Us"; man 2379780 "Balatro"
man 1478500 "Big Walk"; man 1942280 "Brotato"; man 504230 "Celeste"; man 1227690 "Severed Steel"
man 4343432 "FEX"; man 4343433 "Lepton 11"; man 4343434 "Contractors Showdown"
mkdir -p "$S/steamapps/common/A Short Hike/AShortHike_Data/Managed"
python3 -I -c "import sys; open(sys.argv[1], 'wb').write(bytes.fromhex('6e0203036b22000010415a22000080415b283a05000a28810800062a'))" "$S/steamapps/common/A Short Hike/AShortHike_Data/Managed/Assembly-CSharp.dll"
echo '{"2379780": {"res": "Default", "opts": "MANGOHUD=1 %command%"}}' > "$T/steam.json"
echo '{"built": "", "games": {}}' > "$T/community.json"
export FRATIO_WM=$T/wm FRATIO_STEAM_ROOT=$S FRATIO_FAKE_STEAM=$T/steam.json FRATIO_COMMUNITY=$T/community.json
A="python3 -I $T/wm/app/fratio.py"
$A set 1055540 32:9 >/dev/null; $A set 1227690 21:9 >/dev/null; $A set 1478500 16:10 >/dev/null

ALL="1055540 211440 945360 2379780 1478500 504230 1227690"   # every game that can be shaped at all
at() {   # size, games: are they all at it in the pretend Steam? (those that aren't are kept in $T/left)
  python3 -I - "$T/steam.json" "$@" > "$T/left" <<'PYEOF'
import json, sys
d = json.load(open(sys.argv[1]))
left = [(i, d.get(i, {}).get("res", "Default")) for i in sys.argv[3:] if d.get(i, {}).get("res", "Default") != sys.argv[2]]
print("\n".join("      %s is at %s" % x for x in left))
sys.exit(bool(left))
PYEOF
}
every() {   # what, size, press x, games: they all get there
  click "$3" 271; w=$1; z=$2; shift 3
  wait_for "$w" 8 "at $z $*" || cat "$T/left"
  sleep 1.2
}

"$T/wm/app/fratio" > "$T/out.txt" 2>&1 & FP=$!
wait_for "Fratio runs and draws its tab" 15 "[ -s $FAKE_STEAMVR/tab.png ]" || { cat "$T/out.txt"; exit 1; }
sleep 2; shot 0-before
# shellcheck disable=SC2086
{
every "16:10 at the top: every game is 16:10, the ones set by hand too" 1280x800 1420 $ALL
shot 1-every-16-10
check "  Steam's own tools and a VR game aren't touched" "at Default 4343432 4343433 4343434"
check "  and the tab's count is what Steam really has: 7 of 8" "$A status | grep -q \"\$(printf 'default\t16:10\t7\t8')\""
$A set 2379780 21:9 >/dev/null
check "a game set by hand after that keeps its own shape" "$A sync >/dev/null; at 1720x720 2379780"
check "  and isn't counted: 6 of 8" "$A status | grep -q \"\$(printf 'default\t16:10\t6\t8')\""
every "16:10 again, already lit: that game is 16:10 again" 1280x800 1420 $ALL
every "32:9: every game that can do it" 2560x720 1740 1055540 945360 2379780 1478500 1227690
check "  one that can't, and one that needs a mod for it, are back to normal" "at Default 211440 504230"
check "  their cards say why" "$A status > $T/st; grep -q \"Can't do 32:9 yet, so it stays 16:9\" $T/st && grep -q 'Celeste.*Every game leaves it at 16:9: not known to do 32:9' $T/st"
shot 2-every-32-9
( cd "$S/steamapps/common/Among Us" && cp "$(command -v sleep)" game && exec "$S/steamapps/common/Among Us/game" 300 ) & GP=$!
sleep 0.5
every "21:9 with a game running: the others get it" 1720x720 1580 1055540 2379780 1478500 1227690
check "  the running one is left alone" "at 2560x720 945360"
shot 3-one-running
kill $GP; GP=
$A sync >/dev/null
check "  and gets it once it's closed" "at 1720x720 945360"
every "16:9: every game is back to normal" Default 1260 $ALL
}
check "  exactly as found" "[ \"\$(python3 -I -c \"import json; d=json.load(open('$T/steam.json')); print(sorted((k, v['res'], v['opts']) for k, v in d.items() if v['opts'] or v['res'] != 'Default'))\")\" = \"[('2379780', 'Default', 'MANGOHUD=1 %command%')]\" ]"
shot 4-every-16-9
echo
[ $fails -eq 0 ] && echo "ALL PASSED" || { echo "$fails FAILED"; tail -n 20 "$T/out.txt"; tail -n 20 "$T/wm/app/data/fratio.log"; }
exit $fails
