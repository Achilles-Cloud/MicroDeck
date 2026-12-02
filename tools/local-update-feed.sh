#!/bin/bash
# Serves an image to a handheld's updater from this PC, through `adb reverse` (no firewall rule needed).
#   tools/local-update-feed.sh prepare <microdeck-h700-ddr4.img.xz> [tag]   writes out/feed/ (image, .sha256, latest.json)
#   tools/local-update-feed.sh device                                   points the device's updater at it (adb, DEV_SERIAL)
#   tools/local-update-feed.sh undo                                     removes that override from the device
# Then on the PC: (cd out/feed && python -m http.server 8099), and on the device: mdeck-update apply && reboot.
# The device must report a vX.Y release for the updater to compare versions: `device` sets /etc/mdeck-release to v0.0.1.
set -euo pipefail
export MSYS_NO_PATHCONV=1
cd "$(dirname "$0")/.."
S=${DEV_SERIAL:-$(adb devices | awk '$2 == "device" && $1 !~ /tls|emulator/ {print $1}' | head -1)}
case "${1:-}" in
  prepare)
    img=${2:?image}; tag=${3:-v99.0.0-local}
    rm -rf out/feed && mkdir -p out/feed
    cp "$img" out/feed/microdeck-h700-ddr4.img.xz
    (cd out/feed && sha256sum microdeck-h700-ddr4.img.xz > microdeck-h700-ddr4.img.xz.sha256)
    cat > out/feed/latest.json <<EOF
{"tag_name": "$tag", "body": "local test build",
 "assets": [{"name": "microdeck-h700-ddr4.img.xz", "browser_download_url": "http://127.0.0.1:8099/microdeck-h700-ddr4.img.xz"},
            {"name": "microdeck-h700-ddr4.img.xz.sha256", "browser_download_url": "http://127.0.0.1:8099/microdeck-h700-ddr4.img.xz.sha256"}]}
EOF
    ls -la out/feed ;;
  device)
    adb -s "$S" reverse tcp:8099 tcp:8099
    adb -s "$S" shell 'cp -n /etc/mdeck-release /etc/mdeck-release.before-local 2>/dev/null; echo v0.0.1 > /etc/mdeck-release; echo MDECK_UPDATE_API=http://127.0.0.1:8099/latest.json > /etc/mdeck-update.env; cat /etc/mdeck-update.env' ;;
  undo)
    adb -s "$S" shell 'rm -f /etc/mdeck-update.env'
    adb -s "$S" reverse --remove tcp:8099 || true ;;
  *) echo "usage: $0 prepare IMAGE [tag] | device | undo"; exit 2 ;;
esac
