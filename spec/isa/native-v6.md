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
- `44` and `46–FD` with zero extension are available for custom no-operand instructions through the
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
| `2D PICK` | `u`, stack depth 0 through 255 | Unsigned stack depth |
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
media capabilities of v5.1 carry forward. Baseline `SWAP` retains its three-microword handler.
A separately measured control-store optimization may shorten it with identical successful
results and trap inputs.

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
access. Inside a chunk each further unit costs:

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
continuation dispatch, 369 edges.

## Native image version

A C32N v6 header is `43 33 32 4E 06 00 00 00`. The former profile byte is reserved zero in the
container. v6 always provides v5.1 capabilities. The payload has an even byte count, loads at
address zero, and ends at or below RAM size minus 2 MiB under the
[RAM-dependent v4 layout](native-v4.md). Raw payloads may contain
data and illegal instruction slots. Validation of a loaded header and extent does not decode
that payload. All earlier C32N headers are rejected. New software assembles with `.version 6`
and compiles with the sole native target `--isa=6` (also the default).
