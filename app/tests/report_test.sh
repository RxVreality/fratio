#!/bin/sh
# Tests the Report panel with the real program: it runs against a pretend SteamVR (fake_steamvr.cpp), a pretend Steam
# library with one game and a pretend community board. Its buttons are pressed and a note is typed on SteamVR's
# keyboard. Nothing real is touched and nothing goes online.
#   sh tests/report_test.sh        (from the app folder, after build.sh; needs g++ and cairo)
# REPORT_TEST_SHOTS=folder also keeps pictures of the panel.
APPDIR=$(cd "$(dirname "$0")/.." && pwd)
if pgrep -x fratio >/dev/null 2>&1; then echo "Fratio is running here: not now."; exit 2; fi
T=$(mktemp -d /tmp/fratio-report.XXXXXX)
FP=; BP=
trap 'kill $FP $BP 2>/dev/null; sleep 0.5; rm -rf "$T"' EXIT
fails=0
ok() { echo "ok    $1"; }
bad() { echo "FAIL  $1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }
wait_for() {   # what, seconds, condition
  n=0
  while ! eval "$3"; do n=$((n + 1)); [ $n -gt $(($2 * 5)) ] && { bad "$1"; return 1; }; sleep 0.2; done
  ok "$1"
}
click() { echo "$1 $2" > "$FAKE_STEAMVR/click.new"; mv "$FAKE_STEAMVR/click.new" "$FAKE_STEAMVR/click"; sleep 0.6; }
shot() { [ -z "${REPORT_TEST_SHOTS:-}" ] || { sleep 0.5; cp "$FAKE_STEAMVR/tab.png" "$REPORT_TEST_SHOTS/$1.png"; }; }

export FAKE_STEAMVR=$T/steamvr VR_OVERRIDE=$T/steamvr HOME=$T/home VR_CONFIG_PATH=$T/steamvr VR_LOG_PATH=$T/steamvr
export XDG_RUNTIME_DIR=$T/run VK_ICD_FILENAMES=/dev/null VK_DRIVER_FILES=/dev/null   # no GPU: pictures come plain
export SYSTEM_LD_LIBRARY_PATH=${LD_LIBRARY_PATH:-} FRATIO_NO_UPDATE_CHECK=1
unset DISPLAY
mkdir -p "$T/home" "$T/run" "$T/wm/app/data" "$T/steam/steamapps/common/Severed Steel"
for a in linux64 linuxarm64; do mkdir -p "$FAKE_STEAMVR/bin/$a"; done
# shellcheck disable=SC2046
g++ -O1 -std=c++17 -shared -fPIC -Wall "$APPDIR/tests/fake_steamvr.cpp" -I "$APPDIR/third_party/openvr" \
  $(pkg-config --cflags --libs cairo) -o "$FAKE_STEAMVR/bin/linux64/vrclient.so" || exit 1
cp "$FAKE_STEAMVR/bin/linux64/vrclient.so" "$FAKE_STEAMVR/bin/linuxarm64/"
echo 1 > "$FAKE_STEAMVR/apps"

# Fratio's own files, one game, a session of it that drew 16:9, and a board that's only here
tar -C "$APPDIR" -cf - --exclude=./data --exclude=./third_party --exclude=./src . | tar -C "$T/wm/app" -xf -
S=$T/steam
printf '"libraryfolders"\n{\n\t"0" { "path"\t\t"%s" }\n}\n' "$S" > "$S/steamapps/libraryfolders.vdf"
printf '"AppState"\n{\n\t"appid"\t\t"1227690"\n\t"name"\t\t"Severed Steel"\n\t"installdir"\t\t"Severed Steel"\n}\n' > "$S/steamapps/appmanifest_1227690.acf"
echo '{"1227690": {"res": "Default", "opts": ""}}' > "$T/steam.json"
printf '1227690\t%s\t12.0\t1280x720\tnormal\n' "$(( $(date +%s) - 900 ))" > "$T/wm/app/data/sessions.txt"
PORT=$((20000 + $$ % 20000)); FB=http://127.0.0.1:$PORT
python3 "$APPDIR/tests/fake_board.py" "$PORT" "$T/board" & BP=$!
printf '{"built": "", "url": "%s/community.json", "report": {"kind": "board", "url": "%s/api/report", "page": "%s/"}, "games": {}}\n' "$FB" "$FB" "$FB" > "$T/community.json"
export FRATIO_WM=$T/wm FRATIO_STEAM_ROOT=$S FRATIO_FAKE_STEAM=$T/steam.json FRATIO_COMMUNITY=$T/community.json
export no_proxy=127.0.0.1 NO_PROXY=127.0.0.1

"$T/wm/app/fratio" > "$T/out.txt" 2>&1 & FP=$!
wait_for "Fratio runs and draws its tab" 15 "[ -s $FAKE_STEAMVR/tab.png ]"
sleep 3   # its games
shot report-tab
click 1049 460     # Report, on the game
shot report-panel
click 850 258      # The picture: Stayed 16:9
click 1470 334     # How it ran: Slideshow (potato), the last of the four
click 700 410      # Opened at the wrong size
click 1100 410     # Had to set the size in the game
click 700 554      # Yes, first time
touch "$FAKE_STEAMVR/buffered"   # a keyboard that keeps the letters until its own Done
echo "it's \$HOME" > "$FAKE_STEAMVR/type"
click 1100 782     # A note
check "the note asks for SteamVR's keyboard" "grep -q ShowKeyboardForOverlay $FAKE_STEAMVR/log"
rm "$FAKE_STEAMVR/buffered"      # and the usual one, which sends each letter
printf ' and "quotez\bs" 21:9\n' > "$FAKE_STEAMVR/type"
click 1100 782     # The note again: more of it
check "  again: it carries on from what was typed" "grep -qF \"ShowKeyboardForOverlay it's \\\$HOME\" $FAKE_STEAMVR/log"
shot report-typing
check "  the keyboard stays up while typing" "! grep -q HideKeyboard $FAKE_STEAMVR/log"
click 1530 521     # Done
check "  Done puts it away" "grep -q HideKeyboard $FAKE_STEAMVR/log"
shot report-filled
click 1310 905     # Send report
wait_for "the report reaches the board" 10 "[ -s $T/board/got.jsonl ]"
check "  with everything that was tapped and typed" "python3 -I - $T/board/got.jsonl <<'PYEOF'
import json, sys
r = json.loads(open(sys.argv[1]).readline())
print('     ', {k: r.get(k) for k in ('appid', 'picture', 'ran', 'opened', 'issues', 'hud', 'note', 'drew')})
want = dict(appid=1227690, picture='stayed', ran='slideshow', opened='first', issues='wrongsize ingame', hud='skip', note='it\'s \$HOME and \"quotes\" 21:9', drew='1280x720')
sys.exit(any(r.get(k) != v for k, v in want.items()))
PYEOF"
sleep 1; shot report-sent
echo
[ $fails -eq 0 ] && echo "ALL PASSED" || { echo "$fails FAILED"; tail -20 "$T/out.txt" "$T/wm/app/data/fratio.log"; }
exit $fails
