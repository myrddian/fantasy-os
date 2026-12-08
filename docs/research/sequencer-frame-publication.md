<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Frame-timed scene palette publication

A prepared COPY/PUBLISH bank completes stage arming 1,666 guest edges after
launch. A CPU palette update from prepared RAM is ready after 6 edges for
one word and 2,556 edges for 256 words. The two readiness times meet at 167
words in this fixture. At 168 words the stage arms 10 edges sooner than the
last CPU store. Both paths make the expected pixels visible on the same blank
when submitted 8,192 edges ahead.

## Matched scene updates

The scene contains a row with all 256 indexed colors. The rest of the scene
uses palette entry zero. Each frame changes the first N palette entries.
The whole-bank case changes all palette entries and writes 72 unchanged
presentation, glyph and region words. It compares the same output as the
256-word case with all 328 words explicitly written by both paths.

The CPU runs a contiguous RAM-to-MMIO microprogram and updates only the
selected range. The whole-bank CPU case runs that program for each of four
contiguous MMIO ranges. The sequencer uses a three-pair COPY, PUBLISH, END
list with one descriptor and 328 data words for every frame. V1 requires
coverage of all stage words for each publication. The fixture prepares the
values in RAM before the launch, installs the initial channel configuration
before measuring, and counts the real CPU MMIO START, list and descriptor
reads, and physical destination replies after launch. Setting up the list and
copy loop operands happens outside the measured launch. Both paths have the
same ALU increment loop as background work, no other active device jobs and
ordinary machine clocks.

Each row runs 12 consecutive 640 × 480 frames and 3,200,000 guest edges.
The fixture compares every composed pixel immediately before the target
blank and again on it. The old frame persists through E−1 on both paths.
The CPU's new working words or the sequencer's complete bank appear on E.
The fixture checks the publication event for every COPY/PUBLISH frame.

| CPU words written | CPU last write ready | Stage armed | CPU background edges used per frame | Stage background edges used per frame |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 6 | 1,666 | 11 | 3 |
| 4 | 36 | 1,666 | 41 | 3 |
| 16 | 156 | 1,666 | 161 | 3 |
| 64 | 636 | 1,666 | 641 | 3 |
| 128 | 1,276 | 1,666 | 1,281 | 3 |
| 160 | 1,596 | 1,666 | 1,601 | 3 |
| 166 | 1,656 | 1,666 | 1,661 | 3 |
| 167 | 1,666 | 1,666 | 1,671 | 3 |
| 168 | 1,676 | 1,666 | 1,681 | 3 |
| 192 | 1,916 | 1,666 | 1,921 | 3 |
| 256 | 2,556 | 1,666 | 2,561 | 3 |
| 328 | 3,207 | 1,666 | 3,212 | 3 |

Ready edges are relative to launch. CPU background edges used are the loss
of one-per-edge increments from the fixed-duration window. The stage costs
one CPU START and uses 336 sequencer reads and 328 stage writes through arm
per frame. Its unchanged bank overhead is the same for a one-color update
and a full-palette update. It recovers 8 background edges in the one-word
case, 2,558 at 256 words and 3,209 for the whole-bank CPU comparison.
[Raw matrix](sequencer-frame-publication.tsv)

## Timing at vertical blank

The exact cutoff probe changes one palette word in both paths and verifies
the full old and new pictures. The complete stage arms on E−1 when launched
1,667 edges before blank E. Shifting that launch one edge later still
finishes all 328 writes, but the PUBLISH command reaches its decision on E
and returns LATE. The old frame remains visible. The CPU write succeeds
when READY coincides with E because device writes precede ordinary latching
on that edge. A CPU launch one edge later leaves the old pixel for this blank.

| Path | Launch lead, edges | Writes complete by blank | New output at target blank | Sequencer error |
| --- | ---: | ---: | --- | --- |
| Stage | 1,667 | 328 | Yes | None |
| Stage | 1,666 | 328 | No | LATE |
| CPU | 6 | 1 | Yes | None |
| CPU | 5 | 0 | No | No list |

These results separate guest CPU work from how soon a prepared update can
become eligible for a target blank. The readiness crossover applies to this
contiguous CPU microprogram with no competing bus traffic. Stage service
uses normal bus opportunities and depends on the preceding CPU workload.
Guest setup, native block-instruction setup and host frame rendering time
are outside this comparison. [Raw deadline probes](sequencer-frame-deadline.tsv) ·
[Publication contract](../../spec/devices/mmio-v12.md#vertical-blank-publication)

## Reproduce

Run at the repository root with the ABI 19 C reference model. The benchmark
uses the same `cons32_machine_step` and `cons32_machine_run` paths as the
emulator. The measurements are deterministic guest edges.

```sh
make build/libcons32.a
sh tests/benchmarks/sequencer-present.sh
cmp build/sequencer-present/matrix.tsv docs/research/sequencer-frame-publication.tsv
cmp build/sequencer-present/deadline.tsv docs/research/sequencer-frame-deadline.tsv
```

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
