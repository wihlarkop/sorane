# Pocket Radio

Open **Settings → Playback → Pocket Radio**. Save station playlists in either
`/media/sd/.discfw/radio/` or `/media/sd/Radio/`, then open the screen. An SD
mount change also reloads the list. You can browse, filter, and hold a station to
toggle its favorite while offline. Favorites are stored on the player using a
fingerprint of the full station URL. Changing the URL creates a new favorite
identity.

Tap a station to play it through MPD. Pocket Radio requires connected Wi-Fi.
Starting a station replaces the MPD queue with that station and switches off
repeat so the queue ends if the stream ends. **Stop** stops the current radio
stream. Discui also requests a stop if Wi-Fi disconnects. Reconnecting Wi-Fi
does not start a station. MPD supplies the station name and track title when
the server publishes ICY metadata. The playlist entry identifies the station
when the server omits its name.

## Station playlists

- `.m3u` and `.m3u8` accept one direct stream URL per line. Put
  `#EXTINF:-1,Station Name` before a URL to name it. Optional
  `#EXTGRP:Category` applies to the next station. A `.m3u8` file here is a UTF-8
  station list. Files with HLS directives are skipped.
- `.pls` needs a `[playlist]` section with numbered `File1=`, `File2=`, and so
  on. Optional matching `Title1=`, `Title2=`, etc. give names. Indices 1–128
  are read in numeric order. The playlist filename supplies the default
  category for both formats.
- Each file is limited to 64 KiB. The screen accepts at most 128 distinct URLs
  across both directories. It examines up to 256 directory entries and up to
  32 files with recognized extensions per directory. It skips symlinked
  station files and subdirectories, and does not recurse.

Save this as `Favorites.m3u8` and replace the sample URL with a station's
direct, public stream URL.

```m3u
#EXTM3U
#EXTINF:-1,Example FM
#EXTGRP:Jazz
https://radio.example.org/live.mp3
```

## URL and connection rules

Pocket Radio accepts lowercase `http://` and `https://`. Accepted ports are
**80, 443, 8000, 8080, and 8443**, including the scheme default when omitted.
URLs of up to 1,023 bytes can contain a public DNS name, a canonical dotted
decimal IPv4 address, or a bracketed global unicast IPv6 address. The parser
rejects credentials, fragments, raw whitespace and controls, malformed
percent escapes, percent-encoded controls, and ambiguous numeric hosts.
Query strings are rejected before submission because upstream MPD can log the
full stream URI.

The parser rejects local names such as `localhost` and `.local`, private and
loopback IPv4, link-local, CGNAT, multicast, and special-use IP ranges. IPv6
exclusions include loopback, local and link-local networks, IPv4-mapped
addresses, and transition ranges. The MPD curl input patch checks the actual
destination address and port immediately before opening each socket. Curl
uses direct HTTP(S) without a proxy or redirects. Use the final stream URL
for stations that publish a redirect or a separate playlist link.

## Target MPD support

The base `configs/disc_defconfig` did not select `BR2_PACKAGE_MPD_CURL`.
Buildroot 2026.02.3 packages MPD 0.24.8 and passes `-Dcurl=disabled` by default
unless that symbol is selected. OpenSSL support for libcurl alone does not
enable the MPD plugin. Pocket Radio selects `BR2_PACKAGE_MPD_CURL=y` and adds
the public-peer restriction to the target MPD curl input plugin. The source
selection has been checked. A generated Buildroot config, target MPD binary,
and target playback are pending. Discui checks MPD's `urlhandlers` before
replacing the queue and shows a message if the station's scheme is absent.
[Buildroot MPD configuration](https://github.com/buildroot/buildroot/blob/2026.02.3/package/mpd/Config.in)
and [package recipe](https://github.com/buildroot/buildroot/blob/2026.02.3/package/mpd/mpd.mk).

## Pending verification

From the repository root, run the standalone parser checks on a Linux host.

```sh
cc -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -Isrc/discui src/discui/radio.c src/discui/test/test_radio.c -o /tmp/test-pocket-radio
/tmp/test-pocket-radio
```

Capture the offline, favorites, and empty views with the existing host UI
harness. Inspect the corresponding `radio-*.png` screenshots below
`output/host-test/artifacts/` for Open Sky and `discfw-dark`.

```sh
scripts/host-test --container ui -- test_pocket_radio.py
find output/host-test/artifacts -name '*radio-*.png'
```

After an authorized installation, run these read-only checks from the device
shell.

```sh
mpd --version | sed -n '/Input plugins:/,+3p'
iw dev wlan0 link
mpc -h /run/mpd.sock status
```

Using the screen, tap a curated public, direct HTTP or HTTPS stream with
known ICY metadata. Check that audio starts through MPD and that the station
and track update. Repeat with Wi-Fi disconnected, then reconnect and confirm
playback waits for another tap. Tap **Stop** and verify
`mpc -h /run/mpd.sock status` shows playback has stopped. In a controlled
network, also verify that a station hostname resolving to a private address
and a station returning a redirect produce no connection to the blocked
destination. Record the firmware build and theme with the results.
