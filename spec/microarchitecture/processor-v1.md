<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 processor v1

This file is normative for CPU v1. It formalizes [ADR 0009](../../docs/adr/0009-cpu-v1.md) and supersedes the [v0 processor](processor.md). The [microword format](../microcode/format-v1.md) defines encodings, ALU operations and the assembler. The [bus contract](../bus/memory-v1.md) and [native ISA](../isa/native-v1.md) are unchanged.

## Capacities

| Resource | v1 |
| --- | --- |
| Control store | 4,096 × 64 bits, 12-bit micro-PC |
| A scratchpad | 256 × 32 bits |
| M scratchpad | 16 × 32 bits, M0–M15 |
| Dispatch memory | 1,024 entries of 12-bit targets. The value 4,096 marks an entry unset |
| Micro-return stack | 32 entries |
| Data stack buffer | 64 entries on chip |
| Native prefetch queue | 2 words |

Cold initialization fills the control store with HALT words and marks every dispatch entry unset. Warm reset clears `IE` and the IRQ sample (ABI v6), `FAULT_VECTOR` and the fault-address latch (ABI v7), scratchpads, flags, the micro-return stack, NPC, IR, DSP, RSP, DS_LIMIT, DS_BASE, RS_LIMIT, RS_BASE, the stack buffer, the prefetch queue, native mode and any latched bus transaction. It retains both stores and both memories and zeroes the clock counter. Reset then starts the fill phase.

## Pipeline

The sequencer has two stages. The control store is read synchronously into the microinstruction register (MIR). The execute stage reads A, M, the stack buffer and the dispatch memory asynchronously. It computes the result and the next micro-address, and presents that address to the control store on the same edge.

With no stall, one microword retires per edge. There is no delay slot, and a taken branch, call, return or dispatch costs nothing extra. Branches test flags committed by earlier microwords. A microword that needs the bus, a stack fill or spill, or prefetched native words stalls in the MIR. A stalled microword changes no architectural state until it retires.

Reset enters a one-edge fill phase that loads the MIR from address 0. Nothing retires on that edge.

| Phase | Value | Meaning |
| --- | --- | --- |
| `Fetch` | 0 | Reset fill, or the MIR is empty while a NATIVE dispatch waits for its opcode |
| `Execute` | 2 | The MIR holds a microword that is retiring or stalled with no bus transaction latched |
| `Halted` | 3 | A HALT retired |
| `Faulted` | 4 | A fault stopped the machine |
| `Bus_Wait` | 6 | The MIR is stalled and a bus transaction is latched |

The v0 phases `Read` (1) and `Lookup` (5) are retired. A halted or faulted tick is idle. It does not advance the clock or the devices. Every other edge advances the 64-bit clock counter modulo 2^64. Devices tick after the CPU on every such edge. The micro-PC is the address of the microword in the MIR. In `Halted` and `Faulted` it stays on the microword that halted or faulted. While a NATIVE dispatch waits, it stays on the NATIVE microword.

## Ordering within one microword

A microword takes effect in this order. A fault or vector raised by the microword's own requirements before the last step suppresses every effect of the microword. Faults and vectors raised by the NATIVE dispatch do not, as the NATIVE rule below states.

1. Operands are read from state before the edge: L, M, the flags, the stack values, NPC, IR, DSP and RSP. A NEXT_WORD or RPOP operand is consumed here.
2. The ALU computes its result.
3. The STACK operation applies. PUSH makes room above TOS, POP removes TOS and POP2 removes TOS and NOS.
4. The destination is written. TOS and NOS name the stack after step 3. So `ADD NOS TOS -> TOS POP` replaces the two operands with their sum, and `PASS_M NEXT_WORD -> TOS PUSH` pushes a literal. A PUSH whose destination is not TOS leaves the new TOS equal to zero. A write to NPC replaces any advance of NPC by NEXT_WORD in the same microword.
5. MEM uses the ALU result as the byte address and the M operand as store data. LOAD and LOADB write the loaded value to the destination in place of the ALU result. STORE and STOREB write the ALU result to the destination. LOAD and STORE require word alignment, and a misaligned request is answered by the bus with ERROR. LOADB returns the addressed byte zero-extended. STOREB writes the low byte of M to its lane. FLAGS commits from the ALU result, which for MEM is the address.
6. The next micro-address is chosen by SEQ and COND. A false COND falls through to `uPC + 1`. SEQ side effects, including NATIVE, DISPATCH, CALL and RET, happen only when the condition is true.

A microword may perform at most one bus transaction of its own: MEM, RPUSH or RPOP. The decoder rejects combinations. Because M is a single field, a microword has at most one consumer of NEXT_WORD as an operand. NATIVE after NEXT_WORD in the same microword consumes the second word.

## Native fetch and dispatch

NPC holds the byte address of the next native word to consume. Writing NPC enables native mode and flushes the prefetch queue. Reset clears native mode. In native mode, when the bus is otherwise idle, the fetch unit reads the words at NPC and NPC + 4 into a two-word queue. Pure microprograms that never write NPC issue no prefetch traffic. The fetch unit prefetches sequentially from the first address not yet queued or in flight.

- **NEXT_WORD** as an M source consumes the queued word at NPC and advances NPC by 4. The microword stalls until a word is queued. A prefetched word counts as queued from the edge after its ready edge, for NEXT_WORD and NATIVE alike. Outside native mode it faults `Bad_Instruction`.
- **NATIVE** consumes the opcode word at NPC after any NEXT_WORD or NPC write in the same microword. It latches the word into IR and advances NPC by 4. Bits 31:8 nonzero enter vector 5. Otherwise the next micro-address is dispatch entry `IR[7:0]`, and an unset entry faults `Dispatch_Missing`. A poisoned opcode entry faults `Memory_Error` before its bits are examined. Outside native mode a NATIVE whose condition is true faults `Bad_Instruction`, unless the same microword writes NPC. Each dispatch increments the 64-bit `NATIVE_COUNT`.
- A microword with NATIVE retires without waiting for the opcode. If the opcode is queued once the microword's own effects apply, dispatch happens on the same edge, and the handler executes on the next edge. Otherwise the sequencer enters `Fetch` with an empty MIR. It dispatches on the first edge on which the opcode is queued, and the handler executes on the edge after that.
- A bad opcode word does not consume the opcode. Vector 5, `Dispatch_Missing` and a poisoned-entry `Memory_Error` leave NPC and IR unchanged. They never suppress the microword that carried NATIVE. Its effects belong to the previous native instruction and always commit. The dispatch problem is handled as the next-address step, on the same edge if the opcode was queued and from the `Fetch` wait otherwise. The resulting architectural state is the same either way, and only the clock count differs. The micro-PC of a fault stays on the NATIVE microword.
- A prefetch that returns bus ERROR is kept as a poisoned entry. Consuming it with NEXT_WORD or NATIVE faults `Memory_Error`. Discarding it on a flush has no effect.
- Any bus write whose word address matches a queued word flushes the queue and discards a matching or later in-flight prefetch, so guest-modified code executes correctly. This applies to every bus write: a MEM store, an RPUSH and a stack spill. The flush takes effect on the write's ready edge, before the NATIVE check of that edge.

**DISPATCH** extracts `WIDTH` bits at `POSITION` from the M operand, adds `BASE` and faults `Dispatch_Overflow` if the index exceeds 1,023. An unset entry faults `Dispatch_Missing`. Dispatch takes effect in the same edge.

## Data stack

The native data stack keeps v0's memory layout and bounds. DSP is the logical stack pointer: the address TOS would occupy if every entry were in RAM. The depth is `(DS_BASE − DSP) / 4`. An entry at depth d, where TOS is depth 1, has the home address `DSP + 4(d − 1)`. The buffer holds the top k entries, 0 ≤ k ≤ 64, which are depths 1 through k. Deeper entries are in RAM at their home addresses. On-chip entries are not written to RAM until they spill.

| Rule | Behavior |
| --- | --- |
| Fill | A microword that reads TOS or NOS, or pops, needs the corresponding entries on chip. Missing entries are read from their home addresses, shallowest first, one bus read each, before the microword executes. A read of NOS or POP2 needs depths 1 and 2 |
| Deep access | A microword that names a depth d with L DEEP, DEST DEEP or DEST XCHG ([format v1](../microcode/format-v1.md#stack-depths-adr-0033)) needs depths 1 through d + 1 on chip and in the logical stack, filled and checked as for TOS and NOS. d is counted before step 3, and DEST DEEP and DEST XCHG write before it. With A_ADDR 255, d is the decoded operand of the current instruction |
| Spill | A PUSH with 64 entries on chip first writes the deepest on-chip entry, depth 64, to its home address. The address uses DSP before the push. The entry leaves the chip |
| Overflow | A PUSH when DSP equals DS_LIMIT enters vector 2 |
| Underflow | Reading, popping or writing more entries than the depth enters vector 1. TOS needs depth 1 and NOS needs 2. A write of TOS or NOS is checked against the depth after step 3 of the microword |
| DSP and DS_BASE | Writing either discards the on-chip entries without writing them back. Microcode initializes the limits and base once. A microword that writes them has STACK 0 |
| Coherence | Before a MEM operation whose word overlaps the home address of an on-chip entry at depth j, the stack unit writes entries j through k to their home addresses, deepest first, and drops them from chip. The access then proceeds against RAM. An own store into the home of an entry on chip when it retires also updates that entry. Programs that alias the stack pay a write-back, and normal code pays nothing |
| Host views | Host RAM views, such as monitor exports, show RAM as written back. Hosts read on-chip values through the observe API, and snapshots store the buffer |

PUSH, POP and POP2 change DSP by −4, +4 and +8. Each spill and fill is its own bus transaction, taken in priority order by the [bus unit](#bus-unit-and-timing). The coherence write-back runs once per microword before its own transaction. The stack unit fixes j from the MEM address once the fills the operands need are done. After that, the remaining write-back spills take priority over fills. Entries the microword still needs are refilled after the write-back, before its own transaction. Overlap is tested on the word that contains the byte address, including for LOADB and STOREB.

## Return stack

The native return stack has no buffer. RPUSH as a destination writes the ALU result at RSP − 4, then RSP decreases by 4. RPOP as an M source reads the word at RSP, then RSP increases by 4. The ALU, destination and sequencing of that microword use the word read on the ready edge. RPUSH when RSP equals RS_LIMIT enters vector 4. RPOP when RSP equals RS_BASE enters vector 3.

RSP and RPOP as M sources read the value before the edge. The micro-return stack for CALL and RET is separate and holds 32 entries. CALL and RET are its only users, except that M-space DEST `MRET_CLEAR` (ABI v7) empties it.

## Vectors and faults

Micro-addresses 0–7 are entry points. 0 is reset. Vectors 1–4 are the stack conditions above and 5 is a bad native opcode word. 6 is the interrupt entry (ABI v6, see [below](#interrupt-input-abi-v6)). 7 is the `Memory_Error` entry (ABI v7, see [below](#memory-error-vector-abi-v7)). Entering vectors 1–4 suppresses every effect of the offending microword. Vector 5 suppresses nothing, since the dispatch belongs to the next-address step. Entering a vector saves no state and replaces the next micro-address. The vector word executes on the following edge. The native microprogram places a jump or a `TRAP` at each vector, so trap reasons 1–8 remain exactly as in native-v1.

| Vector | Cause |
| --- | --- |
| 1 | Data stack underflow |
| 2 | Data stack overflow |
| 3 | Return stack underflow |
| 4 | Return stack overflow |
| 5 | Native opcode word with bits 31:8 nonzero |
| 6 | Interrupt taken at a NATIVE dispatch boundary (ABI v6) |
| 7 | `Memory_Error` in native mode with `FAULT_VECTOR` set (ABI v7) |

The fault set and its numbering are unchanged from v0.

| Fault | Number | Cause |
| --- | --- | --- |
| `Bad_Instruction` | 1 | Invalid encoding, NEXT_WORD outside native mode, or NATIVE outside native mode when its condition is true and the microword does not write NPC |
| `PC_Overflow` | 2 | A microword needs `uPC + 1` and the micro-PC is 4,095 |
| `Dispatch_Overflow` | 3 | Dispatch index above 1,023 |
| `Dispatch_Missing` | 4 | Dispatch entry unset |
| `Return_Overflow` | 5 | CALL with 32 micro-return entries |
| `Return_Underflow` | 6 | RET with none |
| `Memory_Error` | 7 | A microword's own transaction or a consumed poisoned word got ERROR |
| `Micro_Trap` | 8 | TRAP, with its reason byte in bits 7:0 of the target |

A fault, except one raised by the NATIVE dispatch, suppresses the faulting microword's effects. Every fault cancels any bus transaction in flight and enters `Faulted`. Faults and vectors are evaluated at fixed points.

1. On the first edge a microword is in the MIR, ignoring stalls: `Bad_Instruction` (including NEXT_WORD outside native mode, and a NATIVE outside native mode whose condition is true in a microword that does not write NPC), then `PC_Overflow`, `Return_Overflow` and `Return_Underflow` for the taken path, then vectors 1, 2, 3 and 4 in that order. `PC_Overflow` is raised before the micro-return stack is checked. The vector conditions depend only on registers, so they do not wait for fills.
2. On the retire edge, after all requirements are met: `Dispatch_Overflow`, `Dispatch_Missing`, vector 5, a poisoned NEXT_WORD or NATIVE word, and `Micro_Trap`.
3. On the first response edge of the microword's own transaction: `Memory_Error`.

A bus ERROR on a stack fill or spill also faults `Memory_Error` on its response edge. An ERROR on a prefetch only poisons its entry. In native mode with `FAULT_VECTOR` set, each `Memory_Error` enters vector 7 instead of `Faulted`, at the same point and with the same suppression (ABI v7, [below](#memory-error-vector-abi-v7)).

## Bus unit and timing

The bus contract, wait counts and the Odin edge loop are unchanged. The CPU holds at most one latched transaction. Within an edge:

1. A latched transaction samples its response. Not ready increments its wait counter. Ready ends it. A fill, spill or prefetch updates the buffer or queue, and that data is usable from the following edge.
2. The microword's own transaction (MEM, RPUSH or RPOP) is different. On its ready edge, the whole microword retires: loaded data goes to the destination, NPC writes and stack effects apply, and SEQ selects the next address, under the NATIVE rule above.
3. Otherwise, if the MIR's requirements are met (stack entries on chip and NEXT_WORD words queued) and it needs no transaction, it retires on this edge.
4. If the bus is free and the MIR still needs something, the CPU latches one transaction, by priority: stack fill or spill (the spills of a started coherence write-back go ahead of fills), then the microword's own transaction (once its other requirements are met), then a prefetch it is waiting for.
5. If the bus is still free and native mode wants words, a prefetch is latched.

The bus is free for steps 4 and 5 of an edge in three cases. A transaction ended in step 1 of that edge. The microword's own transaction completed in step 2 and the microword retired on that edge, so step 5 may latch a prefetch on the edge it retires. A prefetch, latched or in flight, was cancelled on that edge by an NPC-write flush or a write-match discard, and the cancelled response is dropped. A latched request is presented on the next edge. A latched prefetch is not cancelled by a stall, only by a flush, a fault or HALT. A halted CPU presents no request.

| Case | Edges |
| --- | --- |
| Straight-line microword | 1 |
| Reset fill | 1 |
| RAM LOAD, STORE, LOADB or STOREB, and RPUSH or RPOP to RAM | 3: issue and latch, one wait, ready |
| Device access, including RPUSH or RPOP | 2: issue and latch, ready |
| ROM read, including RPOP | 4: issue and latch, two waits, ready |
| Bus ERROR | 2: issue and latch, fault on the first response edge |
| Native prefetch of RAM words | one word every 2 edges once streaming, since the next prefetch latches on the ready edge of the last |

The edge count for a microword counts from the edge on which it entered the MIR and the bus was free. A microword that waits behind a latched prefetch, or that needs a fill or spill first, adds that transaction's remaining edges.

**Example.** The program `ADD A0 ONE -> A0`, `ADD A0 ONE -> A0 FLAGS`, `HALT` halts after 4 clocks. Edge 1 is the reset fill. The two ADD microwords retire on edges 2 and 3. HALT retires on edge 4, which enters `Halted` with the micro-PC on address 2 and A0 equal to 2.

## Observability and compatibility

The observe API reports (ABI v6: also `IE` and the IRQ sample; ABI v7: also the fault-address latch and `FAULT_VECTOR`) the micro-PC, phase, flags, clocks, fault, MIR word, A and M operands, dispatch index, return depth, NPC, IR, DSP, RSP, TOS, stack-buffer depth and prefetch-queue depth. Snapshot format v5 stores the CPU block (CPU block v3), including the stack buffer and prefetch queue. No v0 microcode image or snapshot runs on v1.

ABI v18 adds host-only bus-idle counters to the observe API ([ABI v18](../abi/c-odin-v18.md)): the edges that present no transaction and latch none for the MIR, split into those on which step 5 latches a prefetch and those on which nothing latches. They observe the bus unit and change no timing. They are not architectural state, and no hardware build needs them.

## Interrupt input (ABI v6)

This amendment, marked ABI v6, is additive. It follows [ADR 0010](../../docs/adr/0010-phase5a-platform-and-compiler.md). With `IE` clear, or the IRQ sample clear, the CPU behaves exactly as above, so every v5 microprogram and timing is unchanged. It adds no pipeline stage, no stall and no bus signal.

**State.** The CPU gains `IE` (one bit) and the IRQ sample (one bit). A warm or cold reset clears both. The host sets the sample with `cons32_cpu_set_irq` ([ABI v6](../abi/c-odin-v6.md)) before each edge and the CPU keeps it until the next call. Neither bit affects any other state.

**IE.** Microcode reads IE with M source 27 and writes it with M-space DEST 26, from bit 0 of the ALU result. Both are in [microcode format v1](../microcode/format-v1.md). Hardware also clears IE when vector 6 is entered. A write to IE obeys the rules of every destination: a microword suppressed by its own fault, or by vectors 1–4 or 7, does not write it.

**When it is taken.** At the point where a NATIVE microword would dispatch the opcode at NPC, whether on its retire edge or later from the `Fetch` wait, the CPU tests `IE` and the IRQ sample. The test is made on an edge on which the opcode is queued, after the microword's own effects, including any write to IE or NPC, have applied. If both are set, the CPU does not dispatch. Instead:

1. The next micro-address is 6. The vector word executes on the following edge, as for vectors 1–5.
2. `IE` is cleared on this edge, after any write to IE by the same microword.
3. NPC, IR, the prefetch queue and `NATIVE_COUNT` are not changed. The opcode is not consumed and NPC still addresses it.
4. The interrupt test comes before the opcode checks. The bits 31:8 test of vector 5, `Dispatch_Missing`, and a poisoned-word `Memory_Error` are not raised for that opcode on this edge. They happen when the instruction is dispatched after the handler returns.

The IRQ sample is not changed by taking the interrupt. The NATIVE microword retires normally, since its effects belong to the previous native instruction. This is the same "never suppress the retiring microword" rule as vector 5. A NATIVE whose condition is false, or one outside native mode, does not dispatch and does not take an interrupt. A halted or faulted CPU takes none. The CPU does not take an interrupt while it executes a microword that is not a NATIVE dispatch point, so every native instruction completes or never starts.

**Edge timing.** The edge order is: Odin evaluates the bus, ticks the CPU, ticks the devices. Before the next edge Odin computes `(PENDING & ENABLE) != 0` from the devices as the tick left them, and calls `cons32_cpu_set_irq`. The CPU samples that level at the NATIVE boundary of the next edge.

| Edge | What happens |
| --- | --- |
| e | A device tick sets PENDING bit s. The CPU of edge e ran with the earlier level |
| between e and e + 1 | The host sets the IRQ sample to 1 |
| e + 1 | If a NATIVE boundary falls on this edge with IE set and the opcode queued, vector 6 is entered. IE clears on edge e + 1 and the vector word runs on e + 2 |

A source raised on edge e is therefore never seen by the CPU before edge e + 1. If the boundary falls later, the interrupt is taken at the first dispatch point with IE set and the sample still high. Events injected by the host between edges reach PENDING in the next tick and the CPU one edge after that.

**Microcode.** The native microprogram places the vector 6 code at micro-address 6, which jumps to the handler entry. The native-level behavior and traps are in [native ISA v2](../isa/native-v2.md#interrupts).

## Memory_Error vector (ABI v7)

This amendment, marked ABI v7, is additive. It follows [ADR 0011](../../docs/adr/0011-phase5c-kernel.md#cpu-amendment-catchable-faults). With `FAULT_VECTOR` clear, the CPU behaves exactly as above, so every v6 microprogram, including the v1 and v2 native images, and its timing is unchanged. It adds no pipeline stage, no stall and no bus signal.

**State.** The CPU gains `FAULT_VECTOR` (one bit) and the fault-address latch (32 bits). A warm or cold reset clears both. Microcode writes `FAULT_VECTOR` with M-space DEST 27, from bit 0 of the ALU result, under the rules of every destination: a microword suppressed by its own fault or by vectors 1–4 or 7 does not write it. Microcode empties the micro-return stack with M-space DEST 28 (`MRET_CLEAR`), whose value is ignored, at the end of the microword, after any CALL push or RET pop of that microword. Under the same destination rules, a suppressed microword does not clear it. The return depth is already observable and in the snapshot. Microcode reads the latch with M source 28 (`FAULT_ADDRESS`) and the address of the opcode the last NATIVE dispatch consumed with M source 29 (`IR_ADDRESS`), both from the state before the edge. The encodings are in [microcode format v1](../microcode/format-v1.md).

**When it is taken.** A `Memory_Error` enters vector 7 instead of `Faulted` when native mode is on and `FAULT_VECTOR` is set. For a suppressed microword both are taken from the state before the edge. For a poisoned opcode they are taken after the NATIVE microword's own effects, which may write either, as for the interrupt test. Every other fault, and every `Memory_Error` outside that condition, still enters `Faulted` as above. Vector 7 replaces only the final "enter `Faulted`" of each source. The point, the edge and the effects each source suppresses stay as specified above:

| Source | Edge vector 7 is entered on | Suppression | Latched address |
| --- | --- | --- | --- |
| The microword's own transaction (MEM, RPUSH, RPOP) | Its first response edge (fault point 3) | Every effect of the microword | The transaction's bus address (word-aligned for LOADB and STOREB) |
| A stack fill or spill | Its response edge | Every effect of the microword waiting on it | The fill or spill address |
| A poisoned NEXT_WORD | The retire edge (fault point 2) | Every effect of the microword. NPC still addresses the poisoned word | NPC |
| A poisoned opcode consumed by NATIVE | The dispatch edge, on the retire edge or from the `Fetch` wait | Nothing: the NATIVE microword retires and its effects commit. NPC, IR and the queue are unchanged, as for vector 5 | NPC |

On that edge the next micro-address is 7, the phase is `Execute` and the vector word executes on the following edge, as for vectors 1–6. Entering vector 7 saves no other state and changes neither `FAULT_VECTOR` nor `IE`. Fills and spills that ended on earlier edges stay done: their entries are on chip or in RAM at their home addresses. A coherence write-back started by the suppressed microword is abandoned, and the next microword makes its own check. Step 5 of the edge may latch a prefetch, as on any non-faulting edge. The latch is written only when vector 7 is entered. It holds that address until the next entry to vector 7 or a reset, so a `Memory_Error` that enters `Faulted` leaves it unchanged.

**Microcode.** The v1 and v2 native images never write `FAULT_VECTOR` or `MRET_CLEAR`, and they keep `HALT` at micro-address 7. The [native ISA v3](../isa/native-v3.md) image sets the bit in `SETTVEC` exactly while a trap handler is installed, and places a jump to its bus-error delivery at vector 7. Its trap delivery writes `MRET_CLEAR`.


<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
