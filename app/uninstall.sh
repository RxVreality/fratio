#!/bin/sh
# Takes Fratio out: every game back to normal 16:9 exactly as it was, Fratio closed and taken out of SteamVR and the +
# menu. The app's files and its notes (data/) stay, so nothing is lost; delete ~/fratio yourself afterwards if you want.
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
export XDG_RUNTIME_DIR="/run/user/$(id -u)"
python3 -I "$HERE/fratio.py" master off | awk -F'\t' '$1=="msg"||$1=="error"{print $2}'
pkill -x fratio 2>/dev/null && sleep 1
"$HERE/fratio" --uninstall
rm -f "$HOME/.local/share/applications/fratio.desktop"
echo "Fratio is out. Every game has its normal screen."
