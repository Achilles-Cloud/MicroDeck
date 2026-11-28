#!/bin/bash
# Builds DXVK for the Mali-G31's PanVK with Docker. Output: out/dxvk/dist[-<name>]/{x32,x64}/*.dll
#   tools/dxvk/build.sh                 DXVK 2.7 (commit 4ea31ab) with panvk.patch: an experiment, it does not render on the G31 (docs/research/panvk-vulkan-dxvk.md)
#   NAME=sarek tools/dxvk/build.sh      DXVK-Sarek 1.14.1 (commit 0c0e8f6f), the build the GPU Direct3D pack ships (i386 and x86_64, mingw gcc)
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
[ "$NAME" = sarek ] || git -C "$SRC" apply --ignore-whitespace "$ROOT/tools/dxvk/panvk.patch"
path() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
run() { MSYS_NO_PATHCONV=1 docker run --rm -e NAME="$NAME" -v "$(path "$ROOT/out/dxvk"):/w" -v "$(path "$ROOT/tools/dxvk"):/t:ro" debian:trixie bash "/t/$1"; }
run container-build.sh
