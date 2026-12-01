#!/bin/sh
# Idle cost of InputPlumber on the handheld: CPU (% of one core) and context switches per second over a window.
#   ipbench.sh [seconds] [rounds]      (run as root on the device; leave the pad alone while it runs)
t=${1:-30}
rounds=${2:-2}
hz=$(getconf CLK_TCK)
for r in $(seq 1 "$rounds"); do
  pid=$(pidof inputplumber) || { echo "inputplumber is not running"; exit 1; }
  cs() { cat /proc/$pid/task/*/status 2>/dev/null | awk '/ctxt_switches/ {s += $2} END {print s + 0}'; }
  ticks() { awk '{print $14 + $15}' /proc/$pid/stat; }
  c0=$(cs); u0=$(ticks)
  sleep "$t"
  c1=$(cs); u1=$(ticks)
  awk -v u="$((u1 - u0))" -v c="$((c1 - c0))" -v t="$t" -v hz="$hz" -v r="$r" -v pid="$pid" \
    'BEGIN { printf "round %d pid %d: cpu %.1f %% of a core, %d context switches/s\n", r, pid, u * 100 / (hz * t), c / t }'
done
