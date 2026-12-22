/*
 * rtcap.so: loaded in front of the system libraries when Renoise starts (LD_PRELOAD). Renoise itself is not changed.
 *
 * 1. Real-time priority is limited to 40. The MPC's kernel serves the touch screen at 50; a sound thread
 *    above that starves it (seen with Cardinal).
 * 2. The MPC's sound device is opened through the ALSA configuration (mpc_out, mpc_in): 2 channels instead of
 *    30 out and 26 in. MPC_SOUND_DIRECT=1 leaves it alone. What is opened is written to stderr.
 */
#define _GNU_SOURCE
#include <alsa/asoundlib.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TOP = 40 };
#define NEXT(name) static __typeof__(&name) next; if (!next) next = (__typeof__(&name))dlsym(RTLD_NEXT, #name)
static struct sched_param cap(const struct sched_param *p) {
	struct sched_param q = *p;
	if (q.sched_priority > TOP) q.sched_priority = TOP;
	return q;
}
int sched_get_priority_max(int policy) { return policy == SCHED_FIFO || policy == SCHED_RR ? TOP : 0; }
int sched_setscheduler(pid_t pid, int policy, const struct sched_param *p) {
	NEXT(sched_setscheduler); struct sched_param q = cap(p); return next(pid, policy, &q);
}
int sched_setparam(pid_t pid, const struct sched_param *p) {
	NEXT(sched_setparam); struct sched_param q = cap(p); return next(pid, &q);
}
int pthread_setschedparam(pthread_t t, int policy, const struct sched_param *p) {
	NEXT(pthread_setschedparam); struct sched_param q = cap(p); return next(t, policy, &q);
}
int pthread_setschedprio(pthread_t t, int prio) {
	NEXT(pthread_setschedprio); return next(t, prio > TOP ? TOP : prio);
}
int pthread_attr_setschedparam(pthread_attr_t *a, const struct sched_param *p) {
	NEXT(pthread_attr_setschedparam); struct sched_param q = cap(p); return next(a, &q);
}

static int direct(void) { const char *e = getenv("MPC_SOUND_DIRECT"); return e && *e == '1'; }
static int ours(const char *n) {
	return !strncmp(n, "hw:0", 4) || !strncmp(n, "plughw:0", 8) || !strcmp(n, "default")
		|| !strncmp(n, "hw:CARD=", 8) || !strncmp(n, "plughw:CARD=", 12);
}
int snd_pcm_open(snd_pcm_t **pcm, const char *name, snd_pcm_stream_t stream, int mode) {
	NEXT(snd_pcm_open);
	const char *to = !direct() && ours(name) ? (stream == SND_PCM_STREAM_PLAYBACK ? "mpc_out" : "mpc_in") : name;
	int r = next(pcm, to, stream, mode);
	fprintf(stderr, "rtcap: open %s %s as %s: %s\n", stream == SND_PCM_STREAM_PLAYBACK ? "playback" : "capture", name, to,
		r < 0 ? snd_strerror(r) : "ok");
	return r;
}
/* the conversion layer offers up to 10000 channels; Renoise would list them all */
int snd_pcm_hw_params_get_channels_max(const snd_pcm_hw_params_t *p, unsigned int *v) {
	NEXT(snd_pcm_hw_params_get_channels_max);
	int r = next(p, v);
	if (r >= 0 && !direct() && *v > 2) *v = 2;
	return r;
}
int snd_pcm_hw_params(snd_pcm_t *pcm, snd_pcm_hw_params_t *p) {
	NEXT(snd_pcm_hw_params);
	int r = next(pcm, p);
	unsigned ch = 0, rate = 0; snd_pcm_uframes_t per = 0, buf = 0;
	snd_pcm_hw_params_get_channels(p, &ch); snd_pcm_hw_params_get_rate(p, &rate, 0);
	snd_pcm_hw_params_get_period_size(p, &per, 0); snd_pcm_hw_params_get_buffer_size(p, &buf);
	fprintf(stderr, "rtcap: %s: %u channels, %u Hz, period %lu, buffer %lu: %s\n", snd_pcm_name(pcm), ch, rate, per, buf,
		r < 0 ? snd_strerror(r) : "ok");
	return r;
}
