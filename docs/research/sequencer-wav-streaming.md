<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Streaming a WAV from the CONS-32 disk

The experiment plays a 12-second uncompressed PCM WAV from the guest's FAT
volume. The source is a generated stereo melody at 44,100 Hz with signed 16-bit
samples. It contains 529,200 frames, 2,116,800 payload bytes and a playback
rate of 176,400 bytes per second. The results describe the modeled disk and
guest clock. They leave host desktop and physical FPGA performance open.

## Playback path

The test creates two valid RIFF layouts containing the same music. The
conventional WAV starts its PCM payload at byte 44. The other uses a JUNK
chunk to place its payload at the next sector boundary, byte 512. Python
`wave` validates the source files. The guest parses RIFF and fmt and reads
the audio using ordinary `FileReadAt` from `/STREAM.WAV`.

Both disk policies fill the same 32 KiB program-owned staging run. The
guest uses a checked native `MOVEW` to transfer each staging chunk to a
128 KiB PCM ring. The ring's allocation belongs to its STREAM job, so the
file driver's direct destination pin does not cover it. The staging copy
is part of both measured service paths. The packaged kernel uses native
disk handling. The existing private kernel trial selects the kernel-owned
sector sequencer when each destination and sector are eligible. The guest
uses the private sound jobs only to compare the same PCM output path.

Two chunks, 16,384 stereo frames or 64 KiB, are prepared before publishing
the first tail. That represents 371.5 ms of audio. While playing, the
producer reads another chunk when available ring data drops to half the
ring and takes a 10 ms guest scheduler sleep in between checks when the
ring is sufficiently full. Each chunk adds up to 8,192 frames, so a full
chunk represents 185.76 ms. Every refill uses the real FAT volume. The
producer advances the accepted tail only after the staging transfer.
`SeqFinish` closes the stream after the final partial chunk and the
fixture waits for DONE. Both native and trial sustain repeated refills
through 16 physical ring wraps in the main experiment.

The host drains the emulated audio output every 4,096 guest edges or
sooner, compares every left and right sample against the input and the
master's `255 / 256` gain, and writes a playable capture. It checks that
the first and last mixed frames span the expected sample cadence and that
the guest reports DONE with no PCM underrun. The capture removes sound
before the first frame and after the last frame. An audible frame is any
frame at the mixer whose two components do not both equal zero. The
generated signal begins with a nonzero frame.

## Timing and physical counters

Startup is from the host releasing the guest mailbox to the first audible
sample. It includes header I/O, sound ownership, ring allocation and
clearing, and both prefill chunks. Staging run allocation happens before
the mailbox release. The guest's initial publish timestamp describes the
return from that call; a mix edge may happen before the call returns.
The refill log records FileReadAt round-trip time and total service
through staging and publish, including the ring status probes. Refill
time excludes background waits for sufficiently low ring occupancy.

The host observes scalar edges during the marked payload file calls and
batches other edges. It counts physical disk-controller BUSY → COMPLETE
transitions in the FAT data region, plus sequencer DONE at the last RAM
write of each transferred sector and PCM word replies in the same file
windows. Disk data transfers are checked against exact counts computed
from the logged file offsets and read lengths. The reference layout
contains the WAV in the root directory, so file lookup reads the
separate root region. A conventional payload can touch the same sector
twice across adjacent operations because its boundaries are not aligned.
Head and tail partial sectors use the CPU bounce path.

Ring reserve is the lowest observed queued frames after staging a live
refill and before its new publish. FIFO minima are host samples, not
edgewise bounds. The results distinguish the minimum with more than 256
frames left from the corresponding sample minimum including the final
drain. The exact audio comparison and guest underrun result establish
loss-free output for the measured runs.

## Results

### Completed playback

The four 32 KiB chunk runs and the aligned native 16 KiB chunk run played
all 529,200 exact frames with zero underruns. All five captures have
sample checksum `d4587731` and identical PCM byte payloads. The payload
SHA-256 is `f7e26fefe7a0a4bd5f3e65340ab244c305af6783b88bcfac4b14b40543cb4dcd`.
The stock WAV layout succeeds on both disk policies with the 128 KiB ring.

| Disk | Layout | Chunk KiB | Startup ms | First / last full read ms | Worst service ms | Minimum ring reserve, frames | Sampled FIFO minimum before drain |
| --- | --- | --- | --- | --- | --- | --- | --- |
| native | aligned | 32 | 300.94 | 64.21 / 90.91 | 95.92 | 11,850 | 224 |
| trial | aligned | 32 | 371.87 | 99.36 / 126.00 | 131.15 | 10,187 | 134 |
| native | standard | 32 | 302.39 | 64.82 / 91.60 | 96.61 | 11,735 | 255 |
| trial | standard | 32 | 372.12 | 99.51 / 126.15 | 131.30 | 10,192 | 134 |
| native | aligned | 16 | 234.64 | 58.49 / 86.03 | 88.63 | 3,853 | 255 |

A 32 KiB chunk covers 185.76 ms of audio. In the aligned comparison the
worst complete service leaves 89.84 ms of that interval with the native
driver and 54.61 ms with the disk trial. At the measured refill samples,
the queued reserve remains above 10,000 frames even in the slower
trial. The smallest sustained FIFO sample was 134. Samples during the
final drain reduced overall FIFO minima to 3–11 for the 128 KiB runs.

Guest whole-machine retired microwords for the aligned 128 KiB runs
were 56.75 million native and 80.81 million with the trial. The monitored
payload file calls occupied 5.02 s and 7.29 s respectively, including both
prefill chunks. These intervals overlap hardware playback and include
kernel work in the file path. The experiment uses the same PCM ring on
both runs, isolating the storage choice. The sound SRAM is 2 MiB and
this source alone is 2,116,800 bytes, so it exceeds a full resident
load even before any other sound allocation. [Device storage sizes](../../hardware/include/cons32_devices.h)

| Disk | Layout | Chunk KiB | Controller data DONE total / playing | List sector DONE total / playing | PCM replies in live read windows | Live refills |
| --- | --- | --- | --- | --- | --- | --- |
| native | aligned | 32 | 4,135 / 4,007 | 0 / 0 | 215,375 | 63 |
| trial | aligned | 32 | 4,135 / 4,007 | 4,134 / 4,006 | 312,558 | 63 |
| native | standard | 32 | 4,199 / 4,069 | 0 / 0 | 217,304 | 63 |
| trial | standard | 32 | 4,199 / 4,069 | 4,069 / 3,943 | 312,953 | 63 |
| native | aligned | 16 | 4,135 / 4,071 | 0 / 0 | 407,600 | 128 |

The packaged kernel and the trial physically complete identical data
sector counts at a given layout and chunk size. In the aligned 32 KiB
trial, 4,134 of 4,135 payload sector operations use the disk sequencer.
At byte 44, the 130 partial-sector operations use the CPU path and
4,069 sectors use the sequencer. Both storage paths allow PCM replies
during synchronous file calls. The sequencer can feed sound during disk
I/O even though giving disk transfers to its sector engine costs more in
this workload.

### Smaller ring probes

The 64 KiB ring with 16 KiB chunks cuts aligned native startup to
234.64 ms. Its worst service fits the 92.88 ms chunk cadence with
4.25 ms to spare. It performs 128 live refills and wraps 32 times.
The trial with the same buffers underruns 8.92 s into playback. Both
drivers underrun with a 32 KiB ring and 8 KiB chunks at this schedule.
For the failed runs, the producer was in `FileReadAt` with the
guest RUNNING, and its published tail equaled the first missing frame.

| Disk | Chunk KiB | First missing frame | Observed PCM underruns | Previous read ms | Previous complete refill ms |
| --- | --- | --- | --- | --- | --- |
| native | 8 | 12,288 (0.279 s) | 1 | 55.90 | 57.30 |
| trial | 8 | 8,192 (0.186 s) | 5 | 64.51 | 66.03 |
| trial | 16 | 393,216 (8.916 s) | 9 | 96.40 | 99.00 |

An 8 KiB chunk covers 46.44 ms. The observed prior services in those
failed runs took 57.30 ms and 66.03 ms, beyond the supply rate.
The smaller ring results apply to this workload and refill schedule.
Each call to `FileReadAt` validates the whole FAT chain, and
`chain_read` walks the chain again from the beginning to the requested
offset. The first and last full read times capture the increase over the
file. The benchmark leaves the individual costs of validation, lookup
and transfer unpartitioned. [FileReadAt implementation](../../kernel/file.c) ·
[Cluster traversal](../../kernel/chain.c)

Native disk supplies the better refill margin and startup in these
runs. The 64 KiB native case shows the lower startup tradeoff with a
much tighter service deadline, and the 128 KiB ring leaves more room
for variable read times. Packaged driver defaults are unchanged.


## Reproduction

The follow-up fixture adds refill-cache and CPU-worker telemetry. Its default mode
retains the playback setup below. The timings in this report are from the earlier
fixture. [Same-build experiment controls](sequencer-wav-buffer-and-load.md)

Run from the repository root on sequencer merge `a28ee4d` plus this benchmark.

```sh
make build/libcons32.a build/cons32cc build/cons32-ld build/cons32-disk \
    build/libc.o build/system.img build/kernel.c32n build/kernel-seq-bench.c32n
mkdir -p build/seqwav
sh tests/benchmarks/sequencer-wav.sh build/seqwav 32768 > build/seqwav/summary.tsv
```

The default 32 KiB chunk matrix covers both header layouts and disk policies.
Use a 16 KiB or 8 KiB chunk argument (`16384` or `8192`) to reproduce the
smaller rings. Run each of those policy probes separately. The verifier exits
with status 1 on the first audio mismatch and prints the physical underrun
counter, producer phase and last completed refill. The optional third argument selects `aligned` or
`standard` and the fourth selects `native` or `trial`. The script writes
each actual emulated WAV and each refill log under the results directory.
The raw result files in the repository capture guest metrics without
bundling generated sound or disk images.

[Run summaries](sequencer-wav-streaming.tsv) · [Per-refill data](sequencer-wav-streaming-refills.tsv) · [Underrun probes](sequencer-wav-streaming-failures.tsv)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
