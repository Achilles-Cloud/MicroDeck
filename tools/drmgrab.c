// What the display is scanning out: every active plane's framebuffer read back through DRM (GETFB2 + PRIME), saved as a PNG with
// its alpha statistics, a blended preview of the planes in zpos order (what the panel should show), and the DE33 layer attribute
// registers the planes were programmed with. Run as root on the handheld (GETFB2 handles need CAP_SYS_ADMIN).
// Build: cc -O2 -o drmgrab drmgrab.c $(pkg-config --cflags --libs libdrm libpng)
//   drmgrab [OUTDIR]          writes OUTDIR/plane-<id>.png and OUTDIR/composite.png (default /tmp/drmgrab)
#include <errno.h>
#include <fcntl.h>
#include <png.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>

struct plane {
    uint32_t id, fb, format, width, height, pitch;
    uint64_t modifier;
    int32_t crtc_x, crtc_y;
    uint32_t crtc_w, crtc_h, src_x, src_y, src_w, src_h;
    uint64_t zpos, alpha, blend;
    uint8_t *pixels;   // RGBA, width x height
    size_t x_zero;     // XRGB formats: pixels whose unused X byte is 0 (a display that wrongly took it as alpha hides them)
};

static uint64_t prop(int fd, uint32_t obj, const char *name, uint64_t def) {
    drmModeObjectProperties *props = drmModeObjectGetProperties(fd, obj, DRM_MODE_OBJECT_PLANE);
    uint64_t v = def;
    for (uint32_t i = 0; props && i < props->count_props; i++) {
        drmModePropertyRes *p = drmModeGetProperty(fd, props->props[i]);
        if (p && !strcmp(p->name, name))
            v = props->prop_values[i];
        drmModeFreeProperty(p);
    }
    drmModeFreeObjectProperties(props);
    return v;
}

static int write_png(const char *path, const uint8_t *rgba, uint32_t w, uint32_t h) {
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png_create_info_struct(png);
    if (setjmp(png_jmpbuf(png))) {
        fclose(f);
        return -1;
    }
    png_init_io(png, f);
    png_set_IHDR(png, info, w, h, 8, PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    for (uint32_t y = 0; y < h; y++)
        png_write_row(png, (png_bytep)(rgba + (size_t)y * w * 4));
    png_write_end(png, NULL);
    png_destroy_write_struct(&png, &info);
    fclose(f);
    return 0;
}

// Reads a linear 32-bit RGB framebuffer into RGBA; formats without alpha get alpha 255.
static int read_fb(int fd, struct plane *p, uint32_t handle) {
    int dfd;
    if (drmPrimeHandleToFD(fd, handle, DRM_CLOEXEC | DRM_RDWR, &dfd) && drmPrimeHandleToFD(fd, handle, DRM_CLOEXEC, &dfd)) {
        fprintf(stderr, "plane %u: PRIME export failed: %s\n", p->id, strerror(errno));
        return -1;
    }
    size_t size = (size_t)p->pitch * p->height;
    uint8_t *map = mmap(NULL, size, PROT_READ, MAP_SHARED, dfd, 0);
    if (map == MAP_FAILED) {
        fprintf(stderr, "plane %u: mmap failed: %s\n", p->id, strerror(errno));
        close(dfd);
        return -1;
    }
    int has_alpha = p->format == DRM_FORMAT_ARGB8888 || p->format == DRM_FORMAT_ABGR8888;
    int bgr = p->format == DRM_FORMAT_XBGR8888 || p->format == DRM_FORMAT_ABGR8888;
    p->pixels = malloc((size_t)p->width * p->height * 4);
    for (uint32_t y = 0; y < p->height; y++) {
        const uint8_t *row = map + (size_t)y * p->pitch;
        for (uint32_t x = 0; x < p->width; x++) {
            const uint8_t *s = row + x * 4;   // little endian: B G R A (or R G B A for the BGR formats)
            uint8_t *d = p->pixels + ((size_t)y * p->width + x) * 4;
            d[0] = bgr ? s[0] : s[2];
            d[1] = s[1];
            d[2] = bgr ? s[2] : s[0];
            d[3] = has_alpha ? s[3] : 255;
            p->x_zero += !has_alpha && s[3] == 0;
        }
    }
    munmap(map, size);
    close(dfd);
    return 0;
}

static int by_zpos(const void *a, const void *b) {
    const struct plane *x = a, *y = b;
    return x->zpos < y->zpos ? -1 : x->zpos > y->zpos;
}

// DE33 layer attribute registers (overlay 0 of each channel): what the hardware was told.
static void dump_registers(void) {
    int fd = open("/dev/mem", O_RDONLY | O_SYNC);
    if (fd < 0)
        return;
    const uint32_t base = 0x01100000;   // DE33 planes block (bus@1000000 + planes@100000)
    const int channels[] = {0, 1, 2, 6, 7, 8};
    for (unsigned i = 0; i < sizeof channels / sizeof *channels; i++) {
        uint32_t addr = base + 0x1000 + channels[i] * 0x20000;
        uint32_t *m = mmap(NULL, 0x1000, PROT_READ, MAP_SHARED, fd, addr);
        if (m == MAP_FAILED)
            continue;
        uint32_t v = m[0];
        if (v & 1)
            printf("register 0x%08x (channel %d %s): 0x%08x enabled, format %u, alpha mode %u, alpha 0x%02x\n", addr, channels[i],
                   channels[i] < 6 ? "VI" : "UI", v, (v >> 8) & 31, (v >> 1) & 3, v >> 24);
        munmap(m, 0x1000);
    }
    close(fd);
}

int main(int argc, char **argv) {
    const char *out = argc > 1 ? argv[1] : "/tmp/drmgrab";
    mkdir(out, 0755);
    int fd = -1;
    drmModeRes *res = NULL;
    for (int i = 0; i < 8 && !res; i++) {
        char path[32];
        snprintf(path, sizeof path, "/dev/dri/card%d", i);
        fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0)
            continue;
        res = drmModeGetResources(fd);
        if (!res)
            close(fd);
    }
    if (!res) {
        fprintf(stderr, "no KMS device\n");
        return 1;
    }
    drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
    drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1);

    uint32_t screen_w = 0, screen_h = 0;
    for (int i = 0; i < res->count_crtcs; i++) {
        drmModeCrtc *c = drmModeGetCrtc(fd, res->crtcs[i]);
        if (c && c->mode_valid) {
            screen_w = c->mode.hdisplay;
            screen_h = c->mode.vdisplay;
        }
        drmModeFreeCrtc(c);
    }

    drmModePlaneRes *pres = drmModeGetPlaneResources(fd);
    struct plane planes[16];
    int n = 0;
    for (uint32_t i = 0; pres && i < pres->count_planes && n < 16; i++) {
        drmModePlane *dp = drmModeGetPlane(fd, pres->planes[i]);
        if (!dp || !dp->fb_id) {
            drmModeFreePlane(dp);
            continue;
        }
        struct plane *p = &planes[n];
        memset(p, 0, sizeof *p);
        p->id = dp->plane_id;
        p->fb = dp->fb_id;
        drmModeFB2 *fb = drmModeGetFB2(fd, dp->fb_id);
        drmModeFreePlane(dp);
        if (!fb || !fb->handles[0]) {
            fprintf(stderr, "plane %u: no framebuffer handle (run as root)\n", p->id);
            drmModeFreeFB2(fb);
            continue;
        }
        p->format = fb->pixel_format;
        p->width = fb->width;
        p->height = fb->height;
        p->pitch = fb->pitches[0];
        p->modifier = fb->modifier;
        p->crtc_x = (int32_t)prop(fd, p->id, "CRTC_X", 0);
        p->crtc_y = (int32_t)prop(fd, p->id, "CRTC_Y", 0);
        p->crtc_w = prop(fd, p->id, "CRTC_W", p->width);
        p->crtc_h = prop(fd, p->id, "CRTC_H", p->height);
        p->src_x = prop(fd, p->id, "SRC_X", 0) >> 16;
        p->src_y = prop(fd, p->id, "SRC_Y", 0) >> 16;
        p->src_w = prop(fd, p->id, "SRC_W", (uint64_t)p->width << 16) >> 16;
        p->src_h = prop(fd, p->id, "SRC_H", (uint64_t)p->height << 16) >> 16;
        p->zpos = prop(fd, p->id, "zpos", 0);
        p->alpha = prop(fd, p->id, "alpha", 0xffff);
        p->blend = prop(fd, p->id, "pixel blend mode", 0);
        char fourcc[5] = {0};
        memcpy(fourcc, &p->format, 4);
        uint32_t handle = fb->handles[0];
        drmModeFreeFB2(fb);
        if (p->modifier != DRM_FORMAT_MOD_LINEAR && p->modifier != DRM_FORMAT_MOD_INVALID) {
            fprintf(stderr, "plane %u: modifier 0x%llx is not linear, skipped\n", p->id, (unsigned long long)p->modifier);
            continue;
        }
        if (read_fb(fd, p, handle))
            continue;
        size_t count = (size_t)p->width * p->height, transparent = 0, opaque = 0, black = 0;
        for (size_t k = 0; k < count; k++) {
            uint8_t *px = p->pixels + k * 4;
            transparent += px[3] == 0;
            opaque += px[3] == 255;
            black += px[0] < 8 && px[1] < 8 && px[2] < 8;
        }
        printf("plane %u: fb %u %s %ux%u pitch %u, src %ux%u+%u+%u -> crtc %ux%u%+d%+d, zpos %llu, alpha 0x%llx, blend %llu; "
               "alpha 0: %.1f %%, 255: %.1f %%, black rgb: %.1f %%, X byte 0: %.1f %%\n",
               p->id, p->fb, fourcc, p->width, p->height, p->pitch, p->src_w, p->src_h, p->src_x, p->src_y, p->crtc_w, p->crtc_h,
               p->crtc_x, p->crtc_y, (unsigned long long)p->zpos, (unsigned long long)p->alpha, (unsigned long long)p->blend,
               100.0 * transparent / count, 100.0 * opaque / count, 100.0 * black / count, 100.0 * p->x_zero / count);
        char path[512];
        snprintf(path, sizeof path, "%s/plane-%u.png", out, p->id);
        write_png(path, p->pixels, p->width, p->height);
        n++;
    }

    if (n && screen_w) {
        qsort(planes, n, sizeof *planes, by_zpos);
        uint8_t *canvas = calloc((size_t)screen_w * screen_h, 4);
        for (size_t k = 0; k < (size_t)screen_w * screen_h; k++)
            canvas[k * 4 + 3] = 255;
        for (int i = 0; i < n; i++) {
            struct plane *p = &planes[i];
            for (uint32_t y = 0; y < p->crtc_h; y++) {
                int sy = p->crtc_y + (int)y;
                if (sy < 0 || sy >= (int)screen_h)
                    continue;
                uint32_t py = p->src_y + (uint64_t)y * p->src_h / p->crtc_h;
                for (uint32_t x = 0; x < p->crtc_w; x++) {
                    int sx = p->crtc_x + (int)x;
                    if (sx < 0 || sx >= (int)screen_w)
                        continue;
                    uint32_t px = p->src_x + (uint64_t)x * p->src_w / p->crtc_w;
                    const uint8_t *s = p->pixels + ((size_t)py * p->width + px) * 4;
                    uint8_t *d = canvas + ((size_t)sy * screen_w + sx) * 4;
                    uint32_t a = s[3] * (p->alpha >> 8) / 255;
                    for (int c = 0; c < 3; c++)
                        d[c] = (uint8_t)((s[c] * a + d[c] * (255 - a)) / 255);
                }
            }
        }
        char path[512];
        snprintf(path, sizeof path, "%s/composite.png", out);
        write_png(path, canvas, screen_w, screen_h);
        printf("composite %ux%u: %s (the planes blended in zpos order, as the display should show them)\n", screen_w, screen_h, path);
    }
    dump_registers();
    return n ? 0 : 1;
}
