# MicroDeck on Arch Linux ARM

Design for moving MicroDeck's root filesystem from Debian trixie to Arch Linux ARM (aarch64), as close to SteamOS as the hardware allows,
with every package pinned per release. Status: design, 2026-12-01.

## Why

SteamOS is Arch-based, and most of the 2026-12-01 gamescope work was building, on Debian, what Arch Linux ARM ships as packages at the
same versions:

| MicroDeck needs | Arch Linux ARM aarch64 (2026-12-01) | Debian trixie today |
| --- | --- | --- |
| gamescope 3.17.0 | `extra/gamescope 3.17.0` | built in CI with libdrm, wayland, xkbcommon, pixman and Vulkan-Headers from source or backports |
| PanVK and Mesa 26.3 | `extra/mesa`, `extra/vulkan-panfrost` 26.3.1 | Mesa 26.1 from backports; PanVK 26.3.1 cross-built into the GPU Direct3D pack |
| InputPlumber 0.85.0 | `extra/inputplumber` 0.85.0 | built in CI |
| libdrm, wayland, Xwayland | 2.4.134, 1.26.0, 24.1.15 | bundled by hand in `/opt/gamescope` |
| mangoapp | AUR (`mangohud`) | Debian's mangohud lacks it; built in CI |

Of the about 70 programs and services the Debian image installs by name (checked against the Arch Linux ARM repository databases; the
libraries come with them as dependencies), every one maps to an Arch Linux ARM package except `adbd` (the device side of adb, used
for USB debugging) and `gtk2` (AUR, only if Steam needs it). FEX comes from Valve's Steam tool (app 3127680) through
`mdeck-fex`, and box64 is not used, so neither depends on the distribution.

DuoDeck (Producdevity) already runs gamescope, PanVK and InputPlumber on Arch Linux ARM on a Bifrost v7 handheld, with the same kind of
patches.

## Valve's own SteamOS for ARM

- Valve's package mirror (`holo-packages.steamos.cloud/archlinux-mirror/`) is x86_64 only. It pins by publishing a frozen snapshot of
  every repository per SteamOS release (`core-3.10`, `extra-3.10`, `holo-3.10`, `jupiter-3.10`) beside rolling `main`, `staging` and
  `rel` channels. MicroDeck copies that model. `sources/` there has Valve's PKGBUILD sources for `holo` (the session side:
  gamescope-session, the steamos-* scripts) and `jupiter`: the reference for our session.
- SteamOS for ARM (the Steam Frame, codename deckard) ships only as images: RAUC bundles at
  `https://steamdeck-images.steamos.cloud/vr/<build>/deckard-<build>-<version>.raucb` (a 2.2 MB index) with the rootfs in a casync
  chunk store (`<...>.castr/`). Build 20261130.6161955, version 0.6.0, manifest `release=holo variant=vr arch=aarch64`.
  Zaviya (hashtagbasit/SteamOS-ARM-Handhelds) builds its Snapdragon images from that rootfs with its own kernel and Mesa.
- Open: the ARM rootfs's package list and CPU baseline. The H700's Cortex-A53 is ARMv8.0 without LSE atomics (Valve's arm64 Steam
  client already needs MicroDeck's LSE emulation). If Valve builds its ARM packages for ARMv8.2 or newer they cannot run here, and only
  their packaging and configuration carry over; Arch Linux ARM builds for plain ARMv8.0.

## Pinning

MicroDeck updates whole images, never with `pacman -Syu` on a handheld, so a release is a frozen package set:

1. A `snapshot` job resolves the image's package list against Arch Linux ARM (`pacman -Sp` in an aarch64 container), downloads exactly
   those package files and builds a repository database from them. It is published as a release asset (`alarm-<date>`), the way Valve
   publishes `core-3.10`.
2. MicroDeck's own packages (below) go into a `microdeck` repository built in CI and published the same way.
3. The image build uses only those two repositories (`pacman.conf` pointing at the release assets), so a rebuild of a tag gives the
   same files. Moving to newer packages is a deliberate new snapshot, tested like any other change.

## MicroDeck's packages (PKGBUILDs in `pkgbuild/`)

| Package | From | Ours |
| --- | --- | --- |
| `gamescope` | Arch Linux ARM's PKGBUILD | patches `rootfs/patches/gamescope/0001-0008` |
| `inputplumber` | Arch Linux ARM's PKGBUILD | patches `rootfs/patches/inputplumber/0003-0007`, virtual-usb-rs 0005/0006 |
| `mesa` / `vulkan-panfrost` | Arch Linux ARM's PKGBUILD | the Panfrost BO-cache patch (`tools/mesa/patches/bo-cache-26.1`, ported to 26.3) |
| `mangohud` | AUR | built with `mangoapp` |
| `adbd` | to decide: built from AOSP sources or taken from another aarch64 distribution | |
| `mdeck-gpu-d3d` | `tools/gpu-d3d` | DXVK-Sarek only: PanVK now comes with the system Mesa |

The kernel stays our own build (`kernel/build.sh`), as today.

## Image build

- `rootfs/Dockerfile` starts from Arch Linux ARM's aarch64 rootfs tarball (imported as a container image) instead of `debian:trixie`,
  installs the mapped package list from the pinned repositories, and keeps the same layer structure, so `tools/build-rootfs.sh`'s base
  caching still works.
- `rootfs/Dockerfile.image` stays: the overlay, the C helpers, the service wiring. The `COPY` of CI-built Mesa debs, gamescope and
  mangoapp goes away (packages now).

## Debian-specific pieces to port

- `apt-get` in `overlay/usr/local/bin/steam-session-prep` (fetches `libxcb-keysyms` on old images: dropped).
- Service names: `ssh.service` is `sshd.service` on Arch; `adbd.service` comes with our package.
- Groups: Debian's `netdev` does not exist on Arch (NetworkManager uses polkit); `render`, `video`, `input`, `audio` exist.
- `locale-gen`, the `steam` user's creation, sudoers, `systemd-zram-generator` (`zram-generator` on Arch), `cloud-guest-utils`
  (`growpart`).
- The gamescope session's paths: `/usr/bin/gamescope` instead of `/opt/gamescope/bin`, PanVK's ICD from the system Mesa.

## Session

`steam-session-gamescope` already follows ChimeraOS `gamescope-session-plus` and its Steam session (two Xwayland servers,
`MANGOHUD_CONFIGFILE` and mangoapp, the SteamOS environment). On Arch it compares directly with Valve's `holo` sources and the AUR
`gamescope-session-git` packages, and can take their scripts where they fit a 640x480, 1 GB handheld.

## Switching

On its own branch until parity on the RG40XX-H: `tools/smoke.sh`, `mdeck-gametest 8400` and `219150`, `tools/sessbench.sh` against
the Debian image, Quick Access over a game (`tools/drmgrab.c`), the preflight menu, sleep, Wi-Fi, updates. Then a release that
installs it through the normal updater.
