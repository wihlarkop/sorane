/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Public LVGL-free data types for libsorane.
 *
 * Pure C99/C11 header: must not include <lvgl.h> or <mpd/client.h>.
 * Fields mirror discfw ce6f658 (src/discui/app.h, mpdc.h) plus explicit
 * generation/revision counters and typed operation results.
 */
#ifndef SORANE_TYPES_H
#define SORANE_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Opaque operation identifier returned by asynchronous core commands.
 * 0 indicates the command could not be queued (see sor_can / invalid args).
 */
typedef uint32_t sor_op;

/*
 * Terminal outcome of a queued operation delivered via SOR_EV_RESULT.
 * Pending state is represented by the absence of SOR_EV_RESULT for that op.
 */
enum sor_status {
	SOR_DONE = 0,        /* confirmed by the owning service */
	SOR_PARTIAL = 1,     /* done < requested; inspect requested/done counts */
	SOR_REJECTED = 2,    /* service refused; nothing changed */
	SOR_FAILED = 3,      /* attempted and failed */
	SOR_UNAVAILABLE = 4, /* service not connected, or unavailable in this mode */
	SOR_UNKNOWN = 5,     /* sent, connection lost or timed out; do NOT retry blindly */
	SOR_CANCELLED = 6,   /* cancelled before completion */
	SOR_SUPERSEDED = 7   /* replaced by a newer coalesced command */
};

/*
 * Stable numeric error codes for UI localization and programmatic handling.
 * UI layers must map these codes to text and never parse English prose.
 * Never renumber existing values.
 */
enum sor_err_code {
	SOR_ERR_NONE = 0,
	SOR_ERR_INVALID_ARG = 1,
	SOR_ERR_NO_MEMORY = 2,
	SOR_ERR_NOT_CONNECTED = 3,
	SOR_ERR_UNSUPPORTED_MODE = 4,
	SOR_ERR_TIMEOUT = 5,
	SOR_ERR_CONNECTION_LOST = 6,
	SOR_ERR_REJECTED = 7,
	SOR_ERR_NOT_FOUND = 8,
	SOR_ERR_EXISTS = 9,
	SOR_ERR_QUEUE_FULL = 10,
	SOR_ERR_STALE_VERSION = 11,
	SOR_ERR_IO = 12,
	SOR_ERR_READ_ONLY = 13,
	SOR_ERR_BUSY = 14,
	SOR_ERR_EMPTY = 15,
	SOR_ERR_NOT_PERSISTED = 16,
	SOR_ERR_PARTIAL_ITEMS = 17,
	SOR_ERR_AUTH = 18,
	SOR_ERR_INTERNAL = 19,
	SOR_ERR_COUNT = 20
};

struct sor_result {
	sor_op op;
	enum sor_status status;
	int code;       /* enum sor_err_code value; int for ABI stability */
	int requested;
	int done;
	bool persisted; /* false: applied in memory but not known to be saved */
	char detail[128]; /* diagnostic context for logs only */
};

/* Playback state mirrored from enum ps in src/discui/app.h:10. */
enum sor_play_state {
	SOR_PS_UNKNOWN = 0,
	SOR_PS_STOP = 1,
	SOR_PS_PLAY = 2,
	SOR_PS_PAUSE = 3
};

/* Audio output route mirrored from enum out in src/discui/app.h:52. */
enum sor_out {
	SOR_OUT_DAC = 0,
	SOR_OUT_BT = 1,
	SOR_OUT_USB = 2
};

/* Current track metadata mirrored from struct song in src/discui/app.h:30-35. */
struct sor_song {
	char uri[1024];
	char title[256];
	char artist[256];
	char album[256];
	char albumartist[256];
	char date[32];
	char genre[128];
	char track[16];
	char disc[16];
	uint32_t duration_ms;
	int pos;
	int id;
};

/*
 * Copied snapshot of MPD/player state mirrored from struct mpdstate
 * (src/discui/app.h:37-50), extended with connection generation,
 * snapshot revision, numeric error code, and queue origin.
 */
struct sor_player {
	uint32_t generation; /* increments on each MPD reconnect */
	uint32_t revision;   /* increments on every snapshot change */
	bool connected;
	enum sor_play_state state;
	uint32_t elapsed_ms;
	uint32_t total_ms;
	int64_t elapsed_at_ms;
	int song_pos;
	int song_id;
	int queue_len;
	uint32_t queue_version;
	bool repeat;
	bool random;
	bool single;
	bool consume;
	uint32_t rate;
	uint32_t bits;
	uint32_t channels;
	uint32_t kbps;
	bool updating;
	uint32_t update_id;
	int err_code;          /* enum sor_err_code value */
	char error[128];       /* raw service error string for logs */
	char queue_origin[1100];
	struct sor_song cur;
};

/* Battery state mirrored from struct batstate in src/discui/app.h:94-98. */
struct sor_battery {
	bool valid;
	bool skip;
	int cap;
	int mv;
	int ma;
	int temp;
	char state[16];
	char vbus[16];
	char stage[16];
};

/*
 * Copied snapshot of discsys state mirrored from struct sysstate
 * (src/discui/app.h:54-92) plus embedded battery state.
 */
struct sor_system {
	uint32_t generation; /* increments on each discsys reconnect */
	uint32_t revision;   /* increments on every snapshot change */
	bool connected;
	bool screen_on;
	bool dimmed;
	bool locked;
	int volume;
	enum sor_out out;
	int jack;
	char usb_name[64];
	char bt_dev[64];
	char bt_name[64];
	char bt_codec[16];
	int bt_bat;
	bool usb;
	bool mode_always;
	int uac_rate;
	struct {
		char status[16];
		char title[128];
		char artist[128];
		char album[128];
		char name[64];
		int rate;
		bool visible;
	} rx;
	struct {
		char state[16];
		char client[64];
		char title[128];
		char artist[128];
		char album[128];
		char name[64];
		char ssid[64];
		char ip[20];
		bool remote;
	} ap;
	struct {
		char state[16];
		char name[64];
		char peer[64];
		char ssid[64];
		char ip[20];
		char out[8];
		int rate;
		int bits;
	} rtp;
	struct {
		char state[16];
		char label[96];
		char err[16];
		char phase[16];
		char map[2048];
		long size;
		int pct;
		int need;
		int blocks;
		int done;
		int dur;
		int left;
		bool notes;
	} ota;
	int sleep_left;
	bool powered;
	char profile[16];
	int lowbat;
	bool shutting_down;
	struct sor_battery bat;
};

/*
 * Runtime capabilities queried via sor_can().
 * When sor_can() returns false, *why receives an enum sor_err_code value.
 */
enum sor_cap {
	SOR_CAP_PLAYBACK = 0,
	SOR_CAP_QUEUE_EDIT = 1,
	SOR_CAP_PLAYLISTS = 2,
	SOR_CAP_LIBRARY_DB = 3,
	SOR_CAP_LIBRARY_DB_FILE = 4, /* direct mpd/database fast scan */
	SOR_CAP_VOLUME = 5,
	SOR_CAP_EQ = 6,
	SOR_CAP_BLUETOOTH = 7,
	SOR_CAP_WIFI = 8,
	SOR_CAP_AIRPLAY = 9,
	SOR_CAP_RTP = 10,
	SOR_CAP_USB_DAC = 11,
	SOR_CAP_OTA = 12,
	SOR_CAP_SETTINGS_WRITE = 13,
	SOR_CAP_STATE_PERSIST = 14,
	SOR_CAP_STICKERS = 15, /* unavailable while MPD lacks SQLite sticker_file */
	SOR_CAP_COUNT = 16
};

/* Insertion point for sor_enqueue(). */
enum sor_where {
	SOR_WHERE_END = 0,
	SOR_WHERE_NEXT = 1
};

enum sor_source_kind {
	SOR_SRC_URIS = 0,
	SOR_SRC_ALL_SONGS = 1,
	SOR_SRC_ALBUM = 2,
	SOR_SRC_ARTIST = 3,
	SOR_SRC_ALBUM_ARTIST = 4,
	SOR_SRC_GENRE = 5,
	SOR_SRC_FOLDER = 6,
	SOR_SRC_PLAYLIST = 7,
	SOR_SRC_QUEUE_POS = 8
};

struct sor_source {
	enum sor_source_kind kind;
	const char *value;         /* album/artist/genre/folder/playlist identifier */
	const char *qualifier;     /* optional album artist for SOR_SRC_ALBUM */
	const char *const *uris;   /* used when kind == SOR_SRC_URIS */
	int uri_count;
	bool recursive;            /* used when kind == SOR_SRC_FOLDER */
	int queue_pos;             /* used when kind == SOR_SRC_QUEUE_POS */
};

enum sor_query_kind {
	SOR_QUERY_QUEUE = 0,
	SOR_QUERY_PLAYLIST = 1,
	SOR_QUERY_PLAYLISTS = 2,
	SOR_QUERY_SONGS_ALL = 3,
	SOR_QUERY_SONGS_RECENT = 4,
	SOR_QUERY_SONGS_FILTER = 5,
	SOR_QUERY_ALBUMS = 6,
	SOR_QUERY_ARTISTS = 7,
	SOR_QUERY_ALBUM_ARTISTS = 8,
	SOR_QUERY_GENRES = 9,
	SOR_QUERY_FOLDER = 10
};

struct sor_query {
	enum sor_query_kind kind;
	const char *filter;  /* playlist name, MPD filter expr, or folder path */
	const char *sort;    /* optional sort criteria matching sort.c syntax */
	int limit;           /* 0 = no explicit cap */
	int window_hint;     /* 0 = core default page size (e.g. 100) */
	bool include_hidden;
};

enum sor_row_kind {
	SOR_ROW_SONG = 0,
	SOR_ROW_FOLDER = 1,
	SOR_ROW_PLAYLIST = 2,
	SOR_ROW_ALBUM = 3,
	SOR_ROW_GROUP_TAG = 4,
	SOR_ROW_HEADER = 5
};

/*
 * Row view borrowed from an immutable, reference-counted struct sor_list.
 * Strings remain valid until the caller releases the owning list.
 */
struct sor_row {
	enum sor_row_kind kind;
	const char *uri;
	const char *title;
	const char *artist;
	const char *album;
	const char *albumartist;
	uint32_t duration_ms;
	int64_t added;
	int id;
	int disc;
	int track;
	int year;
	bool is_cue;
};

struct sor_list;

enum sor_event_type {
	SOR_EV_NONE = 0,
	SOR_EV_PLAYER = 1,
	SOR_EV_SONG = 2,
	SOR_EV_QUEUE = 3,
	SOR_EV_PLAYLISTS = 4,
	SOR_EV_DB = 5,
	SOR_EV_OPTIONS = 6,
	SOR_EV_UPDATE = 7,
	SOR_EV_SYSTEM = 8,
	SOR_EV_BATTERY = 9,
	SOR_EV_VOLUME = 10,
	SOR_EV_SETTINGS = 11,
	SOR_EV_EQ = 12,
	SOR_EV_MOUNT = 13,
	SOR_EV_COVER = 14,
	SOR_EV_LYRICS = 15,
	SOR_EV_LIST_READY = 16,
	SOR_EV_RESULT = 17,
	SOR_EV_RECONNECTED = 18,
	SOR_EV_DISCONNECTED = 19
};

struct sor_event {
	enum sor_event_type type;
	uint32_t generation;
	uint32_t revision;
	sor_op op;                /* set for SOR_EV_RESULT / SOR_EV_LIST_READY */
	struct sor_result result; /* populated when type == SOR_EV_RESULT */
	struct sor_list *list;    /* populated when type == SOR_EV_LIST_READY; caller releases */
	int list_count;           /* total row count when type == SOR_EV_LIST_READY */
	char key[64];             /* optional setting key or service tag */
};

struct sor_config {
	const char *mpd_sock;         /* NULL = disc_run_path default */
	const char *discsys_sock;     /* NULL = disc_run_path default */
	const char *data_dir;         /* NULL = disc_data_dir default */
	const char *music_root;       /* NULL = disc_music_root default */
	bool read_only;               /* CLI default: true; never mutates state file */
	bool ui_role;                 /* true only for primary UI (sends "hello ui" / watchdog) */
	int cmd_timeout_ms;           /* 0 = default 3000 ms */
	int load_timeout_ms;          /* 0 = default 30000 ms (worker only; never UI thread) */
	int cover_mem_reserve_bytes;  /* 0 = default 12 MiB above HighAtomic */
	int cover_mem_budget_bytes;   /* 0 = default 16 MiB decode peak cap */
};

#ifdef __cplusplus
}
#endif

#endif /* SORANE_TYPES_H */
