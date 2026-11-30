#!/bin/bash
# MicroDeck for Anbernic's RK3566 handhelds (RG ARC-S and ARC-D first), made from a finished H700 image: the root filesystem is the
# same, the RK3566 parts come from a ROCKNIX RK3566 image:
#   - its boot loader (idbloader at sector 64, U-Boot at 8 MiB; it detects the model and picks the device tree from FDTDIR),
#   - its kernel and device trees on the boot partition,
#   - its kernel modules and firmware in the root.
#   BASE=out/ci5/microdeck-ddr4.img RK=cache/rk3566/rocknix-rk3566.img tools/build-image-rk3566.sh   writes out/microdeck-rk3566.img
# The ROCKNIX image: ROCKNIX-RK3566.aarch64-<release>-Generic.img.gz from github.com/ROCKNIX/distribution/releases.
set -euo pipefail
cd "$(dirname "$0")/.."
BASE=${BASE:-out/ci5/microdeck-ddr4.img}
RK=${RK:-cache/rk3566/rocknix-rk3566.img}
OUT=${OUT:-out/microdeck-rk3566.img}
[ -f "$BASE" ] && [ -f "$RK" ] || { echo "need BASE=$BASE and RK=$RK"; exit 1; }
win() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
MSYS_NO_PATHCONV=1 docker run --rm -i --privileged \
  -v "$(win "$(pwd)"):/w" -e BASE="$BASE" -e RK="$RK" -e OUT="$OUT" debian:trixie bash -s <<'EOS'
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null && apt-get install -y -qq mtools squashfs-tools rsync e2fsprogs fdisk >/dev/null 2>&1
cd /w
img=/tmp/out.img
echo "== base image"
cp "$BASE" $img
echo "== boot loader"
# the H700 U-Boot (eGON at 8 KiB) goes; the MBR in sector 0 stays
dd if=/dev/zero of=$img bs=1K seek=8 count=24 conv=notrunc status=none
dd if="$RK" of=$img bs=32K skip=1 seek=1 count=511 conv=notrunc status=none
echo "== ROCKNIX boot partition"
dd if="$RK" of=/tmp/rp1.img bs=1M skip=16 count=2048 status=none
rm -rf /tmp/rk && mkdir -p /tmp/rk
mcopy -s -i /tmp/rp1.img ::/KERNEL ::/device_trees ::/SYSTEM /tmp/rk/
rm /tmp/rp1.img
unsquashfs -q -d /tmp/rk/sys /tmp/rk/SYSTEM usr/lib/kernel-overlays/base >/dev/null
ls /tmp/rk/sys/usr/lib/kernel-overlays/base/lib/modules
echo "== boot partition"
dd if=$img of=/tmp/p1.img bs=1M skip=16 count=256 status=none
mdeltree -i /tmp/p1.img ::/dtbs ::/extlinux 2>/dev/null || true
mdel -i /tmp/p1.img ::/KERNEL ::/model.txt 2>/dev/null || true
mmd -i /tmp/p1.img ::/extlinux
mcopy -i /tmp/p1.img /tmp/rk/KERNEL ::/KERNEL
# U-Boot's fdtfile is rockchip/<board>.dtb, looked up under FDTDIR
mmd -i /tmp/p1.img ::/device_trees ::/device_trees/rockchip
mcopy -i /tmp/p1.img /tmp/rk/device_trees/*.dtb ::/device_trees/rockchip/
# ROCKNIX's RK3566 kernel unpacks no gzip initramfs (it took the file for an old-style initrd): ship it uncompressed
mcopy -i /tmp/p1.img ::/initrd.cpio.gz /tmp/initrd.cpio.gz && gzip -dc /tmp/initrd.cpio.gz > /tmp/initrd.cpio
mdel -i /tmp/p1.img ::/initrd.cpio.gz && mcopy -i /tmp/p1.img /tmp/initrd.cpio ::/initrd.cpio
cat > /tmp/extlinux.conf <<EOF
TIMEOUT 1
DEFAULT microdeck
LABEL microdeck
  LINUX /KERNEL
  INITRD /initrd.cpio
  FDTDIR /device_trees
  APPEND root=PARTUUID=53544d52-02 rootwait rw init=/lib/systemd/systemd console=ttyS2,1500000 console=tty0 panic=10 oops=panic loglevel=4 fsck.repair=yes systemd.hostname=microdeck-rg-arc
EOF
mcopy -i /tmp/p1.img /tmp/extlinux.conf ::/extlinux/extlinux.conf
mdir -i /tmp/p1.img ::/
dd if=/tmp/p1.img of=$img bs=1M seek=16 conv=notrunc status=none
echo "== root: modules and firmware"
mkdir -p /mnt/r
mount -o loop,offset=$(( (16 + 256) * 1024 * 1024 )) $img /mnt/r
base=/tmp/rk/sys/usr/lib/kernel-overlays/base/lib
rsync -a "$base/modules/" /mnt/r/lib/modules/
rsync -a --ignore-existing "$base/firmware/" /mnt/r/lib/firmware/
# Steam's virtual Deck controller (USB/IP, hid-steam): ROCKNIX's kernel leaves these out (kernel/build-rk3566-modules.sh)
[ -d out/rk3566-modules ] || { echo "no out/rk3566-modules: run kernel/build-rk3566-modules.sh"; exit 1; }
krel=$(ls /tmp/rk/sys/usr/lib/kernel-overlays/base/lib/modules)
mkdir -p /mnt/r/lib/modules/$krel/extra && cp out/rk3566-modules/*/*.ko /mnt/r/lib/modules/$krel/extra/
for d in /mnt/r/lib/modules/*/; do depmod -b /mnt/r "$(basename "$d")" 2>/dev/null || true; done
rsync -a overlay/usr/share/inputplumber/ /mnt/r/usr/share/inputplumber/
install -m 755 overlay/usr/local/sbin/mdeck-update /mnt/r/usr/local/sbin/mdeck-update
df -h /mnt/r | tail -1
umount /mnt/r
mkdir -p "$(dirname "$OUT")" && cp $img "$OUT"
ls -la "$OUT"
EOS
