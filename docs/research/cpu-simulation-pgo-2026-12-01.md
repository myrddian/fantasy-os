<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Active CPU simulation on the M1 Max and M5 Max

Clang profile-guided optimization (PGO) of the host CPU and memory translation unit gave the largest measured gain. An EMACS editing replay reached **55.00 MHz on M1 Max** and **85.50 MHz on M5 Max**, about 1.9× the release build on each. Both builds executed **264,112,000 guest clocks and 128,343,751 native dispatches** for the same 48 edits. At the machine's 16 MHz clock this sequence takes 16.507 guest seconds in either build.

## Same binaries on both Macs

The first training profile counted branches while advancing two warm snapshots, 240 refreshes each of autonomous Robo Maze and Copper-Blitter. EMACS was held out. Only `build/cpu-unit.c` was compiled with the profile. The guest image, microcode, C sources, host ISA target, Odin harness and other compiler optimization levels were identical. Training counters were absent during measurement. A fresh compile of the reference CPU object matched the existing release object byte for byte.

| Workload | M1 Max release → PGO | M1 gain | M5 Max release → PGO | M5 gain |
| --- | ---: | ---: | ---: | ---: |
| Robo Maze | 23.21 → 38.30 MHz | +65.0% | 36.40 → 62.07 MHz | +70.5% |
| Copper-Blitter | 40.57 → 75.05 MHz | +85.0% | 64.15 → 116.41 MHz | +81.5% |
| EMACS editing | 28.59 → 55.00 MHz | +92.4% | 43.76 → 85.50 MHz | +95.4% |

Each entry is the median of four interleaved runs per build. The graphics harness advanced 240 vblanks. EMACS inserted 12 characters, moved left 12 times, moved right 12 times, then backspaced 12 times. It checked the cursor and interrupt-wait state after each key. Timed work includes advancing the machine, composing RGB and draining stereo PCM. [All 123 headless runs](cpu-simulation-pgo-2026-12-01.tsv)

## Why the CPU gets cheaper to simulate

Apple Clang 21.0.0 compiled the release CPU unit at `-O3`. Its arm64 `cons32_sequencer_edge` called separate routines for bus sampling, polling, operand reads, ALU evaluation and retirement. With the graphics profile, Clang inlined these common paths. Seven of the eight direct call sites left in the function lead to cold fragments, and the eighth enters a vector. The stock-workload profile produced a similar layout. This shows a concrete change in the generated machine code. The A/B measures the combined effect of Clang's decisions, including branch layout and inlining. [CPU edge](../../hardware/cpu/sequencer.c) · [Bus and execution units](../../hardware/cpu/units.c)

Four-second M5 Max main-thread samples of EMACS illustrate how symbol attribution changes. In the release build, 1,395 of 1,729 stacks included the CPU sequencer, and 340 ended there. With stock-trained PGO, 1,335 of 1,722 stacks included the sequencer and all 1,335 ended there. Work previously attributed to separate fetch, poll and retire functions now appears inside the sequencer. Further profiling of the optimized binary needs instruction addresses or inline-aware source attribution.

A second profile came entirely from the repository's Robo-Soccer and panel benchmark, including boot and warmup. **All three evaluation workloads were held out.** On M5 Max this improved throughput by 54–62% in Maze, 79–82% in Copper-Blitter and 77–90% in EMACS across two separately interleaved series. Host speed varied between series. Each percentage uses the reference medians from its own series.

| Alternative CPU experiment on M5 Max | Maze | Copper-Blitter | EMACS |
| --- | ---: | ---: | ---: |
| Raise LLVM's CPU-unit inlining threshold to 1000, no training | +15.9% | +15.5% | +17.9% |
| Read full-lane words directly after RAM/ROM validation and wait checks | +1.9% | −4.2% | +1.8% |
| Bypass generic ALU calculation for unflagged pass-through operations | −4.8% | −5.9% | −3.0% |

The inlining-threshold series had three repetitions per build. The other two had four. PGO is the first choice for a release-build trial. The higher inlining threshold is a cheaper build experiment when training is unavailable. The exact threshold is LLVM-specific.

## M1 Max paced desktop

The Mac Studio ran the native Cocoa, Metal and Core Audio desktop from the same autonomous Maze snapshot with system volume at 1%. Each build discarded 360 refreshes, then presented 3,600 refreshes. Both reached turn 430, advanced the published scene counter from 203 to 1,370, executed 960,000,000 measured clocks in 60 seconds, and recorded zero work-deadline misses, audio underruns or audio queue resets. This is one capture per build.

| Host time per refresh | Release | Stock-trained PGO |
| --- | ---: | ---: |
| Machine advancement, p99 | 11.27 ms | 7.68 ms |
| Total frame work, p99 | 13.73 ms | 10.31 ms |
| Total frame work, maximum | 14.43 ms | 12.03 ms |

The additional 3.42 ms of p99 frame headroom was visible while the game continued to run at 16 MHz. Frame work ends before the pacer sleeps.

## Fidelity and remaining CPU candidates

On M5 Max, a separate replay of each variant matched the reference at every refresh or settled edit on cumulative guest clocks, native dispatches, audio frame count and a hash over the complete visible RGB and returned stereo PCM. The final serialized machine snapshots matched byte for byte. The M1 headless runs also matched guest clocks and dispatch totals. The release checkout passed `make test`. A clean build using the stock-trained CPU object passed `make test-all`, including component, debugger, desktop and guest integration suites.

A separate untimed trace counted attempts and retirements by latched microword. Two stock handlers stood out. [Native handlers](../../microcode/native/core.uasm) · [Processor edge ordering](../../spec/microarchitecture/processor-v1.md)

| Workload | LIT share of execute attempts | LIT attempts that retired | LOAD share of execute stalls |
| --- | ---: | ---: | ---: |
| Robo Maze | 12.81% | 99.52% | 34.75% |
| Copper-Blitter | 13.39% | 100.00% | 36.84% |
| EMACS | 13.83% | 99.30% | 41.83% |

For another source-level experiment, measure how many LOAD stalls are specifically waiting for an already-issued own bus transaction. On those edges, a shortcut would still sample the bus, honor fault and vector priority and advance the clock. For LIT, compare specialization of the exact latched microword against the PGO build. Guard admission, stack limits, fills and spills and preserve the observed pre-edge operands. Writable control store rules out identifying either handler solely by its address. The counts establish frequency. Neither specialization has a measured speedup.

## Reproducing stock-profile training

The default macOS Clang build now trains on the same two stock workloads. The training disks contain each session's executable and boot configuration. To reproduce the comparison locally, run the performance target with each build mode in turn.

```sh
make CPU_PGO=0 test-emulator-performance
make test-emulator-performance
```

The trainer has its own instrumented CPU archive. The monitor, MCP server, desktop and tests link the final optimized archive. [Build and cache rules](../../make/cpu-pgo.mk)

## Integration with main at `1ceed87`

The combined tree includes the updated guest editor and prepared-media APIs from main. On M5 Max, three interleaved runs per build used the same warm snapshots on the previous PR build (`0ab2f33`) and the combined build. The medians below measure headless guest clocks advanced per host second, including RGB composition and PCM draining.

| Fixed guest workload | Previous PR | Integrated build |
| --- | ---: | ---: |
| Autonomous Robo Maze, 240 refreshes | 43.21 MHz | 45.53 MHz |
| Copper-Blitter, 240 refreshes | 83.61 MHz | 88.58 MHz |
| EMACS, 48 edits | 61.64 MHz | 64.20 MHz |

The guest clocks, dispatches, audio frame count, and RGB/PCM hash matched at each boundary. Final snapshots matched byte for byte. The EMACS sequence used 264,112,000 guest clocks. A separate boot of the newly packaged editor on the 7,840-byte file measured 255.50 guest ms per insert for keys 1–12 and 260.17 for keys 49–60. The stock M5 headless gate reached 62.93 MHz for the duel and 59.83 MHz for the panel. The integrated tree passed `make test` and `make test-all`.

The M1 Max Mac Studio ran the native desktop from fresh integrated guest snapshots at 1% output volume. After 360 warmup refreshes, each capture measured 3,600 refreshes and 960 million guest clocks.

| Workload | Frame work p99 | Maximum | Work over 16.67 ms | Audio underruns |
| --- | ---: | ---: | ---: | ---: |
| Robo Maze | 10.06 ms | 10.80 ms | 0 | 0 |
| Copper-Blitter | 12.52 ms | 14.53 ms | 0 | 0 |
| Robo-Soccer | 9.74 ms | 36.10 ms | 1 | 0 |
| Panel | 9.39 ms | 1,020.95 ms | 2 | 1 |

The duel repeated at 9.88 ms p99 with zero misses or underruns. The initial panel capture took 61.006 seconds. Its longest frame spent 6.43 ms advancing the machine and 1,014.49 ms in the presentation phase, including 0.81 ms composing RGB and 0.95 ms uploading the texture. The capture did not identify the cause of the remaining presentation delay.

Three further panel runs on the same Mac Studio and snapshot alternated integrated, previous PR, integrated. Frame work p99 was 9.37, 9.33 and 9.42 ms respectively. All three ran 960 million clocks in 60 seconds with zero deadline misses, underruns or queue resets. The presentation stall did not recur. A second full regression run also passed from a clean build of the integrated sources.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
