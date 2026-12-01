#!/bin/sh
# Whole-system CPU use over a window, as a percentage of all cores (100 = every core busy).
#   cpuwin.sh [seconds]
t=${1:-20}
read -r _ u0 n0 s0 i0 w0 q0 sq0 st0 _ < /proc/stat
sleep "$t"
read -r _ u1 n1 s1 i1 w1 q1 sq1 st1 _ < /proc/stat
busy=$(( (u1 + n1 + s1 + q1 + sq1 + st1) - (u0 + n0 + s0 + q0 + sq0 + st0) ))
idle=$(( (i1 + w1) - (i0 + w0) ))
awk -v b="$busy" -v i="$idle" -v t="$t" 'BEGIN { printf "cpu %.1f %% of all cores over %d s\n", b * 100 / (b + i), t }'
