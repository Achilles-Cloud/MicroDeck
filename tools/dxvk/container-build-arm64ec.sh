#!/bin/bash
# DXVK-Sarek for Proton's aarch64-windows slot, built with llvm-mingw's ARM64EC target. A 64-bit game runs as an ARM64EC process: it loads
# ARM64EC (or ARM64X) DLLs natively, where a plain ARM64 build fails with c000007b and the x86_64 build runs under FEX.
# Runs in the amd64 container started by tools/dxvk/build.sh (NAME=sarek); /w is out/dxvk, /t is tools/dxvk.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq meson ninja-build glslang-tools git python3 xz-utils >/dev/null
LLVM_MINGW=20261117
tc=/w/llvm-mingw-$LLVM_MINGW-ucrt-ubuntu-22.04-x86_64.tar.xz
# sha256 from the release asset digest on github.com/mstorsjo/llvm-mingw
echo "e7a15a49a2ea95e9f3d8a9d0cfabe5052a4b10fb4777cc54de5a8c27b64bb701  $tc" | sha256sum -c --quiet
mkdir -p /opt/tc && tar -C /opt/tc --strip-components=1 -xf "$tc"
export PATH=/opt/tc/bin:$PATH
cat > /tmp/cross-arm64ec.txt <<'EOF'
[binaries]
c = 'arm64ec-w64-mingw32-clang'
cpp = 'arm64ec-w64-mingw32-clang++'
ar = 'llvm-ar'
strip = 'llvm-strip'
windres = 'arm64ec-w64-mingw32-windres'

[properties]
needs_exe_wrapper = true

[host_machine]
system = 'windows'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'

[built-in options]
cpp_args = ['-include', 'algorithm']
EOF
NAME=${NAME:-sarek}
b=/w/b-$NAME-arm64ec
rm -rf "$b" /w/dist-$NAME/arm64ec
meson setup --cross-file /tmp/cross-arm64ec.txt --buildtype release -Dstrip=true -Dbuild_id=false "$b" /w/$NAME
ninja -C "$b"
mkdir -p /w/dist-$NAME/arm64ec
find "$b/src" -name '*.dll' -exec cp {} /w/dist-$NAME/arm64ec/ \;
ls -l /w/dist-$NAME/arm64ec
