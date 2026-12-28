/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Standalone unit tests for Sorane Next OTA manifest parser, canonical signing
 * payload builder, and release policy checks (#75).
 *
 * Pure ISO C11, zero LVGL / external dependencies.
 */
#include <sorane/ota_manifest.h>

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VALID_SHA   "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define VALID_KEYID "a1b2c3d4e5f60718"
#define OTHER_KEYID "0011223344556677"
#define VALID_SIG \
	"000102030405060708090a0b0c0d0e0f" \
	"101112131415161718191a1b1c1d1e1f" \
	"202122232425262728292a2b2c2d2e2f" \
	"303132333435363738393a3b3c3d3e3f"

static enum sor_ota_err parse_str(const char *s, struct sor_ota_manifest *m)
{
	return sor_ota_manifest_parse(s, strlen(s), m);
}

static void test_valid_signed_and_unsigned(void)
{
	static const char *const keys[] = { VALID_KEYID };
	struct sor_ota_manifest m;
	enum sor_ota_err err;
	uint8_t raw_sig[SOR_OTA_SIG_BYTES];

	const char *signed_line =
		"name=discfw-1.3.0.squashfs "
		"sha256=" VALID_SHA " "
		"size=24000000 "
		"built=2026-12-28T07:15:30Z "
		"commit=deadbeef1234 "
		"version=v1.3.0-rc.1+build.2 "
		"seq=42 "
		"keyid=" VALID_KEYID " "
		"sig=" VALID_SIG "\n";

	err = parse_str(signed_line, &m);
	assert(err == SOR_OTA_OK);
	assert(strcmp(m.name, "discfw-1.3.0.squashfs") == 0);
	assert(strcmp(m.sha256, VALID_SHA) == 0);
	assert(m.size == 24000000u);
	assert(strcmp(m.built, "2026-12-28T07:15:30Z") == 0);
	assert(strcmp(m.commit, "deadbeef1234") == 0);
	assert(!m.dirty);
	assert(strcmp(m.version, "v1.3.0-rc.1+build.2") == 0);
	assert(m.has_seq && m.seq == 42u);
	assert(m.has_keyid && strcmp(m.keyid, VALID_KEYID) == 0);
	assert(m.has_sig && strcmp(m.sig, VALID_SIG) == 0);

	err = sor_ota_manifest_check_policy(&m, 41u, "2026-12-20T00:00:00Z",
					    true, true, keys, 1u);
	assert(err == SOR_OTA_OK);
	/* Equal seq is allowed by policy. */
	err = sor_ota_manifest_check_policy(&m, 42u, "2026-12-20T00:00:00Z",
					    true, true, keys, 1u);
	assert(err == SOR_OTA_OK);

	/* Raw signature decode check (0x00..0x3f). */
	assert(sor_ota_sig_decode(&m, raw_sig) == SOR_OTA_OK);
	for (size_t i = 0; i < SOR_OTA_SIG_BYTES; i++)
		assert(raw_sig[i] == (uint8_t)i);

	/* Unsigned minimal manifest with CRLF. */
	const char *unsigned_line =
		"name=discfw-20261228-abc1234.squashfs "
		"sha256=" VALID_SHA " "
		"size=1 "
		"built=2024-02-29T23:59:59Z "
		"commit=abc1234\r\n";

	err = parse_str(unsigned_line, &m);
	assert(err == SOR_OTA_OK);
	assert(!m.has_seq && !m.has_keyid && !m.has_sig);
	assert(m.version[0] == '\0');
	assert(sor_ota_manifest_check_policy(&m, 0u, "2024-02-29T00:00:00Z",
					     false, true, NULL, 0u) == SOR_OTA_OK);
	/* Must fail when signatures are required. */
	assert(sor_ota_manifest_check_policy(&m, 0u, "",
					     true, true, keys, 1u) == SOR_OTA_ERR_UNSIGNED);
	/* Decode must fail when unsigned. */
	assert(sor_ota_sig_decode(&m, raw_sig) == SOR_OTA_ERR_UNSIGNED);
}

static void test_signature_and_keyid_policy(void)
{
	static const char *const keys[] = { VALID_KEYID };
	static const char *const other[] = { OTHER_KEYID };
	struct sor_ota_manifest m;

	/* Half-signed manifests must fail during parse. */
	assert(parse_str("name=discfw-1.0.0.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1"
			 " keyid=" VALID_KEYID, &m) == SOR_OTA_ERR_UNSIGNED);
	assert(parse_str("name=discfw-1.0.0.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1"
			 " sig=" VALID_SIG, &m) == SOR_OTA_ERR_UNSIGNED);
	/* Zeroed out after failure. */
	assert(m.name[0] == '\0' && m.size == 0);

	/* Uppercase hex rejected in sha256, keyid, sig. */
	assert(parse_str("name=discfw-1.0.0.squashfs sha256="
			 "0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef"
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1", &m)
	       == SOR_OTA_ERR_BAD_SHA256);
	assert(parse_str("name=discfw-1.0.0.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1"
			 " keyid=A1B2C3D4E5F60718 sig=" VALID_SIG, &m)
	       == SOR_OTA_ERR_BAD_KEYID);
	assert(parse_str("name=discfw-1.0.0.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1"
			 " keyid=" VALID_KEYID
			 " sig=AA" VALID_SIG, &m)
	       == SOR_OTA_ERR_BAD_SIG);
	assert(parse_str("name=discfw-1.0.0.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1"
			 " keyid=" VALID_KEYID
			 " sig="
			 "AA0102030405060708090a0b0c0d0e0f"
			 "101112131415161718191a1b1c1d1e1f"
			 "202122232425262728292a2b2c2d2e2f"
			 "303132333435363738393a3b3c3d3e3f", &m)
	       == SOR_OTA_ERR_BAD_SIG);

	/* Unknown keyid & empty trust store rejected fail-closed. */
	assert(parse_str("name=discfw-1.0.0.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1"
			 " keyid=" VALID_KEYID " sig=" VALID_SIG, &m) == SOR_OTA_OK);
	assert(sor_ota_manifest_check_policy(&m, 0u, "", true, true, other, 1u)
	       == SOR_OTA_ERR_UNKNOWN_KEYID);
	assert(sor_ota_manifest_check_policy(&m, 0u, "", true, true, NULL, 0u)
	       == SOR_OTA_ERR_UNKNOWN_KEYID);
	assert(sor_ota_manifest_check_policy(&m, 0u, "", true, true, keys, 0u)
	       == SOR_OTA_ERR_UNKNOWN_KEYID);
	/* Even when require_signed=false, unknown claimed keyid fails against non-empty trust store. */
	assert(sor_ota_manifest_check_policy(&m, 0u, "", false, true, other, 1u)
	       == SOR_OTA_ERR_UNKNOWN_KEYID);
}

static void test_dirty_and_downgrade(void)
{
	static const char *const keys[] = { VALID_KEYID };
	struct sor_ota_manifest m;

	/* Dirty commit rejected when require_clean=true. */
	assert(parse_str("name=discfw-1.0.0.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-06-01T12:00:00Z commit=abcdef1-dirty"
			 " seq=5 keyid=" VALID_KEYID " sig=" VALID_SIG, &m) == SOR_OTA_OK);
	assert(m.dirty);
	assert(sor_ota_manifest_check_policy(&m, 4u, "", true, true, keys, 1u)
	       == SOR_OTA_ERR_DIRTY);
	assert(sor_ota_manifest_check_policy(&m, 4u, "", true, false, keys, 1u)
	       == SOR_OTA_OK);

	/* Seq downgrade rejected. */
	assert(sor_ota_manifest_check_policy(&m, 6u, "", true, false, keys, 1u)
	       == SOR_OTA_ERR_DOWNGRADE);

	/* Stripping seq when installed_seq > 0 rejected. */
	assert(parse_str("name=discfw-1.0.0.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-06-01T12:00:00Z commit=abcdef1"
			 " keyid=" VALID_KEYID " sig=" VALID_SIG, &m) == SOR_OTA_OK);
	assert(sor_ota_manifest_check_policy(&m, 1u, "", true, true, keys, 1u)
	       == SOR_OTA_ERR_DOWNGRADE);

	/* Older built date rejected when seq absent. */
	assert(sor_ota_manifest_check_policy(&m, 0u, "2026-06-01T12:00:01Z",
					     true, true, keys, 1u)
	       == SOR_OTA_ERR_DOWNGRADE);
	assert(sor_ota_manifest_check_policy(&m, 0u, "2026-06-01T12:00:00Z",
					     true, true, keys, 1u)
	       == SOR_OTA_OK);
	/* Malformed installed_built fails closed. */
	assert(sor_ota_manifest_check_policy(&m, 0u, "not-a-date",
					     true, true, keys, 1u)
	       == SOR_OTA_ERR_BAD_BUILT);
}

static void test_bad_fields(void)
{
	struct sor_ota_manifest m;

	/* Path traversal and bad names. */
	const char *bad_names[] = {
		"discfw-../evil.squashfs",
		"discfw-a/b.squashfs",
		"discfw-a\\b.squashfs",
		"discfw-1..2.squashfs",
		"../discfw-1.squashfs",
		"other-1.0.0.squashfs",
		"discfw-.squashfs",
		"discfw-1.0.0.bin",
	};
	for (size_t i = 0; i < sizeof(bad_names) / sizeof(bad_names[0]); i++) {
		char line[512];
		snprintf(line, sizeof(line),
			 "name=%s sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1",
			 bad_names[i]);
		assert(parse_str(line, &m) == SOR_OTA_ERR_BAD_NAME);
	}

	/* Bad sizes including 0, oversized (> 96 MiB), leading zero, non-numeric. */
	const char *bad_sizes[] = { "0", "100663297", "9999999999", "-1", "01", "12a" };
	for (size_t i = 0; i < sizeof(bad_sizes) / sizeof(bad_sizes[0]); i++) {
		char line[512];
		snprintf(line, sizeof(line),
			 "name=discfw-1.squashfs sha256=" VALID_SHA
			 " size=%s built=2026-01-01T00:00:00Z commit=abcdef1",
			 bad_sizes[i]);
		assert(parse_str(line, &m) == SOR_OTA_ERR_BAD_SIZE);
	}
	/* Exact 96 MiB max passes. */
	assert(parse_str("name=discfw-1.squashfs sha256=" VALID_SHA
			 " size=100663296 built=2026-01-01T00:00:00Z commit=abcdef1",
			 &m) == SOR_OTA_OK);
	assert(m.size == SOR_OTA_MAX_IMAGE_SIZE);

	/* Invalid calendar dates and times. */
	const char *bad_dates[] = {
		"2026-02-29T00:00:00Z", /* non-leap */
		"1900-02-29T00:00:00Z", /* century non-leap */
		"2026-13-01T00:00:00Z",
		"2026-00-01T00:00:00Z",
		"2026-04-31T00:00:00Z",
		"2026-01-32T00:00:00Z",
		"2026-01-00T00:00:00Z",
		"2026-01-01T24:00:00Z",
		"2026-01-01T00:60:00Z",
		"2026-01-01T00:00:60Z",
		"2026-01-01 00:00:00Z",
		"2026-01-01T00:00:00+00:00",
	};
	for (size_t i = 0; i < sizeof(bad_dates) / sizeof(bad_dates[0]); i++) {
		char line[512];
		snprintf(line, sizeof(line),
			 "name=discfw-1.squashfs sha256=" VALID_SHA
			 " size=100 built=%s commit=abcdef1",
			 bad_dates[i]);
		assert(parse_str(line, &m) == SOR_OTA_ERR_BAD_BUILT);
	}
	/* Century leap year 2000-02-29 accepted. */
	assert(parse_str("name=discfw-1.squashfs sha256=" VALID_SHA
			 " size=100 built=2000-02-29T00:00:00Z commit=abcdef1",
			 &m) == SOR_OTA_OK);

	/* Bad commits, versions, seqs. */
	assert(parse_str("name=discfw-1.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abc123", &m)
	       == SOR_OTA_ERR_BAD_COMMIT);
	assert(parse_str("name=discfw-1.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=ABCDEF1", &m)
	       == SOR_OTA_ERR_BAD_COMMIT);
	assert(parse_str("name=discfw-1.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1"
			 " version=1.2.3-", &m) == SOR_OTA_ERR_BAD_VERSION);
	assert(parse_str("name=discfw-1.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1"
			 " version=1.2", &m) == SOR_OTA_ERR_BAD_VERSION);
	assert(parse_str("name=discfw-1.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1"
			 " seq=01", &m) == SOR_OTA_ERR_BAD_SEQ);
	assert(parse_str("name=discfw-1.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1"
			 " seq=999999999999999999999", &m) == SOR_OTA_ERR_BAD_SEQ);

	/* Duplicate key, unknown key, extra line, embedded NUL, oversized manifest. */
	assert(parse_str("name=discfw-1.squashfs name=discfw-2.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1", &m)
	       == SOR_OTA_ERR_DUPLICATE_KEY);
	assert(parse_str("name=discfw-1.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1 extra=1", &m)
	       == SOR_OTA_ERR_UNKNOWN_KEY);
	assert(parse_str("name=discfw-1.squashfs sha256=" VALID_SHA
			 " size=100 built=2026-01-01T00:00:00Z commit=abcdef1\nextra", &m)
	       == SOR_OTA_ERR_SYNTAX);
	{
		char with_nul[] =
			"name=discfw-1.squashfs\0sha256=" VALID_SHA
			" size=100 built=2026-01-01T00:00:00Z commit=abcdef1";
		assert(sor_ota_manifest_parse(with_nul, sizeof(with_nul) - 1u, &m)
		       == SOR_OTA_ERR_SYNTAX);
	}
	{
		char huge[SOR_OTA_MANIFEST_MAX_BYTES + 2u];
		memset(huge, 'a', sizeof(huge) - 1u);
		huge[sizeof(huge) - 1u] = '\0';
		assert(sor_ota_manifest_parse(huge, SOR_OTA_MANIFEST_MAX_BYTES + 1u, &m)
		       == SOR_OTA_ERR_TOO_LARGE);
	}
}

static void test_canonical_payload_and_truncation(void)
{
	struct sor_ota_manifest m;
	char buf[512];
	char small[24];
	int q, n;

	/* Reordered fields in ota.txt must produce identical canonical payload. */
	const char *line =
		"sig=" VALID_SIG " "
		"keyid=" VALID_KEYID " "
		"commit=deadbeef "
		"built=2026-12-28T07:00:00Z "
		"size=123456 "
		"sha256=" VALID_SHA " "
		"name=discfw-1.2.3.squashfs\n";

	const char *expected =
		"sorane-ota-v1\n"
		"name=discfw-1.2.3.squashfs\n"
		"sha256=" VALID_SHA "\n"
		"size=123456\n"
		"built=2026-12-28T07:00:00Z\n"
		"commit=deadbeef\n"
		"version=\n"
		"seq=\n"
		"keyid=" VALID_KEYID "\n";

	assert(parse_str(line, &m) == SOR_OTA_OK);
	assert(sor_ota_canonical_payload(&m, NULL, 10u) == -1);
	q = sor_ota_canonical_payload(&m, NULL, 0u);
	n = sor_ota_canonical_payload(&m, buf, sizeof(buf));
	assert(q == n);
	assert(n == (int)strlen(expected));
	assert(strcmp(buf, expected) == 0);
	assert(strstr(buf, "sig=") == NULL);

	/* Truncation safety: NUL-terminated and reports full required length. */
	memset(small, 'Z', sizeof(small));
	n = sor_ota_canonical_payload(&m, small, sizeof(small));
	assert(n == q);
	assert((size_t)n >= sizeof(small));
	assert(small[sizeof(small) - 1u] == '\0');
	assert(strncmp(small, "sorane-ota-v1\nname=disc", sizeof(small) - 1u) == 0);

	/* release_line helper matches src/ota/ota. */
	assert(sor_ota_format_release_line(&m, buf, sizeof(buf)) > 0);
	assert(strcmp(buf, "discfw 2026-12-28T07:00:00Z deadbeef") == 0);

	/* Unsigned manifest cannot produce a canonical signing payload. */
	m.has_keyid = false;
	assert(sor_ota_canonical_payload(&m, buf, sizeof(buf)) == -1);

	/* seq=0 explicitly preserved when has_seq is true. */
	assert(parse_str("name=discfw-1.2.3.squashfs sha256=" VALID_SHA
			 " size=123456 built=2026-12-28T07:00:00Z commit=deadbeef"
			 " version=1.2.3 seq=0 keyid=" VALID_KEYID " sig=" VALID_SIG,
			 &m) == SOR_OTA_OK);
	n = sor_ota_canonical_payload(&m, buf, sizeof(buf));
	assert(n > 0 && (size_t)n < sizeof(buf));
	assert(strstr(buf, "\nversion=1.2.3\nseq=0\nkeyid=" VALID_KEYID "\n") != NULL);
	assert(sor_ota_format_release_line(&m, buf, sizeof(buf)) > 0);
	assert(strcmp(buf, "discfw 2026-12-28T07:00:00Z deadbeef 1.2.3") == 0);

	/* Error names are non-empty and stable. */
	assert(strcmp(sor_ota_err_name(SOR_OTA_OK), "ok") == 0);
	assert(strcmp(sor_ota_err_name(SOR_OTA_ERR_DOWNGRADE), "downgrade") == 0);
	assert(strcmp(sor_ota_err_name((enum sor_ota_err)999), "unknown") == 0);
}

int main(void)
{
	test_valid_signed_and_unsigned();
	test_signature_and_keyid_policy();
	test_dirty_and_downgrade();
	test_bad_fields();
	test_canonical_payload_and_truncation();
	puts("test_ota_manifest: ok");
	return 0;
}
