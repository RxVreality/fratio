#!/bin/sh
# Runs on the Frame after a new Fratio is put in ~/fratio, either copied over as source (built here)
# or unpacked from a release download (install-frame.sh, which brings everything ready-built and sets
# FRATIO_PREBUILT=1). Builds the helpers if needed, installs Fratio's dashboard tab (app/install.sh) and prints a check.
# Starts no game. (~/wide-mode, Wide Mode's old folder, is kept as a link to ~/fratio on Frames that had it.)
WM=$HOME/fratio
cd "$WM" || exit 1
chmod +x fratio-run.sh fratio-watch.sh wide-run.sh worn.sh build-tools.sh hollow-knight/*.sh builtin/*.sh perf/*.sh \
  widepanel 2>/dev/null

if [ "${FRATIO_PREBUILT:-0}" = 1 ]; then
  echo "== ready-built helpers"
  for f in widepanel wakefix/wakefix.so app/fratio; do
    [ -f "$f" ] && echo "$f: ok" || echo "$f: MISSING"
  done
else
  echo "== tools"
  for t in xprop gamescopectl g++ python3 pkg-config; do printf '%s: %s\n' "$t" "$(command -v $t || echo MISSING)"; done
  pkg-config --exists xcb pangocairo && echo "xcb, pangocairo: ok" || echo "xcb or pangocairo headers MISSING"
  sh build-tools.sh
fi

echo "== games installed on this Frame (appids)"
for lib in $(sed -n 's/.*"path"[[:space:]]*"\(.*\)".*/\1/p' "$HOME/.local/share/Steam/steamapps/libraryfolders.vdf" 2>/dev/null); do
  ls "$lib/steamapps" 2>/dev/null | sed -n 's/^appmanifest_\([0-9]*\)\.acf$/\1/p'
done | sort -u > frame_installed.txt
echo "$(wc -l < frame_installed.txt) installed"

echo "== headset: $(sh worn.sh)"
if [ -f app/install.sh ]; then
  echo "== Fratio"
  sh app/install.sh
fi
