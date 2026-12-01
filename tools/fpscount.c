// Frames a window shows per second, from X Damage events, with no help from the game: one damage report per redraw.
// The window is the one named, else the X server's active window. Prints one line per interval.
//   fpscount [-w window-id] [-i seconds] [-n intervals]
// Build: cc -O2 -o fpscount fpscount.c -lX11 -lXdamage -lXfixes
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/Xdamage.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static Window active_window(Display *d) {
    Atom prop = XInternAtom(d, "_NET_ACTIVE_WINDOW", True), type;
    int format;
    unsigned long n, left;
    unsigned char *data = NULL;
    Window w = None;
    if (prop != None && XGetWindowProperty(d, DefaultRootWindow(d), prop, 0, 1, False, XA_WINDOW, &type, &format, &n, &left,
                                           &data) == Success && data && n == 1)
        w = *(Window *)data;
    if (data) XFree(data);
    return w;
}

int main(int argc, char **argv) {
    Window w = None;
    double interval = 5;
    int count = 3;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "-w")) w = strtoul(argv[i + 1], NULL, 0);
        else if (!strcmp(argv[i], "-i")) interval = atof(argv[i + 1]);
        else if (!strcmp(argv[i], "-n")) count = atoi(argv[i + 1]);
    }
    Display *d = XOpenDisplay(NULL);
    if (!d) { fprintf(stderr, "fpscount: no X display\n"); return 1; }
    int ev, er;
    if (!XDamageQueryExtension(d, &ev, &er)) { fprintf(stderr, "fpscount: no DAMAGE extension\n"); return 1; }
    if (w == None) w = active_window(d);
    if (w == None) { fprintf(stderr, "fpscount: no window\n"); return 1; }
    Damage dmg = XDamageCreate(d, w, XDamageReportNonEmpty);
    XSync(d, False);
    int fd = ConnectionNumber(d);
    for (int k = 0; k < count; k++) {
        double t0 = now(), end = t0 + interval;
        long frames = 0;
        for (;;) {
            while (XPending(d)) {
                XEvent e;
                XNextEvent(d, &e);
                if (e.type == ev + XDamageNotify) {
                    frames++;
                    XDamageSubtract(d, dmg, None, None);
                }
            }
            double left = end - now();
            if (left <= 0) break;
            fd_set set;
            FD_ZERO(&set);
            FD_SET(fd, &set);
            struct timeval tv = {(long)left, (long)((left - (long)left) * 1e6)};
            select(fd + 1, &set, NULL, NULL, &tv);
        }
        printf("window 0x%lx: %.1f frames/s over %.0f s\n", w, frames / (now() - t0), interval);
        fflush(stdout);
    }
    return 0;
}
