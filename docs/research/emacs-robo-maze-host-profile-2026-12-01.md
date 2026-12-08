<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# EMACS and Robo Maze host profiles, 1 December 2026

The stock desktop kept up with EMACS at 60.02 guest frames per second. In a new empty buffer it took a median 426 ms from sending a printable character to presenting its new cursor column. The same measurement with the experimental sequencer clock-wait optimization was 426 ms. The two unpaced runs agreed on the guest clock and native instruction-dispatch counts of every one of the 48 edits.

The two workloads use CONS-32 revision `0ea1c3c`. The experimental build adds a quiet window for an armed list waiting on an absolute clock. It continues to execute every active CPU edge and handles the deadline on the original full edge path. The software images were identical. Measurements are from one Apple Silicon host.

## What an editor command costs

The packaged editor started with `run emacs /WORK/PROBE.TXT` on an in-memory copy of the system disk. Every run restored the same snapshot after the first draw. The sequence inserted twelve individual letters, moved left twelve times, moved right twelve times, then pressed Backspace twelve times. The next key was sent after observing the previous key's expected column. Each table entry is a median of twelve distinct commands.

| EMACS action | Guest edges until presented frame | At 16 MHz | Stock paced desktop | Clock-wait build, paced | Native dispatches until settled |
| --- | ---: | ---: | ---: | ---: | ---: |
| Insert a character | 6.800 million | 425 ms | 425.5 ms | 425.5 ms | 3.43 million |
| Cursor left | 2.667 million | 167 ms | 167 ms | 167 ms | 1.31 million |
| Cursor right | 2.667 million | 167 ms | 166 ms | 166 ms | 1.30 million |
| Backspace | 9.333 million | 583 ms | 583 ms | 583 ms | 4.62 million |

The paced measurement ends when the desktop presents the frame containing the expected mode-line column. It includes frame pacing and excludes physical keyboard and monitor latency. The native dispatch counts come from an independent, unpaced replay, observed every 16,000 clocks until the column had updated and the CPU was waiting for input. The corresponding settled edge counts were 6.992, 2.744, 2.728 and 9.456 million. The stock emulator averaged 39.34 million guest edges per host second across these edits when unpaced. Both paced desktops averaged about 60.02 frames/s with zero audio underruns.

## Where the emulator spends host time

Each column uses an eight-second native macOS main-thread stack sample at a requested two-millisecond interval. The unpaced core runs include guest device simulation. The paced desktop also includes host display, audio transport, and sleeping until the next frame. Inclusive percentages count any sample with that function on the stack, so parent and child rows overlap.

| Host function or activity | EMACS stock, paced | EMACS stock, unpaced | Robo Maze stock, paced | Robo Maze clock-wait build, paced | Robo Maze clock-wait build, unpaced |
| --- | ---: | ---: | ---: | ---: | ---: |
| Advance machine, `cons32_machine_run` | 45.7% | 99.9% | 92.5% | 45.2% | 100.0% |
| Shared CPU/list edge, `machine_list_edge` | 0 samples | 0 samples | 80.0% | 2.8% | 6.7% |
| CPU microsequencer, `cons32_sequencer_edge` | 38.5% | 85.2% | 33.7% | 36.6% | 80.1% |
| Native fetch/dispatch, `fetch_dispatch` | 7.1% | 15.9% | 5.3% | 6.6% | 14.0% |
| Apply stack operation, `stack_apply` | 6.2% | 14.9% | 5.0% | 5.4% | 12.9% |
| Sleep for desktop frame pacing, `SDL_SYS_DelayNS` | 48.8% | — | 0 samples | 43.7% | — |

EMACS exposes common CPU costs clearly. On the **unpaced active EMACS core**, exclusive samples put 17.8% in the CPU edge routine itself, 10.4% in stack updates, 9.7% in fetch/dispatch, 8.1% in the outer clock loop, and 6.1% in opcode operand classification. Optimized builds can inline small helpers into these functions. The CPU is still required to perform fetch, retirement, and bus arbitration on their specified edges. A lower-cost host implementation of these paths would help workloads whose simulation exceeds its real-time budget.

With EMACS waiting for input, 96.0% of guest clock samples landed in interrupt wait. The unpaced stock emulator took a median 16.4 ms of wall time to advance a full guest second in that state. The EMACS active workload is editing and cursor movement. The Robo Maze active workload is autonomous play with the score enabled. The two desktop versions of each workload start from the same guest snapshot. Each host profile covers the subsequent eight wall seconds, so a slower build covers fewer guest frames.

## Where EMACS spends guest time

A separate fresh replay sampled guest program counters once per 3,000 clocks on average. Across the 48 commands it sampled 87,840 times, including 1,176 interrupt-wait samples. Of the uniform reservoir of 32,768 running PCs, 95.7% fell within the EMACS executable, which includes its Lisp runtime, 3.8% mapped to the kernel, and 0.5% fell outside those two images. Task entry addresses and the kernel text base came from the running machine. The packaged EMACS image matched the local ELF used for symbolization byte for byte.

The collector routines `lisp_gc_shade`, `shade_region`, `lisp_gc_slice`, and `mark_step` alone accounted for 20.3% of the retained running samples. Object lookup and bitmap checks also appeared near the top and serve multiple callers. These are guest leaf PCs. Establishing which editor operation caused the allocations would require allocation or caller attribution. The workload used a short line in a new file. Opening and redisplaying a large file are separate workloads.

## Comparing future runs

Start a release emulator, reach the workload, then collect the native trace while it continues. Give each capture a descriptive file name. On macOS the existing native sampler and the repository summary tool produce comparable function counts.

```sh
sample "$emulator_pid" 8 2 -file emacs-typing.sample.txt
python3 scripts/host-profile-summary.py emacs-typing.sample.txt > emacs-host-functions.csv
```

Repeat with the same initial guest state and input. Record guest edges to the visible result alongside wall time or paced frames/s. For host hotspots, compare equivalent modes and report whether a percentage is inclusive or exclusive. For guest hotspots, record the executable and its runtime load address. This preserves the distinction between speeding up simulation and reducing the amount of work the guest performs.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
