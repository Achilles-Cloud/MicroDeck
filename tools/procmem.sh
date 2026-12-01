#!/bin/sh
# Memory of the processes whose command line contains WORD: RSS and PSS summed (MB), from /proc/<pid>/smaps_rollup.
#   procmem.sh WORD
word=$1
rss=0; pss=0; n=0
for p in /proc/[0-9]*; do
  [ "${p#/proc/}" = "$$" ] && continue
  tr '\0' ' ' < "$p/cmdline" 2>/dev/null | grep -qF -- "$word" || continue
  case "$(cat "$p/comm" 2>/dev/null)" in sh|bash|grep|tr|awk) continue ;; esac
  r=$(awk '/^Rss:/ {print $2}' "$p/smaps_rollup" 2>/dev/null); s=$(awk '/^Pss:/ {print $2}' "$p/smaps_rollup" 2>/dev/null)
  rss=$((rss + ${r:-0})); pss=$((pss + ${s:-0})); n=$((n + 1))
done
echo "$word: $n processes, RSS $((rss / 1024)) MB, PSS $((pss / 1024)) MB"
