#!/bin/sh
# What the dashboard's + menu runs: opens Fratio's tab, starting Fratio first if it isn't running (SteamVR normally
# starts it by itself). Started detached, with the system's libraries rather than Steam's.
unset LD_PRELOAD
[ -n "${SYSTEM_LD_LIBRARY_PATH+x}" ] && export LD_LIBRARY_PATH="$SYSTEM_LD_LIBRARY_PATH"
HERE=$(dirname "$(readlink -f "$0")")
[ $# -eq 0 ] && set -- --open
setsid -f "$HERE/fratio" "$@" >/dev/null 2>>"$HERE/data/fratio-errors.txt" </dev/null
exit 0
