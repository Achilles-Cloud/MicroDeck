#!/bin/bash
# Pushes out/dxvk/dist into the Proton tool of the connected handheld (originals kept in *-windows.orig). DEV_SERIAL picks the adb device.
set -euo pipefail
cd "$(dirname "$0")/../.."
export MSYS_NO_PATHCONV=1
D=/home/steam/.local/share/Steam/compatibilitytools.d/proton-armv8-proton-11.0-3/files/lib/wine/dxvk
bash tools/dev.sh sh "[ -d $D/x86_64-windows.orig ] || { cp -a $D/x86_64-windows $D/x86_64-windows.orig; cp -a $D/i386-windows $D/i386-windows.orig; }"
S=$(bash tools/dev.sh sh 'true' >/dev/null 2>&1; echo "${DEV_SERIAL:-}")
for a in x64:x86_64 x32:i386; do
  for f in d3d10core d3d11 d3d9 dxgi; do
    adb ${S:+-s $S} push "out/dxvk/dist/${a%%:*}/$f.dll" "/home/$f.dll" >/dev/null
    bash tools/dev.sh sh "cp /home/$f.dll $D/${a##*:}-windows/$f.dll && rm /home/$f.dll"
  done
done
