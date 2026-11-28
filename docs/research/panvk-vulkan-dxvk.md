# Bifrost PanVK, Vulkan 1.3 and hardware DXVK (research plan)

Source: a research note shared by the project owner (gist `microdeck-panvk-research.md`, snapshot 2026-11-26). Proposed
work, not tested here; every claim about other projects is theirs, not an H700 result.

## Where we stand (verified in this repo)
- G31 MC1 (GPU ID 0x7093) on the H700. Mesa 26.1.x from trixie-backports: Panfrost GL 3.1 / GLES 3.1, and PanVK Vulkan 1.0
  behind `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1` (`panvk-run`). vkcube ~55 FPS (vsync-limited): kernel submission, rendering and
  XCB WSI work; that says nothing about conformance or game speed.
- Direct3D today: WineD3D on Panfrost GL (Geometry Wars 6-8.6 FPS), DXVK only on llvmpipe (1.4-3.8 FPS).
- Gamescope only on a software Vulkan with a shim (`docs/findings.md`).

## Stage 1: Mesa 26.3 on the G31
Mesa 26.3.0 (Nov 2026) adds Vulkan 1.3 on Mali v6/v7 (Bifrost, G31 and G52); start from 26.3.1 or later.
- Build Mesa for arm64 reproducibly (pinned release, source checksum, build inputs): PanVK plus matching Panfrost/Gallium,
  EGL/GBM/GLX, keeping llvmpipe/lavapipe as the fallback. Put it in an isolated prefix or an opt-in test image and select it
  with `VK_DRIVER_FILES`; never mix Mesa libraries or replace the system ICD. Include the new inputs in the base-image cache
  hash (`tools/build-rootfs.sh`). Do not use `MESA_VK_VERSION_OVERRIDE` (it advertises, it does not implement).
- On the device record `vulkaninfo`, the full feature/extension/limit dump, driver version, vkcube, kernel log, memory use,
  and regress Xorg, Steam and WineD3D.

## Stage 2: API version is not the question
Check the physical device after the upgrade instead of inferring from the version number: `robustness2`/`nullDescriptor`,
transform feedback, descriptor indexing, geometry shaders. Bifrost has no hardware geometry stage, so geometry needs real
emulation.
- DXVK: pick a version and audit its requirements. 1.10.3 (Vulkan 1.1 baseline) is a diagnostic candidate; 2.x needs
  Vulkan 1.3 plus extensions; 3.x raises the baseline further. An older release is not a guaranteed workaround. Order: D3D9
  first, then D3D10/11 (geometry, transform feedback, descriptors). Check the DXVK bundled in the Proton build we ship.
- Gamescope is a separate audit: nullDescriptor, DRM format modifiers, external memory and dma-buf sync, KMS scanout, the H700
  display engine's DMA limits and the existing software compositor crashes. DXVK working does not imply Gamescope working.

## Stage 3: community code worth reading
- `JimVulkan/mali-panvk`: a Mesa-derived Android port (Mesa 27.0.0-devel base) claiming Vulkan 1.4 (1.3 on the smallest Bifrost
  parts), robustness2/null descriptors, compute-based geometry, transform feedback, tessellation and DXVK on some devices. It
  talks to Android `mali_kbase`, not mainline DRM Panfrost, so it is a source of NIR/shader lowering and feature code, not a
  drop-in. Port plan: pin a fork revision, check licences, diff against its Mesa base, keep the Linux Panfrost kmod
  submission/allocation/sync and X11/Wayland WSI, audit every kbase/gralloc dependency. Get robustness/null descriptors working
  first, then geometry and transform feedback; advertise only what is tested; no conformance claims.
- `zenithblue-oss/panvk-kbase-android` worklog (`BIFROST_V6_V7_RESEARCH.md`) helps locate compiler and job-manager code.
- Test gates: native feature microtests and applicable dEQP/VK-GL-CTS cases, then a pinned legacy DXVK with a light D3D9 title
  (logs must name the Mali, not llvmpipe), then FPS/correctness/CPU/RAM/thermals; D3D11 and Gamescope only after that.

## Measured on the Mali-G31 (2026-11-27, `tools/mesa/try-on-device.sh`, RG28XX, Mesa 26.3.1 prefix in `/opt/mesa-mdeck`)
PanVK finds the GPU and reports **Vulkan 1.3.363** (device `Mali-G31 MC1`, driver `panvk`, `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1`), against
Vulkan 1.0.354 from the system Mesa 26.1.6. Needs `XAUTHORITY` for vulkaninfo's X surface and `libxcb-keysyms1`.

| Feature or extension | G31 with 26.3.1 |
|---|---|
| `geometryShader`, `tessellationShader` | no |
| `shaderClipDistance`, `shaderCullDistance` | no |
| `fillModeNonSolid`, `multiDrawIndirect` | no |
| `descriptorIndexing` (core 1.2 flag) | no (`maxPerStageDescriptorSamplers` 128) |
| `VK_EXT_robustness2` / `nullDescriptor`, `VK_EXT_transform_feedback` | not exposed |
| `robustBufferAccess`, `fullDrawIndexUint32`, `independentBlend`, `depthClamp`, `depthBiasClamp`, `samplerAnisotropy`, `occlusionQueryPrecise`, `textureCompressionBC`, `shaderDrawParameters` | yes |
| `VK_EXT_custom_border_color`, `VK_EXT_depth_clip_enable`, extended dynamic state 1-3, `VK_KHR_dynamic_rendering`, timeline semaphores, `synchronization2`, `push_descriptor`, `VK_EXT_memory_budget` | yes |

**Superseded (2026-11-28):** the conclusion below, that no DXVK version can run here, is wrong for DXVK 1.x. See "DXVK-Sarek runs on PanVK" at the end of this section.

DXVK treats geometry shaders, `shaderClipDistance`/`shaderCullDistance` and `fillModeNonSolid` as required features (it also wants
robustness2 `nullDescriptor` and transform feedback for D3D10/11), so it will not create a device here, with any version from 1.x
to 2.x. Stage (2) therefore ends in "blocked by hardware features, not by the driver version"; the only way around would be to emulate
the missing features in PanVK's NIR lowering (geometry shaders and clip distances are real work on Bifrost v7), which is stage (3).
Native Vulkan titles that need only the 1.3 core features without those four may work; `WineD3D` on Panfrost GL stays the default.
Run `vulkaninfo` against any newer Mesa build the same way to compare.

GL speed of the two builds (`glxgears`, `vblank_mode=0`, 5 s samples, alternating, the Steam UI running): Debian's Mesa 26.1.6 about
2400 FPS, our 26.3.1 prefix 1200-1350 FPS, same renderer string (`Mali-G31 MC1 (Panfrost)`, GL 3.1). So the newer Mesa is not faster out of
the box; our cross build (`-Dbuildtype=release`, no CPU tuning, no LTO) is slower than Debian's. Do not replace the system GL with this prefix;
if the prefix is ever to ship for PanVK, build it with Debian's flags (`-O2`, `-mcpu=cortex-a53`, LTO) and compare again.

## DXVK-Sarek runs on PanVK (2026-11-28, RG40XX-H, Mesa 26.3.1, `tools/dxvk`, `tools/vktest`)
Order of what was tried, and what each step showed:
1. A DXVK 2.7.1 build (commit 4ea31ab, mingw) with `checkDeviceCompatibility()` made tolerant (`tools/dxvk/panvk.patch`) creates its device on the G31
   (`Found device: Mali-G31 MC1 (panvk 26.3.1)`), the swapchain, and 80 shaders compile; then every window stays black. `dxvk-queue` sits in
   `drm_syncobj_array_wait_timeout` and dmesg fills with `panfrost 1800000.gpu: js fault, js=1, status=DATA_INVALID_FAULT`, `Unhandled Page fault ... VA 0x0` (always a
   write, `TRANSLATION_FAULT_2`) and `gpu sched timeout`. The faults start at the first frame of both a D3D11 (Unity) and a D3D9 game, so they come from DXVK itself.
2. The driver is not at fault: `tools/vktest` (offscreen render, headless) gives the same pixels on PanVK and lavapipe, and `vkcube` shows its textured cube
   on the panel through X11 (windowed and at 640x480 with the harmless `Present-flip: Import BO failed` warning in Xorg's log).
3. None of these changed the faults: disabling present id/wait and swapchain maintenance, Graphics Pipeline Libraries, every optional extension DXVK lists
   (`DXVK_DISABLE_FEATURES` in the patch), `PANVK_DEBUG=noafbc`, `copy_gfx`, and completing D3D timestamp queries on the CPU (the queue has `timestampValidBits=0`).
4. What the G31 lacks and 2.7 builds on: update-after-bind descriptors (`maxPerStageDescriptorUpdateAfterBind*` all 0), more than 128 samplers per stage (DXVK
   2.7 keeps every sampler in one large set), `nullDescriptor` and `robustBufferAccess2`. A relaxed feature check only hides the problem.
5. **DXVK-Sarek v1.14.1** (Proton's `extras/dxvk-sarek` pin, 0c0e8f6f; per-pipeline descriptor sets, Vulkan 1.1 level) built from source with the same mingw gcc as
   step 1 runs: Geometry Wars (D3D9) renders its title menu, 8-Bit Bayonetta (D3D11) its title, a round and the game-over screen at about 30 FPS. The clang build
   that Proton ships crashes in 32-bit code under FEX (`wow64` page fault), so the build matters.
6. Proton copies DXVK from `i386-windows` (into syswow64, for 32-bit games) and `aarch64-windows` (into system32, for 64-bit ones). A pure ARM64 build made with llvm-mingw
   fails to load into an x64 game (`c000007b`): Proton's own aarch64 DLLs are ARM64X images (`.hexpthk`, `.a64xrm` sections). The x86_64 mingw build placed in the
   aarch64-windows slot loads (FEX runs it) and Vampire Survivors creates a D3D11 feature level 11.1 device on the Mali. A native ARM64X build is the open improvement.
How it ships: docs/games.md, "GPU Direct3D pack". Remaining: `IMPRECISE_FAULT` job faults while a game loads (harmless so far), DXVK's HUD shows no FPS number, no
frame-time comparison against WineD3D for Direct3D 9 games yet, a native ARM64X build for 64-bit games, and Vampire Survivors itself (OOM-killed at 1 GB after the device is created).

## Hardware expansion
RK3326 (A35/G31) and RK3566 (A55/G52) share Bifrost, so userspace GPU work carries over (core counts and bandwidth differ).
RK3566 has native LSE atomics (some units 2 GB RAM). Make it the second performance target without blocking H700 research;
test the Steam/Proton path separately since LSE does not cover every binary CPU requirement.

## Links
Mesa 26.3.0 and 26.3.1 release notes and the Panfrost page (docs.mesa3d.org); DXVK wiki "Driver support"; github.com/JimVulkan/mali-panvk;
github.com/zenithblue-oss/panvk-kbase-android.
