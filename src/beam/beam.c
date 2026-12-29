/* SPDX-License-Identifier: GPL-3.0-or-later */
/* discbeam: find Google Cast speakers, and play the MPD queue on one while local playback stays paused.
 * Session logic ported from diskOS (ui/cast_session). A separate process: nothing exists while Beam is unused.
 *
 * discbeam scan                               prints dev lines, then end
 * discbeam play [--replace] ADDR PORT MODEL   commands on stdin (play, pause, toggle, vol+, vol-, stop),
 *                                             tab separated events on stdout, ending with end<TAB>code<TAB>message
 *
 * Speakers use self-signed certificates, so TLS is not verified (as diskOS): it hides nothing from an active
 * attacker on the LAN, who can pose as the speaker and fetch the song being beamed. The audio itself is served
 * over plain HTTP under a random path. */
#include "discover.h"
#include "format.h"
#include "http.h"
#include "messages.h"
#include "wire.h"

#include <arpa/inet.h>
#include <disc/conn.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <mpd/client.h>
#include <netinet/in.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define NS_HB "urn:x-cast:com.google.cast.tp.heartbeat"
#define NS_CON "urn:x-cast:com.google.cast.tp.connection"
#define NS_RECV "urn:x-cast:com.google.cast.receiver"
#define NS_MEDIA "urn:x-cast:com.google.cast.media"

#define SCAN_MS 5000
#define CONNECT_MS 6000
#define STEP_MS 10000
#define PING_MS 5000
#define DEAD_MS 12000
#define CLOSE_MS 1500
#define MPD_MS 500
#define SYNC_MS 5000
#define SKIP_MAX 20

enum { P_STATUS, P_LAUNCH, P_READY };

static SSL *ssl;
static int sock = -1;
static struct cw_rx rx;
static struct cw_msg msg;
static struct beam_http http;
static struct mpd_connection *mpd;
static volatile sig_atomic_t quit;

static struct {
	int phase, req, status_req, launch_req, load_req, poll_req;
	int replace, dead_ms;
	const char *model;
	cm_app app;
	int owned, msid;
	int loading, started, paused, buffering;
	double pos, dur, level;
	int muted, have_vol;
	int64_t pos_at, deadline, last_rx, next_ping, next_poll, next_mpd, next_sync;
	char url[96];
	int song_id, was_playing, skipped;
	unsigned mpd_mark;
} s;

struct track {
	char path[1400], title[256], artist[256], album[256];
	int id;
	unsigned dur_ms;
};

static int64_t now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	putchar('\n');
	fflush(stdout);
}

/* one line per event: no tabs or newlines inside a field */
static const char *field(const char *v, char *buf, size_t len)
{
	snprintf(buf, len, "%s", v);
	for (char *p = buf; *p; p++)
		if ((unsigned char)*p < 32)
			*p = ' ';
	return buf;
}

/* ---- scan ---- */

static int scan(void)
{
	static struct discovery d;
	const char *bin = getenv("DISCBEAM_BROWSE");
	int fd[2], st = 0;

	d.loopback = getenv("DISCBEAM_LOOPBACK") != NULL;
	if (pipe(fd)) {
		out("end\tfailed\tSearch failed");
		return 1;
	}
	pid_t pid = fork();
	if (!pid) {
		int nul = open("/dev/null", O_RDWR);
		dup2(nul, 0);
		dup2(nul, 2);
		dup2(fd[1], 1);
		close(fd[0]);
		close(fd[1]);
		execlp(bin ? bin : "avahi-browse", "avahi-browse", "-rpt", "_googlecast._tcp", (char *)NULL);
		_exit(127);
	}
	close(fd[1]);
	int64_t end = now_ms() + SCAN_MS;
	while (pid > 0 && now_ms() < end) {
		struct pollfd p[2] = { { fd[0], POLLIN, 0 }, { 0, POLLIN, 0 } };
		char b[512];
		if (poll(p, 2, (int)(end - now_ms())) <= 0)
			continue;
		if (p[1].revents && read(0, b, sizeof(b)) <= 0)
			break;
		if (p[0].revents) {
			ssize_t n = read(fd[0], b, sizeof(b));
			if (n <= 0)
				break;
			disc_feed(&d, b, (size_t)n);
		}
	}
	close(fd[0]);
	if (pid > 0) {
		if (!waitpid(pid, &st, WNOHANG)) {
			usleep(50000);
			if (!waitpid(pid, &st, WNOHANG)) {
				kill(pid, SIGKILL);
				waitpid(pid, &st, 0);
				st = 0;
			}
		}
	}
	for (size_t i = 0; i < d.n; i++)
		out("dev\t%s\t%s\t%s\t%u", d.r[i].name, d.r[i].model, d.r[i].addr, d.r[i].port);
	if (d.n)
		out("end\tfound\t");
	else if (pid < 0 || (WIFEXITED(st) && WEXITSTATUS(st)))
		out("end\tfailed\tSearch failed. Is Wi-Fi on?");
	else
		out("end\tnone\tNo speakers found");
	return 0;
}

/* ---- MPD ---- */

static int mpd_up(void)
{
	if (mpd && mpd_connection_get_error(mpd) == MPD_ERROR_SUCCESS)
		return 1;
	if (mpd && mpd_connection_clear_error(mpd))
		return 1;
	if (mpd)
		mpd_connection_free(mpd);
	mpd = mpd_connection_new(MPD_SOCK, 0, 3000);
	if (mpd && mpd_connection_get_error(mpd) == MPD_ERROR_SUCCESS)
		return 1;
	if (mpd)
		mpd_connection_free(mpd);
	mpd = NULL;
	return 0;
}

static void tag(char *dst, size_t len, const struct mpd_song *song, enum mpd_tag_type t)
{
	const char *v = mpd_song_get_tag(song, t, 0);

	field(v ? v : "", dst, len);
}

static int current_track(struct track *t)
{
	struct mpd_song *song;

	if (!mpd_up() || !(song = mpd_run_current_song(mpd)))
		return 0;
	const char *uri = mpd_song_get_uri(song), *slash = strrchr(uri, '/');
	const char *link = disc_run_path("sdfile");
	size_t n = strlen(link);

	if (!strncmp(uri, "file://", 7))
		uri += 7;
	if (uri[0] == '/' && !strncmp(uri, link, n) && uri[n] == '/')
		snprintf(t->path, sizeof(t->path), "%s%s", disc_music_root(), uri + n);
	else if (uri[0] == '/' || strstr(uri, "://"))
		snprintf(t->path, sizeof(t->path), "%s", uri);
	else
		snprintf(t->path, sizeof(t->path), "%s/%s", disc_music_root(), uri);
	tag(t->title, sizeof(t->title), song, MPD_TAG_TITLE);
	if (!t->title[0])
		field(slash ? slash + 1 : uri, t->title, sizeof(t->title));
	tag(t->artist, sizeof(t->artist), song, MPD_TAG_ARTIST);
	tag(t->album, sizeof(t->album), song, MPD_TAG_ALBUM);
	t->id = (int)mpd_song_get_id(song);
	t->dur_ms = mpd_song_get_duration_ms(song);
	mpd_song_free(song);
	return 1;
}

/* A CUE or embedded-cue track: the URI names a row inside a file. */
static int virtual_track(const char *path)
{
	char p[1400];
	struct stat st;

	snprintf(p, sizeof(p), "%s", path);
	for (char *slash; (slash = strrchr(p, '/'));) {
		*slash = 0;
		if (!stat(p, &st))
			return S_ISREG(st.st_mode);
	}
	return 0;
}

/* Opens the song if the speaker can play it, else says why. */
static int open_track(const struct track *t, const char **mime, const char **why)
{
	cast_format_info info;
	struct stat st;
	int fd, reason;

	if (t->path[0] != '/') {
		*why = "Streams can't be beamed";
		return -1;
	}
	if ((fd = open(t->path, O_RDONLY | O_CLOEXEC | O_NONBLOCK)) < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode)) {
		*why = virtual_track(t->path) ? "CUE tracks can't be beamed" : "Can't read this song";
		if (fd >= 0)
			close(fd);
		return -1;
	}
	cast_format_classify_fd(fd, 0, 0, &info);
	if (cast_format_profile(s.model, &info, &reason) != CF_V_OK) {
		*why = reason == CF_R_RATE_TOO_HIGH ? "Speakers can't play above 96 kHz" :
		       reason == CF_R_RECEIVER	    ? "This speaker can't play hi-res FLAC" :
						      "The speaker can't play this format";
		close(fd);
		return -1;
	}
	*mime = info.mime;
	return fd;
}

static void mpd_pause(int on)
{
	if (mpd_up())
		mpd_run_pause(mpd, on);
}

static double position(void)
{
	double p = s.pos;

	if (!s.paused && !s.buffering && s.started)
		p += (double)(now_ms() - s.pos_at) / 1000.0;
	if (s.dur > 0 && p > s.dur)
		p = s.dur;
	return p;
}

/* Keep the paused local player at the speaker's song and position. */
static void mpd_sync(unsigned ms)
{
	struct mpd_status *st;

	if (!mpd_up() || !(st = mpd_run_status(mpd)))
		return;
	if (mpd_status_get_song_id(st) == s.song_id && mpd_status_get_state(st) == MPD_STATE_PAUSE &&
	    mpd_run_seek_id_float(mpd, (unsigned)s.song_id, (float)ms / 1000))
		s.mpd_mark = ms;
	mpd_status_free(st);
}

/* ---- the connection to the speaker ---- */

static _Noreturn void finish(const char *code, const char *message);

static int wait_io(int want_write, int64_t deadline)
{
	struct pollfd p = { sock, (short)(want_write ? POLLOUT : POLLIN), 0 };
	int64_t left = deadline - now_ms();

	return left > 0 && !quit && poll(&p, 1, left > 100 ? 100 : (int)left) >= 0;
}

static int tls_write(const unsigned char *b, size_t n)
{
	int64_t deadline = now_ms() + CONNECT_MS;

	for (;;) {
		int r = SSL_write(ssl, b, (int)n);
		if (r > 0)
			return 1;
		int e = SSL_get_error(ssl, r);
		if ((e != SSL_ERROR_WANT_READ && e != SSL_ERROR_WANT_WRITE) || !wait_io(e == SSL_ERROR_WANT_WRITE, deadline))
			return 0;
	}
}

static int send_json(const char *dest, const char *ns, const char *json)
{
	static unsigned char frame[4 + CW_MAX_FRAME];
	size_t n = cw_encode(frame, sizeof(frame), "sender-0", dest, ns, json);

	return n && tls_write(frame, n);
}

static int send_cmd(const char *dest, cm_command c)
{
	static char json[CM_JSON];

	return cm_encode(json, sizeof(json), &c) && send_json(dest, cm_namespace(&c), json);
}

static void send_or_lose(const char *dest, cm_command c)
{
	if (!send_cmd(dest, c))
		finish("lost", "Lost the speaker");
}

static int dial(const char *addr, int port)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port) };
	int64_t deadline = now_ms() + CONNECT_MS;
	int e = 0;
	socklen_t len = sizeof(e);
	SSL_CTX *ctx;

	if (inet_pton(AF_INET, addr, &a.sin_addr) != 1 || (sock = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0)) < 0)
		return 0;
	if (connect(sock, (struct sockaddr *)&a, sizeof(a)) && errno != EINPROGRESS)
		return 0;
	struct pollfd p = { sock, POLLOUT, 0 };
	while (!quit && now_ms() < deadline && !poll(&p, 1, 100))
		;
	if (!p.revents || getsockopt(sock, SOL_SOCKET, SO_ERROR, &e, &len) || e)
		return 0;
	if (!(ctx = SSL_CTX_new(TLS_client_method())) || !SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION))
		return 0;
	SSL_CTX_set_verify(ctx, SSL_VERIFY_NONE, NULL);
	ssl = SSL_new(ctx);
	SSL_CTX_free(ctx);
	if (!ssl || !SSL_set_fd(ssl, sock))
		return 0;
	for (;;) {
		int r = SSL_connect(ssl);
		if (r == 1)
			return 1;
		e = SSL_get_error(ssl, r);
		if ((e != SSL_ERROR_WANT_READ && e != SSL_ERROR_WANT_WRITE) || !wait_io(e == SSL_ERROR_WANT_WRITE, deadline))
			return 0;
	}
}

/* ---- the session ---- */

static void cleanup_active(void)
{
	unlink(disc_run_path("beam.active"));
}

/* Stops what is ours on the speaker, leaves local playback paused at the right place, reports, exits. */
static _Noreturn void finish(const char *code, const char *message)
{
	static int done;
	static char json[CM_JSON];

	if (done)
		_exit(0);
	done = 1;
	unsigned at = !strcmp(code, "finished") ? 0 : (unsigned)(position() * 1000);
	int gone = !strcmp(code, "lost") || !strcmp(code, "taken");

	quit = 0;
	if (ssl && s.owned && !gone) {
		if (s.msid)
			send_cmd(s.app.transport_id, (cm_command){ .kind = CM_STOP, .request_id = ++s.req, .media_session_id = s.msid });
		if (cm_encode_stop(json, sizeof(json), ++s.req, s.app.session_id))
			send_json("receiver-0", NS_RECV, json);
		send_cmd("receiver-0", (cm_command){ .kind = CM_CLOSE });
		/* closing with unread input would reset the connection and could lose the STOP */
		SSL_shutdown(ssl);
		shutdown(sock, SHUT_WR);
		int64_t deadline = now_ms() + CLOSE_MS;
		char skip[512];
		while (wait_io(0, deadline)) {
			ssize_t n = recv(sock, skip, sizeof(skip), 0);
			if (!n || (n < 0 && errno != EAGAIN && errno != EINTR))
				break;
		}
	}
	bh_stop(&http);
	if (s.started)
		mpd_sync(at);
	else if (s.was_playing)
		mpd_pause(0);
	cleanup_active();
	out("end\t%s\t%s", code, message);
	exit(0);
}

/* LOAD the current song at start_ms; 0 = it can't be beamed, *why says why. Local playback is paused by then. */
static int load(const struct track *t, unsigned start_ms, const char **why)
{
	const char *mime;
	int fd = open_track(t, &mime, why);

	if (fd < 0)
		return 0;
	if (bh_serve(&http, fd, mime, s.url, sizeof(s.url)))
		finish("failed", "Couldn't serve the song");
	mpd_pause(1);
	s.song_id = t->id;
	s.mpd_mark = start_ms;
	s.msid = 0;
	s.loading = 1;
	s.pos = start_ms / 1000.0;
	s.pos_at = now_ms();
	s.dur = t->dur_ms / 1000.0;
	s.load_req = ++s.req;
	s.deadline = now_ms() + STEP_MS;
	out("song\t%s\t%s", t->title, t->artist);
	out("state\tloading");
	send_or_lose(s.app.transport_id, (cm_command){ .kind = CM_LOAD, .request_id = s.load_req, .time = start_ms / 1000.0,
						       .content_id = s.url, .content_type = mime, .stream_type = "BUFFERED",
						       .title = t->title, .artist = t->artist, .album = t->album });
	return 1;
}

/* Moves the paused local queue to the next song and loads it; skips what the speaker can't play. */
static void advance(void)
{
	for (s.skipped = 0; s.skipped < SKIP_MAX; s.skipped++) {
		struct mpd_status *st;
		struct track t;
		const char *why = "";

		if (!mpd_up() || !(st = mpd_run_status(mpd)))
			finish("failed", "Lost the music service");
		int next = mpd_status_get_next_song_pos(st), single = mpd_status_get_single(st), repeat = mpd_status_get_repeat(st);
		int consume = mpd_status_get_consume(st), prev = mpd_status_get_song_id(st);
		mpd_status_free(st);
		if (next < 0 || (single && !repeat))
			finish("finished", "Finished");
		if (!mpd_run_seek_pos(mpd, (unsigned)next, 0))
			finish("failed", "Couldn't move to the next song");
		mpd_pause(1);
		if (!current_track(&t))
			finish("finished", "Finished");
		if (consume && prev >= 0 && prev != t.id)
			mpd_run_delete_id(mpd, (unsigned)prev);
		if (load(&t, 0, &why))
			return;
		s.song_id = t.id;
		s.mpd_mark = 0;
		s.pos = 0;
		s.paused = 1;
		out("note\tSkipped %s: %s", t.title, why);
	}
	finish("unsupported", "The speaker can't play these songs");
}

static void set_state(void)
{
	out("state\t%s", s.buffering ? "buffering" : s.paused ? "paused" : "playing");
	out("time\t%d\t%d", (int)position(), (int)s.dur);
}

static void command(cm_kind kind, double at)
{
	if (!s.started || !s.msid)
		return;
	send_or_lose(s.app.transport_id,
		     (cm_command){ .kind = kind, .request_id = ++s.req, .media_session_id = s.msid, .time = at });
}

/* Follow what the user does with the local queue: another song, play/pause, a seek, stop. */
static void follow_mpd(void)
{
	struct mpd_status *st;

	if (!mpd_up() || !(st = mpd_run_status(mpd)))
		return;
	enum mpd_state state = mpd_status_get_state(st);
	int id = mpd_status_get_song_id(st);
	unsigned at = mpd_status_get_elapsed_ms(st);
	mpd_status_free(st);
	if (state == MPD_STATE_STOP || id < 0)
		finish("stopped", "Stopped");
	if (state == MPD_STATE_PLAY)
		mpd_pause(1);
	if (s.loading)
		return;
	if (id != s.song_id) {
		struct track t;
		const char *why = "";
		if (!current_track(&t))
			return;
		if (!load(&t, at, &why)) {
			s.song_id = t.id;
			s.pos = at / 1000.0;
			s.paused = 1;
			finish("unsupported", why);
		}
	} else if (state == MPD_STATE_PLAY) {
		command(s.paused ? CM_PLAY : CM_PAUSE, 0);
	} else if (llabs((long long)at - (long long)s.mpd_mark) > 1500) {
		s.mpd_mark = at;
		s.pos = at / 1000.0;
		s.pos_at = now_ms();
		command(CM_SEEK, at / 1000.0);
	}
}

static void take_media(const cm_media *m)
{
	if (m->present & CM_TIME) {
		s.pos = m->current_time;
		s.pos_at = now_ms();
	}
	if (!strcmp(m->player_state, "PLAYING")) {
		s.paused = s.buffering = 0;
	} else if (!strcmp(m->player_state, "PAUSED")) {
		s.paused = 1;
		s.buffering = 0;
	} else if (!strcmp(m->player_state, "BUFFERING")) {
		s.buffering = 1;
	}
}

static void media_message(void)
{
	static cm_status st;
	size_t n = strlen(msg.payload);
	int ok = 0;

	if (s.loading)
		ok = cm_parse(msg.payload, n, s.load_req, &st);
	if (!ok)
		ok = cm_parse(msg.payload, n, s.poll_req, &st);
	if (!ok)
		return;
	if (strcmp(st.type, "MEDIA_STATUS")) {
		if (s.loading && st.request_id == s.load_req)
			finish("failed", "The speaker couldn't play this song");
		return;
	}
	for (size_t i = 0; i < st.media_count; i++) {
		const cm_media *m = &st.media[i];
		int mine = *m->content_id && !strcmp(m->content_id, s.url);
		int idle = !strcmp(m->player_state, "IDLE");

		if (!(m->present & CM_MEDIA_ID))
			continue;
		if (s.loading) {
			if (!mine && !(st.request_id == s.load_req && !*m->content_id))
				continue;
			if (idle && *m->idle_reason)
				finish("failed", "The speaker couldn't play this song");
			s.msid = m->media_session_id;
			s.loading = 0;
			s.deadline = 0;
			s.started = 1;
			s.paused = 0;
			s.buffering = 1;
			take_media(m);
			s.paused = 0;
			command(CM_PLAY, 0);
			s.next_sync = now_ms() + SYNC_MS;
			set_state();
			continue;
		}
		if (!s.msid)
			continue;
		if (m->media_session_id != s.msid) {
			if (m->media_session_id > s.msid && *m->content_id && !mine)
				finish("taken", "Another app took over the speaker");
			continue;
		}
		if (*m->content_id && !mine)
			finish("taken", "Another app took over the speaker");
		if (idle) {
			if (!strcmp(m->idle_reason, "FINISHED")) {
				advance();
				return;
			}
			if (!strcmp(m->idle_reason, "ERROR"))
				finish("failed", "The speaker couldn't play this song");
			if (*m->idle_reason)
				finish("taken", "Stopped on the speaker");
			continue;
		}
		take_media(m);
		set_state();
	}
}

static void receiver_message(void)
{
	static cm_status st;
	int expect = s.phase == P_STATUS ? s.status_req : s.phase == P_LAUNCH ? s.launch_req : s.poll_req;
	size_t i;

	if (!cm_parse(msg.payload, strlen(msg.payload), expect, &st))
		return;
	if (s.phase == P_LAUNCH && !strcmp(st.type, "LAUNCH_ERROR") && st.request_id == s.launch_req)
		finish("failed", "The speaker refused to start");
	if (strcmp(st.type, "RECEIVER_STATUS"))
		return;
	if (st.volume.present & CM_LEVEL) {
		s.level = st.volume.level;
		if (st.volume.present & CM_MUTED)
			s.muted = st.volume.muted;
		s.have_vol = 1;
		out("vol\t%d", (int)lround(s.level * 100));
	}
	if (s.phase == P_STATUS && st.request_id == s.status_req) {
		for (i = 0; i < st.app_count && st.apps[i].idle; i++)
			; /* an idle screen (Backdrop) is not a running app */
		if (i < st.app_count && !s.replace) {
			char name[CM_ID], why[CM_ID + 32];
			field(*st.apps[i].display_name ? st.apps[i].display_name : "another app", name, sizeof(name));
			snprintf(why, sizeof(why), "The speaker is busy with %s", name);
			finish("busy", why);
		}
		s.phase = P_LAUNCH;
		s.launch_req = ++s.req;
		s.deadline = now_ms() + STEP_MS;
		send_or_lose("receiver-0", (cm_command){ .kind = CM_LAUNCH, .request_id = s.launch_req });
	} else if (s.phase == P_LAUNCH && st.request_id == s.launch_req) {
		for (i = 0; i < st.app_count; i++) {
			if (strcmp(st.apps[i].app_id, CM_APP) || !*st.apps[i].session_id || !*st.apps[i].transport_id)
				continue;
			struct track t;
			const char *why = "";
			s.app = st.apps[i];
			s.owned = 1;
			s.phase = P_READY;
			send_or_lose(s.app.transport_id, (cm_command){ .kind = CM_CONNECT, .sender_name = "Snowsky Disc" });
			struct mpd_status *ms = mpd_up() ? mpd_run_status(mpd) : NULL;
			unsigned at = ms ? mpd_status_get_elapsed_ms(ms) : 0;
			if (ms)
				mpd_status_free(ms);
			if (!current_track(&t))
				finish("failed", "Nothing to play");
			if (!load(&t, at, &why))
				finish("unsupported", why);
			return;
		}
	} else if (s.phase == P_READY && st.has_apps) {
		for (i = 0; i < st.app_count && !cm_identity(1, 1, &st.apps[i], NULL, &s.app, 0, NULL); i++)
			;
		if (i == st.app_count)
			finish("taken", "Another app took over the speaker");
	}
}

static void message(void)
{
	char type[CM_ID];
	int from_recv = !strcmp(msg.src, "receiver-0");
	int from_app = s.owned && !strcmp(msg.src, s.app.transport_id);

	if (strcmp(msg.dst, "sender-0") && strcmp(msg.dst, "*"))
		return;
	if (!strcmp(msg.ns, NS_MEDIA)) {
		if (from_app)
			media_message();
	} else if (!strcmp(msg.ns, NS_HB) || !strcmp(msg.ns, NS_CON)) {
		if (!(from_recv || from_app) || !cm_type(msg.payload, strlen(msg.payload), type, sizeof(type)))
			return;
		if (!strcmp(type, "PING"))
			send_or_lose(msg.src, (cm_command){ .kind = CM_PONG });
		else if (!strcmp(type, "CLOSE"))
			finish("lost", "The speaker closed the connection");
	} else if (!strcmp(msg.ns, NS_RECV) && from_recv) {
		receiver_message();
	}
}

static void receive(void)
{
	for (int batch = 0; batch < 16; batch++) {
		int r = SSL_read(ssl, rx.buf + rx.used, (int)(sizeof(rx.buf) - rx.used));
		if (r <= 0) {
			int e = SSL_get_error(ssl, r);
			if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE)
				return;
			finish("lost", "Lost the speaker");
		}
		rx.used += (size_t)r;
		s.last_rx = now_ms();
		int got;
		while ((got = cw_next(&rx, &msg)) == 1)
			message();
		if (got < 0)
			finish("failed", "The speaker sent bad data");
	}
}

static void user_line(const char *line)
{
	if (!strcmp(line, "stop"))
		finish("stopped", "Stopped");
	else if (!strcmp(line, "play") || (!strcmp(line, "toggle") && s.paused))
		command(CM_PLAY, 0);
	else if (!strcmp(line, "pause") || !strcmp(line, "toggle"))
		command(CM_PAUSE, 0);
	else if ((!strcmp(line, "vol+") || !strcmp(line, "vol-")) && s.have_vol && s.phase == P_READY) {
		double level = round((s.level + (line[3] == '+' ? 0.05 : -0.05)) * 100) / 100;
		s.level = level < 0 ? 0 : level > 1 ? 1 : level;
		send_or_lose("receiver-0", (cm_command){ .kind = CM_SET_VOLUME, .receiver = 1, .request_id = ++s.req,
							 .level = s.level, .muted = s.muted });
		out("vol\t%d", (int)lround(s.level * 100));
	}
}

static void user_input(void)
{
	static char line[64];
	static size_t used;
	char b[128];
	ssize_t n = read(0, b, sizeof(b));

	if (n <= 0)
		finish("stopped", "Stopped");
	for (ssize_t i = 0; i < n; i++) {
		if (b[i] == '\n') {
			line[used] = 0;
			used = 0;
			user_line(line);
		} else if (used < sizeof(line) - 1) {
			line[used++] = b[i];
		}
	}
}

static void timers(void)
{
	int64_t t = now_ms();

	if (t - s.last_rx >= s.dead_ms)
		finish("lost", "Lost the speaker");
	if (s.deadline && t >= s.deadline)
		finish("failed", "The speaker did not answer");
	if (t >= s.next_ping) {
		s.next_ping = t + (s.dead_ms < DEAD_MS ? s.dead_ms / 3 : PING_MS);
		send_or_lose("receiver-0", (cm_command){ .kind = CM_PING });
	}
	if (s.started && !s.loading && s.msid && t >= s.next_poll) {
		s.next_poll = t + 1000;
		s.poll_req = ++s.req;
		send_or_lose(s.app.transport_id, (cm_command){ .kind = CM_GET_STATUS, .request_id = s.poll_req });
	}
	if (s.started && t >= s.next_mpd) {
		s.next_mpd = t + MPD_MS;
		follow_mpd();
	}
	if (s.started && !s.loading && !s.paused && t >= s.next_sync) {
		s.next_sync = t + SYNC_MS;
		mpd_sync((unsigned)(position() * 1000));
	}
}

static void on_term(int sig)
{
	(void)sig;
	quit = 1;
}

static int play(const char *addr, int port, const char *model, int replace)
{
	struct track t;
	struct mpd_status *st;
	const char *mime, *why = "";
	struct sockaddr_in local;
	socklen_t len = sizeof(local);
	char ip[16];
	const char *dead = getenv("DISCBEAM_DEAD_MS");

	s.model = model;
	s.replace = replace;
	s.dead_ms = dead && atoi(dead) > 0 ? atoi(dead) : DEAD_MS;
	signal(SIGPIPE, SIG_IGN);
	signal(SIGTERM, on_term);
	signal(SIGINT, on_term);
	/* check the song before touching the network */
	if (!mpd_up() || !(st = mpd_run_status(mpd)))
		finish("failed", "The music service is not running");
	s.was_playing = mpd_status_get_state(st) == MPD_STATE_PLAY;
	mpd_status_free(st);
	int playing = s.was_playing;
	s.was_playing = 0; /* nothing to undo until a LOAD pauses it */
	if (!current_track(&t))
		finish("failed", "Nothing to play");
	int fd = open_track(&t, &mime, &why);
	if (fd < 0)
		finish("unsupported", why);
	close(fd);
	FILE *f = fopen(disc_run_path("beam.active"), "w");
	if (f) {
		fprintf(f, "%d\n", (int)getpid());
		fclose(f);
	}
	out("state\tconnecting");
	if (!dial(addr, port) || getsockname(sock, (struct sockaddr *)&local, &len) ||
	    !inet_ntop(AF_INET, &local.sin_addr, ip, sizeof(ip)) || bh_start(&http, ip)) {
		cleanup_active();
		finish(quit ? "stopped" : "failed", quit ? "Stopped" : "Couldn't reach the speaker");
	}
	s.was_playing = playing;
	s.phase = P_STATUS;
	s.status_req = ++s.req;
	s.last_rx = now_ms();
	s.deadline = now_ms() + STEP_MS;
	send_or_lose("receiver-0", (cm_command){ .kind = CM_CONNECT, .sender_name = "Snowsky Disc" });
	send_or_lose("receiver-0", (cm_command){ .kind = CM_GET_STATUS, .receiver = 1, .request_id = s.status_req });

	for (;;) {
		struct pollfd p[3 + BH_CLIENTS] = { { 0, POLLIN, 0 }, { sock, POLLIN, 0 } };
		int n = 2 + bh_pollfds(&http, p + 2);

		if (quit)
			finish("stopped", "Stopped");
		if (poll(p, (nfds_t)n, SSL_pending(ssl) ? 0 : 100) < 0 && errno != EINTR)
			finish("failed", "Internal error");
		if (p[0].revents)
			user_input();
		if (p[1].revents || SSL_pending(ssl))
			receive();
		bh_step(&http);
		timers();
	}
}

int main(int argc, char **argv)
{
	if (argc == 2 && !strcmp(argv[1], "scan"))
		return scan();
	int replace = argc > 2 && !strcmp(argv[2], "--replace");
	if (argc == 5 + replace && !strcmp(argv[1], "play"))
		return play(argv[2 + replace], atoi(argv[3 + replace]), argv[4 + replace], replace);
	fprintf(stderr, "usage: discbeam scan | play [--replace] ADDR PORT MODEL\n");
	return 2;
}
