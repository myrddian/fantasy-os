<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Microinstruction encoding v1

This file is normative for microcode v1. It formalizes [ADR 0009](../../docs/adr/0009-cpu-v1.md) and supersedes [format v0](format-v0.md). Execution semantics are in the [processor v1 specification](../microarchitecture/processor-v1.md).

Bits are numbered from least significant zero. A microword is a 64-bit little-endian integer. Every bit is defined. Reserved values decode as `Bad_Instruction`.

| Bits | Field | Values |
| --- | --- | --- |
| 63:60 | SEQ | 0 NEXT, 1 JUMP, 2 CALL, 3 RET, 4 NATIVE, 5 DISPATCH, 6 HALT, 7 TRAP, 8 WAITIRQ (ABI v16), 9–15 reserved |
| 59:57 | COND | 0 always, 1 Z, 2 NZ, 3 N, 4 NN, 5 C, 6 NC, 7 reserved. Gates any SEQ except NEXT. A false condition falls through to NEXT. NEXT requires 0 |
| 56:45 | TARGET | JUMP and CALL address, TRAP reason in bits 7:0, DISPATCH base in bits 9:0 |
| 44:41 | ALU | 0 PASS_L, 1 PASS_M, 2 ADD, 3 SUB (L − M), 4 AND, 5 OR, 6 XOR, 7 NOT (L), 8 SHL, 9 SHR, 10 SAR (shift L by M bits 4:0), 11 MUL (low 32 bits), 12 EXTRACT (M field), 13 DEPOSIT (M into L field), 14–15 reserved |
| 40:39 | L | 0 A[A_ADDR], 1 TOS, 2 NOS, 3 DEEP, the entry at the depth A_ADDR names ([ADR 0033](#stack-depths-adr-0033)) |
| 38:31 | A_ADDR | A scratchpad read address, the context selector of CTX, or the depth of DEEP, DEST DEEP and DEST XCHG |
| 30:26 | M | 0–15 M0–M15, 16 ZERO, 17 ONE, 18 FOUR, 19 TOS, 20 NOS, 21 NEXT_WORD, 22 NPC, 23 IR, 24 DSP, 25 RSP, 26 RPOP, 27 IE (ABI v6), 28 FAULT_ADDRESS, 29 IR_ADDRESS (ABI v7), 30–31 reserved |
| 25:24 | DEST_KIND | 0 none, 1 A, 2 M space, 3 reserved |
| 23:16 | DEST | A index, or M space: 0–15 M0–M15, 16 TOS, 17 NOS, 18 NPC, 19 DSP, 20 RSP, 21 RPUSH, 22 DS_LIMIT, 23 DS_BASE, 24 RS_LIMIT, 25 RS_BASE, 26 IE (ABI v6), 27 FAULT_VECTOR, 28 MRET_CLEAR (ABI v7), 29 CTX, 30 DEEP, 31 XCHG (ADR 0033), 32–255 reserved |
| 15:14 | STACK | 0 none, 1 PUSH, 2 POP, 3 POP2 |
| 13:11 | MEM | 0 none, 1 LOAD, 2 STORE, 3 LOADB, 4 STOREB, 5–7 reserved |
| 10 | FLAGS | Commit Z, N and C from the ALU result |
| 9:5 | POSITION | EXTRACT, DEPOSIT and DISPATCH field position |
| 4:0 | WIDTH − 1 | Field width. Position + width must be at most 32. DISPATCH width is at most 10 |

## Decode validity

A microword is valid only if every rule holds. The CPU checks them when the microword reaches the MIR, and the microassembler and image loader check them before accepting a word. Any violation decodes as `Bad_Instruction`.

1. SEQ ≤ 8 and COND ≤ 6. COND ≠ 0 requires SEQ ≠ NEXT.
2. HALT is exactly `0x6000000000000000`. WAITIRQ is exactly `0x8000000040000000`.
   See the [interrupt-wait transition](../microarchitecture/interrupt-wait.md).
3. RET and NATIVE require TARGET 0. TRAP requires TARGET ≤ 255.
4. DISPATCH requires TARGET ≤ 1023, WIDTH − 1 ≤ 9, ALU not EXTRACT or DEPOSIT, and MEM 0.
5. ALU ≤ 13, M ≤ 31 and DEST_KIND ≤ 2. Kind 0 requires DEST 0. Kind 2 requires DEST ≤ 31. (ADR 0033: L 3 and DEST 30 and 31 are valid. ABI v7: M 28, M 29, DEST 27 and DEST 28 are valid. In v6 the limits were 27 and 26, and before v6 26 and 25.)
6. MEM ≤ 4.
7. POSITION and WIDTH − 1 must be 0 unless ALU is EXTRACT or DEPOSIT, or SEQ is DISPATCH. In those cases position + width ≤ 32.
8. At most one of: MEM ≠ 0, M = RPOP, DEST = RPUSH.
9. A DEST of DSP or DS_BASE requires STACK 0.
10. A microword with its own bus transaction (MEM ≠ 0, M = RPOP or DEST = RPUSH) may not use SEQ TRAP, SEQ DISPATCH or M = NEXT_WORD. The transaction would complete before `Micro_Trap`, `Dispatch_Missing`, `Dispatch_Overflow` or a poisoned-word `Memory_Error` faults on the retire edge, so a fault would no longer suppress every effect of the microword.

11. A microword that names a depth (L DEEP, DEST DEEP or DEST XCHG) has A_ADDR 0–62 or 255. It may not use L A, M CTX, or with A_ADDR 255 M NEXT_WORD. DEST XCHG requires STACK 0, and DEST DEEP may not use PUSH: with TOS in a register, the PUSH writes the old TOS to the buffer, and the buffer has one write port.

Rules that follow from the field layout are not repeated. NEXT, JUMP and CALL place no extra constraint on TARGET, other fields are unconstrained where no rule names them, and A_ADDR is any value. A microword has one M field, so it cannot consume NEXT_WORD twice. Register-dependent conditions, such as NEXT_WORD outside native mode, fault at execution.

## Interrupt enable (ABI v6)

M source `IE` reads the interrupt-enable bit as 0 or 1, from the state before the edge like the other M sources. DEST `IE` writes bit 0 of the ALU result to `IE` and ignores the other bits. The trace prints the full 32-bit ALU result as `IE=XXXXXXXX`. A microword may use `IE` as source and destination together. DEST `IE` adds no decode rule. The interrupt itself, vector 6 and the dispatch-boundary rule are in the [processor specification](../microarchitecture/processor-v1.md#interrupt-input-abi-v6). The C32U container is unchanged: it is still version 2, since only new field values became valid.

## Fault vector and addresses (ABI v7)

M source `FAULT_ADDRESS` reads the fault-address latch, the bus address of the access whose `Memory_Error` last entered vector 7. M source `IR_ADDRESS` reads the address of the opcode the last NATIVE dispatch consumed. Both read the state before the edge like the other M sources and add no decode rule. DEST `FAULT_VECTOR` writes bit 0 of the ALU result to `FAULT_VECTOR` and ignores the other bits, like DEST `IE`, and the trace prints the full ALU result as `FAULT_VECTOR=XXXXXXXX`. With the bit set, a native-mode `Memory_Error` enters vector 7: see the [processor specification](../microarchitecture/processor-v1.md#memory-error-vector-abi-v7). DEST `MRET_CLEAR` ignores the value and empties the micro-return stack at the end of the microword, after any CALL push or RET pop of the same microword, so CALL with it does not return. The trace prints the ALU result as `MRET_CLEAR=XXXXXXXX`. Under the rules of every destination, a microword suppressed by its own fault or by vectors 1–4 or 7 does not clear. The C32U container is unchanged at version 2.

## Stack depths (ADR 0033)

[ADR 0033](../../docs/adr/0033-stack-exchange.md) gives a microword one more data-stack access, at a depth d counted from TOS = 0. A_ADDR 0–62 names d directly. A_ADDR 255 names the decoded operand of the current native instruction, read from the operand latch without consuming it. An operand depth with no valid operand, or above 62, faults `Bad_Instruction` at fault point 1. Admission sends a deeper stack-depth operand to a far dispatch entry instead (see the [processor specification](../microarchitecture/processor-v1.md#data-stack)), so stock handlers never fault this way.

- **L DEEP** reads the entry at depth d before the edge, like TOS and NOS.
- **DEST DEEP** writes the ALU result to the entry at depth d.
- **DEST XCHG** writes the old TOS to the entry at depth d and then the ALU result to TOS. At d = 0 TOS gets the result.

d is counted before step 3, the STACK operation, and DEST DEEP and DEST XCHG write before it. So `PASS_L TOS ZERO -> DEEP POP` stores TOS over the entry at depth d and pops, and `PASS_L DEEP ZERO -> TOS PUSH` copies it to a new TOS. The entries 0 through d must be on chip and in the logical stack, as for TOS and NOS: missing ones are filled from their homes, and a stack with no entry at depth d enters vector 1. Since d ≤ 62, a PUSH beside it still fits the 64-entry buffer after its spill.

## ALU

Results are modulo 2^32. The shift count is M bits 4:0. SHR is logical and SAR replicates bit 31. EXTRACT returns `(M >> POSITION) & mask` with `mask = 2^WIDTH − 1`. DEPOSIT replaces the field of L at POSITION with the low WIDTH bits of M and preserves the other L bits. MUL returns the low 32 bits of the product.

Flags follow v0. Z is set for a zero result and N comes from bit 31. C is carry out of ADD and no-borrow from SUB, and zero for every other operation. FLAGS commits all three from the ALU result. Without FLAGS the flags are unchanged. CALL, RET, DISPATCH and NATIVE do not touch flags.

## Memory data

For LOAD and STORE the byte address must be word aligned, and the lane mask is `0xF`. For byte operations `addr` is the ALU result.

| Operation | Bus address | Lane mask | Data |
| --- | --- | --- | --- |
| STOREB | `addr & ~3` | `1 << (addr & 3)` | `(M & 0xFF) << 8*(addr & 3)` |
| LOADB | `addr & ~3` | read | `(word >> 8*(addr & 3)) & 0xFF` |

## Microassembler

Enter one microword or directive per line. Mnemonics, register names and labels are case-sensitive. Separate tokens with whitespace. Whitespace-only lines are ignored, and the source may begin with a UTF-8 BOM. A semicolon begins a comment. Labels match `[A-Za-z_][A-Za-z0-9_]*` and end with a colon. They can appear on a line by themselves or before a microword. A label may be referenced before its definition and must resolve to an emitted microword. Numbers are decimal or hexadecimal with a `0x` prefix. Register indices are decimal.

After the optional label, a microword is a list of clauses in any order. A microword has at most one clause of each kind. A repeated kind is an error.

| Clause | Syntax |
| --- | --- |
| Datapath | `OP L M` for `PASS_L`, `PASS_M`, `ADD`, `SUB`, `AND`, `OR`, `XOR`, `NOT`, `SHL`, `SHR`, `SAR` and `MUL`. `EXTRACT L M POSITION WIDTH` and `DEPOSIT L M POSITION WIDTH` |
| Destination | `-> DEST` |
| Flags | `FLAGS` |
| Stack | `PUSH`, `POP` or `POP2` |
| Memory | `LOAD`, `STORE`, `LOADB` or `STOREB` |
| Sequencing | `[IF Z\|NZ\|N\|NN\|C\|NC] JMP T`, `CALL T`, `RET`, `NATIVE`, `DISPATCH M POSITION WIDTH BASE`, `HALT`, `TRAP N` or `WAITIRQ`. HALT and WAITIRQ are unconditional. |

Omitted clauses default to the datapath `PASS_L A0 ZERO`, no destination and NEXT. `T` is a label or a number 0–4095. POSITION is 0–31 and WIDTH is 1–32, or 1–10 for DISPATCH. BASE is 0–1023 and N is 0–255. DISPATCH's M operand sets the M field. A datapath clause in the same microword must name the same M, and a different M is an error.

| Token class | Tokens |
| --- | --- |
| L | `A0`–`A255` (L 0 with A_ADDR set), `TOS` (1), `NOS` (2), `DEEP` or `DEEP.d` (3, A_ADDR 255 or d) |
| M | `M0`–`M15`, `ZERO`, `ONE`, `FOUR`, `TOS`, `NOS`, `NEXT_WORD`, `NPC`, `IR`, `DSP`, `RSP`, `RPOP`, `IE`, `FAULT_ADDRESS`, `IR_ADDRESS` in field order 0–29 |
| DEST | `A0`–`A255` (kind 1), then in M space `M0`–`M15`, `TOS`, `NOS`, `NPC`, `DSP`, `RSP`, `RPUSH`, `DS_LIMIT`, `DS_BASE`, `RS_LIMIT`, `RS_BASE`, `IE`, `FAULT_VECTOR`, `MRET_CLEAR`, `CTX`, then `DEEP` or `DEEP.d` and `XCHG` or `XCHG.d` (30 and 31, A_ADDR 255 or d) |

The assembler applies the decode validity rules and reports a violation as an error. A `TOS` L operand sets A_ADDR to 0. A depth `d` is decimal, 0–62. When the L operand and the destination both name a depth they must name the same one; the canonical text writes the suffix on each.

Four directives are available. `.dispatch INDEX TARGET` fills dispatch slot 0–1023 with a label or an address and does not advance the micro-address. `.org ADDRESS` moves the micro-address forward to ADDRESS, filling the gap with HALT. It rejects an address below the current one or above 4,095. `.include "FILE"` assembles FILE in place of the directive, as if its lines stood there. `.traps PREFIX` makes every later `TRAP N` in assembly order, across `.include` boundaries, assemble as `JMP PREFIXN` with the same condition and other clauses, where N is written in decimal, so `.traps trap_` turns `IF Z TRAP 9` into `IF Z JMP trap_9`. `.traps` with no prefix restores real TRAP words. PREFIX must be a valid label, and `PREFIXN` must label an emitted microword, otherwise the TRAP line is an error. The native v3 image uses it to share handler sources with the v1 and v2 images ([native ISA v3](../isa/native-v3.md#native-image)). Assembly starts at address zero. The assembler fills unallocated control words with HALT and absent dispatch entries with 4,096. It accepts up to 4,096 microwords and 64 KiB of source in each file. Errors identify the file and the line within it, and leave stdout empty.

`.include` stands alone on its line, optionally followed by a comment. It takes no label. FILE is a double-quoted path with no quote or semicolon in it, resolved relative to the directory of the file that contains the directive. Labels, the micro-address and dispatch entries are shared by every file, so a label defined in one file can be referenced from another. A file may be included more than once, but not while it is already being read: an `.include` that names a file in the chain of files currently open, including the file itself, is an error (`Circular .include`). Includes nest at most 16 files deep, counting the top file. An error inside an included file names that file and its line. A missing or unreadable file is reported on the `.include` line.

## Portable program image

The standalone assembler emits a fixed-size image of 34,824 bytes. The monitor accepts it as an optional input file.

| Byte offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | `43 33 32 55 02 00 00 00`, the ASCII magic C32U, container version 2 and three reserved zero bytes |
| 8 | 32,768 | 4,096 little-endian 64-bit microwords in address order |
| 32,776 | 2,048 | 1,024 little-endian unsigned 16-bit entries, each 0–4,095 for a target or 4,096 for a missing entry |

The monitor rejects an unsupported header, including container version 1, the wrong length, invalid microword encodings and out-of-range dispatch entries. C validates both stores before changing machine state. No host struct layout is part of the format.

## Trace format

Each retired microword prints one line:

```
clock NN  uPC XXX  <canonical source>
```

`NN` is the clock counter after the retiring edge in decimal, with at least two digits. `XXX` is the micro-PC of the microword as three uppercase hex digits. Two spaces separate the parts. A microword whose NATIVE dispatch faults or enters vector 5 still retired, so its line prints. A microword suppressed by its own fault or by vectors 1–4 prints no line.

The canonical source prints clauses in this order, separated by single spaces: datapath, `-> DEST`, `FLAGS`, the stack operation, the memory operation, then the optional `IF c` followed by the sequencing clause. A NEXT microword with no other clause prints nothing in the sequencing position. The datapath prints as `OP L M`, with `POSITION WIDTH` appended for EXTRACT and DEPOSIT. It is omitted when it is `PASS_L A0 ZERO`, or `PASS_L A0` with any M in a DISPATCH microword. If nothing else would print, the default datapath prints.

Numbers in the canonical source follow ruling R1.

| Item | Rendering | Example |
| --- | --- | --- |
| JMP and CALL targets | `0x%03X` | `CALL 0x007` |
| DISPATCH base | minimal hex `0x%X` | `DISPATCH M0 0 1 0x20` |
| TRAP reason, positions and widths | decimal | `TRAP 8`, `EXTRACT TOS ZERO 8 4` |
| Register and scratchpad indices | decimal | `A12`, `M3` |

After the source, three optional fields follow in this order, each preceded by two spaces.

| Field | Condition | Rendering |
| --- | --- | --- |
| `-> uPC XXX` | The next micro-address is not uPC + 1. Omitted for HALT, when the edge faults, and when NATIVE enters the Fetch wait | Three uppercase hex digits |
| `NAME=XXXXXXXX` | A destination was written | `NAME` is the destination's canonical name, such as `A2`, `M0`, `TOS` or `RPUSH`. The value written follows as eight uppercase hex digits. For LOAD and LOADB it is the loaded value |
| `Z=n N=n C=n` | FLAGS is set | The committed flags, each 0 or 1 |

For the three-microword example in the [processor v1 specification](../microarchitecture/processor-v1.md), the trace is:

```
clock 02  uPC 000  ADD A0 ONE -> A0  A0=00000001
clock 03  uPC 001  ADD A0 ONE -> A0 FLAGS  A0=00000002  Z=0 N=0 C=0
clock 04  uPC 002  HALT
```

## Indexed context extension (native v5.1, ABI v12)

With the v5.1 profile only, M value 30 and M-space destination value 29 encode `CTX`.
Either form requires `PASS_M`, L = 0, MEM = 0, and neither RPOP nor RPUSH. A_ADDR is the
context index. The source and destination forms cannot appear in one word. All other decode
rules apply. Reads accept indices 11–19. Writes accept indices 11–14 and 17.
For example, `PASS_M A18 CTX FLAGS` tests the latest explicit MEM reply and
`PASS_M A14 TOS -> CTX POP NATIVE` stores TOS bit 0 in FAULT_CONTROL. The trace names
the destination `CTX`.

Indices 11–14 name FAULT_COUNT, FAULT_FIRST, FAULT_KIND and FAULT_CONTROL. Reads observe
the start of the edge. A write to COUNT replaces it and clearing it also clears FIRST and
KIND. FIRST and KIND take the entire u32 value. CONTROL takes bit 0.
Index 15 (CLOCK_LO) reads the low word of the pre-edge clock count and
captures the high word from the same sample only on retirement. A stall or a
suppressed microword leaves the latch untouched. Indices 16 (CLOCK_HI) and 17
read the captured high word. Writing index 17 replaces the entire latch.
Index 18 reads the latest own refusal. Index 19 reads the exact current vector 7 cause
and is only accessible to microcode. [Bus memory v6](../bus/memory-v6.md#cpu-handling)
defines when the CPU updates these fields.

To assemble with this extension, pass `--profile=5.1` before the source path. The
`.redispatch INDEX TARGET` directive in that mode replaces a slot with a prior `.dispatch`
entry. It renames no labels and uses the same index and target ranges as `.dispatch`.
Ordinary assembly remains strict about duplicate entries and profile-reserved words.
C32U keeps its byte layout and requires explicit profile selection from the importer
to accept words using the extension.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
