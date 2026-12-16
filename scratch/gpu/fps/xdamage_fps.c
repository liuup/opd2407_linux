/* Count frames of an X window from the outside: one XDamage report per presented frame (DRI3/Present copy or flip).
 * Usage: xdamage_fps <window id> [seconds] -> one "t fps" line per second, then a summary.
 * Build: gcc -O2 -o xdamage_fps xdamage_fps.c -lX11 -lXdamage -lXfixes */
#include <X11/Xlib.h>
#include <X11/extensions/Xdamage.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <poll.h>

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

int main(int argc, char **argv) {
	if (argc < 2) { fprintf(stderr, "usage: %s <window> [seconds]\n", argv[0]); return 2; }
	Window w = strtoul(argv[1], NULL, 0);
	int secs = argc > 2 ? atoi(argv[2]) : 60, ev, er;
	Display *d = XOpenDisplay(NULL);
	if (!d || !XDamageQueryExtension(d, &ev, &er)) { fprintf(stderr, "no display/XDamage\n"); return 1; }
	Damage dmg = XDamageCreate(d, w, XDamageReportNonEmpty);
	double start = now(), tick = start + 1; int n = 0, total = 0, sec = 0, mn = 1 << 30, mx = 0;
	struct pollfd p = { ConnectionNumber(d), POLLIN, 0 };
	XSync(d, False);
	while (sec < secs) {
		while (XPending(d)) {
			XEvent e; XNextEvent(d, &e);
			if (e.type == ev + XDamageNotify) { n++; XDamageSubtract(d, dmg, None, None); }
		}
		double t = now();
		if (t >= tick) {
			printf("%d %d\n", ++sec, n); fflush(stdout);
			total += n; if (n < mn) mn = n; if (n > mx) mx = n; n = 0; tick += 1;
			continue;
		}
		poll(&p, 1, (int)((tick - t) * 1000) + 1);
	}
	printf("avg %.1f min %d max %d over %d s\n", (double)total / secs, mn, mx, secs);
	return 0;
}
