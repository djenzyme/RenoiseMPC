/*
 * mpc-touch: touch gestures and on-screen keyboard for Renoise on the MPC.
 *
 *   mpc-touch <Renoise pid> <rotate-90|rotate-270> <touch device> <long press ms>
 *
 * Takes the touch screen for itself and turns fingers into mouse and key events on the X11 desktop
 * (XTEST), so Renoise sees an ordinary mouse and keyboard. If it ends, the display server gets the
 * touch screen back and plain taps still work.
 *
 *   tap                         left click (a second tap close by lands on the same spot: double click)
 *   hold still                  right click
 *   slide one finger            left drag
 *   slide two fingers           scroll
 *   pinch                       zoom (Ctrl + wheel)
 *   tap with two fingers        keyboard on / off
 *   slide three fingers         move the view, when Renoise is larger than the screen (SCALE in run.sh)
 *   hold three fingers 2 s      quit (Renoise asks to save); 5 s more: force-quit
 *
 * On the keyboard, a key stays down as long as the finger does (letters are piano keys in Renoise). "Fn" turns
 * the number row into F1-F12; "Move" puts the keyboard at the top or bottom.
 * SIGUSR1 (NOTES button, see mpc-controls) shows or hides the keyboard, SIGTERM (STOP held) asks to quit,
 * SIGUSR2 (MAIN button) jumps between the left and right side of the view.
 */
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/XTest.h>
#include <cairo/cairo-xlib.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

enum { W = 1280, H = 800, KH = 330, SLOTS = 10 };
static Display *dpy;
static pid_t app;
static volatile sig_atomic_t quitAsked, keysAsked, jumpAsked;

static long long now(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* ---- output ------------------------------------------------------------------------------------ */

static void moveTo(double x, double y) { XTestFakeMotionEvent(dpy, -1, (int)x, (int)y, 0); }
static void button(int b, int down) { XTestFakeButtonEvent(dpy, b, down, 0); }
/* a real press lasts a moment; without it Renoise misses the click */
static void click(int b) { XTestFakeButtonEvent(dpy, b, 1, 10); XTestFakeButtonEvent(dpy, b, 0, b > 3 ? 2 : 40); }
static void key(KeySym s, int down) {
	KeyCode c = XKeysymToKeycode(dpy, s);
	if (c) XTestFakeKeyEvent(dpy, c, down, 0);
}
static void wheel(int b, int ctrl) {
	if (ctrl) key(XK_Control_L, 1);
	click(b);
	if (ctrl) key(XK_Control_L, 0);
}
static Window mainWindow(XWindowAttributes *at);
/* ---- view: Renoise's window can be larger than the screen ---- */
static Window viewWin;
static int viewX, viewY, viewW, viewH;
static int viewStart(void) {   /* finds the window; 0 if it fits the screen */
	XWindowAttributes a;
	Window c;
	viewWin = mainWindow(&a);
	if (!viewWin) return 0;
	viewW = a.width; viewH = a.height;
	XTranslateCoordinates(dpy, viewWin, DefaultRootWindow(dpy), 0, 0, &viewX, &viewY, &c);
	return viewW > W || viewH > H || viewX < 0 || viewY < 0;
}
/* Has the X server keep the whole window in memory, also the part outside the screen. Without it Renoise has to redraw
   what sliding uncovers, and it doesn't while it is loading a song (v0.4: leftovers on the screen). */
static void keepWhole(void) {
	static Window kept;
	static long long next;
	XWindowAttributes a;
	if (now() < next) return;
	next = now() + 2000;
	Window w = mainWindow(&a);
	if (!w || w == kept) return;
	int e1, e2;
	if (!XCompositeQueryExtension(dpy, &e1, &e2)) { next = now() + 3600000; printf("no XComposite\n"); return; }
	XCompositeRedirectWindow(dpy, w, CompositeRedirectAutomatic);
	kept = w;
	printf("window %lx, %d x %d, kept in memory\n", w, a.width, a.height);
}
static void viewTo(double x, double y) {
	int minX = viewW > W ? W - viewW : 0, minY = viewH > H ? H - viewH : 0;
	int nx = x > 0 ? 0 : x < minX ? minX : (int)x, ny = y > 0 ? 0 : y < minY ? minY : (int)y;
	if (nx == viewX && ny == viewY) return;
	viewX = nx; viewY = ny;
	XMoveWindow(dpy, viewWin, nx, ny);
}
static void viewJump(void) {
	if (viewStart()) viewTo(viewX > (W - viewW) / 2 ? W - viewW : 0, viewY);
}

/* asks the window manager to close Renoise's main window, as its close button would */
static Window mainWindow(XWindowAttributes *at) {   /* the largest one */
	Window root = DefaultRootWindow(dpy);
	Atom type; int fmt; unsigned long n = 0, left; unsigned char *d = NULL;
	XGetWindowProperty(dpy, root, XInternAtom(dpy, "_NET_CLIENT_LIST", 0), 0, 100, 0, XA_WINDOW, &type, &fmt, &n, &left, &d);
	Window best = 0; long area = 0;
	for (unsigned long i = 0; d && i < n; i++) {
		XWindowAttributes a;
		if (XGetWindowAttributes(dpy, ((Window *)d)[i], &a) && (long)a.width * a.height > area) {
			area = (long)a.width * a.height; best = ((Window *)d)[i]; *at = a;
		}
	}
	if (d) XFree(d);
	return best;
}
static void askQuit(void) {
	XWindowAttributes a;
	Window best = mainWindow(&a);
	printf("asking Renoise to quit\n");
	if (!best) { kill(app, SIGTERM); return; }
	XEvent e = { .xclient = { .type = ClientMessage, .window = best, .message_type = XInternAtom(dpy, "_NET_CLOSE_WINDOW", 0), .format = 32 } };
	e.xclient.data.l[1] = 2;
	XSendEvent(dpy, DefaultRootWindow(dpy), False, SubstructureNotifyMask | SubstructureRedirectMask, &e);
}
static int onError(Display *d, XErrorEvent *e) { (void)d; (void)e; return 0; }   /* a window that just closed */

/* ---- keyboard ---------------------------------------------------------------------------------- */

enum { PLAIN, MOD, HIDE, MOVE };
typedef struct { const char *label, *shifted; KeySym sym; double w; int kind; } Key;
#define C(a, b) { a, b, 0, 1, PLAIN }
static Key rows[5][16] = {
	{ { "Esc", 0, XK_Escape, 1, PLAIN }, C("1", "!"), C("2", "@"), C("3", "#"), C("4", "$"), C("5", "%"), C("6", "^"),
	  C("7", "&"), C("8", "*"), C("9", "("), C("0", ")"), C("-", "_"), C("=", "+"), { "Bksp", 0, XK_BackSpace, 2, PLAIN } },
	{ { "Tab", 0, XK_Tab, 1.5, PLAIN }, C("q", "Q"), C("w", "W"), C("e", "E"), C("r", "R"), C("t", "T"), C("y", "Y"),
	  C("u", "U"), C("i", "I"), C("o", "O"), C("p", "P"), C("[", "{"), C("]", "}"), { "\\", "|", 0, 1.5, PLAIN } },
	{ { "Caps", 0, XK_Caps_Lock, 1.75, MOD }, C("a", "A"), C("s", "S"), C("d", "D"), C("f", "F"), C("g", "G"), C("h", "H"),
	  C("j", "J"), C("k", "K"), C("l", "L"), C(";", ":"), C("'", "\""), { "Enter", 0, XK_Return, 2.25, PLAIN } },
	{ { "Shift", 0, XK_Shift_L, 2.25, MOD }, C("z", "Z"), C("x", "X"), C("c", "C"), C("v", "V"), C("b", "B"), C("n", "N"),
	  C("m", "M"), C(",", "<"), C(".", ">"), C("/", "?"), { "Up", 0, XK_Up, 1, PLAIN }, { "Del", 0, XK_Delete, 1.75, PLAIN } },
	{ { "Ctrl", 0, XK_Control_L, 1.5, MOD }, { "Alt", 0, XK_Alt_L, 1.25, MOD }, { "Fn", 0, 0, 1.25, MOD }, { "`", "~", 0, 1, PLAIN },
	  { "Space", 0, XK_space, 4, PLAIN }, { "Left", 0, XK_Left, 1, PLAIN }, { "Down", 0, XK_Down, 1, PLAIN },
	  { "Right", 0, XK_Right, 1, PLAIN }, { "Move", 0, 0, 1.5, MOVE }, { "Hide", 0, 0, 1.5, HIDE } },
};
static Window kb;
static cairo_surface_t *surf;
static int kbShown, kbY = H - KH, caps, shiftOn, ctrlOn, altOn, fnOn;
static Key *pressed;
static KeyCode heldCode;
static void typeUp(void);
static long long repeatAt;

static void keyRect(int r, int k, double *x, double *w) {
	double u = (W - 12) / 15.0, at = 6;
	for (int i = 0; i < k; i++) at += rows[r][i].w * u;
	*x = at; *w = rows[r][k].w * u;
}
static int isLetter(const Key *k) { return k->label[1] == 0 && k->label[0] >= 'a' && k->label[0] <= 'z'; }
static int useShift(const Key *k) { return isLetter(k) ? shiftOn ^ caps : shiftOn; }

static void drawKeyboard(void) {
	if (!kbShown) return;
	cairo_t *c = cairo_create(surf);
	cairo_push_group(c);
	cairo_set_source_rgb(c, .09, .10, .12); cairo_paint(c);
	cairo_select_font_face(c, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	double rh = (KH - 12) / 5.0;
	for (int r = 0; r < 5; r++)
		for (int k = 0; k < 16 && rows[r][k].label; k++) {
			Key *key = &rows[r][k];
			double x, w, y = 6 + r * rh;
			keyRect(r, k, &x, &w);
			int on = key == pressed || (key->sym == XK_Shift_L && shiftOn) || (key->sym == XK_Caps_Lock && caps)
				|| (key->sym == XK_Control_L && ctrlOn) || (key->sym == XK_Alt_L && altOn)
				|| (key->kind == MOD && !key->sym && fnOn);
			if (on) cairo_set_source_rgb(c, .45, .36, .85);
			else if (key->w > 1 && key->sym != XK_space) cairo_set_source_rgb(c, .18, .20, .24);
			else cairo_set_source_rgb(c, .27, .29, .34);
			cairo_rectangle(c, x + 3, y + 3, w - 6, rh - 6); cairo_fill(c);
			const char *t = key->shifted && useShift(key) ? key->shifted : key->label;
			char fk[8];
			if (fnOn && r == 0 && k >= 1 && k <= 12) { snprintf(fk, sizeof fk, "F%d", k); t = fk; }
			cairo_set_font_size(c, strlen(t) == 1 ? 27 : 18);
			cairo_text_extents_t e;
			cairo_text_extents(c, t, &e);
			cairo_font_extents_t f;
			cairo_font_extents(c, &f);
			cairo_set_source_rgb(c, .95, .95, .97);
			cairo_move_to(c, x + (w - e.width) / 2 - e.x_bearing, y + (rh + f.ascent - f.descent) / 2);
			cairo_show_text(c, t);
		}
	cairo_pop_group_to_source(c);
	cairo_paint(c);
	cairo_destroy(c);
	cairo_surface_flush(surf);
}

static void showKeyboard(int on, int top) {
	if (on) {
		int y = top ? 0 : H - KH;
		if (!kbShown || y != kbY) { kbY = y; XMoveWindow(dpy, kb, 0, y); }
		XMapRaised(dpy, kb);
		kbShown = 1;
		drawKeyboard();
	}
	else if (kbShown) {
		XUnmapWindow(dpy, kb);
		typeUp();
		kbShown = shiftOn = ctrlOn = altOn = 0;
		pressed = NULL;
	}
}

/* The key that gives a character, and whether it needs Shift. Simulated keys come from an X device of their own (5, "Virtual
   core XTEST keyboard") that stays American under Xwayland, whatever the USB keyboard's layout is; programs are told
   of the change with every switch between the two. So the keys are looked up in that device's layout. */
static KeyCode findKey(KeySym s, int *shift) {
	static XkbDescPtr map;
	if (!map) map = XkbGetMap(dpy, XkbAllClientInfoMask, 5);
	for (int level = 0; map && level < 2; level++)
		for (int c = map->min_key_code; c <= map->max_key_code; c++)
			if (XkbKeyNumGroups(map, c) > 0 && level < XkbKeyGroupWidth(map, c, 0) && XkbKeySymEntry(map, c, level, 0) == s) {
				*shift = level;
				return c;
			}
	return 0;
}
static void typeDown(Key *k) {
	const unsigned char ch = k->label[0];
	KeySym s = k->sym ? k->sym : ch;   /* ASCII = keysym */
	int sh = shiftOn, level = 0;
	if (fnOn && k >= &rows[0][1] && k <= &rows[0][12]) s = XK_F1 + (k - &rows[0][1]);
	else if (!k->sym && isLetter(k)) sh = useShift(k);
	else if (!k->sym && shiftOn && k->shifted && !ctrlOn && !altOn) {   /* the character shown on the key */
		if (findKey((unsigned char)k->shifted[0], &level)) { s = (unsigned char)k->shifted[0]; sh = level; }
	}
	else if (!k->sym && !shiftOn && findKey(s, &level)) sh = level;
	KeyCode c = findKey(s, &level);
	if (!c) c = XKeysymToKeycode(dpy, s);
	if (ctrlOn) key(XK_Control_L, 1);
	if (altOn) key(XK_Alt_L, 1);
	if (sh) key(XK_Shift_L, 1);
	if (c) XTestFakeKeyEvent(dpy, c, 1, ctrlOn || altOn || sh ? 40 : 0);
	heldCode = c;
}
static void typeUp(void) {
	if (!heldCode) return;
	XTestFakeKeyEvent(dpy, heldCode, 0, 15);
	heldCode = 0;
	/* later than the key: Renoise looks at these only when it gets round to the key */
	XTestFakeKeyEvent(dpy, XKeysymToKeycode(dpy, XK_Shift_L), 0, 80);
	key(XK_Alt_L, 0); key(XK_Control_L, 0);
}
static int repeats(const Key *k) {
	return k->sym == XK_Up || k->sym == XK_Down || k->sym == XK_Left || k->sym == XK_Right || k->sym == XK_BackSpace || k->sym == XK_Delete;
}

static void keyboardDown(double x, double y) {
	int r = (int)((y - kbY - 6) / ((KH - 12) / 5.0));
	if (r < 0) r = 0;
	if (r > 4) r = 4;
	for (int k = 0; k < 16 && rows[r][k].label; k++) {
		double kx, kw;
		keyRect(r, k, &kx, &kw);
		if (x >= kx + kw && rows[r][k + 1].label) continue;
		Key *key = &rows[r][k];
		pressed = key;
		if (key->kind == HIDE) { showKeyboard(0, 0); return; }
		if (key->kind == MOVE) { showKeyboard(1, kbY != 0); return; }
		if (key->kind == MOD && !key->sym) fnOn ^= 1;
		if (key->kind == MOD) {
			if (key->sym == XK_Shift_L) shiftOn ^= 1;
			if (key->sym == XK_Caps_Lock) caps ^= 1;
			if (key->sym == XK_Control_L) ctrlOn ^= 1;
			if (key->sym == XK_Alt_L) altOn ^= 1;
		}
		else {
			typeDown(key);
			repeatAt = now() + 450;
		}
		drawKeyboard();
		return;
	}
}
static void keyboardUp(void) {
	typeUp();
	if (pressed && pressed->kind == PLAIN) shiftOn = ctrlOn = altOn = 0;   /* modifiers last one key; Fn and Caps stay */
	pressed = NULL;
	drawKeyboard();
}

/* ---- gestures ---------------------------------------------------------------------------------- */

typedef struct { int on; double x, y; long long last; } Finger;
static Finger fin[SLOTS];
static enum { IDLE, PENDING, DRAG, TWO, KEYS, DONE } state;
static double startX, startY, cx0, cy0, d0, accX, accY, tapX = -999, tapY;
static long long downAt, tapAt, threeSince = -1;
static int three, sliding;
static double slideX, slideY;
static int twoMode, threeSent, longMs = 600;

static int fingers(int *a, int *b) {
	int n = 0;
	for (int i = 0; i < SLOTS; i++)
		if (fin[i].on) { if (n == 0) *a = i; else if (n == 1) *b = i; n++; }
	return n;
}

static void step(int began) {
	int a = 0, b = 0, n = fingers(&a, &b);
	if (n >= 3) {
		static int count, canSlide;
		static double baseX, baseY;
		double sx = 0, sy = 0;
		for (int i = 0; i < SLOTS; i++) if (fin[i].on) { sx += fin[i].x / n; sy += fin[i].y / n; }
		if (!three) { three = 1; sliding = 0; canSlide = viewStart(); threeSince = now(); threeSent = 0; count = 0; }
		if (n != count) { count = n; baseX = sx - viewX; baseY = sy - viewY; slideX = sx; slideY = sy; }   /* a finger more or less */
		if (canSlide && !sliding && hypot(sx - slideX, sy - slideY) > 20) { sliding = 1; threeSince = -1; baseX = sx - viewX; baseY = sy - viewY; }
		if (sliding) viewTo(sx - baseX, sy - baseY);
		if (state == DRAG) button(1, 0);
		if (state == KEYS) keyboardUp();
		state = DONE;
		return;
	}
	three = 0;
	threeSince = -1;
	if (n == 0) {
		if (state == PENDING) {
			click(1);
			tapX = startX; tapY = startY; tapAt = now();
		}
		else if (state == DRAG) button(1, 0);
		else if (state == KEYS) keyboardUp();
		else if (state == TWO && !twoMode && now() - downAt < 350) showKeyboard(!kbShown, kbY == 0);
		state = IDLE;
		return;
	}
	if (state == IDLE && began) {
		startX = fin[a].x; startY = fin[a].y; downAt = now();
		if (kbShown && startY >= kbY && startY < kbY + KH) { state = KEYS; keyboardDown(startX, startY); return; }
		if (now() - tapAt < 450 && hypot(startX - tapX, startY - tapY) < 30) { startX = tapX; startY = tapY; }
		moveTo(startX, startY);
		state = PENDING;
	}
	if (n == 2 && began && state == PENDING) {
		state = TWO; twoMode = 0; accX = accY = 0;
		cx0 = (fin[a].x + fin[b].x) / 2; cy0 = (fin[a].y + fin[b].y) / 2;
		d0 = hypot(fin[a].x - fin[b].x, fin[a].y - fin[b].y);
		moveTo(cx0, cy0);
		return;
	}
	if (state == PENDING && hypot(fin[a].x - startX, fin[a].y - startY) > 12) {
		button(1, 1);
		state = DRAG;
	}
	if (state == DRAG) moveTo(fin[a].x, fin[a].y);
	if (state == TWO && n == 2) {
		double cx = (fin[a].x + fin[b].x) / 2, cy = (fin[a].y + fin[b].y) / 2;
		double d = hypot(fin[a].x - fin[b].x, fin[a].y - fin[b].y);
		if (!twoMode) {
			if (fabs(d - d0) > 28 && fabs(d - d0) > hypot(cx - cx0, cy - cy0)) { twoMode = 2; d0 = d; }
			else if (hypot(cx - cx0, cy - cy0) > 16) { twoMode = 1; cx0 = cx; cy0 = cy; }
		}
		if (twoMode == 1) {
			accX += cx - cx0; accY += cy - cy0; cx0 = cx; cy0 = cy;
			for (; accY > 30; accY -= 30) wheel(4, 0);
			for (; accY < -30; accY += 30) wheel(5, 0);
			for (; accX > 30; accX -= 30) wheel(6, 0);
			for (; accX < -30; accX += 30) wheel(7, 0);
		}
		if (twoMode == 2 && d > 1) {
			while (d / d0 > 1.15) { wheel(4, 1); d0 *= 1.15; }
			while (d / d0 < 1 / 1.15) { wheel(5, 1); d0 /= 1.15; }
		}
	}
}

static void onTime(void) {
	long long t = now();
	if (state == PENDING && longMs > 0 && t - downAt >= longMs) { click(3); state = DONE; }
	if (state == KEYS && pressed && repeats(pressed) && t >= repeatAt) { XTestFakeKeyEvent(dpy, heldCode, 0, 0); XTestFakeKeyEvent(dpy, heldCode, 1, 0); repeatAt = t + 60; }
	if (threeSince >= 0) {
		if (!threeSent && t - threeSince >= 2000) { askQuit(); threeSent = 1; }
		if (threeSent && t - threeSince >= 7000) { printf("force-quit\n"); kill(app, SIGKILL); threeSince = -1; }
	}
	/* The MPC's touch screen can lose a finger-up when two fingers lift together. After a two-finger
	   gesture or a finished one, a finger that reports nothing for half a second is taken as lifted. */
	int a, b, n = fingers(&a, &b);
	if (n && !three && ((state == TWO && n == 1) || state == DONE)) {
		int live = 0;
		for (int i = 0; i < SLOTS; i++) {
			if (fin[i].on && state == TWO && t - fin[i].last > 500) fin[i].on = 0;
			live += fin[i].on;
		}
		if (!live) step(0);
	}
}

static void onSignal(int s) { if (s == SIGTERM) quitAsked = 1; else if (s == SIGUSR2) jumpAsked = 1; else keysAsked = 1; }

int main(int argc, char **argv) {
	if (argc < 5) { fprintf(stderr, "usage: %s <pid> <rotation> <touch device> <long press ms>\n", argv[0]); return 2; }
	setvbuf(stdout, NULL, _IOLBF, 0);
	app = atoi(argv[1]);
	int r270 = strcmp(argv[2], "rotate-270") == 0;
	longMs = atoi(argv[4]);
	signal(SIGTERM, onSignal); signal(SIGUSR1, onSignal); signal(SIGUSR2, onSignal);

	int fd = open(argv[3], O_RDONLY | O_NONBLOCK);
	if (fd < 0) { printf("cannot open %s: %s\n", argv[3], strerror(errno)); return 1; }
	struct input_absinfo ax = { .maximum = 2047 }, ay = { .maximum = 2047 };
	ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax);
	ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay);

	dpy = XOpenDisplay(NULL);
	int e1, e2, e3, e4;
	if (!dpy || !XTestQueryExtension(dpy, &e1, &e2, &e3, &e4)) { printf("no X display or no XTEST\n"); return 1; }
	XSetErrorHandler(onError);
	int scr = DefaultScreen(dpy);
	XSetWindowAttributes wa = { .override_redirect = True, .background_pixel = BlackPixel(dpy, scr), .event_mask = ExposureMask };
	kb = XCreateWindow(dpy, RootWindow(dpy, scr), 0, H - KH, W, KH, 0, CopyFromParent, InputOutput, CopyFromParent,
		CWOverrideRedirect | CWBackPixel | CWEventMask, &wa);
	XStoreName(dpy, kb, "MPC keyboard");
	surf = cairo_xlib_surface_create(dpy, kb, DefaultVisual(dpy, scr), W, KH);

	int grabbed = ioctl(fd, EVIOCGRAB, 1) == 0;
	printf("touch %s: %d x %d, %s%s\n", argv[3], ax.maximum, ay.maximum, argv[2], grabbed ? "" : " (not grabbed)");

	struct pollfd p[2] = { { fd, POLLIN, 0 }, { ConnectionNumber(dpy), POLLIN, 0 } };
	int slot = 0, began = 0, taps = 0;
	double rawX[SLOTS] = {0}, rawY[SLOTS] = {0};
	while (kill(app, 0) == 0 || errno == EPERM) {
		XFlush(dpy);
		poll(p, 2, state == IDLE ? 200 : 20);
		if (p[0].revents & (POLLERR | POLLNVAL)) { printf("touch screen gone\n"); return 1; }
		if (quitAsked) { quitAsked = 0; askQuit(); }
		if (jumpAsked) { jumpAsked = 0; viewJump(); }
		if (keysAsked) { keysAsked = 0; showKeyboard(!kbShown, kbY == 0); }
		struct input_event ev;
		while (read(fd, &ev, sizeof ev) == sizeof ev) {
			if (ev.type == EV_ABS && ev.code == ABS_MT_SLOT) slot = ev.value >= 0 && ev.value < SLOTS ? ev.value : SLOTS - 1;
			else if (ev.type == EV_ABS && ev.code == ABS_MT_TRACKING_ID) {
				fin[slot].on = ev.value >= 0;
				if (ev.value >= 0) began = 1;
			}
			else if (ev.type == EV_ABS && ev.code == ABS_MT_POSITION_X) rawX[slot] = ev.value;
			else if (ev.type == EV_ABS && ev.code == ABS_MT_POSITION_Y) rawY[slot] = ev.value;
			else if (ev.type == EV_KEY && ev.code == BTN_TOUCH && !ev.value) { for (int i = 0; i < SLOTS; i++) fin[i].on = 0; }
			else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
				for (int i = 0; i < SLOTS; i++) {
					double px = rawX[i] / (ax.maximum + 1.0), py = rawY[i] / (ay.maximum + 1.0);
					double x = (r270 ? py : 1 - py) * W, y = (r270 ? 1 - px : px) * H;
					if (x != fin[i].x || y != fin[i].y || (began && i == slot)) fin[i].last = now();
					fin[i].x = x; fin[i].y = y;
				}
				if (began && taps < 100) { taps++; printf("finger %d at %.0f,%.0f\n", slot, fin[slot].x, fin[slot].y); }
				step(began);
				began = 0;
			}
		}
		onTime();
		if (state == IDLE) keepWhole();
		while (XPending(dpy)) {
			XEvent e;
			XNextEvent(dpy, &e);
			if (e.type == Expose && e.xexpose.count == 0) drawKeyboard();
			if (e.type == MappingNotify) XRefreshKeyboardMapping(&e.xmapping);
		}
	}
	return 0;
}
