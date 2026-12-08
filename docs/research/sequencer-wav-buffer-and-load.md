<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# WAV read-ahead and guest CPU load

The experiments use the same generated, sector-aligned 12-second stereo WAV
as the initial playback investigation. Each completed run matches all
529,200 stereo S16 frames at 44,100 Hz, including the master's gain. All six
completed captures have FNV `d4587731` and PCM SHA-256 `f7e26fefe7a0a4bd5f3e65340ab244c305af6783b88bcfac4b14b40543cb4dcd`.
The production code is from merge `a28ee4d`. Disk access goes through the
guest's regular FAT `FileReadAt`, and all timings use its 16 MHz clock.
[Initial WAV qualification](sequencer-wav-streaming.md)

## Read-ahead with a 32 KiB ring

The player sends the mixer 8 KiB at a time. The controls read one 8 KiB
chunk from the file for each publication. The original policy starts
a refill when the ring falls to half capacity. The earlier trigger
starts at the same point at which a fresh 8 KiB slice fits, at three
quarters capacity. Both controls underrun on both disk backends.

| Disk | Refill trigger | First missing frame | Observed PCM underruns | Prior refill ms |
| --- | --- | --- | --- | --- |
| native | default | 12,288 | 7 | 57.44 |
| native | early | 12,288 | 7 | 57.44 |
| trial | default | 8,192 | 8 | 66.05 |
| trial | early | 8,192 | 7 | 66.05 |

In every failed case the guest is RUNNING with a file read outstanding,
the published tail equals the first missing frame, and the PCM underrun
counter has advanced. The prior refills took longer than 46.44 ms of
audio per 8 KiB publication.

Read-ahead uses the earlier trigger and one 32 KiB staging extent for
four 8 KiB publications. It first publishes two slices and retains the
other two in staging. A fresh `FileReadAt` runs only when the cache runs out.
The stage slices retain the same checked `MOVEW` into the private PCM ring
used by the controls. Total audio data buffers are 64 KiB, made up of a
32 KiB ring plus 32 KiB staging. The controls use 40 KiB of data buffers.
The previous smallest passing native case used 80 KiB.

| Disk | Startup ms | File calls | Block-fill worst ms | Minimum RAM reserve | List DONE playing |
| --- | --- | --- | --- | --- | --- |
| native | 153.74 | 65 | 92.43 | 1,732 frames (39.27 ms) | 0 |
| trial | 189.47 | 65 | 127.55 | 201 frames (4.56 ms) | 4,070 |

Both read-ahead paths make 65 payload file calls, complete 4,135 physical
data-sector operations, and publish 257 slices after the two prefill
slices. Their 64 ring wraps all produce exact output. A complete
one-request-per-8-KiB policy would require 259 file calls. One 32 KiB
extent supplies 185.76 ms of audio and makes four publications pay
once for the file API's full FAT-chain validation and prefix walk.
This measurement combines fewer file calls and greater staging reserve.
It assigns no individual clock cost to validation, prefix walking,
transfer or scheduling. [File read and validation](../../kernel/file.c) ·
[Offset traversal](../../kernel/chain.c)

The trial's minimum observed RAM reserve is only 201 frames. That value
excludes samples already held by the 256-word hardware FIFO and comes
from the producer status read before tail publication. It is a sampled
reserve on this file and schedule. Native disk gives more reserve and
earlier playback with the same audio data buffers.

## Playback with periodic guest CPU work

The second experiment keeps a 128 KiB ring, 32 KiB staging and the
original half-ring refill trigger. The loaded run starts a task at the
same interactive priority as the player. Its first release is after the
initial PCM publication. It computes a checksum over 4,096 generated
words every 100 ms for 120 jobs. Jobs wait using the guest scheduler and
have a 100 ms relative deadline. The measured response includes release
and scheduling latency. This CPU task performs no disk or sound calls.
Controls run the same streaming producer without the extra task.

Both loaded policies complete all 120 jobs with checksum `b3716995`,
zero CPU job deadline misses, and exact PCM with zero audio underruns.
The payload disk-controller work is 4,135 sector completions for each
policy in both load conditions. Trial disk transfers 4,134 sectors via
the list engine and 4,006 of those after the prefill. PCM replies overlap
physical read windows on both backends.

| Disk | Guest CPU load | Worst refill ms | Chunk interval slack ms | Min RAM reserve, frames | Checksum jobs / deadline misses | Worst job ms | Retired microwords |
| --- | --- | --- | --- | --- | --- | --- | --- |
| native | None | 95.94 | 89.82 | 11,824 | 0 / 0 | — | 56,765,209 |
| native | 120 jobs | 118.02 | 67.74 | 10,473 | 120 / 0 | 39.12 | 76,216,486 |
| trial | None | 131.18 | 54.58 | 10,309 | 0 / 0 | — | 80,829,047 |
| trial | 120 jobs | 164.23 | 21.53 | 8,769 | 120 / 0 | 27.41 | 100,296,522 |

Reading and publishing a full 32 KiB chunk has a 185.76 ms chunk
interval. The slack column subtracts the measured worst service
from this interval. A burst can also consume buffered reserve, and
the smallest observed RAM reserve is reported separately. The native
backend has a shorter worst refill and more RAM reserve under this
load. The trial's checksum task has a shorter measured worst response.
These whole-machine timings include CPU memory access, locking and
interrupt work at the tested priority, release period and scheduler
phase.

## Reproduction

```sh
make build/libcons32.a build/cons32cc build/cons32-ld build/cons32-disk \
    build/libc.o build/system.img build/kernel.c32n build/kernel-seq-bench.c32n
sh tests/benchmarks/sequencer-wav-experiments.sh build/seqwav-experiments
```

The script reuses one generated disk image across ten cases. It writes
`status.tsv`, completed-run summaries, per-refill logs, playable captures
and diagnostics for measured underruns. The capture verifier checks
each output sample and cadence. The host validates the file and PCM
paths separately: offsets, read sizes and controller counts must
reconcile, and every trial sector must show both physical word copies
and sector DONE. An independent checksum oracle verifies the completed
CPU jobs. The original fixture and this extension instrument slightly
different guest code, so compare the same-build controls here for small
clock differences. [Completed summaries](sequencer-wav-buffer-and-load.tsv) ·
[Per-refill timings](sequencer-wav-buffer-and-load-refills.tsv) · [Underrun diagnostics](sequencer-wav-buffer-and-load-failures.tsv)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
