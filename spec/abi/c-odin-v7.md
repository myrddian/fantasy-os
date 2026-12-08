<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v7

The public contract is [cons32.h](../../hardware/include/cons32.h). V7 is [v6](c-odin-v6.md) plus the `Memory_Error` vector of [CPU v1](../microarchitecture/processor-v1.md#memory-error-vector-abi-v7) ([ADR 0011](../../docs/adr/0011-phase5c-kernel.md)). Every v6 entry point, capacity, phase, fault, TRAP-reason rule and the bus protocol keep their v6 meaning and signature, except as stated here. Odin checks `cons32_cpu_abi_version()` equals 7 before allocating the CPU buffer. The machine snapshot changed to format v5. The v1 and v2 native microcode images are unchanged, byte for byte, and behave as under v6 because they never set `FAULT_VECTOR`.

## New entry point

```c
bool cons32_cpu_stack_buffer(const void *state, uint32_t index, uint32_t *value);
```

- It reads on-chip data stack entry `index`, where 0 is TOS, 1 is NOS and so on, into `*value` and returns true.
- At or past the number of entries on chip (signal `BUFFERED`), it writes 0 to `*value` and returns false. That includes every index of 64 or more.
- Deeper entries are not on chip. The host owns RAM and reads them at their home addresses, `DSP + 4 × depth index`, as written back. A debugger merges the two views.
- It changes no state and is valid in every phase. `<stdbool.h>` is included by `cons32.h`, and Odin binds the result as `bool`.

## New signals

Signals 0 to 26 keep their v6 meaning. The appended signals:

| Value | Signal | Meaning |
| --- | --- | --- |
| 27 | `FAULT_ADDRESS` | The fault-address latch: the bus address of the last `Memory_Error` that entered vector 7, or 0 since reset |
| 28 | `FAULT_VECTOR` | 0 or 1. When 1, a native-mode `Memory_Error` enters vector 7 instead of `Faulted` |

An invalid selector returns zero. While the CPU runs vector 7 microcode, `NPC`, `IR` and `IR_ADDRESS` describe the native instruction as the processor specification states for each source. The phase is `Execute` and `FAULT` is 0, since the machine did not stop.

## Native images

`load_native` selects a third microcode image for C32N version 3, built from the same shared sources:

| Image | Selected by | Initialization |
| --- | --- | --- |
| v3 | C32N version 3 | The [v2 memory layout](../isa/native-v2.md#memory-layout), with the trap delivery of [native ISA v3](../isa/native-v3.md) |

The v1 and v2 images and their selection are those of [v6](c-odin-v6.md#capacities-and-images).

## Microcode encodings

Microcode format v1 gains M source `FAULT_ADDRESS` (28), M source `IR_ADDRESS` (29) and M-space destinations `FAULT_VECTOR` (27) and `MRET_CLEAR` (28), which empties the micro-return stack. A v6 microcode image that does not use those values decodes unchanged. `MRET_CLEAR` adds no signal or snapshot word, since `RETURN_DEPTH` already reports and stores the depth. The C32U container stays version 2. A warm reset clears `FAULT_VECTOR` and the latch.

## Snapshot block

`CONS32_CPU_SNAPSHOT_WORDS` stays 5,552. CPU block v3 is [CPU block v2](../snapshots/format-v4.md#cpu-block-v2) with index 39 holding the fault-address latch and index 40 holding `FAULT_VECTOR`. Indices 41–63 stay reserved and zero. A machine snapshot is [format v5](../snapshots/format-v5.md), with header `43 33 32 53 05 00 00 00` and 25,667,496 bytes. Restore rejects v4 and older and validates every word before it replaces any state.

The caller serializes operations on a machine, and each Odin machine owns its CPU buffer, RAM and ROM.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
