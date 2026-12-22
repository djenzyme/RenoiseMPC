/*
 * mpc-inputs: finds the analogue inputs among the channels of the MPC's sound device.
 *
 * The device records 26 channels at once: the inputs and the audio a computer sends over USB. Listens
 * for a moment and prints "<first> <second>" (channels counted from 0) for the asound configuration,
 * and all levels to stderr. Analogue inputs always carry a little noise, unused USB channels are
 * exactly zero. If that gives no clear answer, it is the first two channels.
 */
#include <alsa/asoundlib.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
	snd_pcm_t *p;
	snd_pcm_hw_params_t *hw;
	unsigned ch = 0, rate = 44100;
	int e;
	int first = 0, second = 1;
	if ((e = snd_pcm_open(&p, "hw:0,0", SND_PCM_STREAM_CAPTURE, SND_PCM_NONBLOCK)) < 0) {
		fprintf(stderr, "inputs: cannot open the sound device: %s\n", snd_strerror(e));
		printf("0 1 0\n");
		return 0;
	}
	snd_pcm_nonblock(p, 0);
	snd_pcm_hw_params_alloca(&hw);
	snd_pcm_hw_params_any(p, hw);
	snd_pcm_hw_params_get_channels_max(hw, &ch);
	if ((e = snd_pcm_hw_params_set_access(p, hw, SND_PCM_ACCESS_RW_INTERLEAVED)) < 0
		|| (e = snd_pcm_hw_params_set_format(p, hw, SND_PCM_FORMAT_S32_LE)) < 0
		|| (e = snd_pcm_hw_params_set_channels(p, hw, ch)) < 0
		|| (e = snd_pcm_hw_params_set_rate_near(p, hw, &rate, 0)) < 0
		|| (e = snd_pcm_hw_params(p, hw)) < 0) {
		fprintf(stderr, "inputs: %u channels not accepted: %s\n", ch, snd_strerror(e));
		printf("0 1 0\n");
		return 0;
	}
	int *b = malloc(1024 * ch * sizeof(int));
	double *peak = calloc(ch, sizeof(double));
	for (int block = 0; block < 26; block++) {              /* 0.6 s; the first 0.2 s may click */
		long n = snd_pcm_readi(p, b, 1024);
		if (n < 0) { if (snd_pcm_recover(p, n, 1) < 0) break; continue; }
		if (block >= 9)
			for (long i = 0; i < n * ch; i++)
				if (fabs((double)b[i]) > peak[i % ch]) peak[i % ch] = fabs((double)b[i]);
	}
	snd_pcm_close(p);
	fprintf(stderr, "inputs: %u channels, level of each:", ch);
	for (unsigned c = 0; c < ch; c++)
		if (peak[c] > 0) fprintf(stderr, " %u:%.0fdB", c, 20 * log10(peak[c] / 2147483648.0));
		else fprintf(stderr, " %u:-", c);
	fprintf(stderr, "\n");
	if (ch > 2 && peak[0] == 0 && peak[1] == 0)
		for (unsigned c = 2; c + 1 < ch; c++)
			if (peak[c] > 0) { first = c; second = c + 1; break; }
	printf("%d %d %u\n", first, second, ch);
	return 0;
}
