<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Packed native fetch and admission

**Proposed by [ADR 0024](../../docs/adr/0024-packed-native-instructions.md).** This contract
supersedes the native fetch and operand sections of [processor v1](processor-v1.md). It keeps
the edge, bus arbitration, stack, microsequencer and device contracts except where specified.
The companion [ISA](../isa/native-v6.md) defines the instruction bytes.
The [interrupt-wait extension](interrupt-wait.md) defines vector entry while parked.

## Queue and bus

The queue still has two entries. Each holds one aligned 32-bit bus word or a poison bit.
For even NPC, queue entry zero represents `NPC & ~3`, and entry one represents the next word
modulo 2³². A prefetched read uses all four lanes at the address of the first unqueued word,
including when NPC points at the upper slot. One read may be outstanding. Queue capacity,
priority below the MIR's own accesses and stack fills or spills, and the rule that a word
arriving on edge E is first usable on E+1 all carry forward. An advancement within one word
reuses its queued entry. Sequential advancement discards only words lying before the new
aligned head, retaining any queued or outstanding words still at their inferred addresses.
A destination write to NPC cancels outstanding prefetch and empties the queue even when the
new address equals the old one. An odd NPC inhibits all fetch latches.

Reads keep the shared RAM, ROM and MMIO decoder, wait states, and device effects. Code using
device addresses can therefore cause speculative reads even when the returned bytes are never
admitted. A bus error or device refusal on prefetch queues poison. A speculative refusal does
not change the sticky count, first failure, latest explicit reply or strict refusal state.
Only when a poisoned word is required does the CPU deliver a conventional memory fault with
cause zero. A successful device read supplies bytes like any other bus read. This contract
adds no bus transaction, signal or arbitration priority.

## Edge order

On an ordinary retire edge, a taken `NATIVE` considers the **post-retire** NPC, IE, and queue,
including any preceding instruction's committed destination or write. On a Fetch wait edge,
the same admission procedure runs without retiring the preceding microword again. A long
instruction is at most two aligned words for either value of bit 1 of NPC.

1. With an even NPC, wait if the head word is absent or arrived on this edge. An odd NPC is
   a synthetic ready failure with no bus read.
2. If IE and sampled IRQ are set, clear IE and enter vector 6. Do not consume any part of the
   pending instruction. This applies to a ready poisoned head, a valid prefix awaiting its second
   word, a malformed header and the synthetic odd-NPC failure. The vector handler saves the exact
   pending NPC. `IRET` supplies it back through the normal destination write to NPC.
3. Report an odd-target or head-poison `Memory_Error` at byte NPC. With a good head, decode the
   header. An illegal header enters vector 5 without demanding any extension slots.
4. For a legal long header, wait for the second word to become usable. If that word is poisoned,
   report `Memory_Error` at the first required byte in it, `(NPC & ~3) + 4` modulo 2³². Rule 2 is
   retested on every waiting edge. No instruction state has been consumed while waiting.
5. Look up the canonical opcode in the dispatch table. An unset entry is `Dispatch_Missing` and
   faults the CPU as before. The long operand's fetch errors take precedence over this lookup.
   For a stack-depth operand (`PICK` `2D`, `XCH` `49`, `PUT` `4A`) above 62, the far entry
   `0x200 + opcode` is looked up instead ([ADR 0033](../../docs/adr/0033-stack-exchange.md)),
   for the short and long forms alike. It is one comparator on the decoded operand.
6. Admit on this edge. Set canonical IR, IR_ADDRESS, full length and decoded operand together,
   increase NATIVE_COUNT once modulo 2⁶⁴, update NPC and install the dispatch target in the MIR.
   The first handler microword may execute on the next edge.

No rejected candidate or vector entry increments NATIVE_COUNT or overwrites IR, IR_ADDRESS or
the last admitted length. Vector 5 and vector 6 use pending NPC for candidate PC. A native
admission `Memory_Error` sets `FAULT_PC` to the candidate start, `FAULT_ADDRESS` to the exact
byte above and `FAULT_CAUSE` to zero. If fault vectoring is enabled it enters vector 7. Otherwise
the CPU faults outright with these diagnostics. An executing `Memory_Error` that enters vector 7
sets `FAULT_PC` to IR_ADDRESS and uses the existing data fault address and cause. The reason-12
stub reads `FAULT_PC` instead of IR_ADDRESS. Trap 1's ROT recovery still sees canonical IR
`0x2C`; block and ordinary executing traps still use IR_ADDRESS.

## Operand and memory lifetime

Admission of an operand opcode sets a valid latch to the decoded 32-bit value. Admission of
a no-operand opcode sets it to zero and invalid. The M source `NEXT_WORD` supplies the latch
before the edge, with no fetch or NPC advance. Its read consumes the latch on successful
microword retirement. A stall does not consume it. Using `NEXT_WORD` when invalid faults
`Bad_Instruction` at MIR entry. A taken `NATIVE` discards any preceding unread operand before
attempting the next admission. Vector entry, reset and terminal halt or fault also clear it.
A non-NATIVE write to NPC does not by itself clear a valid latch. A microword may read
`NEXT_WORD`, write NPC and attempt `NATIVE` on the same retiring edge, in that order.
The `CALL` handler pushes its current NPC directly. Other stock operand handlers read the
same value as before from `NEXT_WORD` after they are admitted.

A committed memory write that overlaps any byte of a queued or outstanding aligned fetch word
flushes the queue and cancels outstanding prefetch before subsequent admission, including on the
same edge. This includes byte stores, return-stack stores and stack spill writes. The whole
aligned word participates even if one of its halves has already been consumed. An unrelated,
failed or refused write that changes no byte leaves the queue alone. A committed debugger RAM
write uses the same invalidation between edges and keeps the normal memory-write validation.
An operand already copied into the latch survives any such write. It stays unchanged until
consumed or discarded. Future admissions from the modified region read the changed RAM.

## Control store and optional SWAP

v6 uses the existing 64-bit microword format in a versioned container. M source 31 is
`FAULT_PC`, a read of the 32-bit latch set on vector 7 or an unvectored native admission
memory fault, initially zero. Its placement preserves the existing indexed context source at
30 and the scratch and instruction fields. `NEXT_WORD` retains field value 21. The reference
control store changes `CALL`, vector 7 trap delivery and the block opcode overlap range to use
the v6 rules and adds `NOP` as one `NATIVE` microword. A custom control image can install a
handler for a reserved no-operand byte without changing the CPU decoder. Legacy containers
need reassembly with v6-compatible source.

`SWAP` is one microword, `PASS_L NOS ZERO -> XCHG.1 NATIVE`, the depth-1 exchange of
[ADR 0033](../../docs/adr/0033-stack-exchange.md). It supersedes the earlier `SWAP_TOP`
proposal for M-space destination value 30, which [format v1](../microcode/format-v1.md#stack-depths-adr-0033)
now assigns to `DEEP` (31 is `XCHG`). It checks depth two before any mutation (vector 1 on
underflow), uses the existing fill arbitration and next-edge availability until both entries
are on chip, then swaps TOS and NOS on one retire edge. Stack depth, home addresses, RSP and
flags stay the same.

## Edge and fault fixtures

The times below are relative to the edge that latches a full-lane RAM prefetch. They assume
the ordinary RAM wait and no own-bus action. For a request latched on edge 0, WAIT at 1 and
READY at 2 make its data usable at 3. The next word can latch at 2, settle at 4 and become
usable at 5. The fixtures can be run with a waiting NATIVE and known initialized stack or with
the dedicated NOP handler.

| Fixture | Required observation |
| --- | --- |
| Three sequential NOP slots at `A`, `A+2`, `A+4`, aligned `A` | Dispatches at edges 3, 4, 5. Bus reads `A`, `A+4`. No consumption on an arrival edge. |
| Long LIT at `A` and, in a separate run, at `A+2` | Bytes `FE 01 78 56 34 12`. No count through edge 4. At 5 count increases once, IR = 1, IR_ADDRESS = P, NPC = P+6, latch = `0x12345678`. The read on 6 pushes that value without an operand bus request. |
| Middle-of-word IRQ | After dispatch at `A`, assert IRQ before the NATIVE that would admit `A+2`. Vector 6 observes NPC = `A+2`. Return from the handler executes that slot once, with IR_ADDRESS = `A+2`. |
| Extension wait IRQ | At edge 4 a valid long header is usable and extension arrival is too recent. IRQ preempts at 4 with NPC = P. After IRET, the instruction is still fully pending. Repeat with a poisoned extension. |
| Illegal versus poison | `FE 05` at `A+2` selects vector 5 if IRQ is clear even with a poisoned extension word. `FE 01` there selects vector 7 or a terminal `Memory_Error` once the poison is usable. PC = `A+2`, fault address = `A+4`. Repeat with prefix at `A` and fault address `A+4`. |
| Odd, null and missing | At odd `P`, synthesize `Memory_Error` at P with no physical read; IRQ wins when sampled and enabled. `FF FF` at either slot faults reason 8. A valid mapped encoding with an unset dispatch target faults `Dispatch_Missing`; no case increments the count. |
| RAM limit and ROM wrap | For RAM ending at `M`, a long prefix at `M−2` or `M−4` fetches the required next word at `M`, faults there, and keeps PC/NPC at the prefix. Put a long LIT at `0xFFFFFFFE` with its extension bytes in RAM at zero. Observe aligned bus addresses `0xFFFFFFFC`, then zero, and successful NPC = 4. |
| Writable dispatch | Stock `44 00` faults `Dispatch_Missing`. Install a custom handler at dispatch index `44` and repeat. It admits once with IR `0x44` and length two. `44 01` stays illegal. |
| Call/condition effects | CALL return addresses and false JZ advance by two or six. On a poisoned long operand, test both a full return stack and an empty data stack respectively. The admission fault wins and neither stack changes. |
| Speculative device refusal | Return READY with a valid refusal code to a prefetched read. Require a poisoned queue entry, no explicit refusal-latch changes, and a cause-zero fetch error only if that word is admitted. Repeat with a successful device read carrying a legal NOP slot. |
| Fresh and admitted bytes | A CPU byte store and a debugger byte write to either half of a queued word force a refetch, even if the byte lies before NPC. After long admission, patch an extension byte before its handler reads the latch. The first handler sees the old value, the next admission sees the new one. |
| Replay | Save after the head settles, during extension wait, after long admission before `NEXT_WORD`, and with upper slot awaiting IRQ. Restore each snapshot and compare exact subsequent bus, dispatch and trap observations. |
| Block continuation | Execute a multi-chunk block at `A+2`, preempt the continuation and restore it with `IRET`. Check the 32-unit progress invariant, saved PC and that a byte destination at `A` is permitted while `A+2` is protected. |
| SWAP (`XCHG.1`) | Depth below two selects vector 1. Cached pair takes one edge with NATIVE admission or interrupt arbitration afterward. A pair needing fill cannot swap on the fill return edge. Results, stack homes and error inputs match the former three-microword sequence. |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
