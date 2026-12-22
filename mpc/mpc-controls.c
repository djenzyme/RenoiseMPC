/*
 * mpc-controls <Renoise pid> <mpc-touch pid> <quit note> <hold ms> <note of pad 1>
 *
 * Connects the MPC's own controls, and MIDI gear plugged into the MPC, to Renoise. Reads the ALSA sequencer;
 * the pads go to
 * Renoise as MIDI, the buttons through its OSC server (UDP 8000) and as key presses (XTEST).
 *
 *   pads                notes for the selected instrument and track, with velocity
 *   - / +               Renoise's octave down / up (the pads follow it)
 *   PLAY                play / stop          PLAY START   play the song from the top
 *   STOP                stop; hold = quit    REC          edit mode on / off
 *   UNDO  SAVE  LOAD    undo, save, load     LOOP         loop the pattern on / off
 *   wheel               line up / down       step < >     cursor left / right
 *   bar << >>           previous / next track             NOTES   on-screen keyboard
 *   MAIN                view to the left / right side, when Renoise is larger than the screen
 *   step buttons 1-8    Renoise's layouts 1-8 (F1-F8)
 *   step buttons 9-16   show / hide: 9 top, 10 bottom, 11 right, 12 disk browser, 13 pattern matrix;
 *                       14 instrument editor, 15 back to the pattern, 16 on-screen keyboard
 *
 * Other MIDI inputs (USB, DIN) are connected to Renoise's own "MIDI In Port A".
 * "mpc-controls --send <channel> <note> <velocity>" acts once as if that note had come in (tests).
 */
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>
#include <alsa/asoundlib.h>
#include <arpa/inet.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static Display *dpy;
static int sock = -1, padBase = 48;
static pid_t app, touch;

static long long nowMs(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* ---- to Renoise -------------------------------------------------------------------------------- */

static int put(char *b, int at, const char *s) {   /* OSC string: zero-terminated, padded to 4 bytes */
	int n = strlen(s) + 1;
	memcpy(b + at, s, n);
	for (at += n; at & 3; at++) b[at] = 0;
	return at;
}
static void sendOsc(const char *b, int n) {
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(8000), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
	if (sock < 0) sock = socket(AF_INET, SOCK_DGRAM, 0);
	sendto(sock, b, n, MSG_NOSIGNAL, (struct sockaddr *)&a, sizeof a);
}
/* Renoise 3.5.5 crashes when a message arrives while its Preferences are open and a song is being loaded
   (its list of received messages): the buttons that need messages wait until the window is closed. */
static int preferencesOpen(void) {
	Atom type; int fmt, open = 0; unsigned long n = 0, left; unsigned char *d = NULL;
	if (!dpy) return 0;
	XGetWindowProperty(dpy, DefaultRootWindow(dpy), XInternAtom(dpy, "_NET_CLIENT_LIST", 0), 0, 100, 0, XA_WINDOW, &type, &fmt, &n, &left, &d);
	for (unsigned long i = 0; d && i < n; i++) {
		char *name = NULL;
		if (XFetchName(dpy, ((Window *)d)[i], &name) && name) { open |= strstr(name, "references") != NULL; XFree(name); }
	}
	if (d) XFree(d);
	return open;
}
static int onError(Display *d, XErrorEvent *e) { (void)d; (void)e; return 0; }   /* a window that just closed */

static void lua(const char *code) {
	if (preferencesOpen()) { printf("controls: Preferences is open, button ignored\n"); return; }
	char b[1024];
	int n = put(b, 0, "/renoise/evaluate");
	n = put(b, n, ",s");
	n = put(b, n, code);
	sendOsc(b, n);
}
static snd_seq_t *seqOut;
static int outPort = -1;
static void note(int on, int key, int velocity) {   /* as from a MIDI keyboard: selected instrument, can be recorded */
	if (seqOut) {   /* connected to Renoise's MIDI In Port A by connectAll */
		snd_seq_event_t e;
		snd_seq_ev_clear(&e);
		snd_seq_ev_set_source(&e, outPort);
		snd_seq_ev_set_subs(&e);
		snd_seq_ev_set_direct(&e);
		if (on) snd_seq_ev_set_noteon(&e, 0, key, velocity); else snd_seq_ev_set_noteoff(&e, 0, key, 0);
		snd_seq_event_output_direct(seqOut, &e);
		return;
	}
	char b[64];   /* without MIDI (tests): as a message */
	int n = put(b, 0, "/renoise/trigger/midi");
	n = put(b, n, ",i");
	uint32_t v = htonl((on ? 0x90 : 0x80) | key << 8 | velocity << 16);
	memcpy(b + n, &v, 4);
	sendOsc(b, n + 4);
}
static void key(KeySym s, int mods) {   /* mods: 1 Shift, 2 Ctrl, 4 Alt */
	static const KeySym m[3] = { XK_Shift_L, XK_Control_L, XK_Alt_L };
	if (!dpy) return;
	const int wait = mods ? 80 : 2;   /* ms; Renoise must still see Shift, Ctrl or Alt held when it gets to the key */
	for (int i = 0; i < 3; i++) if (mods >> i & 1) XTestFakeKeyEvent(dpy, XKeysymToKeycode(dpy, m[i]), 1, 0);
	KeyCode c = XKeysymToKeycode(dpy, s);
	XTestFakeKeyEvent(dpy, c, 1, wait); XTestFakeKeyEvent(dpy, c, 0, wait);
	for (int i = 2; i >= 0; i--) if (mods >> i & 1) XTestFakeKeyEvent(dpy, XKeysymToKeycode(dpy, m[i]), 0, wait);
	XFlush(dpy);
}

static void padsOff(void);
#define V "renoise.app().window"
#define T "renoise.song().transport"
static void buttonDown(int n) {
	switch (n) {
	case 0x52: lua("local t=" T " if t.playing then t:stop() else t:start(renoise.Transport.PLAYMODE_CONTINUE_PATTERN) end"); break;
	case 0x53: lua(T ":start_at(renoise.SongPos(1,1))"); break;
	case 0x51: lua(T ":stop()"); break;
	case 0x49: lua(T ".edit_mode=not " T ".edit_mode"); break;
	case 0x4A: lua(T ".loop_pattern=not " T ".loop_pattern"); break;
	case 0x43: lua("renoise.song():undo()"); break;
	case 0x32: key(XK_s, 2); break;
	case 0x29: key(XK_o, 2); break;
	case 0x44: key(XK_Left, 0); break;
	case 0x45: key(XK_Right, 0); break;
	case 0x47: lua("renoise.song():select_previous_track()"); break;
	case 0x48: lua("renoise.song():select_next_track()"); break;
	case 0x37: padsOff(); lua(T ".octave=math.max(0," T ".octave-1)"); break;
	case 0x36: padsOff(); lua(T ".octave=math.min(8," T ".octave+1)"); break;
	/* Not as Renoise's shortcuts (Alt + O ...): it looks at Alt only when it gets round to the key, and when it is
	   busy drawing Alt is up again by then. The letters alone are piano keys: notes instead of panels (v0.3). */
	case 0x64: lua(V ".upper_frame_is_visible=not " V ".upper_frame_is_visible"); break;
	case 0x65: lua(V ".lower_frame_is_visible=not " V ".lower_frame_is_visible"); break;
	case 0x66: lua("local w=" V " local on=not (w.disk_browser_is_visible or w.instrument_box_is_visible) "
		"w.disk_browser_is_visible=on w.instrument_box_is_visible=on"); break;
	case 0x67: lua(V ".disk_browser_is_visible=not " V ".disk_browser_is_visible"); break;
	case 0x68: lua(V ".pattern_matrix_is_visible=not " V ".pattern_matrix_is_visible"); break;
	case 0x69: lua(V ".active_middle_frame=renoise.ApplicationWindow.MIDDLE_FRAME_INSTRUMENT_SAMPLE_EDITOR"); break;
	case 0x6A: lua("renoise.app().window.active_middle_frame=renoise.ApplicationWindow.MIDDLE_FRAME_PATTERN_EDITOR"); break;
	case 0x34: if (touch > 0) kill(touch, SIGUSR2); break;
	case 0x6B: case 0x72: case 0x7F: if (touch > 0) kill(touch, SIGUSR1); break;
	default: if (n >= 0x5C && n <= 0x63) key(XK_F1 + n - 0x5C, 0);
	}
}

/* ---- pads (channel 10): the notes the pads are wired to, in pad order ---------------------------- */

static const int padNotes[16] = { 0x25, 0x24, 0x2A, 0x52, 0x28, 0x26, 0x2E, 0x2C, 0x30, 0x2F, 0x2D, 0x2B, 0x31, 0x37, 0x33, 0x35 };
static int sounding[16] = { [0 ... 15] = -1 };
static void padsOff(void) {
	for (int i = 0; i < 16; i++) if (sounding[i] >= 0) { note(0, sounding[i], 0); sounding[i] = -1; }
}
static void pad(int n, int velocity) {
	for (int i = 0; i < 16; i++) {
		if (padNotes[i] != n) continue;
		if (sounding[i] >= 0) { note(0, sounding[i], 0); sounding[i] = -1; }
		int k = padBase + i;
		if (velocity > 0 && k <= 119) { note(1, k, velocity); sounding[i] = k; }
		return;
	}
}

/* ---- sequencer --------------------------------------------------------------------------------- */

static int me, myPort;
/* The MPC's controls come to us. Every other input goes to Renoise's port A, also gear plugged in later:
   called every two seconds; an existing connection is left as it is. */
static void connectAll(snd_seq_t *seq) {
	snd_seq_client_info_t *ci; snd_seq_port_info_t *pi;
	snd_seq_client_info_alloca(&ci); snd_seq_port_info_alloca(&pi);
	int rc = -1, rp = -1;
	for (int pass = 0; pass < 2; pass++) {
		snd_seq_client_info_set_client(ci, -1);
		while (snd_seq_query_next_client(seq, ci) >= 0) {
			int c = snd_seq_client_info_get_client(ci);
			const char *cn = snd_seq_client_info_get_name(ci);
			if (c == 0) continue;
			snd_seq_port_info_set_client(pi, c); snd_seq_port_info_set_port(pi, -1);
			while (snd_seq_query_next_port(seq, pi) >= 0) {
				int p = snd_seq_port_info_get_port(pi);
				const char *pn = snd_seq_port_info_get_name(pi);
				unsigned caps = snd_seq_port_info_get_capability(pi);
				if (pass == 0) {
					if (strstr(pn, "MIDI In Port A")) { rc = c; rp = p; }
					continue;
				}
				const unsigned need = SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ;
				if ((caps & need) != need) continue;
				if (strstr(cn, "enoise") || strstr(pn, "enoise") || strstr(cn, "Midi Through") || strstr(cn, "JUCE")) continue;
				if (strstr(cn, "MPC") && (strstr(pn, "Public") || strstr(pn, "Private"))) {
					if (snd_seq_connect_from(seq, myPort, c, p) == 0) printf("controls: MPC %d:%d %s\n", c, p, pn);
				}
				else if (rc >= 0) {
					snd_seq_port_subscribe_t *s;
					snd_seq_port_subscribe_alloca(&s);
					snd_seq_addr_t from = { c, p }, to = { rc, rp };
					snd_seq_port_subscribe_set_sender(s, &from); snd_seq_port_subscribe_set_dest(s, &to);
					if (snd_seq_subscribe_port(seq, s) == 0)   /* fails if already connected */
						printf("controls: %d:%d %s / %s to Renoise %d:%d\n", c, p, cn, pn, rc, rp);
				}
			}
		}
	}
}

static int alive(void) { return kill(app, 0) == 0 || errno == EPERM; }

int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IOLBF, 0);
	dpy = XOpenDisplay(NULL);
	XSetErrorHandler(onError);
	if (argc == 5 && !strcmp(argv[1], "--send")) {
		int ch = atoi(argv[2]), n = strtol(argv[3], NULL, 0), v = atoi(argv[4]);
		if (ch == 10) { pad(n, v); usleep(200000); pad(n, 0); }
		else buttonDown(n);
		if (dpy) XSync(dpy, 0);
		return 0;
	}
	if (argc == 3 && !strcmp(argv[1], "--lua")) { lua(argv[2]); return 0; }
	if (argc < 6) { fprintf(stderr, "usage: %s <pid> <touch pid> <quit note> <hold ms> <pad base>\n", argv[0]); return 2; }
	app = atoi(argv[1]); touch = atoi(argv[2]);
	int quit = strtol(argv[3], NULL, 0), hold = atoi(argv[4]);
	padBase = atoi(argv[5]);
	snd_seq_t *seq;
	if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0) { printf("controls: no ALSA sequencer\n"); return 1; }
	snd_seq_set_client_name(seq, "mpc-controls");
	me = snd_seq_client_id(seq);
	myPort = snd_seq_create_simple_port(seq, "in", SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE, SND_SEQ_PORT_TYPE_APPLICATION);
	outPort = snd_seq_create_simple_port(seq, "pads", SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ, SND_SEQ_PORT_TYPE_APPLICATION);
	if (outPort >= 0) seqOut = seq;
	int np = snd_seq_poll_descriptors_count(seq, POLLIN);
	struct pollfd *pf = calloc(np, sizeof *pf);
	snd_seq_poll_descriptors(seq, pf, np, POLLIN);
	long long held = -1, scan = 0;
	int asked = 0, logged = 0;
	while (alive()) {
		if (nowMs() >= scan) { connectAll(seq); scan = nowMs() + 2000; }
		poll(pf, np, 100);
		snd_seq_event_t *e;
		while (snd_seq_event_input(seq, &e) >= 0 && e) {
			if (e->type == SND_SEQ_EVENT_CONTROLLER && e->data.control.param == 0x64 && e->data.control.channel == 0) {
				int d = e->data.control.value;
				if (d > 64) d -= 128;
				for (; d > 0; d--) key(XK_Down, 0);
				for (; d < 0; d++) key(XK_Up, 0);
			}
			if (e->type != SND_SEQ_EVENT_NOTEON && e->type != SND_SEQ_EVENT_NOTEOFF) continue;
			int n = e->data.note.note, v = e->type == SND_SEQ_EVENT_NOTEON ? e->data.note.velocity : 0, ch = e->data.note.channel + 1;
			if (logged < 200) { logged++; printf("controls: channel %d note 0x%02x velocity %d\n", ch, n, v); }
			if (ch == 10) pad(n, v);
			if (ch != 1) continue;
			if (v) buttonDown(n);
			if (n == quit) { held = v ? nowMs() : -1; asked = 0; }
		}
		if (held < 0) continue;
		long long t = nowMs() - held;
		if (!asked && t >= hold) { asked = 1; if (touch <= 0 || kill(touch, SIGTERM) != 0) kill(app, SIGTERM); }
		else if (asked && t >= hold + 5000) { printf("controls: force-quit\n"); kill(app, SIGKILL); held = -1; }
	}
	return 0;
}
