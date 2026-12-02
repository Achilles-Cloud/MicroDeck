#!/bin/bash
# Downloads the pinned ROCKNIX RK3566 image (boot loader, kernel, device trees, modules and firmware of the RK3566 image) into
# cache/rk3566/rocknix-rk3566.img and extracts its kernel's embedded configuration to cache/rk3566/rocknix-rk3566.config
# (kernel/build-rk3566-modules.sh builds against it). A new release means new values here and in that script's KVER and ROCKNIX_COMMIT.
#   tools/fetch-rocknix-rk3566.sh
set -euo pipefail
cd "$(dirname "$0")/.."
REL=20261101
name=ROCKNIX-RK3566.aarch64-$REL-Generic.img.gz
SHA256=b573c9656d85bca5fa1aba038aac6cfabd92345d28a55cd74725cc98c618c775
mkdir -p cache/rk3566
if [ ! -f cache/rk3566/rocknix-rk3566.img ]; then
  echo "$SHA256  cache/rk3566/$name" | sha256sum -c --quiet 2>/dev/null ||
    curl -fL --retry 5 -o "cache/rk3566/$name" "https://github.com/ROCKNIX/distribution/releases/download/$REL/$name"
  echo "$SHA256  cache/rk3566/$name" | sha256sum -c -
  gzip -dc "cache/rk3566/$name" > cache/rk3566/rocknix-rk3566.img.part && mv cache/rk3566/rocknix-rk3566.img.part cache/rk3566/rocknix-rk3566.img
  rm "cache/rk3566/$name"
fi
MSYS_NO_PATHCONV=1 docker run --rm -v "$(pwd -W 2>/dev/null || pwd)/cache/rk3566:/w" -w /w python:3.12-slim bash -c '
  set -e; apt-get update -qq >/dev/null; apt-get install -y -qq mtools >/dev/null 2>&1
  dd if=rocknix-rk3566.img of=/tmp/p1 bs=1M skip=16 count=64 status=none
  mcopy -n -i /tmp/p1 ::/KERNEL /tmp/KERNEL
  python3 -I -c "
import gzip
d = open(\"/tmp/KERNEL\", \"rb\").read()
i = d.find(b\"IKCFG_ST\")
assert i >= 0, \"the kernel has no embedded configuration\"
open(\"rocknix-rk3566.config\", \"w\").write(gzip.decompress(d[i + 8:d.find(b\"IKCFG_ED\", i)]).decode())
"
  grep -m1 "^# Linux/arm64" rocknix-rk3566.config'
