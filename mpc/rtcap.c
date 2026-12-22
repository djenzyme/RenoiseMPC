/*
 * rtcap.so: loaded in front of the system libraries when Renoise starts (LD_PRELOAD). Renoise itself is not changed.
 *
 * 1. Its sound threads run at normal priority, but favoured (nice -16). At real-time priority, on all eight cores,
 *    they kept the MPC from serving its own USB sound device in time: choppy sound (v0.1). MPC_REALTIME=1 brings
 *    real-time priority back, limited to 40: the MPC's kernel serves the touch screen at 50.
 * 2. The MPC's sound device is opened through the ALSA configuration (mpc_out, mpc_in): 2 channels instead of
 *    30 out and 26 in. MPC_SOUND_DIRECT=1 leaves it alone.
 * 3. What is opened, and how often the sound ran dry, is written to stderr.
 */
#define _GNU_SOURCE
#include <alsa/asoundlib.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <errno.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

enum { TOP = 40 };
#define NEXT(name) static __typeof__(&name) next; if (!next) next = (__typeof__(&name))dlsym(RTLD_NEXT, #name)
static int realtime(void) { const char *e = getenv("MPC_REALTIME"); return e && *e == '1'; }
static struct sched_param cap(const struct sched_param *p) {
	struct sched_param q = *p;
	if (q.sched_priority > TOP) q.sched_priority = TOP;
	return q;
}
int sched_get_priority_max(int policy) { return policy == SCHED_FIFO || policy == SCHED_RR ? TOP : 0; }
int sched_setscheduler(pid_t pid, int policy, const struct sched_param *p) {
	NEXT(sched_setscheduler); if (!realtime()) return 0;
	struct sched_param q = cap(p); return next(pid, policy, &q);
}
int sched_setparam(pid_t pid, const struct sched_param *p) {
	NEXT(sched_setparam); if (!realtime()) return 0;
	struct sched_param q = cap(p); return next(pid, &q);
}
int pthread_setschedparam(pthread_t t, int policy, const struct sched_param *p) {
	NEXT(pthread_setschedparam); if (!realtime()) return 0;
	struct sched_param q = cap(p); return next(t, policy, &q);
}
int pthread_setschedprio(pthread_t t, int prio) {
	NEXT(pthread_setschedprio); if (!realtime()) return 0;
	return next(t, prio > TOP ? TOP : prio);
}
int pthread_attr_setschedparam(pthread_attr_t *a, const struct sched_param *p) {
	NEXT(pthread_attr_setschedparam); if (!realtime()) return 0;
	struct sched_param q = cap(p); return next(a, &q);
}

int pthread_attr_setschedpolicy(pthread_attr_t *a, int policy) {
	NEXT(pthread_attr_setschedpolicy); return realtime() ? next(a, policy) : 0;
}

/* ---- watch: favours the sound threads and reports how often the sound ran dry -------------------- */

static volatile int dry, writes;
static void *watch(void *x) {
	(void)x;
	int told = 0, seconds = 0;
	for (;; sleep(1)) {
		DIR *d = opendir("/proc/self/task");
		struct dirent *e;
		while (!realtime() && d && (e = readdir(d))) {
			char p[300], n[40] = "";
			snprintf(p, sizeof p, "/proc/self/task/%s/comm", e->d_name);
			FILE *f = fopen(p, "r");
			if (!f) continue;
			if (fgets(n, sizeof n, f) && !strncmp(n, "Audio Slave", 11) && getpriority(PRIO_PROCESS, atoi(e->d_name)) != -16)
				setpriority(PRIO_PROCESS, atoi(e->d_name), -16);
			fclose(f);
		}
		if (d) closedir(d);
		if (++seconds % 10 == 0 && (dry != told || seconds % 60 == 0)) {
			fprintf(stderr, "rtcap: %d s: sound ran dry %d times (%d blocks written)\n", seconds, dry, writes);
			told = dry;
		}
	}
	return NULL;
}
static void soundThread(void) {   /* called by the thread that feeds the sound device */
	static __thread int done;
	if (done) return;
	done = 1;
	if (!realtime()) setpriority(PRIO_PROCESS, syscall(SYS_gettid), -16);
}
snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t *pcm, const void *b, snd_pcm_uframes_t n) {
	NEXT(snd_pcm_writei);
	soundThread();
	snd_pcm_sframes_t r = next(pcm, b, n);
	if (r == -EPIPE) dry++;
	writes++;
	return r;
}
snd_pcm_sframes_t snd_pcm_avail_update(snd_pcm_t *pcm) {
	NEXT(snd_pcm_avail_update);
	snd_pcm_sframes_t r = next(pcm);
	if (r == -EPIPE) dry++;
	return r;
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
	static int started;
	pthread_t t;
	if (!started++ && pthread_create(&t, NULL, watch, NULL) == 0) pthread_detach(t);
	unsigned ch = 0, rate = 0; snd_pcm_uframes_t per = 0, buf = 0;
	snd_pcm_hw_params_get_channels(p, &ch); snd_pcm_hw_params_get_rate(p, &rate, 0);
	snd_pcm_hw_params_get_period_size(p, &per, 0); snd_pcm_hw_params_get_buffer_size(p, &buf);
	fprintf(stderr, "rtcap: %s: %u channels, %u Hz, period %lu, buffer %lu: %s\n", snd_pcm_name(pcm), ch, rate, per, buf,
		r < 0 ? snd_strerror(r) : "ok");
	return r;
}
