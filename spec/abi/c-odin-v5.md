<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v5

The public contract is [cons32.h](../../hardware/include/cons32.h). V5 describes the [CPU v1](../microarchitecture/processor-v1.md) core. It keeps the [v4](c-odin-v4.md) entry points and the bus protocol of [v3](c-odin-v3.md): `cons32_cpu_tick_bus`, `cons32_cpu_bus_request`, `cons32_memory_cycle`, `cons32_cpu_save` and `cons32_cpu_restore` have the same signatures, and Odin still evaluates the bus, ticks the CPU and then ticks the devices on every edge. Odin checks `cons32_cpu_abi_version()` equals 5 before allocating the CPU buffer. Nothing written for v4 runs unchanged, because the images, capacities and snapshot block changed.

## Capacities

| Resource | v4 | v5 |
| --- | --- | --- |
| Control store | 256 × 48 bits | 4,096 × 64 bits |
| A scratchpad | 16 words | 256 words |
| M scratchpad | 16 words | 16 words |
| Dispatch memory | 256 entries, unset sentinel 256 | 1,024 entries, unset sentinel 4,096 |
| Micro-return stack | 8 | 32 |
| Data stack buffer | none | 64 entries |
| Prefetch queue | none | 2 words |

`cons32_cpu_load_program` takes 4,096 64-bit control words and 1,024 16-bit dispatch entries. Each control word must decode under [microcode format v1](../microcode/format-v1.md). Each dispatch entry is a target below 4,096 or 4,096 for unset. The microcode image is [C32U v2](../microcode/format-v1.md): header `43 33 32 55 02 00 00 00` and 34,824 bytes. Odin rejects v0 images. Individual maintenance writes use the new widths. They are accepted only in Fetch with no NATIVE wait (the state after reset), Halted or Faulted, and are refused during a NATIVE Fetch wait. The DISPATCH_INDEX signal reflects only microcode DISPATCH. Native dispatch is observed through IR and IR_ADDRESS.

## Phases and faults

Phase values keep their v0 numbers: `Fetch` 0, `Execute` 2, `Halted` 3, `Faulted` 4 and `Bus_Wait` 6. Values 1 and 5, the old lookup and commit phases, are retired and never reported. The fault enum is unchanged, `None` 0 through `Micro_Trap` 8.

## Signals

Signals 0 to 9 keep their v0 meanings, with these clarifications. `INSTRUCTION` is the latched 64-bit microword. `A_OPERAND` and `M_OPERAND` report the L and M values of the most recently retired microword.

| Value | Signal | Meaning |
| --- | --- | --- |
| 10 | `NPC` | Native program counter |
| 11 | `IR` | Instruction register, the last opcode word dispatched |
| 12 | `DSP` | Logical data stack pointer |
| 13 | `RSP` | Return stack pointer |
| 14 | `TOS` | Top of the on-chip data stack buffer |
| 15 | `NOS` | Second entry of the buffer |
| 16 | `BUFFERED` | Entries on chip, 0–64 |
| 17 | `PREFETCHED` | Words in the prefetch queue, 0–2 |
| 18 | `NATIVE_MODE` | 1 once a microword has set native mode |
| 19 | `NATIVE_COUNT` | Native instructions dispatched |
| 20 | `DS_LIMIT` | Data stack overflow limit |
| 21 | `DS_BASE` | Empty data stack address |
| 22 | `RS_LIMIT` | Return stack overflow limit |
| 23 | `RS_BASE` | Empty return stack address |
| 24 | `IR_ADDRESS` | Byte address `IR` was fetched from |

An invalid selector returns zero. `TOS` and `NOS` report only the on-chip buffer. When `BUFFERED` is below 2 the host reads the remaining entries from RAM at the home addresses, using DSP.

## TRAP reason

A microcode TRAP still retires no instruction, updates no micro-PC and issues no bus request. The reason is TARGET bits 7:0 of the word, which sit at bits 52:45 of the 64-bit `INSTRUCTION`. A host reads it as `(INSTRUCTION >> 45) & 255`, not as the low byte used by v4.

## Snapshot block

`cons32_cpu_save` and `cons32_cpu_restore` transfer `CONS32_CPU_SNAPSHOT_WORDS` = 5,552 unsigned 64-bit words, up from 564 scalar words in v4. The block now holds the stack buffer, prefetch queue, native registers, the scratchpads, return stack, dispatch memory and the control store. A machine snapshot is [format v3](../snapshots/format-v3.md) with header `43 33 32 53 03 00 00 00`. It is 4,818,152 bytes. Odin rejects v1 and v2 snapshots, which describe the v0 CPU, and restore validates every word before it replaces any state.

## Native mode

The native ISA stays above this boundary, but the registers are now hardware. The native program counter, data and return stack pointers live in `NPC`, `DSP` and `RSP`, and hosts read them from the signals, not from A0–A2. The heap cursor remains in A3. The loader still copies validated code to guest RAM and installs the native microprogram as ordinary control words. Odin exposes the signals as `state.native` and reads scratchpad ranges through `cons32_cpu_read_scratch`.

The caller serializes operations on a machine, and each Odin machine owns its CPU buffer, RAM and ROM.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
