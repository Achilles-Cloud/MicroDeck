#!/bin/sh
# CPU use of the processes whose command line contains WORD (all their threads), as % of one core, over a window.
#   proccpu.sh WORD [seconds] [rounds]
word=$1; t=${2:-15}; rounds=${3:-3}
hz=$(getconf CLK_TCK)
pids() { for p in /proc/[0-9]*; do [ "${p#/proc/}" = "$$" ] && continue; tr '\0' ' ' < "$p/cmdline" 2>/dev/null | grep -qF -- "$word" && case "$(cat "$p/comm")" in sh|bash|grep|tr) ;; *) echo "${p#/proc/}" ;; esac; done; }
ticks() { s=0; for p in $1; do v=$(awk '{print $14 + $15}' /proc/$p/stat 2>/dev/null); s=$((s + ${v:-0})); done; echo $s; }
for r in $(seq 1 "$rounds"); do
  list=$(pids)
  [ -n "$list" ] || { echo "no process matches $word"; exit 1; }
  a=$(ticks "$list"); sleep "$t"; b=$(ticks "$list")
  awk -v d="$((b - a))" -v t="$t" -v hz="$hz" -v r="$r" -v l="$(echo $list | tr ' ' ,)" \
    'BEGIN { printf "round %d: %.1f %% of a core (pids %s)\n", r, d * 100 / (hz * t), l }'
done
