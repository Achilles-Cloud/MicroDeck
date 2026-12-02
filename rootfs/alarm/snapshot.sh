#!/bin/bash
# Freezes the Arch Linux ARM packages a MicroDeck release is built from, the way Valve freezes core-3.10/extra-3.10 per SteamOS
# release. Runs inside the Arch Linux ARM aarch64 rootfs (rootfs/alarm/Dockerfile.snapshot): updates it, then downloads every package
# the image installs (packages.txt) and everything MicroDeck's own packages (pkgbuild/*) need to build, with all their dependencies,
# into /repo, and makes /repo a pacman repository ("snapshot"). Images and package builds then use only /repo.
set -euo pipefail
here=$(dirname "$0")
pacman-key --init >/dev/null
pacman-key --populate archlinuxarm >/dev/null
# Containers have no Landlock for pacman's download sandbox.
sed -i 's/^#\?ParallelDownloads.*/ParallelDownloads = 8/; s/^CheckSpace/#CheckSpace/; s/^\[options\]$/[options]\nDisableSandbox/' /etc/pacman.conf
# The tarball's kernel and boot pieces are not ours (MicroDeck boots its own kernel); dropping them first skips their initramfs rebuild.
pacman -Rdd --noconfirm linux-aarch64 mkinitcpio mkinitcpio-busybox 2>/dev/null || true
pacman -Syu --noconfirm --needed base-devel

names() {
  grep -vE '^\s*(#|$)' "$here/packages.txt" | sed 's/\s*#.*//'
  echo base-devel
  # Names only: version constraints are dropped, "foo.so" provisions are resolved by pacman. The runtime dependencies of split
  # packages (mesa's) come in with Arch Linux ARM's own build of the same package, which packages.txt names.
  for p in "$here"/pkgbuild/*/PKGBUILD; do
    (cd "$(dirname "$p")" && CARCH=aarch64 && . ./PKGBUILD && printf '%s\n' "${depends[@]}" "${makedepends[@]}" "${checkdepends[@]}") \
      | sed -E 's/[<>=].*//; s/^\s+//' | grep -v '^$'
  done
}
mapfile -t all < <(names | sort -u)
echo "snapshot: ${#all[@]} names"
# An empty local database makes pacman download every dependency, including what this container already has installed.
db=/tmp/snapdb
rm -rf "$db" && mkdir -p "$db/local" && cp -r /var/lib/pacman/sync "$db/"
mkdir -p /repo
pacman -Sw --noconfirm --dbpath "$db" --cachedir /repo "${all[@]}"
cd /repo
rm -f ./*.part
# What the snapshot holds, for the record and for comparing snapshots.
find . -maxdepth 1 -name '*.pkg.tar.*' ! -name '*.sig' -printf '%f\n' | sort > /repo/packages.list
xargs -a /repo/packages.list repo-add -q snapshot.db.tar.gz
date -u +%Y-%m-%dT%H:%MZ > /repo/created
echo "snapshot: $(wc -l < /repo/packages.list) packages, $(du -sh /repo | cut -f1)"
