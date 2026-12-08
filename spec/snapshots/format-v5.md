<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v5

Format v5 snapshots the Phase 5c machine: [CPU v1](../microarchitecture/processor-v1.md) with the [ABI v7](../abi/c-odin-v7.md) `Memory_Error` vector, 16 MiB of RAM, and the [v2 peripherals](../devices/mmio-v2.md). It replaces [v4](format-v4.md). Restore rejects v4 and older. The machine, RAM, ROM and device payload are those of v4, and only the CPU block gains two words.

The monitor saves a complete machine at an edge boundary, as in v4. Restoring starts from that same edge and replays the same later edges, and Odin recomputes the IRQ level before the next edge as in v4.

| Byte offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | `43 33 32 53 05 00 00 00`, ASCII C32S, version 5 and three zero bytes |
| 8 | 44,416 | 5,552 little-endian unsigned 64-bit CPU words, block v3 |
| 44,424 | 16,777,216 | RAM bytes in ascending address order |
| 16,821,640 | 131,072 | ROM bytes in ascending address order |
| 16,952,712 | 8,714,784 | [Device payload v2](format-v4.md#device-payload-v2) |

Total size is 25,667,496 bytes, as in v4.

## CPU block v3

The block is [CPU block v2](format-v4.md#cpu-block-v2) with two reserved words defined. Its size stays 5,552 words.

| Index | Field | Notes |
| --- | --- | --- |
| 39 | Fault address | 32 bits. The bus address of the last `Memory_Error` that entered vector 7. Reset state 0 |
| 40 | FAULT_VECTOR | 0 or 1. Reset state 0 |
| 41–63 | Reserved | Zero |

Every other index and every field meaning is unchanged from v2.

Restore applies the [v4 validation](format-v4.md#cpu-block-v2) with these changes. It rejects a fault address of 2^32 or more, a FAULT_VECTOR above 1 and any non-zero word in 41–63. Both new words are zero in the reset state (rule 4: a `Fetch` phase with Waiting 0 requires words 0–431 zero, except the IRQ sample). Outside the reset state any 32-bit fault address is accepted, since the latch keeps its value after the fault is handled. Restore rejects a `Faulted` phase with fault `Memory_Error` (7) when Native mode (word 14) and FAULT_VECTOR are both 1, since that `Memory_Error` would have entered vector 7. No other rule depends on them.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
