<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0024 · Packed native instructions

**Status:** Accepted. This decision amends the redesign restriction in
[ADR 0009](0009-cpu-v1.md) for the changes specified below.

## Context

CPU v1 can retire a microword per edge. Its shared memory bus supplies one 32-bit instruction
word every two edges in steady state. A native opcode uses eight bits of that word and common
operands take the next full word. The complete checked-in mix attributes 56.59% of its measured
interval clocks to `LDL`, `LIT` and `STL`. The earlier sort-only window and whole-run baselines
are recorded in the [implementation plan](../superpowers/plans/2026-11-28-native-density.md).

A static count at `cdf0703` finds that 374 of 453 mix literals and 9,164 of 10,346 compiler
self-image literals fit the short form. This count keeps relocatable literals long. All 460
mix local loads and 277 local stores fit, as do 9,329 of 9,337 loads and 3,189 of 3,194 stores
in the self-image. The count addresses static encoding only. Throughput depends on bus
contention, instruction mixes and handler costs and requires actual packed profiles.

## Decision

Use one native fetch mode with 16-bit-aligned byte PCs. The existing two aligned 32-bit queue
entries feed low and high slots. The low byte is the opcode and the high byte carries a compact
operand or zero. A single `FE` escape keeps the canonical operand opcode in its high byte and
carries the full value in the next two slots. Simple operations keep their stack operands.
Arithmetic gains no new addressing mode. `FF FF` is illegal so the null page retains its trap.

Admission is atomic across an instruction's slots. Admission advances NPC to the next
instruction and captures the decoded operand for `NEXT_WORD`. IR and its address describe
the last instruction admitted, including after faults or interrupts. Vector 7 has a separate
`FAULT_PC` latch so a fetch error can report the pending instruction while an executing data
fault keeps its existing diagnosis. An interrupt can resume exactly between the two halves of
a word. Bus scheduling and next-edge availability carry forward. Writes invalidate queued
words on any overlapping byte and leave an already admitted operand unchanged.

The two-stage pipeline, writable 64-bit control store, shared bus wiring, stack and return-stack
model, memory map, device clock and existing v5.1 program capabilities carry forward. The
software contract keeps shims at their existing addresses with an aligned target store and
specifies even native PCs separately from word-aligned data. The specifications pin the
byte encoding, edge behavior, container versions and rejection rules.

- [Native ISA v6](../../spec/isa/native-v6.md)
- [Native fetch and admission](../../spec/microarchitecture/native-fetch-v6.md)
- [Host, object, kernel and Lisp contracts](../../spec/abi/packed-native-v6.md)

## Alternatives

**Use vector 5 to emulate compact operands.** The hardware rejects a word with upper bits
set before it latches canonical IR, advances NPC or increments the native dispatch count.
Microcode at vector 5 can read NPC and issue a separate aligned load to inspect the rejected
word. The load competes with prefetch, and that path still lacks an instruction subslot, correct
second-half interrupt resume and normal dispatch/profiling events. It can prototype a subset
of short semantics at trap cost. Delivering the throughput and observability still needs the
native fetch change.

**Use short opcodes in the word format.** Assigning compact aliases within a 32-bit word would
save some operand fetches with smaller CPU changes, but every no-operand operation still
needs one word. Putting nonzero operand bits into the existing word requires changing the
hardware check that sends those bits to vector 5. A wide opcode table or disjoint short
families also commit opcode space that the 8+8 layout can share by operand class.

**Use per-operation long aliases or separate prefix state.** Aliases consume a second opcode
for each operand family. A separate prefix state admits or changes state before it has all
the bytes, which needs interrupt, fault, and snapshot rules for a partly consumed
instruction. Using `FE` once with the canonical opcode gives a uniform six-byte length.
An aligned 32-bit extension layout with optional padding would preserve aligned operand
access, at the cost of address-dependent lengths and less predictable relaxation. The
two-slot extension is aligned in the live export shims by placing their JMP at offset +2.

**Let handlers consume a packed operand later.** This would preserve opcode-only admission,
but an operand would then have its own fetch stalls, word-boundary and poison effects after
dispatch. For example, old CALL can push before operand poison and JZ can pop before operand
poison. Full admission gives a single boundary for the debugger, profiler and IRQ, and a
commit point for self-modifying code. The deliberate fault-order change puts failed
instruction fetch before any handler effects.

**Increase fetch bandwidth instead.** SDRAM bursts amortise setup across aligned words.
The packed format doubles the available slots per word on the reference bus and on a
future burst controller. Each returned word needs the same valid/poison and ordering rules.
A later burst implementation can buffer more aligned words and apply the same retirement
boundary; a write still invalidates retained copies and any outstanding reply for that
region. A split instruction/data path has its own arbitration and coherence cost.
[FPGA migration](../fpga-and-verification.md)

**Add a cached-stack exchange.** Packing leaves the existing `SWAP` handler at three
microwords. A single-edge exchange uses an unused destination with a narrowly specified
encoding and can benefit stack-local scheduling. Measure it against the packed baseline
with the old handler, then select it on its own edge and workload results.

## Compatibility and evidence

The owner selected replacement of the older formats on 28 November 2026. Retire native
word-mode images, their C32U containers and snapshots, and reject unmarked packed ELF.
v6 is the only native ISA target and provides the v5.1 capabilities. Use C32N v6, C32U v3,
C/Odin ABI v14, snapshot v12, ELF objects v2 and Lisp band and module v2. Rebuild the
system disk and its executable caches with the new toolchain. Prior source projects can
reassemble and recompile under the v6 rules.

Independent review verified failed headers, slot alignment, operand availability, interrupt
resume, write coherence, shims, relocations and snapshot replay. The ordinary suite, compiler
self-check, saved Lisp world and device checks passed. Against the preceding compiler
checkpoint, the measured packed workloads used 36.0% fewer edges for mix, 17.0% for
Fibonacci, 32.3% for sound and 26.7% for the warmed Lisp evaluator. A separate one-edge
exchange experiment saved a further 5.01% on packed mix. The adopted stock control store
uses the three-edge exchange. The [delivery graph](../superpowers/plans/2026-11-28-native-density-delivery.md)
records the exact measurements and review evidence.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
