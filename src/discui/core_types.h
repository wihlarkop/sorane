#pragma once
#include <stdbool.h>
#include <stdint.h>

enum ps { PS_UNKNOWN, PS_STOP, PS_PLAY, PS_PAUSE };

enum app_ev {
	EV_STATUS = 1 << 0,
	EV_SONG = 1 << 1,
	EV_QUEUE = 1 << 2,
	EV_PLAYLISTS = 1 << 3,
	EV_DB = 1 << 4,
	EV_OPTIONS = 1 << 5,
	EV_SYS = 1 << 6,
	EV_SETTINGS = 1 << 7,
	EV_BAT = 1 << 8,
	EV_SECOND = 1 << 9,
	EV_UPDATE = 1 << 10,
	EV_MOUNT = 1 << 11,
	EV_VOLUME = 1 << 12,
	EV_COVER = 1 << 13,
	EV_EQ = 1 << 14,
	EV_LYRICS = 1 << 15,
	EV_WEATHER = 1 << 16,
};

struct song {
	char uri[1024];
	char title[256], artist[256], album[256], albumartist[256], date[32], genre[128], track[16], disc[16];
	char name[128];
	unsigned duration_ms;
	int pos, id;
};

struct mpdstate {
	bool connected;
	enum ps state;
	unsigned elapsed_ms, total_ms;
	int64_t elapsed_at;
	int song_pos, song_id, queue_len;
	unsigned queue_version;
	bool repeat, random, single, consume;
	unsigned rate, bits, channels, kbps;
	bool updating;
	unsigned update_id;
	char error[128];
	struct song cur;
};

enum out { OUT_DAC, OUT_BT, OUT_USB };

struct sysstate {
	bool connected, wifi_connected;
	bool screen_on, dimmed, locked;
	int volume;
	enum out out;
	int jack;
	char usb_name[64];
	char bt_dev[64];
	char bt_name[64];
	char bt_codec[16];
	int bt_bat;
	bool usb, mode_always;
	int uac_rate;
	struct {
		char status[16], title[128], artist[128], album[128], name[64];
		int rate;
		bool visible;
	} rx;
	struct {
		char state[16], client[64], title[128], artist[128], album[128], name[64], ssid[64], ip[20];
		bool remote;
	} ap;
	struct {
		char state[16], name[64], peer[64], ssid[64], ip[20], out[8];
		int rate, bits;
	} rtp;
	struct {
		char state[16], label[96], err[16], phase[16], map[2048];
		long size;
		int pct, need, blocks, done, dur, left;
		bool notes;
	} ota;
	int sleep_left;
	int sleep_total;
	bool powered;
	char profile[16];
	int lowbat;
	bool shutting_down;
};

struct batstate {
	bool valid, skip;
	int cap, mv, ma, temp;
	char state[16], vbus[16], stage[16];
};

int64_t mono_ms(void);

typedef void (*fd_cb)(int fd, short revents, void *ctx);
void loop_watch(int fd, short events, fd_cb cb, void *ctx);
void loop_events(int fd, short events);
void loop_unwatch(int fd);
void loop_wake(void);
