#!/bin/bash
# Builds DXVK for the Mali-G31's PanVK with Docker. Output: out/dxvk/dist[-<name>]/{x32,x64}/*.dll
#   tools/dxvk/build.sh                 DXVK 2.7 (commit 4ea31ab) with panvk.patch: an experiment, it does not render on the G31 (docs/research/panvk-vulkan-dxvk.md)
#   NAME=sarek tools/dxvk/build.sh      DXVK-Sarek 1.14.1 (commit 0c0e8f6f) with tools/dxvk/sarek-patches, the build the GPU Direct3D pack ships:
#                                       x32/x64 (mingw gcc) and arm64ec (llvm-mingw, for Proton's aarch64-windows slot)
set -euo pipefail
cd "$(dirname "$0")/../.."
ROOT=$PWD
NAME=${NAME:-dxvk}
if [ "$NAME" = sarek ]; then
  REPO=https://github.com/pythonlover02/DXVK-Sarek.git
  COMMIT=${COMMIT:-0c0e8f6f62c7cb37dbf5d38413517efa00c08fef}
else
  REPO=https://github.com/doitsujin/dxvk.git
  COMMIT=${COMMIT:-4ea31ab2500c3f4}
fi
SRC=$ROOT/out/dxvk/$NAME
mkdir -p out/dxvk
[ -d "$SRC/.git" ] || git clone "$REPO" "$SRC"
git -C "$SRC" checkout -q -f "$COMMIT"
git -C "$SRC" submodule update --init --recursive -q
if [ "$NAME" = sarek ]; then
  for p in "$ROOT"/tools/dxvk/sarek-patches/*.patch; do git -C "$SRC" apply --ignore-whitespace "$p"; done
else
  git -C "$SRC" apply --ignore-whitespace "$ROOT/tools/dxvk/panvk.patch"
fi
path() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
run() { MSYS_NO_PATHCONV=1 docker run --rm --platform linux/amd64 -e NAME="$NAME" -v "$(path "$ROOT/out/dxvk"):/w" -v "$(path "$ROOT/tools/dxvk"):/t:ro" debian:trixie bash "/t/$1"; }
run container-build.sh
if [ "$NAME" = sarek ]; then
  tc=out/dxvk/llvm-mingw-20261117-ucrt-ubuntu-22.04-x86_64.tar.xz
  [ -f "$tc" ] || curl -fL -o "$tc" https://github.com/mstorsjo/llvm-mingw/releases/download/20261117/llvm-mingw-20261117-ucrt-ubuntu-22.04-x86_64.tar.xz
  run container-build-arm64ec.sh
fi
