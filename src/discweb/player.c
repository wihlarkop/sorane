/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "web.h"

#include <dirent.h>
#include <disc/conn.h>
#include <disc/eq.h>
#include <disc/kv.h>
#include <disc/paths.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SERVICE_MS 850
#define PAGE_MS 1700
#define MAX_OFFSET 65536
#define ART_CHUNK 8192
#define EQ_LIMIT 32
#define EQ_SCAN_LIMIT 512

struct mpd_connection *player_connect(void)
{
	struct mpd_connection *c = mpd_connection_new(MPD_SOCK, 0, SERVICE_MS);

	if (c && mpd_connection_get_error(c) != MPD_ERROR_SUCCESS) {
		mpd_connection_free(c);
		c = NULL;
	}
	return c;
}

static void mpd_failure(struct mpd_connection *c, struct response *r, bool changed)
{
	enum mpd_error err = mpd_connection_get_error(c);

	if (err == MPD_ERROR_SERVER)
		failure(r, 409, "Music service rejected the request");
	else if (err == MPD_ERROR_TIMEOUT || (changed && err != MPD_ERROR_SUCCESS))
		failure(r, 504, changed ? "Playback command outcome unknown" : "Music service timed out");
	else
		failure(r, 503, "Music service unavailable");
}

static bool no_extra_body(const struct request *q)
{
	return !q->length;
}

static void sys_change(const char *cmd, struct response *r)
{
	char reply[256];

	if (disc_request(DISCSYS_SOCK, cmd, reply, sizeof(reply), SERVICE_MS))
		failure(r, 503, "Player controls unavailable");
	else if (!strcmp(reply, "ok\n"))
		r->status = 204;
	else if (!strncmp(reply, "err ", 4))
		failure(r, 409, "Player rejected the change");
	else
		failure(r, 504, "Player command outcome unknown");
}

static const char *basename_of(const char *uri)
{
	const char *p = strrchr(uri, '/');
	return p ? p + 1 : uri;
}

static void song_json(struct json *j, const struct mpd_song *song, bool in_queue)
{
	const char *uri = mpd_song_get_uri(song);
	const char *title = mpd_song_get_tag(song, MPD_TAG_TITLE, 0);

	json_add(j, "{\"kind\":\"track\",\"uri\":");
	json_string(j, local_uri(uri) ? uri : "", URI_MAX - 1);
	json_add(j, ",\"title\":");
	json_string(j, title && *title ? title : basename_of(uri), 240);
	json_add(j, ",\"artist\":");
	json_string(j, mpd_song_get_tag(song, MPD_TAG_ARTIST, 0), 160);
	json_add(j, ",\"album\":");
	json_string(j, mpd_song_get_tag(song, MPD_TAG_ALBUM, 0), 160);
	if (in_queue)
		json_add(j, ",\"id\":%u", mpd_song_get_id(song));
	json_add(j, "}");
}

static void state(struct mpd_connection *c, struct response *r, unsigned revision, unsigned library_revision)
{
	struct mpd_status *s = NULL;
	struct mpd_song *song = NULL;
	struct json j = { 0 };
	char sys[2048];

	/* Fetch status and its song in one MPD command list. */
	if (!mpd_command_list_begin(c, true) || !mpd_send_status(c) || !mpd_send_current_song(c) ||
	    !mpd_command_list_end(c) || !(s = mpd_recv_status(c)) || !mpd_response_next(c))
		goto failed;
	song = mpd_recv_song(c);
	if (!mpd_response_finish(c))
		goto failed;
	bool have_volume = disc_request(DISCSYS_SOCK, "state\n", sys, sizeof(sys), SERVICE_MS) == 0 &&
			   sys[0] == '=' && strstr(sys, "\nok\n");
	long volume = have_volume ? kv_get_int(sys, "vol", -1) : -1;
	long max = have_volume ? kv_get_int(sys, "volmax", 100) : 100;
	const char *playback = mpd_status_get_state(s) == MPD_STATE_PLAY ? "playing" :
			       mpd_status_get_state(s) == MPD_STATE_PAUSE ? "paused" : "stopped";
	json_add(&j, "{\"revision\":%u,\"libraryRevision\":%u,\"playback\":\"%s\",\"elapsed\":%u,\"duration\":%u,"
		     "\"volume\":%ld,\"maxVolume\":%ld,\"shuffle\":%s,\"repeat\":%s,\"queueVersion\":%u,\"song\":",
		 revision, library_revision, playback, mpd_status_get_elapsed_ms(s), mpd_status_get_total_time(s),
		 volume, max, mpd_status_get_random(s) ? "true" : "false", mpd_status_get_repeat(s) ? "true" : "false",
		 mpd_status_get_queue_version(s));
	if (song)
		song_json(&j, song, true);
	else
		json_add(&j, "null");
	json_add(&j, "}");
	json_finish(&j, r);
	goto done;
failed:
	mpd_failure(c, r, false);
done:
	if (song)
		mpd_song_free(song);
	if (s)
		mpd_status_free(s);
}

static bool arg_uint(const struct request *q, const char *key, unsigned max, unsigned *out)
{
	char number[16];

	return query_value(q->query, key, number, sizeof(number)) && parse_uint(number, max, out);
}

static void song_page(struct mpd_connection *c, struct response *r, bool queue, unsigned offset)
{
	struct json j = { 0 };
	struct mpd_song *song;
	unsigned n = 0;
	uint64_t deadline = now_ms() + PAGE_MS;

	json_add(&j, "{\"items\":[");
	while ((song = mpd_recv_song(c))) {
		if (n < PAGE_SIZE) {
			json_add(&j, "%s", n ? "," : "");
			song_json(&j, song, queue);
		}
		mpd_song_free(song);
		if (++n > PAGE_SIZE || now_ms() >= deadline)
			break;
	}
	if ((n <= PAGE_SIZE && !mpd_response_finish(c)) || now_ms() >= deadline) {
		free(j.s);
		if (now_ms() >= deadline)
			failure(r, 504, "Page took too long to read");
		else
			mpd_failure(c, r, false);
		return;
	}
	json_add(&j, "],\"more\":%s}", n > PAGE_SIZE && offset < MAX_OFFSET ? "true" : "false");
	json_finish(&j, r);
}

static void folder_page(struct mpd_connection *c, struct response *r, const char *dir, unsigned offset)
{
	struct json j = { 0 };
	struct mpd_entity *e;
	unsigned seen = 0, shown = 0;
	uint64_t deadline = now_ms() + PAGE_MS;

	if (!mpd_send_list_meta(c, dir)) {
		mpd_failure(c, r, false);
		return;
	}
	json_add(&j, "{\"items\":[");
	while ((e = mpd_recv_entity(c))) {
		enum mpd_entity_type kind = mpd_entity_get_type(e);
		const struct mpd_song *song = kind == MPD_ENTITY_TYPE_SONG ? mpd_entity_get_song(e) : NULL;
		const char *uri = kind == MPD_ENTITY_TYPE_DIRECTORY ? mpd_directory_get_path(mpd_entity_get_directory(e)) :
				  song ? mpd_song_get_uri(song) : "";
		if (local_uri(uri) && seen++ >= offset) {
			if (shown < PAGE_SIZE) {
				json_add(&j, "%s", shown ? "," : "");
				if (song) {
					song_json(&j, song, false);
				} else {
					json_add(&j, "{\"kind\":\"folder\",\"uri\":");
					json_string(&j, uri, URI_MAX - 1);
					json_add(&j, ",\"title\":");
					json_string(&j, basename_of(uri), 240);
					json_add(&j, "}");
				}
			}
			shown++;
		}
		mpd_entity_free(e);
		if (shown > PAGE_SIZE || now_ms() >= deadline)
			break;
	}
	if ((shown <= PAGE_SIZE && !mpd_response_finish(c)) || now_ms() >= deadline) {
		free(j.s);
		if (now_ms() >= deadline)
			failure(r, 504, "Folder took too long to read");
		else
			mpd_failure(c, r, false);
		return;
	}
	json_add(&j, "],\"more\":%s}", shown > PAGE_SIZE && offset < MAX_OFFSET ? "true" : "false");
	json_finish(&j, r);
}

static void library(struct mpd_connection *c, const struct request *q, struct response *r, unsigned offset)
{
	char dir[URI_MAX], term[129];

	if (!query_value(q->query, "dir", dir, sizeof(dir)) || (*dir && !local_uri(dir)) ||
	    !query_value(q->query, "q", term, sizeof(term))) {
		failure(r, 400, "Invalid library request");
		return;
	}
	if (!*term) {
		folder_page(c, r, dir, offset);
		return;
	}
	/* libmpdclient quotes tag arguments. Never build a filter expression from browser input. */
	if (!mpd_search_db_songs(c, false) ||
	    !mpd_search_add_any_tag_constraint(c, MPD_OPERATOR_DEFAULT, term) ||
	    (*dir && !mpd_search_add_base_constraint(c, MPD_OPERATOR_DEFAULT, dir)) ||
	    !mpd_search_add_window(c, offset, offset + PAGE_SIZE + 1) || !mpd_search_commit(c)) {
		mpd_failure(c, r, false);
		return;
	}
	song_page(c, r, false, offset);
}

static bool art_bytes(struct mpd_connection *c, const char *uri, bool embedded, struct response *r)
{
	unsigned size = 0, offset = 0;
	unsigned char *data = NULL;
	uint64_t deadline = now_ms() + PAGE_MS;

	do {
		if (now_ms() >= deadline ||
		    !(embedded ? mpd_send_readpicture(c, uri, offset) : mpd_send_albumart(c, uri, offset)))
			goto failed;
		struct mpd_pair *pair = mpd_recv_pair_named(c, "size");
		unsigned reported;
		if (!pair)
			goto failed;
		bool valid = parse_uint(pair->value, COVER_MAX, &reported) && reported > 0;
		mpd_return_pair(c, pair);
		if (!valid || (size && size != reported))
			goto failed;
		if (!data) {
			size = reported;
			data = malloc(size);
			if (!data)
				goto failed;
		}
		pair = mpd_recv_pair_named(c, "binary");
		unsigned chunk;
		if (!pair)
			goto failed;
		valid = parse_uint(pair->value, ART_CHUNK, &chunk) && chunk > 0 && chunk <= size - offset;
		mpd_return_pair(c, pair);
		if (!valid || !mpd_recv_binary(c, data + offset, chunk) || !mpd_response_finish(c))
			goto failed;
		offset += chunk;
	} while (offset < size);

	if (size >= 3 && !memcmp(data, "\xff\xd8\xff", 3))
		r->type = "image/jpeg";
	else if (size >= 8 && !memcmp(data, "\x89PNG\r\n\x1a\n", 8))
		r->type = "image/png";
	else if (size >= 12 && !memcmp(data, "RIFF", 4) && !memcmp(data + 8, "WEBP", 4))
		r->type = "image/webp";
	else
		goto failed;
	r->status = 200;
	r->body = data;
	r->length = size;
	return true;
failed:
	free(data);
	return false;
}

static void artwork(struct mpd_connection *c, const struct request *q, struct response *r)
{
	unsigned id;
	char uri[URI_MAX], expected[URI_MAX];

	if (!arg_uint(q, "id", INT_MAX, &id) || !query_value(q->query, "uri", expected, sizeof(expected)) ||
	    !local_uri(expected)) {
		failure(r, 400, "Invalid track");
		return;
	}
	struct mpd_song *song = mpd_run_current_song(c);
	if (!song || mpd_song_get_id(song) != id || strcmp(mpd_song_get_uri(song), expected)) {
		if (song)
			mpd_song_free(song);
		failure(r, 404, "Track or cover unavailable");
		return;
	}
	snprintf(uri, sizeof(uri), "%s", mpd_song_get_uri(song));
	mpd_song_free(song);
	if (art_bytes(c, uri, false, r))
		return;
	/* An absent or rejected albumart reply can leave this connection unusable. */
	struct mpd_connection *embedded = player_connect();
	bool ok = embedded && art_bytes(embedded, uri, true, r);
	if (embedded)
		mpd_connection_free(embedded);
	if (!ok)
		failure(r, 404, "Cover unavailable");
}

static void eq_list(struct response *r)
{
	struct json j = { 0 };
	char reply[1024], output[32] = "", active[EQ_ID_MAX] = "";
	unsigned entries = 0;

	if (disc_request(DISCSYS_SOCK, "eq active\n", reply, sizeof(reply), SERVICE_MS) ||
	    strncmp(reply, "=eq ", 4) || !strstr(reply, "\nok\n")) {
		failure(r, 503, "Equalizer unavailable");
		return;
	}
	kv_get(reply, "output", output, sizeof(output));
	kv_get(reply, "id", active, sizeof(active));
	json_add(&j, "{\"output\":");
	json_string(&j, output, sizeof(output) - 1);
	json_add(&j, ",\"active\":");
	json_string(&j, active, sizeof(active) - 1);
	json_add(&j, ",\"presets\":[");
	DIR *dir = opendir(disc_data_path("eq"));
	if (dir) {
		struct dirent *e;
		for (unsigned scanned = 0; scanned < EQ_SCAN_LIMIT && entries < EQ_LIMIT && (e = readdir(dir)); scanned++) {
			char base[EQ_NAME_MAX], id[EQ_NAME_MAX + 4];
			size_t n = strlen(e->d_name);
			struct stat st;
			if (n <= 4 || n - 4 >= sizeof(base) || strcmp(e->d_name + n - 4, ".txt"))
				continue;
			memcpy(base, e->d_name, n - 4);
			base[n - 4] = 0;
			if (!eq_name_valid(base) || fstatat(dirfd(dir), e->d_name, &st, AT_SYMLINK_NOFOLLOW) ||
			    !S_ISREG(st.st_mode))
				continue;
			snprintf(id, sizeof(id), "my:%s", base);
			json_add(&j, "%s{\"id\":", entries++ ? "," : "");
			json_string(&j, id, sizeof(id) - 1);
			json_add(&j, ",\"name\":");
			json_string(&j, base, sizeof(base) - 1);
			json_add(&j, "}");
		}
		closedir(dir);
	}
	json_add(&j, "]}");
	json_finish(&j, r);
}

static void eq_select(const struct request *q, struct response *r)
{
	const char *id = q->length ? (const char *)q->body : "";
	struct kvbuf cmd;

	if (q->length && (memchr(id, 0, q->length) || strncmp(id, "my:", 3) || !eq_name_valid(id + 3))) {
		failure(r, 400, "Invalid equalizer preset");
		return;
	}
	kv_init(&cmd);
	kv_raw(&cmd, "eq select");
	kv_str(&cmd, "id", id);
	kv_end(&cmd);
	sys_change(cmd.s, r);
	kv_free(&cmd);
}

static bool play_pause(struct mpd_connection *c)
{
	struct mpd_status *s = mpd_run_status(c);

	if (!s)
		return false;
	enum mpd_state state = mpd_status_get_state(s);
	mpd_status_free(s);
	if (state == MPD_STATE_STOP)
		return mpd_run_play(c);
	return mpd_run_pause(c, state == MPD_STATE_PLAY);
}

static void action(struct mpd_connection *c, const struct request *q, struct response *r, const char *name)
{
	unsigned value, id;
	bool ok;

	if (!strcmp(name, "add")) {
		const char *uri = (const char *)q->body;
		if (!q->length || memchr(uri, 0, q->length) || !local_uri(uri))
			goto invalid;
		ok = mpd_run_add_id(c, uri) >= 0;
	} else if (!no_extra_body(q)) {
		goto invalid;
	} else if (!strcmp(name, "play-pause")) {
		ok = play_pause(c);
	} else if (!strcmp(name, "previous")) {
		ok = mpd_run_previous(c);
	} else if (!strcmp(name, "next")) {
		ok = mpd_run_next(c);
	} else if (!strcmp(name, "shuffle") || !strcmp(name, "repeat")) {
		if (!arg_uint(q, "value", 1, &value))
			goto invalid;
		ok = !strcmp(name, "shuffle") ? mpd_run_random(c, value != 0) : mpd_run_repeat(c, value != 0);
	} else if (!strcmp(name, "play-id") || !strcmp(name, "remove-id")) {
		if (!arg_uint(q, "id", INT_MAX, &id))
			goto invalid;
		ok = !strcmp(name, "play-id") ? mpd_run_play_id(c, id) : mpd_run_delete_id(c, id);
	} else if (!strcmp(name, "seek")) {
		if (!arg_uint(q, "id", INT_MAX, &id) || !arg_uint(q, "value", UINT_MAX, &value))
			goto invalid;
		struct mpd_status *s = mpd_run_status(c);
		if (!s) {
			mpd_failure(c, r, false);
			return;
		}
		bool current = mpd_status_get_song_id(s) == (int)id && value <= mpd_status_get_total_time(s);
		mpd_status_free(s);
		if (!current) {
			failure(r, 409, "Track or seek position changed");
			return;
		}
		ok = mpd_run_seek_id(c, id, value);
	} else {
		goto invalid;
	}

	if (ok)
		r->status = 204;
	else
		mpd_failure(c, r, true);
	return;
invalid:
	failure(r, 400, "Invalid playback action");
}

void player_request(const struct request *q, struct response *r, unsigned revision, unsigned library_revision)
{
	char name[24];
	unsigned offset = 0;

	if (!strcmp(q->path, "/api/eq")) {
		if (q->post)
			eq_select(q, r);
		else
			eq_list(r);
		return;
	}
	if (!strcmp(q->path, "/api/action")) {
		if (!query_value(q->query, "name", name, sizeof(name))) {
			failure(r, 400, "Missing playback action");
			return;
		}
		if (!strcmp(name, "volume")) {
			char cmd[32];
			unsigned value;
			if (q->length || !arg_uint(q, "value", 100, &value)) {
				failure(r, 400, "Invalid volume");
				return;
			}
			snprintf(cmd, sizeof(cmd), "vol remote %u\n", value);
			sys_change(cmd, r);
			return;
		}
	}
	bool queue = !strcmp(q->path, "/api/queue"), db = !strcmp(q->path, "/api/library");
	if ((queue || db) && !arg_uint(q, "offset", MAX_OFFSET, &offset)) {
		failure(r, 400, "Invalid page offset");
		return;
	}
	struct mpd_connection *c = player_connect();
	if (!c) {
		failure(r, 503, "Music service unavailable");
		return;
	}
	if (q->post)
		action(c, q, r, name);
	else if (queue) {
		if (mpd_send_list_queue_range_meta(c, offset, offset + PAGE_SIZE + 1))
			song_page(c, r, true, offset);
		else
			mpd_failure(c, r, false);
	} else if (db)
		library(c, q, r, offset);
	else if (!strcmp(q->path, "/api/art"))
		artwork(c, q, r);
	else
		state(c, r, revision, library_revision);
	mpd_connection_free(c);
}
