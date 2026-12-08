<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0033 · Stack exchange: XCH, cheap PICK, PUT

**Status:** Accepted, phase 1 (implemented on branch stack-exchange). The owner approved the
idea on 2026-11-30 and asked for it to be built: the instructions, the microcode, the hardware
model, the tools and the measurement. Compiler use is phase 2, a later job. Items marked
*ruling* were decided by the writer and are open to the owner's correction.

## Context

The [codegen study of 2026-11-30](../research/codegen-study-2026-11-30.md) measured that `LDL`
and `STL` take 21–39 % of the clocks in every workload: the loader, boot, the DUEL frame and the
Lisp REPL. Only depths 0 and 1 of the data stack are cheap. `DUP`, `OVER` and `DROP` cost 1
clock and `SWAP` 3, but `PICK` costs 10.9: it forms `DSP + 4n` and loads that home, and ADR
0009's coherence rule first writes back every on-chip entry at or below it. So `PICK` also
empties the buffer under the entry it reads.

The owner's argument is that a one-pass compiler cannot plan register-stack use without several
passes or profile-guided layout. With cheap deep access, simple codegen can keep a function's
locals in the 64-entry buffer anyway, as the x87's `FXCH` lets a simple compiler use its
register stack. The study estimates −18 to −32 % across the four workloads. That figure is
unmeasured, and this ADR measures the hand loops it rests on.

The buffer of [ADR 0009](0009-cpu-v1.md) holds the top k ≤ 64 entries on chip. Deeper entries
live at their home addresses, and microwords touch only TOS and NOS. The slot for depth n is the
top index plus n. So a third access is one more read address on the buffer, and for a write,
one more write address. There is no new memory port and no host-only shortcut.

## Decision

### 1. Instructions and encoding

Depth n counts from TOS, which is depth 0, so `x_n` is the entry n below the top.

| Opcode | Name | Stack effect | Effect |
| --- | --- | --- | --- |
| `2D` | `PICK n` | `x_n … x_0 → x_n … x_0 x_n` | Copies `x_n` to a new top |
| `49` | `XCH n` | `x_n … x_0 → x_0 … x_n` | Swaps TOS and `x_n` |
| `4A` | `PUT n` | `x_n … x_0 → x_0 … x_1` | Stores TOS over `x_n`, then pops |

- **Encoding.** All three are operand opcodes with a stack-depth operand, as `PICK` already is
  in [native ISA v6](../../spec/isa/native-v6.md). The short form's extension byte is n, 0–255,
  in one 16-bit slot. The long form `FE op` carries any 32-bit n. The hot case, n up to about
  15, is always a short form.
- **Opcodes.** `49` and `4A` are the first two of the custom no-operand range, which becomes
  `44` and `4B–FD`. `PICK` keeps `2D` and its v2 semantics.
- **Large depths.** Every depth is valid. For n ≤ 62 the instruction works on the buffer (the
  *near* form). For n > 62 admission dispatches the *far* entry `0x200 + opcode`, whose handler
  works on the home address in RAM, as v2's `PICK` did. The results and traps are identical, so
  the boundary is a timing property only (*ruling*). 62 is the deepest index a `PICK` can read
  while its push still fits the 64-entry buffer after a spill. One limit serves all three.

**`PUT` pops** (*ruling*). The alternative stores TOS at depth n and keeps it. Popping wins
because the common case is an assignment statement, `x = e;`, which computes `e` on top and then
has no further use for it. A store that kept TOS would need a `DROP` after nearly every
assignment, and a compiler that wants the value can still write `DUP PUT n+1`. This matches the
x87's `FSTP st(i)`, also counted before the pop. `PUT 0` is `DROP` and `PUT 1` drops NOS.

### 2. Exact semantics and faults

- **Depth check.** The stack must hold an entry at depth n, that is n + 1 entries. Otherwise the
  instruction traps with reason 1 (vector 1) and changes nothing, so `PUT` and `XCH` on an empty
  stack are reason 1. `PICK` then needs room to push, otherwise reason 2 (vector 2), as before.
  Both checks precede any change, near and far, so an n of 2³⁰ or more traps with reason 1.
- **Underflow and overflow vectors.** These are ADR 0009's vectors 1 and 2. The near forms raise
  them in hardware: the stack unit compares the logical depth with n + 1 at fault point 1, like
  the TOS and NOS requirements. The far forms compare n with the depth in microcode before any
  bus access, as `PICK` does.
- **An entry that is not on chip.** The near forms need depths 0 through n on chip. Missing
  entries are filled from their homes, shallowest first, one bus read of 3 edges each, the same
  fill path TOS and NOS use. A `PICK` at 64 entries first spills the deepest. The far forms use a
  `LOAD` or `STORE` on the home address, which runs ADR 0009's coherence write-back when the home
  is on chip (only depth 63 at 64 entries can be).
- **Memory faults.** A fill that returns bus error is a `Memory_Error` that suppresses the
  instruction, as for any fill. The far forms' load and store are ordinary data accesses.

### 3. Microword support and cost per op

Native ISA work stays in writable microcode. The microword gains a third stack access, all of
it reachable from the existing fields ([format v1](../../spec/microcode/format-v1.md#stack-depths-adr-0033)):

- **L = 3, DEEP**, which was reserved: the entry at depth d.
- **DEST 30, DEEP**, which writes the result to depth d, and **DEST 31, XCHG**, which writes the
  old TOS to depth d and the result to TOS.
- **The depth d** comes from A_ADDR, which an L operand other than A leaves unused: 0–62 is a
  fixed depth, and 255 names the decoded operand latch of the current instruction, read without
  consuming it. A_ADDR already selects the CTX register in the same way.
- **Order.** d is counted before the STACK operation, and DEEP and XCHG write before it.
- **One buffer write per edge.** DEST DEEP may not combine with PUSH, which would write the old
  TOS to the buffer as well (see §5). XCHG takes no stack operation.

The stock handlers are then one microword each:

```
op_pick: PASS_L DEEP ZERO -> TOS PUSH NATIVE
op_xch:  PASS_L DEEP ZERO -> XCHG NATIVE
op_put:  PASS_L TOS ZERO -> DEEP POP NATIVE
op_swap: PASS_L NOS ZERO -> XCHG.1 NATIVE
```

**SWAP becomes 1 microword.** It is `XCH 1` with a fixed depth, so its results and trap inputs
are unchanged and v6's allowance for a shorter `SWAP` is used. It was 3 microwords, 3 clocks.

**Cost in edges.** A near op with its entries on chip retires in one edge. In straight-line code
from RAM, prefetch delivers a word, two slots, every 2 edges, so each op averages 1 clock. The
model's LUT RAM buffer is read asynchronously on the execute edge (ADR 0009). The comparison
with a synchronous block RAM of one read port assumes TOS and NOS in registers and the deeper
entries in the RAM:

| Operation | Registers or LUT RAM (chosen) | Block RAM, address at admission | Block RAM, address in the handler |
| --- | ---: | ---: | ---: |
| `PICK n` | 1 | 1 | 2 |
| `PUT n` | 1 | 1, or 2 when the next pop must refill NOS on the same port | 2 |
| `XCH n` | 1 | 1, or 2 when it reads a slot written on the edge before, without a bypass | 2 |
| `SWAP` | 1 | 1 (registers only) | 1 |
| A missing entry | +3 per fill | +3 | +3 |

The operand is decoded at admission, so a block RAM could be addressed on the dispatch edge.
LUT RAM needs no such care, and it is what ADR 0009 and the FPGA plan already use.

### 4. Interaction with the rest of the machine

- **Interrupts and task switches.** Interrupts are taken only at admission. A near form is one
  microword and a far form reaches no admission point before it ends, so each instruction is
  atomic. Neither leaves state in flight. A task switch saves the logical data stack, so it
  saves whatever an exchange moved.
- **SPILL.** It writes the buffer to the homes as before. A later exchange refills what it needs.
- **Snapshots, ABI and version.** The operations add no architectural state: the depth comes
  from the operand latch, which snapshots already store, and the far dispatch is a function of
  the admitted instruction. So snapshot format, the C/Odin ABI and the C32U container are
  unchanged. The new microword values were reserved, and the far dispatch entries were unset.
- **The debugger and the MCP observe API.** They read TOS, NOS, DSP and the buffer as before,
  and a moved entry is in the buffer or at its home like any other. The disassemblers, the
  native and on-machine assemblers, the MCP decode tables (which use the native package), the
  kernel's text check in `compiler/elf_text.c` and its reference model learn `XCH` and `PUT`.
- **Spec version** (*ruling*). This amends [native ISA v6](../../spec/isa/native-v6.md) in place,
  as ADR 0029 did. v6 is still Proposed, the owner has ruled out compatibility with old ISA
  versions for now, and no existing encoding changes meaning. Every v6 image keeps running.
- **Custom microcode** that reused `PICK`'s opcode `2D` for an unrelated operand must now also
  fill entry `0x22D` for operands above 62. One component test did and moved to another opcode.

### 5. FPGA cost

**Assumption: TOS is a register.** The FPGA buffer keeps TOS in a register and depths 1–63 in
LUT RAM, which has one write port and one read port per copy. Under that assumption every stock
handler does at most one LUT RAM write per edge:

- `PICK` writes the old TOS to the RAM as the push moves it to depth 1, and loads the register
  from the DEEP read.
- `XCH` writes the old TOS to slot d and loads the register from the DEEP read.
- `PUT` writes TOS to slot d, and the pop loads the register from depth 1. For `PUT 1` that
  slot is the one just written, so the register takes the written value through a
  write-to-read bypass, a 32-bit mux selected when d is 1.
- `SWAP` is `XCH 1`.

A microword that wrote DEST DEEP and pushed would need two RAM writes on one edge, so the
decoders reject it. The C model keeps the buffer as one array, so this is a decode rule rather
than a model limit.

| Part | Cost |
| --- | --- |
| Buffer read | One more read replica of the 64 × 32 LUT RAM for the DEEP address, about 2 Kbit (4 MLABs). The NOS replica stays for NOS and the pop refill |
| Buffer write | The existing single write port, with a mux for the DEEP or XCHG slot address. The second value of XCHG goes to the TOS register |
| Bypass | A 32-bit mux from the write data to the TOS register for `PUT 1` |
| Depth address | A 6-bit adder, top plus d, and a mux between A_ADDR and the operand latch |
| Requirement check | Compare the on-chip count and the logical depth with d + 1, beside the TOS and NOS checks |
| Far dispatch | One comparator on the decoded operand and dispatch-address bit 9 |
| Control store | 21 new microwords: the near `PICK`, `XCH` and `PUT` and the far `XCH` and `PUT`. `SWAP` shrinks from 3 to 1 |

No new memory port and no new bus master.

### 6. Measurement

Timing is measured, never asserted in tests. `make bench-xch` (`tools/xchbench`) runs the study's
hand loops, written in native assembly, as today's code and with the new instructions, and times
each instruction straight-line. The relocation check is `check_relocations` reduced to its loop,
as `cons32cc -S` emits it on main, with a stub `text_relocation`, then translated mechanically:
each frame slot on the stack, `LDL` to `PICK` and `STL` to `PUT`.

| Loop, per unit | Today, measured | With stack exchange | Change | Study's estimate |
| --- | ---: | ---: | ---: | --- |
| Loader walk, per instruction | 65 | 43 | −34 % | 43–45 (from 66) |
| `memcpy` word loop, per word | 61 | 31 | −49 % | 30–40 (from 62) |
| Relocation check body with a stub call, per entry | 385 | 256 | −34 % | about −160 of 920 with the real callees |
| `lisp_bitmap_has` and its call | 83 | 31 frame-less, 16 inlined | −63 %, −81 % | 84 to about 20 inlined |

The bitmap rows subtract a 15-clock loop. The measured savings match the study's estimates at
c = 1 for the walk and `memcpy`, the low end of its 1–2 clock range, because each op costs one
clock. The relocation check saves 129 clocks per entry from loads, stores and the callee's
frame together. The study's 160 counts the real callees' loads and stores, which the stub omits.

Today's code already gains from `SWAP` and `PICK`. On main 473148d against this branch, with
no compiler change, the console bench's `cons32_putc` goes from 721 to 666 clocks and
`ConPutAt` from 954 to 798. The loader's DUEL check goes from 8,695,230 to 8,658,961 clocks.
Emulator host speed is unchanged within noise.

## Consequences

- **Phase 2 can keep locals on the stack.** A one-pass compiler that tracks each local's depth
  can replace most `LDL` and `STL` with `PICK` and `PUT`, at 1 clock against 4–5, and drop
  `ENTER` and `LEAVE` from functions whose frames live on the stack.
- **Existing code is faster at once** where it uses `SWAP` or a small `PICK`.
- **A deep `PICK` no longer empties the buffer**, since the near form reads it in place.
- **The far forms stay slow**, about 9 clocks for `PICK` and 14 for `XCH`. Code that keeps
  values more than 62 deep should use the frame.

## Open items

- **Phase 2: the compiler.** Done in [ADR 0034](0034-stack-resident-locals.md), with static
  depth tracking per function and an amendment to the
  [C calling convention](../../spec/abi/c-calling-v1.md#stack-resident-locals).
- **The debugger** finds locals in frame slots. Locals on the stack need a per-PC depth table
  (ADR 0034 §7 leaves this open).
- **`ROT`** could become two microwords with fixed depths (`SWAP` then `XCH 2`). It keeps its
  7-microword handler and the trap coupling in `trap.uasm`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
