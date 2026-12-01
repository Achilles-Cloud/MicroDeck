#!/bin/bash
# Makes the 26.1 variant of Producdevity's (DuoDeck) "keep the CPU mapping of cached BOs" patch from the 26.3 one: hunk 1 applies as is, hunk 2's
# context differs (26.1 has no bo->dev check). Runs in Docker; writes tools/mesa/patches/bo-cache-26.1/.
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p tools/mesa/patches/bo-cache-26.1
MSYS_NO_PATHCONV=1 docker run --rm --platform linux/amd64 -v "$(pwd -W 2>/dev/null || pwd)/tools/mesa/patches:/p" debian:trixie bash -c '
set -e; apt-get update -qq >/dev/null; apt-get install -y -qq curl xz-utils patch python3 >/dev/null 2>&1
cd /tmp && curl -fsSL https://archive.mesa3d.org/mesa-26.1.6.tar.xz | tar xJ mesa-26.1.6/src/gallium/drivers/panfrost/pan_bo.c
f=mesa-26.1.6/src/gallium/drivers/panfrost/pan_bo.c
mkdir -p a/src/gallium/drivers/panfrost b/src/gallium/drivers/panfrost
cp $f a/src/gallium/drivers/panfrost/pan_bo.c
python3 - "$f" <<EOF
import sys
p = sys.argv[1]
s = open(p).read()
s = s.replace("""static void
panfrost_bo_free(struct panfrost_bo *bo)
{
   PAN_TRACE_FUNC(PAN_TRACE_GL_BO);
""", """static void panfrost_bo_munmap(struct panfrost_bo *bo);

static void
panfrost_bo_free(struct panfrost_bo *bo)
{
   PAN_TRACE_FUNC(PAN_TRACE_GL_BO);

   panfrost_bo_munmap(bo);
""", 1)
old = """   if (p_atomic_read(&bo->refcnt) == 0) {
      /* When the reference count goes to zero, we need to cleanup */
      panfrost_bo_munmap(bo);
"""
new = """   if (p_atomic_read(&bo->refcnt) == 0) {
      /* A cached BO keeps its CPU mapping, so taking it from the cache
       * again costs no mmap() and no page faults; panfrost_bo_free()
       * unmaps it. Shared BOs are not cached and are freed below.
       */
"""
assert s.count(old) == 1, "unreference hunk not found"
s = s.replace(old, new)
open(p, "w").write(s)
EOF
cp $f b/src/gallium/drivers/panfrost/pan_bo.c
{ sed -n "1,/^---$/p" /p/bo-cache/0002-panfrost-keep-the-CPU-mapping-of-cached-BOs.patch | sed -e "s/^Subject: \[PATCH\]/Subject: [PATCH] (26.1 port)/" -e "/^Origin: /a Comment: ported to Mesa 26.1 (only the context of the second hunk differs) by tools/mesa/port-bo-cache-26.1.sh"; diff -u a/src/gallium/drivers/panfrost/pan_bo.c b/src/gallium/drivers/panfrost/pan_bo.c || true; } > /p/bo-cache-26.1/0002-panfrost-keep-the-CPU-mapping-of-cached-BOs.patch
cd /tmp && rm -rf chk && mkdir chk && curl -fsSL https://archive.mesa3d.org/mesa-26.1.6.tar.xz | tar xJ -C chk && patch -d chk/mesa-26.1.6 -Np1 --dry-run -i /p/bo-cache-26.1/0002-panfrost-keep-the-CPU-mapping-of-cached-BOs.patch'
