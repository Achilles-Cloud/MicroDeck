# Game compatibility

Device: RG40XX-H (H700, 4x Cortex-A53 ARMv8.0, Mali-G31, 1 GB RAM), 640x480. Steam arm64 client in
Big Picture; Windows games through Proton ARM64 + FEX. Direct3D runs as DXVK-Sarek on the GPU through PanVK once the GPU Direct3D pack is installed (`mdeck-install-gpu-d3d`, session setting `GPU_D3D=1`); without the pack it defaults to WineD3D on the GPU (`PROTON_USE_WINED3D=1`, D3D9 only) and D3D10/11 titles (`PROTON_USE_WINED3D=0`) run DXVK on llvmpipe, slowly.

| Game (appid) | Compat tool | Renderer | Result | FPS | Notes |
|---|---|---|---|---|---|
| Geometry Wars: Retro Evolved (8400) | Proton Experimental (ARM64) | DXVK / llvmpipe | Runs, playable input | 6.4 intro, 1.3-3.0 menu | menu 3.0 with the web helper stopped |
| Geometry Wars: Retro Evolved (8400) | Proton Experimental (ARM64) | WineD3D / Panfrost GL 3.1 | Runs | 4.5 intro | the colour problem was a screenshot artifact |
| Geometry Wars: Retro Evolved (8400) | proton-armv8 11.0-3 (sunshineinabox) | WineD3D / Panfrost (`PROTON_USE_WINED3D=1`, the default) | Runs, correct, full Steam menu round trip | 6-8.6 title | ~1.5-2.5 min to the title screen |
| Geometry Wars: Retro Evolved (8400) | proton-armv8 11.0-3 (sunshineinabox) | DXVK / llvmpipe (`PROTON_USE_WINED3D=0`) | Runs; comes to the front on launch, Steam button menu and back work | 1.4-3.8 menu | ~2 min to the title screen; 441 MB |
| 8-Bit Bayonetta (567090) | proton-armv8 11.0-3 (sunshineinabox) | DXVK-Sarek 1.14.1 / PanVK on the Mali-G31 (`PROTON_USE_WINED3D=0`) | Runs: title screen, play, game over (Unity 5.5, Direct3D 11.0) | ~30 distinct frames/s (ffmpeg `mpdecimate` over 6 s of the panel) | the same game on llvmpipe: under 1 FPS, logo flicker; a few `IMPRECISE_FAULT` job faults in dmesg while loading, none in steady play |
| Geometry Wars: Retro Evolved (8400) | proton-armv8 11.0-3 (sunshineinabox) | DXVK-Sarek 1.14.1 / PanVK (`PROTON_USE_WINED3D=0`, the default with the pack) | Runs: title menu with the particle field rendered correctly | ~33 distinct frames/s (the capture's own ceiling is about the same), against ~6 on WineD3D measured the same way | no GPU faults |
| LIMBO (48000) | Linux x86 build under FEX (`mdeck-fex`, chosen automatically) | Linux build's OpenGL through FEX | Runs: logo, loading screen and the first forest scene, Steam menu over the game and back (`mdeck-gametest`); then OOM-killed by the MGLRU thrash guard about a minute into the first level: about 400 MB of its own (194 MB GPU, 200 MB heap) does not fit next to Steam in 1 GB (2026-12-02, docs/findings.md) | not measured | in front 39 s after launch |
| SteamWorld Dig (252410) | proton-armv8 11.0-3 (pinned automatically) | DXVK-Sarek / PanVK | Runs; `mdeck-gametest` passes (Steam menu over the game and back) | not measured | in front 358 s after the first launch (prefix creation and shader compiles) |
| Castle Crashers (204360) | proton-armv8 11.0-3 (pinned automatically) | DXVK-Sarek / PanVK (Direct3D 9, .NET/XNA) | Reaches its title, then is OOM-killed about 6 s later by the MGLRU thrash guard (Arch and Debian alike, 2026-12-02; docs/alarm-base.md): too large for 1 GB next to Steam | not measured | in front 252 s after the first launch (prefix creation) and 98 s on a later one with nothing else running; Steam shows a "Steam Input Games" hint first (A dismisses it) |
| Hotline Miami (219150) | Linux x86 build under FEX (`mdeck-fex`) | OpenGL through FEX's GL thunk to Panfrost | Runs: title screen, menu, first level (the Qt launcher is skipped; its 1280x720 window is scaled to fit the panel) | 10+ (every sampled frame differed at 10 samples/s) | native 32-bit x86 game; ~3 min to the title screen the first time (FEX translating); keyboard works, pad mapping not checked |
| Eets (6100) | Linux x86-64 build under FEX (`mdeck-fex`) | FNA OpenGL through FEX's GL thunk, Mali-G31 (Panfrost) | Runs, in front ~30 s after launch; menu renders | not measured | needs one A press for Steam's on-screen-keyboard hint; its 1024x768 window is scaled to fit the 640x480 panel by `mdeck-focus`/`mdeck-fit` (whole title screen visible, checked on the RG28XX) |

How to test a title: install it from Big Picture, then
`mdeck eval 'SteamClient.Apps.SetAppLaunchOptions(<appid>, "DXVK_HUD=fps /usr/local/bin/mdeck-wrap %command%")'`
and `mdeck eval 'SteamClient.Apps.RunGame("<appid>","",-1,100)'`; the wrapper log is `/tmp/mdeck-wrap-<appid>.log`.

## Direct3D 11 games (Unity and others), 2026-11-28
- A tester reported "error initializing player" on most Direct3D 11 games and a desktop mode that looked empty. The first is the session's default:
  Proton runs with WineD3D (`PROTON_USE_WINED3D=1`, Direct3D 9 on the GPU through Panfrost's OpenGL 3.1), which cannot create a Direct3D 11 device.
  Unity logs `d3d11: failed to create D3D11 device (0x80004005)`; an old Unity (8-Bit Bayonetta, 5.5) then falls back to Direct3D 9, a newer one has no fallback.
- `mdeck-compat-default` now looks for `D3D11CreateDevice` / `d3d11.dll` in a game's programs (top two folder levels) and sets the launch options
  `PROTON_USE_WINED3D=0 %command%` (DXVK on llvmpipe) once, unless the game already has launch options. Over DevTools the call is
  `SteamClient.Apps.SetAppLaunchOptions(<appid as a NUMBER>, "...")`; with the app id as a string it silently does nothing.
- Superseded by the GPU pack (below): DXVK-Sarek on PanVK runs 8-Bit Bayonetta at about 30 FPS where llvmpipe gave under 1.
- Measured on the RG40XX-H on llvmpipe: Vampire Survivors (Unity 6000.0.62) creates `Direct3D 11.0 [level 11.1]` on llvmpipe and goes on to start its engine;
  8-Bit Bayonetta creates `Direct3D 11.0 [level 11.0]` and runs its splash screens. Both are slow (the game uses all four cores for the software
  renderer): Bayonetta's PlatinumGames logo alternated between the logo and black about six times a second and the game did not reach its title in
  five minutes. This works, it is not fast; a Vulkan driver on the Mali GPU (docs/research/panvk-vulkan-dxvk.md) is what would make it playable.
- Unity games of the Windows kind open a launcher dialog first ("<game> Configuration": resolution, quality, Play!). A pad cannot click it, so the game
  never started. `mdeck-focus` now presses Enter on it once (`MDECK_UNITY_DIALOG=0` turns that off); Bayonetta then starts.
- The scaler showed such a dialog black: a window that was already mapped gets a new, empty backing pixmap when it is redirected, and a static Wine dialog
  never repaints on its own. `mdeck-scale` now asks a window to repaint (`XClearArea` with exposures) right after redirecting it.

## GPU Direct3D pack (PanVK + DXVK-Sarek), 2026-11-28
- Mesa 26.3.1's PanVK on the Mali-G31 plus **DXVK-Sarek v1.14.1 built from source** render Direct3D 9 and 11 on the GPU. DXVK 2.7 does not work there even with
  its feature checks relaxed: its sampler heap and null descriptors need descriptor indexing (the G31 reports 0 update-after-bind samplers, 128 per stage) and
  `nullDescriptor`, and the first frame then submits GPU jobs that fault (`panfrost: js fault, DATA_INVALID_FAULT`, a write to address 0, `gpu sched timeout`):
  the game hangs with a black window. Sarek binds per pipeline and has no such needs. Details and the bisection in docs/research/panvk-vulkan-dxvk.md.
- The Proton tool's own Sarek build (clang) crashes under FEX; the mingw gcc builds from `tools/dxvk` (i386 and x86_64) do not. Proton copies the i386-windows
  DLLs into a prefix's syswow64 for 32-bit games and the aarch64-windows ones into system32 for 64-bit games. The 64-bit process imports from system32 and
  only accepts an ARM64X image there (Proton's own builds carry `.hexpthk`/`.a64xrm` sections); a plain ARM64 llvm-mingw build fails with `c000007b`. So the
  pack puts the x86_64 build in the aarch64-windows slot, where FEX runs it emulated: a 64-bit Unity 6 game (Vampire Survivors) creates a Direct3D 11.1 device on the
  Mali that way. A native ARM64X build would be faster and is not done.
- Vampire Survivors itself does not get further: the kernel OOM-kills it (Unity 6 IL2CPP under FEX on 1 GB) after its scripts start. That is memory, not the GPU.
- A game Steam gives to Valve's own "Proton 11.0 (ARM64)" never sees any of this: `mdeck-compat-default` pins D3D11 games without a mapping to proton-armv8.
- `mdeck-install-gpu-d3d` (from `run-steam.sh`, with the Proton install's progress window) downloads the pack once into `~/.local/share/mdeck/gpu-d3d`, replaces
  the DLLs in the Proton tool's `dxvk-sarek/` and exports `PROTON_DXVK_SAREK=1`, `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1`, `VK_DRIVER_FILES` and
  `PRESSURE_VESSEL_FILESYSTEMS_RO` to Steam. The pack also makes DXVK the default for Direct3D 9 games (`PROTON_USE_WINED3D` defaults to 0 while it is installed): Geometry Wars on the GPU runs about 5 times as fast as on WineD3D. The PanVK library links `libxcb-keysyms`, which images before v0.9.5 lack: `steam-session-prep` installs `libxcb-keysyms1` with apt when the network is up, and `run-steam.sh` leaves the pack off until `ldconfig` shows it (pressure-vessel cannot find a library next to the driver, so bundling it did not work). `GPU_D3D=0` in `/etc/steam-session.conf` turns it all off.

## FEX settings per game (2026-12-02)
- Presets (`/usr/local/share/mdeck/fex-presets.json`, after DroidDeck's): FEX default, Stability, Compatibility, Balanced, Performance, Extreme. They
  differ in x86 memory-order emulation (TSO: on is safe and slow on the A53), x87 precision, multiblock and, for Extreme, self-modifying-code checks off.
- The choice is stored per game and globally (`mdeck-fex-profile`, in `~/.config/mdeck/fex`) and applied at launch as `FEX_*` variables, by
  `mdeck-fex` for Linux games and by the patched Proton (`mdeck-patch-proton`) for Windows games. Variables are what Valve's FEX build applies:
  `FEXGetConfig` showed TSO follow `FEX_TSOENABLED` but not a `FEX_APP_CONFIG` file. A `FEX_*` variable set by hand (launch options, `GAME_ENV`) wins.
- Picking: the boot menu cycles the global preset; Select + Start over Steam opens the game's list (`mdeck-fex-overlay`). InputPlumber detects
  the combo itself (intercept mode Pass) and, while the list is open, sends every press over D-Bus instead of to Steam (mode Always); the list is a
  gamescope external overlay (`mdeck-menu` with `MDECK_MENU_OVERLAY=1`). About 1.4 s from the combo to the list, most of it one query to Steam's UI.
- Steam's own per-game "ARM Translation Memory Ordering" (TSO) setting under Properties > Performance does not reach this setup's FEX: with it
  forced off, the game saw no TSO setting at all. Its other group, "Override ARM Translation Options", only shows on the Steam Frame.
- Checked on the RG40XX-H: Hotline Miami got exactly its preset's six `FEX_*` values; killing the overlay with its list open closed the list and
  gave the pad back to Steam at once; a restarted InputPlumber is armed again within about 4 s.

## Which Proton a game gets (2026-11-29)
- Steam picks Valve's own "Proton 11.0 (ARM64)" for a Windows game that has no entry in `CompatToolMapping`, whatever the global default says. That build has none
  of this session's patches (LSE emulation, the GPU Direct3D pack): Castle Crashers ran DXVK 2.7 and found no usable GPU there. `mdeck-compat-default --seed`, run before
  Steam starts, now writes a mapping to our Proton for every installed Windows game that has none, as it already did for Linux-only games and mdeck-fex. The running
  daemon also asks over DevTools, and asks again every 90 s until the mapping shows up; Steam ignores such requests while it is in offline mode.
- `mdeck-gametest` now goes offline first (cloud sync stalls a launch while other devices share the account; `GAMETEST_ONLINE=1` keeps it online) and dismisses the
  "Steam Input Games" launch hint.
- Installing a game headlessly: `SteamClient.User.GoOnline()`, then `steam://install/<appid>` through `SteamClient.URL.ExecuteSteamURL` and press Install in Big Picture's dialog
  (the helper used in `mdeck-compat-default` does that); Steam refuses installs in offline mode.
- Memory: Vampire Survivors (Unity 6, x64) is still OOM-killed at 1 GB. A 2 GB swap file on the SD card as a second swap did not help: the kernel kills it with swap to spare, because
  about 160-220 MB of RAM is unevictable (GPU buffers pinned by the Mali driver) and zram stores its data in RAM too.
- Launch time depends on what else Steam is doing. A launch of Castle Crashers took 375 s while two stalled multi-GB installs sat in Steam's queue (Steam's UI and client used 70 % and 15 % of a core
  for them) and 98 s once they were deleted. A download in progress also fills RAM and made SSH answer with banner timeouts. Finish or cancel installs before testing a launch.

## Where a launch's time goes (Castle Crashers, clean second launch, 98 s, 2026-11-29)
A launch is two Proton sessions in two pressure-vessel containers, the first of them Steam's install-script pass (`reaper SteamLaunch AppId=<id> Install=1`, then
`proton run iscriptevaluator.exe legacycompat\evaluatorscript_<id>.vdf`):
- 0-4 s Steam, 4-11 s pressure-vessel (capsule library capture, ldconfig), 11-26 s Proton's setup, 26-43 s Wine boot (services, explorer, steam.exe) for the evaluator;
- 43-56 s a second container and 56-92 s a second Proton session and Wine boot for the game, whose process (`castle.exe`) starts at 92 s and writes its first DXVK log at 101 s.
`mdeck-patch-proton` (run by `run-steam.sh` at every Steam start, idempotent) patches the pinned Proton's `proton` script so that, once a game's prefix exists, the install-script
pass does its work once more and is then skipped: it returns at once, leaving only the container Steam builds for it. Castle Crashers: 98 s to the front before, 67 s after.
