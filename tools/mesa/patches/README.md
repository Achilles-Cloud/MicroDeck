# Mesa patches

| Set | Applied to | Patch | Origin |
| --- | --- | --- | --- |
| `bo-cache` | Mesa 26.3.1 (`PATCHSET=bo-cache tools/mesa/build.sh`, the isolated test prefix) | Panfrost keeps the CPU mapping of cached buffer objects | [DuoDeck](https://github.com/Producdevity/duodeck) by [Producdevity](https://github.com/Producdevity) (`packages/mesa/0002`, GPL-3.0; Mesa is MIT) |
| `bo-cache-26.1` | Debian's trixie-backports Mesa 26.1.6, the system Mesa (`.github/workflows/mesa.yml`) | the same, ported to 26.1 by `tools/mesa/port-bo-cache-26.1.sh` (only the context of the second hunk differs) | as above |

Panfrost unmapped a buffer when it went back to its cache, so every buffer taken from the cache again was mapped anew and every page the
CPU touched faulted; games streaming vertex and uniform data paid that each frame. On the RG40XX-H (Mali-G31): glmark2 up to +66 % and
page faults from 1.29 million to about 10,000 per run (`docs/findings.md`, 2026-12-01). DuoDeck measured +31 % on a game title screen
on the Mali-G52.
