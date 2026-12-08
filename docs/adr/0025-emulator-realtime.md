<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0025 · Desktop emulator real-time target

**Status:** Proposed.

## Target

Use the M1 Max Mac Studio as the first measured desktop reference. On an
otherwise idle reference host, the speed-optimized desktop should sustain 16 million
guest edges per wall second for one minute after warmup. Use native display and audio
drivers and measure p99 frame work against 16.67 ms, with no SDL audio queue depletion.
Exercise a live Robo-Soccer duel, the 1024 × 768 panel, and the Copper/Blitter showcase.
Restart the duel as needed to keep it active during the measurement.
Record the system versions, build flags and measurement window. Qualify another host
class separately when measurements are available.

## Implementation and measurement

Keep Odin responsible for wall-clock scheduling, input and observation. Use the
[batched C interface](../../spec/abi/c-odin-v15.md) for unobserved execution and retain the
same edge ordering for interrupts, bus requests, retirement and devices. A CPU loop
that polls or yields executes ordinary instructions. [ADR 0026](0026-interrupt-wait.md)
defines the architectural wait state used by the kernel idle task.

`make test-emulator-performance` runs the fixed headless duel and panel. It reports
edges per second and p99 work per vblank and checks that each workload produced its
expected output. On a dedicated reference host, run it separately from parallel tests
and use `CONS32_EMULATOR_MIN_MHZ=16` to fail below the headless throughput floor. Use the
desktop run for the wall-clock acceptance criteria above.

## Mac Studio measurement

On 28 November 2026, an M1 Max with 32 GiB RAM and macOS 26.3.1 ran a desktop build with
C `-O2`, Odin `-o:speed`, and native Cocoa, Metal and Core Audio. Each run discarded 360
warmup frames and measured the next 3,600. The fixed duel used longer halves to stay
active for the minute. The panel displays a static image after its initial publish.

| Workload | Guest MHz | Frame work p99 | Work over 16.67 ms | Pacer late | Audio depletions |
| --- | ---: | ---: | ---: | ---: | ---: |
| Robo-Soccer duel | 16.00 | 12.96 ms | 0 | 48 | 0 |
| 1024 × 768 panel | 16.00 | 12.58 ms | 0 | 0 | 0 |

The duel's pacer reported at most 4 ms of lateness. The fixed headless benchmark
sustained 23.42 MHz for the duel and 24.21 MHz for the panel. The Copper/Blitter
showcase and lower-end hosts still need separate measurements.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
