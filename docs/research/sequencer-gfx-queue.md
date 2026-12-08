<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# LIBGFX queue admission benchmark

The packaged LIBGFX submits immediate Blitter queues with a direct CPU write.
The private guarded sequencer trial took about 25,000 guest edges to return from
`gfx_queue_submit`, compared with 1,383 for the direct path. Both start the same
Blitter queue. The trial also takes about 20,000 extra edges from submit to drain
at each tested size.

## Reproduction

Run these commands from the feature checkout with the ABI 19 kernel and emulator.
The benchmark links one guest fixture against the packaged library and against a
private build of the same library with `GFX_SEQ_QUEUE_TRIAL=1` in its queue backend.
Both runs use the same kernel, system disk contents and guest ABI.

```sh
make build/cons32-mcp build/kernel.c32n build/cons32cc build/cons32-ld \
    build/cons32-disk build/system.img build/libc.o build/libgfx.o
sh tests/benchmarks/sequencer-gfx.sh > gfx-queue.tsv
```

The guest checks the queue count and result and every destination pixel plus the
right-hand neighbor of each 16 × 16 XOR fill. The guarded path must change one
channel generation and advance that channel past its MOVE. The direct path must
leave all generations intact. The script also exercises the guarded backend's
saturated-channel fallback, vblank queue behavior, present and close through the
graphics integration fixture. [Benchmark guest](../../tests/benchmarks/sequencer-gfx.c) ·
[Benchmark runner](../../tests/benchmarks/sequencer-gfx.sh)

## Observed guest edges

Each cell gives the three samples after warmup with the benchmark as the only
runnable guest task. Descriptor setup runs before timing. Submit measures through
return from `gfx_queue_submit(0)`. Drain measures through return from `BlitWait()`
using the same start. The measurement includes the guest timing calls.

| Descriptors | Direct submit | Guarded submit | Direct drain | Guarded drain |
| ---: | --- | --- | --- | --- |
| 1 | 1,383 / 1,383 / 1,383 | 25,045 / 25,045 / 25,045 | 5,361 / 5,361 / 5,361 | 25,566 / 25,566 / 25,566 |
| 8 | 1,383 / 1,383 / 1,383 | 24,963 / 26,748 / 24,963 | 9,198 / 9,198 / 9,198 | 29,824 / 31,609 / 29,824 |
| 64 | 1,383 / 1,383 / 1,383 | 24,963 / 24,963 / 25,476 | 49,518 / 49,518 / 49,518 | 69,428 / 69,428 / 69,941 |

The runner repeats the sweep with a same-priority runnable peer and reports its
completed increments at submit and drain. The scheduler phase changed the drain
interval across those samples and the guarded path showed no consistent gain in
peer work. The quiet samples establish the latency result. All 36 timed queues
passed the same pixel and status checks. The elapsed units are guest edges.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
