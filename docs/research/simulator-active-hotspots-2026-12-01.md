<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Active simulator hotspots and Copper-Blitter interrupts

The M1 Max Mac Studio sustained 16 MHz for one minute each of autonomous Robo Maze and Copper-Blitter at revision `407d1ad`. The strongest shared host cost on the M5 Max was simulating the guest CPU. Copper-Blitter also exposed a separate guest cost. It entered the blitter interrupt handler 33,885 times in four seconds of guest time, with a task waiting on just 243 entries.

## Where the host spends time

The M5 Max ran an unpaced release build from the same warm snapshots as the [before/after evaluation](simulator-sequencer-waits-2026-12-01.md). Each sample included machine advancement, RGB composition and PCM draining. Two five-second macOS main-thread captures per workload started after restore, at a requested interval of 2 ms. The table pools counts across the two captures. Inclusive rows overlap. Exclusive rows count samples whose innermost symbol was the named function and can include inlined helpers. EMACS used repeated rounds of twelve inserts, twelve left moves, twelve right moves and twelve backspaces. Its harness composed a frame after each settled key. The graphics harness composed at every vblank. [Per-capture function counts](simulator-active-hotspots-2026-12-01.tsv)

| M5 host profile | Robo Maze | Copper-Blitter | EMACS editing |
| --- | ---: | ---: | ---: |
| Main-thread samples | 4,356 | 4,354 | 4,349 |
| CPU microsequencer, inclusive | 67.4% | 75.3% | 80.8% |
| Shared CPU/list edge, inclusive | 5.8% | 0.6% | <0.1% |
| RGB composition, inclusive | 12.7% | 4.6% | <0.1% |
| CPU microsequencer, exclusive | 16.5% | 20.6% | 20.3% |
| Native fetch and dispatch, exclusive | 9.7% | 9.3% | 12.1% |
| Microinstruction retirement, exclusive | 7.8% | 9.6% | 10.2% |

Fetch/dispatch and retirement together accounted for 17.5–22.3% of main-thread samples as exclusive leaves. They are candidates for a host optimization that could help all three workloads. Any candidate must preserve the dispatch edge, prefetch validity and poisons, fault ordering, and which bus transactions win. Robo Maze also spent 5.6% exclusively in glyph-row composition. [CPU retirement](../../hardware/cpu/sequencer.c) · [Native fetch](../../hardware/cpu/fetch.c)

In three independent, profiler-off replays, median achieved throughput was 38.13 MHz for 240 Robo Maze refreshes, 63.77 MHz for 240 Copper-Blitter refreshes, and 45.85 MHz for 48 EMACS edits. The same simulated work completed on every repetition. In the separate repository headless gate, Robo-Soccer reached 47.02 MHz and the panel reached 48.87 MHz.

## What the guest actually executes

A separate run sampled guest clocks at a randomized mean interval of 3,000 clocks. Active percentages below use the retained non-idle PC reservoir. Executable names came from the task table and the text-section symbol at or preceding each PC. The packaged EMACS, ROBOMAZE and COPBLIT executables matched the local ELF files byte for byte. The Copper-Blitter launcher has its own kernel ELF.

- **Copper-Blitter** was parked on 31.6% of 21,333 samples. Of its 14,597 active samples, 50.8% landed in the kernel. The largest active leaves were the graphics library's `draw_band` at 31.0%, kernel `sched_interrupt` at 30.2%, and `queue_first` at 9.3%.
- **EMACS** used 264,112,000 guest clocks across 48 edits. Its executable, including the Lisp runtime, accounted for 95.4% of the 32,768 retained active PCs. Four GC functions alone accounted for 20.3% of active samples. These were `lisp_gc_shade`, `shade_region`, `lisp_gc_slice` and `mark_step`. The measurements point to guest allocation and GC as a latency investigation. They do not identify the allocating caller.
- **Autonomous Robo Maze** had zero idle samples out of 21,267. Its executable accounted for 78.2% of active PCs and the kernel for 21.0%. Its largest individual leaves were `lisp_gc_shade` at 4.7%, `lisp_object_record` at 4.3%, and `Schedule` at 3.8%.

## Counting the blitter interrupts

A second Copper-Blitter replay counted guest function entries with the emulator's native breakpoints. At `sched_interrupt` entry the probe read the enabled pending IRQ mask. At `blit_interrupt` entry it checked the kernel's `blits` wait-list head before the handler could change it. Over exactly 64,000,000 guest clocks the probe counted 34,496 scheduler interrupt entries, 33,885 blitter handler entries and 243 calls to `BlitWait`. The enabled pending mask at scheduler entry was IRQ 7 alone on 33,862 entries. Sources can also arrive between observing that mask and the handler's own MMIO read. The traced and uninterrupted runs ended with byte-identical machine snapshots.

**33,642 blitter handlers entered with an empty wait list** (99.3%). The span renderer submits a one-row fill for each nonempty scanline. Hardware reports completion and the kernel acknowledges it even when the task is already running. A focused guest-side experiment would enable completion interrupts while a waiter is registered, then measure scene production and guest IRQ cost. It would need to cover sticky completions, a blit finishing during registration, and concurrent waiters. The measured event count gives no direct estimate of the speedup. [Span submission](../../system/libgfx/spans.c) · [Blitter wait and IRQ handling](../../kernel/timing/events.c)

## Mac Studio desktop deadlines

Native Cocoa, Metal and Core Audio ran each workload separately. After 360 warmup refreshes, each capture covered 3,600 presented refreshes and 960,000,000 guest clocks. Frame work ends before the pacer sleeps. Each component p99 is its own percentile.

| M1 Max desktop | Robo Maze | Copper-Blitter |
| --- | ---: | ---: |
| Elapsed wall time | 60.002 s | 60.001 s |
| Frame work p99 / maximum | 13.69 / 14.45 ms | 11.57 / 12.15 ms |
| Machine advancement p99 | 11.24 ms | 10.86 ms |
| RGB composition p99 | 1.61 ms | 0.36 ms |
| Texture upload p99 | 0.74 ms | 0.42 ms |
| Work over the 16.67 ms frame budget | 0 | 0 |
| Audio queue underruns / overfull queue resets | 0 / 0 | 0 / 1 |

The Maze pilot advanced from turn 58 to 430. Copper-Blitter published 1,219 scenes. Its one audio reset was the desktop observing more than 4,096 stereo frames queued. The cause of that excursion was not measured.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
