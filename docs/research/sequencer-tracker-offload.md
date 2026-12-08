<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Native MOD tracker events and sequencer targets

This trace describes the sequencer before native sample-channel batches were added.
For the live implementation and matched CPU measurements, see [Live MOD playback](tracker-live-playback.md).

## Which engine produces the sound

LIBSND's MOD interpreter advances its order, row and tick on the CPU. The
hardware sample channels play, loop and mix the instruments. MOD arpeggio,
pitch slides and vibrato change a sample channel's playback RATE. Volume
effects change its VOLUME. A new note can write STOP, four sample segment words, RATE, VOLUME,
PAN, and PLAY in order. A staged segment change can temporarily set RATE to
zero while replacing its pending fields. [MOD dispatch](../../system/libsnd/mod_tick.c) ·
[Effects](../../system/libsnd/mod_effects.c) · [Sample backend](../../system/libsnd/backend.c)

V1 `WAIT` modes 5 and 6 reserve one timed write to an owned synth voice word
at `F005B400 + 64 × voice`. MOD instrument traffic uses the distinct native
sample channel bank at `F005B100 + 64 × channel`. A list MOVE to those
sample channel registers is refused. The volume and pitch effects use
different hardware endpoints from the SID-style LIBSND catalog. As defined,
one reservation can serve at most one word at a specified mixed sample,
with at least 16 edges between successive timed releases. Multichannel
note starts and other same-tick groups have ordered side effects that
a sequence of individual reservations would have to preserve even with
a broader endpoint allowlist. [MOVE validation](../../hardware/cpu/list_ranges.c) ·
[Timed WAIT contract](../../spec/devices/mmio-v12.md#wait-and-timing)

## Trace method

The baseline exercises the native LIBSND MOD API with the original
four-channel *Latch and Lantern* score and a six-second prefix of bundled
music *Copper Steps*. The guest service ledger records the
intended deadline and the scalar trace records each successful physical
write to the sample channel bank. The analyzer joins writes on update ID,
keeps calls that issued no writes, and verifies the deadlines against an
independent score itinerary using rational BPM intervals for *Latch and
Lantern*. Its row and tick labels come from that itinerary. Multiple
writes in a group share the tracker deadline. They can commit on different
edges and across different mixer sample counts. The READY span measures
first to last committed store. The trace records the sample counter before
each commit edge. [Analyzer](../../tests/benchmarks/tracker-offload.py) ·
[Score generator](../../tests/benchmarks/tracker-bench-score.py)

The second count drops only RATE, VOLUME and PAN stores whose value equals
the previous observed value at the same address. The current `mod_tune`
already avoids calling the backend when rate and output volume are
unchanged. The backend writes all three tuning fields when it runs. The
repeat filter keeps first observations and all CONTROL and segment writes.
PLAY can reset sample position, and identical segment values can still
affect the staged state. The reduced count measures a set of candidate
firmware store reductions. A CPU savings measurement would require an
implemented change and a matched trace and audio comparison.
[Tune dispatch](../../system/libsnd/mod_channels.c) ·
[Native sample-channel semantics](../../hardware/devices/sound_channel.c)

## Observed groups

| Writes per service | Latch and Lantern | After filtering | Copper Steps | After filtering |
| --- | ---: | ---: | ---: | ---: |
| Zero | 216 | 216 | 161 | 161 |
| One | 0 | 52 | 0 | 125 |
| Two or more | 102 | 50 | 139 | 14 |
| Total writes | 901 | 612 | 732 | 378 |
| Peak writes in one service | 39 | 36 | 39 | 37 |

Over 318 services, *Latch and Lantern* commits 150 CONTROL writes, 73 to
each of the four segment fields, and 153 each to RATE, VOLUME and PAN. The
filter drops 40 RATE, 100 VOLUME and 149 PAN repeats, or 32.1% of its
sample register writes. Over 300 services, *Copper Steps* commits 70
CONTROL writes, 35 to each segment field and 174 to each tuning field.
The filter drops 63 RATE, 121 VOLUME and 170 PAN repeats there, or 48.4%.
The effects apply their writes to the native sample bank. V1 can directly
target zero of those writes. [Native sample banks](../../spec/devices/mmio-v12.md) ·
[Latch and Lantern trace](sequencer-tracker-offload.tsv) ·
[Copper Steps trace](sequencer-tracker-offload-copper.tsv)

26 *Latch and Lantern* groups touch multiple channels and 40 span more than
one observed mixer sample count. For *Copper Steps* the corresponding
counts are 14 and 47. At the opening test score arpeggio's first repeat
tick, order 0 row 1 tick 1, the CPU commits three fields over 32 edges.
Only RATE changes. The two pitch slides in the following row's first
repeat tick commit six fields on two channels and leave two RATE changes
after filtering. The first portamento-plus-volume-slide repeat tick in
order 0 row 5 leaves one RATE and one VOLUME change on the same channel.
The retrigger at order 0 row 7 tick 2 still needs six writes after filtering,
including both CONTROL writes and all four segment words. The largest
group is order 0 row 16 tick 0 with 39 writes across four channels and
20,747 edges from its first to last commit. That sample counter advances
58 times during the group. These are effects of the native CPU playback
schedule on this fixture. [Per-service evidence](sequencer-tracker-offload.tsv)

## Implication for offload

The PCM ingress experiment exercises a different point in the audio path.
`STREAM` consumes stereo 16-bit words prepared before their playback
deadline. Downstream timed playback can verify exact samples, refill
service and CPU work without running the tracker in that interval.
Preparing or mixing those words is separate work. A direct tracker
offload would need a device contract for the sample channels and for
preserving the effect and latch ordering of each multiword update.
[PCM input contract](../../spec/devices/mmio-v12.md#pcm-ingress)

## Reproduction

Generate the CPU captures with the commands in the [tracker benchmark](libsnd-tracker-effects.md#reproduction).
Then reproduce both per-service tables. `--summary PATH` also writes the
group and register totals as JSON.

```sh
python3 tests/benchmarks/tracker-offload.py \
    build/tracker-bench/cpu-tracker-updates.tsv build/tracker-bench/cpu-tracker-writes.tsv \
    --itinerary build/tracker-bench/expected-services.tsv > /tmp/tracker-offload.tsv
python3 tests/benchmarks/tracker-offload.py \
    build/tracker-bench-copper/cpu-tracker-updates.tsv build/tracker-bench-copper/cpu-tracker-writes.tsv \
    > /tmp/tracker-offload-copper.tsv
cmp /tmp/tracker-offload.tsv docs/research/sequencer-tracker-offload.tsv
cmp /tmp/tracker-offload-copper.tsv docs/research/sequencer-tracker-offload-copper.tsv
```

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
