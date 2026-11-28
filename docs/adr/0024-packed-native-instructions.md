# 0024 · Packed native instructions

**Status:** Proposed. The format and timing require reviewed benchmarks and edge fixtures.
This decision would amend the redesign restriction in [ADR 0009](0009-cpu-v1.md).

## Context

CPU v1 can retire a microword per edge. Its shared memory bus supplies one 32-bit instruction
word every two edges in steady state. A native opcode uses eight bits of that word and common
operands take the next full word. The complete checked-in mix attributes 56.59% of its measured
interval clocks to `LDL`, `LIT` and `STL`. Its measurements and the proposal’s earlier sort-only
window are recorded separately in the [implementation plan](../superpowers/plans/2026-11-28-native-density.md).

## Proposed decision

Use one native fetch mode with 16-bit-aligned byte PCs. Fetch from the existing aligned
32-bit bus into the existing word queue. A sequential word supplies two 16-bit slots. Common
forms use the low byte for the opcode and the high byte for a signed literal, frame slot,
stack depth or relative branch. The long form keeps full-width constants and targets.
Arithmetic continues to use stack operands. Keep the two-stage pipeline, writable 64-bit
control store, shared bus, stack and return-stack model, memory map and device clock.

Trial the following forms before freezing the native v6 specification. Short `LIT` sign-extends
its byte. Short `LDL` and `STL` address `-4 * (slot + 1)` from the existing frame pointer. Short
`PICK` retains its logical depth. Short `JMP` and `JZ` use signed slot displacement from the
following slot. Long operations carry a full 32-bit operand in two further slots. The encoder,
decoder and relocation design must agree on the prefix space, invalid encodings, unaligned
extension bytes and instruction boundaries. Resolve short branches within a section. Keep
external addresses in long fields unless a later design justifies short relocations.

Reserve `0xffff` as illegal so that filling the null page with ones retains its trap. Keep the
interrupted NPC and actual consumed instruction address precise at either half of a word.
Specify what happens when a long operand spans a poisoned word, when either half of a queued
word is written, and when an interrupt arrives while a block operation can restart. A native
dispatch counts once per instruction. Before freezing the format, specify whether dispatch
counts at opcode admission or once all long operand slots are available. This choice governs
breakpoints, profiling, and the ordering of faults and interrupts. The
[processor contract](../../spec/microarchitecture/processor-v1.md) defines the current baseline.

## Alternatives

A vector-5 prototype can inspect the rejected word, but the CPU has already declined the
native dispatch before it enters microcode. Dispatch attribution, subslot sequencing, precise
interrupts and breakpoints would all require additional state. This path does not give the
normal hardware fetch rate of two slots per word. Adding a few short forms to the 32-bit
opcode space can isolate the benefit of removing operand words, while every opcode still
costs a full fetch word.

Wider or burst SDRAM access can amortise setup across several aligned words. Packed slots
increase the useful instruction count per word on both the current reference bus and that
future controller. Serving instruction and data streams independently would require separate
bus and arbitration work. [FPGA migration](../fpga-and-verification.md)

Packing alone leaves `SWAP` at three microwords. Consider a narrowly scoped cached-stack
primitive with fill and underflow behavior defined at one edge. Measure that choice on
stack-allocated code. The packed format must work with the existing shuffle semantics.

## Compatibility and verification

The owner selected a replacement format on 28 November 2026. Retire old native image and
control-store formats and machine snapshots. The proposed version increments are native v6,
C/Odin ABI v14 and machine snapshots v12. Assign a new C32U container version even if
control words retain their layout. Mark packed ELF objects explicitly. Keep data and BSS
word-aligned when code addresses become two-byte aligned. Rebuild system
disks once the host and guest assemblers, compilers, linkers, loader, debugger and Lisp native
module generator agree on code fields. Lisp saved worlds containing legacy executable code
must reject that payload or rebuild it before execution. Preserve all v5.1 instruction and
kernel-visible functions, including pair arenas, interrupt and trap return, resumable block
operations, refusal reporting and clock sampling.

Approve the migration only after exact first- and second-half dispatch cases, cross-word
operands, same-word coherent writes, trap guards, interrupts and restores pass. Report whole
program clocks, instruction bytes and decoded dispatch counts on the same C, Lisp and media
workloads. Measure baseline, compiler-only and packed results separately. Keep the ordinary
suite and compiler self-check passing at every change.
