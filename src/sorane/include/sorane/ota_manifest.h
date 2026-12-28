/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Strict, fail-closed OTA manifest parser, canonical signing payload builder,
 * and release policy checker for Sorane Next (#75).
 *
 * Pure ISO C11: zero LVGL dependencies, zero dynamic allocation.
 * Matches src/ota/ota parse_manifest / MAX / release_line constraints while
 * adding mandatory Ed25519 signature metadata (keyid, sig) and monotonic
 * anti-rollback sequence numbers (seq).
 */
#ifndef SORANE_OTA_MANIFEST_H
#define SORANE_OTA_MANIFEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SOR_OTA_MAX_IMAGE_SIZE      100663296u /* 96 MiB, matches src/ota/ota & post-image.sh */
#define SOR_OTA_MANIFEST_MAX_BYTES  1024u      /* matches dd bs=1024 count=1 in src/ota/ota */
#define SOR_OTA_NAME_MAX            128u
#define SOR_OTA_SHA256_HEX_LEN      64u
#define SOR_OTA_BUILT_LEN           20u        /* YYYY-MM-DDTHH:MM:SSZ */
#define SOR_OTA_COMMIT_MAX          48u        /* 40 hex + "-dirty" + NUL */
#define SOR_OTA_VERSION_MAX         64u
#define SOR_OTA_KEYID_HEX_LEN       16u        /* first 8 bytes of SHA-256(raw_pubkey) */
#define SOR_OTA_SIG_HEX_LEN         128u       /* 64-byte raw Ed25519 signature */
#define SOR_OTA_SIG_BYTES           64u
#define SOR_OTA_PAYLOAD_DOMAIN      "sorane-ota-v1"

enum sor_ota_err {
	SOR_OTA_OK = 0,
	SOR_OTA_ERR_ARG = 1,
	SOR_OTA_ERR_TOO_LARGE = 2,
	SOR_OTA_ERR_SYNTAX = 3,
	SOR_OTA_ERR_UNKNOWN_KEY = 4,
	SOR_OTA_ERR_DUPLICATE_KEY = 5,
	SOR_OTA_ERR_MISSING_FIELD = 6,
	SOR_OTA_ERR_BAD_NAME = 7,
	SOR_OTA_ERR_BAD_SHA256 = 8,
	SOR_OTA_ERR_BAD_SIZE = 9,
	SOR_OTA_ERR_BAD_BUILT = 10,
	SOR_OTA_ERR_BAD_COMMIT = 11,
	SOR_OTA_ERR_BAD_VERSION = 12,
	SOR_OTA_ERR_BAD_SEQ = 13,
	SOR_OTA_ERR_BAD_KEYID = 14,
	SOR_OTA_ERR_BAD_SIG = 15,
	SOR_OTA_ERR_UNSIGNED = 16,
	SOR_OTA_ERR_UNKNOWN_KEYID = 17,
	SOR_OTA_ERR_DIRTY = 18,
	SOR_OTA_ERR_DOWNGRADE = 19,
	SOR_OTA_ERR_TRUNCATED = 20
};

struct sor_ota_manifest {
	char name[SOR_OTA_NAME_MAX];
	char sha256[SOR_OTA_SHA256_HEX_LEN + 1];
	uint32_t size;
	char built[SOR_OTA_BUILT_LEN + 1];
	char commit[SOR_OTA_COMMIT_MAX];
	bool dirty;
	char version[SOR_OTA_VERSION_MAX];
	bool has_seq;
	uint64_t seq;
	bool has_keyid;
	char keyid[SOR_OTA_KEYID_HEX_LEN + 1];
	bool has_sig;
	char sig[SOR_OTA_SIG_HEX_LEN + 1];
};

/* Returns a stable lowercase token for an enum sor_ota_err value. */
const char *sor_ota_err_name(enum sor_ota_err err);

/*
 * Strictly parses a single-line space-separated key=value OTA manifest (ota.txt).
 * Always zeroes *out before parsing so a failed parse never leaves valid data.
 * Rejects manifests > SOR_OTA_MANIFEST_MAX_BYTES, embedded NUL/CR/LF/control
 * bytes, extra lines, unknown keys, duplicate keys, missing required fields,
 * half-signed manifests (only one of keyid/sig present), and invalid values.
 */
enum sor_ota_err sor_ota_manifest_parse(const char *text, size_t len,
					struct sor_ota_manifest *out);

/*
 * Fail-closed release policy check applied after parsing (and paired with
 * cryptographic Ed25519 signature verification over sor_ota_canonical_payload).
 *
 * Rejects:
 *   - incomplete or unsigned manifests when require_signed is true
 *   - unknown keyids (or empty trust store) when require_signed is true
 *   - claimed keyids not in allowed_keyids when allowed_count > 0
 *   - -dirty builds when require_clean is true
 *   - downgrades:
 *       * m->has_seq && m->seq < installed_seq
 *       * !m->has_seq && installed_seq > 0 (blocks seq stripping)
 *       * !m->has_seq && installed_built non-empty && m->built < installed_built
 *   - malformed non-empty installed_built when !m->has_seq
 */
enum sor_ota_err sor_ota_manifest_check_policy(
	const struct sor_ota_manifest *m,
	uint64_t installed_seq,
	const char *installed_built,
	bool require_signed,
	bool require_clean,
	const char *const *allowed_keyids,
	size_t allowed_count);

/*
 * What an update must satisfy on top of a valid signature from a trusted key: signed, clean commit, a seq,
 * and a seq no lower than the installed one.
 */
enum sor_ota_err sor_ota_manifest_check_release(const struct sor_ota_manifest *m,
						uint64_t installed_seq);

/*
 * Formats the deterministic Ed25519 signing payload for manifest *m (NO sig=):
 *
 *   sorane-ota-v1\n
 *   name=<name>\n
 *   sha256=<sha256>\n
 *   size=<size>\n
 *   built=<built>\n
 *   commit=<commit>\n
 *   version=<version-or-empty>\n
 *   seq=<seq-or-empty>\n
 *   keyid=<keyid>\n
 *
 * Uses snprintf semantics: returns required length excluding trailing NUL, or
 * -1 on error (NULL m, missing/invalid required fields or keyid, or
 * buf == NULL && cap > 0). Always NUL-terminates when buf != NULL && cap > 0.
 * Callers MUST verify (ret > 0 && (size_t)ret < cap) before verifying or
 * signing the output bytes.
 */
int sor_ota_canonical_payload(const struct sor_ota_manifest *m,
			      char *buf, size_t cap);

/*
 * Formats the /etc/discfw-release line matching src/ota/ota release_line():
 *   "discfw <built> <commit>[ <version>]"
 * Uses snprintf semantics; returns -1 on invalid args.
 */
int sor_ota_format_release_line(const struct sor_ota_manifest *m,
				char *buf, size_t cap);

/*
 * Decodes m->sig (128 lowercase hex chars) into 64 raw signature bytes.
 * Returns SOR_OTA_OK on success.
 */
enum sor_ota_err sor_ota_sig_decode(const struct sor_ota_manifest *m,
				    uint8_t out[SOR_OTA_SIG_BYTES]);

#ifdef __cplusplus
}
#endif

#endif /* SORANE_OTA_MANIFEST_H */
