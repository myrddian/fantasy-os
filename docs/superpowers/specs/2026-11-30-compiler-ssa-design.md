<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# cons32cc phase 2: an SSA optimiser between code generation and layout

**Status:** design, awaiting the owner's approval. Branch `codegen-ssa`, cut from
`codegen-reload-cse` (phase 1, [ADR 0035](../../adr/0035-value-model.md)), which merges with it.

## Why

The owner: "a compiler makes or breaks a system". CONS-32 is a stack machine whose hardware now
gives cheap deep stack access (`PICK`/`PUT`/`XCH` in 1 clock to depth 62, [ADR 0033](../../adr/0033-stack-exchange.md)),
but `cons32cc` cannot use it well. It is a one-pass tree walker that writes stack code directly,
and every optimisation since has been a rewrite of that flat instruction list: the peephole pass,
stack-resident locals ([ADR 0034](../../adr/0034-stack-resident-locals.md)) and phase 1's value reuse.
None of them has a control-flow graph, so knowledge stops at every label, and phase 1 gained only
about 1 % (loads −0.3 to −1.0 % at run time) while costing stack depth and a 4 % regression on
`cons32_puts`.

The owner asked for modern compiler techniques. The compiler should know what value is where,
when it is valid and how best to use it, across branches and loops, and decide what lives in the
stack registers from liveness and cost instead of fixed rules.

## Goals

- Values survive joins and loops: an untagged global, array element or pointer load that has not
  been invalidated is computed once.
- Loop-invariant loads and arithmetic of untagged data leave loops.
- Constants propagate and fold across blocks; dead code and dead values go.
- One back end decides, from liveness, use counts weighted by loop depth and a clock cost model
  that charges for depth past the 64-entry on-chip buffer, which values stay on the data stack,
  which are re-made and which go to the frame. It replaces both the stack-locals pass and phase
  1's reuse once it matches or beats them.
- Every bench measured as phase 1 was: same-tree A/B, opcode profile, depth and spills, static
  counts, `.text` sizes.

## Non-goals

- No ISA or microcode change.
- No inliner in this project (it will use the same SSA form later, see Candidates in
  [docs/compiler-optimisations.md](../../compiler-optimisations.md)).
- No change to the front end (parser, types, `codegen_*.c` expression and statement generation)
  beyond recording information the optimiser needs on instructions.
- No new source syntax beyond phase 1's `__shared` and `__device`.

## Anti-goals (a failure even if it works)

- Touching an access of `volatile`, `__shared` or `__device` data: never removed, merged,
  duplicated, moved across another such access, or moved out of a loop.
- Breaking self-hosting: the compiler must still compile itself on the machine (strict C99
  subset, no floating point, no `long long`, no VLAs, host reached only through `compiler/sys.h`,
  16 MiB of RAM, arena allocation).
- A bench slower than its measured noise without an understood, recorded reason.
- Interrupts-off spans in the kernel past 8,295 clocks, or a timing test made to pass by changing
  its budget.

## Constraints

- `docs/coding-standard.md` file and function size limits; `make check` enforces them. The
  optimiser is many small files (`compiler/ssa_*.c`), split by responsibility.
- Memory: each function's SSA lives in a per-function arena freed when the function is lowered
  (`Arena`: `arena_init`, `arena_alloc`, `arena_free`). Peak use must fit self-hosting.
- Compile time is measured (host `cons32cc` on the kernel and ROBOLISP, and instructions
  executed for one self-hosted compile of a sample file under the emulator) and reported. It is
  not a pass/fail gate.
- `make test` before every commit, `make -k test-all` once before merge. `make test-selfhost` is
  run only when the owner asks (it takes many minutes); the plan ends by asking.
- Timing is measurement only, never asserted in tests.
- Tests use the existing compiler test layout (`tests/compiler/`), with run-time results checked
  against host cc as phase 1 does.

## Approaches considered

1. **Flow analysis on the existing stack code.** A control-flow graph and dataflow over the
   instruction list: available values meet at joins, loop-invariant hoisting, a depth cost.
   Smallest, but stack code is hard to analyse and reorder because a value's position moves with
   every push and pop; it tops out early, and its analyses would be thrown away later.
2. **Lift each function into SSA, optimise, lower back to stack code.** *Chosen by the owner.*
   The front end is unchanged; the lifter reuses the proven stack-depth flow of
   `stack_locals_flow.c`; standard SSA passes do the analysis; a new back end allocates the stack.
   The control-flow graph of approach 1 is its first step.
3. **A full SSA middle layer from the syntax tree.** The textbook design, with type information
   free, but it rewrites most of code generation and puts self-hosting at the most risk.

## The design

### Where it runs

Per function, at the point where `gen_stack_locals` runs today (end of `gen_function` in
`compiler/codegen.c`), on the function's raw frame-based code: every local in a frame slot,
reached by `LDL`/`STL`, before the stack-locals rewrite. The function's instructions are lifted,
optimised and lowered, replacing its range in the image list; the image's final peephole pass and
layout follow as now. A function the lifter refuses (below) goes down today's path unchanged:
stack locals, phase 1 reuse, peephole.

Switches: `--no-ssa` selects today's path for every function (A/B and fallback). Phase 1's
`--no-load-reuse` stays meaningful on the old path. Once the SSA path matches or beats the old
one on every bench, the old stack-locals and reuse passes are kept only behind `--no-ssa`; their
removal is a later decision.

### Step 1: control-flow graph and loops

Basic blocks from labels and transfers (`JMP`, `JZ`, `RET`, `IRET`, and `JMPI` with a known
switch table from `codegen_switch.c`), predecessor and successor edges, the dominator tree, and
loop nesting from back edges. Deliverables at this step:

- the graph, dominators and loops, tested on compiled shapes;
- phase 1's reuse given real meets at joins (the intersection of predecessor states) and a depth
  charge near the 64-entry buffer, as an interim gain on the old path;
- the `cons32_puts` (+4 %) and one-page hold save (+3.1 %) regressions explained and fixed or
  recorded.

### Step 2: SSA round trip, no optimisation

**Lifting.** Abstract interpretation of the stack per block in reverse post-order. Each pushed
word becomes an SSA value; each instruction an SSA operation with its operands. Stack entries
live across a block boundary become block parameters (equivalent to phis), using the depth that
`stack_locals_flow.c` already proves equal at joins. Frame slots that are never address-taken
(no `LEAL` reaches them, accessed only as whole words by `LDL`/`STL` of their exact offset) become
SSA variables, with phis placed by the on-the-fly construction of Braun et al. (2013, "Simple and
Efficient Construction of SSA Form"), which needs no dominance frontiers. Other frame bytes, and
all memory, stay as loads and stores.

**Memory.** Loads and stores carry phase 1's `access` class (`ACCESS_TRACKED`, `ACCESS_FRESH`,
`ACCESS_DEVICE`, unmarked) and, where known, a base (a symbol plus offset range, a frame offset,
or "pointer"). A memory state token threads through every operation that may touch memory, so
the order of memory effects is explicit. Calls, `CALLI`, block operations (`MOVEW`, `FILLW` and
the rest), device builtins and unmarked stores produce a new memory state that clobbers all
memory. A store with a known symbol base clobbers only overlapping ranges of that symbol and
pointer memory. Fresh and device accesses are ordered among themselves and never removed.

**Refusals.** A function goes down the old path if it has instructions marked `fixed` (HolyC32
asm), raw native or context operations (`RDCTX`, `WRCTX`, `SPILL`, `SETTVEC`, `SETIVEC`, `IRET`
as the function's own return), a `JMPI` whose targets are unknown, or anything the lifter cannot
give a stack effect. Each refusal is counted by reason in a `--ssa-report` output, so coverage is
measured.

**Lowering, step 2 form.** Straightforward: values are evaluated in operation order, every value
used more than once or across a block goes to a frame slot (`STL`/`LDL`), and block parameters
become stores in each predecessor. Then the old stack-locals pass runs on the result. The test of
step 2 is that all suites pass with every eligible function round-tripped, and benches stay within
noise of the old path. This proves the lifter before anything depends on it.

### Step 3: optimisation on SSA

In this order, repeated once:

- **Sparse conditional constant propagation** (Wegman and Zadeck), folding constants and removing
  branches never taken.
- **Global value numbering**, dominator-based, over pure operations and loads: two loads with the
  same address value, the same memory state and `ACCESS_TRACKED` are one value. Store-to-load
  forwarding where a tracked store with a known base dominates the load with no clobber between.
- **Loop-invariant code motion** of pure operations and tracked loads whose memory state is not
  clobbered inside the loop, into the loop preheader (created when missing). Never fresh, device
  or unmarked accesses.
- **Dead code elimination**, including dead stores to SSA variables and unused pure values.

Type-based alias analysis is not in this project. It needs types on the instruction stream and is
listed as a candidate.

### Step 4: stack allocation

The lowering of step 2 is replaced by a back end that chooses where each value lives:

- **Expression-shaped values** (one use, used right after in the same block in stack order) stay
  as plain stack temporaries, as the tree walker produces them.
- **Other values** get a decision from a cost model in one file, extending phase 1's
  `value_guides.c` idea: keep on the data stack (a slot reached by `PICK`/`PUT`/`XCH`, at most
  depth 62, cost 1 clock), re-make (a constant or constant address: `LIT` short 1 clock,
  `LIT.long` measured), or the frame (`LDL` 4, `STL` 5). Uses are weighted by 8 per loop level up
  to 4 levels, as ADR 0034 does. Holding a value past the 64-entry on-chip buffer is charged its
  measured fill and spill cost.
- **Slot assignment** by liveness: values whose live ranges do not overlap share a slot. Slots sit
  below the block's temporaries, as ADR 0034's do; block parameters are reconciled at edges with
  `PUT`/`XCH` sequences (parallel copies).
- **Shuffle reduction**: operand order chosen to avoid `SWAP`/`XCH` where the operation commutes,
  and adjacent `PICK`/`PUT` pairs folded, the way Koopman's stack scheduling does locally.

When step 4 matches or beats the old path on every bench, the SSA path becomes the default.

### Debugging and tools

The debugger's return-stack backtrace (ADR 0034) and symbols are unaffected. `-S` output still
round-trips through `cons32-native`. A `--ssa-dump` option prints a function's SSA before and
after optimisation, for tests and for the owner to inspect.

## Measurement at each step

As phase 1 did, every step ends with a perf log entry and report: same-tree A/B (`--no-ssa`
against the SSA path), each bench on its own and repeated when noisy; clocks for the loader, boot,
console rows, Lisp REPL, `bench-stacks`, `bench-blocks` and DUEL scenes; the native opcode profile
(loads, stores, stack operations, frame operations, `LIT.long`, and their shares of clocks) on
boot, the REPL and a console bench; peak and typical depth with spills past 64; the trap stack
peak; stackuse.py static counts; `.text` sizes; compile time and memory; `--ssa-report`
coverage.

## Delivery

One branch, `codegen-ssa`, carrying phase 1. Each step is reviewed and benched before the next
starts. The owner sees results at the end of each step. One PR at the end, merged only with the
owner's approval, after `make -k test-all` and, if the owner asks, `make test-selfhost`.

## Decisions taken while writing (the writer's calls, open to the owner's correction)

- **The tag check is redone, inside this project.** ADR 0035 checked which data needs a tag on the
  basis that nothing carries across a label. Steps 1 and 3 break that basis. Before step 1's
  join meets and again before step 3's GVN and LICM are switched on, the kernel, LIBGFX, LIBSND,
  the Lisp runtime and libc are checked again for untagged data that an interrupt, another task
  or a device changes and that code polls or re-reads across a join or loop (ADR 0035 names
  `scheduling`, `taken`, `windows_ready` and `depth` as left untagged). Those get `__shared` or
  `__device`, each listed with its reason in the step's ADR section. That is the owner's rule:
  data that must be read fresh carries a tag in the source.
- **"Matches" means within measured noise**, about ±1.5 % from fetch layout, or the spread of
  repeated runs where that is larger. **End state:** the SSA path becomes the default when it
  gains overall and every bench that stays slower than noise has an understood, recorded reason.
  If it doesn't gain overall, it merges opt-in behind a flag and the report says why.
- **The per-function stack budget stays at 12 slots** (`STACK_LOCALS_MAX`) and depth 62, as
  ADR 0034 sized the trap stack and task margins on it. Step 4 can do more within it by sharing
  slots between values whose live ranges don't overlap. Raising the cap would need a new ADR.
- **The depth charge** uses the function's static depth plus an assumed caller depth taken from
  measurement: the typical entry depth seen in `bench-stacks` and the REPL profile, one
  constant recorded in the cost model. No interprocedural analysis. If `cons32_puts` turns out
  to be call-chain depth or fetch layout rather than reuse, step 1 records that, and it is
  fixed where it belongs.
- **Step 2's bar is correctness**: all suites pass with every eligible function round-tripped.
  Its benches are recorded but do not block step 3. The naive lowering is expected to be slower,
  and step 4 replaces it.

## Keep room for profile guidance (owner, at approval)

The owner wants profile-guided optimisation kept in mind. It is not built in this project, but
the design leaves the door open. The cost model takes each block's weight from one function, so
the loop-depth estimate (8 per level) can later be replaced by measured block counts. Those would
come from the emulator, which already has an exact opcode profile and a sampled PC profile
(`simulator/monitor/profile.odin`). The counts would be written to a file that a future
`--profile-use` reads, keyed by function and block. PGO is added to the candidates in
`docs/compiler-optimisations.md`.

## Left to the builder

- The SSA data structures (operation and value records, block parameters versus explicit phi
  operations), as long as they fit a per-function arena and the coding standard.
- File split and names under `compiler/ssa_*.c`.
- The exact refusal list, beyond the classes above, recorded with counts.
- How the step 1 interim join meets are implemented on the old path.
- The test shapes for each pass, beyond: every pass has positive and negative tests, and tagged
  data has explicit "never touched" tests for each pass.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
