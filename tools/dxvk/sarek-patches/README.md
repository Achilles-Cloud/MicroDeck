# DXVK-Sarek patches

Applied to DXVK-Sarek 1.14.1 by `tools/dxvk/build.sh` (`NAME=sarek`) for the GPU Direct3D pack.

| Patch | Origin | Why |
| --- | --- | --- |
| `0001` no geometry shader in copy, blit and resolve passes the device cannot run | [DuoDeck](https://github.com/Producdevity/duodeck) by [Producdevity](https://github.com/Producdevity) (`tools/d3dtest/sarek-patches/0001`, GPL-3.0; DXVK is zlib) | Without `VK_EXT_shader_viewport_index_layer` the meta passes added a geometry shader even on a device without the feature. PanVK on Bifrost (Mali-G52 there, our G31 here) has neither, and its compiler crashed on that shader (DREDGE). Single-layer passes now use the vertex shader alone. |

The ARM64EC build (`tools/dxvk/container-build-arm64ec.sh`, llvm-mingw's `arm64ec` target placed in Proton's `aarch64-windows` slot)
follows DuoDeck's build as well; here it is opt-in (`D3D_ARM64EC=1`) because it saved no CPU and used more memory (`docs/findings.md`).
