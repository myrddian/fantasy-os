<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# cons32cc optimisations

This is the list of known optimisations in `cons32cc`: those that are on, those behind a flag,
and candidates still open. Update it in the same change that adds, enables
or drops an optimisation. Gains come from [the perf log](research/perf-log.md) and are measured,
never asserted in tests.

## Rule: track values by default, mark the exceptions

The compiler keeps track of what it has already loaded and computed, and reuses it, for every
untagged object, as C allows. An object that an interrupt, another task or a device changes
behind the code's back is the exception: it is tagged `__shared` (or `volatile`), or `__device`
for a hardware register, and only then is every access a fresh read. Code must not rely on
re-reads of objects that aren't marked (owner's direction, 2026-11-30). The tags, the classes and
the table are in [ADR 0035](adr/0035-value-model.md).

To do this the code generator needs a model, not pattern matching:

- **Storage classes**, each with its own rules for where it may live, what invalidates a copy, and what it costs to hold or re-make: constants, constant addresses, stack-slot locals, frame locals, non-volatile globals, memory through pointers, `volatile`, and device registers.
- **A value-state table per function**, recording what is known, where each value is (a stack slot, a frame offset, or memory only) and whether it's still valid, updated at stores, calls, joins and loop edges.
- **One policy** that decides whether each use takes a held copy, re-makes the value, or reloads it, within the stack budget. Later optimisations use the same model.

## On by default

| Optimisation | What it does | Off switch | Measured | Record |
| --- | --- | --- | --- | --- |
| SSA optimisation and placement | Lifts eligible functions, optimises values and loops, places values on the data stack, closes dead slots and folds immediate ADD updates. Can select the frame-based backend per function. | `--no-ssa` or `make CONS32CC_SSA=0` | 1.70% fewer clocks across four fixed workloads, 10,258 fewer full-console spills | [ADR 0037](adr/0037-default-ssa.md) |
| Peephole bundle | Conditions as jumps, `a != b` as `SUB; JZ`, constant folding, no mask before a narrow store, symbol plus offset as one addend, pure operands reordered instead of swapped, and more | none | loader −15.6 %, boot −10.5 %, REPL −7.1 %, `.text` −9 to −14 % | [perf log 2026-11-30](research/perf-log.md), study fix 3 |
| Stack exchange use | `PICK n` / `PUT n` / `XCH n` at 1 clock to depth 62; `SWAP` kept as `XCH 1`'s short form | none (ISA) | see the next row | [ADR 0033](adr/0033-stack-exchange.md) |
| Stack-resident locals | Up to 12 word locals per function kept on the data stack; parameters stay where the caller pushed them; `ENTER`/`LEAVE` dropped when no frame access is left | `--no-stack-locals` | loader −29 %, boot −37 %, REPL −43 %, ConClear −45 % | [ADR 0034](adr/0034-stack-resident-locals.md) |
| Straight-line value reuse | Track untagged values across safe operations with stack-resident locals. Stores invalidate overlapping values. Volatile, shared and device accesses stay fresh. | `--no-load-reuse` | DUEL loader −1.2% instructions, REPL −0.4% instructions | [ADR 0035 and tag audit](adr/0035-value-model.md) |

## Behind a flag

Both backends and the optional automatic inliner support native images and relocatable ELF objects.
The older experimental switches have narrower coverage.

| Flag | What it does | Record |
| --- | --- | --- |
| `--frameless-leaves` | Omits `ENTER 0`/`LEAVE` in eligible private leaf functions | [c-calling-v1](../spec/abi/c-calling-v1.md#private-frameless-leaves) |
| `--auto-inline` | Inline direct calls under a growth budget. Both dialects support `inline`, `__always_inline` and `__noinline`. | [Direct-call inlining](../spec/abi/c-calling-v1.md#direct-call-inlining) |
| `--inline-static-leaves` | Substitutes the return expression of eligible private calls | [c-calling-v1](../spec/abi/c-calling-v1.md) |
| `--cache-loop-locals` | Carries one eligible local on the stack through a loop | `compiler/codegen_loop_cache.c` |
| `--verify-loop-stacks` | Reports pre-layout loop stack proofs; a check, not an optimisation | `compiler/loop_stack_*.c` |

## Candidates

From the [codegen study](research/codegen-study-2026-11-30.md) and later analysis. Estimates are not
measurements.

| Candidate | Needs ISA? | Notes |
| --- | --- | --- |
| Cheaper `ENTER`/`LEAVE`/`STL` microcode (study fix 4) | Microcode | Matters less now that 60 % of functions have no frame |
| `JNZ`, then a fused compare and branch (study fix 5) | Yes | ISA owner's call |
| Load and store with a displacement, `LOAD n` (study fix 6) | Yes | ISA owner's call; would shorten `LIT n; ADD; LOAD` field reads |
| Profile-guided optimisation | No | Block counts from the emulator's profiler replace the loop-depth weights in the SSA cost model, via a future `--profile-use`. The SSA design leaves a hook for it |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
