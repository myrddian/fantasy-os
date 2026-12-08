<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Background file streaming experiment

This experiment compares an ordinary background file producer with blocking
reads on the CONS-32 sequencer release. Both variants use the existing kernel
API. The private trial kernel can exercise the system-owned disk sequencer
without exposing a list or DMA API to the consumer.

## Workload

Each run reads the same 32 KiB FAT file, checks all 8,192 little-endian words
against an independently generated pattern, and emits a rolling checksum. The
consumer processes the output in order and publishes a progress counter after
each group of 16 verified words. Every topology uses this same consumer.

| Topology | File requests | Buffer lifetime |
| --- | --- | --- |
| Full | One ordinary `FileRead` | One 32 KiB buffer |
| Serial | One `FileReadAt` per chunk, then consume that chunk | One aligned buffer, reused |
| Pipeline | A producer calls `FileReadAt` and alternates its buffers while the foreground consumes the earlier chunk | Two aligned buffers, a slot stays full until verified and released |

The shell launches the consumer at interactive priority. The pipeline starts
its producer at the same priority using `TaskSpawnFn`. When a buffer is ready,
the consumer yields once before starting the verification loop if it can
offer the producer a free buffer. An empty-buffer wait yields until a fill
completes. The producer also yields after publishing a chunk or when both
buffers are occupied. The benchmark uses the guest's ordinary scheduling and
file ownership mechanisms.

Buffer allocation is outside the timed operation. The pipeline's task creation,
handoffs and join are inside it. Allocation figures describe data buffers
rounded to pages. The worker uses one additional heap page plus its normal
task context. The host delivers the start mailbox at a defined offset in the
kernel timer's 160,000-edge period. The raw results show timer phase at the
first measured edge, accounting for the guest's mailbox reply latency.

## What the trace proves

- Elapsed edges cover the entire guest operation including consumer work.
  First-read and longest-read figures are API return latencies. Read windows
  can overlap consumer work, so they cannot be added to the whole-run time.
- Empty-buffer probe edges include the cost of taking the two guest timestamps
  around each probe. Empty yields count actual waits. The visible workload is
  the progress of verified words, which is identical in total across runs.
- A progress update counts toward pending-read overlap when it occurs on the
  consumer task while the producer has a file call outstanding. The operation
  may be suspended or executing kernel code between disk requests.
- The observer separately counts group progress during a live disk sequencer
  job and physical list OK replies while the consumer task is in its compute
  region. The former includes an admitted job waiting on the medium. A trial
  can therefore show pending-read overlap without simultaneous bus service.
- The observer counts the disk controller's BUSY → COMPLETE transitions and
  hashes their ordered LBAs. Matched policy pairs have the same read call
  count, controller completion count and LBA sequence fingerprint. The trial
  must also report 64 distinct physical sector LBAs with DONE and progress 128,
  and exactly 8,192 successful word reads plus 8,192 writes to the exact
  expected buffers. Each byte of the observed list transfers follows the
  generated payload. The benchmark fails if a trial silently falls back on a
  data sector.
- The raw consumer-window retire columns count microwords under its current
  task and compute flags. Nearby interrupt handling may contribute to those
  counts. Words verified are the useful-work measure.

## Results

Native ordinary blocking `FileRead` finishes the whole operation fastest,
at 1,591,777 edges, or 99.49 ms at the guest clock. Serial 8 KiB reads return the
first chunk in 84,778 edges, 59.7% earlier than the full read.
They take 8.8% longer overall and require 8 KiB of data memory instead of 32 KiB.
Serial 4 KiB goes to 64,098 edges for the first read return with a longer
total. It is possible to choose a smaller buffer for initial latency with
ordinary file calls.

A second task raises both elapsed time and retired work over the corresponding
serial chunks for every measured phase and chunk size. With 4 KiB buffers at
the 16,000-edge launch phase, native pipelining adds 5.4% to native serial
time, and the trial pipeline takes 28.6% longer than the native pipeline.
Both pipelines return their first chunk later than the corresponding serial
mode. Each trial physically transferred all 64 file sectors, with no fallbacks.

### End-to-end cost at the 16,000-edge launch phase

The chunk size for the full row controls the consumer's grouping. Its one
file request reads the full 32 KiB.

| Policy | Topology | Chunk B | Elapsed edges | First read return | Longest read | Retired microwords | Disk completions |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| native | full | 4,096 | 1,591,777 | 210,575 | 210,268 | 909,395 | 65 |
| native | serial | 4,096 | 1,924,699 | 64,098 | 71,558 | 1,110,983 | 72 |
| native | pipeline | 4,096 | 2,028,566 | 91,563 | 232,485 | 1,173,568 | 72 |
| native | serial | 1,024 | 3,069,874 | 48,588 | 56,696 | 1,804,349 | 96 |
| native | pipeline | 1,024 | 3,301,854 | 76,053 | 101,823 | 1,943,615 | 96 |
| native | serial | 8,192 | 1,732,128 | 84,778 | 90,123 | 994,422 | 68 |
| native | pipeline | 8,192 | 1,816,564 | 112,167 | 251,025 | 1,045,288 | 68 |
| trial | full | 4,096 | 2,150,173 | 768,438 | 768,131 | 1,291,890 | 65 |
| trial | serial | 4,096 | 2,482,558 | 133,004 | 140,496 | 1,493,177 | 72 |
| trial | pipeline | 4,096 | 2,609,344 | 165,297 | 301,983 | 1,569,689 | 72 |
| trial | serial | 1,024 | 3,627,706 | 65,792 | 73,813 | 2,186,521 | 96 |
| trial | pipeline | 1,024 | 3,876,219 | 93,407 | 119,744 | 2,335,951 | 96 |
| trial | serial | 8,192 | 2,291,747 | 224,399 | 231,556 | 1,377,645 | 68 |
| trial | pipeline | 8,192 | 2,385,853 | 255,437 | 551,760 | 1,434,668 | 68 |

Smaller requests repeat the directory-sector read. The controller completes
65 operations for the full read and 68, 72 or 96 when the data is requested
in 8 KiB, 4 KiB or 1 KiB chunks. For each topology and launch phase, native
and trial see the same ordered controller LBA fingerprint. All output
checksums are `4c8425c5`. The trials have the same 64 distinct data-sector
LBA fingerprint `0e990485` and complete the expected word traffic.

### Foreground progress during a 4 KiB pipeline

| Policy | Timer phase | Elapsed edges | Words with read pending | Words with disk job active | List replies in compute window |
| --- | ---: | ---: | ---: | ---: | ---: |
| native | 16,000 | 2,028,566 | 3,712 | 0 | 0 |
| native | 80,000 | 2,031,145 | 2,800 | 0 | 0 |
| native | 144,000 | 2,033,295 | 2,784 | 0 | 0 |
| trial | 16,000 | 2,609,344 | 1,872 | 0 | 0 |
| trial | 80,000 | 2,592,978 | 6,512 | 0 | 0 |
| trial | 144,000 | 2,592,037 | 6,528 | 0 | 0 |

The foreground makes verifiable progress while the producer has a call
outstanding on both policies. At two offsets the trial processes about
80% of the file's words in that sense. Across all trial variants, no
verified group completes with an admitted disk job active and no physical
list reply occurs in the consumer compute window. The single-sector
sequencer driver therefore provides no useful bus overlap for this pipeline.
The measurements support retaining the existing native default. A future
asynchronous storage claim would need to make physical producer progress
during consumer work visible under the same controls.


## Reproduction

Run at the root of the sequencer release or this benchmark worktree. The
measured production source matches merge commit
`a28ee4db410a90e1783b4a65fe9fc23b8cf5447c`. The run uses deterministic guest edges with scalar bus observation.
Host wall time and FPGA throughput are outside the measurement.

```sh
make build/libcons32.a build/cons32cc build/cons32-ld build/cons32-disk \
    build/libc.o build/system.img build/kernel.c32n build/kernel-seq-bench.c32n
sh tests/benchmarks/sequencer-stream.sh build/seqstreambench > stream-results.tsv
```

The script builds one guest program and disk image, then runs the matrix against
both kernels and verifies controller metadata parity. [Raw trace rows](sequencer-background-file.tsv) ·
[Original sequencer qualification](sequencer-bench.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
