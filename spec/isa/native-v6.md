<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 native ISA v6

**Proposed by [ADR 0024](../../docs/adr/0024-packed-native-instructions.md).** This draft defines the
replacement encoding. CPU and validation fixtures are in [native fetch v6](../microarchitecture/native-fetch-v6.md).
Object, tool and disk changes are in the [packed software contract](../abi/packed-native-v6.md).

## Instructions

Instruction addresses are byte addresses. The low bit must be zero. The bus still fetches aligned
32-bit words in little-endian order. Within a word, the lower-address slot is bits 15:0 and the
higher-address slot is bits 31:16. A slot's opcode byte is at its lower address. The next byte is
its extension. Let `P` be the address of the first slot.

- Opcodes `00–42` keep their meanings in [v1](native-v1.md), [v2](native-v2.md), [v3](native-v3.md),
  [v4](native-v4.md), [v5](native-v5.md) and [v5.1](native-v5.1.md). The addressing, checks, memory
  effects and stack effects of those operations carry forward, subject to the fetch and native PC
  rules below.
- `43` is `NOP`. It takes no operand and changes only the instruction position and dispatch
  observations. Its stock handler is one `NATIVE` microword.
- `45` is `WAITIRQ`. It takes no operand. With IE set it parks until the next sampled IRQ,
  then enters vector 6 with the following slot as the continuation. With IE clear it
  continues to native admission. See the [edge contract](../microarchitecture/interrupt-wait.md).
- An instruction with no operand has extension zero and occupies two bytes. A nonzero extension
  for such an opcode is an illegal header.
- An operand opcode with its own opcode byte occupies two bytes and decodes its extension as in
  the table. A long instruction starts with byte `FE`, uses the original operand opcode as its
  extension, and reads its 32-bit operand little-endian at `P + 2`. It occupies six bytes and may
  be used for any operand of that opcode, including one that fits the short form. The two operand
  slots have no independent interpretation during admission.
- `46` is `MOVER`, `47` is `FILLR` and `48` is `MOVEK`, the [rectangle operations](#rectangle-operations).
  Each takes no operand and has the stack effect `desc → result`.
- `49` is `XCH n` and `4A` is `PUT n`, the [stack exchanges](#stack-exchange), and `PICK n` (`2D`)
  joins them. Each takes a stack-depth operand.
- `4B` is `STACKROOM` and `4C` is `LIVEPAIR`. Both take zero extension.
- `44` and `4D–FD` with zero extension are available for custom no-operand instructions through the
  writable dispatch table. The stock table leaves these slots unset, which gives
  `Dispatch_Missing`. Nonzero extensions for those opcodes are illegal. `FF` is an illegal low
  byte with any extension. A long prefix with any extension other than an operand opcode is
  an illegal header, including `FE FE`. `FF FF` is illegal in either half of an aligned word,
  so an all-ones null page remains a reason-8 trap when it is executable RAM.

In the table, `u` is the unsigned extension byte, `s` is its signed two's complement value, and
all decoded values are 32-bit words. Short control transfers have even targets by construction.

| Opcode | Short operand | Long operand |
| --- | --- | --- |
| `01 LIT` | `s`, −128 through 127 | Full bit pattern |
| `0E JMP`, `0F JZ`, `10 CALL` | `P + 2 + 2*s` modulo 2³² | Absolute byte address |
| `2D PICK`, `49 XCH`, `4A PUT` | `u`, stack depth 0 through 255 | Unsigned stack depth |
| `30 ENTER` | `4*u`, 0 through 1,020 frame bytes | Unsigned frame byte count |
| `32 LDL`, `33 STL`, `34 LEAL` | `−4*(u+1)`, offsets −4 through −1,024 | Signed byte offset |
| `39 RDCTX`, `3A WRCTX` | `u`, context selector | Unsigned context selector |

A decoded context selector outside the instruction's valid set is reason 11, as in v5.1. Raw long
`ENTER` still rounds up or traps as in v2. Arithmetic retains its existing stack operands. Word
data accesses, stack homes, frame sizes and data pointers retain their preceding alignment
requirements. Code addresses stored in word locations may have bit 1 set.

| Source or effect | Bytes at the instruction address |
| --- | --- |
| `ADD` | `05 00` |
| `NOP` | `43 00` |
| `WAITIRQ` | `45 00` |
| `XCH 1`, `PUT 62`, `PICK 300` | `49 01`, `4A 3E`, `FE 2D 2C 01 00 00` |
| `LIT -1` | `01 FF` |
| `LIT 128` | `FE 01 80 00 00 00` |
| `LIT.long 0x12345678` | `FE 01 78 56 34 12` |
| `LDL -4`, `LDL -1024` | `32 00`, `32 FF` |
| `LDL.long 0` | `FE 32 00 00 00 00` |
| `JMP 0xFE` at `0x100` | `0E FE` |
| `JMP 0x02`, `JMP 0x200` at `0x100` | `0E 80`, `0E 7F` |
| Illegal header | `05 01`, `FE 05`, `FE FE`, `FF FF` |

## PC, continuation and traps

`NPC` is the next byte address to admit. Admission consumes a complete instruction, sets
`IR_ADDRESS` to `P`, sets `IR` to the zero-extended canonical opcode, and advances `NPC` by its full
two- or six-byte length modulo 2³². An instruction starts only on admission. A successful `CALL`
pushes `P + 2` or `P + 6` as appropriate. `CALLI` pushes `P + 2`. An untaken `JZ` consumes the
full encoding and resumes at the next instruction. Native PC writes preserve all 32 bits.

Vector 6 preempts admission. Its saved NPC is exactly the pending instruction address, including
an upper slot or the first slot of a long instruction. `IRET` restores that byte address and
admits from it again. A raw control transfer may seek any byte address. An odd target fails at
the next admission as a native fetch `Memory_Error`. A raw jump to an even operand slot starts a
fresh decode at that address. Generators and object entry-point validators target instruction
starts delimited by the encoding.

Reason 8 (illegal header) and reason 10 (no interrupt handler) report the pending candidate
in both PC and NPC. Return-stack overflow during vector-6 entry retains v5.1 reason 4 with
PC equal to the last admitted IR_ADDRESS and NPC equal to the interrupted address. For reason
12, PC is the candidate's start for an admission error and the last admitted
instruction's start for an executing memory error. On an admission error, NPC still equals PC
and the fault address identifies the first required byte in the failed word, or the odd target.
An executing memory error keeps the normal continuation NPC and reports the data access address.
A long instruction's fetch fault happens before any of its handler's effects, including the
condition pop of `JZ` and the return-stack check and push of `CALL`. The preceding instruction
can have retired on the same edge. Trap frame layout, reason numbers and stack restoration
carry forward. The v5.1 strict-refusal context stays attached to architectural data transactions.

`PAIRSET` remains `3D`. `MOVEW`, `MOVEB`, `FILLW`, `FILLB` and `OUTW` remain `3E–42`. A block
still reassigns NPC to its own `IR_ADDRESS` at the 32-unit boundary when work remains. Each
successful re-entry is one dispatch and IRQ/IRET preserves the same restart address and the
progress operands. The protected opcode interval for reason 15 is exactly `[P, P + 1]`; a byte
operation may touch the adjacent slot if it meets the other overlap and address rules. Word
coherence still invalidates the whole queued fetch word. A fault within a chunk reports PC `P`
and the operands given by [block progress](#block-progress-and-faults).

`RDCTX`/`WRCTX` keep their respective v5.1 selector sets, including the pair arena, fault and
clock behavior. All Lisp tagging, return-stack, task switch, interrupt, trap and accelerated
media capabilities of v5.1 carry forward. `SWAP` is `XCH 1` in one microword
([ADR 0033](../../docs/adr/0033-stack-exchange.md)), with identical successful results and trap
inputs.

## Stack exchange

[ADR 0033](../../docs/adr/0033-stack-exchange.md) makes access below the top of the data stack
as cheap as access to TOS. Depth n counts from TOS, which is depth 0, so `x_n` is the entry n
below the top before the instruction.

| Opcode | Name | Stack effect | Effect |
| --- | --- | --- | --- |
| `2D` | `PICK n` | `x_n … x_0 → x_n … x_0 x_n` | Copies `x_n` to a new top. `PICK 0` is `DUP` |
| `49` | `XCH n` | `x_n … x_0 → x_0 … x_n` | Swaps TOS and `x_n`. `XCH 0` changes nothing, `XCH 1` is `SWAP` |
| `4A` | `PUT n` | `x_n … x_0 → x_0 … x_1` | Stores TOS over `x_n`, then pops. `PUT 0` is `DROP`, `PUT 1` drops NOS |

Every depth is valid, in the short form (0 through 255) and the long form (any unsigned word).
The stack must hold an entry at depth n, n + 1 entries, otherwise the instruction traps with
reason 1 and changes nothing. `PICK` then needs room to push, otherwise reason 2. Both checks
precede any change, so an n of 2³⁰ or more traps with reason 1, as `PICK` always has.

**Near and far.** For n up to 62 the instruction works on the stack buffer: one microword, one
clock when its entries are on chip, plus a fill of 3 edges for each entry between the on-chip
entries and depth n. For n above 62 admission dispatches the far entry `0x200 + opcode`
([native fetch](../microarchitecture/native-fetch-v6.md)), whose handler works on the home
address in RAM with a load or a store, as v2's `PICK` did: about 9 clocks for `PICK`, 14 for
`XCH`. Both give the same results and traps, so the boundary is a timing property only.

**Interrupts, task switches and hosts.** Each instruction is atomic: the near forms are one
microword and the far forms reach no admission point before they end. They add no
architectural state. `SPILL`, task switches, snapshots, the debugger and the MCP observe API
see the logical data stack as before, and an entry an exchange moved is in the buffer or at its
home like any other.

Measured clocks (`make bench-xch`), straight-line from RAM with the entries on chip:

| Instruction | Clocks |
| --- | ---: |
| `SWAP`, `XCH 1`, `XCH 5`, `XCH 62` | 1 |
| `PICK 5` with `PUT 6`, or with `DROP` | 2 for the pair |
| `LDL` with `STL`, for comparison | 9 for the pair |
| `PICK 70` with `DROP`, far | 10 for the pair |
| `XCH 70`, far | 14 |
| `XCH 7` with depths 4 to 7 in RAM | 11 |

## Block progress and faults

[ADR 0029](../../docs/adr/0029-fast-block-operations.md) replaces the per-unit progress rule of
[v5.1](native-v5.1.md#chunks-and-progress). Opcodes, operands, results, checks, chunks of at most
32 units and backwards residuals are unchanged.

- **Progress.** A block writes its operands back to the data stack only when a chunk ends with
  units left, on a flagged refusal and at completion. Inside a chunk the stack keeps the operands
  the chunk started with, and the in-flight state is CPU scratchpad, so a snapshot taken inside a
  chunk replays it exactly.
- **Faults.** A conventional bus error (reason 12) or a strict refusal (reason 14) inside a chunk
  leaves the operands as they were at that chunk's start. The units before the failing access are
  stored, the failing unit is not, and the fault address latch names the failing access. Faulting
  tasks are killed, so nothing resumes from the exact unit.
- **Flagged refusals** still consume the three operands and return the exact number of units
  outstanding, as in v5.1.

## Block operation timing

Count edges from the dispatch of the block to the next native dispatch. The fixtures are those of
`make bench-blocks` (`tools/blockbench`): three long LITs, the block and HALT, with operands
outside the live data-stack homes. RAM targets use `00007000`–`00008000`. Draw-page targets write
the 1024 × 768 page at `F0100000` with buffered raster 1 enabled. Explicit backward cases set bit
31. A 33-unit block is the first chunk and then the redispatched one-unit chunk. Starting cache
residency and prefetch can change the prerequisite waits. The bench measures these numbers; no
test checks them.

When both ranges end below `80000000` the block runs an unchecked loop. RAM ends below `10000000`
and nothing answers between there and `F0000000`, so only the device windows can refuse, and the
choice never changes a result. Any other range takes a checked loop that tests the reply of every
device access. Inside a chunk each further unit costs:

| Loop | Edges per unit | Bus transaction edges |
| --- | ---: | --- |
| MOVEW or MOVEB, unchecked | 8 | RAM read and write, 6 |
| MOVEW or MOVEB, checked, RAM to graphics memory | 10 | RAM read and graphics write, 6 |
| FILLW or FILLB, unchecked | 5 | RAM write, 3 |
| FILLW or FILLB, checked, to graphics memory | 6 | Graphics write, 3 |
| OUTW to sound SRAM | 8 | RAM read 3, port write 2 |

| Operation | Target | 1 unit | 2 units | 32 units | 33 units by chunk |
| --- | --- | ---: | ---: | ---: | --- |
| MOVEW forward | RAM | 46 | 54 | 294 | 301 + 46 |
| MOVEW explicit backwards | RAM | 47 | 55 | 295 | 300 + 47 |
| MOVEB forward | RAM | 46 | 54 | 294 | 301 + 46 |
| MOVEB explicit backwards | RAM | 45 | 53 | 293 | 298 + 45 |
| FILLW | RAM | 36 | 41 | 191 | 196 + 36 |
| FILLB | RAM | 36 | 41 | 191 | 196 + 36 |
| OUTW | Sound SRAM | 47 | 55 | 295 | 299 + 47 |
| MOVEW forward | Draw page | 52 | 62 | 362 | 369 + 52 |
| MOVEW explicit backwards | Draw page | 53 | 63 | 363 | 368 + 53 |
| MOVEB forward | Draw page | 52 | 62 | 362 | 369 + 52 |
| FILLW | Draw page | 39 | 45 | 225 | 230 + 39 |
| FILLB | Draw page | 39 | 45 | 225 | 230 + 39 |

The longest span without an interrupt point is a full checked MOVEW or MOVEB chunk with its
continuation dispatch, 369 edges. This excludes the wait of an access that meets a Blitter operand lock, which adds the blit's remaining edges and follows the rule of [Blitter signalling](../devices/mmio-v10.md#blitter-signalling). A rectangle operation's longest measured span is longer, 820
edges, and is given under [rectangle timing](#rectangle-timing).

## Rectangle operations

[ADR 0029](../../docs/adr/0029-fast-block-operations.md) adds three operations on a rectangle of
rows in memory. Each pops the address of a descriptor, works through the rectangle and pushes the
result. The result is 0 when the rectangle is done. After a flagged refusal it is the positive
count of units outstanding.

| Opcode | Name | Effect |
| --- | --- | --- |
| `46` | `MOVER` | Copies the source rectangle to the destination |
| `47` | `FILLR` | Stores bits 7:0 of word 1 in every destination byte |
| `48` | `MOVEK` | Copies, skipping each source byte equal to the key |

The descriptor is 8 words. It must be word-aligned and lie entirely in RAM.

| Word | Field |
| --- | --- |
| 0 | Destination address of the next unit |
| 1 | Source address of the next unit, or the fill value for FILLR |
| 2 | Destination stride in bytes |
| 3 | Source stride in bytes (ignored by FILLR) |
| 4 | Width in bytes |
| 5 | Rows remaining |
| 6 | Bytes done in the current row, written by the operation |
| 7 | Key byte for MOVEK, in bits 7:0 |

**Transfers.** The current row starts at word 0 minus word 6, and the operation transfers its
bytes from word 6 to the width. Each later row starts one stride further on. MOVER and FILLR
transfer words when words 0 and 1 (for MOVER), both strides, the width and word 6 are all
multiples of 4, and bytes otherwise. MOVEK always transfers bytes. A unit is the size of one
transfer.

**Validation.** At the start of an instruction, before any transfer, the operation checks the
descriptor and traps with reason 15, as the block operations do:

- a descriptor that is unaligned or does not end at or below the RAM end;
- otherwise, a width of 0 or 0 rows returns 0 with nothing written;
- a destination stride, or for MOVER and MOVEK a source stride, below the width;
- word 6 at or above the width;
- a rectangle that does not lie in RAM, in `F0000000–F005FFFF` or in `F0100000–F02FFFFF`;
- a rectangle that meets the live data-stack homes `[DSP, DS_BASE)`;
- a source or destination that meets the descriptor `[D, D + 32)`, whose words 0, 1, 5 and 6 a
  chunk end rewrites, so the bytes copied never depend on when interrupts arrive;
- a destination that meets the opcode slot `[P, P + 1]`;
- for MOVER and MOVEK, a source and destination that overlap, as below.

The region, stack-home, descriptor and opcode checks use each rectangle's span, from its next
unit to the end of its last row, `(rows − 1) × stride + width − word 6` bytes long. Bytes in the
gaps between rows count, so a gap that holds the stack homes, the descriptor or the opcode also
traps. A span that needs more than 32 bits traps.

Source and destination are refused only when their spans meet and then:

- **with unequal strides,** always, as the Blitter refuses unequal strides (result 5);
- **with one stride `S`,** only when a source row and a destination row share a byte. With
  `r = |src − dst| mod S`, using words 0 and 1, that is when `r < width` or `r > S − width`.
  Columns side by side on one surface therefore copy. The test treats the first row as whole,
  so a resumed descriptor can also be refused for bytes of its first row that are already done.

**Chunks and progress.** A chunk is 32 transfers. A MOVEK chunk is 64 bytes or 8 rows, whichever
comes first, because of the 937-edge interrupt bound (a narrow row costs more edges per byte).
The first chunk of an instruction that validated its descriptor is a quarter of that, so the
validation adds to a short span. When a chunk ends with work left, the operation writes words 0,
1, 5 and 6 and reassigns NPC to `P`, as the block operations do. FILLR leaves word 1 as it is,
and the operation never writes words 2–4 or 7. Completion pushes 0 and leaves the descriptor as
the last chunk started, so word 5 may still be nonzero: the result, not the descriptor, says that
the rectangle is done. The descriptor and the operand on the stack are all a task switch needs.

**Continuation.** A chunk end sets the scratchpad word A51 to `D + 24` as it redispatches. An
entry continues from the CPU scratchpad, without reading or checking the descriptor again, only
when A51 equals TOS + 24. An entry that finds A51 at 24 or more clears it, and so do vector 6
and vector 7, so after `IRET` or a delivered fault the instruction starts again from its
descriptor and validates it.
Any other A51 value takes the full entry. A51 is reserved for this in the
[scratchpad conventions](native-v2.md#scratchpad-conventions): custom microcode leaves it zero.
Between a chunk end and its redispatch no instruction runs, so only a writer outside the
instruction stream can change the descriptor there: the host through a debugger stop or memory
API, or another bus master writing RAM. Such a change is not seen by the continuation, and the
next chunk end overwrites words 0, 1, 5 and 6.

**Faults and refusals.** A bus error or strict refusal inside a chunk leaves the descriptor as
the chunk started, and the fault address latch names the failing access, as for the block
operations. A flagged refusal ends the instruction with the exact count of units outstanding,
the refused unit included. The descriptor keeps the chunk start, and the latest own reply still
names the refusal. Counting units from the descriptor's next unit, the refused unit is the one
at index `total − result`, where `total` is the units the descriptor describes.

### Rectangle timing

The fixtures of `make bench-blocks` are a long LIT of the descriptor address, the operation and
HALT, with the descriptor after the code. RAM rectangles use `00100000` and `00200000`. Draw-page
rectangles write the 1024 × 768 page at `F0100000` with a 1024-byte stride. The source rows are
packed at the width. The bench measures these numbers; no test checks them. Inside a segment each
further unit costs:

| Loop | Edges per unit |
| --- | ---: |
| MOVER, RAM to RAM | 8 |
| MOVER, RAM to graphics memory | 9 |
| MOVER, from graphics memory | 10 |
| FILLR, RAM | 5 |
| FILLR, graphics memory | 6 |
| MOVEK, RAM to RAM, byte stored or skipped | 9 or 6 |
| MOVEK, RAM to graphics memory, byte stored or skipped | 10 or 6 |
| MOVEK, from graphics memory, byte stored or skipped | 11 or 7 |

One row of 1, 2, a chunk and a chunk plus one units. A full chunk is the quarter-size first
chunk and then a continuation.

| Operation | Target | 1 unit | 2 units | Chunk | Chunk + 1 |
| --- | --- | ---: | ---: | --- | --- |
| MOVER words | RAM | 92 | 100 | 168 + 207 | 168 + 215 |
| MOVER bytes | RAM | 93 | 101 | 169 + 207 | 169 + 215 |
| FILLR words | RAM | 72 | 77 | 124 + 135 | 124 + 140 |
| FILLR bytes | RAM | 73 | 78 | 125 + 135 | 125 + 140 |
| MOVEK | RAM | 96 | 105 | 250 + 447 | 250 + 456 |
| MOVER words | Draw page | 107 | 116 | 190 + 231 | 190 + 240 |
| MOVER bytes | Draw page | 108 | 117 | 191 + 231 | 191 + 240 |
| FILLR words | Draw page | 87 | 93 | 146 + 159 | 146 + 165 |
| FILLR bytes | Draw page | 88 | 94 | 147 + 159 | 147 + 165 |
| MOVEK | Draw page | 111 | 121 | 280 + 495 | 280 + 505 |

Whole rectangles, from the first dispatch to HALT's. Strides are 1024 unless shown. In the
last rows the wide-product check (a stride of `0x10000`, or 65,537 rows) and the one-stride
overlap test, marked "=", add to the first chunk.

| Operation | Source and target | Edges | First chunk | Longest span |
| --- | --- | ---: | ---: | ---: |
| MOVER 320 × 240 | RAM to draw page | 196,527 | 190 | 334 |
| MOVER 320 × 240 | RAM to RAM | 177,313 | 168 | 302 |
| FILLR 320 × 240 | Draw page | 137,110 | 146 | 235 |
| MOVEK 320 × 240 | RAM to draw page | 812,729 | 280 | 686 |
| MOVER 4 × 200 | RAM to draw page | 4,255 | 271 | 668 |
| MOVER 1 × 200 | Draw page to draw page | 4,470 | 294 | 700 |
| MOVEK 8 × 200 | Draw page to draw page | 20,603 | 325 | 820 |
| MOVEK 8 × 12, destination stride `0x10000` | Draw page to draw page | 1,381 | 359 | 820 |
| MOVER 1 × 65,537, destination stride 4 | Draw page to draw page | 1,433,757 | 328 | 700 |
| MOVEK 8 × 200 = | Draw page to draw page | 20,873 | 595 | 820 |
| MOVEK 64 × 8 =, strides `0x10000` | Draw page to draw page | 6,407 | 614 | 750 |
| MOVER 128 × 8 =, strides `0x10000` | Draw page to draw page | 3,333 | 516 | 516 |
| MOVER 320 × 8 = | Draw page to draw page | 7,559 | 482 | 482 |

These are measured maxima over the bench rows, not bounds proved for every descriptor. The
longest measured span without an interrupt point is 820 edges, a continuation chunk of a narrow
MOVEK whose source and destination are both graphics memory. Like the 369 edges above, this excludes Blitter-lock waits, which follow [Blitter signalling](../devices/mmio-v10.md#blitter-signalling). The longest measured first chunk is
614 edges, a MOVEK whose validation runs both the wide-product check and the one-stride overlap
test.

## Lisp runtime instructions

| Opcode | Stack effect | Operation |
| --- | --- | --- |
| `4B STACKROOM` | `→ flag` | Push 1 if DSP and RSP each have at least 2,048 bytes above their respective limits before the push. Otherwise push 0. A pointer below its limit fails the check. Normal push overflow applies. |
| `4C LIVEPAIR` | `bitmap used offset → flag` | Test membership of an eight-byte slot using the caller's live bitmap. The result is a raw 0 or 1. |

`offset` is a 32-bit unsigned byte offset of a tagged value from the start of an aligned arena.
An eligible offset has low three bits equal to 1 and `index = offset >> 3` below the unsigned
slot count `used`. All other offsets return 0 without reading the bitmap. For an eligible offset,
the instruction loads the word at `bitmap + 4 * (index >> 5)` using the normal word bus, with
32-bit address arithmetic. Bit `index & 31` of the word supplies the result. The caller supplies
an aligned, readable bitmap covering its slot count.

A short stack traps at vector 1. All inputs survive a fault on the bitmap read. The two
instructions use the ordinary native boundary for interrupts and existing snapshot state.
Their firmware uses the stock ALU, stack buffer and memory bus. An older custom control-store
image must provide these dispatch entries to run a guest executable that issues the instructions.

## Native image version

A C32N v6 header is `43 33 32 4E 06 00 00 00`. The former profile byte is reserved zero in the
container. v6 always provides v5.1 capabilities. The payload has an even byte count, loads at
address zero, and ends at or below RAM size minus 2 MiB under the
[RAM-dependent v4 layout](native-v4.md). Raw payloads may contain
data and illegal instruction slots. Validation of a loaded header and extent does not decode
that payload. All earlier C32N headers are rejected. New software assembles with `.version 6`
and compiles with the sole native target `--isa=6` (also the default).

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
