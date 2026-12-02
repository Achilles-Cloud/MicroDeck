# gamescope patches

Applied to gamescope 3.17.0 by its Arch package (`rootfs/alarm/pkgbuild/gamescope`). 0001-0006 were written by [Producdevity](https://github.com/Producdevity) for
[DuoDeck](https://github.com/Producdevity/duodeck) (`packages/gamescope`, GPL-3.0; gamescope itself is BSD-2-Clause) and taken unchanged
apart from an `Author`/`Origin` header. DuoDeck runs gamescope on PanVK on a Mali-G52 (Bifrost v7, like our Mali-G31) with Mesa 26.3.1. Only their GPU patches: DuoDeck's own
0007-0014 (the RG DS's second screen, touch and its display hardware) are not used, and our 0007 and 0008 are different patches.

| Patch | Why |
| --- | --- |
| `0001` | PanVK has `VK_EXT_robustness2` only on arch 10+, so stock gamescope cannot create a device; unbound slots get small dummy images. |
| `0002` | PanVK reports Panfrost's render-only node; the DRM backend falls back to the display device. |
| `0003` | The 8 MiB upload buffer was bound with `VK_WHOLE_SIZE`, above `maxUniformBufferRange`; on arch 7 the excess spills into the address and the panel stays black. |
| `0004` | PanVK has no memory type that is both coherent and cached here; screenshots crashed gamescope. |
| `0005` | A race closing the KMS device through libseat at exit could abort or hang. |
| `0006` | The always-on transparent overlay layer forces composition of every frame on display hardware that cannot scan out that pair. |
| `0007` | Ours. The thread that compiles every pipeline variant ahead of use runs on idle CPU: on four Cortex-A53 cores it otherwise kept one core busy for minutes at every start until Mesa's cache was full, competing with Steam's start-up. |
| `0008` | Ours. One 640x480 layer through the colour-management LUTs cost 23 ms of GPU time, so anything composited (a rotated panel) ran at 20 fps. A single layer now leaves the LUTs in the output encoding, an 8-bit sRGB layer is read raw instead of decoded and encoded again, and the 3D LUT uses trilinear filtering: 8.5 ms (6.8 rotated). Measured with `tools/vkcompbench.c`. |

PanVK on arch 7 needs `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1` (Mesa's own switch), for gamescope only.
