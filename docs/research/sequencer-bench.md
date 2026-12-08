<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Sequencer backend benchmarks

The packaged kernel uses native `MOVEW` for eligible synchronous file reads and
console repaints. It keeps the two system sequencer backends in a private trial
kernel and exercises them through the existing calls. LIBSND keeps resident
samples on native sound channels and uses the sequencer for eligible timed synth
effects. A developer list can save CPU edges on bounded-buffer streaming and on
a full display stage. The selected emulator advances the combined fixture at
45.48 MHz median in the integrated test on this host. The default choices account
for the measured costs of staging resident clips and submitting synchronous jobs.

## Reproduction

The historical build uses commit `eb46875e8b344e37c06ee7ff81eb9b148d667f42` with
ABI 18. The feature build is the ADR 0032 delivery worktree based on
`a8cf7afd487f6f5f1ab663c3808f38557090689b`, with ABI 19. Build the historical
checkout separately and supply its root below. Run all throughput trials
serially on an otherwise quiet host. The measurement host was Apple M5 Max,
arm64 with 18 cores, macOS 26.6.2 (25G83), Apple Clang 21.0.0
(`clang-2100.4.1.1`), and Odin `dev-2026-06:285f6d87b`. Both sides use C
`-O2` and Odin `-o:speed`. Physical FPGA measurements remain open.

```sh
# In the archived baseline.
make build/libcons32.a build/cons32cc build/cons32-ld build/cons32-disk \
    build/libc.o build/libsnd.o build/kernel.c32n build/system.img

# In the feature worktree.
make build/libcons32.a build/kernel.c32n build/kernel-seq-bench.c32n \
    build/libsnd.o build/libsnd-seq-bench.o
sh tests/benchmarks/sequencer.sh "$baseline" build/seqbench trace > file-trace.tsv
sh tests/benchmarks/sequencer.sh "$baseline" build/seqbench av > av.tsv
sh tests/benchmarks/sequencer.sh "$baseline" build/seqbench snd > snd.tsv

# In each checkout, with its own kernel and images.
make bench-console bench-blocks test-emulator-performance
# Trace startup with the two benchmark executables built above.
build/seqbench/pre duel "$baseline/build/kernel.c32n" "$baseline/build/bench-soccer.img"
build/seqbench/post duel build/kernel.c32n build/bench-soccer.img
# With matching guests and distinct baseline/post emulator executables.
build/cons32-emulatorbench "$baseline/build/kernel.c32n" \
    "$baseline/build/bench-soccer.img" "$baseline/build/bench-panel.img"
```

The traces include exact physical bus counts and individual wall samples.
CPU busy edges count edges outside WAITIRQ and retired counts show completed
CPU microwords. The file trace interval includes `TimeEdges` calls and marker
handoff, so it is slightly wider than the guest-reported elapsed interval.
[File trace](sequencer-bench-file.tsv) · [Audio/video trials](sequencer-bench-av.tsv) ·
[Paired emulator optimization trials](sequencer-bench-av-quiet.tsv)

## Ordinary FileRead

The same ISA 6 guest binary and same FAT image run on both revisions. The guest
calls `FileRead` into an aligned, live nine-page allocation, validates every
copied byte and verifies the destination sentinels. Each case reports guest
elapsed edges from the same `TimeEdges` calls. The post native kernel performs
a checked, pinned, direct `MOVEW`. The post trial uses kernel-owned system COPY.
The 32 KiB case traverses clusters and completes exactly 64 sector copies.
The failed-admission case holds all four channels with dormant developer WAIT
lists, runs the same `FileRead`, and measures real `MOVEW` fallback.

| Request | Baseline edges / retired | Post native edges / retired | Post sequencer trial edges / retired | Trial sector DONE |
| --- | ---: | ---: | ---: | ---: |
| 73 B | 50,695 / 30,488 | 40,622 / 24,965 | 40,622 / 24,965 | 0 |
| 160 B | 51,981 / 31,310 | 41,927 / 25,787 | 41,927 / 25,787 | 0 |
| 512 B | 57,349 / 34,742 | 47,627 / 29,014 | 56,214 / 34,904 | 1 |
| 4 KiB | 170,827 / 103,998 | 65,722 / 40,823 | 135,159 / 88,412 | 8 |
| 32 KiB | 1,082,119 / 660,010 | 211,009 / 135,595 | 768,863 / 517,789 | 64 |
| 32 KiB, runnable worker | 1,082,605 / 660,310 | 211,130 / 135,670 | 776,973 / 522,814 | 64 |
| 32 KiB, unaligned | 2,394,120 / 1,525,235 | 2,148,003 / 1,336,082 | 2,148,003 / 1,336,082 | 0 |

The 32 KiB results all hash to `27db45c5`. The trial physically reads 8,192
disk words and writes 8,192 RAM words. It reduces elapsed edges by
28.9% and retired CPU microwords by 21.5% compared with the historical path.
Native `MOVEW` saves 80.5% of elapsed edges and
79.5% of retired microwords compared with baseline.
It also saves 72.6% of elapsed edges compared with the trial,
with no crossover between 512 B and 32 KiB. When all trial channels are retained,
fallback completes in 339,892 edges with 212,923 retired microwords,
including failed admissions per sector. The bench worker runs during warmup,
and its count stays at zero during the synchronous operation on all backends.

Unaligned or sub-sector destinations keep the byte bounce copy. The underlying
read now fills its kernel Sector via checked native `MOVEW`. The unaligned
benchmark improves by 10.3% in elapsed edges and
12.4% in retirement with no list grants.

Hardware sector copy has a minimum of 32 read-countdown edges and 640 transfer
edges without contention. Most of the trial's cost is above that transfer.
A future multi-sector request would amortize its driver admission, interrupt,
acknowledgement and lifetime costs. These results establish no crossover
for the present one-sector interface.

## Developer PCM and display publication

This fixture models a producer with prepared audio in main RAM and 328 changing
or restated stage words per video frame. It compares 60 naturally timed video
frames and 44,100 packed stereo samples on every path. The CPU-fed comparator
uses real CPU bus writes to the sound RAM port in alternating halves of the two
16-bit channels. It has 2,940 frames of audio storage, so it refills 28 times.
Its display path copies the same words into the working registers. The active
path binds a finite PCM STREAM and issues one actual COPY/PUBLISH list per frame.
The sample ring starts filled. The resident control preloads the entire clip
into regular sound RAM and measures playback after that setup.

Each timed frame includes the fixture's stage preparation and the machine run
to vertical blank. Audio and display comparison happen after the timed section.
The scalar trace separately counts issued grants, replies, parked CPU requests,
extra bus presentations, and FIFO occupancy before each sample while PLAYING. CPU useful work is the
number of completed increments in an otherwise independent microcode loop.
Transfer slices include at most 31 returning-to-useful edges per invocation.
The changes are guest work available for this background loop. They do not
include guest cost of constructing lists, allocating buffers or preparing PCM
from resident samples, which would fall on a normal application/library path.
A sparse display update may be cheaper with direct CPU stores.

Each path produced all 60 expected composed frames and the identical audio
checksum `42ddab12`. Each frame's entire pixel buffer and each output sample
were checked. The active paths had zero guest underruns or publication misses.
A sample mismatch, missed generation or uncommitted terminal state fails the run.

| Path | Useful steps / frame | Audio CPU slice edges | Display CPU slice edges | Host MHz | Frame-time p99 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Baseline CPU-fed | 256,982 | 329,728 | 253,440 | 46.49 | 6.32 |
| Post CPU-fed, sequencer idle | 256,982 | 329,728 | 253,440 | 45.31 | 6.69 |
| Post STREAM, CPU display | 262,465 | 0 | 253,632 | 43.38 | 10.64 |
| Post STREAM and COPY/PUBLISH | 266,666 | 0 | 0 | 45.48 | 11.09 |
| Post resident channel, CPU display | 262,473 | 0 | 253,440 | 45.48 | 6.61 |

Each result is the median of five host trials with 60 frames each. Frame p99
is the nearest-rank statistic within a trial (the maximum for 60 frames).
All paths measured 15,999,968 guest edges with identical startup clock phase.
PCM-only recovered 328,952 useful edges in the measured window compared
with the CPU-fed fixture. Both active lists recovered 581,028 useful loop
increments (3.77% more). The background loop ran on every measured edge on
the controlled instruction stream.

The active emulator originally advanced every edge through the full list path.
An independently reviewed emulator optimization defers only device work proven
quiet while PCM is buffered or a stage is armed for future vblank. In five
interleaved pairs, the same pre/post fixture builds and checked outputs yielded
these medians. The reviewed change has manifest digest
`ff42f4640d2ed3c1054796890fb3d6f7becfeebd080a8e143f6dfd92b1f1c56f`. The guest work and visible timing match on both implementations.

| Active workload | Full-edge host MHz | Selected host MHz | Full-edge p99 ms | Selected p99 ms |
| --- | ---: | ---: | ---: | ---: |
| PCM with CPU display | 13.82 | 44.08 | 20.27 | 10.66 |
| PCM plus COPY/PUBLISH | 13.07 | 44.58 | 21.43 | 11.54 |

The full-edge path fell below the 16 MHz guest clock. Both selected paths
exceeded it on this host. The selected path also kept the worst measured
timed frame in each trial under the 16.67 ms frame budget. A full system
desktop workload includes additional presentation work beyond this fixture.
[Paired raw results](sequencer-bench-av-quiet.tsv)

The separate combined scalar trace verified 44,100 audio reads and 19,680
stage writes committed. It counted 83,935 normal, 64 urgent, 65 critical and
zero timed grants, with 64,384 additional counted presentation edges after
the first edge of a list request. While PLAYING the audio FIFO held at least
209 words at each sample edge. No latched CPU request was parked by a list
beat in this no-memory background loop. The deadline tests use separate
maximum-lock vectors and should guide bounds for the contended case.

The fixture demonstrates an optimization for sustained audio when the producer
already has packed samples in RAM and its existing path has to refill sound SRAM.
A resident clip can recover the same CPU budget while playback is in progress
without using the shared CPU bus for audio samples. This experiment uses a
developer path with prepared lists. The ordinary LIBSND test separately checks
timed synth and voice reclamation through the unchanged API. [Library integration fixture](../../tests/integration/kernel/snd-seq/client.c)

## Ordinary LIBSND with concurrent Print and FileRead

The same normal application source schedules a resident S16 clip using
`snd_effect_sample_at`, starts it with `snd_update`, prints a line that forces
a console scroll, and reads 32 KiB with `FileRead`. It verifies the resulting
console row and every file byte. Each path emits 2,047 contiguous, nonzero
stereo frames with checksum `b5cd5442` and file checksum `27db45c5`. The
benchmark verifies captured waveform and actual bus service. The active
trial supplies 1,179 PCM words during Print and 601 during FileRead, with 2,047
stream reads and 64 sequencer sector completions over the full window.

| Variant | Sample scheduling edges | Start update edges | Print and scroll edges | FileRead edges | Retired microwords | Audible start after target, samples |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Baseline resident | 4,282 | 7,478 | 81,789 | 1,082,127 | 747,348 | 22 |
| Post packaged | 4,309 | 7,507 | 58,000 | 211,044 | 224,651 | 22 |
| Post active trial | 1,269,444 | 10,277 | 427,544 | 774,541 | 1,617,186 | 24 |

The resident trial reads source samples from sound SRAM, then scales and packs
them in main RAM. Its extra CPU work dominates those gains available when a
producer already has packed audio. The bundled resident policy stays on sound
channels. The concurrent test uses the real visible text repaint and gives a
measured admission policy for both disk and console. It does not exercise a
normal application graphics stage publication. [Mixed trace](sequencer-bench-snd.tsv)

## Existing programs and native transfer controls

The same `bench-console` guest routines produced these clocks per operation.

| Console operation | Baseline CPU | Post sequencer trial | Post native |
| --- | ---: | ---: | ---: |
| Scroll | 64,375 | 412,406 | 41,197 |
| Print and scroll | 85,623 | 433,778 | 62,250 |
| 40-character write | 9,433 | 9,486 | 9,500 |
| Clear | 66,481 | 67,314 | 67,434 |

Native row copy saves 36.0% on scroll and 27.3% on Print and scroll compared
with baseline. The standalone console trial predates the final Sector
optimization. Both post policies in the ordinary mixed test use the final
kernel. The trial waits and reaps one job per row. Grouping several rows
under one admitted operation would be a different workload for evaluation.

The existing emulator benchmark starts timing at machine vblank 360 and ends at
480. Baseline publishes 84 scenes in that fixed-from-boot window. The initial
feature build published 63 and began drawing at vblank 403, 21 blanks after
baseline's vblank 382. The selected build uses native `MOVEW` for trusted
kernel Sector reads and recovers 15 of those startup blanks. It first publishes
at vblank 388 and reaches 78 scenes at vblank 480, six scenes behind baseline
with a remaining 100 ms guest startup difference. Each of the baseline,
initial feature build and selected build publishes 105 scenes over its first
120 vblanks counted from first publication. The cumulative scene counts match
at every vblank in those matched-age windows.

Before the Sector improvement, the baseline kernel and guest image on the
post idle-optimized emulator still produced 84 scenes. A crossed build reached
69 with the new kernel and old duel image, and another reached 79 with the
old kernel and new duel image. These earlier counts include guest startup.
The host rates below are medians of three paired trials, each covering 32
million guest edges.

| Revision and guest | Duel scenes | Duel MHz | Duel p99 ms | Panel MHz | Panel p99 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Baseline packaged kernel and images | 84 | 36.01 | 7.77 | 36.48 | 8.26 |
| Selected packaged kernel and images | 78 | 34.62 | 8.51 | 34.85 | 8.07 |

The packaged host runs have similar clock throughput. The panel exercised
the same 120-frame clock window.
[Raw packaged controls](sequencer-bench-packaged.tsv) ·
[Startup and scene counts](sequencer-bench-duel.tsv) ·
[Matched publication windows](sequencer-bench-duel-matched.tsv)

At a fixed workload, native `MOVEW` still uses 8 edges per full word in a
steady RAM chunk and 10 per word to the buffered draw page. The 4,096-word
counts are 38,570 and 47,274 edges respectively. Full 320×240 `MOVER`
uses 177,313 edges into RAM and 196,527 into the draw page. They are good
comparators whenever CPU coverage of the transfer is permitted. Port
`OUTW` also takes 8 edges per word in a steady chunk, comparable to the
controlled audio feeder's 8.0 edges per packed two-mono-sample word.
The 100,000-iteration native ALU control has 15.63% nominal idle edges but only
24 of 640,051 edges with both an empty presentation and no prefetch. The
prefetch-heavy control leaves effectively no normal-list opportunity.
Nominal idle share cannot establish a throughput guarantee. PCM critical and
timed voice service have separately proven arbitration rules.
[Block benchmark](../../tools/blockbench) · [Bus proof](../../spec/bus/memory-v8.md#service-proof)

## Packaged MOD playback

`run modplay` with the bundled `/MUSIC/TEST.MOD` exercised the unchanged tracker
and native sound channel path. The benchmark observes the expected four
first-row pitches, then profiles 16 million edges of playback. Readiness is
sampled every 80,000 edges. The following playback windows can start at
slightly different phases. Counts are whole-machine native dispatches.

| Revision | First observed startup edges | Startup dispatches | Playback dispatches | Non-silent frames / 44,100 |
| --- | ---: | ---: | ---: | ---: |
| Baseline | 1,200,000 | 377,408 | 286,126 | 44,094 |
| Selected | 880,000 | 238,378 | 309,392 | 44,097 |

All four sequencer generations stay zero in selected MOD playback. These
observations profile the resident backend at the expected first-row pitches.
The mixed sample benchmark above gives exact aligned waveform checks.

```sh
# Build the MCP executable in both checkouts, then run in the feature worktree.
python3 tests/benchmarks/sequencer-mod.py "$baseline"
```

[Raw startup and playback observations](sequencer-bench-mod.jsonl)

## Usable device map

Generic lists use aligned, full-lane 32-bit words. COPY counts are 1–262,144
and ranges must fit one endpoint and the authorized data span. A live lock
or invalid endpoint terminates that generation and preserves only committed
progress. Kernel ownership, cleanup and sharing rules continue to apply to
developer lists. The table records usability and the evidence available for
choosing a backend.

| Family | Usable operation | Ownership, wait or refusal | Tested choice or evidence |
| --- | --- | --- | --- |
| PCM ingress | Main RAM stereo S16 → mixer via STREAM. Power-of-two capacities 64–65,536 words | A single SOUND stream. Prefill and publish accepted tail, finish or drain; no sound-SRAM cursor use | Prepared bounded streaming returns CPU time in the custom fixture. Resident channels win the ordinary fully resident case |
| Synth voices | Owned voice parameter MOVE from offsets 0–28 at `F005B400 + 64 × voice`, including timed WAIT 5/6 | Nonoverlapping voice masks, one global timed reservation, adjacent validated single write; unsupported targets refuse | Use timed backend for eligible schedules and retain CPU update fallback. Deadline and contention covered by edge vectors |
| Disk sector | `F0054000` sector buffer → pinned RAM, fixed 512 B | Kernel system channel, media read only, normal grants and controller claim; stop before CPU retry | Packaged pinned MOVEW over 512 B–32 KiB. Private trial verifies active physical service |
| Console text/glyph row | Pinned RAM → row at `F0057000 + 160 × row` (40 words), or `F02A0000 + 512 × row` (128 words) | Kernel-owned repaint, exact row target and claim. Normal grants, bounded driver wait | Packaged CPU transfers; console trial retains correctness coverage |
| Buffered draw page | COPY in either direction. 640 at `F0000000–F004AFFF`, 1024 at `F0100000–F01BFFFF` | Pin physical hidden page until last beat, refuse front/direct mode, pending flip or conflicting lock | MOVEW/MOVER for synchronous transfers. Normal-list service requires measured idle opportunities |
| Pattern, background map, sprite storage | COPY in either direction, inside one window. Tile `F0200000` (256 KiB), BG0 `F0240000` and BG1 `F0248000` (32 KiB each), sprites `F0250000` (8 KiB) | Graphics authority and ordinary scene locks. No implicit scene write authority for lessees | Device guard coverage. No measured packaged crossover |
| Copper banks and selectors | COPY to/from one of four 8 KiB banks at `F0254000 + 8192 × bank`. MOVE to `SCENE_COPPER` (`F005C094`) or `DISPLAY_COPPER` (`F005C09C`) | Active and selected images stay sealed. Scene selection applies on SUBMIT. Display selection follows vertical blank and respects a glyph claim | Existing Copper program management and device guard coverage |
| Scene submission | MOVE to `SCENE_SUBMIT` (`F005C004`) | Graphics authority, normal scene validation and publication. Scene lease cannot grant this to a developer list | Existing scene publication protocol. Device guard coverage and no measured packaged crossover |
| Glyph map/RAM | COPY in either direction. Map `F02A0000` (48 KiB) or RAM `F02B0000` (32 KiB) | Glyph off in working and display state, display Copper off, exclusive glyph upload claim | Device guard coverage. No measured packaged crossover |
| Blitter scratch and queue | COPY within the declared slice of `F0260000–F029FFFF`, or guarded queue kick MOVE at `F005C108` | Scratch/live queue claim conflict refuses. START needs prepared descriptors and bounded claim. Completion uses existing queue/fence semantics | Packaged LIBGFX uses its existing queue, with a private guarded-sequencer trial. [Queue benchmark](sequencer-gfx-queue.md) |
| Graphics working stage | MOVE or RAM → stage COPY at `F005E800`, up to 328 words. PUBLISH names future video frame | Private stage claim, validation before blank, whole completed bank publishes on target blank | Full-stage developer test validates all 60 publications, CPU sparse update is available |
| Direct framebuffer, IRQ, input, shared sound SRAM cursor, raw disk command and MMIO→MMIO | Unavailable to custom lists | Range, authority or direction refusal before the first destination write | Use normal CPU/device APIs |

Ordinary WAIT also recognizes guest cycles, sample counts, the next blank,
Blitter idle and PCM occupancy. Timed voice MOVE is distinct from a generic
WAIT followed by an ordinary register operation. The locked maximum case and
failed endpoints are checked independently of emulator speed. [Device contract](../../spec/devices/mmio-v12.md) ·
[System services](../../spec/devices/mmio-v12-system.md) ·
[Timing vectors](sequencer-edge-vectors.md) ·
[Video guards](../../tests/components/cpu_list_video_guard_test.c)

The pre/post tests cover ordinary file reads, ordinary mixed audio and
console repaint, and packaged visual programs plus the controlled developer
stream. Reference M1 Max timing remains open. Device edge guarantees have
separate correctness evidence.

## Optimization follow-up

The synth clip API lets an application prepare and reuse timestamped events,
start playback, and receive an effect handle for cancellation. LIBSND validates
the clip, owns its lanes, and builds private sequencer lists for eligible changes.
Timed sample batches now let LIBSND offload live MOD effects while retaining
tracker state and resource ownership. [Live tracker benchmark](tracker-live-playback.md) ·
[Tracker effects and PCM benchmark](libsnd-tracker-effects.md)

### Synth clips

A synth clip supplies a voice patch and timed notes, rests, or control changes.
The patch sets waveform, ADSR, and other voice settings. Events schedule gate,
pitch, and volume changes. For example, a laser effect can open the gate on a
sawtooth, step its pitch downward, then close the gate. The voice generates its
waveform and advances the envelope every sample. Hard sync and ring modulation
also run in hardware.

Start with single-voice clips. LIBSND starts the voice and batches eligible
changes into a prepared list. V1 supports one timed voice-register write per
target sample and one timed reservation globally. Simultaneous changes and
failed admissions keep the existing software service path. Validate timing,
CPU cost, gate release, cancellation, and voice stealing on short effects and
long phrases. The new catalog and clip API exercise the batched backend. [SID-style LIBSND catalog](libsnd-sid-effects.md) ·
[Existing synth effect API](../../spec/abi/libsnd-v1.md#deadlines-and-effects) ·
[Voice behavior](../../spec/devices/mmio-v3.md#synth-voices) ·
[Long synth benchmark](sequencer-long-synth.md) ·
[Timed write contract](../../spec/devices/mmio-v12.md#wait-and-timing)

### Sample playback and WAV streaming

Standalone resident sample effects start through the software service path.
Native sample channels play and loop autonomously. For MOD playback, LIBSND
can commit ordered changes to those channels through [timed sample batches](../../spec/devices/mmio-v12-sample.md).

For disk-backed WAV playback, use native read-ahead to feed sequencer PCM.
Benchmark startup, refill margin, and exact output. The WAV read-ahead path
is experimental. [WAV read-ahead benchmark](sequencer-wav-buffer-and-load.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
