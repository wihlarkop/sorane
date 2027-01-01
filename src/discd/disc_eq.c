#include <disc/eq.h>
#include <disc/meter.h>
#include <disc/paths.h>

#include "disc_fx.h"

#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CHECKS_PER_S 20

struct eqp {
	snd_pcm_extplug_t ext;
	char path[256];
	char fx_path[256];
	char quiz_path[256];
	struct stat quiz_stat;
	long long quiz_expires;
	bool quiz_checked, using_quiz;
	struct eq_dsp dsp;
	struct disc_fx fx;
	enum eq_fmt fmt;
	bool exists;
	ino_t ino;
	off_t size;
	struct timespec mtime;
	bool fx_exists;
	ino_t fx_ino;
	off_t fx_size;
	struct timespec fx_mtime;
	snd_pcm_uframes_t since_check;
	struct disc_meter *meter;
	int meter_decim;
	int32_t meter_lp[EQ_MAX_CH][3];
};

static uint64_t meter_mono_ms(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
		return 0;
	return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}

static void meter_open(struct eqp *e)
{
	const char *path = disc_run_path(DISC_METER_SHM_NAME);
	struct stat st;
	struct disc_meter *m;
	void *p;
	int fd;

	fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
	if (fd < 0)
		return;
	if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode)) {
		close(fd);
		return;
	}
	if (st.st_size < (off_t)sizeof(*m) && ftruncate(fd, (off_t)sizeof(*m)) < 0) {
		close(fd);
		return;
	}
	p = mmap(NULL, sizeof(*m), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	close(fd);
	if (p == MAP_FAILED)
		return;
	m = (struct disc_meter *)p;
	if (__atomic_load_n(&m->magic, __ATOMIC_ACQUIRE) != DISC_METER_MAGIC ||
	    __atomic_load_n(&m->version, __ATOMIC_ACQUIRE) != DISC_METER_VERSION) {
		__atomic_store_n(&m->magic, 0u, __ATOMIC_RELEASE);
		memset((char *)m + offsetof(struct disc_meter, seq), 0,
		       sizeof(*m) - offsetof(struct disc_meter, seq));
		__atomic_store_n(&m->version, DISC_METER_VERSION, __ATOMIC_RELEASE);
		__atomic_store_n(&m->magic, DISC_METER_MAGIC, __ATOMIC_RELEASE);
	}
	e->meter = m;
}

static void meter_close(struct eqp *e)
{
	if (e->meter) {
		munmap(e->meter, sizeof(*e->meter));
		e->meter = NULL;
	}
}

static inline int32_t meter_s32_to_q15(int32_t s)
{
	if (s == INT32_MIN)
		return -32767;
	if (s >= 0)
		return (int32_t)((uint32_t)s >> 16);
	return -(int32_t)((uint32_t)(-s) >> 16);
}

static inline int meter_fmt_width(enum eq_fmt fmt)
{
	switch (fmt) {
	case EQ_S16:
		return 2;
	case EQ_S24:
	case EQ_S32:
		return 4;
	case EQ_S24_3:
		return 3;
	default:
		return 0;
	}
}

static inline int32_t meter_sample_q15(enum eq_fmt fmt, const char *p)
{
	switch (fmt) {
	case EQ_S16: {
		int16_t v;
		memcpy(&v, p, 2);
		return v == INT16_MIN ? -32767 : (int32_t)v;
	}
	case EQ_S24: {
		int32_t v;
		memcpy(&v, p, 4);
		return meter_s32_to_q15((int32_t)((uint32_t)v << 8));
	}
	case EQ_S24_3: {
		const unsigned char *u = (const unsigned char *)p;
		uint32_t uv = (uint32_t)u[0] << 8 | (uint32_t)u[1] << 16 | (uint32_t)u[2] << 24;
		return meter_s32_to_q15((int32_t)uv);
	}
	case EQ_S32: {
		int32_t v;
		memcpy(&v, p, 4);
		return meter_s32_to_q15(v);
	}
	default:
		return 0;
	}
}

/* Signed shift rounding toward zero; v is bounded well inside INT32_MIN..INT32_MAX. */
static inline int32_t meter_sar(int32_t v, int shift)
{
	return v >= 0 ? (v >> shift) : -((-v) >> shift);
}

static uint32_t meter_isqrt64(uint64_t n)
{
	uint64_t op = n;
	uint64_t res = 0;
	uint64_t one = (uint64_t)1 << 62;

	while (one > op)
		one >>= 2;
	while (one != 0) {
		if (op >= res + one) {
			op -= res + one;
			res = (res >> 1) + one;
		} else {
			res >>= 1;
		}
		one >>= 2;
	}
	return (uint32_t)res;
}

static inline uint16_t meter_to_u16(uint32_t q15)
{
	uint32_t v = q15 >= 32767u ? 65535u : (q15 << 1);
	return (uint16_t)v;
}

/*
 * Lock-free, allocation-free, log-free level tap on post-EQ PCM output.
 * Fast-exits with zero clock calls when consumer_hb_ms == 0, and skips all
 * DSP math when the consumer heartbeat is stale (> DISC_METER_STALE_MS).
 */
static void meter_tap(struct eqp *e, char *const *dst, const int *dstep, snd_pcm_uframes_t size, unsigned int rate)
{
	struct disc_meter *m = e->meter;
	uint64_t now_ms, sum_sq[EQ_MAX_CH] = { 0 }, band_sq[EQ_MAX_CH][DISC_METER_BANDS] = { { 0 } };
	uint32_t hb, peak[EQ_MAX_CH] = { 0 }, rms[EQ_MAX_CH] = { 0 }, band[EQ_MAX_CH][DISC_METER_BANDS] = { { 0 } };
	uint32_t count = 0, seq;
	int nch = e->dsp.nch;
	int width = meter_fmt_width(e->fmt);
	snd_pcm_uframes_t decim;

	if (!m || !size || !width || nch < 1 || nch > EQ_MAX_CH)
		return;
	if (__atomic_load_n(&m->magic, __ATOMIC_RELAXED) != DISC_METER_MAGIC ||
	    __atomic_load_n(&m->version, __ATOMIC_RELAXED) != DISC_METER_VERSION)
		return;
	hb = __atomic_load_n(&m->consumer_hb_ms, __ATOMIC_ACQUIRE);
	if (!hb)
		return;
	now_ms = meter_mono_ms();
	if (!now_ms || (uint32_t)((uint32_t)now_ms - hb) > DISC_METER_STALE_MS)
		return;
	for (int c = 0; c < nch; c++) {
		if (!dst[c] || dstep[c] < width)
			return;
	}

	decim = e->meter_decim > 0 ? (snd_pcm_uframes_t)e->meter_decim : 1u;
	for (snd_pcm_uframes_t i = 0; i < size;) {
		for (int c = 0; c < nch; c++) {
			const char *p = dst[c] + (size_t)i * (size_t)dstep[c];
			int32_t x = meter_sample_q15(e->fmt, p);
			uint32_t ax = (uint32_t)(x < 0 ? -x : x);
			int32_t lp0 = e->meter_lp[c][0];
			int32_t lp1 = e->meter_lp[c][1];
			int32_t lp2 = e->meter_lp[c][2];
			int32_t b[DISC_METER_BANDS];

			if (ax > peak[c])
				peak[c] = ax;
			sum_sq[c] += (uint64_t)ax * (uint64_t)ax;

			lp0 += meter_sar(x - lp0, 5);
			lp1 += meter_sar(x - lp1, 3);
			lp2 += meter_sar(x - lp2, 1);
			e->meter_lp[c][0] = lp0;
			e->meter_lp[c][1] = lp1;
			e->meter_lp[c][2] = lp2;

			b[0] = lp0;
			b[1] = lp1 - lp0;
			b[2] = lp2 - lp1;
			b[3] = x - lp2;
			for (int k = 0; k < DISC_METER_BANDS; k++) {
				int32_t bv = b[k] < 0 ? -b[k] : b[k];
				if (bv > 32767)
					bv = 32767;
				band_sq[c][k] += (uint64_t)(uint32_t)bv * (uint64_t)(uint32_t)bv;
			}
		}
		count++;
		if (size - i <= decim)
			break;
		i += decim;
	}
	if (!count)
		return;

	for (int c = 0; c < nch; c++) {
		rms[c] = meter_isqrt64(sum_sq[c] / count);
		for (int k = 0; k < DISC_METER_BANDS; k++)
			band[c][k] = meter_isqrt64(band_sq[c][k] / count);
	}
	if (nch == 1) {
		peak[1] = peak[0];
		rms[1] = rms[0];
		for (int k = 0; k < DISC_METER_BANDS; k++)
			band[1][k] = band[0][k];
	}

	seq = __atomic_load_n(&m->seq, __ATOMIC_RELAXED);
	if (seq & 1u)
		return;
	if (!__atomic_compare_exchange_n(&m->seq, &seq, seq + 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
		return;
	__atomic_store_n(&m->last_audio_lo, (uint32_t)now_ms, __ATOMIC_RELAXED);
	__atomic_store_n(&m->last_audio_hi, (uint32_t)(now_ms >> 32), __ATOMIC_RELAXED);
	__atomic_store_n(&m->peak_l, meter_to_u16(peak[0]), __ATOMIC_RELAXED);
	__atomic_store_n(&m->peak_r, meter_to_u16(peak[1]), __ATOMIC_RELAXED);
	__atomic_store_n(&m->rms_l, meter_to_u16(rms[0]), __ATOMIC_RELAXED);
	__atomic_store_n(&m->rms_r, meter_to_u16(rms[1]), __ATOMIC_RELAXED);
	for (int k = 0; k < DISC_METER_BANDS; k++) {
		__atomic_store_n(&m->band_l[k], meter_to_u16(band[0][k]), __ATOMIC_RELAXED);
		__atomic_store_n(&m->band_r[k], meter_to_u16(band[1][k]), __ATOMIC_RELAXED);
	}
	__atomic_store_n(&m->rate, rate, __ATOMIC_RELAXED);
	__atomic_store_n(&m->seq, seq + 2u, __ATOMIC_RELEASE);
}

static void reload_fx(struct eqp *e, bool force)
{
	struct stat st;
	bool exists = !stat(e->fx_path, &st);
	char buf[64];
	int fd, cf = 0, nm = 0;
	size_t off = 0;

	if (!force && exists == e->fx_exists &&
	    (!exists || (st.st_ino == e->fx_ino && st.st_size == e->fx_size &&
			 st.st_mtim.tv_sec == e->fx_mtime.tv_sec &&
			 st.st_mtim.tv_nsec == e->fx_mtime.tv_nsec)))
		return;
	if (!exists) {
		e->fx_exists = false;
		disc_fx_set(&e->fx, 0, 0);
		return;
	}
	fd = open(e->fx_path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return;
	while (off < sizeof(buf) - 1) {
		ssize_t r = read(fd, buf + off, sizeof(buf) - 1 - off);
		if (r > 0)
			off += (size_t)r;
		else if (r == 0 || errno != EINTR)
			break;
	}
	close(fd);
	buf[off] = 0;
	e->fx_exists = true;
	e->fx_ino = st.st_ino;
	e->fx_size = st.st_size;
	e->fx_mtime = st.st_mtim;
	disc_fx_parse_kv(buf, &cf, &nm);
	disc_fx_set(&e->fx, cf, nm);
}

static bool same_file(const struct stat *a, const struct stat *b)
{
	return a->st_ino == b->st_ino && a->st_size == b->st_size && a->st_mtim.tv_sec == b->st_mtim.tv_sec &&
	       a->st_mtim.tv_nsec == b->st_mtim.tv_nsec;
}

/* The PCM consumer enforces the lease even if the system service is killed. */
static bool reload_quiz(struct eqp *e, bool force)
{
	struct timespec ts;
	struct stat st;
	long long now, expires;
	int left, right;
	struct eq_preset p;
	struct eq_filter f[EQ_MAX_FILTERS];
	char text[EQ_QUIZ_BUFFER];
	FILE *file;
	size_t len;

	if (!e->quiz_path[0] || clock_gettime(CLOCK_MONOTONIC, &ts) || stat(e->quiz_path, &st)) {
		e->quiz_checked = false;
		return false;
	}
	now = ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
	if (!force && e->quiz_checked && same_file(&st, &e->quiz_stat))
		return now < e->quiz_expires;
	e->quiz_checked = true;
	e->quiz_stat = st;
	e->quiz_expires = 0;
	if (!S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size >= (off_t)sizeof(text) ||
	    !(file = fopen(e->quiz_path, "r")))
		return false;
	len = fread(text, 1, sizeof(text) - 1, file);
	bool read_ok = !ferror(file);
	fclose(file);
	text[len] = 0;
	if (!read_ok || sscanf(text, EQ_QUIZ_HEADER "%lld %d %d", &expires, &left, &right) != 3 ||
	    expires <= now || expires > now + EQ_QUIZ_LEASE_MS || left < 0 || left > EQ_QUIZ_MAX_TRIM ||
	    right < 0 || right > EQ_QUIZ_MAX_TRIM || ((left || right) && e->dsp.nch != 2))
		return false;
	eq_parse(text, &p);
	if (p.auto_preamp || p.preamp > 0)
		return false;
	eq_dsp_set_faded(&e->dsp, f, eq_flatten(&p, true, true, f), p.preamp);
	eq_dsp_trim(&e->dsp, left, right);
	e->quiz_expires = expires;
	return true;
}

static void reload(struct eqp *e, bool force)
{
	struct eq_filter f[EQ_MAX_FILTERS];
	struct eq_preset p;
	struct stat st;
	bool exists = !stat(e->path, &st);
	double pre = 0;
	int n = 0;

	if (reload_quiz(e, force)) {
		e->using_quiz = true;
		return;
	}
	force = force || e->using_quiz;
	if (!force && exists == e->exists &&
	    (!exists || (st.st_ino == e->ino && st.st_size == e->size && st.st_mtim.tv_sec == e->mtime.tv_sec &&
			 st.st_mtim.tv_nsec == e->mtime.tv_nsec)))
		return;
	e->exists = exists;
	if (exists) {
		e->ino = st.st_ino;
		e->size = st.st_size;
		e->mtime = st.st_mtim;
	}
	if (exists && !eq_load_file(e->path, &p)) {
		n = eq_flatten(&p, true, true, f);
		pre = eq_preamp_db(&p);
	}
	eq_dsp_trim(&e->dsp, 0, 0);
	if (e->using_quiz)
		eq_dsp_set_faded(&e->dsp, f, n, pre);
	else
		eq_dsp_set(&e->dsp, f, n, pre);
	e->using_quiz = false;
}

static snd_pcm_sframes_t eq_transfer(snd_pcm_extplug_t *ext, const snd_pcm_channel_area_t *dst_areas, snd_pcm_uframes_t dst_offset,
				     const snd_pcm_channel_area_t *src_areas, snd_pcm_uframes_t src_offset, snd_pcm_uframes_t size)
{
	struct eqp *e = ext->private_data;
	const char *src[EQ_MAX_CH];
	char *dst[EQ_MAX_CH];
	int sstep[EQ_MAX_CH], dstep[EQ_MAX_CH];
	snd_pcm_uframes_t check_every = ext->rate > CHECKS_PER_S ? ext->rate / CHECKS_PER_S : 1;
	bool eq_off, fx_off;

	e->since_check += size;
	if (e->since_check >= check_every) {
		e->since_check = 0;
		reload(e, false);
		reload_fx(e, false);
	}
	for (int c = 0; c < e->dsp.nch; c++) {
		src[c] = (const char *)src_areas[c].addr + (src_areas[c].first + src_areas[c].step * src_offset) / 8;
		dst[c] = (char *)dst_areas[c].addr + (dst_areas[c].first + dst_areas[c].step * dst_offset) / 8;
		sstep[c] = src_areas[c].step / 8;
		dstep[c] = dst_areas[c].step / 8;
	}
	eq_off = eq_dsp_bypass(&e->dsp);
	fx_off = disc_fx_bypass(&e->fx);
	if (fx_off) {
		eq_dsp_run(&e->dsp, e->fmt, src, sstep, dst, dstep, size);
	} else if (eq_off) {
		disc_fx_run(&e->fx, e->fmt, src, sstep, dst, dstep, size);
	} else {
		uint32_t scratch[DISC_FX_BLOCK * EQ_MAX_CH];
		int w = disc_fx_fmt_width(e->fmt);
		int nch = e->dsp.nch;
		int tstep[EQ_MAX_CH];
		char *tdst[EQ_MAX_CH];
		const char *tsrc[EQ_MAX_CH];
		size_t done = 0;

		for (int c = 0; c < nch; c++) {
			tdst[c] = (char *)scratch + c * w;
			tsrc[c] = tdst[c];
			tstep[c] = nch * w;
		}
		while (done < size) {
			size_t n = size - done;
			const char *schunk[EQ_MAX_CH];
			char *dchunk[EQ_MAX_CH];

			if (n > DISC_FX_BLOCK)
				n = DISC_FX_BLOCK;
			for (int c = 0; c < nch; c++) {
				schunk[c] = src[c] + done * (size_t)sstep[c];
				dchunk[c] = dst[c] + done * (size_t)dstep[c];
			}
			eq_dsp_run(&e->dsp, e->fmt, schunk, sstep, tdst, tstep, n);
			disc_fx_run(&e->fx, e->fmt, tsrc, tstep, dchunk, dstep, n);
			done += n;
		}
	}
	meter_tap(e, dst, dstep, size, ext->rate);
	return size;
}

static int eq_hw_params(snd_pcm_extplug_t *ext, snd_pcm_hw_params_t *params)
{
	struct eqp *e = ext->private_data;

	(void)params;
	switch (ext->format) {
	case SND_PCM_FORMAT_S16_LE:
		e->fmt = EQ_S16;
		break;
	case SND_PCM_FORMAT_S24_LE:
		e->fmt = EQ_S24;
		break;
	case SND_PCM_FORMAT_S24_3LE:
		e->fmt = EQ_S24_3;
		break;
	case SND_PCM_FORMAT_S32_LE:
		e->fmt = EQ_S32;
		break;
	default:
		return -EINVAL;
	}
	eq_dsp_init(&e->dsp, ext->channels, ext->rate);
	e->meter_decim = ext->rate > 64000 ? (int)((ext->rate + 24000) / 48000) : 1;
	memset(e->meter_lp, 0, sizeof(e->meter_lp));
	disc_fx_init(&e->fx, ext->channels, ext->rate);
	reload(e, true);
	reload_fx(e, true);
	return 0;
}

static int eq_init(snd_pcm_extplug_t *ext)
{
	struct eqp *e = ext->private_data;

	reload(e, false);
	reload_fx(e, false);
	eq_dsp_reset(&e->dsp);
	memset(e->meter_lp, 0, sizeof(e->meter_lp));
	disc_fx_reset(&e->fx);
	e->since_check = 0;
	return 0;
}

static int eq_close(snd_pcm_extplug_t *ext)
{
	struct eqp *e = ext->private_data;

	meter_close(e);
	free(e);
	return 0;
}

static const snd_pcm_extplug_callback_t callbacks = {
	.transfer = eq_transfer,
	.close = eq_close,
	.hw_params = eq_hw_params,
	.init = eq_init,
};

static bool output_valid(const char *s)
{
	if (!*s || strlen(s) > 16)
		return false;
	for (; *s; s++)
		if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '_'))
			return false;
	return true;
}

SND_PCM_PLUGIN_DEFINE_FUNC(disc_eq)
{
	static const unsigned int formats[] = { SND_PCM_FORMAT_S16_LE, SND_PCM_FORMAT_S24_LE, SND_PCM_FORMAT_S24_3LE,
						SND_PCM_FORMAT_S32_LE };
	snd_config_iterator_t i, next;
	snd_config_t *slave = NULL;
	const char *output = "dac";
	char file[32];
	struct eqp *e;
	int err;

	snd_config_for_each(i, next, conf) {
		snd_config_t *n = snd_config_iterator_entry(i);
		const char *id;

		if (snd_config_get_id(n, &id) < 0)
			continue;
		if (!strcmp(id, "comment") || !strcmp(id, "type") || !strcmp(id, "hint"))
			continue;
		if (!strcmp(id, "slave")) {
			slave = n;
		} else if (!strcmp(id, "output")) {
			if (snd_config_get_string(n, &output) < 0 || !output_valid(output)) {
				SNDERR("disc_eq: output must be a short lowercase name");
				return -EINVAL;
			}
		} else {
			SNDERR("disc_eq: unknown field %s", id);
			return -EINVAL;
		}
	}
	if (!slave) {
		SNDERR("disc_eq: no slave");
		return -EINVAL;
	}
	e = calloc(1, sizeof(*e));
	if (!e)
		return -ENOMEM;
	snprintf(file, sizeof(file), "eq.%s", output);
	snprintf(e->path, sizeof(e->path), "%s", disc_run_path(file));
	snprintf(e->fx_path, sizeof(e->fx_path), "%s", disc_run_path("fx"));
	if (!strcmp(output, "dac"))
		snprintf(e->quiz_path, sizeof(e->quiz_path), "%s", disc_run_path(EQ_QUIZ_FILE));
	eq_dsp_init(&e->dsp, 2, 48000);
	disc_fx_init(&e->fx, 2, 48000);
	e->ext.version = SND_PCM_EXTPLUG_VERSION;
	e->ext.name = "discfw equalizer";
	e->ext.callback = &callbacks;
	e->ext.private_data = e;
	err = snd_pcm_extplug_create(&e->ext, name, root, slave, stream, mode);
	if (err < 0) {
		free(e);
		return err;
	}
	meter_open(e);
	snd_pcm_extplug_set_param_list(&e->ext, SND_PCM_EXTPLUG_HW_FORMAT, sizeof(formats) / sizeof(formats[0]), formats);
	snd_pcm_extplug_set_param_minmax(&e->ext, SND_PCM_EXTPLUG_HW_CHANNELS, 1, EQ_MAX_CH);
	snd_pcm_extplug_set_param_link(&e->ext, SND_PCM_EXTPLUG_HW_FORMAT, 1);
	snd_pcm_extplug_set_param_link(&e->ext, SND_PCM_EXTPLUG_HW_CHANNELS, 1);
	*pcmp = e->ext.pcm;
	return 0;
}
SND_PCM_PLUGIN_SYMBOL(disc_eq);
