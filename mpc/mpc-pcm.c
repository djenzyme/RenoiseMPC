/*
 * mpc-pcm: ALSA plug-in "mpc", the sound device Renoise sees on the MPC.
 *
 * Renoise waits for the sound device to announce free space. With the MPC's own device that announcement
 * came only when the buffer had already run dry, at any buffer size (v0.1, v0.2: 25 gaps a second). So Renoise fills a
 * buffer here, and a thread of our own feeds the device with plain blocking writes, three blocks ahead, as in
 * CardinalMPC. The thread never stops while the device is open: when Renoise has nothing ready it plays silence.
 *
 *   pcm_type.mpc { lib "/opt/mpc/mpc-pcm.so" }
 *   pcm.x { type mpc slave "mpc_hw" }
 */
#define _GNU_SOURCE
#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

enum { BLOCK = 256, RING = 16384 };   /* frames */

typedef struct {
	snd_pcm_ioplug_t io;
	char *slave;
	snd_pcm_t *hw;
	pthread_t thread;
	atomic_int quit;
	pthread_mutex_t lock;            /* the fields below */
	int threadOn, running, signalled;
	uint64_t wr, rd;                 /* frames written by Renoise, played */
	snd_pcm_uframes_t boundary, availMin;
	unsigned late, gaps;             /* blocks Renoise had not filled in time; the device itself ran dry */
	int32_t ring[RING][2];
} Mpc;

static double now(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

/* the event file is readable exactly while Renoise can write; called with the lock held */
static void tell(Mpc *m) {
	uint64_t v = 1;
	const snd_pcm_uframes_t space = m->io.buffer_size - (m->wr - m->rd);
	const int can = space >= m->availMin;
	if (can && !m->signalled) { if (write(m->io.poll_fd, &v, 8) == 8) m->signalled = 1; }
	else if (!can && m->signalled) { if (read(m->io.poll_fd, &v, 8) == 8) m->signalled = 0; }
}

static void *feed(void *x) {
	Mpc *m = x;
	int32_t out[BLOCK][2];
	unsigned blocks = 0, late = 0, gaps = 0;
	double said = now();
	setpriority(PRIO_PROCESS, syscall(SYS_gettid), -19);
	pthread_setname_np(pthread_self(), "MPC sound");
	while (!m->quit) {
		memset(out, 0, sizeof out);
		pthread_mutex_lock(&m->lock);
		if (m->running) {
			uint64_t n = m->wr - m->rd;
			if (n > BLOCK) n = BLOCK;
			for (unsigned i = 0; i < n; i++) {
				out[i][0] = m->ring[(m->rd + i) % RING][0];
				out[i][1] = m->ring[(m->rd + i) % RING][1];
			}
			m->rd += n;
			if (n < BLOCK) m->late++;
			tell(m);
		}
		late = m->late; gaps = m->gaps;
		pthread_mutex_unlock(&m->lock);
		snd_pcm_sframes_t r = 0;
		for (int at = 0; at < BLOCK && !m->quit; at += r) {
			r = snd_pcm_writei(m->hw, out[at], BLOCK - at);
			if (r < 0) {
				m->gaps++;
				if (snd_pcm_recover(m->hw, r, 1) < 0) usleep(20000);
				r = 0;
			}
		}
		blocks++;
		if (now() - said >= 10) {
			fprintf(stderr, "mpc-pcm: %u blocks, Renoise late %u times, device ran dry %u times\n", blocks, late, gaps);
			said = now();
		}
	}
	fprintf(stderr, "mpc-pcm: closing after %u blocks, Renoise late %u times, device ran dry %u times\n", blocks, late, gaps);
	return NULL;
}

static void stopThread(Mpc *m) {
	if (!m->threadOn) return;
	m->quit = 1;
	pthread_join(m->thread, NULL);
	m->threadOn = 0; m->quit = 0;
	snd_pcm_drop(m->hw);
}

static int cbStart(snd_pcm_ioplug_t *io) {
	Mpc *m = io->private_data;
	pthread_mutex_lock(&m->lock);
	m->running = 1;
	pthread_mutex_unlock(&m->lock);
	return 0;
}
static int cbStop(snd_pcm_ioplug_t *io) {
	Mpc *m = io->private_data;
	pthread_mutex_lock(&m->lock);
	m->running = 0;
	pthread_mutex_unlock(&m->lock);
	return 0;
}
static int cbPrepare(snd_pcm_ioplug_t *io) {
	Mpc *m = io->private_data;
	pthread_mutex_lock(&m->lock);
	m->running = 0; m->wr = m->rd = 0;
	tell(m);
	pthread_mutex_unlock(&m->lock);
	if (!m->threadOn) {
		int e = snd_pcm_set_params(m->hw, SND_PCM_FORMAT_S32_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, 44100, 1,
			(unsigned)(BLOCK * 3 * 1000000LL / 44100));
		if (e < 0) { fprintf(stderr, "mpc-pcm: device: %s\n", snd_strerror(e)); return e; }
		snd_pcm_uframes_t b = 0, p = 0;
		snd_pcm_get_params(m->hw, &b, &p);
		fprintf(stderr, "mpc-pcm: device buffer %lu, period %lu; Renoise buffer %lu, period %lu\n", b, p, io->buffer_size, io->period_size);
		m->threadOn = pthread_create(&m->thread, NULL, feed, m) == 0;
		if (!m->threadOn) return -EAGAIN;
	}
	return 0;
}
static snd_pcm_sframes_t cbPointer(snd_pcm_ioplug_t *io) {
	Mpc *m = io->private_data;
	pthread_mutex_lock(&m->lock);
	snd_pcm_sframes_t r = m->rd % (m->boundary ? m->boundary : io->buffer_size);
	pthread_mutex_unlock(&m->lock);
	return r;
}
static snd_pcm_sframes_t cbTransfer(snd_pcm_ioplug_t *io, const snd_pcm_channel_area_t *a, snd_pcm_uframes_t off, snd_pcm_uframes_t n) {
	Mpc *m = io->private_data;
	pthread_mutex_lock(&m->lock);
	for (int c = 0; c < 2; c++) {
		const char *s = (const char *)a[c].addr + (a[c].first + off * a[c].step) / 8;
		for (snd_pcm_uframes_t i = 0; i < n; i++, s += a[c].step / 8)
			m->ring[(m->wr + i) % RING][c] = *(const int32_t *)s;
	}
	m->wr += n;
	tell(m);
	pthread_mutex_unlock(&m->lock);
	return n;
}
static int cbSwParams(snd_pcm_ioplug_t *io, snd_pcm_sw_params_t *p) {
	Mpc *m = io->private_data;
	pthread_mutex_lock(&m->lock);
	snd_pcm_sw_params_get_boundary(p, &m->boundary);
	snd_pcm_sw_params_get_avail_min(p, &m->availMin);
	fprintf(stderr, "mpc-pcm: Renoise asks to be woken at %lu free frames of %lu\n", m->availMin, io->buffer_size);
	if (m->availMin > io->period_size) m->availMin = io->period_size;   /* never wait for an empty buffer */
	if (m->availMin < 1) m->availMin = 1;
	tell(m);
	pthread_mutex_unlock(&m->lock);
	return 0;
}
static int cbRevents(snd_pcm_ioplug_t *io, struct pollfd *p, unsigned n, unsigned short *r) {
	(void)io; (void)n;
	*r = p[0].revents & POLLIN ? POLLOUT : p[0].revents & ~POLLIN;
	return 0;
}
static int cbHwFree(snd_pcm_ioplug_t *io) { stopThread(io->private_data); return 0; }
static int cbClose(snd_pcm_ioplug_t *io) {
	Mpc *m = io->private_data;
	stopThread(m);
	snd_pcm_close(m->hw);
	close(io->poll_fd);
	free(m->slave); free(m);
	return 0;
}
static const snd_pcm_ioplug_callback_t callbacks = {
	.start = cbStart, .stop = cbStop, .pointer = cbPointer, .transfer = cbTransfer, .prepare = cbPrepare,
	.sw_params = cbSwParams, .hw_free = cbHwFree, .close = cbClose, .poll_revents = cbRevents,
};

SND_PCM_PLUGIN_DEFINE_FUNC(mpc) {
	const char *slave = "mpc_hw";
	snd_config_iterator_t i, next;
	(void)root;
	snd_config_for_each(i, next, conf) {
		snd_config_t *n = snd_config_iterator_entry(i);
		const char *id;
		if (snd_config_get_id(n, &id) < 0 || !strcmp(id, "type") || !strcmp(id, "comment") || !strcmp(id, "hint")) continue;
		if (!strcmp(id, "slave") && snd_config_get_string(n, &slave) == 0) continue;
		SNDERR("mpc: unknown field %s", id);
		return -EINVAL;
	}
	if (stream != SND_PCM_STREAM_PLAYBACK) return -EINVAL;
	Mpc *m = calloc(1, sizeof *m);
	if (!m) return -ENOMEM;
	m->slave = strdup(slave); m->availMin = 1;
	pthread_mutex_init(&m->lock, NULL);
	/* opened without waiting: a busy device fails at once instead of hanging */
	int e = snd_pcm_open(&m->hw, slave, SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK);
	if (e < 0) { free(m->slave); free(m); return e; }
	snd_pcm_nonblock(m->hw, 0);
	m->io.version = SND_PCM_IOPLUG_VERSION;
	m->io.name = "MPC sound thread";
	m->io.callback = &callbacks;
	m->io.private_data = m;
	m->io.flags = SND_PCM_IOPLUG_FLAG_BOUNDARY_WA;
	m->io.poll_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	m->io.poll_events = POLLIN;
	m->io.mmap_rw = 0;
	e = snd_pcm_ioplug_create(&m->io, name, stream, mode);
	if (e < 0) { snd_pcm_close(m->hw); close(m->io.poll_fd); free(m->slave); free(m); return e; }
	static const unsigned access[] = { SND_PCM_ACCESS_RW_INTERLEAVED, SND_PCM_ACCESS_RW_NONINTERLEAVED };
	static const unsigned format[] = { SND_PCM_FORMAT_S32_LE };
	if ((e = snd_pcm_ioplug_set_param_list(&m->io, SND_PCM_IOPLUG_HW_ACCESS, 2, access)) < 0
		|| (e = snd_pcm_ioplug_set_param_list(&m->io, SND_PCM_IOPLUG_HW_FORMAT, 1, format)) < 0
		|| (e = snd_pcm_ioplug_set_param_minmax(&m->io, SND_PCM_IOPLUG_HW_CHANNELS, 2, 2)) < 0
		|| (e = snd_pcm_ioplug_set_param_minmax(&m->io, SND_PCM_IOPLUG_HW_RATE, 44100, 44100)) < 0
		|| (e = snd_pcm_ioplug_set_param_minmax(&m->io, SND_PCM_IOPLUG_HW_PERIOD_BYTES, 128 * 8, 4096 * 8)) < 0
		|| (e = snd_pcm_ioplug_set_param_minmax(&m->io, SND_PCM_IOPLUG_HW_PERIODS, 2, 4)) < 0) {
		snd_pcm_ioplug_delete(&m->io);
		return e;
	}
	*pcmp = m->io.pcm;
	return 0;
}
SND_PCM_PLUGIN_SYMBOL(mpc);
