<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 native ISA v1

Native code is little-endian and starts at byte address zero. An opcode occupies bits 7:0 of a 32-bit word. Bits 31:8 must be zero. The program counter advances by four bytes for each word read. Opcodes that take an operand read a second 32-bit word in full.

Stack descriptions list the top item on the right. Arithmetic is modulo 2^32. Comparisons return raw 0 or 1. Addresses are byte addresses and word operations require four-byte alignment. All instructions below execute in the native microprogram on the C clocked CPU.

| Opcode (hex) | Assembly | Data stack | Effect |
| --- | --- | --- | --- |
| 00 | `HALT` | — | Halt the CPU |
| 01 | `LIT word` | — → word | Push a full-width literal |
| 02 | `DUP` | x → x x | Duplicate top |
| 03 | `DROP` | x → — | Discard top |
| 04 | `SWAP` | x y → y x | Exchange top two |
| 05 | `ADD` | x y → r | Add |
| 06 | `SUB` | x y → r | Subtract y from x |
| 07 | `AND` | x y → r | Bitwise AND |
| 08 | `OR` | x y → r | Bitwise OR |
| 09 | `XOR` | x y → r | Bitwise XOR |
| 0A | `EQ` | x y → r | Word equality |
| 0B | `ULT` | x y → r | Unsigned less-than |
| 0C | `LOAD` | address → word | Read an aligned word |
| 0D | `STORE` | word address → — | Write an aligned word |
| 0E | `JMP address` | — | Transfer to the absolute address |
| 0F | `JZ address` | x → — | Transfer if x is zero |
| 10 | `CALL address` | — | Push following PC to the return stack and transfer |
| 11 | `RET` | — | Pop the PC from the return stack |
| 12 | `CONS` | car cdr → pair | Allocate two words and return a tagged pair |
| 13 | `CAR` | pair → car | Read the first word of a valid pair |
| 14 | `CDR` | pair → cdr | Read the second word of a valid pair |
| 15 | `TAG` | word → tag | Extract low two bits |
| 16 | `FIX` | word → fixnum | Encode the low 30 bits as a fixnum |
| 17 | `UNFIX` | fixnum → word | Check the tag and sign extend the 30-bit payload |

Tag 0 is a fixnum, tag 1 is a cons pointer, and tags 2 and 3 are reserved. An encoded fixnum has its signed 30-bit payload in bits 31:2. A cons pointer is its eight-byte-aligned guest address plus 1. CAR and CDR check alignment, tag and whether the cell lies in the allocated heap prefix. Callers can build lists from tagged words. Phase 3 has no reclamation or distinct NIL object.

## Calling convention

| Region | Inclusive byte addresses | Use |
| --- | --- | --- |
| Code and scratch | `00000000–000FFFFF` | Native image begins at zero. Unused RAM can hold program data |
| Pair heap | `00100000–002FFFFF` | Two-word cells, allocated upward |
| Data stack | `00300000–003EFFFF` | Empty SP at `003F0000`; push decrements before writing |
| Return stack | `003F0000–003FFFFF` | Empty RP at `00400000`; CALL decrements before writing |

Pass arguments on the data stack with the last argument on top. The callee consumes its declared arguments and leaves its declared result words. It must preserve deeper entries it does not own. CALL and RET only manipulate the return stack. There are no caller-visible registers or automatic frames. The next native PC, data stack pointer and return stack pointer are hardware registers (NPC, DSP and RSP, reported as `state.native` in hosts). Microcode keeps the heap cursor in A3.

The loader checks instruction encodings, image extent and absolute branch/call targets against instruction boundaries. Active guest RAM is writable and has no protection. Runtime fetches, including from guest-modified code, go through the bus. Opcode words with nonzero high bits trap. Unknown low-byte opcodes fault through an unset dispatch entry. Stack bounds and opcode words with nonzero high bits enter hardware vectors that raise reasons 1 to 4 and 8. Microcode checks the heap and pointers (reasons 5 to 7). See [processor v1](../microarchitecture/processor-v1.md) for the vectors. A fault stops the machine at the faulting microinstruction. Changes made by earlier microinstructions within that native instruction may already be visible. In particular, a trap can leave operands of the trapping instruction on the stack: CAR, CDR and UNFIX traps and binary-operation traps do not pop them. A JZ on an empty stack traps with NPC at its operand word, and a LIT that would overflow the data stack is suppressed with NPC at its operand word.

| Microcode TRAP reason | Meaning |
| --- | --- |
| 1 | Data stack underflow |
| 2 | Data stack overflow |
| 3 | Return stack underflow |
| 4 | Return stack overflow |
| 5 | Pair heap exhausted |
| 6 | Invalid pair pointer |
| 7 | Invalid fixnum tag |
| 8 | Invalid high bits in opcode word |

## Native image and source

The image starts with `43 33 32 4e 01 00 00 00` (C32N, version 1 and three zero bytes). The rest is one to 262,144 native words, loaded contiguously into RAM starting at zero. The image includes only opcode and operand words. The loader clears RAM and installs the native microprogram before executing. ROM is preserved.

The assembly format uses case-sensitive mnemonics, one instruction per line, an optional `label:` prefix and `;` comments. LIT takes a decimal or hexadecimal word, from signed −2^31 through unsigned 2^32−1. Branch and call targets take a label or an unsigned byte address. The disassembler emits numeric targets and byte addresses in comments, so its output can be reassembled.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
