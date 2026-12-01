#!/bin/bash
# Packs the GPU Direct3D pack (PanVK + DXVK-Sarek builds) for a GitHub release asset and prints the SHA256 for overlay/usr/local/share/mdeck/gpu-d3d.conf.
# Inputs: out/mesa/mesa-<ver>-arm64.tar.xz (tools/mesa/build.sh) and out/dxvk/dist-sarek/{x32,x64} (NAME=sarek tools/dxvk/build.sh). Output: out/gpu-d3d/mdeck-gpu-d3d-<version>.tar.xz
#   tools/gpu-d3d/pack.sh [version] [mesa-version]
set -euo pipefail
cd "$(dirname "$0")/../.."
version=${1:-1}
mesa=${2:-26.3.1}
work=out/gpu-d3d/gpu-d3d
rm -rf out/gpu-d3d
mkdir -p "$work/panvk" "$work/sarek"
tar -xJf "out/mesa/mesa-$mesa-arm64.tar.xz" -C out/gpu-d3d --wildcards '*/lib/libvulkan_panfrost.so'
mv "$(find out/gpu-d3d -name libvulkan_panfrost.so | head -1)" "$work/panvk/"
rm -rf out/gpu-d3d/opt
cat >"$work/panvk/icd.json.in" <<EOF
{
    "ICD": {
        "api_version": "1.4.363",
        "library_arch": "64",
        "library_path": "@DIR@/panvk/libvulkan_panfrost.so"
    },
    "file_format_version": "1.0.1"
}
EOF
for arch in x32 x64 arm64ec; do
  [ -d "out/dxvk/dist-sarek/$arch" ] || { echo "missing out/dxvk/dist-sarek/$arch"; exit 1; }
  mkdir -p "$work/sarek/$arch"
  cp out/dxvk/dist-sarek/$arch/*.dll "$work/sarek/$arch/"
done
cat >"$work/README.txt" <<EOF
MicroDeck GPU Direct3D pack $version
 panvk/libvulkan_panfrost.so  Mesa $mesa (MIT), PanVK for the Mali-G31, cross-built by tools/mesa/build.sh
 sarek/{x32,x64,arm64ec}      DXVK-Sarek v1.14.1 (zlib licence), github.com/pythonlover02/DXVK-Sarek commit 0c0e8f6f, built by tools/dxvk
                              with tools/dxvk/sarek-patches (no geometry shader in meta passes, from Producdevity's DuoDeck, github.com/Producdevity/duodeck); arm64ec with llvm-mingw 20261117
EOF
tar -C out/gpu-d3d -cJf "out/gpu-d3d/mdeck-gpu-d3d-$version.tar.xz" gpu-d3d
ls -l "out/gpu-d3d/mdeck-gpu-d3d-$version.tar.xz"
sha256sum "out/gpu-d3d/mdeck-gpu-d3d-$version.tar.xz"
