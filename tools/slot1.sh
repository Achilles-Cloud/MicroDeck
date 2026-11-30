#!/bin/bash
# Full control of the slot-1 card of a handheld running MicroDeck standalone, over USB, without moving the card.
# The mainline kernel cannot reboot into FEL (muOS's "efex" reboot is a vendor-kernel feature), so FEL mode breaks the boot header of the
# card's U-Boot instead: the boot ROM then finds nothing to boot in slot 1 and waits in FEL, and every boot goes through this PC, which
# loads a U-Boot into RAM (the card's own, or one under test) that boots the OS on the card.
#   tools/slot1.sh status                  adb, FEL, and whether the card's boot header is intact
#   tools/slot1.sh backup                  save the card's U-Boot (out/slot1/card-uboot-<time>.bin) from the running OS
#   tools/slot1.sh fel-mode on|off         break or restore the card's boot header (from the running OS)
#   tools/slot1.sh reboot                  reboot the running OS (into FEL when FEL mode is on)
#   tools/slot1.sh boot [u-boot.bin]       in FEL: load that U-Boot into RAM (default: the newest backup) and wait for the OS on adb
#   tools/slot1.sh write-uboot <bin>       write a U-Boot to the card from the running OS and read it back; FEL mode is kept as it was
#   tools/slot1.sh install <img[.xz]>      stage an image's boot and root partitions; the next boot installs them and keeps /home
# A U-Boot that hangs (its memory set-up fails, for example) needs a 10 s press of the power button; the next power-on is FEL again
# while FEL mode is on, so a known-good U-Boot can then be loaded. SERIAL picks the adb device.
set -uo pipefail
export MSYS_NO_PATHCONV=1
cd "$(dirname "$0")/.."
FEL=${FEL:-/c/Users/kurt/sdflash/tools/sunxi-fel.exe}
OUT=out/slot1
DEV=/dev/mmcblk0
step() { echo "== $(date +%H:%M:%S) $*"; }

serial() {
  if [ -n "${SERIAL:-}" ]; then
    [ "$(adb -s "$SERIAL" get-state 2>/dev/null)" = device ] && echo "$SERIAL"
    return
  fi
  adb devices | awk '$2 == "device" && $1 !~ /tls|emulator/ {print $1}' | while read -r s; do
    adb -s "$s" shell cat /etc/hostname 2>/dev/null | tr -d '\r' | grep -qE '^(microdeck-|rg40xx$)' && { echo "$s"; break; }
  done
}
on_dev() { local s; s=$(serial); [ -n "$s" ] || { echo "MicroDeck is not on adb" >&2; return 1; }; adb -s "$s" shell "$1"; }
pull() { local s; s=$(serial); [ -n "$s" ] || { echo "MicroDeck is not on adb" >&2; return 1; }; adb -s "$s" exec-out "$1"; }
in_fel() { "$FEL" ver 2>/dev/null | grep -q AWUSBFEX; }
# the eGON.BT0 magic at offset 4 of the boot header, 8 KiB into the card; FEL mode keeps it as eGON.FEL
magic() { pull "dd if=$DEV bs=1 skip=8196 count=8 2>/dev/null"; }

case "${1:-status}" in
  status)
    s=$(serial)
    echo "adb: ${s:-no MicroDeck}"
    in_fel && echo "FEL: device waiting in FEL" || echo "FEL: not in FEL"
    [ -n "$s" ] && echo "card boot header: $(magic | tr -dc 'A-Za-z0-9.') (eGON.BT0 boots by itself, eGON.FEL is FEL mode)"
    ;;
  backup)
    mkdir -p $OUT
    f=$OUT/card-uboot-$(date +%Y%m%d-%H%M%S).bin
    pull "dd if=$DEV bs=1K skip=8 count=1016 2>/dev/null" > "$f"
    [ "$(head -c 12 "$f" | tail -c 8)" = eGON.BT0 ] || [ "$(head -c 12 "$f" | tail -c 8)" = eGON.FEL ] || { echo "no boot header in $f"; exit 1; }
    # saved as it boots, whatever mode the card is in
    printf 'eGON.BT0' | dd of="$f" bs=1 seek=4 conv=notrunc status=none
    step "saved $f"
    ;;
  fel-mode)
    case "${2:-}" in
      on)  [ "$(magic)" = eGON.FEL ] && { step "FEL mode is already on"; exit 0; }
           [ "$(magic)" = eGON.BT0 ] || { echo "unexpected boot header '$(magic)'"; exit 1; }
           on_dev "printf eGON.FEL | dd of=$DEV bs=1 seek=8196 conv=notrunc,fsync 2>/dev/null; sync" ;;
      off) [ "$(magic)" = eGON.BT0 ] && { step "FEL mode is already off"; exit 0; }
           [ "$(magic)" = eGON.FEL ] || { echo "unexpected boot header '$(magic)'"; exit 1; }
           on_dev "printf eGON.BT0 | dd of=$DEV bs=1 seek=8196 conv=notrunc,fsync 2>/dev/null; sync" ;;
      *) echo "usage: tools/slot1.sh fel-mode on|off"; exit 2 ;;
    esac
    step "card boot header: $(magic)"
    ;;
  reboot)
    on_dev "sync; systemctl reboot" >/dev/null 2>&1
    step "rebooting"
    ;;
  boot)
    ub=${2:-$(ls -t $OUT/card-uboot-*.bin 2>/dev/null | head -1)}
    [ -f "$ub" ] || { echo "no U-Boot to load (run tools/slot1.sh backup first)"; exit 1; }
    step "waiting for FEL"
    for i in $(seq 1 60); do in_fel && break; sleep 2; done
    in_fel || { step "the device did not appear in FEL"; exit 1; }
    step "loading $ub into RAM"
    "$FEL" -p uboot "$ub" || { step "sunxi-fel failed"; exit 1; }
    step "waiting for MicroDeck on adb"
    for i in $(seq 1 60); do
      s=$(serial); [ -n "$s" ] && { step "up on adb $s, uptime $(on_dev 'cut -d" " -f1 /proc/uptime' | tr -d '\r') s"; exit 0; }
      sleep 3
    done
    step "MicroDeck did not come up within 3 minutes"; exit 3
    ;;
  write-uboot)
    ub=${2:?usage: tools/slot1.sh write-uboot <u-boot.bin>}
    [ "$(head -c 12 "$ub" | tail -c 8)" = eGON.BT0 ] || { echo "$ub has no boot header"; exit 1; }
    [ "$(stat -c %s "$ub")" -le $((1016 * 1024)) ] || { echo "$ub does not fit below 1 MiB"; exit 1; }
    mode=$(magic)
    s=$(serial)
    adb -s "$s" push "$ub" /tmp/slot1-uboot.bin >/dev/null || exit 1
    on_dev "dd if=/tmp/slot1-uboot.bin of=$DEV bs=1K seek=8 conv=notrunc,fsync 2>/dev/null; sync"
    [ "$mode" = eGON.FEL ] && on_dev "printf eGON.FEL | dd of=$DEV bs=1 seek=8196 conv=notrunc,fsync 2>/dev/null; sync"
    n=$(stat -c %s "$ub")
    mkdir -p $OUT
    pull "dd if=$DEV bs=1K skip=8 count=1016 2>/dev/null" | head -c "$n" > $OUT/readback.bin
    printf 'eGON.BT0' | dd of=$OUT/readback.bin bs=1 seek=4 conv=notrunc status=none
    cmp -s $OUT/readback.bin "$ub" || { step "read-back differs"; exit 1; }
    step "wrote $ub to the card (boot header $(magic))"
    ;;
  install)
    # Stages an image's boot and root partitions where mdeck-update puts a download (layout contract: tools/build-image.sh); the card's
    # initramfs writes them at the next boot and keeps /home. Unlike the updater it takes any build, dev ones included.
    img=${2:?usage: tools/slot1.sh install <microdeck-*.img[.xz]>}
    [ -f "$img" ] || { echo "no $img"; exit 1; }
    mkdir -p $OUT/stage && rm -f $OUT/stage/*
    step "splitting $img"
    { case $img in *.xz) xz -dc "$img" ;; *) cat "$img" ;; esac; } | {
      dd of=/dev/null bs=1M count=16 iflag=fullblock status=none
      dd of=$OUT/stage/boot.img bs=1M count=256 iflag=fullblock status=none
      dd of=$OUT/stage/root.img bs=1M iflag=fullblock status=none
    }
    [ "$(stat -c %s $OUT/stage/root.img)" = 3221225472 ] || { echo "unexpected image layout"; exit 1; }
    s=$(serial); [ -n "$s" ] || { echo "MicroDeck is not on adb"; exit 1; }
    u=/home/.mdeck/update
    on_dev "rm -rf $u/root.img $u/root.chunks $u/boot $u/boot.img $u/pending $u/tries; mkdir -p $u"
    step "pushing the root (3 GiB)"
    adb -s "$s" push $OUT/stage/root.img $u/root.img >/dev/null || exit 1
    adb -s "$s" push $OUT/stage/boot.img $u/boot.img >/dev/null || exit 1
    on_dev "set -e; cd $u; /usr/local/sbin/mdeck-used-chunks root.img > root.chunks 2>/dev/null || rm -f root.chunks
      mkdir -p boot /run/slot1-boot; mount -o loop,ro boot.img /run/slot1-boot; cp -a /run/slot1-boot/. boot/; umount /run/slot1-boot; rm boot.img
      [ -f boot/KERNEL ] && [ -f boot/initrd.cpio.gz ]; echo dev-$(date +%Y%m%d-%H%M) > pending.tmp; sync; mv pending.tmp pending; sync"
    rm -f $OUT/stage/*
    step "staged $(on_dev "cat $u/pending" | tr -d '\r'); it installs at the next boot (tools/slot1.sh reboot)"
    ;;
  *) sed -n '2,15p' "$0"; exit 2 ;;
esac
