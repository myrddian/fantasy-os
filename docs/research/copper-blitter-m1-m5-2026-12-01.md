<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Copper-Blitter on the M1 Max and M5 Max

Using the guest stack pointer to address the simulator's 64-word on-chip data stack reduced unpaced Copper-Blitter frame work by 7.1% on the M1 Max and 8.4% on the M5 Max. The comparison starts with the [operand decoder optimization](demo-host-performance-2026-12-01.md) already in both builds. Both hosts ran the same pair of arm64 executables and the same guest images.

## What the slow frame did

The guest CPU projects the object's six vertices, produces triangle and shadow spans, builds the Copper wobble and submits the scene. In one measured 60-refresh window it published 20 new scenes. The cost per refresh varied from roughly 17,000 to 103,000 guest instructions. The earlier unpaced host profile put 78.6% of samples in the CPU microsequencer and 0.34% in device scene rendering. That particular probe measured simulation and RGB composition. [Guest scene loop](../../system/graphics/copblit.c) · [Span generation](../../system/graphics/vector.c)

The desktop's earlier 19.86 MHz reading used its slowest frame in the last 60 refreshes. An instrumented repeat on the M5 Max reproduced 19.83 MHz. That frame executed 103,102 guest instructions. Of its 13.445 ms of host work, 6.290 ms advanced the machine, 0.182 ms composed RGB, 0.221 ms uploaded the texture and 6.727 ms ran SDL's clear, copy and present calls. The remaining 0.025 ms covered other desktop work. This accounts for elapsed time through the SDL calls. Attribution within the graphics driver would require a driver trace.

## Same guest work on two hosts

A is the release core at `0ea1c3c` plus the operand decoder change. B additionally stores buffered stack words in a ring. A push or pop changes the top slot and touches only the entries it adds or removes. A memory access calculates which buffered stack word it overlaps using the guest address. The sequencer still issues each required spill and fill on its specified bus edge. [Stack implementation](../../hardware/cpu/stack.c)

Each unpaced run restored the same snapshot taken after 96 vblanks and measured 180 more vblanks. The table gives the median of six runs per build on each host. The run order was A B B A B A A B A B B A. Frame work here includes advancing the machine and composing RGB. The probe drained PCM after each frame, outside the timed regions.

| Host | Core A → B, ms/frame | Core + RGB A → B, ms/frame | Reduction in core + RGB |
| --- | ---: | ---: | ---: |
| M1 Max, macOS 26.3.1 | 6.685 → 6.191 | 6.985 → 6.491 | 7.1% |
| M5 Max, macOS 26.6.2 | 4.181 → 3.833 | 4.375 → 4.009 | 8.4% |

To reproduce the unpaced desktop readout on another Mac with the repository toolchain, run the following on each revision. The desktop prints the slowest-frame capacity for its final complete 60-frame window. Driver time is included, so this figure and mean core throughput answer different questions.

```sh
make build/cons32-desktop build/demo-copper-blitter.c32n build/system.img
build/cons32-desktop --once --vblanks 600 --disk build/system.img --disk-volatile build/demo-copper-blitter.c32n
```

## Paced desktop results

Each host ran both builds twice, in A B B A order, with identical SDL libraries using Cocoa, Metal and Core Audio. Each run discarded 456 refreshes from launch and timed the next 3,600. Frame work includes input, simulation, RGB composition, texture upload, presentation and audio queuing up to the pacer. The table pools 7,200 frames per build per host.

| Host | Build | Median work | p99 work | Longest work | Frames above 16.67 ms |
| --- | --- | ---: | ---: | ---: | ---: |
| M1 Max | A | 9.081 ms | 12.012 ms | 13.237 ms | 0 |
| M1 Max | B | 9.046 ms | 11.784 ms | 14.863 ms | 0 |
| M5 Max | A | 5.448 ms | 8.818 ms | 10.567 ms | 0 |
| M5 Max | B | 6.036 ms | 8.748 ms | 9.707 ms | 0 |

Each minute advanced exactly 960,000,000 guest clocks and reported zero audio queue underruns and overflows. Per-refresh native instruction counts matched across all eight runs. The M1 Max candidate’s single longest refresh included 14.178 ms in machine advancement. The M5 Max paced median rose from 5.448 to 6.036 ms. The two builds had similar p99 work there. These measurements establish a repeatable unpaced throughput gain on both hosts and a smaller paced p99 gain on the M1 Max. They leave the cause of the higher M5 paced median open.

## Accuracy checks

The two cores replayed 180 vblanks each of Copper-Blitter, Robo-Soccer and the 1024 × 768 panel from the same snapshots. Guest clocks and RGB hashes matched at every vblank. The complete PCM streams and final machine snapshots matched byte for byte. EMACS replayed 48 insert, move and backspace operations with identical guest edge counts, native instruction counts, final screen and machine snapshot.

The CPU component suite also saves and restores at each edge of a 100-push program that overflows the 64-entry buffer and then pops 99 entries. A separate coherence test compares the calculated spill floor with explicit address overlap for aligned, unaligned and wrapping stack addresses. Snapshots continue to encode buffered words in logical order starting with TOS.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
