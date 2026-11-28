#!/bin/bash
# Cross-builds the headless Vulkan render test for arm64. Output: out/vktest/{vktest,tri.vert.spv,tri.frag.spv}
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p out/vktest
MSYS_NO_PATHCONV=1 docker run --rm -v "$(cygpath -w "$PWD"):/r" debian:trixie bash -c "
set -e; export DEBIAN_FRONTEND=noninteractive; dpkg --add-architecture arm64; apt-get update -qq
apt-get install -y -qq gcc-aarch64-linux-gnu libvulkan-dev:arm64 glslang-tools >/dev/null
cd /r/tools/vktest
aarch64-linux-gnu-gcc -O1 -o /r/out/vktest/vktest vktest.c -lvulkan
glslangValidator -V tri.vert -o /r/out/vktest/tri.vert.spv >/dev/null
glslangValidator -V tri.frag -o /r/out/vktest/tri.frag.spv >/dev/null"
ls -l out/vktest
