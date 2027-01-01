/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Strict, fail-closed OTA manifest parser, canonical signing payload builder,
 * and release policy checker for Sorane Next (#75).
 *
 * Pure ISO C11: zero LVGL dependencies, zero dynamic allocation.
 */
#include <sorane/ota_manifest.h>

#include <limits.h>
#include <stdio.h>
#include <string.h>

/* Field presence bitmask */
enum {
	F_NAME    = 1u << 0,
	F_SHA256  = 1u << 1,
	F_SIZE    = 1u << 2,
	F_BUILT   = 1u << 3,
	F_COMMIT  = 1u << 4,
	F_VERSION = 1u << 5,
	F_SEQ     = 1u << 6,
	F_KEYID   = 1u << 7,
	F_SIG     = 1u << 8
};

#define F_REQUIRED (F_NAME | F_SHA256 | F_SIZE | F_BUILT | F_COMMIT)

static bool is_digit_ascii(unsigned char c)
{
	return c >= '0' && c <= '9';
}

static bool is_lower_hex(unsigned char c)
{
	return is_digit_ascii(c) || (c >= 'a' && c <= 'f');
}

static bool is_alpha_ascii(unsigned char c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static bool is_alnum_ascii(unsigned char c)
{
	return is_alpha_ascii(c) || is_digit_ascii(c);
}

static int hex_nibble_lower(unsigned char c)
{
	if (c >= '0' && c <= '9')
		return (int)(c - '0');
	if (c >= 'a' && c <= 'f')
		return (int)(c - 'a') + 10;
	return -1;
}

static bool all_lower_hex(const char *s, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (!is_lower_hex((unsigned char)s[i]))
			return false;
	}
	return true;
}

static bool valid_name(const char *s, size_t len)
{
	static const char prefix_discfw[] = "discfw-";
	static const char prefix_sorane[] = "sorane-";
	static const char suffix[] = ".squashfs";
	const size_t slen = sizeof(suffix) - 1u;
	size_t plen = 0;

	if (len == 0 || len >= SOR_OTA_NAME_MAX)
		return false;
	if (len > sizeof(prefix_discfw) - 1u &&
	    memcmp(s, prefix_discfw, sizeof(prefix_discfw) - 1u) == 0)
		plen = sizeof(prefix_discfw) - 1u;
	else if (len > sizeof(prefix_sorane) - 1u &&
		 memcmp(s, prefix_sorane, sizeof(prefix_sorane) - 1u) == 0)
		plen = sizeof(prefix_sorane) - 1u;
	else
		return false;
	if (len <= plen + slen)
		return false;
	if (memcmp(s + len - slen, suffix, slen) != 0)
		return false;
	/* Reject path separators, traversal sequences, and disallowed chars. */
	for (size_t i = 0; i < len; i++) {
		unsigned char c = (unsigned char)s[i];
		if (!(is_alnum_ascii(c) || c == '.' || c == '-'))
			return false;
		if (c == '.' && i + 1u < len && s[i + 1u] == '.')
			return false;
	}
	return true;
}

static bool parse_u32_size(const char *s, size_t len, uint32_t *out)
{
	uint64_t val = 0;

	/* Matches src/ota/ota: ^[0-9]{1,9}$, 1 <= size <= 100663296, no leading zero. */
	if (len == 0 || len > 9u || s[0] == '0')
		return false;
	for (size_t i = 0; i < len; i++) {
		if (!is_digit_ascii((unsigned char)s[i]))
			return false;
		val = val * 10u + (uint64_t)(s[i] - '0');
	}
	if (val == 0 || val > (uint64_t)SOR_OTA_MAX_IMAGE_SIZE)
		return false;
	*out = (uint32_t)val;
	return true;
}

static bool parse_u64_seq(const char *s, size_t len, uint64_t *out)
{
	uint64_t val = 0;

	if (len == 0 || len > 20u)
		return false;
	if (len > 1u && s[0] == '0')
		return false;
	for (size_t i = 0; i < len; i++) {
		uint64_t d;
		if (!is_digit_ascii((unsigned char)s[i]))
			return false;
		d = (uint64_t)(s[i] - '0');
		if (val > (UINT64_MAX - d) / 10u)
			return false;
		val = val * 10u + d;
	}
	*out = val;
	return true;
}

static unsigned parse_fixed_digits(const char *s, size_t count, bool *ok)
{
	unsigned val = 0;
	for (size_t i = 0; i < count; i++) {
		if (!is_digit_ascii((unsigned char)s[i])) {
			*ok = false;
			return 0;
		}
		val = val * 10u + (unsigned)(s[i] - '0');
	}
	return val;
}

static bool is_leap_year(unsigned year)
{
	return (year % 4u == 0u && year % 100u != 0u) || (year % 400u == 0u);
}

static unsigned days_in_month(unsigned year, unsigned month)
{
	static const unsigned days[12] = {
		31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u
	};
	if (month < 1u || month > 12u)
		return 0u;
	if (month == 2u && is_leap_year(year))
		return 29u;
	return days[month - 1u];
}

static bool valid_built_utc(const char *s, size_t len)
{
	bool ok = true;
	unsigned year, month, day, hour, minute, second;

	if (len != SOR_OTA_BUILT_LEN)
		return false;
	if (s[4] != '-' || s[7] != '-' || s[10] != 'T' ||
	    s[13] != ':' || s[16] != ':' || s[19] != 'Z')
		return false;

	year   = parse_fixed_digits(s + 0,  4u, &ok);
	month  = parse_fixed_digits(s + 5,  2u, &ok);
	day    = parse_fixed_digits(s + 8,  2u, &ok);
	hour   = parse_fixed_digits(s + 11, 2u, &ok);
	minute = parse_fixed_digits(s + 14, 2u, &ok);
	second = parse_fixed_digits(s + 17, 2u, &ok);
	if (!ok)
		return false;
	if (year < 1u || month < 1u || month > 12u)
		return false;
	if (day < 1u || day > days_in_month(year, month))
		return false;
	if (hour > 23u || minute > 59u || second > 59u)
		return false;
	return true;
}

static bool valid_commit(const char *s, size_t len, bool *dirty)
{
	static const char d[] = "-dirty";
	const size_t dlen = sizeof(d) - 1u;
	size_t hlen = len;
	bool is_dirty = false;

	if (len > dlen && memcmp(s + len - dlen, d, dlen) == 0) {
		hlen = len - dlen;
		is_dirty = true;
	}
	if (hlen < 7u || hlen > 40u)
		return false;
	if (!all_lower_hex(s, hlen))
		return false;
	*dirty = is_dirty;
	return true;
}

/*
 * Validates optional semver matching both src/ota/ota and src/common/release.c:
 *   ^v?[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?(\+[0-9A-Za-z.-]+)?$
 * Rejects empty pre-release / build identifiers and empty dot segments.
 */
static bool valid_ident_list(const char *s, size_t len)
{
	size_t seg = 0;
	if (len == 0)
		return false;
	for (size_t i = 0; i < len; i++) {
		unsigned char c = (unsigned char)s[i];
		if (c == '.') {
			if (seg == 0)
				return false;
			seg = 0;
		} else if (is_alnum_ascii(c) || c == '-') {
			seg++;
		} else {
			return false;
		}
	}
	return seg > 0;
}

static bool valid_version(const char *s, size_t len)
{
	size_t i = 0;

	if (len == 0)
		return true;
	if (len >= SOR_OTA_VERSION_MAX)
		return false;
	if (s[i] == 'v')
		i++;
	for (int part = 0; part < 3; part++) {
		size_t start = i;
		while (i < len && is_digit_ascii((unsigned char)s[i]))
			i++;
		if (i == start)
			return false;
		if (part < 2) {
			if (i >= len || s[i] != '.')
				return false;
			i++;
		}
	}
	if (i < len && s[i] == '-') {
		size_t start = ++i;
		while (i < len && s[i] != '+')
			i++;
		if (!valid_ident_list(s + start, i - start))
			return false;
	}
	if (i < len && s[i] == '+') {
		size_t start = ++i;
		if (!valid_ident_list(s + start, len - start))
			return false;
		i = len;
	}
	return i == len;
}

static bool ct_eq_fixed(const char *a, const char *b, size_t n)
{
	unsigned char diff = 0;
	for (size_t i = 0; i < n; i++)
		diff |= (unsigned char)(a[i] ^ b[i]);
	return diff == 0;
}

const char *sor_ota_err_name(enum sor_ota_err err)
{
	switch (err) {
	case SOR_OTA_OK:               return "ok";
	case SOR_OTA_ERR_ARG:          return "arg";
	case SOR_OTA_ERR_TOO_LARGE:    return "too_large";
	case SOR_OTA_ERR_SYNTAX:       return "syntax";
	case SOR_OTA_ERR_UNKNOWN_KEY:  return "unknown_key";
	case SOR_OTA_ERR_DUPLICATE_KEY:return "duplicate_key";
	case SOR_OTA_ERR_MISSING_FIELD:return "missing_field";
	case SOR_OTA_ERR_BAD_NAME:     return "bad_name";
	case SOR_OTA_ERR_BAD_SHA256:   return "bad_sha256";
	case SOR_OTA_ERR_BAD_SIZE:     return "bad_size";
	case SOR_OTA_ERR_BAD_BUILT:    return "bad_built";
	case SOR_OTA_ERR_BAD_COMMIT:   return "bad_commit";
	case SOR_OTA_ERR_BAD_VERSION:  return "bad_version";
	case SOR_OTA_ERR_BAD_SEQ:      return "bad_seq";
	case SOR_OTA_ERR_BAD_KEYID:    return "bad_keyid";
	case SOR_OTA_ERR_BAD_SIG:      return "bad_sig";
	case SOR_OTA_ERR_UNSIGNED:     return "unsigned";
	case SOR_OTA_ERR_UNKNOWN_KEYID:return "unknown_keyid";
	case SOR_OTA_ERR_DIRTY:        return "dirty";
	case SOR_OTA_ERR_DOWNGRADE:    return "downgrade";
	case SOR_OTA_ERR_TRUNCATED:    return "truncated";
	}
	return "unknown";
}

static enum sor_ota_err parse_kv(const char *key, size_t klen,
				 const char *val, size_t vlen,
				 unsigned *seen, struct sor_ota_manifest *m)
{
	unsigned bit = 0;

	if (klen == 4u && memcmp(key, "name", 4u) == 0) {
		bit = F_NAME;
		if (*seen & bit) return SOR_OTA_ERR_DUPLICATE_KEY;
		if (!valid_name(val, vlen)) return SOR_OTA_ERR_BAD_NAME;
		memcpy(m->name, val, vlen);
		m->name[vlen] = '\0';
	} else if (klen == 6u && memcmp(key, "sha256", 6u) == 0) {
		bit = F_SHA256;
		if (*seen & bit) return SOR_OTA_ERR_DUPLICATE_KEY;
		if (vlen != SOR_OTA_SHA256_HEX_LEN || !all_lower_hex(val, vlen))
			return SOR_OTA_ERR_BAD_SHA256;
		memcpy(m->sha256, val, vlen);
		m->sha256[vlen] = '\0';
	} else if (klen == 4u && memcmp(key, "size", 4u) == 0) {
		bit = F_SIZE;
		if (*seen & bit) return SOR_OTA_ERR_DUPLICATE_KEY;
		if (!parse_u32_size(val, vlen, &m->size))
			return SOR_OTA_ERR_BAD_SIZE;
	} else if (klen == 5u && memcmp(key, "built", 5u) == 0) {
		bit = F_BUILT;
		if (*seen & bit) return SOR_OTA_ERR_DUPLICATE_KEY;
		if (!valid_built_utc(val, vlen))
			return SOR_OTA_ERR_BAD_BUILT;
		memcpy(m->built, val, vlen);
		m->built[vlen] = '\0';
	} else if (klen == 6u && memcmp(key, "commit", 6u) == 0) {
		bit = F_COMMIT;
		if (*seen & bit) return SOR_OTA_ERR_DUPLICATE_KEY;
		if (!valid_commit(val, vlen, &m->dirty))
			return SOR_OTA_ERR_BAD_COMMIT;
		if (vlen >= SOR_OTA_COMMIT_MAX)
			return SOR_OTA_ERR_BAD_COMMIT;
		memcpy(m->commit, val, vlen);
		m->commit[vlen] = '\0';
	} else if (klen == 7u && memcmp(key, "version", 7u) == 0) {
		bit = F_VERSION;
		if (*seen & bit) return SOR_OTA_ERR_DUPLICATE_KEY;
		if (!valid_version(val, vlen))
			return SOR_OTA_ERR_BAD_VERSION;
		if (vlen > 0)
			memcpy(m->version, val, vlen);
		m->version[vlen] = '\0';
	} else if (klen == 3u && memcmp(key, "seq", 3u) == 0) {
		bit = F_SEQ;
		if (*seen & bit) return SOR_OTA_ERR_DUPLICATE_KEY;
		if (!parse_u64_seq(val, vlen, &m->seq))
			return SOR_OTA_ERR_BAD_SEQ;
		m->has_seq = true;
	} else if (klen == 5u && memcmp(key, "keyid", 5u) == 0) {
		bit = F_KEYID;
		if (*seen & bit) return SOR_OTA_ERR_DUPLICATE_KEY;
		if (vlen != SOR_OTA_KEYID_HEX_LEN || !all_lower_hex(val, vlen))
			return SOR_OTA_ERR_BAD_KEYID;
		memcpy(m->keyid, val, vlen);
		m->keyid[vlen] = '\0';
		m->has_keyid = true;
	} else if (klen == 3u && memcmp(key, "sig", 3u) == 0) {
		bit = F_SIG;
		if (*seen & bit) return SOR_OTA_ERR_DUPLICATE_KEY;
		if (vlen != SOR_OTA_SIG_HEX_LEN || !all_lower_hex(val, vlen))
			return SOR_OTA_ERR_BAD_SIG;
		memcpy(m->sig, val, vlen);
		m->sig[vlen] = '\0';
		m->has_sig = true;
	} else {
		return SOR_OTA_ERR_UNKNOWN_KEY;
	}

	*seen |= bit;
	return SOR_OTA_OK;
}

enum sor_ota_err sor_ota_manifest_parse(const char *text, size_t len,
					struct sor_ota_manifest *out)
{
	unsigned seen = 0;
	size_t pos = 0;
	size_t tokens = 0;
	enum sor_ota_err err = SOR_OTA_OK;

	if (!text || !out)
		return SOR_OTA_ERR_ARG;
	memset(out, 0, sizeof(*out));

	if (len > SOR_OTA_MANIFEST_MAX_BYTES)
		return SOR_OTA_ERR_TOO_LARGE;
	/* Strip a single optional trailing LF or CRLF. */
	if (len > 0 && text[len - 1u] == '\n') {
		len--;
		if (len > 0 && text[len - 1u] == '\r')
			len--;
	}
	if (len == 0)
		return SOR_OTA_ERR_SYNTAX;

	/* Reject embedded NUL, CR, LF, and non-printable ASCII. */
	for (size_t i = 0; i < len; i++) {
		unsigned char c = (unsigned char)text[i];
		if (c == '\t' || c == ' ')
			continue;
		if (c < 0x21u || c > 0x7eu)
			return SOR_OTA_ERR_SYNTAX;
	}

	while (pos < len) {
		size_t tok_start, tok_end, eq;
		while (pos < len && (text[pos] == ' ' || text[pos] == '\t'))
			pos++;
		if (pos >= len)
			break;
		tok_start = pos;
		while (pos < len && text[pos] != ' ' && text[pos] != '\t')
			pos++;
		tok_end = pos;

		eq = tok_start;
		while (eq < tok_end && text[eq] != '=')
			eq++;
		if (eq == tok_start || eq == tok_end) {
			err = SOR_OTA_ERR_SYNTAX;
			goto fail;
		}
		err = parse_kv(text + tok_start, eq - tok_start,
			       text + eq + 1u, tok_end - (eq + 1u),
			       &seen, out);
		if (err != SOR_OTA_OK)
			goto fail;
		tokens++;
	}

	if (tokens == 0) {
		err = SOR_OTA_ERR_SYNTAX;
		goto fail;
	}
	if ((seen & F_REQUIRED) != F_REQUIRED) {
		err = SOR_OTA_ERR_MISSING_FIELD;
		goto fail;
	}
	/* Half-signed manifests (only keyid or only sig) are always invalid. */
	if (out->has_keyid != out->has_sig) {
		err = SOR_OTA_ERR_UNSIGNED;
		goto fail;
	}
	return SOR_OTA_OK;

fail:
	memset(out, 0, sizeof(*out));
	return err;
}

enum sor_ota_err sor_ota_manifest_check_policy(
	const struct sor_ota_manifest *m,
	uint64_t installed_seq,
	const char *installed_built,
	bool require_signed,
	bool require_clean,
	const char *const *allowed_keyids,
	size_t allowed_count)
{
	bool dummy_dirty = false;

	if (!m)
		return SOR_OTA_ERR_ARG;

	/* Sanity-check required fields in case caller did not use parse(). */
	if (!valid_name(m->name, strlen(m->name)))
		return SOR_OTA_ERR_BAD_NAME;
	if (strlen(m->sha256) != SOR_OTA_SHA256_HEX_LEN ||
	    !all_lower_hex(m->sha256, SOR_OTA_SHA256_HEX_LEN))
		return SOR_OTA_ERR_BAD_SHA256;
	if (m->size == 0 || m->size > SOR_OTA_MAX_IMAGE_SIZE)
		return SOR_OTA_ERR_BAD_SIZE;
	if (!valid_built_utc(m->built, strlen(m->built)))
		return SOR_OTA_ERR_BAD_BUILT;
	if (!valid_commit(m->commit, strlen(m->commit), &dummy_dirty))
		return SOR_OTA_ERR_BAD_COMMIT;

	if (m->has_keyid != m->has_sig)
		return SOR_OTA_ERR_UNSIGNED;

	if (m->has_keyid &&
	    (strlen(m->keyid) != SOR_OTA_KEYID_HEX_LEN ||
	     !all_lower_hex(m->keyid, SOR_OTA_KEYID_HEX_LEN)))
		return SOR_OTA_ERR_BAD_KEYID;
	if (m->has_sig &&
	    (strlen(m->sig) != SOR_OTA_SIG_HEX_LEN ||
	     !all_lower_hex(m->sig, SOR_OTA_SIG_HEX_LEN)))
		return SOR_OTA_ERR_BAD_SIG;

	if (require_signed) {
		if (!m->has_sig || !m->has_keyid)
			return SOR_OTA_ERR_UNSIGNED;
		if (!allowed_keyids || allowed_count == 0)
			return SOR_OTA_ERR_UNKNOWN_KEYID;
	}

	if (m->has_keyid && allowed_keyids && allowed_count > 0) {
		bool trusted = false;
		for (size_t i = 0; i < allowed_count; i++) {
			const char *k = allowed_keyids[i];
			if (!k)
				continue;
			if (strlen(k) == SOR_OTA_KEYID_HEX_LEN &&
			    ct_eq_fixed(m->keyid, k, SOR_OTA_KEYID_HEX_LEN)) {
				trusted = true;
			}
		}
		if (!trusted)
			return SOR_OTA_ERR_UNKNOWN_KEYID;
	}

	if (require_clean && (m->dirty || dummy_dirty))
		return SOR_OTA_ERR_DIRTY;

	if (m->has_seq) {
		if (m->seq < installed_seq)
			return SOR_OTA_ERR_DOWNGRADE;
	} else {
		/* Block anti-rollback stripping once a sequenced build is installed. */
		if (installed_seq > 0)
			return SOR_OTA_ERR_DOWNGRADE;
		if (installed_built && installed_built[0] != '\0') {
			if (!valid_built_utc(installed_built, strlen(installed_built)))
				return SOR_OTA_ERR_BAD_BUILT;
			if (strcmp(m->built, installed_built) < 0)
				return SOR_OTA_ERR_DOWNGRADE;
		}
	}

	return SOR_OTA_OK;
}

enum sor_ota_err sor_ota_manifest_check_release(const struct sor_ota_manifest *m,
						uint64_t installed_seq)
{
	if (!m)
		return SOR_OTA_ERR_ARG;
	if (!m->has_sig || !m->has_keyid)
		return SOR_OTA_ERR_UNSIGNED;
	if (m->dirty)
		return SOR_OTA_ERR_DIRTY;
	if (!m->has_seq)
		return SOR_OTA_ERR_BAD_SEQ;
	if (m->seq < installed_seq)
		return SOR_OTA_ERR_DOWNGRADE;
	return SOR_OTA_OK;
}

int sor_ota_canonical_payload(const struct sor_ota_manifest *m,
			      char *buf, size_t cap)
{
	char seq_buf[24];
	bool dummy_dirty = false;
	int n;

	if (!m || (!buf && cap > 0))
		return -1;
	if (!valid_name(m->name, strlen(m->name)))
		return -1;
	if (strlen(m->sha256) != SOR_OTA_SHA256_HEX_LEN ||
	    !all_lower_hex(m->sha256, SOR_OTA_SHA256_HEX_LEN))
		return -1;
	if (m->size == 0 || m->size > SOR_OTA_MAX_IMAGE_SIZE)
		return -1;
	if (!valid_built_utc(m->built, strlen(m->built)))
		return -1;
	if (!valid_commit(m->commit, strlen(m->commit), &dummy_dirty))
		return -1;
	if (!valid_version(m->version, strlen(m->version)))
		return -1;
	if (!m->has_keyid ||
	    strlen(m->keyid) != SOR_OTA_KEYID_HEX_LEN ||
	    !all_lower_hex(m->keyid, SOR_OTA_KEYID_HEX_LEN))
		return -1;

	if (m->has_seq)
		snprintf(seq_buf, sizeof(seq_buf), "%llu", (unsigned long long)m->seq);
	else
		seq_buf[0] = '\0';

	n = snprintf(buf, cap,
		     "%s\n"
		     "name=%s\n"
		     "sha256=%s\n"
		     "size=%lu\n"
		     "built=%s\n"
		     "commit=%s\n"
		     "version=%s\n"
		     "seq=%s\n"
		     "keyid=%s\n",
		     SOR_OTA_PAYLOAD_DOMAIN,
		     m->name,
		     m->sha256,
		     (unsigned long)m->size,
		     m->built,
		     m->commit,
		     m->version,
		     seq_buf,
		     m->keyid);
	if (n < 0)
		return -1;
	if (buf && cap > 0 && (size_t)n >= cap)
		buf[cap - 1u] = '\0';
	return n;
}

int sor_ota_format_release_line(const struct sor_ota_manifest *m,
				char *buf, size_t cap)
{
	int n;

	if (!m || (!buf && cap > 0))
		return -1;
	if (m->built[0] == '\0' || m->commit[0] == '\0')
		return -1;
	if (m->version[0] != '\0')
		n = snprintf(buf, cap, "discfw %s %s %s", m->built, m->commit, m->version);
	else
		n = snprintf(buf, cap, "discfw %s %s", m->built, m->commit);
	if (n < 0)
		return -1;
	if (buf && cap > 0 && (size_t)n >= cap)
		buf[cap - 1u] = '\0';
	return n;
}

enum sor_ota_err sor_ota_sig_decode(const struct sor_ota_manifest *m,
				    uint8_t out[SOR_OTA_SIG_BYTES])
{
	if (!m || !out)
		return SOR_OTA_ERR_ARG;
	if (!m->has_sig)
		return SOR_OTA_ERR_UNSIGNED;
	if (strlen(m->sig) != SOR_OTA_SIG_HEX_LEN)
		return SOR_OTA_ERR_BAD_SIG;
	for (size_t i = 0; i < SOR_OTA_SIG_BYTES; i++) {
		int hi = hex_nibble_lower((unsigned char)m->sig[i * 2u]);
		int lo = hex_nibble_lower((unsigned char)m->sig[i * 2u + 1u]);
		if (hi < 0 || lo < 0)
			return SOR_OTA_ERR_BAD_SIG;
		out[i] = (uint8_t)((hi << 4) | lo);
	}
	return SOR_OTA_OK;
}
