<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v15

ABI v15 extends [the packed native host interface](packed-native-v6.md) with the functions in
`cons32_machine.h`. Odin checks for version 15 before allocating CPU storage.

The caller supplies initialized CPU, RAM, ROM and peripheral storage for the duration of
`cons32_machine_run`. The runner advances at most the supplied clock budget and reports the
number of active clocks and retired microwords through its two output words. A zero budget
reports Idle and advances nothing. A trap stops the run. With `stop_at_terminal` set, the
runner stops on entry to Halted or Faulted, and an already terminal CPU reports Idle
without sampling IRQ. Otherwise it may sample the next IRQ level
on an Idle edge if the budget still has room. That sample advances neither CPU nor devices.

The runner samples IRQ, services the pending bus request, advances the CPU and then
advances the devices in the existing order. It may defer quiet device-counter writes
until the first device access, scheduled device event or return to the caller. All state
is current at return. The host owns input, pacing and observation between calls. Native
debug stops, profiling and bus traces retain single-edge observation.

`cons32_machine_vblank_clocks` computes the number of edges to a requested number of future
vblanks from the current video accumulator. Its result is independent of the 32-bit FRAME
counter wrapping. A request for zero vblanks returns zero. Snapshot v12 keeps its existing layout.

See [ABI v16](c-odin-v16.md) for the interrupt-wait phase.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
