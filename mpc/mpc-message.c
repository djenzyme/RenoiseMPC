/* mpc-message <title> <line> <line> <rotation> <touch device>: shows a message until the screen is touched (or 60 s). */
#include <X11/Xlib.h>
#include <cairo/cairo-xlib.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static void text(cairo_t *c, const char *s, double size, double y) {   /* centred, wrapped at 1100 pixels */
	char line[400] = "", word[200];
	cairo_text_extents_t e;
	cairo_set_font_size(c, size);
	for (;;) {
		int n = strcspn(s, " ");
		if (n > 199) n = 199;
		memcpy(word, s, n); word[n] = 0;
		char next[700];
		strcpy(next, line); if (*line) strcat(next, " "); strcat(next, word);
		cairo_text_extents(c, next, &e);
		int full = e.width > 1100 && *line;
		if (!full) { strncpy(line, next, 399); s += n; while (*s == ' ') s++; }
		if (full || !*s) {
			cairo_text_extents(c, line, &e);
			cairo_move_to(c, 640 - e.width / 2, y); cairo_show_text(c, line);
			y += size * 1.4; *line = 0;
			if (!full) return;
		}
	}
}
int main(int argc, char **argv) {
	Display *d = XOpenDisplay(NULL);
	if (!d || argc < 6) return 1;
	Window w = XCreateSimpleWindow(d, DefaultRootWindow(d), 0, 0, 1280, 800, 0, 0, 0);
	XSetWindowAttributes a = { .override_redirect = True };
	XChangeWindowAttributes(d, w, CWOverrideRedirect, &a);
	XSelectInput(d, w, ExposureMask); XMapRaised(d, w);
	cairo_surface_t *s = cairo_xlib_surface_create(d, w, DefaultVisual(d, 0), 1280, 800);
	int fd = open(argv[5], O_RDONLY | O_NONBLOCK);
	struct pollfd p[2] = { { ConnectionNumber(d), POLLIN, 0 }, { fd, POLLIN, 0 } };
	time_t end = time(NULL) + 60;
	while (time(NULL) < end) {
		XFlush(d);
		if (!XPending(d)) poll(p, 2, 500);
		while (XPending(d)) {
			XEvent e; XNextEvent(d, &e);
			if (e.type != Expose) continue;
			cairo_t *c = cairo_create(s);
			cairo_set_source_rgb(c, .1, .1, .12); cairo_paint(c);
			cairo_select_font_face(c, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
			cairo_set_source_rgb(c, .95, .5, .25); text(c, argv[1], 52, 260);
			cairo_set_source_rgb(c, .93, .93, .95); text(c, argv[2], 30, 360); text(c, argv[3], 30, 540);
			cairo_destroy(c); cairo_surface_flush(s);
		}
		struct input_event ev;
		while (read(fd, &ev, sizeof ev) == sizeof ev)
			if (ev.type == EV_KEY && ev.code == BTN_TOUCH && !ev.value) return 0;
	}
	return 0;
}
