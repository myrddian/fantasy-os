<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Native profiling, compiler optimisation and instruction density

[Delivery graph and review record](2026-11-28-native-density-delivery.md)

## Measurements

The proposal used GitHub `main` at `1b707d3`. The delivery starts at `f7dc68c`, which includes
Phase 5e, U4 and the v5.1 block, refusal and timing extensions. `step_native` stops at a dispatch
edge. The difference between consecutive dispatch clocks measures the earlier instruction,
including intervening prefetch, bus, interrupt and stack-buffer work. Only consumed opcodes
increment `NATIVE_COUNT`. The first boot edges and clocks after the final dispatch have no
completed interval.

The original mix source was unavailable. The checked-in mix uses the same three algorithms
with reproducible input and a checked checksum. Its complete run and the proposal’s sort-only
window are different measurements. The original `fib(20)` fixture still returns 6,765 at
2,024,536 edges on both baselines. On `f7dc68c`, 1,230 startup `DIV` instructions each took
276 edges for a total of 339,480, or 16.77% of the complete run. The first 150,000 completed
intervals plus 30 boot edges took 1,142,834 edges. `CALL`, `RET`, `ENTER` and `LEAVE` totaled
362,485 of those edges (31.7%). The repeated calculation is `80 / 2` in the runtime console
row loop. Divide timing depends on the operands and division path.

The post-peephole historical compiler assembly contains 46,554 instructions, of which 9,528
are `LIT`, 8,844 `LDL`, 3,066 `STL`, 1,633 stack shuffles and 188 `SWAP`. There are five
adjacent-instruction rewrite rules, a jump-to-next-label removal and an unreachable-code pass.
`const_eval` currently serves required constant expressions. The CPU caches 64 data-stack
entries. RAM prefetch supplies one aligned word every two edges in steady state. A data access
takes three edges on the same bus. `SWAP` takes three microwords in the current control store.
`PICK` reads the stack home through the bus and can spill cached values before that read.

## Step 1. Dynamic profiling

Observe the existing successful-dispatch counter from the shared host edge loop. Collect
completed interval clocks and counts by opcode. Track the starting clock, leading clocks,
trailing clocks and the last dispatch separately. A pure microprogram accumulates leading
clocks. Take no samples on halted idle ticks. Start a fresh host epoch after machine replacement
and leave snapshot bytes independent of profiling. Both monitor and MCP report the same schema.
Use bounded MCP pages so profiles fit the existing frame cap.

`make bench-native-profile` runs the deterministic mix, recursive `fib(20)`, the sound-channel
loop and a Lisp seed workload that builds and walks a list. The first three run from boot to
halt and check their final stack values. The Lisp window begins with submission of an already
entered form and ends on the result printer’s first opcode. It checks the returned value once
the breakpoint is cleared. Record total clocks, dispatches, attributed clocks, dominant opcode
shares and result checks. Preserve workload inputs and measurement boundaries when comparing
compiler output. Compare the profiler to the existing trace and to repeated `step_native` calls.

The pre-optimisation baseline uses the guest sources and control store from `f7dc68c`.

| Workload | Window edges | Native dispatches | Attributed edges | Edges per completed interval |
| --- | ---: | ---: | ---: | ---: |
| Mix | 2,730,343 | 625,720 | 2,730,312 | 4.363 |
| `fib(20)` | 2,024,536 | 308,093 | 2,024,505 | 6.571 |
| Sound channel | 450,010 | 27,199 | 449,979 | 16.545 |
| Lisp seed list | 21,933,676 | 2,897,518 | 21,933,664 | 7.570 |

`LDL`, `LIT` and `STL` account for 56.59% of attributed clocks in the checked-in mix’s full run.
Each interval rate excludes leading and trailing clocks. The sound run includes the hardware
sample deadline. The Lisp run includes the work from pressing Enter through the dispatch at
`lisp_print`, with the 16-element workload returning 120.

## Step 2. Compiler and runtime improvements

Keep the native ISA and code format fixed. Give each transformation its own correctness
fixture, compiler self-check, ordinary suite and measured before-and-after result.

- **Stack locals.** Begin with explicit expression-stack effects and a basic-block dataflow
  analysis. Reconcile identical stack states at joins and spill at unsupported calls, return,
  inline assembly and address escapes. Keep address-taken, volatile and aggregate objects in
  memory. Prefer `DUP`, `OVER` and `SWAP` for shallow cached values. Measure `PICK` separately.
  Extend to loop-carried state after measuring the basic-block implementation.
  Test recursion, breaks, cleanup, assembler interoperability and debugger frame visibility.
  Amend the calling convention where the current frame and empty-stack guarantees change.
  [Koopman’s stack scheduling research](https://users.ece.cmu.edu/~koopman/stack_compiler/stack_co.html)
- **Constant division and remainder.** Fold side-effect-free constant expressions first.
  Handle power-of-two divisors with shifts or masks and retain signed truncation toward zero.
  The ISA’s `MUL` returns the low word. General reciprocal transforms need a proven input range
  or a measured 32-bit construction of the high product. Preserve division by zero, signed
  extrema and operand evaluation. Compare `/26` and `%26` against a reference at boundaries.
- **Calls.** First identify eligible leaf functions with no local frame, variadic setup, frame
  access, inline assembly or interrupt convention. Preserve externally visible ABI and unwind
  behavior. Gate small static inlining by measured cost and verify recursive and address-taken
  cases. Update stack traces and the calling convention with the chosen frame representation.
- **Peepholes.** Select adjacent patterns from measured instruction streams. Require equivalent
  stack effects, memory ordering and trap behavior across the replacement.
- **Runtime startup.** Put the row width in a required constant expression, preserve 40 text
  words per row and compare whole-run clocks and startup `DIV` counts before and after.

### Remaining loop-carried stack scheduling

A hand-scheduled v5.1 mix prototype kept the inner sort index on the data stack while
preserving its frame writes. It used 1,873,847 edges, down from 2,146,959, and reduced `LDL`
from 99,618 to 31,085. The result and final stacks matched. The loop's peak occupancy grew
by one word. The prototype is feasibility evidence for an explicit compiler mode.

The verifier records eligible structured-loop regions before layout. It checks incoming edges
from the entire emitted function and validates stack depth, cache validity and operands at each
join and backedge. Tests cover entry without preload, mismatched joins, a zero-net shuffle that
would consume the cache, unknown opcodes and uninitialized zero-iteration loops. Rejected input
must generate byte-identical code.

The first opt-in C32N mode carries one initialized frame-backed integer local in a private
function. Frame reads stay coherent after completed writes. The initial contract excludes host
edits to the live cached slot and direct stack-pointer writes. Each exit drops the extra word.
Admit memory accesses only when proven based on declared storage disjoint from the cached slot.
Reject raw pointers, possible aliases, escaping or volatile locals, aggregates, inline assembler,
frame and DSP observers, and calls or indirect exits whose effects are unknown. Compare result,
frame values and stack depth on normal, break and continue exits. Include IRQ continuation,
snapshot replay and exact stack-limit behavior before extending the mode to guest ELF or defaults.

## Step 3. Packed native encoding design

Review [proposed ADR 0024](../../adr/0024-packed-native-instructions.md) before replacing the fetch mode. It must amend ADR 0009’s
restriction on redesign while retaining the microinstruction pipeline, microword encoding,
shared bus, memory map and device timing. The current candidates below define work for the
review. The approved ISA spec will pin the actual byte layout and all observable behavior.

- Read two little-endian 16-bit slots from each aligned bus word, keeping byte PCs at two-byte
  alignment. Give common opcodes an 8-bit operand field. `LIT` sign-extends its operand.
  Current compiler locals use negative offsets from the frame pointer. Evaluate encoding slot
  `n` as `-4 * (n + 1)` and using a long operand for zero and positive offsets. Define `PICK`
  depth using the current ABI. Use short signed relative control transfers in 16-bit units.
  Preserve full 32-bit constants and addresses with a distinct long form. Arithmetic keeps
  stack-only operands. Measure the frequency of actually encodable forms before freezing them.
- Keep the prefetch queue aligned to bus words and the consume pointer aligned to native slots.
  An extended operand can straddle words. Require all needed slots before consuming it and
  specify poison priority, saved PC, fetch flush and interrupt delivery for each case. Keep
  whole-word invalidation on any overlapping byte write. A larger FPGA burst can fill several
  aligned words while the packed format gives two slots per word. Measure sustained and
  branch-heavy execution separately before changing the two-word reference queue.
- A vector-5 experiment can decode a rejected word with `NEXT_WORD`, but hardware has already
  declined to consume a native opcode. It has neither a saved half-slot nor a dispatch event.
  Simulating subslot sequencing in the handler also needs new interrupt and debugger state.
  Word-sized short aliases are a possible control experiment for operand bytes. Measure the
  packing approach in fetch and dispatch rather than treating either experiment as equivalent.
- Design a fast shuffle path separately. Packing lowers fetch demand. The existing `SWAP`
  handler uses three microwords, so a one-edge shuffle requires a new datapath or an
  independently justified microword operation with defined stack semantics.
- Keep all v5/v5.1 behavior including pair contexts, traps and `IRET`, block transfer resume
  positions, refusal context and clock selectors. New image, snapshot and C/Odin ABI versions
  must reject retired native formats. Rebuild and verify every system-disk artifact, compiler,
  guest loader, assembler, disassembler and Lisp native module. Old source can be reassembled.
  Version native code within Lisp bands so old payloads cannot execute under the new encoding.
  Give packed ELF objects an explicit format marker and retire old word-mode control images.
- Update debugger stepping, breakpoints, traceback, MCP addresses and the loader’s strict
  trap-leaf matcher. Rebuild the fixed kernel export shims and maintain the null-page trap.
  Define IR, IR address, saved NPC, call return and NATIVE_COUNT when an
  interrupt or bad extension falls between halves. Keep external relocations full-width where
  possible, and make the loader and toolchain agree on unaligned writes to long operands.
  Restrict short relocations to resolved intra-section branches unless the reviewed format
  makes external short relocations necessary.

Gate the new format on independently calculated edges at both word offsets, cross-word long
operands, interrupts and returns, write invalidation, faults, legacy format rejection and new
snapshot replay. Run guest CC/LD parity, kernel, Lisp, graphics and sound requirements with the
rebuilt disk. Report code size and guest clocks against the measured Step 1 and Step 2 baselines.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
