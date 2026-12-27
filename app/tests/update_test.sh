#!/bin/sh
# Tests Fratio's own update and the Start with SteamVR switch with the real program: it runs against a pretend SteamVR
# (fake_steamvr.cpp) in a throwaway home folder, its buttons are pressed, and it installs a pretend newer release over
# itself and starts again. Nothing real is touched and nothing is downloaded.
#   sh tests/update_test.sh        (from the app folder of a checkout, after tools/make-release.sh and
#                                   tools/make-update-test.sh; needs g++ and cairo)
# UPDATE_TEST_SHOTS=folder also keeps pictures of the tab on the way.
APPDIR=$(cd "$(dirname "$0")/.." && pwd)
REL=$APPDIR/../build/release
TRY=$APPDIR/../build/update-test/fratio-update-test
V=$(sed -n 's/^VERSION = "\(.*\)"/\1/p' "$APPDIR/fratio.py")
[ -f "$REL/Fratio-$V-linux-arm64.tar.gz" ] && [ -f "$TRY/try.sh" ] || {
  echo "First: sh tools/make-release.sh $V && sh tools/make-update-test.sh $V"; exit 2; }
OLD=$(ls "$TRY/old" | sed -n 's/^Fratio-\(.*\)-linux-arm64\.tar\.gz$/\1/p')   # this same build, under an older name
if pgrep -x fratio >/dev/null 2>&1 || pgrep -f '[S]teamLaunch AppId=' >/dev/null 2>&1; then
  echo "Fratio or a game is running here: not now."; exit 2
fi
[ "$(id -u)" -ne 0 ] || { echo "Run this as a normal user: Fratio's installer refuses to run as root."; exit 2; }
T=$(mktemp -d /tmp/fratio-update.XXXXXX)
GAME=; FP=
cleanup() {
  [ -z "$GAME" ] || kill "$GAME" 2>/dev/null
  for p in $(pgrep -f "^$T/home/fratio/app/fratio" 2>/dev/null); do kill "$p" 2>/dev/null; done
  sleep 1
  rm -rf "$T"
}
trap cleanup EXIT
fails=0
ok() { echo "ok    $1"; }
bad() { echo "FAIL  $1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }
wait_for() {   # what, seconds, condition
  n=0
  while ! eval "$3"; do n=$((n + 1)); [ $n -gt $(($2 * 5)) ] && { bad "$1"; return 1; }; sleep 0.2; done
  ok "$1"
}
click() { echo "$1 $2" > "$FAKE_STEAMVR/click.new"; mv "$FAKE_STEAMVR/click.new" "$FAKE_STEAMVR/click"; sleep 1; }
shot() { [ -z "${UPDATE_TEST_SHOTS:-}" ] || { sleep 0.5; cp "$FAKE_STEAMVR/tab.png" "$UPDATE_TEST_SHOTS/$1.png"; }; }
LOG=$T/home/fratio/app/data/fratio.log

# The pretend SteamVR, and a home folder of its own. The programs that would reach out of it are stand-ins.
export FAKE_STEAMVR=$T/steamvr VR_OVERRIDE=$T/steamvr HOME=$T/home VR_CONFIG_PATH=$T/steamvr VR_LOG_PATH=$T/steamvr
export XDG_RUNTIME_DIR=$T/run VK_ICD_FILENAMES=/dev/null VK_DRIVER_FILES=/dev/null   # no GPU: pictures come plain
export SYSTEM_LD_LIBRARY_PATH=${LD_LIBRARY_PATH:-}   # where a build machine has OpenVR's loader: Fratio passes it on
unset FRATIO_NO_UPDATE_CHECK FRATIO_TARBALL DISPLAY
mkdir -p "$T/bin" "$T/home" "$T/run"
for a in linux64 linuxarm64; do mkdir -p "$FAKE_STEAMVR/bin/$a"; done
# shellcheck disable=SC2046
g++ -O1 -std=c++17 -shared -fPIC -Wall "$APPDIR/tests/fake_steamvr.cpp" -I "$APPDIR/third_party/openvr" \
  $(pkg-config --cflags --libs cairo) -o "$FAKE_STEAMVR/bin/linux64/vrclient.so" || exit 1
cp "$FAKE_STEAMVR/bin/linux64/vrclient.so" "$FAKE_STEAMVR/bin/linuxarm64/"
printf '#!/bin/sh\n[ "$1" = -m ] && echo aarch64 || exec /usr/bin/uname "$@"\n' > "$T/bin/uname"
printf '#!/bin/sh\nexit 1\n' > "$T/bin/systemd-run"
cp "$T/bin/systemd-run" "$T/bin/systemctl"
chmod +x "$T/bin"/*
export PATH=$T/bin:$PATH

echo "--- an older Fratio is installed (this build, renamed $OLD)"
F=$T/home/fratio/app/fratio
sh "$TRY/try.sh" > "$T/setup.txt" 2>&1 || cat "$T/setup.txt"
wait_for "it's installed and runs" 10 "grep -q 'Fratio $OLD running' $LOG"
check "it's version $OLD" "[ \"\$($F --version)\" = 'Fratio $OLD' ]"
check "a new install starts with SteamVR" "[ \"\$(cat $FAKE_STEAMVR/apps)\" = 1 ]"
wait_for "within seconds it finds the pretend release" 15 "grep -q 'Fratio $V is out' $LOG"
touch "$FAKE_STEAMVR/quit"
wait_for "SteamVR closes: so does Fratio" 10 "! pgrep -f \"^$F\" >/dev/null"
rm -f "$FAKE_STEAMVR/tab.png"; : > "$LOG"
echo '{"master": true, "mine": "kept"}' > "$T/home/fratio/app/data/settings.json"

# The pretend release: the files as packed, and GitHub's answer about them. Its installer gets the download from there.
release() {   # version, notes: writes data/update-test
  D=$T/home/fratio/app/data/update-test; rm -rf "$D"; mkdir -p "$D"
  cp "$REL/Fratio-$V-linux-arm64.tar.gz" "$REL/Fratio-$V-linux-arm64.tar.gz.sha256" "$REL/install-frame.sh" "$D/"
  python3 -I - "$D" "$1" "$2" <<'PYEOF'
import hashlib, json, os, sys
d, v, notes = sys.argv[1:4]
assets = [{"name": n, "digest": "sha256:" + hashlib.sha256(open(os.path.join(d, n), "rb").read()).hexdigest(),
           "browser_download_url": "https://example.invalid/" + n} for n in sorted(os.listdir(d))]
json.dump({"tag_name": "v" + v, "draft": False, "prerelease": False, "body": notes, "assets": assets},
          open(os.path.join(d, "latest.json"), "w"))
PYEOF
}
U="python3 -I $T/home/fratio/app/update.py"

echo "--- what update.py makes of a release"
release "$V" "**A new thing.** It's \`good\`, see [the notes](https://example.invalid).

More below.
<!-- fratio-min-ok: $V-test1 | The old one ate settings. -->"
check "newer, with its first paragraph as plain words" \
  "[ \"\$($U check $OLD)\" = \"\$(printf \"newer\t$V\t1\tA new thing. It's good, see the notes.\tThe old one ate settings.\")\" ]"
check "the same version: nothing to do" "[ \"\$($U check $V)\" = \"\$(printf 'newest\t$V')\" ]"
check "a test build of it: the release is newer" "$U check $V-test1 | grep -q '^newer	$V	0	'"
check "0.10.0 is newer than 0.9.9" "python3 -I -c \"import sys; sys.path.insert(0, '$APPDIR'); import update as u; k = u.version_key; exit(not k('0.10.0') > k('0.9.9') > k('0.9.9-test2') > k('0.9.9-test1') > k('v0.9.8'))\""
python3 -I - "$D/latest.json" <<'PYEOF'
import json, sys
r = json.load(open(sys.argv[1])); r["prerelease"] = True; json.dump(r, open(sys.argv[1], "w"))
PYEOF
check "a prerelease isn't offered" "$U check $OLD | grep -q '^error'"

echo "--- downloads that are wrong never go in"
sum() { (cd "$T/home/fratio" && find . -path ./app/data -prune -o -type f -exec sha256sum {} + | sort -k2 | sha256sum); }
before=$(sum)
release "$V" "x"; $U check $OLD >/dev/null
echo "# changed on the way" >> "$D/install-frame.sh"
check "an installer that isn't the one GitHub lists" "$U install $OLD | grep -q 'match what GitHub lists'"
release "$V" "x"; $U check $OLD >/dev/null
echo x >> "$D/Fratio-$V-linux-arm64.tar.gz"
check "a download that doesn't match its checksum" "$U install $OLD | grep -q 'match its checksum'"
release "$V" "x"; $U check $OLD >/dev/null
mkdir "$T/broken"; tar -xzf "$D/Fratio-$V-linux-arm64.tar.gz" -C "$T/broken"
printf '#!/bin/sh\nexit 1\n' > "$T/broken/fratio/app/fratio"
tar -C "$T/broken" -czf "$D/Fratio-$V-linux-arm64.tar.gz" fratio
(cd "$D" && sha256sum "Fratio-$V-linux-arm64.tar.gz" > "Fratio-$V-linux-arm64.tar.gz.sha256")
check "a new version that doesn't run here" "$U install $OLD | grep -q 'pass its own test'"
check "after all three, every file is as it was" "[ \"\$(sum)\" = \"$before\" ]"
check "  and nothing is left lying around" "[ \"\$(ls $T/home/fratio/app/data/update)\" = \"\$(printf 'install-frame.sh\nlatest.json')\" ]"

echo "--- the tab: Start with SteamVR"
release "$V" "One screen, every shape. Fratio can update itself now, and start with SteamVR or not."
"$F" >"$T/out.txt" 2>&1 &
FP=$!   # started by hand, as SteamVR would
wait_for "Fratio runs" 10 "grep -q 'Fratio $OLD running' $LOG"
wait_for "  and draws its tab" 10 "[ -s $FAKE_STEAMVR/tab.png ]"
click 900 60
check "tapped: SteamVR won't start it any more" "[ \"\$(cat $FAKE_STEAMVR/apps)\" = 0 ]"
shot autostart-off
click 900 60
check "tapped again: it will" "[ \"\$(cat $FAKE_STEAMVR/apps)\" = 1 ]"
click 900 60
"$F" --install >/dev/null
check "installing again keeps it off" "[ \"\$(cat $FAKE_STEAMVR/apps)\" = 0 ]"

echo "--- the tab: a newer Fratio"
wait_for "it finds the newer one by itself" 15 "grep -q 'Fratio $V is out' $LOG"
sleep 1; shot update-ready
python3 -I -c 'import time; time.sleep(60)' SteamLaunch AppId=1 &   # what a running game looks like
GAME=$!
click 500 133
sleep 0.5; shot update-panel
press_update() { for y in 610 630 650 670 690 710; do click 600 $y; grep -q "Update now was pressed" "$LOG" && return; done; }
press_update
wait_for "Update now, with a game running: it says to close the game" 10 "grep -q 'not installed: A game is running' $LOG"
sleep 1; shot update-game-running
kill $GAME; wait $GAME 2>/dev/null; GAME=
check "  and nothing changed" "[ \"\$(sum)\" = \"$before\" ]"
sed -i 's/Update now was pressed/(the first try)/' "$LOG"
press_update
wait_for "Try again, the game closed: the new one goes in" 60 "grep -q 'update: $V is in place' $LOG"
wait_for "  the old Fratio ends" 20 "! kill -0 $FP 2>/dev/null"
wait_for "  the new one starts" 20 "grep -q 'Fratio $V running' $LOG"
sleep 2; shot updated
check "  it's version $V" "[ \"\$($F --version)\" = 'Fratio $V' ]"
check "  one Fratio runs" "[ \$(pgrep -f \"^$F\" | wc -l) = 1 ]"
check "  with its tab open again" "tail -5 $FAKE_STEAMVR/log | grep -q 'ShowDashboard fratio.dashboard'"
check "  picks and settings kept" "grep -q kept $T/home/fratio/app/data/settings.json"
check "  Start with SteamVR still off" "[ \"\$(cat $FAKE_STEAMVR/apps)\" = 0 ]"
check "  and the pretend release is gone" "[ ! -e $D ] && [ ! -e $T/home/fratio/app/data/update ]"
touch "$FAKE_STEAMVR/quit"
wait_for "SteamVR closes: so does Fratio" 10 "! pgrep -f \"^$F\" >/dev/null"

echo "--- a game that started without Fratio: its helper hands over"
mkdir -p "$T/w"
printf '#!/bin/sh\ntrap "echo \\"helper stopped\\" >> %s; exit 0" TERM\nwhile :; do sleep 1; done\n' "$LOG" > "$T/w/fratio-watch.sh"
chmod +x "$T/w/fratio-watch.sh"
"$T/w/fratio-watch.sh" 1 2560 720 stretch $$ &
sleep 0.5
echo "(from here)" >> "$LOG"
since() { sed '1,/(from here)/d' "$LOG" | grep -n "$1" | cut -d: -f1; }
FRATIO_NO_UPDATE_CHECK=1 "$F" >>"$T/out.txt" 2>&1 &
wait_for "Fratio starts" 15 "[ -n \"\$(since 'Fratio $V running')\" ]"
check "  and the helper was asked to stop first, and had" "[ \"\$(since 'helper stopped')\" -lt \"\$(since 'Fratio $V running')\" ]"
touch "$FAKE_STEAMVR/quit"
wait_for "  closed again" 10 "! pgrep -f \"^$F\" >/dev/null"

echo
[ $fails -eq 0 ] && echo "ALL PASSED" || { echo "$fails FAILED"; tail -40 "$LOG"; }
exit $fails
