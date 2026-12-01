#!/bin/bash
# Builds one of MicroDeck's packages (rootfs/alarm/pkgbuild/<name>) inside the snapshot image, against the snapshot's packages only.
# Our patches stay in rootfs/patches and tools/mesa/patches and are copied next to the PKGBUILD here. The packages land in /out.
#   docker run --rm -v <repo>:/src:ro -v <out>:/out microdeck-alarm-snapshot:<date> bash /src/rootfs/alarm/makepkg.sh <name>
set -euo pipefail
name=$1
src=${SRC:-/src}
cp "$src/rootfs/alarm/pacman-snapshot.conf" /etc/pacman.conf
[ -f /microdeck/microdeck.db ] || sed -i '/^\[microdeck\]/,/^$/d' /etc/pacman.conf
pacman -Sy
work=/build/$name
rm -rf "$work" && mkdir -p /build && cp -r "$src/rootfs/alarm/pkgbuild/$name" "$work"
case $name in
  gamescope) cp "$src"/rootfs/patches/gamescope/*.patch "$work/" ;;
  inputplumber) cp "$src"/rootfs/patches/inputplumber/*.patch "$work/" ;;
  mesa) cp "$src"/tools/mesa/patches/bo-cache/*.patch "$work/" ;;
esac
id builder >/dev/null 2>&1 || useradd -m builder
echo 'builder ALL=(ALL) NOPASSWD: ALL' > /etc/sudoers.d/builder
chown -R builder: /build
mkdir -p /out && chmod 777 /out
# Mesa's tarball is signed by the release managers in keys/pgp.
if [ -d "$work/keys/pgp" ]; then
  for k in "$work"/keys/pgp/*.asc; do sudo -u builder gpg --batch --import "$k" 2>/dev/null; done
fi
cd "$work"
sudo -u builder env MAKEFLAGS="-j$(nproc)" PKGDEST=/out makepkg --syncdeps --noconfirm --ignorearch --nocheck --cleanbuild
ls -la /out
