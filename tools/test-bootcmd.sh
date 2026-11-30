#!/bin/bash
# Runs the card U-Boot's boot command (uboot/card.config, DDR4 and DDR3 forms) in U-Boot's sandbox against FAT images laid out like
# the MICRODECK partition, one per model.txt case, and checks which extlinux file each one boots. Needs Docker.
#   tools/test-bootcmd.sh
set -euo pipefail
cd "$(dirname "$0")/.."
if [ ! -f /.dockerenv ]; then
  exec env MSYS_NO_PATHCONV=1 docker run --rm --platform linux/amd64 -v "$(pwd -W 2>/dev/null || pwd):/w" -v microdeck-uboot-sandbox:/src -w /w \
    debian:trixie bash -c 'export DEBIAN_FRONTEND=noninteractive; apt-get update -qq >/dev/null
      apt-get install -y -qq make gcc bison flex bc python3 python3-pyelftools python3-setuptools libssl-dev libgnutls28-dev uuid-dev \
        swig python3-dev efitools device-tree-compiler curl dosfstools mtools fdisk >/dev/null 2>&1; bash tools/test-bootcmd.sh'
fi

ub=/src/u-boot-2026.01
if [ ! -x $ub/u-boot ]; then
  echo "== building the sandbox"
  rm -rf $ub && curl -fsSL https://github.com/u-boot/u-boot/archive/v2026.01.tar.gz | tar xz -C /src
  make -s -C $ub sandbox_defconfig
  make -s -C $ub -j"$(nproc)" NO_SDL=1 >/dev/null
fi

cmd=$(sed -n 's/^CONFIG_BOOTCOMMAND="\(.*\)"$/\1/p' uboot/card.config)
[ -n "$cmd" ] || { echo "no CONFIG_BOOTCOMMAND in uboot/card.config"; exit 1; }
# the sandbox's block device stands in for the SD card; ums cannot run here
cmd=${cmd//mmc 0:1/host 0:1}
cmd=${cmd//ums 0 mmc 0/echo UMS}
models=$(sed -n 's/^#  //p' uboot/model.txt | xargs)
[ -n "$models" ] || { echo "no model list in uboot/model.txt"; exit 1; }

t=$(mktemp -d)
card() {  # card NAME MODEL_TXT_CONTENT|- [crlf]  (- leaves model.txt out)
  local img=$t/$1.img d=$t/$1
  mkdir -p $d/extlinux/ddr3
  for m in $models; do
    printf 'DEFAULT l\nLABEL l\n  LINUX /k-%s\n' "$m" > $d/extlinux/$m.conf
    printf 'DEFAULT l\nLABEL l\n  LINUX /k3-%s\n' "$m" > $d/extlinux/ddr3/$m.conf
  done
  printf 'DEFAULT l\nLABEL l\n  LINUX /k-fallback\n' > $d/extlinux/extlinux.conf
  printf 'DEFAULT l\nLABEL l\n  LINUX /k3-fallback\n' > $d/extlinux/ddr3/extlinux.conf
  [ "$2" = - ] || printf '%b' "$2" > $d/model.txt
  [ "${3:-}" != crlf ] || sed -i 's/$/\r/' $d/model.txt
  rm -f $img $img.p1 && truncate -s 64M $img.p1 && mkfs.vfat -F 32 -n MICRODECK $img.p1 >/dev/null && mcopy -s -i $img.p1 $d/* ::/
  truncate -s 65M $img && echo "start=1MiB, type=c" | sfdisk -q $img && dd if=$img.p1 of=$img bs=1M seek=1 conv=notrunc status=none
}
fail=0
check() {  # check NAME DDR WANT
  local c=$cmd out got
  [ "$2" = ddr3 ] && c=${c//\/extlinux\//\/extlinux\/ddr3\/}
  out=$(cd $t && timeout 60 $ub/u-boot -T -c "setenv scriptaddr 0x1000000; setenv kernel_addr_r 0x2000000; setenv ramdisk_addr_r 0x4000000; setenv fdt_addr_r 0x3000000; host bind 0 $t/$1.img; $c" 2>&1) || true
  got=$(grep -o 'Retrieving file: /k[^ ]*' <<<"$out" | head -1 | sed 's|.*/||' | tr -d '\r' || true)
  if [ "$got" = "$3" ] && ! grep -qx PWNED <<<"$out"; then echo "ok   $1 ($2): $got"
  else echo "FAIL $1 ($2): booted '${got:-nothing}', want $3"; echo "$out" | tail -20; fail=1; fi
}

shipped=$(cat uboot/model.txt)
card missing -
card shipped "$shipped\n"
card shipped-rg28xx "${shipped/model=rg40xx-h/model=rg28xx}\n"
card crlf-rg35xx-sp "${shipped/model=rg40xx-h/model=rg35xx-sp}\n" crlf
card no-newline "model=rgcubexx"
card unknown "model=rg99xx\n"
card no-model-line "foo=bar\n"
card empty ""
card hostile-semicolon "model=rg28xx; echo PWNED\n"
card hostile-subst 'model=rg28xx$(echo PWNED)\n'
card hostile-path "model=../extlinux/rg28xx\n"
card two-lines "model=rg28xx\nmodel=rg34xx\n"
card leading-space " model=rg28xx\n"

check missing ddr4 k-rg40xx-h
check shipped ddr4 k-rg40xx-h
check shipped-rg28xx ddr4 k-rg28xx
check crlf-rg35xx-sp ddr4 k-rg35xx-sp
check no-newline ddr4 k-rgcubexx
check unknown ddr4 k-fallback
check no-model-line ddr4 k-rg40xx-h
check empty ddr4 k-rg40xx-h
check hostile-semicolon ddr4 k-fallback
check hostile-subst ddr4 k-fallback
check hostile-path ddr4 k-rg28xx
# env import keeps the first assignment and skips leading blanks; the update install (debug/initramfs/init) reads model.txt the same way
check two-lines ddr4 k-rg28xx
check leading-space ddr4 k-rg28xx
check missing ddr3 k3-rg40xx-h
check shipped-rg28xx ddr3 k3-rg28xx
check crlf-rg35xx-sp ddr3 k3-rg35xx-sp
check unknown ddr3 k3-fallback
rm -rf $t
[ "$fail" = 0 ] && echo "test-bootcmd: ok"
exit "$fail"
