<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Phase 2 synchronous memory bus

Addresses are unsigned 32-bit byte addresses. The CPU issues aligned 32-bit transactions with four byte enables. Bit 0 enables the byte at the request address and maps to data bits 7:0. Bit 3 enables the byte at address + 3 and maps to bits 31:24.

| Address range | Device | Permissions | Wait edges before READY |
| --- | --- | --- | --- |
| `00000000–003FFFFF` | 4 MiB RAM | Read and write | 1 |
| `FFFE0000–FFFFFFFF` | 128 KiB ROM | Read | 2 |
| `F0000000–F005FFFF` | [Memory-mapped devices](../devices/mmio-v1.md) | Per device | 0 |
| All other addresses | Unmapped | None | 0, returns ERROR |

Cold initialization fills RAM and ROM with zero. A host ROM image replaces a prefix of the ROM, with the rest zero-filled. Installing microcode or resetting execution preserves both memory regions and cancels any CPU request in flight.

1. A microword that needs a transaction waits in the MIR until its other requirements are met.
2. The CPU latches the request, enters Bus Wait and presents it after that edge.
3. On each following edge Odin samples the unchanged request, invokes the C memory or device endpoint, and ticks the CPU with the response. The elapsed wait counter counts completed edges with READY low. The fixed RAM and ROM latencies use that counter.
4. READY completes the request. Writes change enabled memory bytes once on this edge. Successful reads commit the loaded value to the microword's destination, which may be any DEST including TOS and NPC. The CPU retires and advances the micro-PC on the same edge. FLAGS on a MEM microword commits from the ALU result, which is the address (see [processor v1](../microarchitecture/processor-v1.md) and [format v1](../microcode/format-v1.md)).
5. READY with ERROR faults as `Memory_Error` without changing memory, scratchpads, flags or the micro-PC. Unaligned addresses, ROM writes and unmapped addresses return ERROR on the first response edge.

The CPU-side timing is in [processor v1](../microarchitecture/processor-v1.md#bus-unit-and-timing). A memory microword to RAM takes three edges from latch to retire, a ROM read four, a device access two and a bus error two. One CPU owns the bus and only one request may be active. Device-specific timing is defined by the MMIO specification. Interrupt signals and arbitration remain to be designed.

The monitor shows each bus response edge, including WAIT, READY and ERROR. The MCP CPU state includes the currently pending request and its wait counter. The simulator has no wall-clock input.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
