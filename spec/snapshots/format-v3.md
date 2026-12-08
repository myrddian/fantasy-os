<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v3

Format v3 snapshots the CPU v1 machine ([processor-v1](../microarchitecture/processor-v1.md)). It replaces [v2](format-v2.md) and keeps its RAM, ROM and device layout. Restore rejects v1 and v2 snapshots, which describe the v0 CPU.

The monitor saves a complete machine at an edge boundary, after a CPU tick and a device tick. A snapshot includes an outstanding bus request, the latched microinstruction, the data stack buffer, the prefetch queue and the stores. Restoring starts from that same edge and replays the same later edges as the original run.

| Byte offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | `43 33 32 53 03 00 00 00`, ASCII C32S, version 3 and three zero bytes |
| 8 | 44,416 | 5,552 little-endian unsigned 64-bit CPU words |
| 44,424 | 4,194,304 | RAM bytes in ascending address order |
| 4,238,728 | 131,072 | ROM bytes in ascending address order |
| 4,369,800 | 448,352 | Device payload, unchanged from [v2](format-v2.md) |

Total size is 4,818,152 bytes.

Superseded by [format v4](format-v4.md); restore rejects v3.

## CPU block

Word indices are zero-based. Every field is stored as an unsigned value. Fields marked 32 bits must be below 2^32. Enumerations carry the values in the [ABI header](../../hardware/include/cons32.h).

| Index | Field | Notes |
| --- | --- | --- |
| 0 | Phase | `Fetch` 0, `Execute` 2, `Halted` 3, `Faulted` 4 or `Bus_Wait` 6 |
| 1 | Micro-PC | Below 4,096 |
| 2 | Flags | Bits Z 1, N 2, C 4 |
| 3 | Fault | Zero unless the phase is `Faulted`, then 1 to 8 |
| 4 | A operand | The L value of the last retired microword (signal 6) |
| 5 | M operand | The M value of the last retired microword (signal 7) |
| 6 | Dispatch index | Below 1,024 |
| 7 | MIR | The latched 64-bit microword (signal 5) |
| 8 | MIR valid | 0 or 1. Zero only in the reset state |
| 9 | Clocks | Total edges (64 bits) |
| 10 | Return depth | Micro-return stack depth, at most 32 |
| 11 | NPC | |
| 12 | IR | The last dispatched opcode, at most 255 |
| 13 | IR address | Byte address IR was fetched from |
| 14 | Native mode | 0 or 1 |
| 15 | Queued | Prefetch queue count, at most 2 |
| 16 | Waiting | 1 while a NATIVE dispatch waits in `Fetch` for its opcode, else 0 |
| 17 | Native count | NATIVE dispatches (64 bits) |
| 18–19 | Queue words | Word at NPC, then word at NPC + 4. Zero at and beyond Queued |
| 20–21 | Queue poisoned | 1 for an entry that got bus ERROR, whose word is zero. Zero at and beyond Queued |
| 22 | DSP | |
| 23 | RSP | |
| 24 | DS limit | |
| 25 | DS base | |
| 26 | RS limit | |
| 27 | RS base | |
| 28 | Buffered | Data stack entries on chip, at most 64 |
| 29 | Write-back state | 0 pending, 1 active, 2 done. It returns to 0 when the microword retires |
| 30 | Write-back floor | Index of the shallowest entry still to spill while active, else 0 when pending |
| 31 | Bus command | `Idle` 0, `Read` 1 or `Write` 2 |
| 32 | Bus address | |
| 33 | Bus data | |
| 34 | Bus lanes | |
| 35 | Bus waited | Edges the transaction has waited |
| 36 | Bus purpose | None 0, own 1, fill 2, spill 3, prefetch 4 |
| 37–63 | Reserved | Zero |
| 64–127 | Data stack buffer | Entry `i` is the word at depth `i + 1`. Zero at and beyond Buffered |
| 128–383 | A scratchpad | 256 words |
| 384–399 | M scratchpad | 16 words |
| 400–431 | Micro-return stack | 32 words, each below 4,096. Entries above the depth are stale and kept |
| 432–1455 | Dispatch memory | 1,024 entries, each at most 4,096 (4,096 is unset) |
| 1456–5551 | Control store | 4,096 microwords, each a valid decoded word |

The bus fields are all zero while the bus is free. The decoded microinstruction is not stored. Restore decodes the MIR. The prefetch arrival mark is not stored: each edge clears it before first use.

## Restore validation

Restore validates every word before it changes the CPU. A rejected restore leaves the CPU byte-for-byte unchanged and returns zero. It rejects:

1. Any 32-bit field above 32 bits, a MIR valid above 1, or a non-zero reserved word.
2. Any control word that does not decode (format-v1 rules), or any dispatch entry above 4,096.
3. A phase other than 0, 2, 3, 4 or 6, flags above 7, a fault that does not match the phase, a micro-PC at or above 4,096, a return depth above 32, a return address at or above 4,096, or a dispatch index above 1,023.
4. A phase of `Fetch` with Waiting 0 unless every word from index 0 to 431 (scalars, stack buffer, A, M and micro-return stack) is zero, the reset state. Any other phase needs MIR valid 1.
5. A MIR that is not the control word at the micro-PC in `Execute` and `Bus_Wait`, or not the HALT word in `Halted`.
6. Waiting set outside `Fetch`, without native mode, or when the MIR is not a NATIVE word.
7. Buffered above 64, entries at or beyond Buffered that are not zero, a write-back state above 2, a floor above 64, a pending write-back with a non-zero floor, or an active write-back whose floor is not below Buffered.
8. Queued above 2, native mode 0 with Queued above 0, queue words or flags at or beyond Queued that are not zero, a poisoned flag above 1, or a poisoned entry with a non-zero word.
9. A bus command above 2, or a free bus with other non-zero bus fields or phase `Bus_Wait`.
10. A busy bus with zero lanes or lanes above 15, a read with data or lanes other than all four, or a busy bus in `Halted` or `Faulted`.
11. A busy bus whose purpose does not match the rest of the state:
    - Fill: phase `Execute` or `Bus_Wait`, Buffered below 64, a read at DSP + 4 × Buffered.
    - Spill: phase `Execute` or `Bus_Wait`, Buffered above 0, a write at the home of the deepest entry carrying its value.
    - Prefetch: native mode, Queued below 2, a read of all four lanes at NPC + 4 × Queued. Any phase except `Halted` and `Faulted`.
    - Own: phase `Execute` or `Bus_Wait` and a MIR with MEM, RPOP or RPUSH, with the command, lanes and byte alignment that MEM operation latches, a read at RSP for RPOP, or a write at RSP - 4 for RPUSH.
    - In `Fetch` only a prefetch may be latched.

These checks admit only states that the edge procedure can produce. They do not prove the whole machine is consistent, such as the RAM contents that the buffer mirrors.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
