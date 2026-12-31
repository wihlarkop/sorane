# Quick Drop

Pair the Web Remote with the PIN displayed on the Disc. Open **Quick Drop**, choose a category, and tap **Choose file** or drag files onto the picker. Uploads go to the SD card. **Scan Inbox for tracks** asks MPD to update that directory. A queued scan can take time to appear in Library.

| Category | Destination | Limits |
| --- | --- | --- |
| Idle GIF | `/media/sd/CustomCover/` | One `.gif`, up to 4 MiB. GIF87a or GIF89a header and logical width and height of 1–512 pixels. |
| Color theme | `/media/sd/.discfw/themes/` | One lowercase `.theme`, up to 4,096 bytes. The stem takes 1–32 ASCII letters, digits, underscores, or hyphens. |
| Audio tracks | `/media/sd/Inbox/` | 1–5 files, up to 32 MiB each and 96 MiB per batch. Extensions are `.flac`, `.mp3`, `.m4a`, `.ogg`, `.opus`, and `.wav`. |

Themes use UTF-8 with blank lines, full-line `#` comments, and at least one `key=value` assignment. Keys use ASCII letters, digits and underscores and start with a letter or underscore. Values are six-digit colors such as `#071A20`, booleans, or decimal integers. Shell metacharacters and NUL bytes are rejected. The Disc's theme loader separately checks supported keys and contrast when listing themes under **Settings → Display → Theme**. GIF and audio uploads check the listed header or extension rules. Playback and rendering compatibility depend on the Disc's decoder.

## API and SD safeguards

- `GET /api/drop-info` requires the pairing cookie and valid Host. It returns a session CSRF token, size limits, available bytes, and bounded counts of matching regular files. Counts inspect at most 4,096 directory entries plus one lookahead per destination and return `null` when unavailable or over that bound.
- `POST /api/upload?kind=gif|theme|track&name=...` takes a raw `application/octet-stream` body with one decimal `Content-Length`. Both POST routes require the pairing cookie, exact Host and Origin, and the `X-Discweb-CSRF` header from drop-info. The server rejects transfer encoding, `Expect`, and duplicate framing or CSRF headers.
- Upload one file per request. For tracks, take the `batch` token from the first successful response and pass it as `&batch=...` on subsequent files. A successful upload without a batch token starts a new batch for that session. The token expires 15 minutes after the most recent saved track. Files commit individually. A later failure leaves earlier saves in place.
- Basenames are limited to 120 UTF-8 bytes. Separators, `..`, leading dots or spaces, control characters, reserved filename characters and common DOS device names are rejected. Destinations use fixed no-follow directory opens from the mounted card root. The server checks the directory and temporary inode again before publishing.
- The server streams at most one upload at a time using a 16 KiB socket buffer and a bounded read-back for GIF or theme validation. Stalled uploads time out after 10 seconds without progress, with a 120-second total receive deadline. The initial space check allows for the full incoming file, at least 64 MiB of remaining space, and allocation overhead. The server rechecks the reserve after flushing the temporary file.
- The SD card lease uses `disc_card_writable()` and `disc_card_restore()`. A randomly named exclusive temporary file sits in the destination directory. The server flushes and closes it before publishing, then flushes the directory. Error, disconnect, timeout, and orderly shutdown paths release the lease and unlink an unpublished temporary file. A power cut or forced process kill can leave a hidden `.dw-*` temporary file.
- An existing regular destination produces `conflict`. A confirmed retry sends `confirm=1` and permits replacement by atomic rename. The unconfirmed path uses a no-replace rename or an exclusive hard link followed by temporary-name removal. A filesystem that supports neither requires explicit replacement permission even for a new filename. The browser displays the confirmation prompt in both cases. Symlinks and other non-regular targets are rejected.
- Outcomes are `done`, `conflict`, `too_large`, `low_space`, `invalid`, `ro_sd`, `unauthorized`, and `failed`. A post-publication sync or cleanup error reports `failed` with `saved: true`. If the connection drops after publication and before the reply, check the card before resending.
- `POST /api/drop-rescan` takes an empty body and queues an MPD update of `Inbox`. It reports whether MPD accepted the request, or that acceptance is unknown if the response is lost. The Web Remote displays filenames and results as text under the existing same-origin CSP.

## Verification

This coding-only change received source review, a static XSS/CSP scan, and a staged whitespace check. Build, browser, curl, and real-Disc verification are pending.

### Build and static scan

On a Linux host with a C toolchain, `make`, `pkg-config` and libmpdclient development files, run from the repository root.

```sh
make -C src/common libdisc.a
make -C src/discweb EXTRA_CFLAGS="-I$PWD/src/common/include" EXTRA_LDFLAGS="-L$PWD/src/common"
rg -ni 'innerHTML|outerHTML|insertAdjacentHTML|document\.write|\beval\s*\(|https?://' src/discweb/web
rg -ni '\son[a-z]+\s*=|<style\b|\sstyle\s*=|<script\b' src/discweb/web/index.html
rg -n 'Content-Security-Policy|nosniff|Cache-Control' src/discweb/server.c
```

Expect no matches in the first scan and only the same-origin script tag in the HTML scan. Confirm that the policy has no inline or external source exceptions. The target firmware build uses the private Buildroot workflow once the commit is on an authorized hosted branch.

```sh
gh workflow run build.yml --repo wihlarkop/sorane --ref "$APPROVED_REF" \
  -f build_flasher=false -f build_mainline=false -f publish_nightly=false
```

### Disposable Linux fixture and curl matrix

Start a loopback instance with a disposable, independently mounted ext4 filesystem. Run from the repo root in Bash. This fixture needs `curl`, `jq`, loop mounts, and the host build above.

```sh
mock=$(mktemp -d)
mkdir "$mock/run" "$mock/card"
truncate -s 256M "$mock/card.img"
mkfs.ext4 -q -F "$mock/card.img"
sudo mount -o loop "$mock/card.img" "$mock/card"
sudo chown "$(id -u):$(id -g)" "$mock/card"
DISC_RUN_DIR="$mock/run" DISC_SHARE_DIR="$PWD/src/discweb" DISC_MUSIC_ROOT="$mock/card" \
  src/discweb/discweb --local 8080 >"$mock/discweb.log" 2>&1 &
web_pid=$!
origin=http://localhost:8080
for i in {1..20}; do test -s "$mock/run/discweb.info" && break; sleep 0.2; done
pin=$(sed -n 's/^pin=//p' "$mock/run/discweb.info")
curl -si -c "$mock/cookies" -H "Origin: $origin" -H 'Content-Type: text/plain' \
  --data-binary "$pin" "$origin/api/pair"
csrf=$(curl -fsS -b "$mock/cookies" "$origin/api/drop-info" | jq -er .csrf)
upload() {
  curl -sS -i -b "$mock/cookies" -H "Origin: $origin" -H "X-Discweb-CSRF: $csrf" \
    -H 'Content-Type: application/octet-stream' -H 'Expect:' --data-binary "@$2" "$origin/api/upload?$1"
}
printf 'R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7' | base64 -d >"$mock/tiny.gif"
cp docs/examples/lagoon.theme "$mock/lagoon.theme"
printf 'bg=$HOME\n' >"$mock/unsafe.theme"
printf 'bg=#071A20\0\n' >"$mock/nul.theme"
printf 'bg=#071A20\n# \377\n' >"$mock/invalid-utf8.theme"
truncate -s 4097 "$mock/big.theme"
truncate -s $((4 * 1024 * 1024 + 1)) "$mock/big.gif"
truncate -s $((32 * 1024 * 1024 + 1)) "$mock/big.wav"
upload 'kind=gif&name=tiny.gif' "$mock/tiny.gif"
upload 'kind=theme&name=lagoon.theme' "$mock/lagoon.theme"
upload 'kind=gif&name=tiny.gif' "$mock/tiny.gif"
upload 'kind=gif&name=tiny.gif&confirm=1' "$mock/tiny.gif"
cmp "$mock/card/CustomCover/tiny.gif" "$mock/tiny.gif"
cmp "$mock/card/.discfw/themes/lagoon.theme" "$mock/lagoon.theme"
upload 'kind=gif&name=..%2Fescape.gif' "$mock/tiny.gif"
upload 'kind=gif&name=%5Cescape.gif' "$mock/tiny.gif"
upload 'kind=gif&name=a%00b.gif' "$mock/tiny.gif"
upload 'kind=gif&name=a%01b.gif' "$mock/tiny.gif"
upload 'kind=gif&name=bad%3Aname.gif' "$mock/tiny.gif"
upload 'kind=gif&name=.hidden.gif' "$mock/tiny.gif"
upload 'kind=gif&name=invalid.exe' "$mock/tiny.gif"
upload 'kind=gif&name=bad-magic.gif' "$mock/lagoon.theme"
upload 'kind=theme&name=unsafe.theme' "$mock/unsafe.theme"
upload 'kind=theme&name=nul.theme' "$mock/nul.theme"
upload 'kind=theme&name=invalid-utf8.theme' "$mock/invalid-utf8.theme"
upload 'kind=theme&name=big.theme' "$mock/big.theme"
upload 'kind=gif&name=big.gif' "$mock/big.gif"
upload 'kind=track&name=big.wav' "$mock/big.wav"
ln -s "$mock/tiny.gif" "$mock/card/CustomCover/link.gif"
upload 'kind=gif&name=link.gif&confirm=1' "$mock/tiny.gif"
test -L "$mock/card/CustomCover/link.gif"
ln -s "$mock" "$mock/card/Inbox"
upload 'kind=track&name=blocked.wav' "$mock/tiny.gif"
test ! -e "$mock/blocked.wav"
unlink "$mock/card/Inbox"
```

Expect 204 for pairing, 200 for saves, 409 for the duplicate and non-regular destination, 400 for invalid input, 413 for oversized files, and refusal of the symlinked directory. Then check authentication, token binding, framing, and CSP.

```sh
endpoint="$origin/api/upload?kind=gif&name=denied.gif"
curl -si "$origin/api/drop-info"
curl -si -H "Origin: $origin" -H 'Content-Type: application/octet-stream' --data-binary "@$mock/tiny.gif" "$endpoint"
curl -si -b "$mock/cookies" -H "Origin: $origin" -H 'Content-Type: application/octet-stream' --data-binary "@$mock/tiny.gif" "$endpoint"
curl -si -b "$mock/cookies" -H 'Origin: http://other.invalid' -H "X-Discweb-CSRF: $csrf" --data-binary "@$mock/tiny.gif" "$endpoint"
curl -si -b "$mock/cookies" -H 'Host: other.invalid' -H "Origin: $origin" -H "X-Discweb-CSRF: $csrf" --data-binary "@$mock/tiny.gif" "$endpoint"
curl -si -b "$mock/cookies" -H "Origin: $origin" -H "X-Discweb-CSRF: $csrf" -H 'Transfer-Encoding: chunked' --data-binary "@$mock/tiny.gif" "$endpoint"
curl -si -b "$mock/cookies" -X POST -H "Origin: $origin" -H "X-Discweb-CSRF: $csrf" "$endpoint"
test ! -e "$mock/card/CustomCover/denied.gif"
curl -fsS -D - -o /dev/null "$origin/" | rg -i '^content-security-policy:|^x-content-type-options:'
```

Expect 401 without a cookie, 403 without the CSRF header or for a mismatched Origin, 421 for a mismatched Host, and 400 for chunked transfer or a missing length. Pair a second session and repeat with the first session's CSRF token to check for 403.

```sh
# Byte fixtures for the transport limits. Use playable tracks for MPD checks.
truncate -s $((32 * 1024 * 1024)) "$mock/track.wav"
track() {
  curl -sS -b "$mock/cookies" -H "Origin: $origin" -H "X-Discweb-CSRF: $csrf" \
    -H 'Content-Type: application/octet-stream' -H 'Expect:' \
    --data-binary "@$mock/track.wav" "$origin/api/upload?kind=track&name=$1${2:+&batch=$2}"
}
batch=$(track one.wav | jq -er 'select(.outcome == "done") | .batch')
track two.wav "$batch"
track three.wav "$batch"
track four.wav "$batch"
truncate -s 1024 "$mock/track.wav"
batch=$(track a.wav | jq -er 'select(.outcome == "done") | .batch')
for stem in b c d e f; do track "$stem.wav" "$batch"; done
truncate -s $((4 * 1024 * 1024)) "$mock/track.wav"
curl -sS --limit-rate 16k --max-time 2 -b "$mock/cookies" -H "Origin: $origin" \
  -H "X-Discweb-CSRF: $csrf" -H 'Content-Type: application/octet-stream' -H 'Expect:' \
  --data-binary "@$mock/track.wav" "$origin/api/upload?kind=track&name=abort.wav"
test ! -e "$mock/card/Inbox/abort.wav"
find "$mock/card" -name '.dw-*' -print
fallocate -l 88M "$mock/card/filler"
upload 'kind=gif&name=low-space.gif' "$mock/tiny.gif"
test ! -e "$mock/card/CustomCover/low-space.gif"
kill "$web_pid"
wait "$web_pid"
sudo umount "$mock/card"
```

Expect the fourth 32 MiB track and sixth small track to report `too_large`. Verify the interrupted upload leaves no output or temporary file after disconnect handling. The filler and earlier saves should leave less than 64 MiB available. Confirm with `df -B1 "$mock/card"` before the low-space request and adjust the filler in the disposable filesystem if needed.

### Browser and real-Disc acceptance

With the mock instance running, open `http://localhost:8080/` and pair. Test in a narrow phone viewport and desktop. Use the picker and drop zone for all three categories. Confirm progress, successful saves, visible validation errors, cancellation of replacement, and confirmed replacement. Verify a selected filename containing HTML-like text is shown as text and the browser console has no CSP violations. For an MPD integration check, use a playable track on a firmware image or a host MPD instance configured to use the fixture's Inbox and the same `DISC_RUN_DIR` socket. Confirm the scan queues and that the track appears in Library once indexing finishes.

Run real-Disc checks only after the [migration gates](MIGRATION-AND-RESTORE.md) and separate owner authorization for device and card writes. Use a backed-up scratch card. Where available, cover FAT32 and exFAT. On the Disc, record these commands before and after each save, rejection, disconnect, and low-space check.

```sh
grep ' /media/sd ' /proc/mounts
df -k /media/sd
for dir in /media/sd/CustomCover /media/sd/.discfw/themes /media/sd/Inbox; do
  ls -la "$dir"
done
sha256sum /media/sd/CustomCover/tiny.gif /media/sd/.discfw/themes/lagoon.theme
```

Compare the saved hashes with those of the upload files. Verify that the card returns to its original read-only state, replies remain useful on slow SD writes, the fallback confirmation works where needed, and interrupted or rejected uploads leave no temporary file. Check a deliberately write-protected card and a nearly full scratch card. Exercise playback during a long transfer and record Disc responsiveness and memory from `cat /proc/meminfo`. Verify the saved theme appears in Display settings and the Inbox track appears after its scan.
