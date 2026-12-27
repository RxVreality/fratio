#!/bin/sh
# Installs Fratio on a Steam Frame: builds it, adds it to SteamVR (a tab in the dashboard that starts with the
# headset), and starts it now. Run it as your normal user from the app folder (~/fratio/app). Starts no game and
# changes no game: sizes are only changed from Fratio's tab. Also takes out Wide Mode's old library tile.
#   sh install.sh
set -u
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
die() { echo "$1" >&2; exit 1; }
[ "$(id -u)" -ne 0 ] || die "Run this as your normal user, without sudo."
[ "$(uname -m)" = aarch64 ] || echo "Note: this is meant for the Steam Frame (ARM64); this machine is $(uname -m)."
export XDG_RUNTIME_DIR="/run/user/$(id -u)"
cd "$HERE" || exit 1
pgrep -x wide-mode-app >/dev/null 2>&1 && die "Wide Mode's old window is open. Close it first (Steam button, then Exit), then run this again."
chmod +x fratio.py steam-shortcut.py build.sh uninstall.sh open-fratio.sh 2>/dev/null
mkdir -p data
# A release download comes ready-built (and without build.sh); a copy sent from a PC is built here.
if [ -x fratio ] && { [ "${FRATIO_PREBUILT:-0}" = 1 ] || [ ! -f build.sh ]; }; then
  echo "$(./fratio --version 2>/dev/null) (ready-built)"
else
  sh build.sh || die "Fratio didn't build, so nothing else was changed."
fi
./fratio --selftest >/dev/null || die "Fratio's self-test failed (run ./fratio --selftest to see it), so nothing else was changed."
./fratio --layout >/dev/null || echo "Note: some text overlaps in Fratio's tab (run ./fratio --layout to see where)."
./fratio --icon "$HERE/fratio.png" || echo "The icon wasn't made (Fratio works without it)."
python3 -I -c "import json; b = json.load(open('games.json')); print('game book: %d games' % len(b['games']))" ||
  die "games.json can't be read."

# SteamVR: the app (a dashboard tab, started with SteamVR) and the + menu entry
sed "s|@APP@|$HERE|g" fratio.vrmanifest.in > fratio.vrmanifest
mkdir -p "$HOME/.local/share/applications"
sed "s|@APP@|$HERE|g" fratio.desktop.in > "$HOME/.local/share/applications/fratio.desktop.new" &&
  mv -f "$HOME/.local/share/applications/fratio.desktop.new" "$HOME/.local/share/applications/fratio.desktop"
./fratio --install || echo "SteamVR wasn't reachable, so Fratio isn't set to start with it yet. Run this again with SteamVR running."

# Wide Mode's library tile and window are replaced by the dashboard tab
J="env -u LD_LIBRARY_PATH -u LD_PRELOAD python3 -I $HERE/steam-shortcut.py"
if [ -f data/tile-appid ] || [ -f wide-mode-app ]; then
  $J remove "Wide Mode" >/dev/null 2>&1 && echo "Wide Mode's old library tile is out (Fratio lives in the dashboard now)."
  rm -f data/tile-appid wide-mode-app open-wide-mode.sh data/.window.lock
  rm -rf art
fi

if [ "${FRATIO_UPDATE:-0}" = 1 ]; then   # Fratio's own Update button: the running Fratio starts the new one itself
  echo "Fratio is updated and starts again by itself."
  exit 0
fi

# Start the new Fratio now (a running old one is closed first; it puts every screen back as it goes)
if pgrep -x fratio >/dev/null 2>&1; then
  pkill -x fratio
  for i in $(seq 1 30); do pgrep -x fratio >/dev/null 2>&1 || break; sleep 0.2; done
fi
# As its own user service, so it keeps running after this script (or an SSH session) ends. From the next SteamVR
# start on, SteamVR starts it by itself (unless that was turned off in Fratio's tab, which installing again keeps).
env -u LD_PRELOAD -u LD_LIBRARY_PATH systemd-run --user --collect --quiet --unit="fratio-$$" "$HERE/fratio" \
  2>/dev/null || sh open-fratio.sh --start
sleep 2
if pgrep -x fratio >/dev/null 2>&1; then echo "Fratio is running."; else echo "Fratio didn't start: see data/fratio-errors.txt"; fi
echo "To open it: the dashboard, then Fratio's tab (or the + menu, Fratio)."
