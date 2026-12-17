#!/bin/sh
# fastcore.sh <appid> <exe name>: give a CPU-bound game's main thread the Frame's fastest core to itself.
#
# Why (Risk of Rain 2, 2026-12-12): in a run the game is held back by ONE thread (its main thread, x86 code
# translated by FEX, ~86% of a core) while the GPU sits at ~40%. Steam lets the game use cpus 3-7; the main thread
# hops between the Cortex-A720 cores (3-6) and the one Cortex-X4 (7). Kept on the X4, with every other game thread on
# 3-6, the same scene went from 37 to 44 fps (measured twice, A/B and B/A, perf/results/ror-pod-pin-ab, -unpin-ba).
#
# Started by fratio-run.sh (as its own user service) for the appids listed in perf/fastcore.list. Waits for the game's
# Windows program, then every 5 s puts its main thread on the fastest allowed core and its other threads (new ones
# included: threads inherit the affinity of the thread that made them) on the remaining allowed cores. Ends with the
# game. Log: /tmp/fastcore-<appid>.log.  Stop it any time: systemctl --user stop 'fastcore-*'
APP=$1; EXE=$2; LOG=/tmp/fastcore-$APP.log
echo "$(date '+%F %T') fastcore for $APP ($EXE)" > $LOG
expand() { echo "$1" | tr ',' '\n' | while IFS=- read a b; do seq $a ${b:-$a}; done; }
gamepid() { pgrep -f "[/\\\\]$EXE" | while read p; do echo "$(ls /proc/$p/task 2>/dev/null | wc -l) $p"; done |
            sort -n | tail -1 | cut -d' ' -f2; }
i=0; pid=
while [ $i -lt 240 ]; do
  pid=$(gamepid); [ -n "$pid" ] && [ "$(ls /proc/$pid/task | wc -l)" -gt 20 ] && break
  sleep 2; i=$((i+2)); pid=
done
[ -n "$pid" ] || { echo "game program not found after 240 s: nothing done" >> $LOG; exit 0; }
sleep 10   # let the game start its threads
ALLOWED=$(grep Cpus_allowed_list /proc/$pid/status | awk '{print $2}')
FAST=; best=0
for c in $(expand "$ALLOWED"); do
  cap=$(cat /sys/devices/system/cpu/cpu$c/cpu_capacity 2>/dev/null || echo 0)
  [ "$cap" -gt "$best" ] && { best=$cap; FAST=$c; }
done
REST=$(expand "$ALLOWED" | grep -vx "$FAST" | tr '\n' ',' | sed 's/,$//')
[ -n "$FAST" ] && [ -n "$REST" ] || { echo "allowed cpus $ALLOWED: no fast core to give, nothing done" >> $LOG; exit 0; }
echo "game pid $pid; allowed cpus $ALLOWED; main thread -> cpu $FAST (capacity $best), other threads -> $REST" >> $LOG
n=0
while kill -0 $pid 2>/dev/null; do
  for t in /proc/$pid/task/*; do
    tid=${t##*/}; want=$REST; [ "$tid" = "$pid" ] && want=$FAST
    [ "$(grep Cpus_allowed_list $t/status 2>/dev/null | awk '{print $2}')" = "$want" ] || taskset -pc "$want" "$tid" >/dev/null 2>&1
  done
  [ $n = 0 ] && echo "$(date +%T) set: main thread on $(taskset -pc $pid 2>/dev/null | sed 's/.*: //')" >> $LOG
  n=$((n+1)); sleep 5
done
echo "$(date +%T) game ended" >> $LOG
