#!/bin/sh
# What Steam's UI costs in the 30 s after one D-pad press on the home screen: frames its window draws, the web helper's CPU
# and the whole system's. Run as root on the device with Steam's UI in front. Rounds alternate right and left so focus stays put.
#   uiafterpress.sh [rounds]
rounds=${1:-2}
export DISPLAY=:0 XAUTHORITY=/home/steam/.Xauthority
for r in $(seq 1 "$rounds"); do
  dir=right; [ $((r % 2)) = 0 ] && dir=left
  sleep 60
  mdeck pad "$dir"
  /tmp/fpscount -i 30 -n 1 > /tmp/uiap-fps &
  /tmp/proccpu.sh steamwebhelper 30 1 2>/dev/null > /tmp/uiap-web &
  /tmp/cpuwin.sh 30 > /tmp/uiap-cpu
  wait
  echo "round $r ($dir): $(cut -d: -f2 /tmp/uiap-fps | sed 's/^ //'), web helper $(sed 's/.*: \([0-9.]* %\).*/\1/' /tmp/uiap-web) of a core, system $(cut -d' ' -f2-3 /tmp/uiap-cpu)"
done
