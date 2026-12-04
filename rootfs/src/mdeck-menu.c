/* Pad-driven screens for the preflight menu (mdeck-preflight), drawn straight on the display through KMS early in boot, before any X server,
 * gamescope or Steam runs.
 *
 * List mode (default): a list read from stdin, one "id<TAB>label" per line. D-pad or left stick moves, A / Start picks, B asks for the way out
 * ("back"). It prints the chosen id on stdout. With -s SECONDS it counts down and picks the item at -d INDEX when the time is up; any button
 * press stops the countdown. A list longer than the screen scrolls. -m FILE shows a text file above the list.
 *   mdeck-menu [-t title] [-s seconds] [-d default index] [-i first highlighted index] [-m message-file] [-l live-labels-file] < items
 *
 * Keyboard mode (-k): an on-screen keyboard. D-pad or left stick moves, A types the key, B deletes (on an empty field it cancels), Y types a
 * space, X switches capitals, L1 / R1 switch to symbols, Start finishes. It prints the text on stdout, or exits 1 when cancelled (Select).
 * -p masks the text (a password) but for its last character.
 *   mdeck-menu -k [-p] [-t title] [-m message-file]
 *
 * Wait mode (-w): the title and message alone, until the process is killed (a scan or a connection under way).
 *   mdeck-menu -w [-t title] [-m message-file]
 *
 * -l FILE (list mode) holds live labels, "id<TAB>label" per line: when it changes, those items are relabelled on screen (Wi-Fi joining).
 *
 * It draws on the framebuffer console (/dev/fb0), which keeps the picture between one screen and the next, turned by the panel's KMS
 * "panel orientation" property (MDECK_ROTATE=normal|left|right|inverted overrides it); the console is put in graphics mode so that kernel
 * messages do not draw over it. It runs as root before the session. MDECK_MENU_OUT=FILE draws into FILE (a 640x480 PPM) instead (tests).
 * The pad is read straight from evdev; keyboards work the same way (arrows, Enter, Backspace, Esc). MDECK_MENU_KEYS="right a start" plays
 * those presses before reading any device (tests).
 *
 * Over Steam (MDECK_MENU_OVERLAY=1, the FEX overlay): the same screens in a window on $DISPLAY marked GAMESCOPE_EXTERNAL_OVERLAY, which
 * gamescope draws on top of everything; presses then come as words ("up a") from MDECK_MENU_KEYPIPE, a pipe fed from InputPlumber's
 * intercepted input, and the menu cancels when that pipe closes. */
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <sys/stat.h>
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <linux/input.h>
#include <poll.h>
#include <stdint.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define MAX_ITEMS 48
#define MAX_PADS 16
#define MAX_TEXT 128
#define BITS(n) (((n) + 7) / 8)

enum { A_NONE, A_UP, A_DOWN, A_LEFT, A_RIGHT, A_PICK, A_BACK, A_SPACE, A_SHIFT, A_PAGE, A_DONE, A_CANCEL };

struct item { char id[256], label[160]; };

static struct item items[MAX_ITEMS];
static int nitems;

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static int bit(const unsigned char *bits, int n) { return bits[n / 8] >> (n % 8) & 1; }

/* fb_open puts the active VT in graphics mode. Restore it before the next
 * session takes the display; some H700 display drivers otherwise keep the
 * console blank when Xorg or gamescope starts after the preflight menu. */
static int console_tty = -1;

static void restore_console(void)
{
    if (console_tty >= 0) {
        ioctl(console_tty, KDSETMODE, KD_TEXT);
        close(console_tty);
        console_tty = -1;
    }
}

static void restore_console_signal(int sig)
{
    restore_console();
    _exit(128 + sig);
}

/* ---- input ---- */

struct pads {
    int fd[MAX_PADS], n;
    int xmin[MAX_PADS], xmax[MAX_PADS], ymin[MAX_PADS], ymax[MAX_PADS];
    int hold_x, hold_y;
    long next_repeat;
    char *script;
    int pipe;  // MDECK_MENU_KEYPIPE
};

/* Event devices that can drive a menu: a pad (A button) or a keyboard (arrows and Enter). */
static void open_pads(struct pads *p)
{
    memset(p, 0, sizeof *p);
    for (int i = 0; i < 32 && p->n < MAX_PADS; i++) {
        char path[64];
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned char keys[BITS(KEY_MAX + 1)];
        memset(keys, 0, sizeof keys);
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
        if (!bit(keys, BTN_SOUTH) && !(bit(keys, KEY_UP) && bit(keys, KEY_ENTER))) {
            close(fd);
            continue;
        }
        int k = p->n++;
        struct input_absinfo ai;
        p->fd[k] = fd;
        p->xmin[k] = p->ymin[k] = -1, p->xmax[k] = p->ymax[k] = 1;
        if (ioctl(fd, EVIOCGABS(ABS_X), &ai) == 0) p->xmin[k] = ai.minimum, p->xmax[k] = ai.maximum;
        if (ioctl(fd, EVIOCGABS(ABS_Y), &ai) == 0) p->ymin[k] = ai.minimum, p->ymax[k] = ai.maximum;
    }
    const char *s = getenv("MDECK_MENU_KEYS");
    p->script = strdup(s ? s : "");
    const char *kp = getenv("MDECK_MENU_KEYPIPE");
    p->pipe = kp ? open(kp, O_RDONLY | O_NONBLOCK | O_CLOEXEC) : -1;
}

static int stick_dir(int value, int min, int max)
{
    int range = max - min, mid = min + range / 2;
    return value < mid - range / 4 ? -1 : value > mid + range / 4 ? 1 : 0;
}

static int script_action(struct pads *p)
{
    static const struct { const char *name; int action; } names[] = {
        { "up", A_UP }, { "down", A_DOWN }, { "left", A_LEFT }, { "right", A_RIGHT }, { "a", A_PICK }, { "b", A_BACK },
        { "y", A_SPACE }, { "x", A_SHIFT }, { "lb", A_PAGE }, { "rb", A_PAGE }, { "start", A_DONE }, { "select", A_CANCEL },
    };
    char *tok = p->script;
    while (*tok == ' ') tok++;
    if (!*tok) return -1;
    char *end = strchr(tok, ' ');
    if (end) *end = 0;
    int a = A_NONE;
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (!strcmp(tok, names[i].name)) a = names[i].action;
    if (end) memmove(p->script, end + 1, strlen(end + 1) + 1);
    else p->script[0] = 0;
    return a;
}

/* Waits up to timeout_ms for input; fills acts with what was pressed. *touched is set by any button or stick movement. */
static int read_actions(struct pads *p, int timeout_ms, int *acts, int max, int *touched)
{
    int n = 0;
    *touched = 0;
    if (p->script && p->script[0]) {
        int a = script_action(p);
        if (a >= 0) {
            usleep(50000);
            *touched = 1;
            if (a != A_NONE) acts[n++] = a;
            return n;
        }
    }
    struct pollfd pf[MAX_PADS + 1];
    for (int i = 0; i < p->n; i++) pf[i] = (struct pollfd){ p->fd[i], POLLIN, 0 };
    pf[p->n] = (struct pollfd){ p->pipe, POLLIN, 0 };
    poll(pf, p->n + 1, timeout_ms);
    if (p->pipe >= 0 && pf[p->n].revents) {
        char buf[256];
        ssize_t r = read(p->pipe, buf, sizeof buf - 1);
        if (r > 0) {
            buf[r] = 0;
            for (char *c = buf; *c; c++)
                if (*c == '\n') *c = ' ';
            size_t len = strlen(p->script);
            p->script = realloc(p->script, len + r + 2);
            p->script[len] = ' ';
            strcpy(p->script + len + 1, buf);
            return n;
        }
        if (r == 0) {  // whoever fed the presses is gone: nothing can answer this menu any more
            close(p->pipe), p->pipe = -1;
            acts[n++] = A_CANCEL;
            return n;
        }
    }
    for (int i = 0; i < p->n; i++) {
        struct input_event ev[32];
        ssize_t r;
        while ((r = read(p->fd[i], ev, sizeof ev)) > 0) {
            for (size_t k = 0; k < (size_t)r / sizeof ev[0]; k++) {
                int a = A_NONE;
                if (ev[k].type == EV_KEY && ev[k].value >= 1) {
                    *touched = 1;
                    int first = ev[k].value == 1;
                    switch (ev[k].code) {
                    case KEY_UP: case BTN_DPAD_UP: a = A_UP; break;
                    case KEY_DOWN: case BTN_DPAD_DOWN: a = A_DOWN; break;
                    case KEY_LEFT: case BTN_DPAD_LEFT: a = A_LEFT; break;
                    case KEY_RIGHT: case BTN_DPAD_RIGHT: a = A_RIGHT; break;
                    case KEY_ENTER: case BTN_SOUTH: if (first) a = A_PICK; break;
                    case KEY_BACKSPACE: case BTN_EAST: a = A_BACK; break;
                    case KEY_SPACE: case BTN_WEST: if (first) a = A_SPACE; break;
                    case KEY_LEFTSHIFT: case KEY_CAPSLOCK: case BTN_NORTH: if (first) a = A_SHIFT; break;
                    case KEY_TAB: case BTN_TL: case BTN_TR: if (first) a = A_PAGE; break;
                    case BTN_START: if (first) a = A_DONE; break;
                    case KEY_ESC: if (first) a = A_BACK; break;
                    case BTN_SELECT: if (first) a = A_CANCEL; break;
                    }
                } else if (ev[k].type == EV_ABS && (ev[k].code == ABS_HAT0Y || ev[k].code == ABS_HAT0X) && ev[k].value) {
                    *touched = 1;
                    a = ev[k].code == ABS_HAT0Y ? (ev[k].value < 0 ? A_UP : A_DOWN) : (ev[k].value < 0 ? A_LEFT : A_RIGHT);
                } else if (ev[k].type == EV_ABS && (ev[k].code == ABS_X || ev[k].code == ABS_Y)) {
                    int y = ev[k].code == ABS_Y;
                    int dir = y ? stick_dir(ev[k].value, p->ymin[i], p->ymax[i]) : stick_dir(ev[k].value, p->xmin[i], p->xmax[i]);
                    int *hold = y ? &p->hold_y : &p->hold_x;
                    if (dir != *hold) {
                        *hold = dir;
                        p->next_repeat = now_ms() + 350;
                        if (dir) {
                            *touched = 1;
                            a = y ? (dir < 0 ? A_UP : A_DOWN) : (dir < 0 ? A_LEFT : A_RIGHT);
                        }
                    }
                }
                if (a != A_NONE && n < max) acts[n++] = a;
            }
        }
    }
    if ((p->hold_x || p->hold_y) && now_ms() >= p->next_repeat && n < max) {
        acts[n++] = p->hold_y ? (p->hold_y < 0 ? A_UP : A_DOWN) : (p->hold_x < 0 ? A_LEFT : A_RIGHT);
        p->next_repeat = now_ms() + 120;
    }
    return n;
}

/* ---- drawing: a software canvas, shown on a KMS dumb buffer ---- */

enum { BG = 0x101418, FG = 0xf0f0f0, DIM = 0x9aa3ad, FIELD = 0x2a313a, MARK = 0xf0b030 };

struct font { FT_Face face; int ascent, descent, height; };

struct ui {
    uint32_t *px;         // the canvas, w x h as the user sees it
    int w, h, margin;
    struct font big, font, small;
    const char *out;      // MDECK_MENU_OUT
    int rot;              // 0 normal, 1 upside down, 2 left side up, 3 right side up
    uint32_t *map;        // the framebuffer
    int pw, ph, pitch;    // the panel's own size
    Display *dpy;         // MDECK_MENU_OVERLAY: the window over Steam instead of the framebuffer
    Window win;
    GC gc;
    XImage *img;
};

static FT_Library ft;

static void font_open(struct font *f, const char *pattern, int px)
{
    FcPattern *pat = FcNameParse((const FcChar8 *)pattern), *match;
    FcResult res;
    FcConfigSubstitute(NULL, pat, FcMatchPattern);
    FcDefaultSubstitute(pat);
    match = FcFontMatch(NULL, pat, &res);
    FcChar8 *file = NULL;
    if (!match || FcPatternGetString(match, FC_FILE, 0, &file) != FcResultMatch || FT_New_Face(ft, (const char *)file, 0, &f->face)) {
        fprintf(stderr, "mdeck-menu: no font for %s\n", pattern);
        exit(1);
    }
    FT_Set_Pixel_Sizes(f->face, 0, px);
    f->ascent = f->face->size->metrics.ascender >> 6;
    f->descent = -(f->face->size->metrics.descender >> 6);
    f->height = f->face->size->metrics.height >> 6;
    FcPatternDestroy(match);
    FcPatternDestroy(pat);
}

/* The "panel orientation" of the first connected KMS connector (0 when there is none). */
static int panel_orientation(void)
{
    int rot = 0;
    for (int c = 0; c < 4; c++) {
        char path[32];
        snprintf(path, sizeof path, "/dev/dri/card%d", c);
        int fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        drmModeRes *res = drmModeGetResources(fd);
        for (int i = 0; res && i < res->count_connectors; i++) {
            drmModeConnector *conn = drmModeGetConnector(fd, res->connectors[i]);
            int connected = conn && conn->connection == DRM_MODE_CONNECTED;
            drmModeObjectProperties *props = connected ? drmModeObjectGetProperties(fd, conn->connector_id, DRM_MODE_OBJECT_CONNECTOR) : NULL;
            for (uint32_t k = 0; props && k < props->count_props; k++) {
                drmModePropertyRes *pr = drmModeGetProperty(fd, props->props[k]);
                if (pr && !strcmp(pr->name, "panel orientation")) rot = (int)props->prop_values[k];
                drmModeFreeProperty(pr);
            }
            drmModeFreeObjectProperties(props);
            drmModeFreeConnector(conn);
            if (connected) {
                drmModeFreeResources(res);
                close(fd);
                return rot;
            }
        }
        if (res) drmModeFreeResources(res);
        close(fd);
    }
    return rot;
}

static int fb_open(struct ui *u)
{
    int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    if (fd < 0 || ioctl(fd, FBIOGET_VSCREENINFO, &var) || ioctl(fd, FBIOGET_FSCREENINFO, &fix) || var.bits_per_pixel != 32) return -1;
    u->map = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (u->map == MAP_FAILED) return -1;
    u->map += var.yoffset * (fix.line_length / 4) + var.xoffset;
    u->pw = var.xres, u->ph = var.yres, u->pitch = fix.line_length / 4;
    // the console's text and cursor stay off the screen (kernel messages included) until the session takes the display
    console_tty = open("/dev/tty0", O_RDWR | O_CLOEXEC);
    if (console_tty >= 0) {
        if (ioctl(console_tty, KDSETMODE, KD_GRAPHICS)) {
            close(console_tty);
            console_tty = -1;
        } else {
            atexit(restore_console);
            signal(SIGINT, restore_console_signal);
            signal(SIGTERM, restore_console_signal);
            signal(SIGHUP, restore_console_signal);
        }
    }
    return 0;
}

/* A window over Steam: gamescope draws a window marked GAMESCOPE_EXTERNAL_OVERLAY on top of everything (as mangoapp's) and turns it with
 * the panel itself. */
static int x_open(struct ui *u)
{
    u->dpy = XOpenDisplay(NULL);
    if (!u->dpy) return -1;
    int scr = DefaultScreen(u->dpy);
    u->pw = DisplayWidth(u->dpy, scr), u->ph = DisplayHeight(u->dpy, scr);
    XSetWindowAttributes attr = { .background_pixel = BG };
    u->win = XCreateWindow(u->dpy, RootWindow(u->dpy, scr), 0, 0, u->pw, u->ph, 0, CopyFromParent, InputOutput, CopyFromParent, CWBackPixel,
                           &attr);
    unsigned long one = 1;
    XChangeProperty(u->dpy, u->win, XInternAtom(u->dpy, "GAMESCOPE_EXTERNAL_OVERLAY", False), XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&one, 1);
    XMapRaised(u->dpy, u->win);
    u->gc = XCreateGC(u->dpy, u->win, 0, NULL);
    return 0;
}

static void ui_open(struct ui *u)
{
    memset(u, 0, sizeof *u);
    u->out = getenv("MDECK_MENU_OUT");
    const char *ov = getenv("MDECK_MENU_OVERLAY");
    if (u->out) {
        u->pw = 640, u->ph = 480;
    } else if (ov && !strcmp(ov, "1")) {
        if (x_open(u)) {
            fprintf(stderr, "mdeck-menu: no X display\n");
            exit(1);
        }
    } else if (fb_open(u)) {
        fprintf(stderr, "mdeck-menu: no framebuffer\n");
        exit(1);
    } else {
        u->rot = panel_orientation();
    }
    const char *r = getenv("MDECK_ROTATE");
    if (r && *r) u->rot = !strcmp(r, "inverted") ? 1 : !strcmp(r, "left") ? 2 : !strcmp(r, "right") ? 3 : 0;
    u->w = u->rot >= 2 ? u->ph : u->pw, u->h = u->rot >= 2 ? u->pw : u->ph, u->margin = u->w / 16;
    u->px = calloc((size_t)u->w * u->h, 4);
    if (u->dpy) {
        int scr = DefaultScreen(u->dpy);
        u->img = XCreateImage(u->dpy, DefaultVisual(u->dpy, scr), DefaultDepth(u->dpy, scr), ZPixmap, 0, (char *)u->px, u->w, u->h, 32,
                              u->w * 4);
    }
    FcInit();
    FT_Init_FreeType(&ft);
    int px = u->h / 22 < 14 ? 14 : u->h / 22;
    font_open(&u->font, "DejaVu Sans", px);
    font_open(&u->big, "DejaVu Sans:bold", px * 3 / 2);
    font_open(&u->small, "DejaVu Sans", px * 3 / 4);
}

/* The canvas onto the panel, turned the way the panel is mounted. */
static void present(struct ui *u)
{
    if (u->out) {
        FILE *f = fopen(u->out, "wb");
        if (!f) return;
        fprintf(f, "P6\n%d %d\n255\n", u->w, u->h);
        for (int i = 0; i < u->w * u->h; i++) {
            unsigned char rgb[3] = { u->px[i] >> 16, u->px[i] >> 8, u->px[i] };
            fwrite(rgb, 1, 3, f);
        }
        fclose(f);
        return;
    }
    if (u->dpy) {
        while (XPending(u->dpy)) {
            XEvent ev;
            XNextEvent(u->dpy, &ev);
        }
        XPutImage(u->dpy, u->win, u->gc, u->img, 0, 0, 0, 0, u->w, u->h);
        XFlush(u->dpy);
        return;
    }
    for (int y = 0; y < u->h; y++)
        for (int x = 0; x < u->w; x++) {
            int X = x, Y = y;
            switch (u->rot) {
            case 1: X = u->pw - 1 - x, Y = u->ph - 1 - y; break;
            case 2: X = y, Y = u->ph - 1 - x; break;
            case 3: X = u->pw - 1 - y, Y = x; break;
            }
            u->map[Y * u->pitch + X] = u->px[y * u->w + x];
        }
}

static void fill(struct ui *u, uint32_t color, int x, int y, int w, int h)
{
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > u->w) w = u->w - x;
    if (y + h > u->h) h = u->h - y;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) u->px[(y + j) * u->w + x + i] = color;
}

/* The next code point of UTF-8 text, or 0 at its end. */
static uint32_t next_cp(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    if (!*p) return 0;
    uint32_t c = *p++;
    int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (more) c &= 0x3f >> more;
    for (; more && (*p & 0xc0) == 0x80; more--) c = c << 6 | (*p++ & 0x3f);
    *s = (const char *)p;
    return c;
}

static int text_width(struct ui *u, struct font *f, const char *s)
{
    (void)u;
    int w = 0;
    for (uint32_t c; (c = next_cp(&s));)
        if (!FT_Load_Char(f->face, c, FT_LOAD_DEFAULT)) w += f->face->glyph->advance.x >> 6;
    return w;
}

/* s with its baseline at y */
static void text(struct ui *u, struct font *f, uint32_t color, int x, int y, const char *s)
{
    for (uint32_t c; (c = next_cp(&s));) {
        if (FT_Load_Char(f->face, c, FT_LOAD_RENDER)) continue;
        FT_GlyphSlot g = f->face->glyph;
        for (unsigned j = 0; j < g->bitmap.rows; j++)
            for (unsigned i = 0; i < g->bitmap.width; i++) {
                int px = x + g->bitmap_left + (int)i, py = y - g->bitmap_top + (int)j;
                unsigned a = g->bitmap.buffer[j * g->bitmap.pitch + i];
                if (!a || px < 0 || py < 0 || px >= u->w || py >= u->h) continue;
                uint32_t d = u->px[py * u->w + px], o = 0;
                for (int sh = 0; sh < 24; sh += 8)
                    o |= ((((color >> sh) & 255) * a + ((d >> sh) & 255) * (255 - a)) / 255) << sh;
                u->px[py * u->w + px] = o;
            }
        x += g->advance.x >> 6;
    }
}

/* Background, title and message; returns the y below them. */
static int header(struct ui *u, const char *title, const char *msg)
{
    fill(u, BG, 0, 0, u->w, u->h);
    int y = u->margin / 2 + u->big.ascent;
    text(u, &u->big, FG, u->margin, y, title);
    y += u->big.descent + u->font.height / 2;
    if (msg && msg[0]) {
        char buf[1024];
        snprintf(buf, sizeof buf, "%s", msg);
        int room = u->w - 2 * u->margin;
        for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
            /* greedy word wrap; a single word wider than the screen gets a line of its own */
            char *p = line;
            while (*p) {
                char *end = p, *fit = NULL;
                for (;;) {
                    char *next = end;
                    while (*next == ' ') next++;
                    while (*next && *next != ' ') next++;
                    char c = *next;
                    *next = 0;
                    int w = text_width(u, &u->font, p);
                    *next = c;
                    if (w > room && fit) break;
                    fit = next;
                    if (!*next || w > room) break;
                    end = next;
                }
                char c = *fit;
                *fit = 0;
                y += u->font.height;
                text(u, &u->font, DIM, u->margin, y, p);
                *fit = c;
                p = fit;
                while (*p == ' ') p++;
            }
        }
        y += u->font.height / 2;
    }
    return y;
}

/* s cut to fit in room pixels, with an ellipsis */
static const char *fitted(struct ui *u, struct font *f, const char *s, int room, char *buf, size_t size)
{
    if (text_width(u, f, s) <= room) return s;
    size_t n = strlen(s);
    if (n >= size - 4) n = size - 4;
    for (; n > 0; n--) {
        if ((s[n] & 0xc0) == 0x80) continue;  // not inside a UTF-8 sequence
        memcpy(buf, s, n);
        strcpy(buf + n, "\xe2\x80\xa6");
        if (text_width(u, f, buf) <= room) return buf;
    }
    return "";
}

static void footer(struct ui *u, const char *s)
{
    int room = u->w - 2 * u->margin;
    struct font *f = text_width(u, &u->font, s) <= room ? &u->font : &u->small;
    char buf[256];
    text(u, f, DIM, u->margin, u->h - u->margin / 2, fitted(u, f, s, room, buf, sizeof buf));
    present(u);
}

/* ---- list mode ---- */

static int list_top;
static const char *live_file;

/* Relabels the items named in live_file when it changed since the last look; returns 1 when a label changed. */
static int reload_live(void)
{
    static struct timespec seen;
    struct stat st;
    if (!live_file || stat(live_file, &st) || (st.st_mtim.tv_sec == seen.tv_sec && st.st_mtim.tv_nsec == seen.tv_nsec)) return 0;
    seen = st.st_mtim;
    FILE *f = fopen(live_file, "r");
    if (!f) return 0;
    char line[256];
    int changed = 0;
    while (fgets(line, sizeof line, f)) {
        char *tab = strchr(line, '\t');
        line[strcspn(line, "\n")] = 0;
        if (!tab) continue;
        *tab = 0;
        for (int i = 0; i < nitems; i++)
            if (!strcmp(items[i].id, line) && strcmp(items[i].label, tab + 1)) {
                snprintf(items[i].label, sizeof items[i].label, "%s", tab + 1);
                changed = 1;
            }
    }
    fclose(f);
    return changed;
}

static void draw_list(struct ui *u, int sel, const char *title, const char *msg, int countdown)
{
    int y = header(u, title, msg);
    int rh = u->font.height * 14 / 10, bottom = u->h - u->margin / 2 - u->font.height;
    int rows = (bottom - y) / rh;
    if (rows < 1) rows = 1;
    if (sel < list_top) list_top = sel;
    if (sel >= list_top + rows) list_top = sel - rows + 1;
    for (int i = list_top; i < nitems && i < list_top + rows; i++) {
        int top = y + (i - list_top) * rh;
        if (i == sel) fill(u, MARK, u->margin / 2, top, u->w - u->margin, rh - 3);
        char buf[512];
        text(u, &u->font, i == sel ? BG : FG, u->margin, top + (rh + u->font.ascent - u->font.descent) / 2 - 1,
             fitted(u, &u->font, items[i].label, u->w - 2 * u->margin, buf, sizeof buf));
    }
    if (list_top > 0) text(u, &u->font, DIM, u->w - u->margin, y - 2, "\xe2\x96\xb2");
    if (list_top + rows < nitems) text(u, &u->font, DIM, u->w - u->margin, y + rows * rh, "\xe2\x96\xbc");
    char foot[160];
    if (countdown >= 0) snprintf(foot, sizeof foot, "Continuing in %d s. Press any button to stay here.", countdown);
    else snprintf(foot, sizeof foot, "D-pad: move    A: choose    B: back");
    footer(u, foot);
}

static int run_list(struct ui *u, struct pads *p, const char *title, const char *msg, int seconds, int def, int first)
{
    if (def < 0 || def >= nitems) def = 0;
    int sel = first >= 0 && first < nitems ? first : def, counting = seconds > 0, redraw = 1;
    long deadline = now_ms() + seconds * 1000L, last_shown = -1;
    for (;;) {
        int left = counting ? (int)((deadline - now_ms() + 999) / 1000) : -1;
        if (counting && left <= 0) {
            printf("%s\n", items[def].id);
            return 0;
        }
        if (reload_live()) redraw = 1;
        if (redraw || left != last_shown) {
            draw_list(u, sel, title, msg, left);
            last_shown = left, redraw = 0;
        }
        int acts[64], touched, n = read_actions(p, 100, acts, 64, &touched);
        if (touched && counting) {  // the first press only stops the countdown
            counting = 0, redraw = 1;
            continue;
        }
        for (int i = 0; i < n; i++) {
            switch (acts[i]) {
            case A_UP: sel = (sel - 1 + nitems) % nitems; redraw = 1; break;
            case A_DOWN: sel = (sel + 1) % nitems; redraw = 1; break;
            case A_PICK: case A_DONE: printf("%s\n", items[sel].id); return 0;
            case A_BACK: case A_CANCEL: printf("back\n"); return 0;
            }
        }
    }
}

/* ---- keyboard mode ---- */

enum { K_CHAR, K_SHIFT, K_PAGE, K_SPACE, K_DEL, K_DONE };
struct key { int kind, col, width; char ch[8]; const char *label; };

#define ROWS 5
static const char *pages[3][4] = {
    { "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm._@" },
    { "1234567890", "QWERTYUIOP", "ASDFGHJKL_", "ZXCVBNM,?!" },
    { "`~!@#$%^&*", "()-_=+[]{}", "\\|;:'\",.<>", "/?" },
};

static int build_row(int page, int row, struct key *out)
{
    if (row < 4) {
        const char *s = pages[page][row];
        int n = 0;
        for (; s[n]; n++) out[n] = (struct key){ K_CHAR, n, 1, { s[n], 0 }, NULL };
        return n;
    }
    out[0] = (struct key){ K_SHIFT, 0, 2, "", page == 1 ? "abc" : "ABC" };
    out[1] = (struct key){ K_PAGE, 2, 2, "", page == 2 ? "abc" : "#+=" };
    out[2] = (struct key){ K_SPACE, 4, 2, "", "Space" };
    out[3] = (struct key){ K_DEL, 6, 2, "", "Del" };
    out[4] = (struct key){ K_DONE, 8, 2, "", "Done" };
    return 5;
}

static void draw_keyboard(struct ui *u, int page, int row, int idx, const char *title, const char *msg, const char *typed, int mask)
{
    int y = header(u, title, msg);
    /* the field */
    char shown[MAX_TEXT * 3 + 8] = "";
    size_t len = strlen(typed);
    if (mask) {
        for (size_t i = 0; i + 1 < len; i++) strcat(shown, "\xe2\x80\xa2");
        if (len) strncat(shown, typed + len - 1, 1);
    } else {
        snprintf(shown, sizeof shown, "%s", typed);
    }
    strcat(shown, "_");
    int fh = u->font.height * 16 / 10;
    fill(u, FIELD, u->margin / 2, y, u->w - u->margin, fh);
    int tw = text_width(u, &u->font, shown), room = u->w - 2 * u->margin, tx = u->margin;
    if (tw > room) tx -= tw - room;  // the end of a long text stays in view
    text(u, &u->font, FG, tx, y + (fh + u->font.ascent - u->font.descent) / 2, shown);
    fill(u, BG, 0, y, u->margin / 2, fh);
    fill(u, BG, u->w - u->margin / 2, y, u->margin / 2, fh);
    y += fh + u->font.height / 2;
    /* the keys */
    int bottom = u->h - u->margin / 2 - u->font.height * 3 / 2;
    int kw = (u->w - u->margin) / 10, kh = (bottom - y) / ROWS, gap = 3;
    if (kh > kw) kh = kw;
    int x0 = u->margin / 2;
    for (int r = 0; r < ROWS; r++) {
        struct key keys[10];
        int n = build_row(page, r, keys);
        for (int k = 0; k < n; k++) {
            int kx = x0 + keys[k].col * kw, ky = y + r * kh, sel = r == row && k == idx;
            fill(u, sel ? MARK : FIELD, kx, ky, keys[k].width * kw - gap, kh - gap);
            const char *label = keys[k].kind == K_CHAR ? keys[k].ch : keys[k].label;
            int lw = text_width(u, &u->font, label);
            text(u, &u->font, sel ? BG : FG, kx + (keys[k].width * kw - gap - lw) / 2, ky + (kh - gap + u->font.ascent - u->font.descent) / 2,
                 label);
        }
    }
    footer(u, "A: type  B: delete  Y: space  X: caps  L/R: symbols  Start: done");
}

/* The key of the row whose middle is nearest to column position mid (in half columns). */
static int nearest(int page, int row, int mid)
{
    struct key keys[10];
    int n = build_row(page, row, keys), best = 0, bd = 1 << 30;
    for (int k = 0; k < n; k++) {
        int d = abs(keys[k].col * 2 + keys[k].width - mid);
        if (d < bd) bd = d, best = k;
    }
    return best;
}

static int run_keyboard(struct ui *u, struct pads *p, const char *title, const char *msg, int mask)
{
    char typed[MAX_TEXT + 1] = "";
    int page = 0, row = 1, idx = 0, redraw = 1;
    for (;;) {
        if (redraw) {
            draw_keyboard(u, page, row, idx, title, msg, typed, mask);
            redraw = 0;
        }
        int acts[64], touched, n = read_actions(p, 100, acts, 64, &touched);
        for (int i = 0; i < n; i++) {
            struct key keys[10];
            int cnt = build_row(page, row, keys), mid = keys[idx].col * 2 + keys[idx].width;
            size_t len = strlen(typed);
            int kind = acts[i] == A_PICK ? keys[idx].kind : -1;
            redraw = 1;
            switch (acts[i]) {
            case A_LEFT: idx = (idx - 1 + cnt) % cnt; break;
            case A_RIGHT: idx = (idx + 1) % cnt; break;
            case A_UP: row = (row - 1 + ROWS) % ROWS; idx = nearest(page, row, mid); break;
            case A_DOWN: row = (row + 1) % ROWS; idx = nearest(page, row, mid); break;
            case A_SHIFT: kind = K_SHIFT; break;
            case A_PAGE: kind = K_PAGE; break;
            case A_SPACE: kind = K_SPACE; break;
            case A_BACK:
                if (!len) return 1;
                kind = K_DEL;
                break;
            case A_DONE: kind = K_DONE; break;
            case A_CANCEL: return 1;
            }
            switch (kind) {
            case K_CHAR: if (len < MAX_TEXT) strcat(typed, keys[idx].ch); break;
            case K_SPACE: if (len < MAX_TEXT) strcat(typed, " "); break;
            case K_DEL: if (len) typed[len - 1] = 0; break;
            case K_SHIFT: page = page == 1 ? 0 : 1; break;
            case K_PAGE: page = page == 2 ? 0 : 2; break;
            case K_DONE: printf("%s\n", typed); return 0;
            }
            if (kind == K_SHIFT || kind == K_PAGE) {
                int c = build_row(page, row, keys);
                if (idx >= c) idx = c - 1;
            }
        }
    }
}

int main(int argc, char **argv)
{
    const char *title = "MicroDeck", *msgfile = NULL;
    int seconds = 0, def = 0, first = -1, keyboard = 0, mask = 0, wait = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-k")) keyboard = 1;
        else if (!strcmp(argv[i], "-w")) wait = 1;
        else if (!strcmp(argv[i], "-p")) mask = 1;
        else if (i + 1 >= argc) break;
        else if (!strcmp(argv[i], "-t")) title = argv[++i];
        else if (!strcmp(argv[i], "-s")) seconds = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-d")) def = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-i")) first = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-m")) msgfile = argv[++i];
        else if (!strcmp(argv[i], "-l")) live_file = argv[++i];
    }
    if (!keyboard && !wait) {
        char line[256];
        while (nitems < MAX_ITEMS && fgets(line, sizeof line, stdin)) {
            char *tab = strchr(line, '\t');
            line[strcspn(line, "\n")] = 0;
            if (!tab) continue;
            *tab = 0;
            snprintf(items[nitems].id, sizeof items[nitems].id, "%s", line);
            snprintf(items[nitems].label, sizeof items[nitems].label, "%s", tab + 1);
            nitems++;
        }
        if (!nitems) return 1;
    }
    char msg[1024] = "";
    if (msgfile) {
        FILE *f = fopen(msgfile, "r");
        if (f) {
            size_t n = fread(msg, 1, sizeof msg - 1, f);
            msg[n] = 0;
            fclose(f);
        }
    }
    struct ui u;
    struct pads p;
    ui_open(&u);
    if (wait) {
        header(&u, title, msg);
        footer(&u, "");
        for (;;) pause();
    }
    open_pads(&p);
    return keyboard ? run_keyboard(&u, &p, title, msg, mask) : run_list(&u, &p, title, msg, seconds, def, first);
}
