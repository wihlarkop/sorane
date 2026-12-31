#include "radio.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct radio_list list;

static void urls(void)
{
	static const char *const allowed[] = {
		"https://station.example.org/live", "http://station.example.org:80/live",
		"http://station.example.org:8000/a%20b", "http://8.8.8.8:8080/live",
		"https://[2606:4700::1111]:8443/live", "https://radio.example.org:443/live",
	};
	static const char *const rejected[] = {
		"", "http://", "file:///etc/passwd", "ftp://station.example.org/live",
		"gopher://station.example.org/live", "rtsp://station.example.org/live",
		"http://localhost/live", "http://localhost./live", "http://host.LOCAL/live",
		"http://127.99.0.1/live", "http://0.1.2.3/live", "http://10.1.2.3/live",
		"http://169.254.1.2/live", "http://172.16.1.2/live", "http://172.31.1.2/live",
		"http://192.168.1.2/live", "http://100.64.1.2/live",
		"http://[::1]/live", "http://[::ffff:7f00:1]/live", "http://[fd00::1]/live",
		"http://[fe90::1]/live", "http://[fe80::1%25wlan0]/live", "http://[::]/live",
		"http://127.1/live", "http://0177.0.0.1/live", "http://2130706433/live",
		"http://0x7f.0x0.0x0.0x1/live", "http://%31%32%37.0.0.1/live",
		"http://station.example.org@localhost/live", "http://user:pass@station.example.org/",
		"http://station.example.org\\@localhost/", "http://station.example.org:/live",
		"http://station.example.org:0080/live", "http://station.example.org:6600/live",
		"http://station.example.org:65536/live", "http://[2606:4700::1111]junk/",
		" http://station.example.org/live", "http://station.example.org/live ",
		"http://station.example.org/\tlive", "http://station.example.org/%0a",
		"http://station.example.org/%", "http://station.example.org/%a",
		"http://station.example.org/live?token=example", "http://station.example.org/#fragment",
	};

	for (size_t i = 0; i < sizeof(allowed) / sizeof(allowed[0]); i++)
		assert(radio_url_valid(allowed[i]));
	for (size_t i = 0; i < sizeof(rejected) / sizeof(rejected[0]); i++)
		assert(!radio_url_valid(rejected[i]));
}

static void playlists(void)
{
	char m3u[] = "\xef\xbb\xbf#EXTM3U\r\n#EXTINF:-1, First\r\n#EXTGRP:Jazz\r\n"
		     "http://bad.local/live\r\nhttps://station.example.org/live\n"
		     "#EXTINF:-1,Duplicate\nhttps://station.example.org/live\n"
		     "#EXTINF:-1,Second\n#EXTGRP:News\nhttps://station.example.org/alt";
	char pls[] = "[playlist]\nTitle9=Nine\nFile6=https://station.example.org/six\n"
		     "Title6=Six\nFile9=https://station.example.org/nine\n"
		     "File129=https://station.example.org/ignored\n";
	char hls[] = "#EXTM3U\nhttps://station.example.org/live/hls\n#EXT-X-ENDLIST\n";
	char nul[] = "https://station.example.org/nul\0\n";

	radio_parse(&list, RADIO_M3U, m3u, sizeof(m3u) - 1, "Collection");
	assert(list.count == 2);
	assert(!strcmp(list.stations[0].name, "station.example.org"));
	assert(!strcmp(list.stations[0].category, "Collection"));
	assert(!strcmp(list.stations[1].name, "Second"));
	assert(!strcmp(list.stations[1].category, "News"));
	radio_parse(&list, RADIO_PLS, pls, sizeof(pls) - 1, "PLS");
	assert(list.count == 4);
	assert(!strcmp(list.stations[2].name, "Six"));
	assert(!strcmp(list.stations[3].name, "Nine"));
	radio_parse(&list, RADIO_M3U, hls, sizeof(hls) - 1, "HLS");
	radio_parse(&list, RADIO_M3U, nul, sizeof(nul) - 1, "NUL");
	assert(list.count == 4);
}

static void limits(void)
{
	static char buf[RADIO_MAX_BYTES + 2];
	size_t n = 0;

	list.count = 0;
	for (unsigned i = 0; i <= RADIO_MAX_STATIONS; i++)
		n += snprintf(buf + n, sizeof(buf) - n, "https://station.example.org/%u\n", i);
	memset(buf + n, '\n', sizeof(buf) - n);
	radio_parse(&list, RADIO_M3U, buf, RADIO_MAX_BYTES + 1, "Oversize");
	assert(!list.count);
	radio_parse(&list, RADIO_M3U, buf, RADIO_MAX_BYTES, "Maximum");
	assert(list.count == RADIO_MAX_STATIONS);
}

int main(void)
{
	urls();
	playlists();
	limits();
	return 0;
}
