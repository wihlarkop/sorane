# Golden Ears

Open **Settings → Audio → Golden Ears** while an MPD track is playing through wired headphones. Each run has five questions. Use A and B before answering. A correct answer adds one point and extends your streak. The scorecard also shows your personal best. A paused or stopped player shows **Play a track first**.

| Quiz | What to listen for | Easy | Medium | Hard |
| --- | --- | --- | --- | --- |
| EQ Boost/Cut | A is flat. B changes a band at 125 Hz, 1 kHz, or 8 kHz. Pick the frequency and the sign. | ±6 dB | ±3 dB | ±1.5 dB |
| Stereo Balance | A is the current balance. B attenuates one side on a stereo track. Pick the direction of the shift. | 3 dB | 1.5 dB | 0.75 dB |
| Blind A/B | One clip is flat and the other uses the active preset. The game shuffles the assignment and asks which uses EQ. | One score table | | |

Blind A/B requires a readable preset with an active filter on the current wired output. Quiz playback uses the current track and the existing player signal path.

## Audio restoration

On Start, discsys snapshots the resolved DAC EQ preset, saved balance, current volume, track ID, and jack. The discui connection sends quiz commands through sysc and waits for acknowledgements. The daemon publishes a separate runtime overlay, `/run/eq.quiz`, consumed by the DAC's existing ALSA EQ plugin. The regular `/run/eq.dac` profile and the user's saved audio settings stay in place throughout the session. The stereo quiz applies a relative, attenuation-only DSP trim. The EQ quiz reserves enough preamp headroom for the selected boost, and the A/B clips share a non-positive preamp. The quiz uses neither a mixer gain increase nor generated test tones.

Each answer clears the overlay before feedback becomes actionable. Leaving the screen clears it too. Discsys cancels the session on UI disconnect, playback pause/stop, track change, loss of the wired output, screen sleep/lock, relevant audio changes, or shutdown. The overlay has a 30-second monotonic lease renewed by each successful switch. The PCM plugin checks the lease while processing audio and returns to the ordinary EQ file even if discsys exits abruptly or clearing the overlay fails. The check runs at roughly 50 ms intervals during playback, with short DSP ramps and the normal playback buffering. User changes to the base profile or volume take effect through the normal audio controls.

## Local scores

`/usr/data/discfw/golden_ears.tsv` stores nine bounded numeric entries after a version header. Each row has a mode, difficulty, and best score from 0 to 5. Blind A/B uses the first difficulty entry. Reads reject files above 4 KiB and invalid rows. Writes sync a same-directory temporary file, atomically rename it, and sync the parent directory.

## Pending verification

Build, host, screenshot, and device checks are pending. Run future host checks on Linux after build/test authorization.

```sh
tmpdir=$(mktemp -d)
cc -std=gnu11 -Wall -Wextra -Werror -Isrc/discui \
  src/discui/ear_quiz.c test/test_golden_ears_core.c -o "$tmpdir/golden-ears-core"
"$tmpdir/golden-ears-core"
scripts/host-test --container unit
scripts/host-test --container ui -- test_golden_ears.py
```

The UI check captures the idle state, setup, live choices, feedback, and scorecard in both Open Sky Light and `discfw-dark`. Inspect the PNGs for circular clipping, legibility, and the selected A/B state.

```sh
find output/host-test/artifacts -path '*/shots/*golden-ears*.png' -print
```

On an owner-approved device running the feature, select a wired EQ preset and start a stereo track at a comfortable listening volume. Run these commands in the device shell to capture a baseline and open the quiz.

```sh
base_eq=$(cat /run/eq.dac)
base_balance=$(discfw cfg audio.balance)
base_volume=$(discfw state | sed -n 's/.* vol=\([^ ]*\).*/\1/p')
discfw ui page audio
discfw ui tapt "Golden Ears"
```

Audibly compare A/B in each mode, including a left and a right tilt, and check for unwanted loudness jumps or clipping. With A or B active, check for the runtime overlay with `test -s /run/eq.quiz`. Repeat with Exit, the Back gesture, pausing playback, turning the screen off with `discfw screen off`, and leaving the controls idle for over 30 seconds. After each case, verify these conditions.

```sh
test ! -e /run/eq.quiz
test "$(cat /run/eq.dac)" = "$base_eq"
test "$(discfw cfg audio.balance)" = "$base_balance"
test "$(discfw state | sed -n 's/.* vol=\([^ ]*\).*/\1/p')" = "$base_volume"
```

With separate owner authorization for service interruption, repeat the checks after `kill -TERM "$(pidof discui)"` during a preview. For an independent lease check, temporarily suspend discsys with `kill -STOP "$(pidof discsys)"` during a preview. Confirm that ordinary audio returns when the 30-second lease expires even while the overlay file still exists, then resume discsys with `kill -CONT "$(pidof discsys)"` and confirm the file disappears. After a finished run, verify that the best score survives a normal UI restart by opening the scorecard after another run.
