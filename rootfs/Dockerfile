# Arch Linux ARM (aarch64) userspace for the RG40XX-H, booted by our ROCKNIX-based kernel. Installs a fresh root from the frozen
# snapshot only (rootfs/alarm/Dockerfile.snapshot, pinned in rootfs/alarm/snapshot.env) plus MicroDeck's own packages
# (rootfs/alarm/pkgbuild, built by .github/workflows/alarm-packages.yml into cache/alarm-pkgs), so a rebuild gives the same files.
# This is the slow, rarely changing base; rootfs/Dockerfile.image adds the overlay. tools/build-rootfs.sh drives both.
ARG SNAPSHOT=microdeck-alarm-snapshot:local
FROM ${SNAPSHOT} AS root
SHELL ["/bin/bash", "-o", "pipefail", "-c"]
COPY rootfs/alarm/pacman-snapshot.conf /etc/pacman.conf
COPY rootfs/alarm/packages.txt /tmp/packages.txt
COPY cache/alarm-pkgs/ /microdeck/
# MicroDeck's packages come first in pacman.conf, so its gamescope, inputplumber and mesa win over the snapshot's.
RUN repo-add -q /microdeck/microdeck.db.tar.gz /microdeck/*.pkg.tar.* \
 && mkdir -p /newroot/var/lib/pacman /newroot/etc \
 && cp /etc/pacman.conf /newroot/etc/pacman.conf \
 && pacman -r /newroot --config /etc/pacman.conf --noconfirm -Sy \
 && pacman -r /newroot --config /etc/pacman.conf --noconfirm --needed -S \
      $(grep -vE '^\s*(#|$)' /tmp/packages.txt | sed 's/\s*#.*//') adbd mangohud gtk2 \
 && rm -rf /newroot/var/cache/pacman/pkg/* /newroot/var/lib/pacman/sync/*

FROM scratch
COPY --from=root /newroot/ /
SHELL ["/bin/bash", "-o", "pipefail", "-c"]
CMD ["/bin/bash"]
# Updates come as whole images (mdeck-update): pacman on the handheld has no repositories. The install's journal catalog hook needs a
# /proc, which pacman -r's chroot lacks; the tmpfiles one runs again at every boot.
RUN sed -i '/^\[microdeck\]/,$d' /etc/pacman.conf && rm -f /etc/pacman.conf.pacnew \
 && echo 'en_US.UTF-8 UTF-8' > /etc/locale.gen && locale-gen \
 && journalctl --update-catalog \
 && : > /etc/machine-id

# Cortex-A53 is ARMv8.0: no LSE atomics, which the arm64 Steam client uses inline.
COPY rootfs/src/lse_emu.c /usr/local/src/lse_emu.c
RUN mkdir -p /usr/local/lib/lse && gcc -shared -fPIC -O2 -march=armv8-a -mno-outline-atomics \
      -Wl,-z,now -o /usr/local/lib/lse/liblse_emu.so /usr/local/src/lse_emu.c -ldl \
 && strip --strip-unneeded /usr/local/lib/lse/liblse_emu.so \
 && ! objdump -d /usr/local/lib/lse/liblse_emu.so | grep -qE $'\t((ld|st)(add|clr|eor|set|smax|smin|umax|umin)|swp|cas)[a-z]*\t' \
 && cp /usr/local/lib/lse/liblse_emu.so /usr/local/lib/lse/liblse_emu_sys.so
# ROCKNIX kernel 7.2.0 modules (joypad, zram, ...) and Wi-Fi/BT firmware.
COPY cache/overlay/usr/lib/kernel-overlays/base/lib/modules/ /usr/lib/modules/
COPY cache/overlay/usr/lib/kernel-overlays/base/lib/firmware/ /usr/lib/firmware/
COPY cache/overlay/usr/lib/udev/hwdb.d/20-joypad.hwdb /usr/lib/udev/hwdb.d/20-joypad.hwdb

# steam is UID 1000 as on Debian (the session, /run/user/1000 and the image's ownership of /home/steam assume it).
RUN useradd -m -u 1000 -s /bin/bash -G wheel,video,input,audio,render steam \
 && echo 'steam ALL=(ALL) NOPASSWD: ALL' > /etc/sudoers.d/steam && chmod 440 /etc/sudoers.d/steam \
 && passwd -d root && passwd -d steam \
 && rm -f /etc/ssh/ssh_host_*
