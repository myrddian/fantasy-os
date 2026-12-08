<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 native ISA v5

Native v5 extends the layout-only native v4 delivered with ADR 0016 and retains the CPU v1
datapath. Native v1–v4 and their C32N headers retain their meanings. The v4 layout, RAM-size read, system stack spaces and initial empty pair
tuple remain the base for v5. The v3 trap frame keeps its existing size and field meanings.
[Native v3](native-v3.md) · [Native v4](native-v4.md) · [ADR 0018](../../docs/adr/0018-lisp-world.md)

## Pair tuple

The tuple consists of the unsigned byte addresses `base`, `cursor`, and exclusive `limit`.
A7 holds `base`, A3 holds `cursor`, and A9 and M9 mirror `limit`. At reset they are all
`RAM_TOP − 0x200000`. The v5 reset microprogram also keeps `RAM_TOP` in A20 independently of
the active stack bases. `CONS`, `CAR`, and `CDR` keep their v1 encoding and semantics using this
tuple. The valid allocated prefix for raw pair access is `[base, cursor)`. A managed Lisp
runtime validates live occupancy itself. The tuple enforces a range on raw pair instructions.
[Native v1 pair operations](native-v1.md)

| Opcode | Instruction | Stack effect |
| --- | --- | --- |
| `3D` | `PAIRSET` | descriptor-address → — |

`PAIRSET` reads three little-endian words at `address`, `address + 4`, and `address + 8` in that
order. The operand must be word aligned and satisfy `address ≤ RAM_TOP − 12`. All tuple fields
must be eight-byte aligned and `base ≤ cursor ≤ limit ≤ RAM_TOP`. All checks and reads precede
tuple writes. An invalid descriptor address or tuple traps with reason 13. A missing operand
traps with reason 1, and a bus error during a checked read follows the existing reason 12 rule.
These failure paths leave the tuple and logical operands as they were. On success consume the
descriptor operand and write all four scratchpad words before the next native dispatch. As
with existing instructions, interrupts are taken at native dispatch boundaries. `PAIRSET` sets
machine state and has no task ownership check. The kernel's pair-arena API adds that check.

`RDCTX` gains read-only operand selectors. It pushes the raw word without changing the tuple.

| Selector | Word |
| --- | --- |
| 8 | `base` |
| 9 | `cursor` |
| 10 | `limit` |

`WRCTX` retains selectors 0–7. Invalid selectors still trap with reason 11. The checked v5
kernel context switch saves the three pair words after the existing eight-word context prefix
and restores them with `PAIRSET` while interrupts are off. Install the tuple before replacing
the outgoing data stack pointer. Fresh ordinary tasks and tasks without a pair arena use the
empty reset tuple. A managed Lisp pair arena installs `(base, limit, limit)` so its raw `CONS`
traps before writing. The runtime reuses cells through its own allocator and live bitmap.

## Trap and opcode space

Reason 13 means an invalid `PAIRSET` descriptor address or tuple. Deliver it through the existing
trap mechanism. Reasons 1–12 are unchanged. Bits 31:8 of an opcode word must still be zero. Codes
`3E` through `FF` remain unassigned. Lisp arithmetic overflow, object access, closure calls,
allocation and collector barriers are checked runtime operations. Existing `FIX` retains its
native semantics.

## Images and tools

C32N v5 begins with `43 33 32 4E 05 00 00 00`. It uses the v4 image structure, RAM-dependent
load limit and address-zero boot entry. Select `microcode/native/stack-v5.uasm` by that version.
An unknown version or invalid size fails before altering machine state. The microcode image
still uses C32U v2. The assembled v5 image uses 417 non-HALT microwords through `0x1A3` and
94 dispatch entries, within the 4,096-word and 1,024-entry physical stores.

The assembler accepts `.version 5`, `PAIRSET` and the new `RDCTX` operands for a v5 image.
Disassembly emits `.version 5`. The assembler and compiler retain their 12 MiB code limits,
while the loader checks the image against the selected machine's RAM. `cons32cc --isa=5`
selects the v5 standalone image or ELF code target.
The compiler provides the eleven-word `__builtin_switch_context_v5` and the raw
`__builtin_pairset`. The existing eight-word builtin remains available. A loaded kernel ELF object and its user ELF objects run on the machine's selected
native microprogram. A Lisp band carries a required native ISA version in its own header.
[C context switch v1](../lang/c-builtins-v1.md#context-switch) · [Lisp band v1](../lisp/band-v1.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
