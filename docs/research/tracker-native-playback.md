<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Native LIBSND MOD playback reference

These are the original scalar capture results. The matched current CPU baseline
is recorded alongside the [live sample-list benchmark](tracker-live-playback.md).

The original four-voice **Latch and Lantern** score produces 264,600 stereo
frames across a fixed six-second window. The authentic guest tracker services
318 events and writes 901 sample-control words. The CPU retires 5,082,612
microwords in that window. The shipped **Copper Steps** file provides a second
reference using the same loader, service loop and capture window.

| Score | MOD load edges | Tracker updates | Physical sample-control writes | Retired microwords | Native dispatches | First nonzero frame index | Nonzero frames |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Latch and Lantern | 1,019,423 | 318 | 901 | 5,082,612 | 2,186,951 | 49 | 250,905 |
| Copper Steps | 820,328 | 300 | 732 | 4,441,275 | 1,864,974 | 56 | 264,519 |

The native guest uses `snd_mod_load_begin`, `snd_mod_load_step`, `snd_mod_play`,
`snd_next_deadline`, `snd_wait` and `snd_update`. It chooses a fixed stereo
master gain of 160 on both channels. FAT reads, parsing and sound RAM upload
finish before capture. Load edges cover the cooperative loader from its first
call through commit. The capture includes initial dispatch, ordinary timer
work and the guest deadline markers, which write the intended edge and update
number immediately before each `snd_update`. Both captures start after guest
edge 96,000,000 and end after edge 192,000,000. The original reaches `F00`,
stops at about 5.691 seconds from release, and supplies the remaining silence.
Copper Steps is still playing at the end of the six-second window.
[MOD transport](../../spec/abi/libsnd-v1.md#mod-transport)

The original is synthesized from repository fixture code. The melody uses
arpeggio, upward and downward period slides, tone portamento, vibrato,
combined pitch and volume modulation, and volume slides. Alternating volume
commands supply tremolo-like amplitude changes. The percussion uses sample
offset, retrigger, delayed notes and note cuts. The score exercises speed and
tempo changes, pattern loop and delay, a combined position jump and pattern
break, and `F00`. The generator's expected row itinerary and a rational
deadline calculation independently check the original's 318 service events.
The tracker implementation and fixture use the supported effect set.
[Score generator](../../tests/benchmarks/tracker-bench-score.py) ·
[Guest sound guide](../../examples/sound/README.md)

Every captured sample-control write has a CPU-source physical READY reply
and an associated tracker update. The trace records its absolute edge,
the mixer sample count before that edge, the intended deadline, address and
value. It checks guarded state throughout the capture, rejects synth-voice
writes and confirms all four sequencer channels retain generation zero.
There are 102 nonempty update groups in the original and 139 in Copper Steps.
The largest observed group in each writes 39 words. Update markers trail the
intended deadline by 2,492–4,272 edges for the original and 2,493–3,133 edges
for Copper Steps. These delays refer to the marker before service. The
physical store trace gives the exact READY time of every register change.

## Reproduce

Run from the repository root with the current emulator and the scalar-policy
build of LIBSND. The current kernel and fixture can shift absolute capture edges.

```sh
make build/libcons32.a build/kernel.c32n build/system.img build/libsnd-mod-cpu.o build/test.mod
sh tests/benchmarks/tracker-bench.sh build/tracker-bench
sh tests/benchmarks/tracker-bench.sh build/tracker-bench-copper build/test.mod
```

Each output directory contains `cpu-tracker.wav`, a TSV summary,
`cpu-tracker-updates.tsv` and `cpu-tracker-writes.tsv`. The original also emits
the playable `score.mod` and `expected-services.tsv`. The WAVs contain stereo
signed 16-bit PCM at 44.1 kHz, suitable as exact inputs for a prepared PCM
replay comparison. The input MOD and capture hashes accompany the native
summary. [Native reference data](tracker-native-playback.tsv)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
