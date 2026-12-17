#!/bin/sh
# Prints "worn" if the last XRService presence line says someone has the Frame on, "not worn" if it says nobody does,
# "unknown" otherwise. Looks back through the newest few logs, because XRService only writes a line when it changes.
# Never start a test game while it says worn.
L="$HOME/.local/share/Steam/logs"
last=$(ls "$L"/XRService-*.log 2>/dev/null | sort | tail -4 | while read f; do grep -a -o "\[UserPresence\] \(Not \)\?Detected" "$f"; done | tail -1)
case "$last" in
  *"Not Detected") echo "not worn" ;;
  *Detected) echo worn ;;
  *) echo unknown ;;
esac
