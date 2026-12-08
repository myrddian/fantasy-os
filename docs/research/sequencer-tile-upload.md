<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Background tile uploads on CONS-32

Prepared tile uploads can move work out of a frame-critical CPU interval.
In this fixture, a prepared 64 KiB list and the same foreground computation
finished together 27% sooner than the serial native `MOVEW` path. Preparing
a fresh job and copying its data into kernel-owned storage reversed the result.
The 1 KiB upload favored native `MOVEW` even with the list already prepared.

## Workload

An ordinary guest acquires graphics and writes 1, 16 or 64 KiB of data to tile
RAM at `F0200000`. Its foreground work does 4,096 identical updates to a rolling
digest in each matched pair. The ALU-heavy case mixes the loop index. The
memory-heavy case reads the same 128-word working set repeatedly. Machine code,
instruction fetch and interrupts are active in both. The guest checks every tile
word, the following sentinel and both return digests. The launcher compares
the work and tile digests between the two paths.

The CPU path runs native `MOVEW` and then the workload. The prepared list runs
`WAIT edge`, `COPY` to tile RAM, and `END`. The guest runs the workload after
the common target edge and waits for DONE if the copy still has work. The list
belongs to a private `SeqOpen` job with a graphics claim and dedicated data.
The measured fixture has the text display active and leaves the tile renderer
idle. This isolates upload service and avoids an unrelated live tile lock.

The joint measurement begins at the guest's first timing observation after
the target and ends when both the copy and the digest have finished. Timing
probes and the list's status and completion calls are included. Before and
after progress reads bracket the foreground loop and their own overhead.
A short prefix of a prepared copy can commit before the first observation.
The raw rows include that prefix and the start lateness. The fixed lead used
to align the paths and the final output verification lie outside this window.

The setup figure measures job admission, data allocation and initialization,
and the native `MOVEW` into kernel-owned list data where applicable. Source
generation is common and happens before the start mailbox. The charge ratio
adds measured setup and joint edges, with the artificial wait excluded from
each path. Cleanup and verification are outside both measurements.

## Results

| Upload | Foreground | Native joint edges | Prepared list joint edges | Change | List/native with setup charged | Words committed between status samples |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 1 KiB | ALU-heavy | 206,934 | 210,730 | +1.8% | 1.60× | 100 |
| 1 KiB | Memory-heavy | 260,183 | 263,945 | +1.4% | 1.48× | 100 |
| 16 KiB | ALU-heavy | 252,993 | 218,277 | −13.7% | 2.23× | 3,941 |
| 16 KiB | Memory-heavy | 306,243 | 271,417 | −11.4% | 2.02× | 3,941 |
| 64 KiB | ALU-heavy | 396,467 | 286,342 | −27.8% | 3.43× | 6,486 |
| 64 KiB | Memory-heavy | 449,718 | 327,304 | −27.2% | 3.12× | 8,535 |

The sequencer makes useful progress while the guest computes. The foreground
loop itself takes longer with a copy active, by around 7,100 edges at 16 KiB
and 14,200 edges at 64 KiB in these runs. The overlap still cuts the joint
time for those sizes. A 64 KiB upload submitted fresh costs about 1.08 million
setup edges, dominated by the measured allocation and staging path as a whole.
The experiment supports native upload for a synchronous call that starts with
ordinary RAM bytes. The prepared list is useful when setup can happen earlier
and the remaining upload shares a time window with independent CPU work. It
does not establish a deadline for normal grants under a saturated CPU bus.
[Raw guest measurements](sequencer-tile-upload.tsv)

## Reproduce

Run from the repository root with the sequencer runtime merged at `a28ee4d`.
The script installs a benchmark guest on a private copy of the system image.

```sh
make build/cons32cc build/cons32-ld build/cons32-disk build/cons32-mcp \
    build/libc.o build/system.img build/kernel.c32n
python3 tests/benchmarks/sequencer-upload.py > upload-results.tsv
cmp upload-results.tsv docs/research/sequencer-tile-upload.tsv
```

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
