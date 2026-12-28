/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * sorane-verify MANIFEST INSTALLED_SEQ: checks a signed ota.txt against the public keys in the root file system
 * and prints its fields. Exit 0 accepted, 3 older than the installed release, 1 anything else.
 * "sorane-verify dev" succeeds only in a build for the PC tests (SOR_VERIFY_DEV), which may take another key
 * folder from DISC_OTA_KEYS. Release builds have neither.
 */
#define _DEFAULT_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <openssl/evp.h>
#include <openssl/pem.h>

#include <sorane/ota_manifest.h>

#ifndef SOR_KEYS_DIR
#define SOR_KEYS_DIR "/usr/share/discfw/ota-keys"
#endif
#define KEY_FILE_MAX 4096

static int reject(enum sor_ota_err e)
{
	fprintf(stderr, "sorane-verify: %s\n", sor_ota_err_name(e));
	return e == SOR_OTA_ERR_DOWNGRADE ? 3 : 1;
}

static const char *keys_dir(void)
{
#ifdef SOR_VERIFY_DEV
	const char *d = getenv("DISC_OTA_KEYS");

	if (d && *d)
		return d;
#else
	/* Trust nothing that could have been written at run time. */
	if (access(SOR_KEYS_DIR, W_OK) == 0 || errno != EROFS)
		return NULL;
#endif
	return SOR_KEYS_DIR;
}

static EVP_PKEY *load_key(const char *keyid)
{
	const char *dir = keys_dir();
	unsigned char raw[32], hash[EVP_MAX_MD_SIZE];
	size_t len = sizeof(raw);
	char path[512], id[SOR_OTA_KEYID_HEX_LEN + 1];
	struct stat st;
	EVP_PKEY *key;
	FILE *f;
	int n;

	if (!dir)
		return NULL;
	n = snprintf(path, sizeof(path), "%s/%s.pub", dir, keyid);
	if (n < 0 || (size_t)n >= sizeof(path) || lstat(path, &st) || !S_ISREG(st.st_mode) || st.st_size > KEY_FILE_MAX)
		return NULL;
	f = fopen(path, "r");
	if (!f)
		return NULL;
	key = PEM_read_PUBKEY(f, NULL, NULL, NULL);
	fclose(f);
	if (!key)
		return NULL;
	if (EVP_PKEY_get_base_id(key) != EVP_PKEY_ED25519 || EVP_PKEY_get_raw_public_key(key, raw, &len) != 1 ||
	    len != sizeof(raw) || EVP_Digest(raw, len, hash, NULL, EVP_sha256(), NULL) != 1)
		goto bad;
	for (int i = 0; i < 8; i++)
		snprintf(id + 2 * i, 3, "%02x", hash[i]);
	if (strcmp(id, keyid))
		goto bad;
	return key;
bad:
	EVP_PKEY_free(key);
	return NULL;
}

static enum sor_ota_err check_signature(const struct sor_ota_manifest *m)
{
	unsigned char sig[SOR_OTA_SIG_BYTES];
	char payload[1024];
	EVP_MD_CTX *ctx;
	EVP_PKEY *key;
	int n, ok;

	if (!m->has_sig)
		return SOR_OTA_ERR_UNSIGNED;
	key = load_key(m->keyid);
	if (!key)
		return SOR_OTA_ERR_UNKNOWN_KEYID;
	n = sor_ota_canonical_payload(m, payload, sizeof(payload));
	ctx = EVP_MD_CTX_new();
	ok = n > 0 && (size_t)n < sizeof(payload) && ctx && sor_ota_sig_decode(m, sig) == SOR_OTA_OK &&
	     EVP_DigestVerifyInit(ctx, NULL, NULL, NULL, key) == 1 &&
	     EVP_DigestVerify(ctx, sig, sizeof(sig), (const unsigned char *)payload, (size_t)n) == 1;
	EVP_MD_CTX_free(ctx);
	EVP_PKEY_free(key);
	return ok ? SOR_OTA_OK : SOR_OTA_ERR_BAD_SIG;
}

static int installed(const char *s, uint64_t *out)
{
	char *end;

	if (!*s || strspn(s, "0123456789") != strlen(s))
		return 0;
	errno = 0;
	*out = strtoull(s, &end, 10);
	return !errno && !*end;
}

int main(int argc, char **argv)
{
	char text[SOR_OTA_MANIFEST_MAX_BYTES + 1];
	struct sor_ota_manifest m;
	enum sor_ota_err e;
	uint64_t seq;
	size_t len;
	FILE *f;

	if (argc == 2 && !strcmp(argv[1], "dev")) {
#ifdef SOR_VERIFY_DEV
		return 0;
#else
		return 1;
#endif
	}
	if (argc != 3 || !installed(argv[2], &seq))
		return reject(SOR_OTA_ERR_ARG);
	f = fopen(argv[1], "rb");
	if (!f)
		return reject(SOR_OTA_ERR_ARG);
	len = fread(text, 1, sizeof(text), f);
	if (ferror(f)) {
		fclose(f);
		return reject(SOR_OTA_ERR_ARG);
	}
	fclose(f);
	e = sor_ota_manifest_parse(text, len, &m);
	if (e == SOR_OTA_OK)
		e = check_signature(&m);
	if (e == SOR_OTA_OK)
		e = sor_ota_manifest_check_release(&m, seq);
	if (e != SOR_OTA_OK)
		return reject(e);
	printf("name=%s sha256=%s size=%lu built=%s commit=%s version=%s seq=%llu keyid=%s\n", m.name, m.sha256,
	       (unsigned long)m.size, m.built, m.commit, m.version, (unsigned long long)m.seq, m.keyid);
	return fflush(stdout) ? 1 : 0;
}
