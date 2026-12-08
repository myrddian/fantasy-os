<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v6

The public contract is [cons32.h](../../hardware/include/cons32.h). V6 is [v5](c-odin-v5.md) plus the interrupt input of [CPU v1](../microarchitecture/processor-v1.md#interrupt-input-abi-v6). Every v5 entry point, capacity, phase, fault, TRAP-reason rule and the bus protocol keep their v5 meaning and signature, except as stated here. Odin checks `cons32_cpu_abi_version()` equals 6 before allocating the CPU buffer. Nothing written for v5 runs unchanged: the machine snapshot, RAM size, disk size and microcode images changed.

## New entry point

```c
void cons32_cpu_set_irq(void *state, uint32_t level);
```

- `level` zero clears the CPU's IRQ sample and any nonzero value sets it. The call changes nothing else.
- Odin calls it **before every edge**, after the previous edge's device tick, with `(PENDING & ENABLE) != 0` from the [interrupt controller](../devices/mmio-v2.md#interrupt-controller). Host events that arrive between edges change device state, not the level. The level reaches the CPU on the next edge, so a source raised on edge e is seen on edge e + 1 (see [the timing rule](../microarchitecture/processor-v1.md#interrupt-input-abi-v6)).
- Odin calls it before every edge (`machine.run` sets it first), including after a machine reset or restore, with the level the devices give.
- The call is accepted in every phase, including `Halted` and `Faulted`. A halted or faulted CPU takes no interrupt.
- A warm reset of the CPU clears the sample and `IE`.

## New signals

Signals 0 to 24 keep their v5 meaning. The appended signals:

| Value | Signal | Meaning |
| --- | --- | --- |
| 25 | `IE` | Interrupts enabled, 0 or 1 |
| 26 | `IRQ` | The IRQ sample the CPU last received, 0 or 1 |

An invalid selector returns zero. `INSTRUCTION`, `NPC` and the other signals keep their v5 meanings. While the CPU runs vector 6 microcode, `NPC` still addresses the interrupted opcode until microcode changes it.

## Capacities and images

Capacities are the v5 capacities. `cons32_cpu_load_program` still takes 4,096 control words and 1,024 dispatch entries. The microcode container stays [C32U v2](../microcode/format-v1.md). Microcode format v1 gains the M source `IE` (27) and the destination `IE` (26), so a v5 microcode image that does not use those values decodes unchanged.

Native programs need two microcode images built from shared sources, selected by the C32N header version in `load_native`:

| Image | Selected by | Initialization |
| --- | --- | --- |
| v1 layout | C32N version 1 | The [v1 memory layout](../isa/native-v1.md#calling-convention) |
| v2 layout | C32N version 2 | The [v2 memory layout](../isa/native-v2.md#memory-layout) |

The v1-layout image is the v1 native microprogram unchanged: it dispatches only opcodes 00–17 and takes no interrupts, so v1 programs, their timing and their snapshots behave as before. The v2-layout image adds the v2 handlers and vector 6. The v1 loader accepts only opcodes 00–17 in a version 1 image (see [native ISA v2](../isa/native-v2.md#native-image)). The host writes no scratchpad to choose a layout.

## Snapshot block

`CONS32_CPU_SNAPSHOT_WORDS` stays 5,552. CPU block v2 is the [format v3 block](../snapshots/format-v3.md#cpu-block) with two reserved words defined: index 37 holds `IE` and index 38 holds the IRQ sample, each 0 or 1. Indices 39–63 stay reserved and zero. The frame pointer and the interrupt handler address are microcode scratchpad words A12 and A13, so they are inside the block already. A machine snapshot is [format v4](../snapshots/format-v4.md) with header `43 33 32 53 04 00 00 00` and 25,667,496 bytes. Restore rejects v3 and older, and validates every word before it replaces any state.

The caller serializes operations on a machine, and each Odin machine owns its CPU buffer, RAM and ROM.

Superseded by [ABI v7](c-odin-v7.md).

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
