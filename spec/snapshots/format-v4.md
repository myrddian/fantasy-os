<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v4

Format v4 snapshots the Phase 5a machine: [CPU v1](../microarchitecture/processor-v1.md) with the [ABI v6](../abi/c-odin-v6.md) interrupt input, 16 MiB of RAM, and the [v2 peripherals](../devices/mmio-v2.md). It replaces [v3](format-v3.md). Restore rejects v3 and older. A v3 snapshot describes 4 MiB of RAM and a 128 KiB disk and cannot be converted.

Superseded by [format v5](format-v5.md); restore rejects v4.

The monitor saves a complete machine at an edge boundary, after a CPU tick and a device tick, as in v3. Restoring starts from that same edge and replays the same later edges. Before the next edge Odin recomputes the IRQ level from the restored devices and calls `cons32_cpu_set_irq`. The stored IRQ sample is the level of the last `cons32_cpu_set_irq` call.

| Byte offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | `43 33 32 53 04 00 00 00`, ASCII C32S, version 4 and three zero bytes |
| 8 | 44,416 | 5,552 little-endian unsigned 64-bit CPU words, block v2 |
| 44,424 | 16,777,216 | RAM bytes in ascending address order |
| 16,821,640 | 131,072 | ROM bytes in ascending address order |
| 16,952,712 | 8,714,784 | Device payload v2 |

Total size is 25,667,496 bytes.

## CPU block v2

The block is the [format v3 CPU block](format-v3.md#cpu-block) with two reserved words defined. Its size stays 5,552 words.

| Index | Field | Notes |
| --- | --- | --- |
| 37 | IE | 0 or 1. Reset state 0 |
| 38 | IRQ sample | 0 or 1, the level of the last `cons32_cpu_set_irq` |
| 39–63 | Reserved | Zero |

The frame pointer (A12) and the native interrupt handler address (A13) are scratchpad words and are stored in the A scratchpad range, indices 128–383. Every other index and every field meaning is unchanged from v3.

Restore applies the [v3 validation](format-v3.md#restore-validation) with these changes. It rejects IE or the IRQ sample above 1 and any non-zero word in 39–63. The reset-state rule 4 (a `Fetch` phase with Waiting 0 requires words 0–431 zero) still holds for IE but not for the IRQ sample: the sample may be 1 in an otherwise reset CPU. No other rule depends on IE or IRQ.

## Device payload v2

The payload is the [v2 payload](format-v2.md) with a larger medium and the new text and interrupt state. The register block keeps its 352-byte size, and the order of the regions changes.

| Offset within device payload | Length | Contents |
| --- | --- | --- |
| 0 | 307,200 | Framebuffer |
| 307,200 | 1,024 | Palette |
| 308,224 | 512 | Sector buffer |
| 308,736 | 8,388,608 | Block medium, 16,384 sectors |
| 8,697,344 | 4,800 | Text RAM, cell order as in [mmio v2](../devices/mmio-v2.md#text-mode) |
| 8,702,144 | 4,096 | Font RAM, glyph 0 first |
| 8,706,240 | 352 | Little-endian u32 register words, 88 words |
| 8,706,592 | 8,192 | PCM ring as little-endian i16 samples |

The payload ends at byte 8,714,784. In machine snapshot offsets the regions begin at 16,952,712, 17,259,912, 17,260,936, 17,261,448, 25,650,056, 25,654,856, 25,658,952 and 25,659,304, and the file ends at 25,667,496.

The register block uses the v2 word indices. Words 0–18, 32–63 and 64–87 keep their v2 meaning. The new words fill reserved indices:

| Index | Contents |
| --- | --- |
| 19 | MODE, 0–2 |
| 20 | CURSOR, bits 15:0 |
| 21 | CURSOR_STYLE, bits 15:0 |
| 22 | IRQ PENDING, bits 4:0 |
| 23 | IRQ ENABLE, bits 4:0 |
| 24–31 | Reserved, zero |

Restore validates the device payload before it changes the CPU or memory. It rejects a MODE above 2, a CURSOR or CURSOR_STYLE above `FFFF`, a PENDING or ENABLE above `1F`, a non-zero reserved word, and all the v2 payload conditions. Snapshot bytes cover guest-visible device state including text RAM, font RAM and the interrupt controller, and the same replay rule as v2 applies: the run is deterministic given identical host events at the same virtual edges.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
