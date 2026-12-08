<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Simulator performance after interrupt-driven disk I/O

An autonomous Robo Maze run with its score playing sustained the 16 MHz guest clock on both the M1 Max and M5 Max after two simulator changes. With the earlier asynchronous disk driver, native operand decoder and stack ring already in the baseline, the same desktop run fell behind on both hosts.

## Native Robo Maze desktop

Both Macs ran the same arm64 binaries, guest snapshot and SDL library versions with Cocoa, Metal and Core Audio. Each binary restored a game at turn 21, discarded 60 refreshes and measured the next 900. Work includes input, advancing the machine, rendering, presentation and audio queuing. A deadline miss is a refresh that took more than 16.67 ms of work. Elapsed seconds and delivered MHz also include the frame pacer. An underrun is an already started SDL playback queue observed empty by the desktop.

| Host | Build | Elapsed seconds | Delivered MHz | p99 work, ms | Work deadline misses / 900 | Audio underruns | Final HOST_MAX_CPU, MHz |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| M1 Max | Before | 30.943 | 7.756 | 39.04 | 887 | 213 | 7.46 |
| M1 Max | After | 15.000 | 16.000 | 13.65 | 0 | 0 | 19.55 |
| M5 Max | Before | 17.694 | 13.564 | 21.34 | 883 | 67 | 12.86 |
| M5 Max | After | 15.000 | 16.000 | 9.74 | 0 | 0 | 26.42 |

All four runs advanced 240 million guest clocks and recorded zero audio queue overflows. HOST_MAX_CPU uses the slowest refresh in the final 60-refresh window. Each before/after desktop figure is a single capture on each host.

## Unpaced replay

Each build ran four times per host, in baseline/candidate order A B B A B A A B. Both used the repository release flags (C CPU unit at `-O3`, other C at `-O2`, Odin at `-o:speed`). Each table entry is the median achieved MHz, computed from guest clocks divided by host time in simulation, RGB composition and PCM draining. The hosts received identical warm snapshots. Copper-Blitter ran 96 warmup refreshes from its demo image. Soccer and the panel ran 480 from their benchmark disks. Each graphics replay then advanced to 120 consecutive vblanks. EMACS inserted twelve characters, moved left and right twelve times each, then backspaced twelve times. Each timed edit included observing its expected cursor column and waiting for the CPU to settle.

| Workload | M1 Max before | M1 Max after | M5 Max before | M5 Max after |
| --- | ---: | ---: | ---: | ---: |
| Robo Maze, autonomous with music | 8.10 | 23.15 | 13.75 | 38.14 |
| Robo Maze, pilot paused with music | 10.51 | 101.46 | 17.86 | 171.80 |
| Copper-Blitter | 40.22 | 39.90 | 64.95 | 64.94 |
| Robo-Soccer duel | 28.87 | 28.64 | 46.28 | 47.02 |
| 1024 × 768 panel | 29.42 | 29.08 | 48.00 | 47.04 |
| EMACS editing | 28.61 | 28.41 | 46.54 | 46.13 |

The per-run data include guest clocks, native dispatch counts, throughput, mean latency and p99 latency for each workload. [All 96 measured runs](simulator-sequencer-waits-2026-12-01.tsv)

The largest drop among the controls was 2.0% on the M5 panel. The EMACS sequence used exactly 264,112,000 guest clocks and 128,343,751 native dispatches in both builds. A separate M5 disk replay withheld the medium reply during a shell file read. Advancing 31.9 million guest clocks took about 29 ms before and after. That case measures how cheaply the host simulates an idle guest while the scheduler and peripherals continue.

## Which work went away

Robo Maze uses an absolute-clock WAIT in the music sequencer. The simulator now bounds the time until the earliest waiting channel or device can change. An active guest CPU still executes on each edge. MMIO breaks the quiet span. The full arbitration path handles the deadline edge itself. The second change allows the existing bulk clock advance when the CPU is parked in WAITIRQ and the list channels and peripherals also have a proven quiet span. The debugger sampling boundary still limits that advance. [Sequencer wait contract](../../spec/devices/mmio-v12.md#wait-and-timing) · [Interrupt wait contract](../../spec/microarchitecture/interrupt-wait.md)

The paused pilot isolates the second change. In a separate M5 Max intermediate/final/final/intermediate comparison, classifying the clock wait alone achieved 100.3 MHz median. Also batching the parked CPU achieved 161.1 MHz. Those two-run medians are from a separate interval from the four-run table.

A separate six-second native main-thread sample during each M5 paced replay found the full CPU/list edge routine on 80.7% of baseline stacks and 2.8% of candidate stacks. Bus arbitration fell from 44.5% to 0.4%. The candidate spent 49.5% of samples asleep in the desktop frame pacer. CPU microsequencing accounted for 28.1% of candidate samples, including fetch and retirement. These are inclusive shares of 2,338 baseline and 2,368 candidate samples. Nested rows overlap. During this additional 900-refresh run, the candidate recorded one work deadline miss and zero audio underruns.

## Edge and output checks

The component test compares the batched runner with the single-edge runner just before, on and after channel deadlines. It staggers two deadlines, tests coincident sound, vblank and channel events, crosses the low 32-bit clock wrap and checks the edge that wakes a parked CPU. The comparison includes CPU snapshot words, RAM, devices, retired instructions and bus-idle counts. [Component test](../../tests/components/cpu_list_quiet_test.c)

Across the six replays, clocks, native dispatches, audio frame counts and a hash of RGB and PCM matched at every measured refresh or edit. The complete final machine snapshots matched byte for byte. A separate playthrough from boot produced byte-identical snapshots and eight guest seconds of identical stereo PCM across paused and autonomous gameplay.

A follow-up profiles active CPU execution, counts Copper-Blitter interrupt entries and extends the Mac Studio desktop runs to one minute each. [Active hotspots and interrupt counts](simulator-active-hotspots-2026-12-01.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
