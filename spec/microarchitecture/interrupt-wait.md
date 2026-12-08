<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Interrupt wait

This extends [packed native fetch and admission](native-fetch-v6.md). See
[ADR 0026](../../docs/adr/0026-interrupt-wait.md), the [native ISA](../isa/native-v6.md),
and [snapshot v13](../snapshots/format-v13.md).

## Retirement and wake

The stock `45 00` native handler is a single `WAITIRQ` microword. Its encoding is
`8000000040000000`. SEQ is 8, M is ZERO (16), and the other encoded fields are zero.
Other words with SEQ 8 are invalid. Executing the microword outside native mode faults
with `Bad_Instruction`. With IE clear, it retires and requests the ordinary native
admission step, with its existing bus and fault timing.

With IE set, the microword retires and enters phase 7, `Interrupt_Wait`, even if the sample on
that edge is already high. It preserves the continuation NPC, clears the operand latch,
empties the fetch queue and cancels an outstanding prefetch. A bus response delivered on the
retire edge is sampled before retirement as usual. Native IR, its address and the dispatch
counter still describe the last admitted instruction. The wait has no guest stack effect.

Every subsequent parked edge increments the 64-bit clock modulo 2⁶⁴ and returns Advanced.
When its sampled IRQ is high, that edge clears IE, leaves the parked phase and loads
microaddress 6. It retires no microword and does not admit a native opcode. Vector entry
does not require a fetched instruction. Ordinary prefetch can resume on the wake edge.
The first vector microword executes on the next edge. The handler saves the unchanged
continuation NPC, and IRET resumes ordinary admission at that exact slot.

## Device and host timing

Parked edges advance peripherals normally. A timer, vblank or other device event that sets
an enabled pending bit during its device tick on edge E is first visible to the sleeping
CPU on E+1. An IRQ already high before a parked edge wakes the CPU on that edge. Host FIFO
input reaches the controller through its regular device tick. The interrupt controller's
source enables and acknowledgement rules carry forward.

The scalar runner and accelerator share this timing. When parked with IRQ low, the C
runner can account for a span of quiet edges in one operation. It stops the span at the
next device event or the caller's budget, whichever comes first. Device event edges
preserve timer, disk, sound, video, and level IRQ ordering. The host samples asynchronous
input between bounded batches as before.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
