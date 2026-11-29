/* Pad-driven menu for the preflight screen (mdeck-preflight): a full-screen list read from stdin, one "id<TAB>label" per line. D-pad or left
 * stick moves, A / Start picks, B asks for the first item's way out ("back"). It prints the chosen id on stdout. With -s SECONDS it counts down
 * and picks the item at -d INDEX when the time is up; any button press stops the countdown. The pad is read straight from evdev (no window manager
 * or Steam is running yet); keyboards work the same way (arrows, Enter, Esc). -m FILE shows a text file above the list.
 *   mdeck-menu [-t title] [-s seconds] [-d default index] [-i first highlighted index] [-m message-file] < items */
#include <X11/Xlib.h>
#include <X11/Xft/Xft.h>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define MAX_ITEMS 24
#define MAX_PADS 16
#define BITS(n) (((n) + 7) / 8)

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

/* Event devices that can drive a menu: a pad (A button) or a keyboard (arrows and Enter). */
static int open_pads(int *fds)
{
    int n = 0;
    for (int i = 0; i < 32 && n < MAX_PADS; i++) {
        char path[64];
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        unsigned char keys[BITS(KEY_MAX + 1)];
        memset(keys, 0, sizeof keys);
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
        if (bit(keys, BTN_SOUTH) || (bit(keys, KEY_UP) && bit(keys, KEY_ENTER)))
            fds[n++] = fd;
        else
            close(fd);
    }
    return n;
}

static void draw(Display *dpy, Window win, GC gc, XftDraw *xd, XftFont *big, XftFont *font, XftColor *fg, XftColor *dark, XftColor *dim, int sel,
                 const char *title, const char *msg, int countdown)
{
    int scr = DefaultScreen(dpy), w = DisplayWidth(dpy, scr), h = DisplayHeight(dpy, scr);
    XSetForeground(dpy, gc, 0x101418);
    XFillRectangle(dpy, win, gc, 0, 0, w, h);
    int margin = w / 16, y = margin / 2 + big->ascent;
    XftDrawStringUtf8(xd, fg, big, margin, y, (const FcChar8 *)title, strlen(title));
    y += big->descent + font->height / 2;
    if (msg) {
        char buf[1024];
        strncpy(buf, msg, sizeof buf - 1);
        buf[sizeof buf - 1] = 0;
        for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
            y += font->height;
            XftDrawStringUtf8(xd, dim, font, margin, y, (const FcChar8 *)line, strlen(line));
        }
        y += font->height / 2;
    }
    int rh = font->height * 14 / 10;
    for (int i = 0; i < nitems; i++) {
        int top = y + i * rh;
        if (i == sel) {
            XSetForeground(dpy, gc, 0xf0b030);
            XFillRectangle(dpy, win, gc, margin / 2, top, w - margin, rh - 3);
        }
        XftDrawStringUtf8(xd, i == sel ? dark : fg, font, margin, top + (rh + font->ascent - font->descent) / 2 - 1, (const FcChar8 *)items[i].label,
                          strlen(items[i].label));
    }
    char foot[160];
    if (countdown >= 0)
        snprintf(foot, sizeof foot, "Continuing in %d s. Press any button to stay here.", countdown);
    else
        snprintf(foot, sizeof foot, "D-pad: move    A: choose");
    XftDrawStringUtf8(xd, dim, font, margin, h - margin / 2, (const FcChar8 *)foot, strlen(foot));
    XFlush(dpy);
}

int main(int argc, char **argv)
{
    const char *title = "MicroDeck", *msgfile = NULL;
    int seconds = 0, def = 0, first = -1;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "-t")) title = argv[i + 1];
        else if (!strcmp(argv[i], "-s")) seconds = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "-d")) def = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "-i")) first = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "-m")) msgfile = argv[i + 1];
    }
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
    if (def < 0 || def >= nitems) def = 0;
    char msg[1024] = "";
    if (msgfile) {
        FILE *f = fopen(msgfile, "r");
        if (f) {
            size_t n = fread(msg, 1, sizeof msg - 1, f);
            msg[n] = 0;
            fclose(f);
        }
    }

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) return 1;
    int scr = DefaultScreen(dpy), w = DisplayWidth(dpy, scr), h = DisplayHeight(dpy, scr);
    XSetWindowAttributes attr = { .override_redirect = True, .background_pixel = 0x101418 };
    Window win = XCreateWindow(dpy, RootWindow(dpy, scr), 0, 0, w, h, 0, CopyFromParent, InputOutput, CopyFromParent, CWOverrideRedirect | CWBackPixel, &attr);
    XSelectInput(dpy, win, ExposureMask);
    XMapRaised(dpy, win);
    int px = h / 22 < 14 ? 14 : h / 22;
    XftFont *font = XftFontOpen(dpy, scr, XFT_FAMILY, XftTypeString, "DejaVu Sans", XFT_PIXEL_SIZE, XftTypeDouble, (double)px, NULL);
    XftFont *big = XftFontOpen(dpy, scr, XFT_FAMILY, XftTypeString, "DejaVu Sans", XFT_WEIGHT, XftTypeInteger, XFT_WEIGHT_BOLD, XFT_PIXEL_SIZE,
                               XftTypeDouble, (double)(px * 3 / 2), NULL);
    XftDraw *xd = XftDrawCreate(dpy, win, DefaultVisual(dpy, scr), DefaultColormap(dpy, scr));
    XftColor fg, dark, dim;
    XftColorAllocName(dpy, DefaultVisual(dpy, scr), DefaultColormap(dpy, scr), "#f0f0f0", &fg);
    XftColorAllocName(dpy, DefaultVisual(dpy, scr), DefaultColormap(dpy, scr), "#101418", &dark);
    XftColorAllocName(dpy, DefaultVisual(dpy, scr), DefaultColormap(dpy, scr), "#9aa3ad", &dim);
    GC gc = XCreateGC(dpy, win, 0, NULL);

    int fds[MAX_PADS], npads = open_pads(fds);
    int stick_min[MAX_PADS], stick_max[MAX_PADS];
    for (int i = 0; i < npads; i++) {
        struct input_absinfo ai;
        stick_min[i] = -1, stick_max[i] = 1;
        if (ioctl(fds[i], EVIOCGABS(ABS_Y), &ai) == 0) stick_min[i] = ai.minimum, stick_max[i] = ai.maximum;
    }

    int sel = first >= 0 && first < nitems ? first : def, counting = seconds > 0, hold = 0;
    long deadline = now_ms() + seconds * 1000L, next_repeat = 0, last_shown = -1;
    for (;;) {
        int left = counting ? (int)((deadline - now_ms() + 999) / 1000) : -1;
        if (counting && left <= 0) {
            printf("%s\n", items[def].id);
            return 0;
        }
        if (left != last_shown) {
            draw(dpy, win, gc, xd, big, font, &fg, &dark, &dim, sel, title, msg[0] ? msg : NULL, left);
            last_shown = left;
        }
        struct pollfd pf[MAX_PADS + 1];
        for (int i = 0; i < npads; i++) pf[i] = (struct pollfd){ fds[i], POLLIN, 0 };
        pf[npads] = (struct pollfd){ ConnectionNumber(dpy), POLLIN, 0 };
        poll(pf, npads + 1, 100);
        while (XPending(dpy)) {
            XEvent ev;
            XNextEvent(dpy, &ev);
            if (ev.type == Expose) last_shown = -2;
        }
        int move = 0, pick = 0, back = 0, touched = 0;
        for (int i = 0; i < npads; i++) {
            struct input_event ev[32];
            ssize_t n;
            while ((n = read(fds[i], ev, sizeof ev)) > 0) {
                for (size_t k = 0; k < (size_t)n / sizeof ev[0]; k++) {
                    if (ev[k].type == EV_KEY && ev[k].value >= 1) {
                        touched = 1;
                        switch (ev[k].code) {
                        case KEY_UP: case BTN_DPAD_UP: move = -1; break;
                        case KEY_DOWN: case BTN_DPAD_DOWN: move = 1; break;
                        case KEY_ENTER: case BTN_SOUTH: case BTN_START: if (ev[k].value == 1) pick = 1; break;
                        case KEY_ESC: case BTN_EAST: if (ev[k].value == 1) back = 1; break;
                        }
                    } else if (ev[k].type == EV_ABS && ev[k].code == ABS_HAT0Y && ev[k].value) {
                        touched = 1;
                        move = ev[k].value;
                    } else if (ev[k].type == EV_ABS && ev[k].code == ABS_Y) {
                        int range = stick_max[i] - stick_min[i], mid = stick_min[i] + range / 2;
                        int dir = ev[k].value < mid - range / 4 ? -1 : ev[k].value > mid + range / 4 ? 1 : 0;
                        if (dir != hold) {
                            hold = dir;
                            next_repeat = now_ms() + 350;
                            if (dir) { touched = 1; move = dir; }
                        }
                    }
                }
            }
        }
        if (hold && now_ms() >= next_repeat) {
            move = hold;
            next_repeat = now_ms() + 120;
        }
        if (touched && counting) {  // the first press only stops the countdown
            counting = 0;
            last_shown = -2;
            move = pick = back = 0;
        }
        if (move) {
            sel = (sel + move + nitems) % nitems;
            last_shown = -2;
        }
        if (pick) {
            printf("%s\n", items[sel].id);
            return 0;
        }
        if (back) {
            printf("back\n");
            return 0;
        }
    }
}
