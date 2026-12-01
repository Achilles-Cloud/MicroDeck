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
- What the image holds (rootfs read with desync and `btrfs restore`, no mount; the pacman database is at `/usr/lib/holo/pacmandb`, the
  list is in `docs/ref/steamos-deckard-20261130-packages.txt`): 979 packages, `ID_LIKE=arch`, glibc 2.43, gcc-libs 15.2.1, systemd 257.7,
  Valve's gamescope 3.16.30, mangohud 0.8.4.r184 (mangoapp), wayland 1.24.0, libdrm 2.4.131, Xwayland 24.1.9, pipewire 1.6.8, KDE
  Plasma 6.6.2 with SDDM for desktop mode, `steamos-manager` 26.4.1, `scx-scheds`, a kernel `linux-72-deckard` 7.2.0, and the Steam
  client as a package (`deckard-steam-rel`). Its game mode is `deckard-steamvr-session` (the headset), not gamescope-session, and there
  is no InputPlumber. Mesa is Valve's own `deckard-mesa-*` 27.0.0-devel, in aarch64 Linux, aarch64 Android and x86_64 builds (the last
  for FEX's x86 guests, under `/usr/share/guestos/fex-mesa`); there is no FEX package.
- CPU baseline: `makepkg.conf` sets no `-march` (`-O2 -pipe -fno-plt -fexceptions`, FORTIFY 3, stack-clash protection, frame
  pointers), so most packages build for plain ARMv8.0 as Arch Linux ARM does. gamescope (12 LSE instructions, 12 LL/SC loops) and
  glibc (21 and 21) pair every LSE atomic with a fallback chosen at run time, which the H700's Cortex-A53 (ARMv8.0, no LSE) runs.
  `libgallium-27.0.0-devel.so` has 3799 LSE instructions and no LL/SC at all (Mesa built for ARMv8.1 or newer). LSE-Emu
  (`rootfs/src/lse_emu.c`, in `/etc/ld.so.preload`) would run it anyway: it traps each LSE site once and patches it into a branch to an
  LL/SC stub, as it does for Valve's ARMv8.2 Wine and FEX (1,897 sites). Its drivers are what rule it out: Vulkan is Turnip only
  (`libvulkan_freedreno.so`), GL is freedreno and zink, and `sun4i-drm_dri.so` is only the display-only entry that pairs a display with
  a render GPU, with no Mali behind it. Mesa stays Arch Linux ARM's (Panfrost, PanVK) with our patches; Valve's packaging, versions
  and session setup are the reference for everything else, and any LSE-built package of theirs is usable under LSE-Emu.
- Of MicroDeck's package list, everything outside desktop-mode apps is in Valve's image too, except `mesa`/`vulkan-panfrost` (Valve's
  own Mesa), `inputplumber`, `earlyoom`, `cloud-guest-utils`, `libiio`, `nss-mdns`, `xdotool`, `unclutter` and `xorg-xinit`.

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
