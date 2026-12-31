#pragma once
/*
 * Optional low-CPU Crossfeed (Bauer/BS2B-inspired M/S low-frequency stage)
 * and Night Mode (stereo-linked soft-knee compressor + peak ceiling limiter)
 * for disc_eq.
 *
 * Real-time contract: zero malloc, zero locks, zero syscalls, zero logging.
 * Pure double-precision arithmetic matching src/common/eq.c.
 */

#include <disc/eq.h>

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define DISC_FX_BLOCK 256
#define DISC_FX_FS_MIN 8000.0
#define DISC_FX_FS_MAX 768000.0
#define DISC_FX_RAMP_MS 10.0
#define DISC_FX_DENORMAL 1e-20

enum disc_fx_cf {
	DISC_FX_CF_OFF = 0,
	DISC_FX_CF_SUBTLE = 1,
	DISC_FX_CF_STANDARD = 2,
	DISC_FX_CF_STRONG = 3,
	DISC_FX_CF_MAX = 3,
};

enum disc_fx_nm {
	DISC_FX_NM_OFF = 0,
	DISC_FX_NM_GENTLE = 1,
	DISC_FX_NM_STRONG = 2,
	DISC_FX_NM_MAX = 2,
};

struct disc_fx_cf_preset {
	double fc_hz;
	double feed_db;
	double headroom_db;
};

struct disc_fx_nm_preset {
	double thresh_db;
	double ratio;
	double knee_db;
	double makeup_db;
	double attack_s;
	double release_s;
	double ceil_db;
};

struct disc_fx {
	int nch;
	double fs;
	unsigned ramp_len;

	/* Crossfeed state */
	int cf_preset;
	double cf_b0;
	double cf_lp[EQ_MAX_CH];
	double cf_cur, cf_tgt, cf_step;
	double cf_gain_cur, cf_gain_tgt, cf_gain_step;
	unsigned cf_ramp_left;

	/* Night Mode state */
	int nm_preset;
	double nm_thresh_db;
	double nm_slope; /* (1 / ratio) - 1, negative */
	double nm_knee_db;
	double nm_makeup_db;
	double nm_att;
	double nm_rel;
	double nm_ceil;
	double nm_lim_rel;
	unsigned nm_ctrl_len;
	unsigned nm_ctrl_left;
	double nm_ctrl_slew;
	double nm_env;
	double nm_g_comp;
	double nm_g_comp_sm;
	double nm_g_comp_step;
	double nm_g_lim;
	double nm_mix_cur, nm_mix_tgt, nm_mix_step;
	unsigned nm_ramp_left;

	uint32_t rng;
};

static const struct disc_fx_cf_preset disc_fx_cf_table[DISC_FX_CF_MAX + 1] = {
	[DISC_FX_CF_OFF] = { 700.0, 0.0, 0.0 },
	[DISC_FX_CF_SUBTLE] = { 650.0, 9.5, -0.5 },
	[DISC_FX_CF_STANDARD] = { 700.0, 6.0, -1.0 },
	[DISC_FX_CF_STRONG] = { 700.0, 4.5, -1.5 },
};

static const struct disc_fx_nm_preset disc_fx_nm_table[DISC_FX_NM_MAX + 1] = {
	[DISC_FX_NM_OFF] = { 0.0, 1.0, 0.0, 0.0, 0.015, 0.250, -1.0 },
	[DISC_FX_NM_GENTLE] = { -18.0, 2.5, 10.0, 3.0, 0.015, 0.250, -1.0 },
	[DISC_FX_NM_STRONG] = { -24.0, 4.0, 12.0, 5.0, 0.010, 0.300, -1.0 },
};

static inline double disc_fx_db_lin(double db)
{
	return pow(10.0, db * (1.0 / 20.0));
}

static inline double disc_fx_clamp(double v, double lo, double hi)
{
	if (!isfinite(v))
		return lo;
	if (v < lo)
		return lo;
	if (v > hi)
		return hi;
	return v;
}

static inline double disc_fx_clamp_fs(double fs)
{
	if (!isfinite(fs) || fs < DISC_FX_FS_MIN)
		return DISC_FX_FS_MIN;
	if (fs > DISC_FX_FS_MAX)
		return DISC_FX_FS_MAX;
	return fs;
}

static inline double disc_fx_onepole_coeff(double tau_s, double fs)
{
	double denom = tau_s * fs;

	if (!isfinite(denom) || denom <= 0.0)
		return 1.0;
	return disc_fx_clamp(-expm1(-1.0 / denom), 0.0, 1.0);
}

static inline double disc_fx_lp_coeff(double fc_hz, double fs)
{
	double fc = disc_fx_clamp(fc_hz, 20.0, fs * 0.45);
	double w = 2.0 * M_PI * fc / fs;

	return disc_fx_clamp(-expm1(-w), 0.0, 1.0);
}

static inline double disc_fx_cf_alpha(double feed_db)
{
	double ratio = disc_fx_db_lin(-feed_db);

	return disc_fx_clamp(ratio / (1.0 + ratio), 0.0, 0.45);
}

static inline void disc_fx_update_cf_coeffs(struct disc_fx *f, bool ramp)
{
	const struct disc_fx_cf_preset *p = &disc_fx_cf_table[f->cf_preset];
	double tgt_a = 0.0, tgt_g = 1.0;

	if (f->nch >= 2 && f->cf_preset > DISC_FX_CF_OFF) {
		f->cf_b0 = disc_fx_lp_coeff(p->fc_hz, f->fs);
		tgt_a = disc_fx_cf_alpha(p->feed_db);
		tgt_g = disc_fx_db_lin(p->headroom_db);
	}
	f->cf_tgt = tgt_a;
	f->cf_gain_tgt = tgt_g;
	if (!ramp || f->nch < 2 || (fabs(tgt_a - f->cf_cur) < 1e-12 && fabs(tgt_g - f->cf_gain_cur) < 1e-12)) {
		f->cf_cur = tgt_a;
		f->cf_gain_cur = tgt_g;
		f->cf_step = 0.0;
		f->cf_gain_step = 0.0;
		f->cf_ramp_left = 0;
		if (f->cf_preset == DISC_FX_CF_OFF || f->nch < 2) {
			f->cf_lp[0] = 0.0;
			f->cf_lp[1] = 0.0;
		}
		return;
	}
	f->cf_step = (tgt_a - f->cf_cur) / (double)f->ramp_len;
	f->cf_gain_step = (tgt_g - f->cf_gain_cur) / (double)f->ramp_len;
	f->cf_ramp_left = f->ramp_len;
}

static inline void disc_fx_update_nm_coeffs(struct disc_fx *f, bool ramp)
{
	const struct disc_fx_nm_preset *p = &disc_fx_nm_table[f->nm_preset];
	double tgt_mix = f->nm_preset > DISC_FX_NM_OFF ? 1.0 : 0.0;

	if (f->nm_preset > DISC_FX_NM_OFF) {
		f->nm_thresh_db = p->thresh_db;
		f->nm_slope = (1.0 / p->ratio) - 1.0;
		f->nm_knee_db = p->knee_db;
		f->nm_makeup_db = p->makeup_db;
		f->nm_att = disc_fx_onepole_coeff(p->attack_s, f->fs);
		f->nm_rel = disc_fx_onepole_coeff(p->release_s, f->fs);
		f->nm_ceil = disc_fx_db_lin(p->ceil_db);
		f->nm_lim_rel = disc_fx_onepole_coeff(0.080, f->fs);
		f->nm_ctrl_slew = disc_fx_clamp(-expm1(-(double)f->nm_ctrl_len / (0.008 * f->fs)), 0.0, 1.0);
		f->nm_ctrl_left = 0;
	}
	f->nm_mix_tgt = tgt_mix;
	if (!ramp || fabs(tgt_mix - f->nm_mix_cur) < 1e-12) {
		f->nm_mix_cur = tgt_mix;
		f->nm_mix_step = 0.0;
		f->nm_ramp_left = 0;
		if (f->nm_preset == DISC_FX_NM_OFF) {
			f->nm_env = 0.0;
			f->nm_g_comp = 1.0;
			f->nm_g_comp_sm = 1.0;
			f->nm_g_comp_step = 0.0;
			f->nm_g_lim = 1.0;
			f->nm_ctrl_left = 0;
		}
		return;
	}
	f->nm_mix_step = (tgt_mix - f->nm_mix_cur) / (double)f->ramp_len;
	f->nm_ramp_left = f->ramp_len;
}

static inline void disc_fx_reset(struct disc_fx *f)
{
	f->cf_lp[0] = 0.0;
	f->cf_lp[1] = 0.0;
	f->nm_env = 0.0;
	f->nm_g_comp = 1.0;
	f->nm_g_comp_sm = 1.0;
	f->nm_g_comp_step = 0.0;
	f->nm_g_lim = 1.0;
	f->nm_ctrl_left = 0;
	disc_fx_update_cf_coeffs(f, false);
	disc_fx_update_nm_coeffs(f, false);
}

static inline void disc_fx_init(struct disc_fx *f, int nch, double fs)
{
	int cf = f->cf_preset;
	int nm = f->nm_preset;
	unsigned rlen, clen;

	if (cf < 0 || cf > DISC_FX_CF_MAX)
		cf = 0;
	if (nm < 0 || nm > DISC_FX_NM_MAX)
		nm = 0;
	memset(f, 0, sizeof(*f));
	f->nch = nch < 1 ? 1 : nch > EQ_MAX_CH ? EQ_MAX_CH : nch;
	f->fs = disc_fx_clamp_fs(fs);
	rlen = (unsigned)lrint(f->fs * (DISC_FX_RAMP_MS * 0.001));
	f->ramp_len = rlen < 16 ? 16 : rlen > 8192 ? 8192 : rlen;
	clen = (unsigned)lrint(f->fs / 4000.0);
	f->nm_ctrl_len = clen < 1 ? 1 : clen > 64 ? 64 : clen;
	f->cf_preset = cf;
	f->nm_preset = nm;
	f->cf_gain_cur = f->cf_gain_tgt = 1.0;
	f->nm_g_comp = f->nm_g_comp_sm = f->nm_g_lim = 1.0;
	f->rng = 0x9E3779B9u;
	disc_fx_reset(f);
}

static inline void disc_fx_set(struct disc_fx *f, int cf_preset, int nm_preset)
{
	if (cf_preset < 0 || cf_preset > DISC_FX_CF_MAX)
		cf_preset = 0;
	if (nm_preset < 0 || nm_preset > DISC_FX_NM_MAX)
		nm_preset = 0;
	if (cf_preset != f->cf_preset) {
		f->cf_preset = cf_preset;
		disc_fx_update_cf_coeffs(f, true);
	}
	if (nm_preset != f->nm_preset) {
		f->nm_preset = nm_preset;
		disc_fx_update_nm_coeffs(f, true);
	}
}

static inline bool disc_fx_cf_bypass(const struct disc_fx *f)
{
	return f->nch < 2 || (f->cf_preset == DISC_FX_CF_OFF && !f->cf_ramp_left && f->cf_cur == 0.0 && f->cf_gain_cur == 1.0);
}

static inline bool disc_fx_nm_bypass(const struct disc_fx *f)
{
	return f->nm_preset == DISC_FX_NM_OFF && !f->nm_ramp_left && f->nm_mix_cur == 0.0;
}

static inline bool disc_fx_bypass(const struct disc_fx *f)
{
	return disc_fx_cf_bypass(f) && disc_fx_nm_bypass(f);
}

static inline double disc_fx_soft_knee_gr(double level_db, double thresh_db, double slope, double knee_db)
{
	double x = level_db - thresh_db;
	double half_w = 0.5 * knee_db;

	if (knee_db > 0.0 && x > -half_w && x < half_w) {
		double t = x + half_w;
		return slope * (t * t) / (2.0 * knee_db);
	}
	if (x >= half_w)
		return slope * x;
	return 0.0;
}

static inline double disc_fx_tpdf(uint32_t *s)
{
	double r[2];

	for (int i = 0; i < 2; i++) {
		*s ^= *s << 13;
		*s ^= *s >> 17;
		*s ^= *s << 5;
		r[i] = (*s >> 8) * (1.0 / 16777216.0);
	}
	return r[0] - r[1];
}

static inline int32_t disc_fx_quant(double v, double lo, double hi)
{
	if (!isfinite(v))
		return 0;
	v += v < 0.0 ? -0.5 : 0.5;
	if (v > hi)
		return (int32_t)hi;
	if (v < lo)
		return (int32_t)lo;
	return (int32_t)v;
}

static inline double disc_fx_ld_s16(const char *p)
{
	int16_t v;

	memcpy(&v, p, 2);
	return v * (1.0 / 32768.0);
}

static inline double disc_fx_ld_s24(const char *p)
{
	int32_t v;

	memcpy(&v, p, 4);
	return (int32_t)((uint32_t)v << 8) * (1.0 / 2147483648.0);
}

static inline double disc_fx_ld_s24_3(const char *p)
{
	const unsigned char *u = (const unsigned char *)p;
	uint32_t v = (uint32_t)u[0] << 8 | (uint32_t)u[1] << 16 | (uint32_t)u[2] << 24;

	return (int32_t)v * (1.0 / 2147483648.0);
}

static inline double disc_fx_ld_s32(const char *p)
{
	int32_t v;

	memcpy(&v, p, 4);
	return v * (1.0 / 2147483648.0);
}

static inline void disc_fx_st_s16(char *p, double x, uint32_t *rng)
{
	int16_t v = (int16_t)disc_fx_quant(x * 32768.0 + disc_fx_tpdf(rng), -32768.0, 32767.0);

	memcpy(p, &v, 2);
}

static inline void disc_fx_st_s24(char *p, double x)
{
	int32_t v = disc_fx_quant(x * 8388608.0, -8388608.0, 8388607.0);

	memcpy(p, &v, 4);
}

static inline void disc_fx_st_s24_3(char *p, double x)
{
	uint32_t u = (uint32_t)disc_fx_quant(x * 8388608.0, -8388608.0, 8388607.0);

	p[0] = (char)(u & 0xffu);
	p[1] = (char)((u >> 8) & 0xffu);
	p[2] = (char)((u >> 16) & 0xffu);
}

static inline void disc_fx_st_s32(char *p, double x)
{
	int32_t v = disc_fx_quant(x * 2147483648.0, -2147483648.0, 2147483647.0);

	memcpy(p, &v, 4);
}

static inline int disc_fx_fmt_width(enum eq_fmt fmt)
{
	switch (fmt) {
	case EQ_S16:
		return 2;
	case EQ_S24_3:
		return 3;
	case EQ_S24:
	case EQ_S32:
	default:
		return 4;
	}
}

static inline void disc_fx_flush_state(struct disc_fx *f)
{
	for (int c = 0; c < EQ_MAX_CH; c++)
		if (!isfinite(f->cf_lp[c]) || fabs(f->cf_lp[c]) < DISC_FX_DENORMAL)
			f->cf_lp[c] = 0.0;
	if (!isfinite(f->nm_env) || f->nm_env < DISC_FX_DENORMAL)
		f->nm_env = 0.0;
	if (!isfinite(f->nm_g_comp) || f->nm_g_comp <= 0.0)
		f->nm_g_comp = 1.0;
	if (!isfinite(f->nm_g_comp_sm) || f->nm_g_comp_sm <= 0.0)
		f->nm_g_comp_sm = 1.0;
	if (!isfinite(f->nm_g_lim) || f->nm_g_lim <= 0.0 || f->nm_g_lim > 1.0)
		f->nm_g_lim = 1.0;
}

static inline void disc_fx_process_frame(struct disc_fx *f, bool cf_on, bool nm_on, double *l, double *r)
{
	double xl = isfinite(*l) ? *l : 0.0;
	double xr = isfinite(*r) ? *r : 0.0;

	if (cf_on) {
		double a = f->cf_cur;
		double g = f->cf_gain_cur;
		double ll = f->cf_lp[0] + f->cf_b0 * (xl - f->cf_lp[0]);
		double lr = f->cf_lp[1] + f->cf_b0 * (xr - f->cf_lp[1]);
		double diff = lr - ll;

		f->cf_lp[0] = ll;
		f->cf_lp[1] = lr;
		xl = (xl + a * diff) * g;
		xr = (xr - a * diff) * g;
		if (f->cf_ramp_left) {
			if (--f->cf_ramp_left == 0) {
				f->cf_cur = f->cf_tgt;
				f->cf_gain_cur = f->cf_gain_tgt;
				if (f->cf_preset == DISC_FX_CF_OFF) {
					f->cf_lp[0] = 0.0;
					f->cf_lp[1] = 0.0;
				}
			} else {
				f->cf_cur += f->cf_step;
				f->cf_gain_cur += f->cf_gain_step;
			}
		}
	}

	if (nm_on) {
		double mix = f->nm_mix_cur;
		double al = fabs(xl);
		double peak = f->nch >= 2 ? fmax(al, fabs(xr)) : al;
		double sq = peak * peak;
		double coeff = sq > f->nm_env ? f->nm_att : f->nm_rel;
		double p_out, g_eff;

		f->nm_env += coeff * (sq - f->nm_env);
		if (f->nm_ctrl_left == 0) {
			double e = f->nm_env > 1e-12 ? f->nm_env : 1e-12;
			double lvl_db = 10.0 * log10(e);
			double gr_db = disc_fx_soft_knee_gr(lvl_db, f->nm_thresh_db, f->nm_slope, f->nm_knee_db);
			double tgt = disc_fx_clamp(disc_fx_db_lin(gr_db + f->nm_makeup_db), 0.0625, 4.0);
			double sm = f->nm_g_comp_sm + f->nm_ctrl_slew * (tgt - f->nm_g_comp_sm);

			f->nm_g_comp_sm = sm;
			f->nm_g_comp_step = (sm - f->nm_g_comp) / (double)f->nm_ctrl_len;
			f->nm_ctrl_left = f->nm_ctrl_len;
		}
		f->nm_g_comp += f->nm_g_comp_step;
		if (--f->nm_ctrl_left == 0)
			f->nm_g_comp = f->nm_g_comp_sm;

		p_out = peak * f->nm_g_comp;
		if (p_out > 1e-12 && p_out * f->nm_g_lim > f->nm_ceil) {
			f->nm_g_lim = f->nm_ceil / p_out;
		} else {
			f->nm_g_lim += f->nm_lim_rel * (1.0 - f->nm_g_lim);
			if (f->nm_g_lim > 1.0)
				f->nm_g_lim = 1.0;
		}

		g_eff = 1.0 + mix * (f->nm_g_comp * f->nm_g_lim - 1.0);
		xl *= g_eff;
		xr *= g_eff;

		if (f->nm_ramp_left) {
			if (--f->nm_ramp_left == 0) {
				f->nm_mix_cur = f->nm_mix_tgt;
				if (f->nm_preset == DISC_FX_NM_OFF) {
					f->nm_env = 0.0;
					f->nm_g_comp = 1.0;
					f->nm_g_comp_sm = 1.0;
					f->nm_g_comp_step = 0.0;
					f->nm_g_lim = 1.0;
					f->nm_ctrl_left = 0;
				}
			} else {
				f->nm_mix_cur += f->nm_mix_step;
			}
		}
	}

	*l = disc_fx_clamp(xl, -1.0, 1.0);
	*r = disc_fx_clamp(xr, -1.0, 1.0);
}

static inline void disc_fx_run(struct disc_fx *f, enum eq_fmt fmt, const char *const *src, const int *sstep, char *const *dst,
			       const int *dstep, size_t frames)
{
	bool cf_on = !disc_fx_cf_bypass(f);
	bool nm_on = !disc_fx_nm_bypass(f);
	const char *sp0, *sp1;
	char *dp0, *dp1;

	if (!frames || (!cf_on && !nm_on))
		return;
	sp0 = src[0];
	dp0 = dst[0];
	sp1 = f->nch >= 2 ? src[1] : src[0];
	dp1 = f->nch >= 2 ? dst[1] : dst[0];

	for (size_t i = 0; i < frames; i++) {
		double l = 0.0, r = 0.0;

		switch (fmt) {
		case EQ_S16:
			l = disc_fx_ld_s16(sp0);
			r = f->nch >= 2 ? disc_fx_ld_s16(sp1) : l;
			break;
		case EQ_S24:
			l = disc_fx_ld_s24(sp0);
			r = f->nch >= 2 ? disc_fx_ld_s24(sp1) : l;
			break;
		case EQ_S24_3:
			l = disc_fx_ld_s24_3(sp0);
			r = f->nch >= 2 ? disc_fx_ld_s24_3(sp1) : l;
			break;
		case EQ_S32:
			l = disc_fx_ld_s32(sp0);
			r = f->nch >= 2 ? disc_fx_ld_s32(sp1) : l;
			break;
		}

		disc_fx_process_frame(f, cf_on, nm_on, &l, &r);

		switch (fmt) {
		case EQ_S16:
			disc_fx_st_s16(dp0, l, &f->rng);
			if (f->nch >= 2)
				disc_fx_st_s16(dp1, r, &f->rng);
			break;
		case EQ_S24:
			disc_fx_st_s24(dp0, l);
			if (f->nch >= 2)
				disc_fx_st_s24(dp1, r);
			break;
		case EQ_S24_3:
			disc_fx_st_s24_3(dp0, l);
			if (f->nch >= 2)
				disc_fx_st_s24_3(dp1, r);
			break;
		case EQ_S32:
			disc_fx_st_s32(dp0, l);
			if (f->nch >= 2)
				disc_fx_st_s32(dp1, r);
			break;
		}

		sp0 += sstep[0];
		dp0 += dstep[0];
		if (f->nch >= 2) {
			sp1 += sstep[1];
			dp1 += dstep[1];
		}
	}
	disc_fx_flush_state(f);
}

static inline void disc_fx_parse_kv(const char *text, int *cf_out, int *nm_out)
{
	const char *p = text;
	int cf = 0, nm = 0;

	while (*p) {
		const char *eol = p;
		size_t len;

		while (*eol && *eol != '\n')
			eol++;
		len = (size_t)(eol - p);
		if (len > 10 && !strncmp(p, "crossfeed=", 10)) {
			const char *v = p + 10;
			if (*v >= '0' && *v <= '0' + DISC_FX_CF_MAX && (v + 1 == eol || v[1] == '\r'))
				cf = *v - '0';
		} else if (len > 11 && !strncmp(p, "night_mode=", 11)) {
			const char *v = p + 11;
			if (*v >= '0' && *v <= '0' + DISC_FX_NM_MAX && (v + 1 == eol || v[1] == '\r'))
				nm = *v - '0';
		}
		p = *eol ? eol + 1 : eol;
	}
	*cf_out = cf;
	*nm_out = nm;
}
