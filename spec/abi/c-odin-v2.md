<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v2

The public contract is [cons32.h](../../hardware/include/cons32.h). All integer arguments and results have explicit widths, including sizes and alignment. The C17 host and Odin target use the same C calling convention. V2 adds image loading, dispatch table maintenance, a lookup phase, stack and dispatch observations and their fault codes. V1 numeric selectors, events and phase values retain their meanings.

1. Check `cons32_cpu_abi_version()`, then obtain the required buffer size and alignment. Allocate matching host storage. Initialize it with `cons32_cpu_init()` for cold default state or with a successful `cons32_cpu_load_program()` for a specific image. The host owns the buffer lifetime and may operate independent buffers concurrently.
2. Keep hardware state opaque. Pass complete, separate arrays of 256 control words and 256 dispatch entries to the image loader. Each control word occupies the low 48 bits of a host integer. Each dispatch entry is a target 0–255 or the unset sentinel 256. The loader validates both arrays before replacing the stores and resetting execution. Individual maintenance writes require Fetch, Halted or Faulted. Warm reset retains both stores.
3. Run the C transition once per virtual edge. Odin can batch edges within a bounded host operation. Idle ticks preserve the clock. Single-instruction stepping runs up to four edges through retirement or fault, including when the caller has already executed part of the instruction.
4. Observe state and serialize access between edges. The monitor and MCP proof of concept each hold one machine. The MCP stdio loop processes one call at a time. A future multi-client transport needs a machine ownership policy.

The C component combinational API has no persistent side effects. CPU tick performs sequential changes from old state. The program image has its own [portable encoding](../microcode/format-v0.md). Future snapshots need a separately versioned format.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
