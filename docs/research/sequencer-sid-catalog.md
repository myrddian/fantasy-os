<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# SID-style effect catalog timing on CONS-32

The packaged library committed all 396 eligible changes in its seven admitted
cases one or two guest edges after target. The matched CPU stores took
5,203–5,275 edges. The 2.4-second 50 Hz arpeggio used 54.4% fewer retired
microwords with the sequencer. The short two-event tone-to-noise effect used
50.3% more, despite its more accurate delivery. The first voice gate opens
on the CPU in both policies.

## Matched playback paths

The guest calls the typed LIBSND catalog builders and schedules their results
using `snd_synth_clip_at`. Both variants use the same guest binary, library,
kernel, FAT image, voice, input parameters and absolute event edges. The CPU
control masks only sequencer IRQ 8 on its isolated machine and uses ordinary
library servicing. The enabled control uses the packaged capability and
admission path. Both loop through `snd_next_deadline`, `snd_wait` and
`snd_update`. An early `PENDING` wake is serviced and then rechecked.

The arpeggio holds a C4–E4–G4 sequence for 2.4 seconds at 50 Hz. The normal
vibrato has an approximately 60 Hz update interval. A 200 Hz vibrato runs
with an immediate five-millisecond interval and again after an added
20 ms initial hold. Glide, pulse width and tremolo take a 50 Hz step or
quarter cycle. Tone-to-noise percussion contains a tonal start, a waveform
change while gated, and a release. These are CONS-32 timings at 16 MHz.

Catalog construction and each clip's setup are measured separately from
per-deadline handling. A scalar trace records every expected full-word
success and its bus requester. It checks the planned order, field and value
for each physical store and checks the first gate opening. Extra writes to
the tracked voice words between the first target and last transition
invalidate the run. Initial service includes all work inside the first
`snd_update`, and the later term covers
subsequent calls. The measured capture interval is identical within each
pair. Native dispatch work, wait calls, device writes, lookup and cleanup
also contribute to whole-machine retired microwords. Those counts are from
CONS-32 and use no historical CPU cycle conversion.

## Results

| Clip | Update rate | Events on sequencer | CPU retired microwords | Enabled retired microwords | Change |
| --- | ---: | ---: | ---: | ---: | ---: |
| Arpeggio | 50 Hz | 120 / 120 | 1,424,140 | 649,442 | −54.4% |
| Vibrato | ~60 Hz | 64 / 64 | 730,074 | 372,228 | −49.0% |
| Vibrato, 5 ms first lead | 200 Hz | 0 / 48 | 515,775 | 544,839 | +5.6% |
| Vibrato, 25 ms first lead | 200 Hz | 48 / 48 | 518,973 | 253,382 | −51.2% |
| Glide | 50 Hz | 49 / 49 | 626,607 | 357,646 | −42.9% |
| Pulse-width sweep | 50 Hz | 49 / 49 | 626,428 | 357,467 | −42.9% |
| Tremolo | 50 Hz | 64 / 64 | 777,185 | 401,568 | −48.3% |
| Tone to noise and release | Two changes | 2 / 2 | 139,445 | 209,586 | +50.3% |

The initial gate write completed 7,813 edges after the common origin.
Subsequent timed writes committed in 62.5–125 ns. The software changes
were approximately 325–330 μs late. The enabled 5 ms first-lead vibrato
selected the CPU path and produced the same PCM as the CPU control.
Adding a 20 ms initial note hold keeps the 200 Hz cadence and gives the
runtime enough lead to admit the clip. The prepared list then delegates
all 48 changes. Its paired CPU control uses the same hold.

The CPU is parked in WAITIRQ at 337 of the 396 timed target edges.
The approximately 60 Hz vibrato accounts for the 59 active target edges
and the observed two-edge completions. Both policies see the same
parked-target counts in each pair.

The initial service dispatch costs more with the sequencer. The table
reports guest edges spent constructing the expected events, scheduling,
servicing the first turn, and servicing later turns. The initial term
includes preparing and admitting the private list if used. Each admitted
clip needs two `snd_update` calls for start and terminal reconciliation.

| Clip | Catalog | Schedule, CPU / enabled | Initial service, CPU / enabled | Later service, CPU / enabled |
| --- | ---: | ---: | ---: | ---: |
| Arpeggio | 89,582 | 64,541 / 64,541 | 7,893 / 175,884 | 525,681 / 9,419 |
| Vibrato | 20,608 | 37,568 / 37,568 | 7,893 / 138,025 | 280,233 / 9,419 |
| Vibrato, 5 ms first lead | 17,820 | 27,725 / 27,725 | 7,893 / 57,630 | 210,105 / 210,105 |
| Vibrato, 25 ms first lead | 19,903 | 27,725 / 27,725 | 7,893 / 127,321 | 210,105 / 9,419 |
| Glide | 26,555 | 30,008 / 30,008 | 7,893 / 127,990 | 214,488 / 9,419 |
| Pulse-width sweep | 26,399 | 30,010 / 30,010 | 7,893 / 127,990 | 214,488 / 9,419 |
| Tremolo | 21,754 | 37,568 / 37,568 | 7,893 / 138,025 | 280,233 / 9,419 |
| Tone to noise and release | 4,178 | 4,598 / 4,598 | 7,893 / 103,467 | 8,487 / 9,419 |

Catalog preparation is charged in both paths. The arpeggio and modulation
pairs have equal target timestamps and register values. Their PCM captures
share frame counts and sample phase. The audio checks measure the arpeggio's
tones, the glide's pitch rise, the pulse sweep's duty change, the tremolo's
low and high amplitude, and audible windows on both sides of the percussion
waveform change. The enabled glide rises from about 306 to 478 Hz, the pulse
sweep's positive-sample fraction moves from 77.9% to 22.2%, and the tremolo's
sample RMS spans 1,671–9,074. All captures begin quiet, sound on the left
voice, and end quiet after release. Write and cleanup timing can change
individual samples.

## Reproduce

Build the integrated library and machine, then run the matrix from the
repository root. An optional case name after the output directory runs one
pair for focused reproduction.

```sh
make build/libcons32.a build/cons32cc build/cons32-ld build/cons32-disk \
    build/libc.o build/libsnd.o build/kernel.c32n build/system.img
python3 tests/benchmarks/sequencer-sid.py build/sequencer-sid
cmp build/sequencer-sid/summary.tsv docs/research/sequencer-sid-catalog.tsv
cmp build/sequencer-sid/events.tsv docs/research/sequencer-sid-catalog-events.tsv
cmp build/sequencer-sid/audio.tsv docs/research/sequencer-sid-catalog-audio.tsv
```

The output includes stereo 44.1 kHz WAV for each path and
`catalog-sequencer.wav` with the enabled controls in benchmark order.
[Summary](sequencer-sid-catalog.tsv) · [Physical writes](sequencer-sid-catalog-events.tsv) ·
[Waveform observations](sequencer-sid-catalog-audio.tsv)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
