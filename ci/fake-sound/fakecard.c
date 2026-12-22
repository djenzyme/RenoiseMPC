/* Tests only: GitHub's machines have no sound system. Makes one sound card appear in ALSA's card list; rtcap.so then
   opens mpc_out, which the test connects to a JACK server without hardware (it keeps real time). */
#include <alsa/asoundlib.h>
#include <string.h>
static int dummy;
int snd_card_next(int *c) { *c = *c < 0 ? 0 : -1; return 0; }
int snd_card_load(int c) { return c == 0; }
int snd_card_get_index(const char *s) { (void)s; return 0; }
int snd_card_get_name(int c, char **n) { (void)c; *n = strdup("Fake MPC"); return 0; }
int snd_card_get_longname(int c, char **n) { return snd_card_get_name(c, n); }
int snd_ctl_open(snd_ctl_t **h, const char *n, int m) { fprintf(stderr, "fakecard: ctl %s\n", n); (void)m; *h = (snd_ctl_t *)&dummy; return 0; }
int snd_ctl_close(snd_ctl_t *h) { (void)h; return 0; }
int snd_ctl_card_info(snd_ctl_t *h, snd_ctl_card_info_t *i) { (void)h; (void)i; return 0; }
const char *snd_ctl_card_info_get_name(const snd_ctl_card_info_t *i) { (void)i; return "Fake MPC"; }
const char *snd_ctl_card_info_get_id(const snd_ctl_card_info_t *i) { (void)i; return "MPC"; }
int snd_ctl_pcm_next_device(snd_ctl_t *h, int *d) { (void)h; *d = *d < 0 ? 0 : -1; return 0; }
int snd_ctl_pcm_info(snd_ctl_t *h, snd_pcm_info_t *i) { (void)h; (void)i; return 0; }
