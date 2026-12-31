#include "radio.h"

#include <arpa/inet.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static bool digit(unsigned char c)
{
	return c >= '0' && c <= '9';
}

static bool letter(unsigned char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int hex(unsigned char c)
{
	if (digit(c))
		return c - '0';
	c |= 32;
	return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static bool suffix(const char *host, const char *zone)
{
	size_t n = strlen(host), m = strlen(zone);

	return !strcasecmp(host, zone) ||
	       (n > m && host[n - m - 1] == '.' && !strcasecmp(host + n - m, zone));
}

static bool public_ipv4(const char *host, const struct in_addr *ip)
{
	uint32_t addr = ntohl(ip->s_addr);
	unsigned a = addr >> 24, b = (addr >> 16) & 255, c = (addr >> 8) & 255;
	char canonical[INET_ADDRSTRLEN];

	/* Insist that libcurl and the system resolver see the same decimal address. */
	if (!inet_ntop(AF_INET, ip, canonical, sizeof(canonical)) || strcmp(canonical, host))
		return false;
	return a > 0 && a < 224 && a != 10 && a != 127 &&
	       !(a == 100 && b >= 64 && b <= 127) &&
	       !(a == 169 && b == 254) && !(a == 172 && b >= 16 && b <= 31) &&
	       !(a == 192 && (b == 168 || (b == 0 && (c == 0 || c == 2)) ||
			      (b == 88 && c == 99))) &&
	       !(a == 198 && (b == 18 || b == 19 || (b == 51 && c == 100))) &&
	       !(a == 203 && b == 0 && c == 113);
}

static bool public_ipv6(const char *host)
{
	struct in6_addr ip;
	const unsigned char *b = ip.s6_addr;

	if (inet_pton(AF_INET6, host, &ip) != 1)
		return false;
	/* Only native global unicast. Exclude special-purpose and transition ranges. */
	return (b[0] & 0xe0) == 0x20 &&
	       !(b[0] == 0x20 && b[1] == 0x01 &&
		 (b[2] < 2 || (b[2] == 0x0d && b[3] == 0xb8))) &&
	       !(b[0] == 0x20 && b[1] == 0x02) &&
	       !(b[0] == 0x3f && b[1] == 0xff && b[2] < 0x10);
}

static bool public_dns(const char *host)
{
	static const char *const local_zones[] = {
		"localhost", "local", "localdomain", "lan", "internal", "home.arpa",
	};
	const char *label = host;

	if (!strchr(host, '.'))
		return false;
	for (size_t i = 0; i < sizeof(local_zones) / sizeof(local_zones[0]); i++)
		if (suffix(host, local_zones[i]))
			return false;
	for (const char *p = host; ; p++) {
		if (*p == '.' || !*p) {
			if (p == label || p - label > 63 || *label == '-' || p[-1] == '-')
				return false;
			if (!*p)
				return letter(*label); /* Reject shortened, octal, hex and integer IP forms. */
			label = p + 1;
		} else if (!letter(*p) && !digit(*p) && *p != '-') {
			return false;
		}
	}
}

static bool safe_port(const char *start, const char *end)
{
	unsigned port = 0;

	if (start == end || end - start > 4 || *start == '0')
		return false;
	for (; start < end; start++) {
		if (!digit(*start))
			return false;
		port = port * 10 + (*start - '0');
	}
	return port == 80 || port == 443 || port == 8000 || port == 8080 || port == 8443;
}

bool radio_url_valid(const char *url)
{
	char host[254];
	const char *authority, *end, *host_end, *port, *p;
	struct in_addr ip;
	bool ipv6;

	if (!url)
		return false;
	for (p = url; *p; p++) {
		unsigned char c = *p;
		if (p - url >= RADIO_URL_SIZE - 1 || c <= ' ' || c >= 127 ||
		    strchr("\\\"<>^`{|}#?", c))
			return false;
		if (c == '%') {
			int hi = hex(p[1]), lo = hi < 0 ? -1 : hex(p[2]);

			if (lo < 0 || hi * 16 + lo < 32 || hi * 16 + lo == 127)
				return false;
		}
	}
	if (!strncmp(url, "https://", 8))
		authority = url + 8;
	else if (!strncmp(url, "http://", 7))
		authority = url + 7;
	else
		return false;
	end = authority + strcspn(authority, "/?");
	if (end == authority)
		return false;

	ipv6 = *authority == '[';
	if (ipv6) {
		authority++;
		host_end = memchr(authority, ']', (size_t)(end - authority));
		if (!host_end)
			return false;
		port = host_end + 1;
	} else {
		host_end = memchr(authority, ':', (size_t)(end - authority));
		if (!host_end)
			host_end = end;
		port = host_end;
	}
	size_t len = (size_t)(host_end - authority);
	if (!len || len >= sizeof(host) || (port < end && (*port != ':' || !safe_port(port + 1, end))))
		return false;
	memcpy(host, authority, len);
	host[len] = 0;
	if (ipv6)
		return public_ipv6(host);
	if (inet_pton(AF_INET, host, &ip) == 1)
		return public_ipv4(host, &ip);
	return public_dns(host);
}

static char *trim(char *s)
{
	while (*s == ' ' || *s == '\t')
		s++;
	size_t len = strlen(s);
	while (len && (s[len - 1] == ' ' || s[len - 1] == '\t'))
		s[--len] = 0;
	return s;
}

static void copy_label(char *dst, size_t cap, const char *src)
{
	size_t n = 0;

	for (; *src && n < cap - 1; src++) {
		unsigned char c = *src;
		if (c >= ' ' && c != 127)
			dst[n++] = c;
	}
	/* Drop an incomplete UTF-8 character if the label hit the byte limit. */
	if (*src && ((unsigned char)*src & 0xc0) == 0x80) {
		while (n && ((unsigned char)dst[n - 1] & 0xc0) == 0x80)
			n--;
		if (n)
			n--;
	}
	dst[n] = 0;
}

static void add_station(struct radio_list *list, const char *url, const char *name, const char *category)
{
	struct radio_station *s;
	const char *host, *end;
	char label[254];

	if (list->count >= RADIO_MAX_STATIONS || !radio_url_valid(url))
		return;
	for (size_t i = 0; i < list->count; i++)
		if (!strcmp(list->stations[i].url, url))
			return;

	s = &list->stations[list->count++];
	strcpy(s->url, url);
	host = strstr(url, "://") + 3;
	end = host + strcspn(host, "/?");
	snprintf(label, sizeof(label), "%.*s", (int)(end - host), host);
	copy_label(s->name, sizeof(s->name), name ? name : "");
	if (!s->name[0])
		copy_label(s->name, sizeof(s->name), label);
	copy_label(s->category, sizeof(s->category), category);
}

static char *next_line(char **cursor)
{
	char *s = *cursor, *end;

	if (!s)
		return NULL;
	end = strpbrk(s, "\r\n");
	if (end) {
		char *next = end + 1;
		if (*end == '\r' && *next == '\n')
			next++;
		*end = 0;
		*cursor = next;
	} else {
		*cursor = NULL;
	}
	return s;
}

static bool is_hls(const char *buf)
{
	/* Examine every line before importing any entry from the file. */
	for (const char *p = buf; *p;) {
		while (*p == ' ' || *p == '\t')
			p++;
		if (!strncasecmp(p, "#EXT-X-", 7))
			return true;
		p += strcspn(p, "\r\n");
		p += strspn(p, "\r\n");
	}
	return false;
}

static void parse_m3u(struct radio_list *list, char *buf, const char *category)
{
	char *line, *name = NULL, *group = NULL;

	if (is_hls(buf))
		return;
	while (list->count < RADIO_MAX_STATIONS && (line = next_line(&buf))) {
		const char *directive = line + strspn(line, " \t");

		if (!*directive)
			continue;
		if (!strncasecmp(directive, "#EXTINF:", 8)) {
			name = strchr(directive + 8, ',');
			if (name)
				name = trim(name + 1);
		} else if (!strncasecmp(directive, "#EXTGRP:", 8)) {
			group = trim(line + (directive - line) + 8);
		} else if (*directive != '#') {
			add_station(list, line, name, group && *group ? group : category);
			name = group = NULL;
		}
	}
}

static void parse_pls(struct radio_list *list, char *buf, const char *category)
{
	const char *urls[RADIO_MAX_STATIONS] = { 0 }, *names[RADIO_MAX_STATIONS] = { 0 };
	char *line;

	while ((line = next_line(&buf)) && !*trim(line))
		;
	if (!line || strcasecmp(trim(line), "[playlist]"))
		return;
	while ((line = next_line(&buf))) {
		char *key = line + strspn(line, " \t"), *eq = strchr(key, '=');
		const char **values;
		unsigned index = 0;

		if (*key == '[')
			break;
		if (!eq)
			continue;
		*eq = 0;
		trim(key);
		if (!strncasecmp(key, "File", 4)) {
			values = urls;
			key += 4;
		} else if (!strncasecmp(key, "Title", 5)) {
			values = names;
			key += 5;
		} else {
			continue;
		}
		while (digit(*key) && index <= RADIO_MAX_STATIONS)
			index = index * 10 + (*key++ - '0');
		if (!*key && index && index <= RADIO_MAX_STATIONS)
			values[index - 1] = values == urls ? eq + 1 : trim(eq + 1);
	}
	for (size_t i = 0; i < RADIO_MAX_STATIONS && list->count < RADIO_MAX_STATIONS; i++)
		if (urls[i])
			add_station(list, urls[i], names[i], category);
}

void radio_parse(struct radio_list *list, enum radio_format format, char *buf,
		 size_t len, const char *category)
{
	if (!list || !buf || len > RADIO_MAX_BYTES || memchr(buf, 0, len) ||
	    list->count >= RADIO_MAX_STATIONS)
		return;
	buf[len] = 0;
	if (len >= 3 && !memcmp(buf, "\xef\xbb\xbf", 3))
		buf += 3;
	if (format == RADIO_M3U)
		parse_m3u(list, buf, category ? category : "");
	else if (format == RADIO_PLS)
		parse_pls(list, buf, category ? category : "");
}
