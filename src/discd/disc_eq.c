#include <disc/eq.h>
#include <disc/paths.h>

#include "disc_fx.h"

#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECKS_PER_S 20

struct eqp {
	snd_pcm_extplug_t ext;
	char path[256];
	char fx_path[256];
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
};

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

static void reload(struct eqp *e, bool force)
{
	struct eq_filter f[EQ_MAX_FILTERS];
	struct eq_preset p;
	struct stat st;
	bool exists = !stat(e->path, &st);
	double pre = 0;
	int n = 0;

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
	eq_dsp_set(&e->dsp, f, n, pre);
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
	disc_fx_reset(&e->fx);
	e->since_check = 0;
	return 0;
}

static int eq_close(snd_pcm_extplug_t *ext)
{
	free(ext->private_data);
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
	snd_pcm_extplug_set_param_list(&e->ext, SND_PCM_EXTPLUG_HW_FORMAT, sizeof(formats) / sizeof(formats[0]), formats);
	snd_pcm_extplug_set_param_minmax(&e->ext, SND_PCM_EXTPLUG_HW_CHANNELS, 1, EQ_MAX_CH);
	snd_pcm_extplug_set_param_link(&e->ext, SND_PCM_EXTPLUG_HW_FORMAT, 1);
	snd_pcm_extplug_set_param_link(&e->ext, SND_PCM_EXTPLUG_HW_CHANNELS, 1);
	*pcmp = e->ext.pcm;
	return 0;
}
SND_PCM_PLUGIN_SYMBOL(disc_eq);
