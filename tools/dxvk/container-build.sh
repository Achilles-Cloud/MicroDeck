#!/bin/bash
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq meson ninja-build glslang-tools mingw-w64 g++-mingw-w64 git python3 >/dev/null
for arch in i686 x86_64; do
  update-alternatives --set $arch-w64-mingw32-gcc /usr/bin/$arch-w64-mingw32-gcc-posix >/dev/null
  update-alternatives --set $arch-w64-mingw32-g++ /usr/bin/$arch-w64-mingw32-g++-posix >/dev/null
done
NAME=${NAME:-dxvk}
cd /w/$NAME
DIST=/w/dist-$NAME
[ "$NAME" = dxvk ] && DIST=/w/dist
rm -rf $DIST
mkdir -p $DIST
for bits in 32 64; do
  d=x$bits
  meson setup --cross-file build-win$bits.txt --buildtype release --strip -Dbuild_id=false --prefix $DIST/$d /w/b-$NAME-$bits
  ninja -C /w/b-$NAME-$bits
  mkdir -p $DIST/$d
  find /w/b-$NAME-$bits/src -name '*.dll' -exec cp {} $DIST/$d/ \;
  ls -l $DIST/$d
done
