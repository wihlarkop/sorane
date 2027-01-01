# Sleep Sanctuary

Open **Settings → Tools → Sleep Sanctuary**. Select Rainfall, Shore, or Hearth, then adjust the six sliders and select 15, 30, 45, or 60 minutes. Play generates the selected mix. To change it, stop and play the new mix. Starting a session takes over MPD playback and keeps the other queue entries. When the session ends, playback is stopped and the previous track can be selected again.

The final 30 seconds taper the output quadratically. The display stays awake during the session. Leaving the screen, locking it, explicitly turning the panel off, or interrupting ambient playback ends the session. The system-wide sleep timer is independent and can also shut down the player.

## Signal and resource bounds

- A seeded 32-bit xorshift generator produces repeatable noise. Rain uses a bright filtered bed and decaying droplet envelopes. Pink uses staggered octave sample-and-hold bands. Brown uses a low-pass integrator, and Ocean combines low-passed bands with a four-second smooth swell. Campfire adds short bursts to a low rumble, and Vinyl uses a quiet hiss and sparse bipolar clicks.
- Sliders supply weights from 0 to 100. Each weight is divided by `max(100, sum(weights))`, so an all-zero vector renders silence and lowering an already quiet mix reduces its level. The DC blocker is `y[n] = x[n] - x[n-1] + 0.997*y[n-1]`. The mix absorbs an extra 5,512 frames through a `t*t*(3-2*t)` overlap of its tail with its first quarter-second. The last sample comes from the original lead-in, immediately before the first sample of the exported loop.
- The rational soft limiter is `0.95 * 8230 * x / (0.8 + abs(x))`. The renderer subtracts the finite loop's integer mean and caps the PCM at ±8,230 (`-12.00 dBFS` rounded). The WAV is little-endian RIFF PCM, mono, 22,050 Hz, signed 16-bit, with 264,600 frames. Its size is 529,244 bytes. Synthesis uses a 529,200-byte PCM allocation, a 22,048-byte overlap array, and a 1 KiB write buffer. A completed normal session uses one WAV in tmpfs. Atomic replacement can briefly hold two WAV-sized files in tmpfs following an unclean exit. The screen reuses its countdown and percentage buffers.

## Playback and permissions

The writer opens `/run`, checks for tmpfs, and opens the application directories by descriptor without following symlinks. `/run/discfw` must be owned by the UI account and writable only by that account. The dedicated `ambient` directory is mode `0700`, the temporary WAV is mode `0600`, and rename publishes it only after the PCM write and stream close succeed. Stop and ordinary process exit remove the WAV and temporary file. The firmware starts MPD and discui from the same init account.

The UI sends `addid "/run/discfw/ambient/sanctuary.wav"` over its existing Unix-socket MPD connection. The absolute path selects MPD's Unix-peer local file handling. MPD 0.24.8 routes `file:///run/discfw/ambient/sanctuary.wav` through the same handling. The app uses the absolute form as its single fixed URI. The MPD server config keeps `/media/sd` as `music_directory` and retains its existing socket permissions. An MPD rejection appears in the UI. [MPD protocol](https://mpd.readthedocs.io/en/latest/protocol.html#queue) · [MPD 0.24.8 URI handling](https://github.com/MusicPlayerDaemon/MPD/blob/v0.24.8/src/LocateUri.cxx)

The temporary song uses repeat and single mode. Random, consume, and MPD crossfade are disabled during playback. Cleanup checks the fixed URI before deleting its queue entry, stops playback if that entry is current, and restores the saved options if they still carry the session values. Ambiguous MPD replies trigger cleanup retries while the UI is alive. After abrupt termination, a subsequent Play checks for a leftover Sanctuary entry. A forced kill can leave MPD options behind because the original values live in the UI process.

The existing system volume service applies fade gain to the current output through its usual DAC, Bluetooth, USB and MPD mixer paths. The base volume stays in the normal volume state and gain is held in memory. Releasing the fade restores full gain for that base volume. The service also releases gain when the UI connection closes. PCM playback remains entirely in MPD. For the default analog DAC, `mpd-run` selects `mixer_type "null"`, so MPD `setvol` alone cannot implement the fade.

## Pending verification

These commands are for a subsequent verification run. Use a Linux host with user and mount namespaces enabled for the WAV check. Its private `/run` mount confines the writer and teardown to the test process namespace.

```sh
set -eu
tmp=$(mktemp -d)
trap 'rm -f "$tmp/ambient.so"; rmdir "$tmp"' EXIT
cc -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror -shared -fPIC \
  src/discui/ambient_synth.c -o "$tmp/ambient.so"
unshare --user --map-root-user --mount --fork sh -ec '
  mount --make-rprivate /
  mount -t tmpfs -o size=4m,mode=0755 tmpfs /run
  exec python3 - "$1"
' sh "$tmp/ambient.so" <<'PY'
import ctypes as c
import math
import pathlib
import struct
import sys
import wave

synth = c.CDLL(sys.argv[1])
levels = c.c_uint * 6
frames = 264600
pcm = c.c_int16 * frames
synth.ambient_render.argtypes = (c.POINTER(c.c_int16), c.c_size_t, c.POINTER(c.c_uint))
synth.ambient_write.argtypes = (c.POINTER(c.c_uint),)
synth.ambient_remove.restype = None
wav = pathlib.Path('/run/discfw/ambient/sanctuary.wav')
assert synth.ambient_render(pcm(), frames - 1, levels()) == 1
for vector in [[0] * 6, [100] * 6, *[[100 if j == i else 0 for j in range(6)] for i in range(6)]]:
    assert synth.ambient_write(levels(*vector)) == 0
    assert wav.stat().st_size == 529244
    with wave.open(str(wav)) as w:
        assert (w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()) == (1, 2, 22050, frames)
        data = w.readframes(frames)
    x = struct.unpack(f'<{frames}h', data)
    rms = math.sqrt(sum(n * n for n in x) / frames)
    assert max(map(abs, x)) <= 8230 and abs(sum(x) / frames) <= 1.0
    assert (50 < rms < 4000) if any(vector) else rms == 0
    assert abs(x[0] - x[-1]) <= max(abs(a - b) for a, b in zip(x, x[1:]))
    assert synth.ambient_write(levels(*vector)) == 0 and wav.read_bytes()[44:] == data
assert synth.ambient_write(levels(101, 0, 0, 0, 0, 0)) == 1 and wav.exists()
synth.ambient_remove()
assert not wav.exists() and not wav.with_name('sanctuary.tmp').exists()
PY
```

On an authorized disposable player or a host firmware sandbox with the debug interface, capture each layout. On a real player verify navigation through Settings → Tools in both themes as well. Take screenshots while idle and while Stop and the countdown are visible.

```sh
original_theme=$(discfw cfg ui.theme)
for theme in opensky-light opensky-dark discfw-dark; do
  discfw set ui.theme "$theme"
  sleep 3
  discfw ui goto sanctuary
  discfw ui shot "/tmp/sanctuary-$theme.png"
done
discfw set ui.theme "$original_theme"
```

After the owner authorizes use of a device running this build, use a comfortable listening volume and save the baseline output/queue state. On analog use the existing `discctl status` service query to observe the actual DAC volume. For an MPD software-mixer output, compare `mpc volume` before, during, and after the fade.

```sh
export MPD_HOST=/run/mpd.sock
grep ' /run ' /proc/mounts
discfw state
discctl status
mpc status
mpc -f '%file%' playlist
discfw ui goto sanctuary
discfw ui tapt '15 min'
discfw ui tapt Play
mpc -f '%file%' current
ls -l /run/discfw/ambient/sanctuary.wav
# At about 14:35 into playback, repeat these commands while listening.
discctl status
mpc volume
# After expiry, confirm the base volume, options, queue and cleanup.
discfw state
discctl status
mpc status
mpc -f '%file%' playlist
test ! -e /run/discfw/ambient/sanctuary.wav
```

Listen across several 12-second wraps. Repeat the start sequence and finish with `discfw ui tapt Stop`, `discfw ui back`, or `discfw screen off`, including a run that aborts during the fade. After each run, confirm the saved base volume and playback options, the original queue entries and absent WAV. Check MPD rejection in the disposable host environment by running its daemon under a different account from the private WAV owner while keeping the normal Unix-socket permissions.
