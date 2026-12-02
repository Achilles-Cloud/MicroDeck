#!/bin/bash
# Assembles out/microdeck-h700-ddr4.img and out/microdeck-h700-ddr3.img from U-Boot + kernel + device trees and our rootfs. They run on
# every Anbernic H700 handheld with that memory type, the model picked in model.txt on the boot partition, and differ only in U-Boot
# (out/uboot/card-ddr4.bin, card-ddr3.bin: the memory type is built into its DRAM setup).
#   tools/build-image.sh       (runs itself inside an amd64 Debian container)
# Layout: MBR (disk id 53544d52), U-Boot at 8 KiB, p1 FAT32 "MICRODECK" 256 MiB at 16 MiB,
#         p2 ext4 "microdeck-root" sized to its contents (grown to the card on first boot).
# Boot partition: dtbs/ and dtbs/ddr3/ (the same trees with the memory at 1.2 V), extlinux/<model>.conf and extlinux/ddr3/<model>.conf per
# model, extlinux.conf and ddr3/extlinux.conf (the RG40XX-H's) for a model.txt that names no model, model.txt.
set -euo pipefail
cd "$(dirname "$0")/.."
if [ ! -f /.dockerenv ]; then
  exec env MSYS_NO_PATHCONV=1 docker run --rm --platform linux/amd64 -e STEAM_SEED -e MDECK_VERSION -v "$(pwd -W 2>/dev/null || pwd):/w" -w /w \
    debian:trixie bash -c 'export DEBIAN_FRONTEND=noninteractive; dpkg --add-architecture arm64; apt-get update -qq >/dev/null;
      apt-get install -y -qq e2fsprogs dosfstools mtools fdisk cpio device-tree-compiler >/dev/null 2>&1; tools/build-image.sh'
fi

for ram in ddr4 ddr3; do [ -f out/uboot/card-$ram.bin ] || { echo "no out/uboot/card-$ram.bin: run uboot/build.sh card-$ram"; exit 1; }; done
work=/tmp/img
rm -rf $work && mkdir -p $work/root $work/boot/extlinux/ddr3 $work/boot/dtbs/ddr3
echo "== unpacking rootfs"
tar -C $work/root -xpf out/rootfs.tar --numeric-owner
rm -f $work/root/.dockerenv
# the release tag when CI builds one (mdeck-update compares against it); "dev" is never offered an update
echo "${MDECK_VERSION:-dev}" > $work/root/etc/mdeck-release
# docker export leaves the container-managed files empty
cp overlay/etc/hostname overlay/etc/hosts $work/root/etc/
rm -f $work/root/etc/resolv.conf && ln -s ../run/NetworkManager/resolv.conf $work/root/etc/resolv.conf
# STEAM_SEED: a clean client from tools/fetch-steam.sh for release images; cache/steam-home.tar (a dev
# install, with its login) is the default for the dev card.
seed=${STEAM_SEED:-cache/steam-home.tar}
if [ -f "$seed" ]; then
  echo "== seeding the Steam install from $seed"
  tar -C $work/root/home/steam -xpf "$seed" --numeric-owner
  chown -R 1000:1000 $work/root/home/steam
fi

echo "== boot partition"
# Our kernel (kernel/build.sh, 7.2.0-mdeck: HIDRAW, UHID, USB/IP) when cache/kernel has it, else ROCKNIX's stock 7.2.0.
if [ -f cache/kernel/KERNEL ]; then
  cp cache/kernel/KERNEL $work/boot/KERNEL
else
  cp cache/boot/KERNEL $work/boot/KERNEL
fi
# Every Anbernic H700 tree: from our kernel build when it has them, else ROCKNIX's (same sources and patches). DDR3 boards run their memory
# at 1.2 V (ROCKNIX's rg35xx-2024-ddr3 overlay), so their copies set that on the PMIC's DCDC3.
for d in cache/kernel/dtbs cache/boot/device_trees; do
  ls $d/sun50i-h700-anbernic-*.dtb >/dev/null 2>&1 && { cp $d/sun50i-h700-anbernic-*.dtb $work/boot/dtbs/; break; }
done
models=$(cd $work/boot/dtbs && ls sun50i-h700-anbernic-*.dtb 2>/dev/null | sed 's/^sun50i-h700-anbernic-//; s/[.]dtb$//' | xargs)
[ -n "$models" ] || { echo "no Anbernic H700 device trees in cache/kernel/dtbs or cache/boot/device_trees"; exit 1; }
listed=" $(sed -n 's/^#  //p' uboot/model.txt | xargs) "
for m in $models; do
  [[ "$listed" == *" $m "* ]] || { echo "$m is not listed in uboot/model.txt"; exit 1; }
  f=sun50i-h700-anbernic-$m.dtb
  cp $work/boot/dtbs/$f $work/boot/dtbs/ddr3/$f
  dcdc3=$(fdtget -t s $work/boot/dtbs/ddr3/$f /__symbols__ reg_dcdc3)
  fdtput -t u $work/boot/dtbs/ddr3/$f "$dcdc3" regulator-min-microvolt 1200000
  fdtput -t u $work/boot/dtbs/ddr3/$f "$dcdc3" regulator-max-microvolt 1200000
done
[[ " $models " == *" rg40xx-h "* ]] || { echo "no device tree for the RG40XX-H"; exit 1; }
# Logging initramfs: writes bootlog-N.txt to this partition, then switches to the real root.
# (rdinit=/no-initramfs, which skips ROCKNIX's built-in initramfs, reset the board; this boots.)
(cd /tmp && apt-get download -qq busybox-static:arm64 >/dev/null 2>&1 && dpkg-deb -x busybox-static_*.deb bb)
ir=/tmp/ir && rm -rf $ir && mkdir -p $ir/bin $ir/dev $ir/proc $ir/sys $ir/mnt
cp /tmp/bb/usr/bin/busybox $ir/bin/busybox
sed 's/\r$//' debug/initramfs/init > $ir/init && chmod 755 $ir/init $ir/bin/busybox
(cd $ir && find . | cpio -o -H newc --quiet | gzip -9) > $work/boot/initrd.cpio.gz
# The host name carries the model, so two handhelds on the same network (or the same PC) can be told apart: microdeck-rg40xx-h,
# microdeck-rg28xx. /etc/hosts lists every one of them.
host() { echo "microdeck-${1%-rev6-panel}" | sed 's/-v2-panel$//'; }
conf() {  # conf MODEL DTB_DIR
  cat <<EOF
TIMEOUT 1
DEFAULT steamos
LABEL steamos
  LINUX /KERNEL
  INITRD /initrd.cpio.gz
  FDT /$2/sun50i-h700-anbernic-$1.dtb
  APPEND root=PARTUUID=53544d52-02 rootwait rw init=/lib/systemd/systemd console=ttyS0,115200 console=tty0 panic=10 oops=panic softlockup_panic=1 quiet loglevel=3 systemd.show_status=auto vt.global_cursor_default=0 fsck.repair=yes systemd.hostname=$(host $1)
EOF
}
for m in $models; do
  conf $m dtbs > $work/boot/extlinux/$m.conf
  conf $m dtbs/ddr3 > $work/boot/extlinux/ddr3/$m.conf
done
cp $work/boot/extlinux/rg40xx-h.conf $work/boot/extlinux/extlinux.conf
cp $work/boot/extlinux/ddr3/rg40xx-h.conf $work/boot/extlinux/ddr3/extlinux.conf
cp uboot/model.txt $work/boot/model.txt
sed -i "s/^127.0.1.1 .*/127.0.1.1 microdeck $(for m in $models; do host $m; done | sort -u | xargs)/" $work/root/etc/hosts
cat > $work/boot/wifi.txt.example <<EOF
# To join Wi-Fi on first start: copy this file to wifi.txt on this partition and fill it in.
# The first start downloads Steam (about 1 GB), so the handheld needs a connection.
ssid=YourNetworkName
psk=YourPassword
# Optional: band=a joins 5 GHz only (usually much faster than 2.4 GHz); band=bg joins 2.4 GHz only.
EOF
cat > $work/boot/authorized_keys.example <<EOF
# Optional: for SSH access, put your public key(s) here, one per line (ssh-ed25519 AAAA... you@host), and rename this
# file to authorized_keys. They are installed for root and steam at the next boot. adb over USB works without it.
EOF
boot_mb=256
truncate -s ${boot_mb}M $work/boot.img
mkfs.vfat -F 32 -n MICRODECK -i 53544d52 $work/boot.img >/dev/null
mcopy -s -i $work/boot.img $work/boot/* ::/

echo "== root partition"
used_mb=$(du -sm $work/root | cut -f1)
# Fixed size: the data partition (/home, created on first boot) starts right after the root at the same offset in every
# image, which is what lets a reflash find the previous one.
root_mb=3072
[ "$used_mb" -lt 2600 ] || { echo "root is ${used_mb} MB, too big for the fixed ${root_mb} MB root"; exit 1; }
mke2fs -q -t ext4 -L microdeck-root -m 1 -E root_owner=0:0 -d $work/root $work/root.img ${root_mb}M
rm -rf $work/root

echo "== disk images"
out=out/microdeck-h700-ddr4.img
# The image must end exactly where the root ends: flashing it must not touch the data partition that follows.
total_mb=$(( 16 + boot_mb + root_mb ))
rm -f $out && truncate -s ${total_mb}M $out
dd if=out/uboot/card-ddr4.bin of=$out bs=1K seek=8 conv=notrunc status=none
sfdisk -q $out <<EOF
label: dos
label-id: 0x53544d52
start=16MiB, size=${boot_mb}MiB, type=c, bootable
start=$(( 16 + boot_mb ))MiB, size=${root_mb}MiB, type=83
EOF
dd if=$work/boot.img of=$out bs=1M seek=16 conv=notrunc status=none
dd if=$work/root.img of=$out bs=1M seek=$(( 16 + boot_mb )) conv=notrunc status=none
sfdisk -l $out
rm -rf $work
ddr3=out/microdeck-h700-ddr3.img
cp $out $ddr3
dd if=/dev/zero of=$ddr3 bs=1K seek=8 count=$(( 16 * 1024 - 8 )) conv=notrunc status=none
dd if=out/uboot/card-ddr3.bin of=$ddr3 bs=1K seek=8 conv=notrunc status=none
ls -la $out $ddr3
