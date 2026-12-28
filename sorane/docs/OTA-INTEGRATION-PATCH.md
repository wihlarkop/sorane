# Sorane Next — `src/ota/ota` Ed25519 Integration Patch Blueprint (#75)

Status: **Blueprint only — OTA remains DISABLED in `configs/disc_defconfig` (`# BR2_PACKAGE_DISCFW_OTA is not set`) until offline Ed25519 release keys are generated, public keys are embedded in target images, and hardware negative tests pass.**

Companion specs:
- `sorane/docs/SIGNING-AND-OTA.md`
- `src/sorane/ota_manifest.c` / `src/sorane/include/sorane/ota_manifest.h`
- `tools/sorane-sign.py`
- `sorane/docs/FLASHER-SIGNING-PATCH.md`

> Note: `src/ota/ota` currently uses CRLF (`\r\n`) line endings. Normalize or preserve line endings intentionally when applying this patch.

---

## 1. Security Requirements Enforced by This Patch

1. **Disable `/run/ota.url` plain-HTTP override in release builds.**
   - Currently `src/ota/ota` lines 21–22 set `TEST=1` whenever `/run/ota.url` exists, which clears `--proto =https --proto-redir =https` in `get()` and bypasses TLS clock checks.
   - Replace with a build-time constant `RELEASE_BUILD=1` (overridable **only** in explicitly built dev/test images, never in release images). When `RELEASE_BUILD=1`, `/run/ota.url` is ignored and `--proto =https --proto-redir =https` is unconditional.
2. **Verify Ed25519 manifest signature BEFORE downloading the squashfs, mounting it, or arming `$B/try`.**
   - Validate manifest size (`<= 1024` bytes), single line, printable ASCII, exact allowlisted keys, no duplicate keys, lowercase hex (`sha256`, `keyid`, `sig`), valid UTC calendar date, size `1..=100663296`, clean commit (reject `-dirty`).
   - Reject missing `keyid`, missing `sig`, unknown/untrusted `keyid`, or invalid Ed25519 signature fail-closed.
   - Enforce monotonic anti-rollback against installed `seq` (and reject stripping `seq` when `installed_seq > 0`).
   - Read trusted public keys exclusively from read-only squashfs `/usr/share/discfw/ota-keys/<keyid>.pub` — **never** from writable `/usr/data`.
3. **Verify exact canonical payload byte-for-byte.**
   ```text
   sorane-ota-v1\n
   name=<name>\n
   sha256=<sha256>\n
   size=<size>\n
   built=<built>\n
   commit=<commit>\n
   version=<version-or-empty>\n
   seq=<seq-or-empty>\n
   keyid=<keyid>\n
   ```
4. **Verify image `size`, `sha256`, and `hsqs` magic BEFORE loop-mounting squashfs or touching `$B/try`.**
   - Persist `keyid` and `seq` in `$B/ota` so `cmd_finish()` retains provenance metadata.

---

## 2. Exact POSIX `sh` Patch Blueprint for `src/ota/ota`

```sh
# ── 1. Replace lines 6, 21-22, 47-49: release-build HTTPS enforcement ─────────
KEYS_DIR=${DISC_OTA_KEYS_DIR:-/usr/share/discfw/ota-keys}
VERIFIER=${DISC_OTA_VERIFIER:-/usr/libexec/discfw/sorane-verify}
# Release builds MUST set RELEASE_BUILD=1 (e.g. stamped by discfw-ota.mk).
# /run/ota.url plain-HTTP override is completely ignored when RELEASE_BUILD=1.
RELEASE_BUILD=1

TEST= ON_FAIL=
if [ "$RELEASE_BUILD" != 1 ] && [ -s "$R/ota.url" ]; then
	TEST=1
fi

get() {
	proto="--proto =https --proto-redir =https"
	if [ "$RELEASE_BUILD" != 1 ] && [ -n "$TEST" ]; then
		proto=
	fi
	CODE=$(nice -n 10 curl -4 -sSL $proto --max-redirs 5 --connect-timeout 15 --speed-limit 2048 --speed-time 30 ${3:+-C -} ${LIMIT:+--max-filesize $LIMIT} -w '%{http_code}' -o "$2" "$1" 2> $R/ota.curl)
	rc=$?
	echo "$CODE" > $R/ota.code
	[ $rc = 0 ] && case $CODE in 2??) return 0 ;; esac
	[ $rc = 0 ] && rc=22
	log "curl $1: exit $rc, HTTP $CODE, $(tail -n 1 $R/ota.curl 2>/dev/null)"
	return $rc
}

# ── 2. Installed anti-rollback metadata from read-only /etc/discfw-release ────
installed_built() {
	set -- $(head -n 1 "${DISC_RELEASE:-/etc/discfw-release}" 2>/dev/null)
	echo "$2"
}

installed_seq() {
	seq=$(sed -n 's/^seq \([0-9][0-9]*\)$/\1/p' "${DISC_RELEASE:-/etc/discfw-release}" 2>/dev/null | head -n 1)
	echo "${seq:-0}"
}

# ── 3. Strict manifest parser (replaces parse_manifest, lines 74-92) ──────────
# Note: Prefer delegating parsing + canonical payload + policy + Ed25519 verify
# directly to a tiny C helper `sorane-verify` compiled from src/sorane/ota_manifest.c
# + libcrypto (EVP_DigestVerifyInit/EVP_DigestVerify) or Monocypher. The POSIX sh
# logic below mirrors every check as defense-in-depth and serves as the exact
# fallback blueprint for an OpenSSL CLI wrapper.
parse_manifest() {
	NAME= SHA= SIZE= BUILT= COMMIT= VERSION= SEQ= KEYID= SIG=
	raw_size=$(size_of "$1")
	[ "${raw_size:-0}" -gt 0 ] && [ "$raw_size" -le 1024 ] || return 1

	# Must be a single line (reject embedded extra lines / CR / NUL).
	lines=$(wc -l < "$1" 2>/dev/null)
	[ "${lines:-99}" -le 1 ] || return 1
	! tr -d '\011\012\015\040-\176' < "$1" | grep -q . || return 1

	seen=
	for f in $(tr -d '\r' < "$1"); do
		case $f in
		*=*) k=${f%%=*}; v=${f#*=} ;;
		*) return 1 ;;
		esac
		case " $seen " in
		*" $k "*) return 1 ;; # reject duplicate keys
		esac
		seen="$seen $k"
		case $k in
		name) NAME=$v ;;
		sha256) SHA=$v ;;
		size) SIZE=$v ;;
		built) BUILT=$v ;;
		commit) COMMIT=$v ;;
		version) VERSION=$v ;;
		seq) SEQ=$v ;;
		keyid) KEYID=$v ;;
		sig) SIG=$v ;;
		*) return 1 ;; # reject unknown keys
		esac
	done

	# Required fields + mandatory signing fields (fail closed if unsigned).
	[ -n "$NAME" ] && [ -n "$SHA" ] && [ -n "$SIZE" ] && [ -n "$BUILT" ] && [ -n "$COMMIT" ] || return 1
	[ -n "$KEYID" ] && [ -n "$SIG" ] || return 1

	printf '%s\n' "$NAME" | grep -qE '^discfw-[0-9A-Za-z.-]+\.squashfs$' || return 1
	! printf '%s\n' "$NAME" | grep -q '\.\.' || return 1
	printf '%s\n' "$SHA" | grep -qE '^[0-9a-f]{64}$' || return 1
	printf '%s\n' "$SIZE" | grep -qE '^[1-9][0-9]{0,8}$' && [ "$SIZE" -le "$MAX" ] || return 1
	printf '%s\n' "$BUILT" | grep -qE '^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z$' || return 1
	printf '%s\n' "$COMMIT" | grep -qE '^[0-9a-f]{7,40}(-dirty)?$' || return 1
	[ -z "$VERSION" ] || printf '%s\n' "$VERSION" | grep -qE '^v?[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?(\+[0-9A-Za-z.-]+)?$' || return 1
	[ -z "$SEQ" ] || printf '%s\n' "$SEQ" | grep -qE '^(0|[1-9][0-9]{0,19})$' || return 1
	printf '%s\n' "$KEYID" | grep -qE '^[0-9a-f]{16}$' || return 1
	printf '%s\n' "$SIG" | grep -qE '^[0-9a-f]{128}$' || return 1

	# Release policy: reject -dirty builds.
	[ "$COMMIT" = "${COMMIT%-dirty}" ] || return 1
	return 0
}

# ── 4. Anti-rollback & Ed25519 signature verification ─────────────────────────
check_anti_rollback() {
	cur_seq=$(installed_seq)
	if [ -n "$SEQ" ]; then
		[ "$SEQ" -ge "$cur_seq" ] 2>/dev/null || return 1
	else
		# Block seq stripping once a sequenced build is installed.
		[ "$cur_seq" = 0 ] || return 1
		cur_built=$(installed_built)
		if [ -n "$cur_built" ]; then
			# ISO-8601 UTC YYYY-MM-DDTHH:MM:SSZ compares lexicographically.
			[ "$BUILT" \> "$cur_built" ] || [ "$BUILT" = "$cur_built" ] || return 1
		fi
	fi
	return 0
}

verify_signature() {
	man_file=$1
	pub="$KEYS_DIR/$KEYID.pub"
	# Trust store must live on read-only rootfs and contain regular PEM files.
	[ -f "$pub" ] && [ ! -L "$pub" ] || return 1
	[ -x "$VERIFIER" ] || return 1

	# Build exact canonical payload (matches ota_manifest.c & sorane-sign.py byte-for-byte).
	payload="$R/ota.payload.$$"
	sigbin="$R/ota.sig.$$"
	trap 'rm -f "$payload" "$sigbin"' RETURN 2>/dev/null || true

	printf 'sorane-ota-v1\nname=%s\nsha256=%s\nsize=%s\nbuilt=%s\ncommit=%s\nversion=%s\nseq=%s\nkeyid=%s\n' \
		"$NAME" "$SHA" "$SIZE" "$BUILT" "$COMMIT" "$VERSION" "$SEQ" "$KEYID" > "$payload" || {
		rm -f "$payload" "$sigbin"
		return 1
	}

	# Prefer direct C verifier (`sorane-verify`) accepting (manifest, pubkey, installed_seq, installed_built).
	# If using the OpenSSL CLI wrapper shown in section 3, decode 128-hex SIG to 64 raw bytes first:
	"$VERIFIER" "$pub" "$payload" "$SIG" "$man_file"
	rc=$?
	rm -f "$payload" "$sigbin"
	return $rc
}

# ── 5. Replace manifest() (lines 94-105): verify BEFORE download/mount/try ────
manifest() {
	tmp=$R/ota.manifest.$$
	wait_clock
	get "$URL/$(channel_path "$1")/ota.txt" "$tmp"
	rc=$?
	if [ $rc != 0 ]; then
		rm -f "$tmp"
		fail "$(kind $rc)"
	fi
	if ! parse_manifest "$tmp"; then
		rm -f "$tmp"
		fail sig "reason=parse"
	fi
	if ! check_anti_rollback; then
		rm -f "$tmp"
		fail downgrade
	fi
	if ! verify_signature "$tmp"; then
		rm -f "$tmp"
		fail sig "reason=verify"
	fi
	rm -f "$tmp"
}

# ── 6. Persist keyid/seq in $B/ota inside cmd_download() (lines 207-210) ──────
# Only reached AFTER manifest() verified Ed25519 signature + anti-rollback AND
# after size, sha256sum, hsqs magic, and read-only squashfs checks all succeeded:
printf 'sha256 %s\nrelease %s\nkeyid %s\nseq %s\ntries 0\n' \
	"$SHA" "$(release_line)" "$KEYID" "${SEQ:-0}" > "$B/ota.new"
mv "$B/ota.new" "$B/ota"
mv "$B/ota.part" "$B/rootfs.sqfs"
touch "$B/try"
sync
```

Notes for `cmd_download()`:
- Set `LIMIT=$SIZE` around the image download loop (and reset `LIMIT=` after) so a compromised CDN cannot stream beyond the signed `$SIZE` bytes.
- Never mount `$B/ota.part` or touch `$B/try` if `manifest()`, `size_of`, `sha_of`, or the `hsqs` magic check fails.
- In `cmd_fetch()`, `manifest "$1"` runs first, so unverified or downgraded manifests are rejected before `fetch_notes` executes or any `release ...` line is emitted.
- In `cmd_finish()`, verify `sha_of $B/rootfs.sqfs` matches `$(marker sha256)` (already present) and confirm `seq` in `$B/ota` is `>= $(installed_seq)` before invoking `discflash`.

---

## 3. Recommended `sorane-verify` Implementation Options

| Option | Target Size Impact | Buildroot Dependency | Notes |
|---|---|---|---|
| **Preferred:** Small C helper built from `src/sorane/ota_manifest.c` + OpenSSL `libcrypto` (`EVP_DigestVerify`) | Tiny (~12–20 KiB) | `BR2_PACKAGE_OPENSSL` (already selected by `discfw-ota`) | Zero shell parsing risk; reuses exact `sor_ota_manifest_parse()`, `sor_ota_manifest_check_policy()`, and `sor_ota_canonical_payload()`. |
| Alternative: POSIX `sh` wrapper using `openssl pkeyutl -verify -pubin -rawin` | Adds `openssl` CLI binary | Requires adding `select BR2_PACKAGE_OPENSSL_BIN` | Also requires deriving & comparing `keyid = SHA-256(der[12:])[:8]` and decoding 128-hex `sig` to 64 raw bytes (e.g., via `od`/`printf`, never untrusted `eval`). |

Reference wrapper interface if using `openssl` CLI (validate `$SIG` strictly as `^[0-9a-f]{128}$` before calling):

```sh
#!/bin/sh
# /usr/libexec/discfw/sorane-verify <pubkey.pem> <payload_file> <sig_hex_128> <manifest_file>
set -eu
PUB=$1
PAYLOAD=$2
SIG_HEX=$3
SIG_BIN=$(mktemp /run/ota.sigbin.XXXXXX)
trap 'rm -f "$SIG_BIN"' EXIT INT TERM

# Decode 128 lowercase hex chars -> 64 raw bytes safely.
printf '%s' "$SIG_HEX" | grep -qE '^[0-9a-f]{128}$'
i=0
while [ $i -lt 128 ]; do
	pair=$(printf '%s' "$SIG_HEX" | cut -c$((i + 1))-$((i + 2)))
	printf "\\$(printf '%03o' "0x$pair")"
	i=$((i + 2))
done > "$SIG_BIN"

# Confirm pubkey matches expected 16-hex keyid from filename (<keyid>.pub).
EXPECTED_KEYID=$(basename "$PUB" .pub)
ACTUAL_KEYID=$(openssl pkey -pubin -in "$PUB" -outform DER 2>/dev/null \
	| tail -c 32 | sha256sum | cut -c1-16)
[ "$ACTUAL_KEYID" = "$EXPECTED_KEYID" ]

# Verify raw Ed25519 signature over canonical payload.
openssl pkeyutl -verify -pubin -inkey "$PUB" -rawin \
	-in "$PAYLOAD" -sigfile "$SIG_BIN" >/dev/null 2>&1
```

> **Note:** Check BusyBox `cut -c`, `tail -c 32`, and `printf '%03o' "0x$pair"` on the target rootfs during bring-up; the C `libcrypto` helper avoids all BusyBox applet variance.

---

## 4. Buildroot Configuration Needed When Ready to Re-Enable OTA

Current state in `configs/disc_defconfig`:
```kconfig
BR2_DISCFW_REPO="wihlarkop/sorane"
# BR2_PACKAGE_DISCFW_OTA is not set
BR2_PACKAGE_LIBCURL_OPENSSL=y
```

Current state in `package/discfw-ota/Config.in`:
```kconfig
config BR2_PACKAGE_DISCFW_OTA
	bool "discfw-ota"
	select BR2_PACKAGE_OPENSSL
	select BR2_PACKAGE_LIBCURL
	select BR2_PACKAGE_LIBCURL_CURL
	select BR2_PACKAGE_LIBCURL_FORCE_TLS
	select BR2_PACKAGE_CA_CERTIFICATES
```

When offline Ed25519 keys exist and the patch above is implemented and tested:
1. **Re-enable in `configs/disc_defconfig`:**
   ```kconfig
   BR2_PACKAGE_DISCFW_OTA=y
   ```
   (Confirm `BR2_DISCFW_REPO="wihlarkop/sorane"` points to Sorane-controlled HTTPS releases.)
2. **If using the `openssl` CLI wrapper** instead of linking `sorane-verify` directly against `libcrypto`, also add `select BR2_PACKAGE_OPENSSL_BIN` to `package/discfw-ota/Config.in`.
3. **Update `package/discfw-ota/discfw-ota.mk`** to install:
   - `/usr/libexec/discfw/sorane-verify` (`0755`)
   - `/usr/share/discfw/ota-keys/<keyid>.pub` (`0444`, read-only inside squashfs)
   - Stamp `RELEASE_BUILD=1` for production images (never ship `/run/ota.url` support).
4. **Update `board/disc/post-build.sh`** to emit `seq <uint64>` in `/etc/discfw-release` so devices enforce monotonic anti-rollback from read-only rootfs.

---

## 5. Pre-Enable Verification Checklist

- [ ] `RELEASE_BUILD=1` confirmed; creating `/run/ota.url` on device is ignored and plain HTTP is refused.
- [ ] Unsigned `ota.txt`, missing `keyid`, missing `sig`, duplicate key, unknown key, and `> 1024 B` manifest all rejected before downloading the image.
- [ ] Unknown `keyid` and tampered payload byte rejected before downloading the image.
- [ ] `-dirty` commit rejected.
- [ ] Downgrade `seq` (`seq < installed_seq`) and stripped `seq` (when `installed_seq > 0`) rejected.
- [ ] Image `size` mismatch, `sha256` mismatch, and invalid `hsqs` magic rejected before loop-mounting squashfs or creating `$B/try`.
- [ ] Valid signed `ota.txt` generated by `tools/sorane-sign.py sign` verifies cleanly on target hardware.
