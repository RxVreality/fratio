#!/bin/sh
# Builds Fratio's two small helpers from this folder: widepanel (looks at and reshapes a game's screen; the old
# per-game watcher uses it when the dashboard tab isn't running) and the wake fix (stops 5-second freezes in 32-bit
# Windows games). Used by setup.sh on the Frame and by GitHub's build machine for the release download.
#   sh build-tools.sh
WM=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$WM" || exit 1
VR=/opt/steamvr/bin/linuxarm64
LINKVR=$VR
[ -f "$VR/libopenvr_api.so" ] || LINKVR=$WM/app/third_party/openvr/lib/linuxarm64
[ -d "$LINKVR" ] || LINKVR=$WM/../app/third_party/openvr/lib/linuxarm64   # in the repository, app/ sits beside frame/
INC=$WM/app/third_party/openvr
[ -d "$INC" ] || INC=$WM/../app/third_party/openvr
rc=0

echo "== widepanel (a tool for tests: look at and reshape a game's screen by hand)"
if g++ -O2 -std=c++17 widepanel.cpp -I "$INC" -L"$LINKVR" -lopenvr_api \
     -Wl,-rpath,"$VR" -o widepanel.new 2>build_err.txt; then
  mv -f widepanel.new widepanel; echo "built"
else echo "build failed, keeping the old one:"; tail -5 build_err.txt; rc=1; fi

echo "== wake fix (stops 5-second freezes in 32-bit Windows games)"
if gcc -O2 -fPIC -shared -ftls-model=initial-exec -o wakefix/wakefix.so.new wakefix/wakefix.c 2>>build_err.txt; then
  mv -f wakefix/wakefix.so.new wakefix/wakefix.so; echo "built"
else echo "build failed, keeping the old one if there is one:"; tail -5 build_err.txt; rc=1; fi
exit $rc
