#!/bin/sh
# Steam session cost, for comparing SESSION=xorg and SESSION=gamescope. Run as root on the device right after steam-session starts, with
# cpuwin.sh, procmem.sh, proccpu.sh and fpscount (built from fpscount.c) in /tmp and mdeck-vpad running. Waits for Big Picture's home,
# settles 2 min, then idle CPU, memory and 30 s of D-pad presses.
#   sessbench.sh LABEL
label=$1
X="runuser -u steam -- env DISPLAY=:0 XAUTHORITY=/home/steam/.Xauthority"
t0=$(date +%s)
until mdeck eval "location.href" 2>/dev/null | grep -q "routes/library/home"; do
  [ $(( $(date +%s) - t0 )) -gt 600 ] && { echo "$label: home never reached"; exit 1; }
  sleep 5
done
echo "$label: home after $(( $(date +%s) - t0 ))s"
sleep 120
echo "$label: idle system CPU $(/tmp/cpuwin.sh 60)"
echo "$label: MemAvailable $(awk '/MemAvailable/ {print int($2/1024)}' /proc/meminfo) MB, swap used $(free -m | awk '/Swap/ {print $3}') MB"
for w in gamescope Xwayland Xorg openbox mdeck-focus unclutter steamwebhelper; do
  r=$(/tmp/procmem.sh "$w" 2>/dev/null); [ -n "$r" ] && echo "$label: $w $r"
done
$X /tmp/fpscount -i 30 -n 1 > /tmp/nav-fps &
/tmp/proccpu.sh steamwebhelper 30 1 2>/dev/null > /tmp/nav-web &
/tmp/cpuwin.sh 30 > /tmp/nav-sys &
end=$(( $(date +%s) + 30 )); n=0; d=right
while [ "$(date +%s)" -lt "$end" ]; do
  mdeck pad "$d" >/dev/null 2>&1; n=$((n + 1))
  [ $((n % 2)) = 0 ] && d=right || d=left
done
wait
echo "$label: navigating 30 s, $n presses: $(cut -d: -f2 /tmp/nav-fps | sed 's/^ //'), web helper $(sed 's/.*: \([0-9.]* %\).*/\1/' /tmp/nav-web) of a core, system $(cat /tmp/nav-sys)"
