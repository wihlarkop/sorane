#include "discsys.h"
#include "scrobble.h"

#include <curl/curl.h>
#include <disc/fs.h>
#include <disc/paths.h>
#include <disc/settings.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#define SCROBBLE_CONF_NAME          "scrobble.conf"
#define SCROBBLE_QUEUE_NAME         "scrobble.queue"
#define SCROBBLE_MAX_ENTRIES        500u
#define SCROBBLE_MAX_QUEUE_BYTES    (256u * 1024u)
#define SCROBBLE_MAX_CONF_BYTES     (16u * 1024u)
#define SCROBBLE_MAX_RESP_BYTES     (64u * 1024u)
#define SCROBBLE_FIELD_MAX          512u
#define SCROBBLE_MAX_LINE           4096u
#define SCROBBLE_MAX_SECRET         256u
#define SCROBBLE_BATCH_MAX          50u
#define SCROBBLE_CONNECT_TIMEOUT_S  8L
#define SCROBBLE_TOTAL_TIMEOUT_S    20L
#define SCROBBLE_MIN_YEAR           2024
#define SCROBBLE_BACKOFF_BASE_S     30
#define SCROBBLE_BACKOFF_MAX_S      3600
#define SCROBBLE_USER_AGENT         "Sorane/1.11"
#define SCROBBLE_CAINFO_DEFAULT     "/etc/ssl/certs/ca-certificates.crt"

#define SCROBBLE_URL_LISTENBRAINZ   "https://api.listenbrainz.org/1/submit-listens"
#define SCROBBLE_URL_LASTFM         "https://ws.audioscrobbler.com/2.0/"

enum scrobble_svc {
	SVC_IDX_LB  = 0,
	SVC_IDX_LFM = 1,
	SVC_COUNT   = 2
};

#define SVC_BIT_LB  (1u << SVC_IDX_LB)
#define SVC_BIT_LFM (1u << SVC_IDX_LFM)
#define SVC_BIT_ALL (SVC_BIT_LB | SVC_BIT_LFM)

struct scrobble_entry {
	uint64_t id;
	int64_t ts;
	unsigned duration_s;
	unsigned pending;
	char *artist;
	char *album;
	char *title;
	size_t line_bytes;
};

struct scrobble_creds {
	char lb_token[SCROBBLE_MAX_SECRET];
	char lfm_api_key[SCROBBLE_MAX_SECRET];
	char lfm_api_secret[SCROBBLE_MAX_SECRET];
	char lfm_session_key[SCROBBLE_MAX_SECRET];
};

struct svc_status {
	int backoff_s;
	gint64 next_retry_us;
	bool auth_paused;
	bool single_mode;
	enum scrobble_outcome last_outcome;
	long last_http;
	uint64_t submitted;
	uint64_t rejected;
};

struct resp_buf {
	char *data;
	size_t len;
	size_t cap;
	bool overflow;
};

struct kv_param {
	char *key;
	char *val;
};

static struct {
	GMutex lock;
	GMutex io_lock;
	GCond cond;
	GThread *worker;
	gint stop_flag;
	bool started;
	bool curl_ready;

	bool enabled;
	unsigned service_mask;
	bool wifi_connected;
	bool flush_requested;
	bool queue_dirty;
	bool missing_creds_warned;
	uint64_t next_id;

	struct scrobble_creds creds;
	char conf_err[96];

	GArray *queue;
	size_t queue_bytes;
	uint64_t enqueued;
	uint64_t dropped;
	struct svc_status svc[SVC_COUNT];
} sc;

static void secure_zero(void *buf, size_t len)
{
	volatile unsigned char *p = buf;

	while (len--)
		*p++ = 0;
}

static const char *outcome_name(enum scrobble_outcome o)
{
	switch (o) {
	case SCROB_DONE:        return "DONE";
	case SCROB_PARTIAL:     return "PARTIAL";
	case SCROB_RETRY:       return "RETRY";
	case SCROB_REJECTED:    return "REJECTED";
	case SCROB_FAILED:      return "FAILED";
	case SCROB_UNAVAILABLE: return "UNAVAILABLE";
	}
	return "FAILED";
}

static bool clock_sane_ts(int64_t ts)
{
	struct tm tm;
	time_t t;

	if (ts <= 0)
		return false;
	t = (time_t)ts;
	if ((int64_t)t != ts)
		return false;
	return gmtime_r(&t, &tm) != NULL && (tm.tm_year + 1900) >= SCROBBLE_MIN_YEAR;
}

static bool clock_sane_now(void)
{
	return clock_sane_ts((int64_t)time(NULL));
}

static unsigned service_mask_from_setting(const char *s)
{
	if (!s || !strcmp(s, "both"))
		return SVC_BIT_ALL;
	if (!strcmp(s, "listenbrainz"))
		return SVC_BIT_LB;
	if (!strcmp(s, "lastfm"))
		return SVC_BIT_LFM;
	return 0;
}

static const char *service_name_from_mask(unsigned mask)
{
	if ((mask & SVC_BIT_ALL) == SVC_BIT_ALL)
		return "both";
	if (mask & SVC_BIT_LB)
		return "listenbrainz";
	if (mask & SVC_BIT_LFM)
		return "lastfm";
	return "none";
}

static bool creds_lb_ok(const struct scrobble_creds *c)
{
	return c->lb_token[0] != '\0';
}

static bool creds_lfm_ok(const struct scrobble_creds *c)
{
	return c->lfm_api_key[0] != '\0' &&
	       c->lfm_api_secret[0] != '\0' &&
	       c->lfm_session_key[0] != '\0';
}

static unsigned configured_mask(const struct scrobble_creds *c)
{
	unsigned m = 0;

	if (creds_lb_ok(c))
		m |= SVC_BIT_LB;
	if (creds_lfm_ok(c))
		m |= SVC_BIT_LFM;
	return m;
}

static void entry_clear(struct scrobble_entry *e)
{
	g_free(e->artist);
	g_free(e->album);
	g_free(e->title);
	e->artist = NULL;
	e->album = NULL;
	e->title = NULL;
	e->line_bytes = 0;
}

static void entry_copy_fields(struct scrobble_entry *dst, const struct scrobble_entry *src)
{
	dst->id = src->id;
	dst->ts = src->ts;
	dst->duration_s = src->duration_s;
	dst->pending = src->pending;
	dst->artist = g_strdup(src->artist ? src->artist : "");
	dst->album = g_strdup(src->album ? src->album : "");
	dst->title = g_strdup(src->title ? src->title : "");
	dst->line_bytes = src->line_bytes;
}

/* Truncate s to at most max_bytes without splitting a multi-byte UTF-8 sequence. */
static size_t utf8_trunc_len(const char *s, size_t max_bytes)
{
	size_t len = strlen(s);

	if (len <= max_bytes)
		return len;
	len = max_bytes;
	while (len > 0 && (((unsigned char)s[len]) & 0xC0u) == 0x80u)
		len--;
	return len;
}

static void tsv_escape_append(GString *out, const char *s, size_t max_raw_bytes)
{
	size_t n = s ? utf8_trunc_len(s, max_raw_bytes) : 0;

	for (size_t i = 0; i < n; i++) {
		unsigned char ch = (unsigned char)s[i];
		switch (ch) {
		case '\\': g_string_append(out, "\\\\"); break;
		case '\t': g_string_append(out, "\\t"); break;
		case '\n': g_string_append(out, "\\n"); break;
		case '\r': g_string_append(out, "\\r"); break;
		default:
			if (ch >= 0x20u && ch != 0x7fu)
				g_string_append_c(out, (char)ch);
			break;
		}
	}
}

static char *tsv_unescape_dup(const char *s, size_t n)
{
	GString *out = g_string_sized_new(n);

	for (size_t i = 0; i < n; i++) {
		if (s[i] == '\\' && i + 1 < n) {
			i++;
			switch (s[i]) {
			case '\\': g_string_append_c(out, '\\'); break;
			case 't':  g_string_append_c(out, '\t'); break;
			case 'n':  g_string_append_c(out, '\n'); break;
			case 'r':  g_string_append_c(out, '\r'); break;
			default:
				g_string_free(out, TRUE);
				return NULL;
			}
		} else {
			g_string_append_c(out, s[i]);
		}
	}
	return g_string_free(out, FALSE);
}

static char *sanitize_utf8_dup(const char *s, size_t max_bytes)
{
	size_t n;
	GString *out;

	if (!s)
		return g_strdup("");
	n = utf8_trunc_len(s, max_bytes);
	out = g_string_sized_new(n);
	for (size_t i = 0; i < n; i++) {
		unsigned char ch = (unsigned char)s[i];
		if (ch == '\t' || ch == '\n' || ch == '\r')
			g_string_append_c(out, ' ');
		else if (ch >= 0x20u && ch != 0x7fu)
			g_string_append_c(out, (char)ch);
	}
	return g_string_free(out, FALSE);
}

static void encode_entry(GString *out, const struct scrobble_entry *e)
{
	g_string_append_printf(out, "%" PRId64 "\t%u\t%u\t", e->ts, e->duration_s, e->pending);
	tsv_escape_append(out, e->artist, SCROBBLE_FIELD_MAX);
	g_string_append_c(out, '\t');
	tsv_escape_append(out, e->album, SCROBBLE_FIELD_MAX);
	g_string_append_c(out, '\t');
	tsv_escape_append(out, e->title, SCROBBLE_FIELD_MAX);
	g_string_append_c(out, '\n');
}

static size_t compute_entry_bytes(const struct scrobble_entry *e)
{
	GString *tmp = g_string_sized_new(128);
	size_t len;

	encode_entry(tmp, e);
	len = tmp->len;
	g_string_free(tmp, TRUE);
	return len;
}

static void queue_drop_oldest_locked(const char *reason)
{
	struct scrobble_entry *oldest;

	if (!sc.queue || sc.queue->len == 0)
		return;
	oldest = &g_array_index(sc.queue, struct scrobble_entry, 0);
	if (sc.queue_bytes >= oldest->line_bytes)
		sc.queue_bytes -= oldest->line_bytes;
	else
		sc.queue_bytes = 0;
	entry_clear(oldest);
	g_array_remove_index(sc.queue, 0);
	sc.dropped++;
	if (sc.dropped == 1 || (sc.dropped % 25u) == 0u)
		logmsg(LOG_WARNING, "scrobble: queue full (%s), dropped oldest (total dropped=%" PRIu64 ")",
		       reason, sc.dropped);
}

static void queue_push_locked(struct scrobble_entry *e)
{
	e->line_bytes = compute_entry_bytes(e);
	if (e->line_bytes > SCROBBLE_MAX_QUEUE_BYTES) {
		entry_clear(e);
		return;
	}
	while (sc.queue->len >= SCROBBLE_MAX_ENTRIES ||
	       sc.queue_bytes + e->line_bytes > SCROBBLE_MAX_QUEUE_BYTES) {
		const char *why = sc.queue->len >= SCROBBLE_MAX_ENTRIES ? "entry limit" : "byte cap";
		queue_drop_oldest_locked(why);
	}
	sc.queue_bytes += e->line_bytes;
	g_array_append_val(sc.queue, *e);
	sc.queue_dirty = true;
}

static bool parse_queue_line(char *line, struct scrobble_entry *out)
{
	char *fields[6];
	char *p = line;
	char *end = NULL;
	long long ts;
	unsigned long dur, pend;

	memset(out, 0, sizeof(*out));
	for (int i = 0; i < 6; i++) {
		fields[i] = p;
		if (i < 5) {
			p = strchr(p, '\t');
			if (!p)
				return false;
			*p++ = '\0';
		}
	}
	if (strchr(fields[5], '\t'))
		return false;

	errno = 0;
	ts = strtoll(fields[0], &end, 10);
	if (errno || end == fields[0] || *end != '\0' || !clock_sane_ts((int64_t)ts))
		return false;

	errno = 0;
	dur = strtoul(fields[1], &end, 10);
	if (errno || end == fields[1] || *end != '\0' || fields[1][0] == '-' || dur > UINT_MAX)
		return false;

	errno = 0;
	pend = strtoul(fields[2], &end, 10);
	if (errno || end == fields[2] || *end != '\0' || pend == 0 || (pend & ~SVC_BIT_ALL) != 0)
		return false;

	out->artist = tsv_unescape_dup(fields[3], strlen(fields[3]));
	out->album = tsv_unescape_dup(fields[4], strlen(fields[4]));
	out->title = tsv_unescape_dup(fields[5], strlen(fields[5]));
	if (!out->artist || !out->album || !out->title || !out->artist[0] || !out->title[0]) {
		entry_clear(out);
		return false;
	}
	out->ts = (int64_t)ts;
	out->duration_s = (unsigned)dur;
	out->pending = (unsigned)pend;
	return true;
}

static void queue_load(void)
{
	char path[PATH_MAX], line[SCROBBLE_MAX_LINE];
	struct stat st;
	int fd;
	FILE *f;
	unsigned bad = 0;

	snprintf(path, sizeof(path), "%s", disc_data_path(SCROBBLE_QUEUE_NAME));
	fd = open(path, O_RDONLY | O_NOFOLLOW);
	if (fd < 0) {
		if (errno != ENOENT)
			logmsg(LOG_WARNING, "scrobble: open queue %s: %s", path, strerror(errno));
		return;
	}
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
		logmsg(LOG_WARNING, "scrobble: queue %s is not a regular file", path);
		close(fd);
		return;
	}
	if ((uint64_t)st.st_size > (uint64_t)(SCROBBLE_MAX_QUEUE_BYTES + 4096u))
		logmsg(LOG_WARNING, "scrobble: queue %s exceeds cap (%lld bytes), truncating oldest entries",
		       path, (long long)st.st_size);
	f = fdopen(fd, "r");
	if (!f) {
		close(fd);
		return;
	}

	g_mutex_lock(&sc.lock);
	while (fgets(line, sizeof(line), f)) {
		struct scrobble_entry e;
		size_t len = strlen(line);
		if (len > 0 && line[len - 1] != '\n' && !feof(f)) {
			int ch;
			while ((ch = fgetc(f)) != EOF && ch != '\n')
				;
			bad++;
			continue;
		}
		line[strcspn(line, "\r\n")] = '\0';
		if (!line[0])
			continue;
		if (!parse_queue_line(line, &e)) {
			bad++;
			continue;
		}
		e.id = ++sc.next_id;
		queue_push_locked(&e);
	}
	if (bad > 0)
		sc.queue_dirty = true;
	g_mutex_unlock(&sc.lock);
	fclose(f);
	if (bad)
		logmsg(LOG_WARNING, "scrobble: skipped %u invalid queue line(s)", bad);
}

/* Save queue atomically with 0600 permissions. Caller must NOT hold sc.lock. */
static bool queue_save(void)
{
	char path[PATH_MAX], tmp[PATH_MAX + 8];
	GString *buf;
	bool empty, ok;
	int fd;
	FILE *f;

	g_mutex_lock(&sc.io_lock);
	g_mutex_lock(&sc.lock);
	if (!sc.queue_dirty) {
		g_mutex_unlock(&sc.lock);
		g_mutex_unlock(&sc.io_lock);
		return true;
	}
	empty = (sc.queue->len == 0);
	buf = empty ? NULL : g_string_sized_new(sc.queue_bytes + 64);
	if (buf) {
		for (guint i = 0; i < sc.queue->len; i++)
			encode_entry(buf, &g_array_index(sc.queue, struct scrobble_entry, i));
	}
	sc.queue_dirty = false;
	g_mutex_unlock(&sc.lock);

	snprintf(path, sizeof(path), "%s", disc_data_path(SCROBBLE_QUEUE_NAME));
	if (empty) {
		if (unlink(path) != 0 && errno != ENOENT) {
			logmsg(LOG_WARNING, "scrobble: unlink %s: %s", path, strerror(errno));
			g_mutex_unlock(&sc.io_lock);
			return false;
		}
		disc_sync_parent(path);
		g_mutex_unlock(&sc.io_lock);
		return true;
	}

	snprintf(tmp, sizeof(tmp), "%s.new", path);
	fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
	if (fd < 0) {
		logmsg(LOG_WARNING, "scrobble: open %s: %s", tmp, strerror(errno));
		g_string_free(buf, TRUE);
		g_mutex_lock(&sc.lock);
		sc.queue_dirty = true;
		g_mutex_unlock(&sc.lock);
		g_mutex_unlock(&sc.io_lock);
		return false;
	}
	if (fchmod(fd, 0600) != 0 || !(f = fdopen(fd, "w"))) {
		logmsg(LOG_WARNING, "scrobble: fdopen/chmod %s: %s", tmp, strerror(errno));
		close(fd);
		unlink(tmp);
		g_string_free(buf, TRUE);
		g_mutex_lock(&sc.lock);
		sc.queue_dirty = true;
		g_mutex_unlock(&sc.lock);
		g_mutex_unlock(&sc.io_lock);
		return false;
	}
	ok = (buf->len == 0) || (fwrite(buf->str, 1, buf->len, f) == buf->len);
	ok = disc_finish_atomic(f, tmp, path, ok);
	g_string_free(buf, TRUE);
	if (!ok) {
		logmsg(LOG_WARNING, "scrobble: atomic save %s failed", path);
		g_mutex_lock(&sc.lock);
		sc.queue_dirty = true;
		g_mutex_unlock(&sc.lock);
	}
	g_mutex_unlock(&sc.io_lock);
	return ok;
}

static void trim_ws(char *s)
{
	size_t len = strlen(s);
	size_t start = 0;

	while (s[start] == ' ' || s[start] == '\t')
		start++;
	if (start > 0)
		memmove(s, s + start, len - start + 1);
	len = strlen(s);
	while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n'))
		s[--len] = '\0';
}

static bool has_ctl_chars(const char *s)
{
	for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
		if (*p < 0x20u || *p == 0x7fu)
			return true;
	}
	return false;
}

static bool load_creds(char *err_out, size_t err_cap)
{
	char path[PATH_MAX], line[1024];
	struct scrobble_creds tmp;
	struct stat st;
	int fd;
	FILE *f;
	bool ok = true;

	memset(&tmp, 0, sizeof(tmp));
	if (err_out && err_cap)
		err_out[0] = '\0';
	snprintf(path, sizeof(path), "%s", disc_data_path(SCROBBLE_CONF_NAME));

	fd = open(path, O_RDONLY | O_NOFOLLOW);
	if (fd < 0) {
		if (errno != ENOENT) {
			if (err_out)
				snprintf(err_out, err_cap, "cannot open scrobble.conf: %s", strerror(errno));
			logmsg(LOG_WARNING, "scrobble: open %s: %s", path, strerror(errno));
			ok = false;
		}
		goto apply;
	}
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
		if (err_out)
			snprintf(err_out, err_cap, "scrobble.conf is not a regular file");
		logmsg(LOG_WARNING, "scrobble: %s is not a regular file", path);
		close(fd);
		ok = false;
		goto apply;
	}
	if ((st.st_mode & 0077) != 0) {
		if (err_out)
			snprintf(err_out, err_cap, "insecure mode on scrobble.conf (require 0600)");
		logmsg(LOG_WARNING, "scrobble: refusing %s with mode %04o (chmod 600 required)",
		       path, (unsigned)(st.st_mode & 0777));
		close(fd);
		ok = false;
		goto apply;
	}
	if ((uint64_t)st.st_size > (uint64_t)SCROBBLE_MAX_CONF_BYTES) {
		if (err_out)
			snprintf(err_out, err_cap, "scrobble.conf exceeds size limit");
		logmsg(LOG_WARNING, "scrobble: %s exceeds %u bytes", path, SCROBBLE_MAX_CONF_BYTES);
		close(fd);
		ok = false;
		goto apply;
	}
	f = fdopen(fd, "r");
	if (!f) {
		close(fd);
		ok = false;
		goto apply;
	}
	while (fgets(line, sizeof(line), f)) {
		char *eq, *k, *v;
		size_t len = strlen(line);
		if (len > 0 && line[len - 1] != '\n' && !feof(f)) {
			int ch;
			while ((ch = fgetc(f)) != EOF && ch != '\n')
				;
			ok = false;
			if (err_out && !err_out[0])
				snprintf(err_out, err_cap, "overlong line in scrobble.conf");
			continue;
		}
		trim_ws(line);
		if (!line[0] || line[0] == '#')
			continue;
		eq = strchr(line, '=');
		if (!eq) {
			ok = false;
			if (err_out && !err_out[0])
				snprintf(err_out, err_cap, "invalid line in scrobble.conf");
			continue;
		}
		*eq = '\0';
		k = line;
		v = eq + 1;
		trim_ws(k);
		trim_ws(v);
		if (has_ctl_chars(v) || strlen(v) >= SCROBBLE_MAX_SECRET) {
			ok = false;
			if (err_out && !err_out[0])
				snprintf(err_out, err_cap, "invalid credential value for %s", k);
			continue;
		}
		if (!strcmp(k, "listenbrainz_token"))
			snprintf(tmp.lb_token, sizeof(tmp.lb_token), "%s", v);
		else if (!strcmp(k, "lastfm_api_key"))
			snprintf(tmp.lfm_api_key, sizeof(tmp.lfm_api_key), "%s", v);
		else if (!strcmp(k, "lastfm_api_secret"))
			snprintf(tmp.lfm_api_secret, sizeof(tmp.lfm_api_secret), "%s", v);
		else if (!strcmp(k, "lastfm_session_key"))
			snprintf(tmp.lfm_session_key, sizeof(tmp.lfm_session_key), "%s", v);
		/* Ignore unknown keys without logging their values. */
	}
	secure_zero(line, sizeof(line));
	fclose(f);

apply:
	g_mutex_lock(&sc.lock);
	secure_zero(&sc.creds, sizeof(sc.creds));
	if (ok) {
		sc.creds = tmp;
		sc.conf_err[0] = '\0';
	} else {
		snprintf(sc.conf_err, sizeof(sc.conf_err), "%s",
			 (err_out && err_out[0]) ? err_out : "invalid scrobble.conf");
	}
	sc.missing_creds_warned = false;
	g_mutex_unlock(&sc.lock);
	secure_zero(&tmp, sizeof(tmp));
	return ok;
}

static size_t resp_write_cb(void *ptr, size_t size, size_t nmemb, void *userdata)
{
	struct resp_buf *rb = userdata;
	size_t n;

	if (size != 0 && nmemb > SIZE_MAX / size)
		return 0;
	n = size * nmemb;
	if (n == 0)
		return 0;
	if (n > SCROBBLE_MAX_RESP_BYTES - rb->len) {
		rb->overflow = true;
		return 0;
	}
	if (rb->len + n + 1 > rb->cap) {
		size_t cap = rb->cap ? rb->cap * 2 : 1024;
		char *p;
		while (cap < rb->len + n + 1)
			cap *= 2;
		if (cap > SCROBBLE_MAX_RESP_BYTES + 1)
			cap = SCROBBLE_MAX_RESP_BYTES + 1;
		p = realloc(rb->data, cap);
		if (!p)
			return 0;
		rb->data = p;
		rb->cap = cap;
	}
	memcpy(rb->data + rb->len, ptr, n);
	rb->len += n;
	rb->data[rb->len] = '\0';
	return n;
}

static int xfer_progress_cb(void *clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow)
{
	(void)clientp;
	(void)dltotal;
	(void)dlnow;
	(void)ultotal;
	(void)ulnow;
	return g_atomic_int_get(&sc.stop_flag) ? 1 : 0;
}

static void curl_setup_common(CURL *c, const char *url, struct resp_buf *resp)
{
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_USERAGENT, SCROBBLE_USER_AGENT);
	curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
	curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
	if (access(SCROBBLE_CAINFO_DEFAULT, R_OK) == 0)
		curl_easy_setopt(c, CURLOPT_CAINFO, SCROBBLE_CAINFO_DEFAULT);
#ifdef CURLOPT_PROTOCOLS_STR
	curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
	curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
	curl_easy_setopt(c, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
	curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
#endif
	/* Never follow redirects on authenticated pinned endpoints. */
	curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
	curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, SCROBBLE_CONNECT_TIMEOUT_S);
	curl_easy_setopt(c, CURLOPT_TIMEOUT, SCROBBLE_TOTAL_TIMEOUT_S);
	curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(c, CURLOPT_VERBOSE, 0L);
	curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, xfer_progress_cb);
	curl_easy_setopt(c, CURLOPT_XFERINFODATA, NULL);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, resp_write_cb);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, resp);
}

static void json_append_escaped(GString *out, const char *s)
{
	g_string_append_c(out, '"');
	for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
		switch (*p) {
		case '"':  g_string_append(out, "\\\""); break;
		case '\\': g_string_append(out, "\\\\"); break;
		case '\b': g_string_append(out, "\\b"); break;
		case '\f': g_string_append(out, "\\f"); break;
		case '\n': g_string_append(out, "\\n"); break;
		case '\r': g_string_append(out, "\\r"); break;
		case '\t': g_string_append(out, "\\t"); break;
		default:
			if (*p < 0x20u)
				g_string_append_printf(out, "\\u%04x", *p);
			else
				g_string_append_c(out, (char)*p);
			break;
		}
	}
	g_string_append_c(out, '"');
}

/* Minimal JSON integer lookup for trusted flat keys ("error", "accepted", "ignored"). */
static bool json_find_int(const char *json, const char *key, long *out_val)
{
	char needle[64];
	const char *p;
	char *end = NULL;
	long v;

	if (!json)
		return false;
	if (snprintf(needle, sizeof(needle), "\"%s\"", key) >= (int)sizeof(needle))
		return false;
	p = json;
	while ((p = strstr(p, needle)) != NULL) {
		const char *q = p + strlen(needle);
		while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')
			q++;
		if (*q == ':') {
			q++;
			while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')
				q++;
			errno = 0;
			v = strtol(q, &end, 10);
			if (!errno && end != q) {
				*out_val = v;
				return true;
			}
		}
		p += strlen(needle);
	}
	return false;
}

static enum scrobble_outcome submit_listenbrainz(const struct scrobble_entry *batch, size_t count,
						 const struct scrobble_creds *creds,
						 long *http_out, bool *auth_pause_out,
						 bool *drop_batch_out, bool *isolate_single_out)
{
	CURL *c = NULL;
	struct curl_slist *hdrs = NULL;
	struct resp_buf resp = { 0 };
	GString *body = NULL;
	char auth[SCROBBLE_MAX_SECRET + 32];
	CURLcode rc;
	long http = 0;
	enum scrobble_outcome outcome = SCROB_FAILED;

	*http_out = 0;
	*auth_pause_out = false;
	*drop_batch_out = false;
	*isolate_single_out = false;

	if (count == 0 || !creds_lb_ok(creds))
		return SCROB_UNAVAILABLE;

	c = curl_easy_init();
	if (!c)
		return SCROB_FAILED;

	body = g_string_sized_new(count * 256);
	g_string_append_printf(body, "{\"listen_type\":\"%s\",\"payload\":[",
			       count == 1 ? "single" : "import");
	for (size_t i = 0; i < count; i++) {
		if (i > 0)
			g_string_append_c(body, ',');
		g_string_append_printf(body, "{\"listened_at\":%" PRId64 ",\"track_metadata\":{\"artist_name\":",
				       batch[i].ts);
		json_append_escaped(body, batch[i].artist);
		g_string_append(body, ",\"track_name\":");
		json_append_escaped(body, batch[i].title);
		if (batch[i].album && batch[i].album[0]) {
			g_string_append(body, ",\"release_name\":");
			json_append_escaped(body, batch[i].album);
		}
		g_string_append(body, ",\"additional_info\":{\"media_player\":\"Sorane\"");
		if (batch[i].duration_s > 0) {
			unsigned long long dur_ms = (unsigned long long)batch[i].duration_s * 1000ULL;
			g_string_append_printf(body, ",\"duration_ms\":%llu", dur_ms);
		}
		g_string_append(body, "}}}");
	}
	g_string_append(body, "]}");

	snprintf(auth, sizeof(auth), "Authorization: Token %s", creds->lb_token);
	hdrs = curl_slist_append(hdrs, "Content-Type: application/json; charset=utf-8");
	hdrs = curl_slist_append(hdrs, auth);
	curl_setup_common(c, SCROBBLE_URL_LISTENBRAINZ, &resp);
	curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdrs);
	curl_easy_setopt(c, CURLOPT_POST, 1L);
	curl_easy_setopt(c, CURLOPT_POSTFIELDS, body->str);
	curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)body->len);

	rc = curl_easy_perform(c);
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &http);
	*http_out = http;

	if (rc == CURLE_ABORTED_BY_CALLBACK && g_atomic_int_get(&sc.stop_flag)) {
		outcome = SCROB_UNAVAILABLE;
	} else if (rc != CURLE_OK) {
		logmsg(LOG_WARNING, "scrobble: listenbrainz curl error %d (%s)", (int)rc, curl_easy_strerror(rc));
		outcome = SCROB_RETRY;
	} else if (http == 200) {
		*drop_batch_out = true;
		outcome = SCROB_DONE;
	} else if (http == 401 || http == 403) {
		logmsg(LOG_WARNING, "scrobble: listenbrainz auth rejected (HTTP %ld), pausing service until reload", http);
		*auth_pause_out = true;
		outcome = SCROB_REJECTED;
	} else if (http == 400 || http == 413 || http == 422) {
		if (count > 1) {
			logmsg(LOG_WARNING, "scrobble: listenbrainz HTTP %ld on batch of %zu, isolating single tracks",
			       http, count);
			*isolate_single_out = true;
			outcome = SCROB_RETRY;
		} else {
			logmsg(LOG_WARNING, "scrobble: listenbrainz permanently rejected track (HTTP %ld)", http);
			*drop_batch_out = true;
			outcome = SCROB_REJECTED;
		}
	} else if (http == 429 || http >= 500) {
		logmsg(LOG_WARNING, "scrobble: listenbrainz temporary HTTP %ld, will retry", http);
		outcome = SCROB_RETRY;
	} else {
		logmsg(LOG_WARNING, "scrobble: listenbrainz unexpected HTTP %ld, pausing service", http);
		*auth_pause_out = true;
		outcome = SCROB_REJECTED;
	}

	secure_zero(auth, sizeof(auth));
	curl_slist_free_all(hdrs);
	curl_easy_cleanup(c);
	g_string_free(body, TRUE);
	free(resp.data);
	return outcome;
}

static void kv_param_free(gpointer p)
{
	struct kv_param *kv = p;

	if (!kv)
		return;
	if (kv->val)
		secure_zero(kv->val, strlen(kv->val));
	g_free(kv->key);
	g_free(kv->val);
	g_free(kv);
}

static void kv_param_add(GPtrArray *arr, const char *key, const char *val)
{
	struct kv_param *kv = g_new0(struct kv_param, 1);

	kv->key = g_strdup(key);
	kv->val = g_strdup(val ? val : "");
	g_ptr_array_add(arr, kv);
}

static gint kv_param_cmp(gconstpointer a, gconstpointer b)
{
	const struct kv_param *pa = *(const struct kv_param *const *)a;
	const struct kv_param *pb = *(const struct kv_param *const *)b;

	return strcmp(pa->key, pb->key);
}

static bool lastfm_is_auth_error(long code)
{
	switch (code) {
	case 4:  /* Authentication Failed */
	case 9:  /* Invalid session key */
	case 10: /* Invalid API key */
	case 13: /* Invalid method signature supplied */
	case 14: /* Unauthorized Token */
	case 15: /* Token expired */
	case 26: /* Suspended API key */
		return true;
	default:
		return false;
	}
}

static bool lastfm_is_transient_error(long code)
{
	switch (code) {
	case 8:  /* Operation failed - try again */
	case 11: /* Service Offline */
	case 16: /* Temporarily unavailable */
	case 29: /* Rate limit exceeded */
		return true;
	default:
		return false;
	}
}

static enum scrobble_outcome submit_lastfm(const struct scrobble_entry *batch, size_t count,
					   const struct scrobble_creds *creds,
					   long *http_out, bool *auth_pause_out,
					   bool *drop_batch_out, bool *isolate_single_out)
{
	CURL *c = NULL;
	struct curl_slist *hdrs = NULL;
	struct resp_buf resp = { 0 };
	GPtrArray *params = NULL;
	GString *sig_src = NULL;
	GString *post = NULL;
	char *api_sig = NULL;
	CURLcode rc;
	long http = 0;
	long lfm_err = 0;
	enum scrobble_outcome outcome = SCROB_FAILED;

	*http_out = 0;
	*auth_pause_out = false;
	*drop_batch_out = false;
	*isolate_single_out = false;

	if (count == 0 || !creds_lfm_ok(creds))
		return SCROB_UNAVAILABLE;

	c = curl_easy_init();
	if (!c)
		return SCROB_FAILED;

	params = g_ptr_array_new_with_free_func(kv_param_free);
	kv_param_add(params, "method", "track.scrobble");
	kv_param_add(params, "api_key", creds->lfm_api_key);
	kv_param_add(params, "sk", creds->lfm_session_key);
	for (size_t i = 0; i < count; i++) {
		char k[32], num[32];
		snprintf(k, sizeof(k), "artist[%zu]", i);
		kv_param_add(params, k, batch[i].artist);
		snprintf(k, sizeof(k), "track[%zu]", i);
		kv_param_add(params, k, batch[i].title);
		snprintf(num, sizeof(num), "%" PRId64, batch[i].ts);
		snprintf(k, sizeof(k), "timestamp[%zu]", i);
		kv_param_add(params, k, num);
		if (batch[i].album && batch[i].album[0]) {
			snprintf(k, sizeof(k), "album[%zu]", i);
			kv_param_add(params, k, batch[i].album);
		}
		if (batch[i].duration_s > 0) {
			snprintf(num, sizeof(num), "%u", batch[i].duration_s);
			snprintf(k, sizeof(k), "duration[%zu]", i);
			kv_param_add(params, k, num);
		}
	}

	g_ptr_array_sort(params, kv_param_cmp);

	sig_src = g_string_sized_new(count * 128 + 256);
	post = g_string_sized_new(count * 256 + 256);
	for (guint i = 0; i < params->len; i++) {
		struct kv_param *kv = g_ptr_array_index(params, i);
		char *ek, *ev;

		g_string_append(sig_src, kv->key);
		g_string_append(sig_src, kv->val);

		ek = curl_easy_escape(c, kv->key, 0);
		ev = curl_easy_escape(c, kv->val, 0);
		if (!ek || !ev) {
			curl_free(ek);
			curl_free(ev);
			outcome = SCROB_FAILED;
			goto cleanup;
		}
		if (i > 0)
			g_string_append_c(post, '&');
		g_string_append_printf(post, "%s=%s", ek, ev);
		curl_free(ek);
		curl_free(ev);
	}
	g_string_append(sig_src, creds->lfm_api_secret);

	api_sig = g_compute_checksum_for_string(G_CHECKSUM_MD5, sig_src->str, (gssize)sig_src->len);
	if (!api_sig) {
		outcome = SCROB_FAILED;
		goto cleanup;
	}
	g_string_append_printf(post, "&format=json&api_sig=%s", api_sig);

	hdrs = curl_slist_append(hdrs, "Content-Type: application/x-www-form-urlencoded; charset=utf-8");
	curl_setup_common(c, SCROBBLE_URL_LASTFM, &resp);
	curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdrs);
	curl_easy_setopt(c, CURLOPT_POST, 1L);
	curl_easy_setopt(c, CURLOPT_POSTFIELDS, post->str);
	curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)post->len);

	rc = curl_easy_perform(c);
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &http);
	*http_out = http;

	if (rc == CURLE_ABORTED_BY_CALLBACK && g_atomic_int_get(&sc.stop_flag)) {
		outcome = SCROB_UNAVAILABLE;
	} else if (rc != CURLE_OK) {
		logmsg(LOG_WARNING, "scrobble: lastfm curl error %d (%s)", (int)rc, curl_easy_strerror(rc));
		outcome = SCROB_RETRY;
	} else if (resp.data && json_find_int(resp.data, "error", &lfm_err) &&
		   (http != 200 || !strstr(resp.data, "\"scrobbles\""))) {
		if (lastfm_is_auth_error(lfm_err)) {
			logmsg(LOG_WARNING, "scrobble: lastfm auth/key error %ld (HTTP %ld), pausing service until reload",
			       lfm_err, http);
			*auth_pause_out = true;
			outcome = SCROB_REJECTED;
		} else if (lastfm_is_transient_error(lfm_err)) {
			logmsg(LOG_WARNING, "scrobble: lastfm transient error %ld (HTTP %ld), will retry",
			       lfm_err, http);
			outcome = SCROB_RETRY;
		} else if (count > 1 && (lfm_err == 6 || http == 400)) {
			logmsg(LOG_WARNING, "scrobble: lastfm error %ld on batch of %zu, isolating single tracks",
			       lfm_err, count);
			*isolate_single_out = true;
			outcome = SCROB_RETRY;
		} else {
			logmsg(LOG_WARNING, "scrobble: lastfm permanent error %ld (HTTP %ld), dropping batch",
			       lfm_err, http);
			*drop_batch_out = true;
			outcome = SCROB_REJECTED;
		}
	} else if (http == 401 || http == 403) {
		logmsg(LOG_WARNING, "scrobble: lastfm auth rejected (HTTP %ld), pausing service until reload", http);
		*auth_pause_out = true;
		outcome = SCROB_REJECTED;
	} else if (http == 429 || http >= 500) {
		logmsg(LOG_WARNING, "scrobble: lastfm temporary HTTP %ld, will retry", http);
		outcome = SCROB_RETRY;
	} else if (http == 200) {
		const char *attr = resp.data ? strstr(resp.data, "\"@attr\"") : NULL;
		long accepted = 0, ignored = 0;
		bool has_acc = attr && json_find_int(attr, "accepted", &accepted);
		bool has_ign = attr && json_find_int(attr, "ignored", &ignored);
		if (!has_acc && !has_ign) {
			logmsg(LOG_WARNING, "scrobble: lastfm HTTP 200 without scrobble @attr, will retry");
			outcome = SCROB_RETRY;
		} else {
			if (ignored > 0)
				logmsg(LOG_INFO, "scrobble: lastfm accepted=%ld ignored=%ld", accepted, ignored);
			*drop_batch_out = true;
			outcome = (ignored > 0) ? SCROB_PARTIAL : SCROB_DONE;
		}
	} else if (http == 400 && count > 1) {
		*isolate_single_out = true;
		outcome = SCROB_RETRY;
	} else if (http == 400) {
		logmsg(LOG_WARNING, "scrobble: lastfm permanently rejected track (HTTP %ld)", http);
		*drop_batch_out = true;
		outcome = SCROB_REJECTED;
	} else {
		logmsg(LOG_WARNING, "scrobble: lastfm unexpected HTTP %ld, pausing service", http);
		*auth_pause_out = true;
		outcome = SCROB_REJECTED;
	}

cleanup:
	if (sig_src) {
		secure_zero(sig_src->str, sig_src->len);
		g_string_free(sig_src, TRUE);
	}
	if (post) {
		secure_zero(post->str, post->len);
		g_string_free(post, TRUE);
	}
	g_free(api_sig);
	if (params)
		g_ptr_array_free(params, TRUE);
	curl_slist_free_all(hdrs);
	curl_easy_cleanup(c);
	free(resp.data);
	return outcome;
}

static void free_batch(struct scrobble_entry *batch, size_t count)
{
	for (size_t i = 0; i < count; i++)
		entry_clear(&batch[i]);
}

/* Returns true if any progress was made (entries cleared or single-mode isolation triggered). */
static bool process_service(int idx)
{
	unsigned bit = (1u << idx);
	struct scrobble_entry batch[SCROBBLE_BATCH_MAX];
	struct scrobble_creds creds;
	size_t count = 0;
	size_t max_batch;
	gint64 now_us = g_get_monotonic_time();
	long http = 0;
	bool auth_pause = false, drop_batch = false, isolate_single = false;
	enum scrobble_outcome outcome;
	bool progress = false;

	memset(batch, 0, sizeof(batch));
	memset(&creds, 0, sizeof(creds));

	g_mutex_lock(&sc.lock);
	if (!sc.enabled || !(sc.service_mask & bit) || !sc.wifi_connected ||
	    sc.svc[idx].auth_paused || sc.svc[idx].next_retry_us > now_us) {
		g_mutex_unlock(&sc.lock);
		return false;
	}
	creds = sc.creds;
	if ((idx == SVC_IDX_LB && !creds_lb_ok(&creds)) ||
	    (idx == SVC_IDX_LFM && !creds_lfm_ok(&creds))) {
		g_mutex_unlock(&sc.lock);
		secure_zero(&creds, sizeof(creds));
		return false;
	}
	max_batch = sc.svc[idx].single_mode ? 1u : SCROBBLE_BATCH_MAX;
	for (guint i = 0; i < sc.queue->len && count < max_batch; i++) {
		struct scrobble_entry *e = &g_array_index(sc.queue, struct scrobble_entry, i);
		if ((e->pending & bit) && clock_sane_ts(e->ts))
			entry_copy_fields(&batch[count++], e);
	}
	g_mutex_unlock(&sc.lock);

	if (count == 0 || !clock_sane_now()) {
		secure_zero(&creds, sizeof(creds));
		free_batch(batch, count);
		return false;
	}

	if (idx == SVC_IDX_LB)
		outcome = submit_listenbrainz(batch, count, &creds, &http,
					      &auth_pause, &drop_batch, &isolate_single);
	else
		outcome = submit_lastfm(batch, count, &creds, &http,
					&auth_pause, &drop_batch, &isolate_single);
	secure_zero(&creds, sizeof(creds));

	g_mutex_lock(&sc.lock);
	sc.svc[idx].last_outcome = outcome;
	sc.svc[idx].last_http = http;
	if (auth_pause) {
		sc.svc[idx].auth_paused = true;
		sc.svc[idx].backoff_s = 0;
		sc.svc[idx].next_retry_us = 0;
	} else if (isolate_single) {
		sc.svc[idx].single_mode = true;
		sc.svc[idx].backoff_s = 0;
		sc.svc[idx].next_retry_us = 0;
		progress = true;
	} else if (drop_batch) {
		size_t cleared = 0;
		for (size_t b = 0; b < count; b++) {
			uint64_t target = batch[b].id;
			for (guint i = 0; i < sc.queue->len; i++) {
				struct scrobble_entry *e = &g_array_index(sc.queue, struct scrobble_entry, i);
				if (e->id == target) {
					if (e->pending & bit) {
						e->pending &= ~bit;
						sc.queue_dirty = true;
						cleared++;
						if (e->pending == 0) {
							if (sc.queue_bytes >= e->line_bytes)
								sc.queue_bytes -= e->line_bytes;
							else
								sc.queue_bytes = 0;
							entry_clear(e);
							g_array_remove_index(sc.queue, i);
						}
					}
					break;
				}
			}
		}
		if (outcome == SCROB_REJECTED)
			sc.svc[idx].rejected += cleared;
		else
			sc.svc[idx].submitted += cleared;
		if (outcome == SCROB_DONE || outcome == SCROB_PARTIAL) {
			sc.svc[idx].backoff_s = 0;
			sc.svc[idx].next_retry_us = 0;
			sc.svc[idx].single_mode = false;
		}
		progress = cleared > 0;
	} else if (outcome == SCROB_RETRY) {
		int next = sc.svc[idx].backoff_s ? sc.svc[idx].backoff_s * 2 : SCROBBLE_BACKOFF_BASE_S;
		if (next > SCROBBLE_BACKOFF_MAX_S)
			next = SCROBBLE_BACKOFF_MAX_S;
		sc.svc[idx].backoff_s = next;
		sc.svc[idx].next_retry_us = g_get_monotonic_time() + (gint64)next * G_USEC_PER_SEC;
	}
	g_mutex_unlock(&sc.lock);

	free_batch(batch, count);
	return progress;
}

static bool has_pending_for_svc_locked(int idx)
{
	unsigned bit = (1u << idx);

	for (guint i = 0; i < sc.queue->len; i++) {
		if (g_array_index(sc.queue, struct scrobble_entry, i).pending & bit)
			return true;
	}
	return false;
}

static gpointer worker_main(gpointer data)
{
	(void)data;
	for (;;) {
		bool dirty;
		gint64 now_us, wait_until = 0;
		bool any_work = false;

		g_mutex_lock(&sc.lock);
		dirty = sc.queue_dirty;
		sc.flush_requested = false;
		g_mutex_unlock(&sc.lock);

		if (dirty)
			queue_save();

		if (g_atomic_int_get(&sc.stop_flag))
			break;

		if (sc.curl_ready) {
			for (int idx = 0; idx < SVC_COUNT; idx++) {
				while (!g_atomic_int_get(&sc.stop_flag) && process_service(idx))
					queue_save();
			}
		}

		if (g_atomic_int_get(&sc.stop_flag))
			break;

		g_mutex_lock(&sc.lock);
		if (sc.queue_dirty || sc.flush_requested) {
			g_mutex_unlock(&sc.lock);
			continue;
		}
		now_us = g_get_monotonic_time();
		for (int idx = 0; idx < SVC_COUNT; idx++) {
			unsigned bit = (1u << idx);
			bool ok_creds = (idx == SVC_IDX_LB) ? creds_lb_ok(&sc.creds) : creds_lfm_ok(&sc.creds);
			if (!sc.enabled || !(sc.service_mask & bit) || !ok_creds ||
			    !sc.wifi_connected || sc.svc[idx].auth_paused ||
			    !has_pending_for_svc_locked(idx))
				continue;
			if (sc.svc[idx].next_retry_us <= now_us) {
				any_work = true;
				break;
			}
			if (wait_until == 0 || sc.svc[idx].next_retry_us < wait_until)
				wait_until = sc.svc[idx].next_retry_us;
		}
		if (!g_atomic_int_get(&sc.stop_flag) && !any_work) {
			if (wait_until > 0)
				g_cond_wait_until(&sc.cond, &sc.lock, wait_until);
			else
				g_cond_wait(&sc.cond, &sc.lock);
		}
		g_mutex_unlock(&sc.lock);
	}
	queue_save();
	return NULL;
}

static void refresh_wifi_snapshot(void)
{
	char ssid[64], ip[20];
	bool connected;

	wifi_link(ssid, sizeof(ssid), ip, sizeof(ip));
	connected = (ip[0] != '\0');
	g_mutex_lock(&sc.lock);
	sc.wifi_connected = connected;
	g_mutex_unlock(&sc.lock);
}

static void reset_svc_pause_and_backoff_locked(void)
{
	for (int i = 0; i < SVC_COUNT; i++) {
		sc.svc[i].auth_paused = false;
		sc.svc[i].backoff_s = 0;
		sc.svc[i].next_retry_us = 0;
		sc.svc[i].single_mode = false;
	}
}

void listen_counted(const char *uri, const char *artist, const char *album,
		    const char *title, unsigned duration_s, unsigned heard_s)
{
	struct scrobble_entry e;
	int64_t now;
	unsigned mask;

	(void)uri;
	(void)heard_s;

	if (!sc.started || !set_get_bool("scrobble.enabled"))
		return;
	if (!artist || !*artist || !title || !*title) {
		logmsg(LOG_INFO, "scrobble: skipping track missing artist or title");
		return;
	}
	now = (int64_t)time(NULL);
	if (!clock_sane_ts(now)) {
		logmsg(LOG_INFO, "scrobble: clock unset, skipping scrobble enqueue");
		return;
	}

	g_mutex_lock(&sc.lock);
	mask = sc.service_mask & configured_mask(&sc.creds);
	if (mask == 0) {
		if (!sc.missing_creds_warned) {
			logmsg(LOG_WARNING, "scrobble: enabled but no valid credentials configured in %s",
			       disc_data_path(SCROBBLE_CONF_NAME));
			sc.missing_creds_warned = true;
		}
		g_mutex_unlock(&sc.lock);
		return;
	}
	memset(&e, 0, sizeof(e));
	e.id = ++sc.next_id;
	e.ts = now;
	e.duration_s = duration_s;
	e.pending = mask;
	e.artist = sanitize_utf8_dup(artist, SCROBBLE_FIELD_MAX);
	e.album = sanitize_utf8_dup(album, SCROBBLE_FIELD_MAX);
	e.title = sanitize_utf8_dup(title, SCROBBLE_FIELD_MAX);
	if (!e.artist[0] || !e.title[0]) {
		entry_clear(&e);
		g_mutex_unlock(&sc.lock);
		return;
	}
	queue_push_locked(&e);
	sc.enqueued++;
	g_cond_signal(&sc.cond);
	g_mutex_unlock(&sc.lock);
}

void scrobble_on_wifi(bool connected)
{
	if (!sc.started)
		return;
	g_mutex_lock(&sc.lock);
	sc.wifi_connected = connected;
	if (connected && sc.enabled) {
		for (int i = 0; i < SVC_COUNT; i++) {
			sc.svc[i].backoff_s = 0;
			sc.svc[i].next_retry_us = 0;
		}
		sc.flush_requested = true;
		g_cond_signal(&sc.cond);
	}
	g_mutex_unlock(&sc.lock);
}

void scrobble_settings_changed(void)
{
	bool enabled;
	unsigned mask;

	if (!sc.started)
		return;
	enabled = set_get_bool("scrobble.enabled");
	mask = service_mask_from_setting(set_get("scrobble.service"));
	if (enabled)
		load_creds(NULL, 0);
	refresh_wifi_snapshot();

	g_mutex_lock(&sc.lock);
	sc.enabled = enabled;
	sc.service_mask = mask;
	sc.missing_creds_warned = false;
	if (enabled) {
		reset_svc_pause_and_backoff_locked();
		sc.flush_requested = true;
	}
	g_cond_signal(&sc.cond);
	g_mutex_unlock(&sc.lock);
}

static void status_fields(struct kvbuf *out)
{
	gint64 now_us = g_get_monotonic_time();
	bool clock_ok = clock_sane_now();
	bool lb_set, lfm_key, lfm_sec, lfm_sk;
	bool enabled, wifi;
	unsigned mask;
	guint qlen;
	size_t qbytes;
	uint64_t enq, drop;
	struct svc_status lb, lfm;
	char conf_err[96];

	g_mutex_lock(&sc.lock);
	enabled = sc.enabled;
	mask = sc.service_mask;
	wifi = sc.wifi_connected;
	qlen = sc.queue ? sc.queue->len : 0;
	qbytes = sc.queue_bytes;
	enq = sc.enqueued;
	drop = sc.dropped;
	lb_set = sc.creds.lb_token[0] != '\0';
	lfm_key = sc.creds.lfm_api_key[0] != '\0';
	lfm_sec = sc.creds.lfm_api_secret[0] != '\0';
	lfm_sk = sc.creds.lfm_session_key[0] != '\0';
	lb = sc.svc[SVC_IDX_LB];
	lfm = sc.svc[SVC_IDX_LFM];
	snprintf(conf_err, sizeof(conf_err), "%s", sc.conf_err);
	g_mutex_unlock(&sc.lock);

	kv_raw(out, "=");
	kv_int(out, "enabled", enabled);
	kv_str(out, "service", service_name_from_mask(mask));
	kv_int(out, "wifi", wifi);
	kv_int(out, "clock_ok", clock_ok);
	kv_int(out, "queue_len", (long)qlen);
	kv_int(out, "queue_bytes", (long)qbytes);
	kv_int(out, "queue_max", (long)SCROBBLE_MAX_ENTRIES);
	kv_int(out, "queue_max_bytes", (long)SCROBBLE_MAX_QUEUE_BYTES);
	kv_int(out, "enqueued", (long)enq);
	kv_int(out, "dropped", (long)drop);

	kv_int(out, "lb_configured", lb_set);
	kv_str(out, "lb_token", lb_set ? "****" : "");
	kv_int(out, "lb_paused", lb.auth_paused);
	kv_str(out, "lb_outcome", outcome_name(lb.last_outcome));
	kv_int(out, "lb_http", lb.last_http);
	kv_int(out, "lb_submitted", (long)lb.submitted);
	kv_int(out, "lb_rejected", (long)lb.rejected);
	kv_int(out, "lb_backoff_s",
	       lb.next_retry_us > now_us ? (long)((lb.next_retry_us - now_us) / G_USEC_PER_SEC) : 0);

	kv_int(out, "lfm_configured", lfm_key && lfm_sec && lfm_sk);
	kv_str(out, "lfm_api_key", lfm_key ? "****" : "");
	kv_str(out, "lfm_api_secret", lfm_sec ? "****" : "");
	kv_str(out, "lfm_session_key", lfm_sk ? "****" : "");
	kv_int(out, "lfm_paused", lfm.auth_paused);
	kv_str(out, "lfm_outcome", outcome_name(lfm.last_outcome));
	kv_int(out, "lfm_http", lfm.last_http);
	kv_int(out, "lfm_submitted", (long)lfm.submitted);
	kv_int(out, "lfm_rejected", (long)lfm.rejected);
	kv_int(out, "lfm_backoff_s",
	       lfm.next_retry_us > now_us ? (long)((lfm.next_retry_us - now_us) / G_USEC_PER_SEC) : 0);

	if (conf_err[0])
		kv_str(out, "conf_err", conf_err);
	kv_end(out);
}

int scrobble_command(const char *verb, struct kvbuf *out, char *err, size_t errlen)
{
	if (!sc.started) {
		snprintf(err, errlen, "scrobbler not initialized");
		return -1;
	}
	if (!verb || !verb[0] || !strcmp(verb, "status")) {
		status_fields(out);
		return 0;
	}
	if (!strcmp(verb, "reload")) {
		char cerr[96] = "";
		bool ok = load_creds(cerr, sizeof(cerr));
		refresh_wifi_snapshot();
		g_mutex_lock(&sc.lock);
		reset_svc_pause_and_backoff_locked();
		if (sc.enabled && ok)
			sc.flush_requested = true;
		g_cond_signal(&sc.cond);
		g_mutex_unlock(&sc.lock);
		if (!ok) {
			snprintf(err, errlen, "%s", cerr[0] ? cerr : "failed to reload scrobble.conf");
			return -1;
		}
		return 0;
	}
	if (!strcmp(verb, "flush")) {
		char cerr[96] = "";
		bool enabled, have_creds;
		refresh_wifi_snapshot();
		if (!load_creds(cerr, sizeof(cerr))) {
			snprintf(err, errlen, "%s", cerr[0] ? cerr : "failed to reload scrobble.conf");
			return -1;
		}
		g_mutex_lock(&sc.lock);
		enabled = sc.enabled;
		have_creds = (sc.service_mask & configured_mask(&sc.creds)) != 0;
		if (enabled && have_creds) {
			reset_svc_pause_and_backoff_locked();
			sc.flush_requested = true;
			g_cond_signal(&sc.cond);
		}
		g_mutex_unlock(&sc.lock);
		if (!enabled) {
			snprintf(err, errlen, "scrobbling is disabled");
			return -1;
		}
		if (!have_creds) {
			snprintf(err, errlen, "no credentials configured for selected service");
			return -1;
		}
		return 0;
	}
	if (!strcmp(verb, "clear")) {
		g_mutex_lock(&sc.lock);
		for (guint i = 0; i < sc.queue->len; i++)
			entry_clear(&g_array_index(sc.queue, struct scrobble_entry, i));
		g_array_set_size(sc.queue, 0);
		sc.queue_bytes = 0;
		sc.queue_dirty = true;
		g_cond_signal(&sc.cond);
		g_mutex_unlock(&sc.lock);
		return 0;
	}
	snprintf(err, errlen, "usage: scrobble [status|flush|clear|reload]");
	return -1;
}

void scrobble_init(void)
{
	if (sc.started)
		return;
	g_mutex_init(&sc.lock);
	g_mutex_init(&sc.io_lock);
	g_cond_init(&sc.cond);
	g_atomic_int_set(&sc.stop_flag, 0);
	sc.queue = g_array_new(FALSE, TRUE, sizeof(struct scrobble_entry));
	sc.curl_ready = (curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK);
	if (!sc.curl_ready)
		logmsg(LOG_WARNING, "scrobble: curl_global_init failed; offline queue only");
	sc.enabled = set_get_bool("scrobble.enabled");
	sc.service_mask = service_mask_from_setting(set_get("scrobble.service"));
	sc.svc[SVC_IDX_LB].last_outcome = SCROB_UNAVAILABLE;
	sc.svc[SVC_IDX_LFM].last_outcome = SCROB_UNAVAILABLE;
	load_creds(NULL, 0);
	queue_load();
	refresh_wifi_snapshot();
	sc.started = true;
	sc.worker = g_thread_new("scrobble", worker_main, NULL);
}

void scrobble_shutdown(void)
{
	if (!sc.started)
		return;
	g_atomic_int_set(&sc.stop_flag, 1);
	g_mutex_lock(&sc.lock);
	g_cond_signal(&sc.cond);
	g_mutex_unlock(&sc.lock);
	if (sc.worker) {
		g_thread_join(sc.worker);
		sc.worker = NULL;
	}
	queue_save();
	if (sc.curl_ready) {
		curl_global_cleanup();
		sc.curl_ready = false;
	}
	g_mutex_lock(&sc.lock);
	secure_zero(&sc.creds, sizeof(sc.creds));
	if (sc.queue) {
		for (guint i = 0; i < sc.queue->len; i++)
			entry_clear(&g_array_index(sc.queue, struct scrobble_entry, i));
		g_array_free(sc.queue, TRUE);
		sc.queue = NULL;
	}
	g_mutex_unlock(&sc.lock);
	g_cond_clear(&sc.cond);
	g_mutex_clear(&sc.io_lock);
	g_mutex_clear(&sc.lock);
	sc.started = false;
}
