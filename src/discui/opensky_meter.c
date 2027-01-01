/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Open Sky optional Audio Ring (perimeter radial ticks) and stereo VU meter
 * (twin flank arcs with peak-hold dots) fed by /run/disc_meter shared memory.
 */
#include "opensky_meter.h"
#include "ui.h"

#include <disc/meter.h>
#include <disc/paths.h>
#include <disc/settings.h>

#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define METER_PERIOD_MS  50u   /* ~20 fps cap */
#define SHM_RETRY_MS     1000  /* throttle open retries when shm is absent */

#define RING_SEGS        24
#define RING_HALF        12
#define RING_R_OUT       176.0f
#define RING_MIN_LEN     2.0f
#define RING_MAX_LEN     6.0f
#define RING_PAD         3
#define RING_STROKE_W    3
#define RING_STEPS       12

#define VU_ARC_DIAM      304
#define VU_ARC_R         149.5f
#define VU_ARC_W         5
#define VU_L_START       212.0f
#define VU_R_END         328.0f
#define VU_SPAN_DEG      26.0f
#define VU_DOT_SZ        6
#define VU_HOLD_TICKS    12    /* ~600 ms peak hold at 20 fps */
#define VU_FALL_STEP     0.03f
#define VU_DELTA_MIN     8     /* skip arc redraw when change < 0.8% */
#define VU_PK_DELTA_MIN  12    /* skip peak dot move when change < 1.2% */
#define VU_HOT_THRESH    0.90f /* ~ -4.8 dBFS */

#define DEG2RAD          0.017453292519943295f

struct opensky_meter {
	lv_obj_t *scr;
	lv_timer_t *timer;
	bool is_np;
	bool ring_built;
	bool vu_built;
	bool ring_visible;
	bool vu_visible;
	bool has_shm_ref;
	int active_mode; /* 0=off/paused, 1=ring, 2=vu */
	uint32_t last_color;

	/* Ring mode widgets and fixed geometry (zero per-frame allocations) */
	lv_obj_t *ring_obj[RING_SEGS];
	lv_point_precise_t ring_pts[RING_SEGS][2];
	float ring_ox[RING_SEGS];
	float ring_oy[RING_SEGS];
	float ring_cs[RING_SEGS];
	float ring_sn[RING_SEGS];
	float ring_val[RING_SEGS];
	int ring_last_q[RING_SEGS];

	/* VU mode widgets (Now Playing only) */
	lv_obj_t *vu_arc[2];
	lv_obj_t *vu_dot[2];
	lv_obj_t *vu_lbl[2];
	float vu_val[2];
	float vu_peak[2];
	int vu_hold_ticks[2];
	int vu_last_val[2];
	int vu_last_pk[2];
	bool vu_last_hot[2];
};

static struct disc_meter *shm_map;
static int shm_refs;
static int64_t shm_last_try_ms;
static struct opensky_meter *hb_owner;

static bool shm_header_valid(const struct disc_meter *m)
{
	return m &&
	       __atomic_load_n(&m->magic, __ATOMIC_ACQUIRE) == DISC_METER_MAGIC &&
	       __atomic_load_n(&m->version, __ATOMIC_ACQUIRE) == DISC_METER_VERSION;
}

static struct disc_meter *shm_ensure(int64_t now_ms)
{
	const char *path;
	struct stat st;
	void *p;
	int fd;

	if (shm_map)
		return shm_map;
	if (shm_last_try_ms && now_ms - shm_last_try_ms < SHM_RETRY_MS)
		return NULL;
	shm_last_try_ms = now_ms ? now_ms : 1;

	path = disc_run_path(DISC_METER_SHM_NAME);
	fd = open(path, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
	if (fd < 0)
		return NULL;
	if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_size < (off_t)sizeof(struct disc_meter)) {
		close(fd);
		return NULL;
	}
	p = mmap(NULL, sizeof(struct disc_meter), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	close(fd);
	if (p == MAP_FAILED)
		return NULL;
	shm_map = (struct disc_meter *)p;
	return shm_map;
}

static void shm_acquire(struct opensky_meter *m)
{
	if (!m->has_shm_ref) {
		m->has_shm_ref = true;
		shm_refs++;
	}
}

static void shm_release(struct opensky_meter *m)
{
	if (m->has_shm_ref) {
		m->has_shm_ref = false;
		if (shm_refs > 0)
			shm_refs--;
		if (shm_refs == 0 && shm_map) {
			munmap(shm_map, sizeof(*shm_map));
			shm_map = NULL;
			shm_last_try_ms = 0;
		}
	}
}

static void hb_update(struct opensky_meter *m, uint32_t now32)
{
	if (!shm_header_valid(shm_map))
		return;
	__atomic_store_n(&shm_map->consumer_hb_ms, now32 ? now32 : 1u, __ATOMIC_RELEASE);
	hb_owner = m;
}

static void hb_clear(struct opensky_meter *m)
{
	if (hb_owner != m)
		return;
	if (shm_header_valid(shm_map))
		__atomic_store_n(&shm_map->consumer_hb_ms, 0u, __ATOMIC_RELEASE);
	hb_owner = NULL;
}

static lv_color_t meter_color(void)
{
	return (ui_sky_is_dark() && !ui_theme_is_dark()) ? ui_color_sky_frame() : ui_color_accent();
}

static float amp_to_db01(uint16_t v)
{
	float x = (float)v / 65535.0f;
	float db;

	if (!(x > 0.0001f))
		return 0.0f;
	if (x >= 1.0f)
		return 1.0f;
	db = 20.0f * log10f(x);
	if (!isfinite(db) || db <= -48.0f)
		return 0.0f;
	return (db + 48.0f) / 48.0f;
}

static float smooth_level(float cur, float target)
{
	float next = target > cur ? cur + (target - cur) * 0.65f : cur * 0.80f;

	if (!isfinite(next) || next < 0.004f)
		return 0.0f;
	if (next > 1.0f)
		return 1.0f;
	return next;
}

static float interp_band(const float b[DISC_METER_BANDS], int idx)
{
	float pos = (float)idx * (float)(DISC_METER_BANDS - 1) / (float)(RING_HALF - 1);
	int i0 = (int)pos;
	int i1 = i0 < DISC_METER_BANDS - 1 ? i0 + 1 : DISC_METER_BANDS - 1;
	float t = pos - (float)i0;

	return b[i0] * (1.0f - t) + b[i1] * t;
}

static void ring_build(struct opensky_meter *m)
{
	lv_color_t col = meter_color();

	if (m->ring_built)
		return;
	for (int i = 0; i < RING_SEGS; i++) {
		int side = i < RING_HALF ? 0 : 1; /* 0 = right, 1 = left */
		int idx = side == 0 ? i : (i - RING_HALF);
		float deg = side == 0 ? (90.0f - ((float)idx + 0.5f) * 15.0f)
				      : (90.0f + ((float)idx + 0.5f) * 15.0f);
		float rad = deg * DEG2RAD;
		float cs = cosf(rad), sn = sinf(rad);
		float ox = 180.0f + RING_R_OUT * cs;
		float oy = 180.0f + RING_R_OUT * sn;
		float ix = 180.0f + (RING_R_OUT - RING_MAX_LEN) * cs;
		float iy = 180.0f + (RING_R_OUT - RING_MAX_LEN) * sn;
		int x0 = (int)floorf(fminf(ox, ix)) - RING_PAD;
		int y0 = (int)floorf(fminf(oy, iy)) - RING_PAD;
		int x1 = (int)ceilf(fmaxf(ox, ix)) + RING_PAD;
		int y1 = (int)ceilf(fmaxf(oy, iy)) + RING_PAD;
		lv_obj_t *line = lv_line_create(m->scr);

		m->ring_ox[i] = ox - (float)x0;
		m->ring_oy[i] = oy - (float)y0;
		m->ring_cs[i] = cs;
		m->ring_sn[i] = sn;
		m->ring_pts[i][0] = (lv_point_precise_t){ (lv_value_precise_t)(m->ring_ox[i] + 0.5f),
							  (lv_value_precise_t)(m->ring_oy[i] + 0.5f) };
		m->ring_pts[i][1] = (lv_point_precise_t){ (lv_value_precise_t)(m->ring_ox[i] - RING_MIN_LEN * cs + 0.5f),
							  (lv_value_precise_t)(m->ring_oy[i] - RING_MIN_LEN * sn + 0.5f) };
		m->ring_last_q[i] = -1;
		m->ring_val[i] = 0.0f;

		lv_obj_set_pos(line, x0, y0);
		lv_obj_set_size(line, x1 - x0 + 1, y1 - y0 + 1);
		lv_line_set_points(line, m->ring_pts[i], 2);
		lv_obj_set_style_line_color(line, col, 0);
		lv_obj_set_style_line_width(line, RING_STROKE_W, 0);
		lv_obj_set_style_line_rounded(line, true, 0);
		lv_obj_set_style_line_opa(line, LV_OPA_20, 0);
		lv_obj_set_clickable(line, false);
		lv_obj_set_scrollable(line, false);
		lv_obj_set_hidden(line, true);
		m->ring_obj[i] = line;
	}
	m->ring_built = true;
	m->ring_visible = false;
	m->last_color = lv_color_to_u32(col);
}

static void vu_place_dot(lv_obj_t *dot, int ch, float hold)
{
	float deg = ch == 0 ? (VU_L_START + hold * VU_SPAN_DEG) : (VU_R_END - hold * VU_SPAN_DEG);
	float rad = deg * DEG2RAD;
	int x = 180 + (int)(VU_ARC_R * cosf(rad) + 0.5f) - VU_DOT_SZ / 2;
	int y = 180 + (int)(VU_ARC_R * sinf(rad) + 0.5f) - VU_DOT_SZ / 2;

	lv_obj_set_pos(dot, x, y);
}

static void vu_build(struct opensky_meter *m)
{
	lv_color_t col = meter_color();
	lv_color_t txt = ui_color_sky_text();

	if (m->vu_built || !m->is_np)
		return;
	for (int c = 0; c < 2; c++) {
		lv_obj_t *arc = lv_arc_create(m->scr);
		lv_obj_t *dot = lv_obj_create(m->scr);
		lv_obj_t *lbl = ui_label(m->scr, app.font.s, c == 0 ? "L" : "R");

		lv_obj_set_size(arc, VU_ARC_DIAM, VU_ARC_DIAM);
		lv_obj_center(arc);
		lv_obj_set_style_pad_all(arc, 0, 0);
		lv_arc_set_bg_angles(arc, c == 0 ? 212 : 302, c == 0 ? 238 : 328);
		lv_arc_set_mode(arc, c == 0 ? LV_ARC_MODE_NORMAL : LV_ARC_MODE_REVERSE);
		lv_arc_set_range(arc, 0, 1000);
		lv_arc_set_value(arc, 0);
		lv_obj_set_style_arc_width(arc, VU_ARC_W, LV_PART_MAIN);
		lv_obj_set_style_arc_color(arc, ui_color_sky_frame(), LV_PART_MAIN);
		lv_obj_set_style_arc_opa(arc, LV_OPA_30, LV_PART_MAIN);
		lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
		lv_obj_set_style_arc_width(arc, VU_ARC_W, LV_PART_INDICATOR);
		lv_obj_set_style_arc_color(arc, col, LV_PART_INDICATOR);
		lv_obj_set_style_arc_opa(arc, LV_OPA_90, LV_PART_INDICATOR);
		lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
		lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, LV_PART_KNOB);
		lv_obj_set_clickable(arc, false);
		lv_obj_set_scrollable(arc, false);
		lv_obj_set_hidden(arc, true);

		lv_obj_remove_style_all(dot);
		lv_obj_set_size(dot, VU_DOT_SZ, VU_DOT_SZ);
		lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(dot, col, 0);
		lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
		lv_obj_set_clickable(dot, false);
		lv_obj_set_scrollable(dot, false);
		lv_obj_set_hidden(dot, true);
		vu_place_dot(dot, c, 0.0f);

		lv_obj_set_style_text_color(lbl, txt, 0);
		lv_obj_set_style_text_opa(lbl, LV_OPA_70, 0);
		lv_obj_set_clickable(lbl, false);
		lv_obj_align(lbl, LV_ALIGN_TOP_LEFT, (c == 0 ? 88 : 272) - 5, 63);
		lv_obj_set_hidden(lbl, true);

		m->vu_arc[c] = arc;
		m->vu_dot[c] = dot;
		m->vu_lbl[c] = lbl;
		m->vu_val[c] = 0.0f;
		m->vu_peak[c] = 0.0f;
		m->vu_hold_ticks[c] = 0;
		m->vu_last_val[c] = -1;
		m->vu_last_pk[c] = -1;
		m->vu_last_hot[c] = false;
	}
	m->vu_built = true;
	m->vu_visible = false;
	m->last_color = lv_color_to_u32(col);
}

static void ring_set_visible(struct opensky_meter *m, bool show)
{
	if (!m->ring_built || m->ring_visible == show)
		return;
	m->ring_visible = show;
	for (int i = 0; i < RING_SEGS; i++)
		lv_obj_set_hidden(m->ring_obj[i], !show);
}

static void vu_set_visible(struct opensky_meter *m, bool show)
{
	if (!m->vu_built || m->vu_visible == show)
		return;
	m->vu_visible = show;
	for (int c = 0; c < 2; c++) {
		lv_obj_set_hidden(m->vu_arc[c], !show);
		lv_obj_set_hidden(m->vu_lbl[c], !show);
		lv_obj_set_hidden(m->vu_dot[c], !show || m->vu_peak[c] <= 0.01f);
	}
}

static void apply_theme_color(struct opensky_meter *m)
{
	lv_color_t col = meter_color();
	uint32_t u = lv_color_to_u32(col);

	if (u == m->last_color)
		return;
	m->last_color = u;
	if (m->ring_built) {
		for (int i = 0; i < RING_SEGS; i++)
			lv_obj_set_style_line_color(m->ring_obj[i], col, 0);
	}
	if (m->vu_built) {
		lv_color_t txt = ui_color_sky_text();
		for (int c = 0; c < 2; c++) {
			lv_obj_set_style_arc_color(m->vu_arc[c], col, LV_PART_INDICATOR);
			lv_obj_set_style_text_color(m->vu_lbl[c], txt, 0);
			if (!m->vu_last_hot[c])
				lv_obj_set_style_bg_color(m->vu_dot[c], col, 0);
		}
	}
}

static void ring_render(struct opensky_meter *m, bool fresh, const struct disc_meter_sample *s)
{
	float bl[DISC_METER_BANDS] = { 0 }, br[DISC_METER_BANDS] = { 0 };
	float rms_l = 0.0f, rms_r = 0.0f;

	if (fresh) {
		rms_l = amp_to_db01(s->rms_l);
		rms_r = amp_to_db01(s->rms_r);
		for (int k = 0; k < DISC_METER_BANDS; k++) {
			bl[k] = amp_to_db01(s->band_l[k]);
			br[k] = amp_to_db01(s->band_r[k]);
		}
	}
	for (int i = 0; i < RING_SEGS; i++) {
		int side = i < RING_HALF ? 0 : 1;
		int idx = side == 0 ? i : (i - RING_HALF);
		float band = interp_band(side == 0 ? br : bl, idx);
		float rms = side == 0 ? rms_r : rms_l;
		float target = band * 0.72f + rms * 0.28f;
		int q;

		m->ring_val[i] = smooth_level(m->ring_val[i], target);
		q = (int)(m->ring_val[i] * (float)RING_STEPS + 0.5f);
		if (q == m->ring_last_q[i])
			continue;
		m->ring_last_q[i] = q;
		{
			float frac = (float)q / (float)RING_STEPS;
			float len = RING_MIN_LEN + frac * (RING_MAX_LEN - RING_MIN_LEN);
			lv_opa_t opa = (lv_opa_t)(LV_OPA_20 + (unsigned)(frac * (LV_OPA_80 - LV_OPA_20) + 0.5f));

			m->ring_pts[i][1].x = (lv_value_precise_t)(m->ring_ox[i] - len * m->ring_cs[i] + 0.5f);
			m->ring_pts[i][1].y = (lv_value_precise_t)(m->ring_oy[i] - len * m->ring_sn[i] + 0.5f);
			lv_line_set_points(m->ring_obj[i], m->ring_pts[i], 2);
			lv_obj_set_style_line_opa(m->ring_obj[i], opa, 0);
		}
	}
}

static void vu_render(struct opensky_meter *m, bool fresh, const struct disc_meter_sample *s)
{
	lv_color_t col = meter_color();
	lv_color_t hot_col = lv_color_hex(0xFF7B47);

	for (int c = 0; c < 2; c++) {
		float target = fresh ? amp_to_db01(c == 0 ? s->rms_l : s->rms_r) : 0.0f;
		float pk_target = fresh ? amp_to_db01(c == 0 ? s->peak_l : s->peak_r) : 0.0f;
		int v_int, pk_int;
		bool hot;

		m->vu_val[c] = smooth_level(m->vu_val[c], target);
		if (pk_target >= m->vu_peak[c]) {
			m->vu_peak[c] = pk_target;
			m->vu_hold_ticks[c] = VU_HOLD_TICKS;
		} else if (m->vu_hold_ticks[c] > 0) {
			m->vu_hold_ticks[c]--;
		} else if (m->vu_peak[c] > 0.0f) {
			m->vu_peak[c] -= VU_FALL_STEP;
			if (m->vu_peak[c] < 0.01f)
				m->vu_peak[c] = 0.0f;
		}

		v_int = (int)(m->vu_val[c] * 1000.0f + 0.5f);
		if (abs(v_int - m->vu_last_val[c]) >= VU_DELTA_MIN || (v_int == 0 && m->vu_last_val[c] != 0)) {
			m->vu_last_val[c] = v_int;
			lv_arc_set_value(m->vu_arc[c], v_int);
		}

		pk_int = (int)(m->vu_peak[c] * 1000.0f + 0.5f);
		hot = m->vu_peak[c] >= VU_HOT_THRESH;
		if (abs(pk_int - m->vu_last_pk[c]) >= VU_PK_DELTA_MIN ||
		    (pk_int == 0) != (m->vu_last_pk[c] == 0) || hot != m->vu_last_hot[c]) {
			m->vu_last_pk[c] = pk_int;
			m->vu_last_hot[c] = hot;
			lv_obj_set_hidden(m->vu_dot[c], !m->vu_visible || pk_int == 0);
			if (pk_int > 0) {
				vu_place_dot(m->vu_dot[c], c, m->vu_peak[c]);
				lv_obj_set_style_bg_color(m->vu_dot[c], hot ? hot_col : col, 0);
			}
		}
	}
}

static int meter_mode_wanted(const struct opensky_meter *m)
{
	int cfg;

	if (!m || !ui_theme_is_opensky())
		return 0;
	if (!app.sys.screen_on || app.sys.shutting_down || app.sys.locked ||
	    opensky_saver_active() || ui_modal_active() || shade_is_open())
		return 0;
	if (app.mpd.state != PS_PLAY)
		return 0;
	if (lv_screen_active() != m->scr)
		return 0;
	if (nav_top() != (m->is_np ? &scr_np : &scr_home))
		return 0;
	cfg = set_get_enum("ui.meter");
	if (cfg == 1)
		return 1;
	if (cfg == 2 && m->is_np)
		return 2;
	return 0;
}

static void meter_reset_state(struct opensky_meter *m)
{
	if (m->ring_built) {
		for (int i = 0; i < RING_SEGS; i++) {
			m->ring_val[i] = 0.0f;
			m->ring_last_q[i] = -1;
		}
	}
	if (m->vu_built) {
		for (int c = 0; c < 2; c++) {
			m->vu_val[c] = 0.0f;
			m->vu_peak[c] = 0.0f;
			m->vu_hold_ticks[c] = 0;
			m->vu_last_val[c] = -1;
			m->vu_last_pk[c] = -1;
			m->vu_last_hot[c] = false;
		}
	}
}

static void meter_tick(lv_timer_t *timer)
{
	struct opensky_meter *m = lv_timer_get_user_data(timer);
	struct disc_meter_sample s = { 0 };
	int mode = meter_mode_wanted(m);
	int64_t now64;
	bool fresh = false;

	if (!mode || mode != m->active_mode) {
		opensky_meter_sync(m);
		return;
	}
	now64 = mono_ms();
	shm_acquire(m);
	if (shm_ensure(now64)) {
		hb_update(m, (uint32_t)now64);
		if (disc_meter_read(shm_map, &s) && s.last_audio_ms > 0) {
			uint64_t u_now = now64 > 0 ? (uint64_t)now64 : 0u;
			fresh = u_now <= s.last_audio_ms || (u_now - s.last_audio_ms) <= DISC_METER_STALE_MS;
		}
	}
	apply_theme_color(m);
	if (mode == 1)
		ring_render(m, fresh, &s);
	else
		vu_render(m, fresh, &s);
}

void opensky_meter_sync(struct opensky_meter *m)
{
	int mode = meter_mode_wanted(m);

	if (!m)
		return;
	if (!mode) {
		m->active_mode = 0;
		if (m->timer) {
			lv_timer_delete(m->timer);
			m->timer = NULL;
		}
		hb_clear(m);
		shm_release(m);
		meter_reset_state(m);
		ring_set_visible(m, false);
		vu_set_visible(m, false);
		return;
	}

	if (m->active_mode != mode) {
		meter_reset_state(m);
		m->active_mode = mode;
	}
	if (mode == 1) {
		ring_build(m);
		vu_set_visible(m, false);
		ring_set_visible(m, true);
	} else {
		vu_build(m);
		ring_set_visible(m, false);
		vu_set_visible(m, true);
	}
	apply_theme_color(m);
	shm_acquire(m);
	{
		int64_t now64 = mono_ms();
		if (shm_ensure(now64))
			hb_update(m, (uint32_t)now64);
	}
	if (!m->timer)
		m->timer = lv_timer_create(meter_tick, METER_PERIOD_MS, m);
}

static void meter_event(uint32_t evs, void *ctx)
{
	(void)evs;
	opensky_meter_sync(ctx);
}

static void meter_deleted(lv_event_t *e)
{
	struct opensky_meter *m = lv_event_get_user_data(e);

	if (m->timer) {
		lv_timer_delete(m->timer);
		m->timer = NULL;
	}
	hb_clear(m);
	shm_release(m);
	free(m);
}

struct opensky_meter *opensky_meter_create(lv_obj_t *scr, bool is_np)
{
	struct opensky_meter *m;

	if (!scr)
		return NULL;
	m = calloc(1, sizeof(*m));
	if (!m)
		return NULL;
	m->scr = scr;
	m->is_np = is_np;
	app_listen(scr, EV_STATUS | EV_SYS | EV_SETTINGS | EV_SECOND, meter_event, m);
	lv_obj_add_event_cb(scr, meter_deleted, LV_EVENT_DELETE, m);
	return m;
}
