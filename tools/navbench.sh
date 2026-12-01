#!/bin/sh
# Steam's home screen while navigating: frames its window draws and the web helper's CPU during S seconds of D-pad presses
# (right and left alternating, so focus stays in place). Run as root on the device with Steam's home screen in front.
#   navbench.sh [seconds] [label]
t=${1:-10}; label=${2:-}
export DISPLAY=:0 XAUTHORITY=/home/steam/.Xauthority
sleep 3
/tmp/fpscount -i "$t" -n 1 > /tmp/nav-fps &
/tmp/proccpu.sh steamwebhelper "$t" 1 2>/dev/null > /tmp/nav-web &
end=$(( $(date +%s) + t )); n=0; d=right
while [ "$(date +%s)" -lt "$end" ]; do
  mdeck pad "$d" >/dev/null 2>&1; n=$((n + 1))
  [ $((n % 2)) = 0 ] && d=right || d=left
done
wait
echo "$label $n presses: $(cut -d: -f2 /tmp/nav-fps | sed 's/^ //'), web helper $(sed 's/.*: \([0-9.]* %\).*/\1/' /tmp/nav-web) of a core"
