# cons32cc optimisations

This is the list of known optimisations in `cons32cc`: those that are on, those behind a flag,
the one in progress, and candidates still open. Update it in the same change that adds, enables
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
| Peephole bundle | Conditions as jumps, `a != b` as `SUB; JZ`, constant folding, no mask before a narrow store, symbol plus offset as one addend, pure operands reordered instead of swapped, and more | none | loader −15.6 %, boot −10.5 %, REPL −7.1 %, `.text` −9 to −14 % | [perf log 2026-11-30](research/perf-log.md), study fix 3 |
| Stack exchange use | `PICK n` / `PUT n` / `XCH n` at 1 clock to depth 62; `SWAP` kept as `XCH 1`'s short form | none (ISA) | see the next row | [ADR 0033](adr/0033-stack-exchange.md) |
| Stack-resident locals | Up to 12 word locals per function kept on the data stack; parameters stay where the caller pushed them; `ENTER`/`LEAVE` dropped when no frame access is left | `--no-stack-locals` | loader −29 %, boot −37 %, REPL −43 %, ConClear −45 % | [ADR 0034](adr/0034-stack-resident-locals.md) |

## Behind a flag

These work only with `--compile-all` native images and are not used by the default build.

| Flag | What it does | Record |
| --- | --- | --- |
| `--frameless-leaves` | Omits `ENTER 0`/`LEAVE` in eligible private leaf functions | [c-calling-v1](../spec/abi/c-calling-v1.md#private-frameless-leaves) |
| `--inline-static-leaves` | Substitutes the return expression of eligible private calls | [c-calling-v1](../spec/abi/c-calling-v1.md) |
| `--cache-loop-locals` | Carries one eligible local on the stack through a loop | `compiler/codegen_loop_cache.c` |
| `--verify-loop-stacks` | Reports pre-layout loop stack proofs; a check, not an optimisation | `compiler/loop_stack_*.c` |

Stack-resident locals cover most of what the first three were for. Measure before turning one
on, or retire it if it no longer pays.

## In progress

| Optimisation | Status |
| --- | --- |
| Value reuse, phase 1 (branch `codegen-reload-cse`, [ADR 0035](adr/0035-value-model.md)) | Storage classes, the `__shared` and `__device` tags in C and HolyC32, a value-state table over straight-line regions (a label is a meet with nothing known), class-based kills (a store ends only what it may overlap) and one policy file, `compiler/value_guides.c`. On by default, `--no-load-reuse` to disable; needs stack locals. The kernel, LIBGFX, LIBSND, the Lisp runtime and the C library were audited and tagged. Against main: −1.2 % instructions executed on the loader's DUEL check, −0.4 % on the Lisp REPL form; static repeats in `kernel.o` 531 → 473 global addressings and 110 → 87 recomputed loads, ROBOLISP 715 → 643 and 69 → 42 ([perf log](research/perf-log.md)) |
| Value reuse, phase 2 (later branch) | Real meets at joins (the intersection of the predecessors' states), values carried across loop back edges with availability proven at the head, type-based aliasing for pointer memory, and the inliner and shuffle reduction using the same model and guides |

## Candidates

From the [codegen study](research/codegen-study-2026-11-30.md) and later analysis. Estimates are not
measurements.

| Candidate | Needs ISA? | Notes |
| --- | --- | --- |
| Inliner for small functions (study fix 1) | No | Up to about 30 instructions, with the kernel and LIBGFX built as one unit each. Estimated −3 to −18 %; less now that calls with stack locals are cheaper |
| Align hot loop heads | No | A loop that moves by 2 bytes within its fetch words can take a clock more a pass: ±1.5 % on the loader bench with the same instructions ([perf log](research/perf-log.md), value reuse) |
| Fewer stack shuffles | No | 27–29 % of static instructions are `PICK`/`PUT`/`XCH`/`DUP`/`OVER`/`SWAP`/`ROT`/`DROP`. Better operand ordering and slot placement could cut some |
| Cheaper `ENTER`/`LEAVE`/`STL` microcode (study fix 4) | Microcode | Matters less now that 60 % of functions have no frame |
| `JNZ`, then a fused compare and branch (study fix 5) | Yes | ISA owner's call |
| Load and store with a displacement, `LOAD n` (study fix 6) | Yes | ISA owner's call; would shorten `LIT n; ADD; LOAD` field reads |
| Profile-guided optimisation | No | Block counts from the emulator's profiler replace the loop-depth weights in the SSA cost model, via a future `--profile-use`. The SSA design leaves a hook for it |
