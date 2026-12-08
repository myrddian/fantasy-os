<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Live MOD effects with timed sample lists

LIBSND plays the original MOD on native sample channels. It interprets tracker rows ahead,
packs up to 16 ticks into a private list, and sleeps while the sample device applies their
ordered register changes at the tracker deadlines. The scalar backend still handles initial
dispatch, the final stop and any remainder after admission or execution fails. The sample
arena and public MOD play, pause, resume, jump and position calls are shared by both paths.
[Device contract](../../spec/devices/mmio-v12-sample.md) · [LIBSND ABI](../../spec/abi/libsnd-v1.md)

## Matched CPU comparison

Both runs of each score use the same MOD file, kernel, sound device and six-second
96,000,000-edge capture. One library build disables sample list policy. The capture counts the
whole guest, including preparing, submitting and closing each list during playback. Loading
the MOD and uploading its sample data finish before the window. The capture runner records its
own service markers in both cases. Neither mode uses pre-mixed PCM or STREAM.

The benchmark drives the LIBSND service loop without a keyboard polling workload. The interactive
`MODPLAY`, `COPPER`, and sample-effect example cap their waits at 20 ms to keep input responsive.

| MOD | CPU retired microwords | Timed-list retired microwords | Reduction | CPU service calls, scalar → timed | Committed ticks, timed / all |
| --- | ---: | ---: | ---: | ---: | ---: |
| Latch and Lantern | 5,087,630 | 4,312,421 | 15.2% | 318 → 22 | 316 / 318 |
| Copper Steps | 4,445,944 | 3,615,729 | 18.7% | 300 → 19 | 299 / 300 |

There were zero list faults across 39 submitted windows. Native MOD load and upload took about
64 ms for *Latch and Lantern* and 51 ms for *Copper Steps* in either mode. The first list started
about 19 ms after the first tick entered CPU service. Subsequent list preparation and the
CPU's first-tick and final-transport work are included in the reported retirement counts.
[Raw counters and PCM hashes](tracker-live-playback.tsv)

The host verifies that every committed packet is still pending on the preceding edge and
increments PROGRESS with the expected PC advance on its exact deadline. A comparison against
the scalar trace confirms the same musical deadlines and ordered register updates after
removing the scalar freeze-and-restore around staging writes and ignoring lane-status clears.
A separate Python sample mixer reproduces every sample of all four stereo captures from their
recorded commits. The WAV bytes can differ between the two paths because scalar stores can
span multiple mixed frames and the timed packet applies them together. The independent
reference checks each path using its own application edges.

*Latch and Lantern* is an effect-coverage fixture with abrupt pitch and tempo changes.
For listening, the generator's `--listening` option keeps the same tracker itinerary and
uses softer instruments, lighter percussion, and less dissonant harmony. The comparison
above uses the default fixture.

*Harbour Lights* is a separate four-bar musical cue with a lead, bass, chord stabs, and
percussion. Its slides, vibrato, arpeggio, and timed percussion are part of the arrangement.
It played 251 of 253 tracker ticks through timed lists with zero list faults. The same
six-second measurement retired 3,970,292 microwords on the scalar path and 3,386,875
on the list path, a 14.7% reduction. To generate and capture the cue, use the same build
as below and run:

```sh
python3 tests/benchmarks/tracker-bench-score.py build/harbour-lights/source --harbour-lights
sh tests/benchmarks/tracker-bench.sh build/harbour-lights/cpu build/harbour-lights/source/score.mod cpu
sh tests/benchmarks/tracker-bench.sh build/harbour-lights/list build/harbour-lights/source/score.mod list
```

## Reproduce

```sh
make build/libcons32.a build/cons32cc build/cons32-ld build/cons32-disk \
    build/libc.o build/libsnd.o build/libsnd-mod-cpu.o build/kernel.c32n build/system.img build/test.mod
sh tests/benchmarks/tracker-live.sh build/tracker-live
```

The runner writes four WAVs and per-mode tables, ordered register traces, service markers,
and committed batch ledgers. The host's `sequencer_state` exposes each job's PC, wait condition,
progress and terminal status. The benchmark measures the C reference emulator. The local
atomic update still needs RTL timing and resource validation on an FPGA implementation.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
