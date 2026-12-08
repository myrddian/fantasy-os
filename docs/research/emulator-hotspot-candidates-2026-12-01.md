<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Emulator hotspot candidates on the M5 Max

Robo Maze spent enough time drawing transparent glyph cells that skipping empty rows improved median host throughput by **5.5%**. Two CPU experiments gave smaller or negative results. All three were measured as isolated prototypes against revision `18e8059`. The emulator in that revision remains the reference for these results.

## Timed comparisons

Each figure is the median of four profiler-off runs on an Apple M5 Max. The headless harness restored the same warm snapshots used in the [active hotspot profile](simulator-active-hotspots-2026-12-01.md). It advanced 240 vblanks for each graphics workload or completed 48 edits for EMACS. Each step included RGB composition and a stereo PCM drain. MHz measures simulated clocks per second of host work. The emulated clock is 16 MHz.

| Isolated host change | Robo Maze, MHz | Copper-Blitter, MHz | EMACS, MHz |
| --- | ---: | ---: | ---: |
| Reference for glyph and run-loop experiments | 35.83 | 62.37 | 44.58 |
| Skip transparent glyph rows with zero fetched bits | 37.80 (+5.5%) | — | — |
| Force the compiler to specialize the machine run loop | 36.16 (+0.9%) | 61.55 (−1.3%) | 44.17 (−0.9%) |
| Reference for bus-result experiment | 38.16 | 65.19 | 46.79 |
| Return the 16-byte bus result in registers | 37.70 (−1.2%) | 64.19 (−1.5%) | 45.31 (−3.2%) |

The builds ran in interleaved order within each experiment. The baseline moved between experiments, so each percentage uses its accompanying reference. The CPU translation unit used Apple Clang at `-O3`, the glyph object used `-O2`, and the Odin harness used `-o:speed`. A separate replay compared a hash of every composed RGB frame and returned PCM block, the count of stereo frames, cumulative guest clocks and dispatches at each step, and the final serialized machine snapshot. All tested pairs matched. These runs measure headless throughput on one host. A paced M1 Max desktop replay is still needed to measure any effect on frame deadlines and audio underruns.

### Transparent glyph rows

An instrumented replay counted **22,757,270 of 23,592,960** visited Maze cell rows (96.46%) with both a zero bitmap and transparent background. The prototype read the current map cell and font row as usual, then skipped the pixel loop for exactly that condition. Opaque blank cells still painted their background. Neither Copper-Blitter nor EMACS invoked the glyph compositor in the measured workloads. [Glyph compositor](../../hardware/devices/video_glyph_compose.c) · [Glyph semantics](../../spec/devices/mmio-v10.md)

Across 240 Maze refreshes, median RGB composition plus PCM drain fell from **235.5 to 157.4 ms**, a saving of about **0.33 ms per refresh**. This was the clearest host optimization. Before adopting it, exercise custom fonts, both glyph widths, clipped origins, opaque zero rows, and Copper changes to display state.

### Bus results and debugger watches

Narrowing the internal `BusOutcome.purpose` from 32 to 8 bits reduced the result from 20 to 16 bytes. On arm64, Clang returned it in registers and reduced the stack frame in `unit_sample` from 64 to 48 bytes. Despite that change, every compact-result EMACS run was slower than every reference run. The change also lost throughput in both graphics workloads. The measurements establish the end-to-end cost on this build. They do not isolate the microarchitectural cause. [Bus result](../../hardware/cpu/bus_unit.h)

The reference binary retained a shared `run_machine` and a watch-pointer check in the normal batch loop. Forcing inlining removed the shared symbol, but results ranged from −1.3% to +0.9%. Neither CPU prototype warrants adoption on this evidence. [Machine run loop](../../hardware/memory/machine_run.c)

## Candidates for the next experiment

| Candidate | Workload evidence | Experiment and correctness checks |
| --- | --- | --- |
| Full-word RAM transfers | The memory endpoint accounted for 2.8% of Maze, 3.7% of Copper-Blitter and 4.3% of EMACS exclusive host samples. Its full-lane read compiles to four byte loads. | Try a portable little-endian word transfer once validation and wait checks succeed. Compare all three workloads. Test partial lanes, misalignment, ROM writes and the exact response edge. [Memory endpoint](../../hardware/memory/bus.c) |
| Compose keyed scene and raster in one pass | In two Maze snapshots, all 307,200 pixels of the 640×480 scene window matched the key. The composer wrote their raster colors and then overwrote them with the scene colors. | Compare single-pass selection with the two contiguous loops. Cover mixed keys, clipping, scaling, raster regions and per-row palette changes. [Frame composition](../../hardware/devices/video_compose.c) |
| Reuse tile decoding across adjacent pixels | Background sampling and tile lookup together accounted for 3.5% of Maze host samples, 0.4% of Copper-Blitter and zero samples in EMACS. | Decode once per contiguous non-affine tile run. Exercise flips, scroll wrap, transparent pixels and layer priority. [Background renderer](../../hardware/devices/video_background.c) |

The sample percentages describe time in whole functions. Only the timed comparisons above measure a change in workload performance.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
