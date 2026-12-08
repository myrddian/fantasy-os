<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v3

The public contract is [cons32.h](../../hardware/include/cons32.h). V3 extends [v2](c-odin-v2.md) with the synchronous memory bus and scalar snapshot transfer. Previous phase, event and fault numbers retain their meanings. Odin checks the ABI version before allocating its CPU buffer.

- `cons32_cpu_bus_request` copies the current command, address, data, byte mask and number of wait edges into caller-owned scalar outputs. It does not advance time.
- `cons32_memory_cycle` evaluates and commits the memory side of one edge using host-owned RAM and ROM buffers of the specified sizes. A response uses bits 31:0 for data, bit 32 for READY and bit 33 for ERROR. Odin calls it only while a request is active.
- `cons32_cpu_tick_bus` samples the response and advances one edge. The original `cons32_cpu_tick` entry point models a disconnected bus, returning a memory error when an instruction waits for one.
- Bus Wait lengthens a memory microinstruction, so single-instruction stepping now runs up to six edges. A ROM read is the longest case.
- `cons32_cpu_save` and `cons32_cpu_restore` transfer 564 scalar words into or out of a separate caller-owned buffer. Restore validates before replacing state. Odin handles the byte-order conversion and the memory regions in the [snapshot format](../snapshots/format-v1.md).

The caller serializes operations on a machine. Each Odin machine owns its own CPU buffer, RAM and ROM. See the [bus contract](../bus/memory-v1.md) for edge ordering.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
