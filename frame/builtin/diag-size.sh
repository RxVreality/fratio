#!/bin/sh
# What size does a game really draw at? Runs quiet-test.sh with Proton's log on (it records DXVK's swap chain size),
# looks at the game's X screen and asks gamescope for a screenshot mid-run. Launch options are put back after.
#   sh diag-size.sh <appid> [seconds]
APP=$1; RUN=${2:-60}
WM=$HOME/fratio
J="env -u LD_LIBRARY_PATH -u LD_PRELOAD python3 -I $WM/steamjs.py"
OPTS="new Promise(r=>{const h=SteamClient.Apps.RegisterForAppDetails($APP,d=>{h.unregister();r(d.strLaunchOptions)});setTimeout(()=>r(null),5000)})"
[ "$(sh "$WM/worn.sh")" = "not worn" ] || { echo "headset is on (or unknown): not starting anything"; exit 3; }
OLD=$($J "$OPTS")
case "$OLD" in \"*) ;; *) echo "can't read launch options ($OLD)"; exit 1 ;; esac
putback() { $J "SteamClient.Apps.SetAppLaunchOptions($APP, $OLD)" >/dev/null; echo "launch options back: $($J "$OPTS")"; }
trap putback EXIT INT TERM
rm -f "$HOME/steam-$APP.log"
$J "SteamClient.Apps.SetAppLaunchOptions($APP, \"PROTON_LOG=1 DXVK_LOG_LEVEL=info \" + $OLD)" >/dev/null
echo "launch options for the test: $($J "$OPTS")"
( sleep 50
  echo "== mid-run: X screens"; for d in 0 1 2; do echo ":$d $(DISPLAY=:$d xdpyinfo 2>/dev/null | grep dimensions)"; DISPLAY=:$d xrandr 2>/dev/null | head -4; done
  ls /tmp/gamescope_*.png 2>/dev/null > /tmp/diag-shots-before
  DISPLAY=:0 xprop -root -f GAMESCOPECTRL_REQUEST_SCREENSHOT 32c -set GAMESCOPECTRL_REQUEST_SCREENSHOT 1 2>&1
  sleep 4; echo "== screenshots"; ls -l --time-style=+%T /tmp/gamescope_*.png "$HOME"/.local/share/Steam/userdata/*/760/remote/*/screenshots/*.jpg 2>/dev/null | tail -3
) > /tmp/diag-mid-$APP.txt 2>&1 &
sh "$WM/builtin/quiet-test.sh" "$APP" "$RUN"
wait
cat /tmp/diag-mid-$APP.txt
echo "== Proton log: swap chain / screen"
grep -a -i -E "swap ?chain|buffer size|Presenter|resolution|SetDisplayMode|ChangeDisplaySettings|mode [0-9]+x[0-9]+" "$HOME/steam-$APP.log" 2>/dev/null | grep -v -i "format" | head -25 | cut -c1-220
