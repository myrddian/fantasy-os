<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Host instruction decode cost in three graphics demos

The Copper-Blitter showcase, Robo-Soccer duel, and 1024 × 768 panel all spent more host time advancing the guest CPU than composing frames. A 256-byte operand-kind table and a depth check before far dispatch reduced the host cost per frame on all three workloads. The guest clock remains 16 MHz.

## Native host samples

The stock build used revision `0ea1c3c`. Each workload ran unpaced for a six-second macOS sample at a requested two-millisecond interval. The probe advanced to each guest vblank, composed its RGB frame and drained the audio output. It began from published gameplay or an initialized panel. The panel displays a static image following its initial flip.

| Inclusive share of main-thread samples | Copper-Blitter | Robo-Soccer | Panel |
| --- | ---: | ---: | ---: |
| Machine execution | 96.4% | 97.5% | 94.6% |
| CPU microsequencer | 78.6% | 79.7% | 78.3% |
| Native instruction fetch and dispatch | 14.1% | 15.4% | 12.6% |
| Operand classification alone | 4.5% | 4.6% | 4.0% |
| Host RGB frame composition | 3.6% | 2.4% | 5.3% |

Nested rows overlap. Operand classification resolves a packed opcode's operand format. Most opcode bytes have no operand. The lookup preserves the original result for all byte values and returns the no-operand result for out-of-range words that can arrive during snapshot validation. The far dispatch index applies only to the three stack-depth opcodes with an operand above 62. [Packed native ISA](../../spec/isa/native-v6.md)

## Unpaced measurements

Both builds used the same compiler settings, volatile workload disks, and initial snapshots. Copper-Blitter was warmed for 96 frames. The soccer and panel images were warmed for 480 frames. Each row gives the median of four 180-frame runs per build on an Apple M5 Max running macOS 26.6.2. Build order was stock, candidate, candidate, stock, candidate, stock, stock, candidate. Timed work includes machine execution and RGB composition.

| Workload | Stock host ms/frame | New host ms/frame | Reduction |
| --- | ---: | ---: | ---: |
| Copper-Blitter | 4.737 | 4.545 | 4.1% |
| Robo-Soccer | 6.734 | 6.502 | 3.4% |
| 1024 × 768 panel | 6.239 | 6.033 | 3.3% |

The replay compared guest clock counts and RGB hashes at all 540 vblanks, the complete PCM stream, and the final machine snapshot for each workload. The two builds matched throughout. A differential decoder check compared all 65,536 packed headers at three PCs, including a wrapping PC, and near/far dispatch for all 256 opcodes at depths 0, 62, 63, 255, 256, and 0xffffffff.

## EMACS regression workload

The stock and updated SDL desktops replayed 48 individually paced edits from the same empty buffer. A key was sent after the previous key's new cursor column appeared. Each cell is the median of twelve operations, measured from input injection to presentation of that column.

| Operation | Stock wall ms | New wall ms | Guest edges to visible frame in both builds |
| --- | ---: | ---: | ---: |
| Insert | 427.0 | 427.5 | 6.800 million |
| Move left | 167.0 | 167.0 | 2.667 million |
| Move right | 166.0 | 165.5 | 2.667 million |
| Backspace | 582.5 | 583.0 | 9.333 million |

A faster host can finish simulating a frame earlier. Frame pacing presents it on the original hardware timeline. The same editor still needs roughly 425 ms of guest time for the visible insert in this workload. In a separate unpaced replay, all 48 per-key native dispatch counts and guest edge counts to the input wait matched. The final text screen and 57,250,700-byte machine snapshot were byte-identical.

## Real-time desktop check

A release desktop with timing counters and native SDL video and audio ran each demo separately. Each run discarded 360 frames after restoring the initialized scene, then measured 3,600 frames. Work time runs from input polling through display presentation and audio queuing, before the frame pacer sleeps. Each demo advanced exactly 960,000,000 guest clocks in 60.000 wall seconds to the nearest millisecond.

| Workload | Frame work p99 | Longest frame work | Frames over 16.67 ms | Audio queue underruns |
| --- | ---: | ---: | ---: | ---: |
| Copper-Blitter | 9.012 ms | 10.770 ms | 0 | 0 |
| Robo-Soccer | 7.516 ms | 11.567 ms | 0 | 0 |
| 1024 × 768 panel | 8.371 ms | 9.055 ms | 0 | 0 |

The largest measured cost left 5.10 ms in the frame budget on this host. These measurements cover the stated programs, hardware, build and observation window. The repository's standard soccer and panel throughput benchmark is available as `make test-emulator-performance`. [Real-time target and measurement method](../adr/0025-emulator-realtime.md)

## HOST_MAX_CPU readout

The desktop reports the lowest per-frame ratio of guest edges to host work time across its last complete 60-frame window. As a check of the shipping readout, three separate native SDL runs used `--once --vblanks 600` and volatile disks. All three stopped at exactly 160,000,000 guest clocks. The final window reported 19.86 MHz for Copper-Blitter, 20.20 MHz for Robo-Soccer, and 24.08 MHz for the panel. These samples came from separate runs from the minute-long paced measurements above. The value measures workload-dependent headroom at the current clock.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
