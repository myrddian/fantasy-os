<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0007 · Native instruction set

**Status:** Accepted for Phase 3.

Use a 32-bit stack ISA with separate downward-growing data and return stacks. The hardware sees only ordinary microinstructions, scratchpad words and memory bus transactions. The native microprogram fetches and validates the opcode from guest RAM, then selects a handler through the hardware dispatch table. Subroutine calls use the guest return stack. The eight-entry micro-return stack remains available to microcode helpers.

Each opcode occupies one word. Literals and absolute control-flow addresses occupy a second word. A fixed word boundary and full-width literals make the first assembler, disassembler and FPGA traces straightforward. A register ISA would require dynamic register selection or larger dispatch tables, and packed opcodes would make fetch and validation more involved. Both remain future design options.

Use two-word cons cells in a bounded bump heap. Raw and tagged operations are explicit because both forms occupy the same word. Memory faults come from the existing bus. A generic microcode TRAP carries a reason byte without adding any native instruction semantics to the C core. The executable format specifies an initial code image and entry zero. It has no relocation or object linking in this phase.

**Amendment (Phase 5a):** [ADR 0010](0010-phase5a-platform-and-compiler.md) amends this decision: the native ISA gains v2 opcodes 18–3B and C32N v2 images. The rest of this record still holds.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
