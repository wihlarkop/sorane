#include "lyrics_online.h"
#include "cardio.h"

#define JSMN_STATIC
#include "jsmn.h"
#include <curl/curl.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LIMIT (256 * 1024)
#define MAX_MISSES 64

struct response { char *data; size_t len; };
struct miss { char *artist, *title; unsigned duration_ms; struct miss *next; };
struct xfer { unsigned serial; };
static struct miss *misses;
static int miss_count;
static pthread_mutex_t miss_mu = PTHREAD_MUTEX_INITIALIZER;
static atomic_uint allow_serial;

bool lyrics_online_init(void)
{
	atomic_store(&allow_serial, 1);
	return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

void lyrics_online_allow(unsigned serial)
{
	atomic_store(&allow_serial, serial);
}

void lyrics_online_clear_misses(void)
{
	pthread_mutex_lock(&miss_mu);
	while (misses) {
		struct miss *m = misses;
		misses = m->next;
		free(m->artist);
		free(m->title);
		free(m);
	}
	miss_count = 0;
	pthread_mutex_unlock(&miss_mu);
}

void lyrics_online_cleanup(void)
{
	lyrics_online_clear_misses();
	curl_global_cleanup();
}

static bool is_cancelled(unsigned serial)
{
	unsigned cur = atomic_load(&allow_serial);
	return !cur || cur != serial;
}

static int progress(void *arg, curl_off_t total, curl_off_t now, curl_off_t up_total, curl_off_t up_now)
{
	struct xfer *x = arg;
	(void)total; (void)now; (void)up_total; (void)up_now;
	return is_cancelled(x->serial) ? 1 : 0;
}

static size_t receive(char *data, size_t size, size_t count, void *arg)
{
	struct response *r = arg;
	size_t n;
	char *p;
	if (size && count > (LIMIT - r->len) / size)
		return 0;
	n = size * count;
	p = realloc(r->data, r->len + n + 1);
	if (!p)
		return 0;
	r->data = p;
	memcpy(p + r->len, data, n);
	r->len += n;
	p[r->len] = 0;
	return n;
}

static int hex4(const char *p)
{
	int v = 0;
	for (int i = 0; i < 4; i++) {
		char c = p[i];
		int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
		if (d < 0) return -1;
		v = v * 16 + d;
	}
	return v;
}

static char *decode(const char *s, const jsmntok_t *t)
{
	const char *p = s + t->start, *end = s + t->end;
	char *out = malloc((size_t)(end - p) + 1), *d = out;
	if (!out) return NULL;
	while (p < end) {
		unsigned cp;
		if (*p != '\\') { *d++ = *p++; continue; }
		p++;
		if (p == end) goto bad;
		if (*p != 'u') {
			char c = *p++;
			*d++ = c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
			continue;
		}
		if (end - p < 5 || (int)(cp = (unsigned)hex4(p + 1)) < 0) goto bad;
		p += 5;
		if (cp >= 0xd800 && cp <= 0xdbff) {
			int lo;
			if (end - p < 6 || p[0] != '\\' || p[1] != 'u' || (lo = hex4(p + 2)) < 0xdc00 || lo > 0xdfff) goto bad;
			cp = 0x10000 + ((cp - 0xd800) << 10) + (unsigned)(lo - 0xdc00);
			p += 6;
		} else if (cp >= 0xdc00 && cp <= 0xdfff) goto bad;
		if (!cp) goto bad;
		if (cp < 0x80) *d++ = (char)cp;
		else if (cp < 0x800) { *d++ = (char)(0xc0 | (cp >> 6)); *d++ = (char)(0x80 | (cp & 63)); }
		else if (cp < 0x10000) { *d++ = (char)(0xe0 | (cp >> 12)); *d++ = (char)(0x80 | ((cp >> 6) & 63)); *d++ = (char)(0x80 | (cp & 63)); }
		else { *d++ = (char)(0xf0 | (cp >> 18)); *d++ = (char)(0x80 | ((cp >> 12) & 63)); *d++ = (char)(0x80 | ((cp >> 6) & 63)); *d++ = (char)(0x80 | (cp & 63)); }
	}
	*d = 0;
	return out;
bad:
	free(out);
	return NULL;
}

static char *extract(const char *json, size_t len, unsigned duration_ms, bool *valid, bool *matched)
{
	jsmn_parser p;
	jsmntok_t *tok;
	int n, ntok, best = -1, fallback = -1;
	double best_diff = 0;
	bool best_sync = false;
	char *ret = NULL;

	jsmn_init(&p);
	ntok = jsmn_parse(&p, json, len, NULL, 0);
	if (ntok < 1 || ntok > 16384)
		return NULL;
	tok = malloc((size_t)ntok * sizeof(*tok));
	if (!tok)
		return NULL;
	jsmn_init(&p);
	n = jsmn_parse(&p, json, len, tok, (unsigned int)ntok);
	if (n < 1 || tok[0].type != JSMN_ARRAY)
		goto out;
	*valid = true;
	for (int i = 1; i < n;) {
		int end = tok[i].end, plain = -1, sync = -1;
		double seconds = -1;
		if (tok[i].type != JSMN_OBJECT) { *valid = false; goto out; }
		for (int j = i + 1; j + 1 < n && tok[j].start < end;) {
			jsmntok_t *k = &tok[j], *v = &tok[j + 1];
			int value_end = v->end;
			if (k->type != JSMN_STRING) { *valid = false; goto out; }
			if (v->type == JSMN_STRING && v->end > v->start) {
				if (k->end - k->start == 12 && !strncmp(json + k->start, "syncedLyrics", 12)) sync = j + 1;
				if (k->end - k->start == 11 && !strncmp(json + k->start, "plainLyrics", 11)) plain = j + 1;
			} else if (v->type == JSMN_PRIMITIVE && k->end - k->start == 8 && !strncmp(json + k->start, "duration", 8)) {
				char *tail;
				seconds = strtod(json + v->start, &tail);
				if (tail != json + v->end || !isfinite(seconds) || seconds <= 0) seconds = -1;
			}
			j += 2;
			while (j < n && tok[j].start < value_end) j++;
		}
		if (fallback < 0 && plain >= 0) fallback = plain;
		if (duration_ms && seconds > 0 && (sync >= 0 || plain >= 0)) {
			double diff = fabs(seconds * 1000.0 - duration_ms);
			bool synced = sync >= 0;
			if (diff <= 3000 && (best < 0 || (synced && !best_sync) || (synced == best_sync && diff < best_diff))) {
				best = synced ? sync : plain;
				best_sync = synced;
				best_diff = diff;
			}
		}
		i++;
		while (i < n && tok[i].start < end) i++;
	}
	*matched = best >= 0;
	ret = best >= 0 ? decode(json, &tok[best]) : fallback >= 0 ? decode(json, &tok[fallback]) : NULL;
out:
	free(tok);
	return ret;
}

static void save(const struct lyr_query *q, const char *text)
{
	char dirpath[2048], name[256], tmp[64];
	const char *dot, *slash;
	struct stat st;
	int dir = -1, fd = -1, err = 0;
	size_t len, off = 0;
	bool remounted = false;

	if (!q->path || !(slash = strrchr(q->path, '/')) || slash == q->path)
		return;
	if ((size_t)(slash - q->path) >= sizeof(dirpath))
		return;
	memcpy(dirpath, q->path, (size_t)(slash - q->path));
	dirpath[slash - q->path] = 0;
	if (q->image) {
		char base[240];
		size_t i;
		if (!q->title)
			return;
		for (i = 0; q->title[i] && i < sizeof(base) - 1; i++) {
			unsigned char c = (unsigned char)q->title[i];
			base[i] = c < ' ' || strchr("/\\:*?\"<>|", c) ? '_' : (char)c;
		}
		if (q->title[i] && ((unsigned char)q->title[i] & 0xc0) == 0x80) {
			while (i && (base[i - 1] & 0xc0) == 0x80)
				i--;
			if (i && (unsigned char)base[i - 1] >= 0xc0)
				i--;
		}
		base[i] = 0;
		if (!i || base[0] == '.' || snprintf(name, sizeof(name), "%s.lrc", base) >= (int)sizeof(name))
			return;
	} else {
		dot = strrchr(slash + 1, '.');
		if (!dot || dot == slash + 1 || snprintf(name, sizeof(name), "%.*s.lrc", (int)(dot - (slash + 1)), slash + 1) >= (int)sizeof(name))
			return;
	}
	dir = open(dirpath, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (dir < 0)
		return;
	if (!fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) || errno != ENOENT) {
		close(dir);
		return;
	}
	close(dir);
	dir = -1;

	errno = 0;
	remounted = card_writable();
	if (!remounted && errno)
		return;
	dir = open(dirpath, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (dir < 0)
		goto done;
	if (!fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) || errno != ENOENT)
		goto done;
	for (int i = 0; i < 100; i++) {
		snprintf(tmp, sizeof(tmp), ".sorane-lyr-%ld-%d.tmp", (long)getpid(), i);
		fd = openat(dir, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
		if (fd >= 0 || errno != EEXIST)
			break;
	}
	if (fd < 0)
		goto done;
	len = strlen(text);
	while (off < len) {
		ssize_t w = write(fd, text + off, len - off);
		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0) {
			err = w ? errno : EIO;
			break;
		}
		off += (size_t)w;
	}
	if (!err && fsync(fd))
		err = errno;
	if (close(fd) && !err)
		err = errno;
	fd = -1;
	if (!err) {
		if (!fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) || errno != ENOENT)
			err = EEXIST;
		else if (renameat(dir, tmp, dir, name))
			err = errno;
	}
	if (err)
		unlinkat(dir, tmp, 0);
done:
	if (fd >= 0)
		close(fd);
	if (dir >= 0)
		close(dir);
	card_restore(remounted);
}

static bool miss_has(const char *artist, const char *title, unsigned duration_ms)
{
	bool found = false;

	pthread_mutex_lock(&miss_mu);
	for (struct miss *m = misses; m; m = m->next) {
		if (m->duration_ms == duration_ms && !strcmp(m->artist, artist) && !strcmp(m->title, title)) {
			found = true;
			break;
		}
	}
	pthread_mutex_unlock(&miss_mu);
	return found;
}

static void miss_add(const char *artist, const char *title, unsigned duration_ms)
{
	struct miss *m;

	pthread_mutex_lock(&miss_mu);
	for (m = misses; m; m = m->next) {
		if (m->duration_ms == duration_ms && !strcmp(m->artist, artist) && !strcmp(m->title, title)) {
			pthread_mutex_unlock(&miss_mu);
			return;
		}
	}
	while (miss_count >= MAX_MISSES && misses) {
		struct miss **pp = &misses;
		while ((*pp)->next)
			pp = &(*pp)->next;
		struct miss *old = *pp;
		*pp = NULL;
		free(old->artist);
		free(old->title);
		free(old);
		miss_count--;
	}
	m = calloc(1, sizeof(*m));
	if (m) {
		m->artist = strdup(artist);
		m->title = strdup(title);
		m->duration_ms = duration_ms;
		if (m->artist && m->title) {
			m->next = misses;
			misses = m;
			miss_count++;
		} else {
			free(m->artist);
			free(m->title);
			free(m);
		}
	}
	pthread_mutex_unlock(&miss_mu);
}

bool lyrics_online(const struct lyr_query *q, struct lyr_found *out, unsigned serial)
{
	CURL *c;
	char *a, *t, *url = NULL, *text = NULL;
	struct response r = { 0 };
	struct xfer x = { serial };
	CURLcode rc;
	long status = 0;
	bool valid = false, matched = false, ok = false;
	if (!q->artist || !*q->artist || !q->title || !*q->title || is_cancelled(serial)) return false;
	if (miss_has(q->artist, q->title, q->duration_ms)) return false;
	c = curl_easy_init();
	if (!c) return false;
	a = curl_easy_escape(c, q->artist, 0);
	t = curl_easy_escape(c, q->title, 0);
	if (!a || !t || asprintf(&url, "https://lrclib.net/api/search?artist_name=%s&track_name=%s", a, t) < 0) {
		url = NULL;
		goto done;
	}
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_USERAGENT, "Sorane");
	curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 5L);
	curl_easy_setopt(c, CURLOPT_TIMEOUT, 12L);
	curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
	curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progress);
	curl_easy_setopt(c, CURLOPT_XFERINFODATA, &x);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, &r);
	rc = curl_easy_perform(c);
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
	if (rc != CURLE_OK || status != 200 || !r.data || is_cancelled(serial)) goto done;
	text = extract(r.data, r.len, q->duration_ms, &valid, &matched);
	if (text && *text && lrc_parse(text, &out->l)) {
		if (!matched) out->l.synced = false;
		snprintf(out->src, sizeof(out->src), "lrclib.net");
		snprintf(out->cs, sizeof(out->cs), "UTF-8");
		if (matched && !is_cancelled(serial)) save(q, text);
		ok = true;
	} else if (valid && (!text || !*text)) {
		miss_add(q->artist, q->title, q->duration_ms);
	}
done:
	free(text); free(r.data); free(url); curl_free(a); curl_free(t); curl_easy_cleanup(c);
	return ok;
}
