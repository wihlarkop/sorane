/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "weather.h"
#include "app.h"
#include "theme_opensky.h"

#include <curl/curl.h>
#include <disc/settings.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RESP_LIMIT (256 * 1024)
#define SHUTDOWN_WAIT_MS 250
#define POLL_TIMER_MS 60000

struct wx_job {
	char url[512];
	unsigned serial;
};

struct wx_res {
	unsigned serial;
	bool ok;
	struct weather_data data;
};

struct curl_buf {
	char *data;
	size_t len;
};

static pthread_t worker_thread;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static pthread_cond_t done_cv;
static bool done_cv_init;
static bool thread_started, curl_ready, stopping, worker_exited;
static atomic_uint allow_serial;

static struct wx_job *pending_job;
static struct wx_res *done_res;

static unsigned cur_serial = 1;
static struct weather_data cur_weather, injected_weather;
static bool has_injected, is_fetching;
static int64_t last_fetch_ms, cur_updated_mono_ms, cur_updated_epoch_s;
static int64_t injected_updated_mono_ms, injected_updated_epoch_s;
static bool has_attempted;
static char last_city[128];
static char last_raw_city[128];
static lv_timer_t *poll_timer;

static void copy_trimmed_city(const char *src, char *out, size_t cap)
{
	const char *s, *e;
	size_t n;

	if (!src) {
		out[0] = 0;
		return;
	}
	s = src;
	while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')
		s++;
	e = s + strlen(s);
	while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n'))
		e--;
	n = (size_t)(e - s);
	if (n >= cap)
		n = cap - 1;
	memcpy(out, s, n);
	out[n] = 0;
}

static bool is_cancelled(unsigned serial)
{
	unsigned cur = atomic_load(&allow_serial);
	return !cur || cur != serial;
}

static int xfer_progress(void *arg, curl_off_t dt, curl_off_t dn, curl_off_t ut, curl_off_t un)
{
	unsigned serial = *(unsigned *)arg;
	(void)dt; (void)dn; (void)ut; (void)un;
	return is_cancelled(serial) ? 1 : 0;
}

static size_t write_cb(char *data, size_t size, size_t count, void *arg)
{
	struct curl_buf *b = arg;
	size_t n;
	char *p;

	if (size && count > (RESP_LIMIT - b->len) / size)
		return 0;
	n = size * count;
	p = realloc(b->data, b->len + n + 1);
	if (!p)
		return 0;
	b->data = p;
	memcpy(p + b->len, data, n);
	b->len += n;
	p[b->len] = 0;
	return n;
}

static bool fetch_url(const char *url, unsigned serial, struct weather_data *out)
{
	CURL *c;
	CURLcode rc;
	long status = 0;
	struct curl_buf buf = { 0 };
	bool ok = false;

	if (is_cancelled(serial) || !(c = curl_easy_init()))
		return false;
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_USERAGENT, "Sorane");
#ifdef CURLOPT_PROTOCOLS_STR
	if (!(app.host && getenv("DISCUI_WEATHER_URL"))) {
		curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
		curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
	}
#endif
	curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(c, CURLOPT_MAXREDIRS, 3L);
	curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 5L);
	curl_easy_setopt(c, CURLOPT_TIMEOUT, 12L);
	curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, xfer_progress);
	curl_easy_setopt(c, CURLOPT_XFERINFODATA, &serial);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_cb);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, &buf);
	rc = curl_easy_perform(c);
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
	if (rc == CURLE_OK && status == 200 && buf.data && !is_cancelled(serial))
		ok = weather_parse_j1(buf.data, buf.len, out);
	free(buf.data);
	curl_easy_cleanup(c);
	return ok;
}

static void *weather_worker(void *arg)
{
	(void)arg;
	for (;;) {
		struct wx_job *j;
		struct wx_res *r;

		pthread_mutex_lock(&mu);
		while (!pending_job && !stopping)
			pthread_cond_wait(&cv, &mu);
		if (stopping) {
			worker_exited = true;
			pthread_cond_broadcast(&done_cv);
			pthread_mutex_unlock(&mu);
			break;
		}
		j = pending_job;
		pending_job = NULL;
		pthread_mutex_unlock(&mu);

		r = calloc(1, sizeof(*r));
		if (r) {
			r->serial = j->serial;
			r->ok = fetch_url(j->url, j->serial, &r->data);
			pthread_mutex_lock(&mu);
			free(done_res);
			done_res = r;
			pthread_mutex_unlock(&mu);
			loop_wake();
		}
		free(j);
	}
	return NULL;
}

static void weather_maybe_start(void)
{
	char city[WEATHER_CITY_MAX + 1];
	const char *base_fmt = app.host ? getenv("DISCUI_WEATHER_URL") : NULL;
	int64_t now;
	struct wx_job *j;

	if (!curl_ready || !thread_started || app.safe_mode || !ui_theme_is_opensky())
		return;
	weather_resolve_city(set_get("weather.city"), set_get("time.zone"), city, sizeof(city), NULL);
	now = mono_ms();
	if (!weather_should_fetch(set_get_bool("weather.enabled"), app.sys.wifi_connected, city,
				  now, last_fetch_ms, has_attempted))
		return;

	j = calloc(1, sizeof(*j));
	if (!j)
		return;
	if (!weather_build_url(base_fmt, city, j->url, sizeof(j->url))) {
		free(j);
		return;
	}
	cur_serial++;
	if (!cur_serial)
		cur_serial = 1;
	atomic_store(&allow_serial, cur_serial);
	j->serial = cur_serial;
	last_fetch_ms = now;
	has_attempted = true;
	is_fetching = true;

	pthread_mutex_lock(&mu);
	free(pending_job);
	pending_job = j;
	pthread_cond_signal(&cv);
	pthread_mutex_unlock(&mu);
}

static void weather_timer_cb(lv_timer_t *t)
{
	(void)t;
	weather_maybe_start();
}

void weather_poll(void)
{
	struct wx_res *r;
	bool changed = false;

	pthread_mutex_lock(&mu);
	r = done_res;
	done_res = NULL;
	pthread_mutex_unlock(&mu);

	if (!r)
		return;
	if (r->serial == cur_serial) {
		bool was_fetching = is_fetching;

		is_fetching = false;
		if (set_get_bool("weather.enabled")) {
			if (r->ok) {
				cur_weather = r->data;
				cur_updated_mono_ms = mono_ms();
				cur_updated_epoch_s = (int64_t)time(NULL);
				changed = true;
			} else {
				changed = was_fetching || cur_weather.valid;
				memset(&cur_weather, 0, sizeof(cur_weather));
				cur_updated_mono_ms = 0;
				cur_updated_epoch_s = 0;
			}
		} else if (was_fetching) {
			changed = true;
		}
	}
	free(r);
	if (changed)
		app_notify(EV_WEATHER);
}

void weather_wifi_changed(bool connected)
{
	if (!connected) {
		bool was_fetching = is_fetching;

		cur_serial++;
		if (!cur_serial)
			cur_serial = 1;
		atomic_store(&allow_serial, 0);
		is_fetching = false;
		pthread_mutex_lock(&mu);
		free(pending_job);
		pending_job = NULL;
		pthread_mutex_unlock(&mu);
		if (was_fetching)
			app_notify(EV_WEATHER);
		return;
	}
	weather_maybe_start();
}

void weather_settings_changed(void)
{
	char raw[128], city[WEATHER_CITY_MAX + 1];
	bool enabled = set_get_bool("weather.enabled");

	copy_trimmed_city(set_get("weather.city"), raw, sizeof(raw));
	weather_resolve_city(raw, set_get("time.zone"), city, sizeof(city), NULL);
	if (strcmp(city, last_city) || strcmp(raw, last_raw_city)) {
		snprintf(last_city, sizeof(last_city), "%s", city);
		snprintf(last_raw_city, sizeof(last_raw_city), "%s", raw);
		cur_serial++;
		if (!cur_serial)
			cur_serial = 1;
		atomic_store(&allow_serial, cur_serial);
		is_fetching = false;
		memset(&cur_weather, 0, sizeof(cur_weather));
		cur_updated_mono_ms = 0;
		cur_updated_epoch_s = 0;
		has_attempted = false;
	}
	if (!enabled) {
		cur_serial++;
		if (!cur_serial)
			cur_serial = 1;
		atomic_store(&allow_serial, 0);
		is_fetching = false;
		pthread_mutex_lock(&mu);
		free(pending_job);
		pending_job = NULL;
		pthread_mutex_unlock(&mu);
		memset(&cur_weather, 0, sizeof(cur_weather));
		cur_updated_mono_ms = 0;
		cur_updated_epoch_s = 0;
		has_attempted = false;
	}
	app_notify(EV_WEATHER);
	if (enabled)
		weather_maybe_start();
}

bool weather_refresh_now(void)
{
	char city[WEATHER_CITY_MAX + 1];

	if (!ui_theme_is_opensky() || !set_get_bool("weather.enabled") || !app.sys.wifi_connected)
		return false;
	if (!curl_ready || !thread_started || app.safe_mode)
		return false;
	if (!weather_resolve_city(set_get("weather.city"), set_get("time.zone"), city, sizeof(city), NULL) || !city[0])
		return false;
	if (is_fetching)
		return true;
	has_attempted = false;
	weather_maybe_start();
	if (is_fetching)
		app_notify(EV_WEATHER);
	return is_fetching;
}

void weather_refresh(void)
{
	(void)weather_refresh_now();
}

bool weather_current(struct weather_data *out)
{
	if (!out)
		return false;
	memset(out, 0, sizeof(*out));
	if (!ui_theme_is_opensky() || !set_get_bool("weather.enabled"))
		return false;
	if (has_injected && injected_weather.valid) {
		*out = injected_weather;
		return true;
	}
	if (cur_weather.valid) {
		*out = cur_weather;
		return true;
	}
	return false;
}

bool weather_meta_current(struct weather_meta *out)
{
	if (!out)
		return false;
	memset(out, 0, sizeof(*out));
	out->enabled = set_get_bool("weather.enabled");
	out->wifi_connected = app.sys.wifi_connected;
	weather_resolve_city(set_get("weather.city"), set_get("time.zone"),
			     out->city, sizeof(out->city), &out->is_auto);
	if (!ui_theme_is_opensky() || !out->enabled) {
		snprintf(out->condition, sizeof(out->condition), "%s", weather_mood_label(WX_NONE));
		return false;
	}
	out->fetching = is_fetching;
	if (has_injected && injected_weather.valid) {
		out->valid = true;
		out->is_injected = true;
		out->code = injected_weather.code;
		out->mood = injected_weather.mood;
		out->temp_c = injected_weather.temp_c;
		out->updated_mono_ms = injected_updated_mono_ms;
		out->updated_epoch_s = injected_updated_epoch_s;
	} else if (cur_weather.valid) {
		out->valid = true;
		out->code = cur_weather.code;
		out->mood = cur_weather.mood;
		out->temp_c = cur_weather.temp_c;
		out->updated_mono_ms = cur_updated_mono_ms;
		out->updated_epoch_s = cur_updated_epoch_s;
	}
	snprintf(out->condition, sizeof(out->condition), "%s", weather_mood_label(out->mood));
	return true;
}

void weather_inject(int code, int temp_c)
{
	enum weather_mood mood = weather_map_code(code);

	if (mood == WX_NONE) {
		weather_clear_injected();
		return;
	}
	injected_weather.valid = true;
	injected_weather.code = code;
	injected_weather.mood = mood;
	injected_weather.temp_c = temp_c;
	injected_updated_mono_ms = mono_ms();
	injected_updated_epoch_s = (int64_t)time(NULL);
	has_injected = true;
	app_notify(EV_WEATHER);
}

void weather_clear_injected(void)
{
	has_injected = false;
	memset(&injected_weather, 0, sizeof(injected_weather));
	injected_updated_mono_ms = 0;
	injected_updated_epoch_s = 0;
	app_notify(EV_WEATHER);
}

static void weather_shutdown(void)
{
	struct timespec ts;
	bool joined = true;

	atomic_store(&allow_serial, 0);
	pthread_mutex_lock(&mu);
	stopping = true;
	pthread_cond_signal(&cv);
	pthread_mutex_unlock(&mu);

	if (thread_started) {
		clock_gettime(done_cv_init ? CLOCK_MONOTONIC : CLOCK_REALTIME, &ts);
		ts.tv_nsec += SHUTDOWN_WAIT_MS * 1000000L;
		if (ts.tv_nsec >= 1000000000L) {
			ts.tv_sec++;
			ts.tv_nsec -= 1000000000L;
		}
		pthread_mutex_lock(&mu);
		while (!worker_exited) {
			if (pthread_cond_timedwait(&done_cv, &mu, &ts) == ETIMEDOUT)
				break;
		}
		joined = worker_exited;
		pthread_mutex_unlock(&mu);
		if (joined)
			pthread_join(worker_thread, NULL);
		else
			pthread_detach(worker_thread);
	}
	free(pending_job);
	pending_job = NULL;
	if (joined) {
		free(done_res);
		done_res = NULL;
		if (curl_ready)
			curl_global_cleanup();
	}
}

void weather_init(void)
{
	pthread_condattr_t ca;

	copy_trimmed_city(set_get("weather.city"), last_raw_city, sizeof(last_raw_city));
	weather_resolve_city(last_raw_city, set_get("time.zone"), last_city, sizeof(last_city), NULL);
	curl_ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
	if (!pthread_condattr_init(&ca)) {
		pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
		done_cv_init = pthread_cond_init(&done_cv, &ca) == 0;
		pthread_condattr_destroy(&ca);
	}
	if (!done_cv_init)
		pthread_cond_init(&done_cv, NULL);
	if (atexit(weather_shutdown)) {
		if (curl_ready)
			curl_global_cleanup();
		curl_ready = false;
		return;
	}
	atomic_store(&allow_serial, cur_serial);
	thread_started = pthread_create(&worker_thread, NULL, weather_worker, NULL) == 0;
	poll_timer = lv_timer_create(weather_timer_cb, POLL_TIMER_MS, NULL);
}
