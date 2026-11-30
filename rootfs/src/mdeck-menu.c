/* Pad-driven screens for the preflight menu (mdeck-preflight), drawn full-screen before any window manager or Steam runs.
 *
 * List mode (default): a list read from stdin, one "id<TAB>label" per line. D-pad or left stick moves, A / Start picks, B asks for the way out
 * ("back"). It prints the chosen id on stdout. With -s SECONDS it counts down and picks the item at -d INDEX when the time is up; any button
 * press stops the countdown. A list longer than the screen scrolls. -m FILE shows a text file above the list.
 *   mdeck-menu [-t title] [-s seconds] [-d default index] [-i first highlighted index] [-m message-file] < items
 *
 * Keyboard mode (-k): an on-screen keyboard. D-pad or left stick moves, A types the key, B deletes (on an empty field it cancels), Y types a
 * space, X switches capitals, L1 / R1 switch to symbols, Start finishes. It prints the text on stdout, or exits 1 when cancelled (Select).
 * -p masks the text (a password) but for its last character.
 *   mdeck-menu -k [-p] [-t title] [-m message-file]
 *
 * Wait mode (-w): the title and message alone, until the process is killed (a scan or a connection under way).
 *   mdeck-menu -w [-t title] [-m message-file]
 *
 * The pad is read straight from evdev; keyboards work the same way (arrows, Enter, Backspace, Esc). MDECK_MENU_KEYS="right a start" plays those
 * presses before reading any device (tests). */
#include <X11/Xlib.h>
#include <X11/Xft/Xft.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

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

/* ---- input ---- */

struct pads {
    int fd[MAX_PADS], n;
    int xmin[MAX_PADS], xmax[MAX_PADS], ymin[MAX_PADS], ymax[MAX_PADS];
    int hold_x, hold_y;
    long next_repeat;
    char *script;
};

/* Event devices that can drive a menu: a pad (A button) or a keyboard (arrows and Enter). */
static void open_pads(struct pads *p)
{
    memset(p, 0, sizeof *p);
    for (int i = 0; i < 32 && p->n < MAX_PADS; i++) {
        char path[64];
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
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
    if (s) p->script = strdup(s);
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
static int read_actions(struct pads *p, Display *dpy, int timeout_ms, int *acts, int max, int *touched, int *exposed)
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
    pf[p->n] = (struct pollfd){ ConnectionNumber(dpy), POLLIN, 0 };
    poll(pf, p->n + 1, timeout_ms);
    while (XPending(dpy)) {
        XEvent ev;
        XNextEvent(dpy, &ev);
        if (ev.type == Expose) *exposed = 1;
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

/* ---- drawing ---- */

struct ui {
    Display *dpy;
    Window win;
    GC gc;
    XftDraw *xd;
    XftFont *big, *font, *small;
    XftColor fg, dark, dim;
    int w, h, margin;
};

static void ui_open(struct ui *u)
{
    u->dpy = XOpenDisplay(NULL);
    if (!u->dpy) exit(1);
    int scr = DefaultScreen(u->dpy);
    u->w = DisplayWidth(u->dpy, scr), u->h = DisplayHeight(u->dpy, scr), u->margin = u->w / 16;
    XSetWindowAttributes attr = { .override_redirect = True, .background_pixel = 0x101418 };
    u->win = XCreateWindow(u->dpy, RootWindow(u->dpy, scr), 0, 0, u->w, u->h, 0, CopyFromParent, InputOutput, CopyFromParent,
                           CWOverrideRedirect | CWBackPixel, &attr);
    XSelectInput(u->dpy, u->win, ExposureMask);
    XMapRaised(u->dpy, u->win);
    int px = u->h / 22 < 14 ? 14 : u->h / 22;
    u->font = XftFontOpen(u->dpy, scr, XFT_FAMILY, XftTypeString, "DejaVu Sans", XFT_PIXEL_SIZE, XftTypeDouble, (double)px, NULL);
    u->big = XftFontOpen(u->dpy, scr, XFT_FAMILY, XftTypeString, "DejaVu Sans", XFT_WEIGHT, XftTypeInteger, XFT_WEIGHT_BOLD, XFT_PIXEL_SIZE,
                         XftTypeDouble, (double)(px * 3 / 2), NULL);
    u->small = XftFontOpen(u->dpy, scr, XFT_FAMILY, XftTypeString, "DejaVu Sans", XFT_PIXEL_SIZE, XftTypeDouble, (double)(px * 3 / 4), NULL);
    u->xd = XftDrawCreate(u->dpy, u->win, DefaultVisual(u->dpy, scr), DefaultColormap(u->dpy, scr));
    XftColorAllocName(u->dpy, DefaultVisual(u->dpy, scr), DefaultColormap(u->dpy, scr), "#f0f0f0", &u->fg);
    XftColorAllocName(u->dpy, DefaultVisual(u->dpy, scr), DefaultColormap(u->dpy, scr), "#101418", &u->dark);
    XftColorAllocName(u->dpy, DefaultVisual(u->dpy, scr), DefaultColormap(u->dpy, scr), "#9aa3ad", &u->dim);
    u->gc = XCreateGC(u->dpy, u->win, 0, NULL);
}

static void text(struct ui *u, XftFont *f, XftColor *c, int x, int y, const char *s)
{
    XftDrawStringUtf8(u->xd, c, f, x, y, (const FcChar8 *)s, strlen(s));
}

static int text_width(struct ui *u, XftFont *f, const char *s)
{
    XGlyphInfo g;
    XftTextExtentsUtf8(u->dpy, f, (const FcChar8 *)s, strlen(s), &g);
    return g.xOff;
}

static void fill(struct ui *u, unsigned long color, int x, int y, int w, int h)
{
    XSetForeground(u->dpy, u->gc, color);
    XFillRectangle(u->dpy, u->win, u->gc, x, y, w, h);
}

/* Background, title and message; returns the y below them. */
static int header(struct ui *u, const char *title, const char *msg)
{
    fill(u, 0x101418, 0, 0, u->w, u->h);
    int y = u->margin / 2 + u->big->ascent;
    text(u, u->big, &u->fg, u->margin, y, title);
    y += u->big->descent + u->font->height / 2;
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
                    int w = text_width(u, u->font, p);
                    *next = c;
                    if (w > room && fit) break;
                    fit = next;
                    if (!*next || w > room) break;
                    end = next;
                }
                char c = *fit;
                *fit = 0;
                y += u->font->height;
                text(u, u->font, &u->dim, u->margin, y, p);
                *fit = c;
                p = fit;
                while (*p == ' ') p++;
            }
        }
        y += u->font->height / 2;
    }
    return y;
}

/* s cut to fit in room pixels, with an ellipsis */
static const char *fitted(struct ui *u, XftFont *f, const char *s, int room, char *buf, size_t size)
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
    XftFont *f = text_width(u, u->font, s) <= room ? u->font : u->small;
    char buf[256];
    text(u, f, &u->dim, u->margin, u->h - u->margin / 2, fitted(u, f, s, room, buf, sizeof buf));
    XFlush(u->dpy);
}

/* ---- list mode ---- */

static int list_top;

static void draw_list(struct ui *u, int sel, const char *title, const char *msg, int countdown)
{
    int y = header(u, title, msg);
    int rh = u->font->height * 14 / 10, bottom = u->h - u->margin / 2 - u->font->height;
    int rows = (bottom - y) / rh;
    if (rows < 1) rows = 1;
    if (sel < list_top) list_top = sel;
    if (sel >= list_top + rows) list_top = sel - rows + 1;
    for (int i = list_top; i < nitems && i < list_top + rows; i++) {
        int top = y + (i - list_top) * rh;
        if (i == sel) fill(u, 0xf0b030, u->margin / 2, top, u->w - u->margin, rh - 3);
        char buf[512];
        text(u, u->font, i == sel ? &u->dark : &u->fg, u->margin, top + (rh + u->font->ascent - u->font->descent) / 2 - 1,
             fitted(u, u->font, items[i].label, u->w - 2 * u->margin, buf, sizeof buf));
    }
    if (list_top > 0) text(u, u->font, &u->dim, u->w - u->margin, y - 2, "\xe2\x96\xb2");
    if (list_top + rows < nitems) text(u, u->font, &u->dim, u->w - u->margin, y + rows * rh, "\xe2\x96\xbc");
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
        if (redraw || left != last_shown) {
            draw_list(u, sel, title, msg, left);
            last_shown = left, redraw = 0;
        }
        int acts[64], touched, n = read_actions(p, u->dpy, 100, acts, 64, &touched, &redraw);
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
    int fh = u->font->height * 16 / 10;
    fill(u, 0x2a313a, u->margin / 2, y, u->w - u->margin, fh);
    int tw = text_width(u, u->font, shown), room = u->w - 2 * u->margin, tx = u->margin;
    if (tw > room) tx -= tw - room;  // the end of a long text stays in view
    text(u, u->font, &u->fg, tx, y + (fh + u->font->ascent - u->font->descent) / 2, shown);
    fill(u, 0x101418, 0, y, u->margin / 2, fh);
    fill(u, 0x101418, u->w - u->margin / 2, y, u->margin / 2, fh);
    y += fh + u->font->height / 2;
    /* the keys */
    int bottom = u->h - u->margin / 2 - u->font->height * 3 / 2;
    int kw = (u->w - u->margin) / 10, kh = (bottom - y) / ROWS, gap = 3;
    if (kh > kw) kh = kw;
    int x0 = u->margin / 2;
    for (int r = 0; r < ROWS; r++) {
        struct key keys[10];
        int n = build_row(page, r, keys);
        for (int k = 0; k < n; k++) {
            int kx = x0 + keys[k].col * kw, ky = y + r * kh, sel = r == row && k == idx;
            fill(u, sel ? 0xf0b030 : 0x2a313a, kx, ky, keys[k].width * kw - gap, kh - gap);
            const char *label = keys[k].kind == K_CHAR ? keys[k].ch : keys[k].label;
            int lw = text_width(u, u->font, label);
            text(u, u->font, sel ? &u->dark : &u->fg, kx + (keys[k].width * kw - gap - lw) / 2, ky + (kh - gap + u->font->ascent - u->font->descent) / 2,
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
        int acts[64], touched, n = read_actions(p, u->dpy, 100, acts, 64, &touched, &redraw);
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
        for (;;) {
            header(&u, title, msg);
            footer(&u, "");
            XEvent ev;
            XNextEvent(u.dpy, &ev);
        }
    }
    open_pads(&p);
    return keyboard ? run_keyboard(&u, &p, title, msg, mask) : run_list(&u, &p, title, msg, seconds, def, first);
}
