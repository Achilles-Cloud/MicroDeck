# Mesa patches

| Set | Applied to | Patch | Origin |
| --- | --- | --- | --- |
| `bo-cache` | Mesa 26.3.1: the system Mesa (`rootfs/alarm/pkgbuild/mesa`) and `PATCHSET=bo-cache tools/mesa/build.sh` | Panfrost keeps the CPU mapping of cached buffer objects | [DuoDeck](https://github.com/Producdevity/duodeck) by [Producdevity](https://github.com/Producdevity) (`packages/mesa/0002`, GPL-3.0; Mesa is MIT) |

Panfrost unmapped a buffer when it went back to its cache, so every buffer taken from the cache again was mapped anew and every page the
CPU touched faulted; games streaming vertex and uniform data paid that each frame. On the RG40XX-H (Mali-G31): glmark2 up to +66 % and
page faults from 1.29 million to about 10,000 per run (`docs/findings.md`, 2026-12-01). DuoDeck measured +31 % on a game title screen
on the Mali-G52.
