<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Synchronous memory bus v6

Under the native v5.1 profile a mapped peripheral or graphics access may complete with
`READY | REFUSED`. The legacy profile returns its original `READY | ERROR` for these
operations. [Bus memory v5](memory-v5.md) still defines the address map, wait edges, requests
and ordinary responses. [Peripherals v7](../devices/mmio-v7.md) lists the mapped operations
that refuse.

| Response bits | Meaning |
| --- | --- |
| 31:0 | Read data |
| 32 | READY |
| 33 | ERROR |
| 34 | REFUSED |
| 39:35 | Reserved, zero |
| 47:40 | Refusal code |
| 63:48 | Reserved, zero |

A refused response has READY set, ERROR clear and a code from the table. A refused operation
does not change device state. An affected read returns `FF` in the selected lanes and zero in
the remaining lanes. A refused write returns zero in the data bits.

| Code | Reason |
| --- | --- |
| 1 | Direction |
| 2 | Width |
| 3 | Value |
| 4 | Busy |
| 5 | Full |
| 6 | Locked |
| 7 | Sealed |

The peripheral window resolves on its first response edge. The large graphics window resolves
after one wait edge. Refusals and successes therefore take two or three edges respectively from
issue through completion in those windows. Alignment and lane-mask errors, inaccessible memory,
unmapped registers and gaps, and ROM writes keep their ERROR timing.

## CPU handling

An explicit MEM transaction samples the response on the terminal edge. An accepted or ERROR
response clears the latest own refusal reply. A refused response replaces it with the current
kind, increments the sticky count up to `FFFFFFFF` and captures the first address and kind
when the previous count was zero. Kind encodes the reason with bit 8 set for a write. Prefetch,
automatic data-stack fill or spill, and return-stack bus transfers treat refusal as ERROR.
These implicit transfers leave the refusal state alone. A poisoned prefetch faults on
consumption.

With strict clear, the explicit microword retires and uses the selected read result normally.
A refused write changes neither memory nor the prefetched copy of the addressed word. With
strict set, the CPU records the refusal and suppresses the faulting microword. Under native
vectoring, vector 7 captures the exact aligned bus address and kind, and the native v5.1
handler delivers reason 14. An ordinary ERROR that enters vector 7 replaces the cause with
zero and delivers reason 12. A strict refusal without native vectoring stops with Memory_Error.
Later handler memory activity can replace the latest own reply and leaves the vector 7 cause
intact. Reset clears the refusal state and sets strict.

An aligned native LOADH uses the existing full-word read and extraction. A native STOREH
checks the reply for its low byte before issuing the high byte. A low-byte refusal ends the
operation. If the low byte succeeds and the high byte refuses, the low-byte write persists
in either strict mode. Each byte independently resolves mapping and ownership on its
response edge.

Superseded by [bus memory v7](memory-v7.md), which maps the glyph map and glyph RAM in the graphics window.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
