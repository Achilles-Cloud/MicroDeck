#!/bin/bash
# The modules MicroDeck's virtual Steam Deck controller needs that ROCKNIX's RK3566 kernel leaves out (USB/IP virtual host for
# InputPlumber's Steam Deck target, hid-steam), built from the same source, patches and configuration as that kernel. It has no module
# versioning or signing, so these load into it as they are.
#   kernel/build-rk3566-modules.sh     needs cache/rk3566/rocknix-rk3566.config (the kernel's embedded config); writes out/rk3566-modules/
# Runs inside Linux with an arm64 cross compiler (CROSS_COMPILE=aarch64-linux-gnu-) or natively on arm64.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$(pwd)
KVER=7.2.11
ROCKNIX_COMMIT=cefc14339a4ae18c02bb69888f27835e50664b60   # tag 20261101, the release the RK3566 kernel comes from
WORK=${KERNEL_WORK:-$ROOT/out/rk3566-kernel-work}
OUT=$ROOT/out/rk3566-modules
CONFIG=$ROOT/cache/rk3566/rocknix-rk3566.config
MAKE_ARGS=(ARCH=arm64)
[ -z "${CROSS_COMPILE:-}" ] || MAKE_ARGS+=(CROSS_COMPILE="$CROSS_COMPILE")
step() { echo "== $(date +%H:%M:%S) $*"; }
[ -f "$CONFIG" ] || { echo "no $CONFIG"; exit 1; }
mkdir -p "$WORK" "$OUT"

step "kernel source $KVER"
[ -f "$WORK/linux-$KVER.tar.xz" ] || curl -fL -o "$WORK/linux-$KVER.tar.xz" "https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-$KVER.tar.xz"
rm -rf "$WORK/linux" && mkdir "$WORK/linux" && tar -xf "$WORK/linux-$KVER.tar.xz" -C "$WORK/linux" --strip-components=1

step "ROCKNIX patches at $ROCKNIX_COMMIT"
[ -d "$WORK/rocknix/.git" ] || git clone -q --filter=blob:none --no-checkout https://github.com/ROCKNIX/distribution "$WORK/rocknix"
git -C "$WORK/rocknix" sparse-checkout set --no-cone /projects/ROCKNIX/packages/linux/patches /projects/ROCKNIX/devices/RK3566/patches/linux
git -C "$WORK/rocknix" checkout -q "$ROCKNIX_COMMIT"
RK=$WORK/rocknix/projects/ROCKNIX
for dir in "$RK/packages/linux/patches/mainline" "$RK/packages/linux/patches/default" "$RK/packages/linux/patches/$KVER" \
           "$RK/packages/linux/patches/${KVER%.*}" "$RK/devices/RK3566/patches/linux"; do
  [ -d "$dir" ] || continue
  for p in $(ls "$dir"/*.patch 2>/dev/null | sort); do
    sed -e 's#@TARGET_CPU@#cortex-a55#g' -e 's#@DEVICE@#RK3566#g' "$p" > /tmp/p.patch
    # backports that $KVER already carries
    git -C "$WORK/linux" apply -p1 -R --check /tmp/p.patch 2>/dev/null && { echo "already in $KVER: $(basename "$p")"; continue; }
    git -C "$WORK/linux" apply -p1 /tmp/p.patch 2>/dev/null ||
      patch -d "$WORK/linux" -p1 -N --no-backup-if-mismatch -s -r - < /tmp/p.patch >/dev/null ||
      echo "did not apply: $(basename "$p")"
  done
done

step "configuration: the running kernel's, plus the modules"
cd "$WORK/linux"
cp "$CONFIG" .config
scripts/config -m CONFIG_USBIP_CORE -m CONFIG_USBIP_VHCI_HCD -m CONFIG_HID_STEAM
make "${MAKE_ARGS[@]}" olddefconfig </dev/null >/dev/null
for opt in USBIP_CORE USBIP_VHCI_HCD HID_STEAM; do grep -qE "^CONFIG_$opt=m" .config || { echo "CONFIG_$opt did not stick"; exit 1; }; done
# the other options must be what the running kernel has, or the modules may not fit it
diff <(grep -E '^CONFIG_' "$CONFIG" | grep -vE 'USBIP|HID_STEAM' | sort) <(grep -E '^CONFIG_' .config | grep -vE 'USBIP|HID_STEAM' | sort) \
  && echo "configuration otherwise identical"
[ "$(make -s "${MAKE_ARGS[@]}" kernelrelease)" = "$KVER" ] || { echo "release is $(make -s "${MAKE_ARGS[@]}" kernelrelease), not $KVER"; exit 1; }

step "build"
make "${MAKE_ARGS[@]}" -j"$(nproc)" modules_prepare >/dev/null
# no Module.symvers without a full build; without MODVERSIONS the kernel resolves the symbols by name at load
export KBUILD_MODPOST_WARN=1
make "${MAKE_ARGS[@]}" -j"$(nproc)" M=drivers/usb/usbip modules 2>&1 | grep -v 'undefined!$'
make "${MAKE_ARGS[@]}" -j"$(nproc)" M=drivers/hid modules 2>&1 | grep -v 'undefined!$'
rm -rf "$OUT" && mkdir -p "$OUT/usbip" "$OUT/hid"
cp drivers/usb/usbip/usbip-core.ko drivers/usb/usbip/vhci-hcd.ko "$OUT/usbip/"
cp drivers/hid/hid-steam.ko "$OUT/hid/"
modinfo "$OUT"/*/*.ko | grep -E '^(filename|vermagic)'
step "done: $OUT"
