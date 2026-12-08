<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0021 · Microcoded block operations

**Status** Proposed.

## Context

Guest graphics and sound need predictable bulk transfers. The same operations can accelerate
LIBC and Lisp byte buffers. The CPU already owns the bus and its microprogram can transfer
each unit with existing LOAD, STORE, LOADB and STOREB operations. The current v5.0 Lisp world
uses PAIRSET and the original task context, so its image keeps the same microprogram.

## Decision

Select the extension with the v5.1 profile. The C32N header changes byte five to 1, and old
C32N headers still choose the old stores. MOVEW, MOVEB, FILLW, FILLB and OUTW use
opcodes 3E–42. Bounded 32-unit chunks let the CPU take interrupts at native boundaries.
Completed units commit before a later fault. The guest data stack retains the remaining
transfer state across a task switch. Successful instructions return zero. A flagged refusal
returns the count still outstanding. A strict refusal uses the precise device fault trap.

Word operations use aligned operands. Byte operations allow any alignment. MOVE chooses a
safe direction for overlap, and OUTW issues repeated stores at one device address. The
forward and backward loop paths share the same native encoding and handle short counts in
one dispatch.

The instructions use the existing single bus master. The ABI leaves the documented
kernel trap and memory rules in force. Tests check native addresses, effects, edges and
replay. [Native ISA v5.1](../../spec/isa/native-v5.1.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
