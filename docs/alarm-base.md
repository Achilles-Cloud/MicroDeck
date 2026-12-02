# MicroDeck on Arch Linux ARM

Moving MicroDeck's root filesystem from Debian trixie to Arch Linux ARM (aarch64), as close to SteamOS as the hardware allows, with every
package pinned per release. Status: the base from 2026-12-02, tested on the RG40XX-H (below).

## Why

SteamOS is Arch-based, and most of the 2026-12-01 gamescope work was building, on Debian, what Arch Linux ARM ships as packages at the
same versions:

| MicroDeck needs | Arch Linux ARM aarch64 (2026-12-01) | Debian trixie today |
| --- | --- | --- |
| gamescope 3.17.0 | `extra/gamescope 3.17.0` | built in CI with libdrm, wayland, xkbcommon, pixman and Vulkan-Headers from source or backports |
| PanVK and Mesa 26.3 | `extra/mesa`, `extra/vulkan-panfrost` 26.3.1 | Mesa 26.1 from backports; PanVK 26.3.1 cross-built into the GPU Direct3D pack |
| InputPlumber 0.85.0 | `extra/inputplumber` 0.85.0 | built in CI |
| libdrm, wayland, Xwayland | 2.4.134, 1.26.0, 24.1.15 | bundled by hand in `/opt/gamescope` |
| mangoapp | Arch's `extra/mangohud` (x86_64 only) | Debian's mangohud lacks it; built in CI |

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

1. `rootfs/alarm/snapshot.sh` runs in Arch Linux ARM's aarch64 rootfs tarball (signature checked against the Arch Linux ARM Build
   System key), updates it, and downloads every package the image installs (`rootfs/alarm/packages.txt`) and everything our package
   builds need, with all dependencies (an empty local database makes pacman fetch even what is installed), into `/repo`, a pacman
   repository named `snapshot`. `.github/workflows/alarm-snapshot.yml` publishes that container as
   `ghcr.io/<owner>/microdeck-alarm-snapshot:<date>` when a push sets a new date in `rootfs/alarm/snapshot.env`, and never rebuilds a
   published date: the equivalent of Valve's `core-3.10`. A container image rather than release assets, because package file names
   carry the `:` of an epoch.
2. MicroDeck's own packages are built inside that snapshot (`rootfs/alarm/makepkg.sh`, `.github/workflows/alarm-packages.yml`).
3. The image build (`rootfs/Dockerfile`) uses only `[microdeck]` (our packages, listed first so they win) and `[snapshot]`
   (`rootfs/alarm/pacman-snapshot.conf`), installing a fresh root with `pacman -r`, so nothing of the tarball (its `alarm` user, its
   kernel) is in the image and a rebuild of a tag gives the same files. Moving to newer packages is a new date, tested like any other
   change. On the handheld, pacman has no repositories.

## MicroDeck's packages (`rootfs/alarm/pkgbuild/`)

| Package | From | Ours |
| --- | --- | --- |
| `gamescope` 3.17.0-1.1 | Arch's PKGBUILD (Arch Linux ARM builds it unchanged) | patches `rootfs/patches/gamescope/0001-0008` |
| `inputplumber` 0.85.0-1.1 | Arch's PKGBUILD | patches `rootfs/patches/inputplumber/0003-0007` (0005/0006 on virtual-usb-rs), `ENABLE_METRICS=0` |
| `mesa`, `vulkan-panfrost` 26.3.1-3.1 | Arch Linux ARM's PKGBUILD (`extra/mesa`) | the Panfrost BO-cache patch (`tools/mesa/patches/bo-cache`) |
| `mangohud` 0.8.4-1.1 | Arch's `extra/mangohud` PKGBUILD (x86_64 only there) | aarch64, no NVIDIA pieces, mangoplot's numpy/matplotlib optional |
| `adbd` 34.0.5-1 | Debian trixie's arm64 `adbd` 34.0.5-12, repackaged | its Android libraries and protobuf 32 kept private in `/usr/lib/adbd` |
| `gtk2` 2.24.33-5 | the AUR PKGBUILD (Arch's former package) | built for aarch64; Steam's `steamui.so` links `libgtk-x11-2.0.so.0` ("Failed to load steamui.so" without it), and Valve's ARM image ships the same 2.24.33-5 |

Our pkgrel is upstream's plus `.1`. The GPU Direct3D pack stays as it is (DXVK-Sarek and the PanVK games load); gamescope uses the
system PanVK (`/usr/share/vulkan/icd.d/panfrost_icd.json`), the same Mesa 26.3.1. The kernel stays our own build
(`kernel/build.sh`).

## Image build

- `rootfs/Dockerfile`: the fresh root, locale, LSE-Emu, ROCKNIX's modules and firmware, the `steam` user (UID 1000, groups `wheel`,
  `video`, `input`, `audio`, `render`).
- `rootfs/Dockerfile.image` stays: the overlay, the C helpers, the service wiring (`sshd.service`). The CI-built Debian artifacts
  (Mesa debs, `/opt/gamescope`, `/opt/mangohud`, InputPlumber) are packages now.
- `tools/build-rootfs.sh` hashes the Dockerfile, snapshot date, package list and our package files for the base tag;
  `tools/fetch-alarm-pkgs.sh` puts CI's packages in `cache/alarm-pkgs` for local builds (Mesa would compile for hours under
  emulation).

## Debian-specific pieces ported

- `steam-session-prep`'s `apt-get` fallback for `libxcb-keysyms` (in every image now): dropped.
- `ssh.service` is `sshd.service` (units, preflight menu); `adbd` is `/usr/bin/adbd`.
- `hostname -I` (Debian's hostname) in the preflight menu: read from `ip` instead.
- `firefox-esr` is `firefox`, `debian-xterm.desktop` is `xterm.desktop` (desktop mode).
- Groups: Debian's `netdev` and `sudo` are not used; sudoers names `steam` directly.
- Timers masked in the image: `man-db`, `e2scrub_all`, `shadow`, `archlinux-keyring-wkd-sync` (no apt timers on Arch).
- `tools/push-live.sh` reports packages the device lacks instead of installing them; `tests/qemu/desktop_smoke.py` uses the image's
  own Xvfb (`xorg-server-xvfb`).

## Session

`steam-session-gamescope` already follows ChimeraOS `gamescope-session-plus` and its Steam session (two Xwayland servers,
`MANGOHUD_CONFIGFILE` and mangoapp, the SteamOS environment). On Arch it compares directly with Valve's `holo` sources and the AUR
`gamescope-session-git` packages, and can take their scripts where they fit a 640x480, 1 GB handheld.

## On the RG40XX-H (2026-12-01)

Installed through the updater over the Debian build v99.1.0 (kept on the data partition as the rollback): the first install rewrites
every chunk of the 3 GiB root (about 12 minutes on the card); updates between Arch builds write only what changed. CI's `upgrade` job
does the same from the published Debian release in the virtual device. What differed from Debian, and what came of it:

- Steam's `steamui.so` links GTK 2 (`libgtk-x11-2.0.so.0`): Steam's update window looped on "Failed to load steamui.so" until `gtk2`
  became one of our packages (snapshot 2026-12-02 for its build dependencies).
- glibc runs the constructors of a program's own libraries before any preload's, and two Arch libraries reach LSE-built Steam code
  from theirs: `libpython3.14.so` (Arch's `python3` links it; Debian's is static) calls `close()`, which Steam's preloaded overlay
  hooks, so `mdeck-fex` died with SIGILL on every native x86 game; and `sdl2-compat` (Arch's SDL 2, also in Valve's ARM image) loads
  SDL 3 from Steam's `steamrtarm64` and calls it, so Steam's `gldriverquery` died the same way. LSE-Emu's handler was only installed by
  its constructor. It now also installs it from an IFUNC resolver, which glibc runs while relocating the preloaded shim, before any
  constructor (raw syscalls only; traps before the constructor are emulated without patching).
- `alsa-lib` depends on `alsa-ucm-conf` on Arch (a Recommends Debian's image skipped), so PipeWire drives the H616 codec through its UCM
  profile, whose volume control is "Line Out". `steam-session-prep` set "Line Out" to 100% at every session start, which turned Steam's
  volume up to the maximum and saved it so. It now sets only the DAC.
- Arch enables no service on install: `avahi-daemon` (the `.local` name) and `fstrim.timer` are enabled explicitly; PipeWire is
  socket-activated. The PAM file included Debian's `common-account`; it now names `pam_unix` directly.
- Arch Linux ARM's PanVK ICD is `panfrost_icd.json` (no architecture suffix).
- An IOMMU page-fault storm (about 150 a second, logged by journald) after some session restarts: `drm_atomic_helper_commit_tail_rpm`
  skips planes whose CRTC is off, so a plane disabled in the commit that re-enabled the CRTC kept its DE33 layer enabled on the freed
  buffer (`tools/drmgrab.c`'s register read showed VI0 enabled at the faulting address while DRM listed the plane off). Kernel patch
  0003 clears the layers of disabled planes in the mixer's commit. The same bug is in the Debian build's kernel.
- The gamescope package installs gamescope's Vulkan WSI layer as an implicit layer (`ENABLE_GAMESCOPE_WSI`, which gamescope sets for
  everything it starts); Debian's `/opt/gamescope` build never put it on the loader's path. With it, DXVK found no device on PanVK and
  Geometry Wars stopped at "Could not find any compatible Direct3D devices" (`mdeck-gametest` only checks that the game takes focus,
  which an error dialog does too). `run-steam.sh` sets `DISABLE_GAMESCOPE_WSI=1`.
- mangoapp 0.8.4 never clears its `new_frame` flag, so after the first frame it renders on every loop iteration, paced only by
  `glfwSwapBuffers`: about 1,550 X requests a second through Xwayland here, even at Steam's home. Upstream fixed it after 0.8.4
  (2c1dc5283, "throttle overlay to one render per game frame"); our mangohud package carries it: 66 a second, and idle at the home.
- mangoapp aborted once in about four hours ("corrupted size vs. prev_size while consolidating"). Symbolised against a byte-identical
  unstripped build: its control thread and its config file watcher ran `parse_overlay_config` at the same time, and both append to the
  global `HUDElements.options`. Our patch 0002 serializes the parse; upstream's `master` still has the unguarded append.
- Games now use the system Mesa's PanVK (`/run/host/usr/lib/libvulkan_panfrost.so` in the game's container; Geometry Wars renders at
  30 frames/s); the GPU Direct3D pack only adds DXVK-Sarek, and the Debian cross-build of Mesa is gone.
- `gtk4` needs `xdg-desktop-portal-gtk` on Arch, and Steam's web helper starts the portals over D-Bus (about 40 MB, mostly in swap).
  Debian's image had none; the image masks the three portal user services.

- InputPlumber held about 19 MB of private memory 60 s after start (Debian's: about 4 MB): glibc's per-thread malloc arenas. Two
  arenas (`MALLOC_ARENA_MAX=2`, a drop-in) bring it to 7 MB; the same for gamescope and mangoapp saves about 9 MB more. Steam and
  games keep glibc's default.

Against the Debian build v99.1.0 on the same card and Steam state (fresh boot each, `cefbench`: `tools/sessbench.sh` at the library,
then Geometry Wars in front; Debian measured before and after the Arch runs):

| | Debian | Arch (all of the above) |
| --- | --- | --- |
| idle system CPU at the library | 11.5-12.2 % | 5.6-6.0 % |
| navigating the library | 9.9-11.0 frames/s | 9.3-9.8 frames/s |
| MemAvailable at the library | 370-425 MB | 318-345 MB |
| MemAvailable with the game in front | 136-157 MB | 83-110 MB |
| client start to logged on (Steam's log) | 28-34 s | 36-44 s |

In game, both hold the same GPU memory (Geometry Wars 155-157 MB resident, gamescope 29, Xwayland 26-27, mangoapp 8-9; 233-235 MB
unevictable); the difference is about 20-25 MB of anonymous memory across Steam, InputPlumber, gamescope and mangoapp, measured
after the arena caps. Session restarts with `systemctl restart` kill Steam before it saves its state (the unit's 20 s stop timeout),
and the next start checksums about 1 GB of client files (about 75 s at 28 MB/s); a reboot leaves a clean state. That is the same on
Debian.

Castle Crashers (Proton, DXVK-Sarek) reaches its title and is killed about 6 s later, three times out of three on Arch and on Debian
alike (2026-12-02, `GAMETEST_HOLD=60`; still so with the guard at 500 ms): the MGLRU thrash guard (`min_ttl_ms`) OOM-kills it from kswapd while about 120-140 MB are
still available, with about 285 MB of unevictable GPU buffers and 225 MB of zram. With the guard off (Debian) it drove MemAvailable to
6 MB and about 1.25 GB of swap, SSH stopped answering, and `reach-guard` killed it on memory stalls two minutes later. The game does
not fit next to Steam in 1 GB on either base; the guard ends it before the device thrashes. The earlier passes of `mdeck-gametest`
opened the Steam menu before that point.

## Switching

Arch Linux ARM is MicroDeck's only base from 2026-12-02; the Debian image is no longer built and has no migration path of its own
beyond the updater's full-root install. Checked on the RG40XX-H before the switch: `tools/smoke.sh`, `mdeck-gametest 8400` and
`219150`, `tools/sessbench.sh` against the Debian image, Quick Access over a game (`tools/drmgrab.c`), the volume across restarts.
