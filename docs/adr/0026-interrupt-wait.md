<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0026 · CPU interrupt wait

**Status:** Proposed.

## Decision

Provide a native `WAITIRQ` instruction and a corresponding microsequencer operation.
With interrupts enabled, retirement parks the CPU at the next native PC and clears its
prefetch state. The first subsequent edge with sampled IRQ high clears interrupt enable
and enters the existing vector 6. The handler saves the continuation PC the same way it
does for an ordinary interrupt. With interrupts disabled, the instruction advances as a
normal native dispatch. This lets code in a masked context continue to run.

Waiting advances virtual clocks and devices. Only the CPU is parked. The C runner can
collapse consecutive quiet edges while IRQ is low. It still processes each device event
on its scheduled edge and observes any resulting interrupt on the next CPU edge. Host
input continues to arrive between batches. Single-edge execution uses the same state
transition and can observe the parked phase.

The kernel idle task yields once after creating the initial runnable task, then waits for
interrupts. The existing interrupt handler wakes tasks and selects a runnable task when
one outranks idle. Other guest polling and bus waits retain their ordinary transitions.

## Compatibility

Use native slot `45 00` in the stock dispatch table. Slot `44 00` remains available to
custom microcode. Save new snapshots as v13 and accept v12 snapshots without the
interrupt-wait extension. The CPU state is portable between single-edge and batched runs.
See the [edge and snapshot contract](../../spec/microarchitecture/interrupt-wait.md).

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
