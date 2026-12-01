#!/bin/bash
# Puts MicroDeck's own Arch packages (gamescope, inputplumber, mesa, mangohud, adbd) from CI into cache/alarm-pkgs, where
# tools/build-rootfs.sh reads them: the alarm-pkg-* artifacts of the newest successful build or alarm-packages run on this branch.
# Building them here would mean compiling Mesa under emulation.
#   tools/fetch-alarm-pkgs.sh [run-id]
set -euo pipefail
cd "$(dirname "$0")/.."
branch=$(git rev-parse --abbrev-ref HEAD)
run=${1:-}
if [ -z "$run" ]; then
  run=$( { gh run list -b "$branch" -w build -s success -L 1 --json databaseId,createdAt
           gh run list -b "$branch" -w alarm-packages -s success -L 1 --json databaseId,createdAt; } \
         | python -c 'import json,sys; r=[x for l in sys.stdin for x in json.loads(l)]; print(max(r, key=lambda x: x["createdAt"])["databaseId"] if r else "")')
fi
[ -n "$run" ] || { echo "no successful build or alarm-packages run on $branch"; exit 1; }
rm -rf cache/alarm-pkgs && mkdir -p cache/alarm-pkgs
gh run download "$run" -p 'alarm-pkg-*' -D cache/alarm-pkgs.dl
find cache/alarm-pkgs.dl -name 'alarm-pkg-*.tar' -exec tar -xf {} -C cache/alarm-pkgs \;
rm -rf cache/alarm-pkgs.dl
echo "run $run:"; ls cache/alarm-pkgs
