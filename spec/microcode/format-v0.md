<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

> Superseded by [microcode format v1](format-v1.md).

# Microinstruction encoding v0

Bits are numbered from least significant zero. A host integer carries the 48-bit word in its low bits. Bits 63:48 and every unused field must be zero.

| Field | Bits | Usage |
| --- | --- | --- |
| Class | 47:46 | 0 ALU, 1 JUMP, 2 DISPATCH, 3 BYTE |
| Operation | 45:42 | Class-specific operation |
| A source | 41:38 | A0–A15 for ALU, BYTE, LOAD and STORE |
| M source | 37:33 | 0–15 M0–M15, 16 zero, 17 one, for ALU, BYTE and DISPATCH |
| Destination | 32:27 | 0 discard, 1–16 A0–A15, 17–32 M0–M15, for ALU and BYTE |
| Field position | 26:22 | Least significant selected bit for BYTE and DISPATCH |
| Field width minus one | 21:17 | BYTE width from 1 to 32 or DISPATCH width from 1 to 8. Position + width must be at most 32 |
| Store byte mask | 16:13 | STORE only, 1–15 |
| Available | 12:8 | Reserved |
| Target | 7:0 | JUMP microaddress, TRAP reason or DISPATCH table base |

**ALU.** Operation 0 passes A, 1 passes M, 2 adds, 3 subtracts M from A, 4 ANDs, 5 ORs, 6 XORs and 7 inverts A. Results are modulo 2^32. Each operation sets Z for zero and N from bit 31. C is carry out for addition, one for subtraction without borrow, and zero otherwise. Discard suppresses writing to either bank and still commits flags.

**BYTE.** Operation 0 extracts the selected M field and right-aligns it with zero extension. Operation 1 replaces the selected A field with the corresponding number of low M bits, preserving other A bits. Both operations commit Z and N and clear C.

**JUMP.** Operation 0 jumps unconditionally. Operations 1 to 6 test Z, !Z, N, !N, C and !C respectively. A false condition falls through. Operation 7 is reserved. Operation 8 halts. Operation 9 pushes the following microaddress and jumps to the target. Operation 10 pops the return address and jumps to it. Operation 11 faults on Execute with `Micro_Trap`, leaving the micro-PC on the instruction. Its low byte is available in the latched word as a reason code. HALT and RET require a zero target. JUMP leaves flags and scratchpads untouched.

**DISPATCH.** Operation 0 extracts the selected field from M, adds the unsigned field to the table base and loads the target at that index. The sum must fit in eight bits. A missing table entry faults. A successful DISPATCH changes the micro-PC on its fourth edge. It leaves flags and scratchpads untouched. See the [processor design](../microarchitecture/processor.md).

**Memory.** ALU class operation 8 is LOAD. A supplies the address and the destination receives the word on READY. The M selector must be zero. Operation 9 is STORE. A supplies the address, M supplies the data and bits 16:13 select the enabled byte lanes. The destination selector must be zero. Both operations preserve flags and require zero target and field bits. See the [bus timing and memory map](../bus/memory-v1.md).

## Microassembler

Enter one instruction or directive per line. Mnemonics, register names and labels are case-sensitive. Separate operands with whitespace. Whitespace-only lines are ignored, and the source may begin with a UTF-8 BOM. A semicolon begins a comment. Labels match `[A-Za-z_][A-Za-z0-9_]*` and end with a colon. They can appear on a line by themselves or before an instruction. Labels may be referenced before their definition and must resolve to an emitted instruction. Explicit numeric targets may also point into HALT padding. Numbers are decimal or hexadecimal with a `0x` prefix. Register indices are decimal.

| Syntax | Operands |
| --- | --- |
| `ALU OP A M DEST` | `PASS_A`, `PASS_M`, `ADD`, `SUB`, `AND`, `OR`, `XOR`, `NOT` |
| `BYTE OP A M DEST POSITION WIDTH` | `EXTRACT` or `DEPOSIT` |
| `LOAD A DEST` | Aligned byte address from A, word result to DEST |
| `STORE A M BYTE_MASK` | Aligned byte address from A, data from M, enabled lanes 1–15 |
| `JMP TARGET`, `JZ TARGET`, `JNZ TARGET`, `JN TARGET`, `JNN TARGET`, `JC TARGET`, `JNC TARGET` | Microaddress or label |
| `CALL TARGET` | Microaddress or label |
| `RET`, `HALT` | None |
| `TRAP REASON` | Numeric byte 0–255 |
| `DISPATCH M POSITION WIDTH BASE` | M source, bit position, width and table base |
| `.dispatch INDEX TARGET` | Table slot 0–255 and a microaddress or label. Emits a table entry without advancing the microaddress |

A sources are `A0`–`A15`. M sources are `M0`–`M15`, `ZERO` or `ONE`. Destinations are any scratchpad register or `DISCARD`. Assembly starts at address zero. The assembler fills unallocated control words with HALT and absent dispatch entries with 256. It accepts up to 256 microinstructions and 64 KiB of source. Errors identify the source line and leave stdout empty.

## Portable program image

The standalone assembler emits a fixed-size image of 2,056 bytes. The monitor accepts this image as an optional input file.

| Byte offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | `43 33 32 55 01 00 00 00`, the ASCII magic C32U, container version 1 and three reserved zero bytes |
| 8 | 1,536 | 256 packed little-endian 48-bit microinstructions in address order |
| 1,544 | 512 | 256 little-endian unsigned 16-bit entries, each 0–255 for a target or 256 for a missing entry |

The monitor rejects an unsupported header, the wrong length, invalid instruction encodings and out-of-range dispatch entries. C validates both stores before changing machine state. No host struct layout is part of the format. Phase 1 and Phase 2 images still run in Phase 3. Earlier decoders reject opcodes that were reserved in their phase.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
