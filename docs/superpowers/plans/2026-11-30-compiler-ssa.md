<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# cons32cc Phase 2: SSA Optimiser Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Lift each compiled function into SSA, optimise it (SCCP, GVN with forwarding, LICM, DCE),
and lower it back to stack code with a liveness- and cost-driven stack allocator, measured at every
step.

**Architecture:** A per-function pipeline at the point where `gen_stack_locals` runs in
`gen_function` (`compiler/codegen.c`): build the control-flow graph from the function's raw
frame-based instructions, lift to SSA (block parameters for stack words, Braun et al. construction
for frame slots, a memory-state token), optimise, lower, and replace the function's range in the
image. A function the lifter refuses goes down today's path. All new code is `compiler/ssa_*.c` with
one public header `compiler/ssa.h`.

**Tech Stack:** C (strict C99 subset of `compiler/`), POSIX sh test harnesses, Make, the CONS-32
emulator for runs and profiles.

**Spec:** `docs/superpowers/specs/2026-11-30-compiler-ssa-design.md` (branch `codegen-ssa`, which
carries phase 1, `docs/adr/0035-value-model.md`).

## Global Constraints

- Work in worktree `/Users/enzoreyes/fantasy-os/.claude/worktrees/agent-a2e8f24ef6b4c45f3`, branch `codegen-ssa`. Never push or merge.
- `compiler/` is a strict C99 subset: no floating point, no `long long`, no VLAs; host reached only through `compiler/sys.h`. It must still compile itself.
- `docs/coding-standard.md`: at most 400 lines per file and 100 per function (warnings at 300 and 60); split by responsibility, never cram to pass `make check`.
- Per-function SSA memory comes from one `Arena` freed after the function is lowered (`arena_init`, `arena_alloc`, `arena_free`).
- Never remove, merge, duplicate, hoist, or reorder relative to each other any access with `access` `ACCESS_FRESH` or `ACCESS_DEVICE`; treat `ACCESS_UNMARKED` stores as clobbering all memory and unmarked loads as never reusable.
- Calls, `CALLI`, block operations (`MOVEW`, `MOVEB`, `FILLW`, `FILLB`, `MOVER`, `FILLR`, `MOVEK`), `OUTW` and device builtins clobber all memory.
- Trapping operations (`DIV`, `MOD`, `DIVU`, `MODU`, any load or store) are never removed as dead and never folded when the fold would remove a trap.
- Stack budget per function stays `STACK_LOCALS_MAX` = 12 slots and depth 62 (ADR 0034).
- Use weights: 8 per loop level, up to 4 levels, taken only through `ssa_block_weight` (the PGO hook).
- Cost figures: `PICK`/`PUT`/`XCH` 1 clock to depth 62; `LDL` 4; `STL` 5; `LIT` short 1; `LIT.long` measured in Task 13 and recorded in `compiler/ssa_cost.c`.
- "Matches" means within ±1.5 % or the spread of repeated runs, whichever is larger.
- Run `PATH=/usr/bin:$PATH LC_ALL=C make test` before every commit. Never run `make test-selfhost` (the last task asks the owner). Timing is measured, never asserted in tests.
- Kernel interrupts-off spans stay within 8,295 clocks; never change a timing budget to make a test pass.
- Commit messages end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. A `goto` that makes an irreducible loop: the loop finder must mark it, and LICM must not touch it (test in Task 1, used by Task 11).
2. A loop polling untagged data that an interrupt writes: it must be tagged by the audit before LICM is on (Tasks 2 and 9, kernel suites must not hang).
3. A constant `DIV`/`MOD` by zero, and a dead division: the trap must survive SCCP and DCE (test in Task 10).
4. A variadic or struct-returning function, or a local whose address is taken: its frame bytes stay memory, never SSA variables (test in Task 6).
5. A function whose expression depth passes 62 under the allocator: it falls back to frame slots or the old path, never emits a far `PICK` silently past budget (test in Task 15).

---

## File map

| File | Responsibility |
| --- | --- |
| `compiler/ssa.h` | Public types and entry points of the optimiser |
| `compiler/ssa_cfg.c` | Basic blocks and edges from an instruction range |
| `compiler/ssa_dom.c` | Dominator tree (Cooper–Harvey–Kennedy iterative algorithm) |
| `compiler/ssa_loops.c` | Back edges, natural loops, nesting depth, irreducibility, preheaders |
| `compiler/ssa_lift.c`, `ssa_lift_stack.c` | Stack abstract interpretation into SSA operations and block parameters |
| `compiler/ssa_vars.c` | Frame slots as SSA variables (Braun et al. 2013) |
| `compiler/ssa_memory.c` | Memory-state tokens, bases and clobber rules |
| `compiler/ssa_refuse.c` | Refusal reasons and the `--ssa-report` counts |
| `compiler/ssa_dump.c` | `--ssa-dump` text |
| `compiler/ssa_lower_naive.c` | Step 2 lowering |
| `compiler/ssa_sccp.c`, `ssa_fold.c` | Sparse conditional constant propagation and folding |
| `compiler/ssa_dce.c` | Dead code elimination |
| `compiler/ssa_gvn.c`, `ssa_gvn_table.c` | Global value numbering and store-to-load forwarding |
| `compiler/ssa_licm.c` | Loop-invariant code motion |
| `compiler/ssa_live.c` | Liveness and live ranges |
| `compiler/ssa_cost.c` | The cost model and `ssa_block_weight` |
| `compiler/ssa_alloc.c`, `ssa_lower.c`, `ssa_edges.c`, `ssa_shuffle.c` | Stack allocation, lowering, edge parallel copies, shuffle reduction |
| `compiler/codegen_ssa.c` | The driver called from `gen_function` |
| `tests/compiler/ssa/*_test.c` | Host unit tests, built as `build/compiler-ssa-test` |
| `tests/compiler/run_ssa.sh`, `tests/compiler/ssa_shapes/*` | Dump and shape checks, sourced by `run.sh` |

Split further if a file nears 300 lines.

---

### Task 1: Control-flow graph, dominators and loops

**Files:**
- Create: `compiler/ssa.h`, `compiler/ssa_cfg.c`, `compiler/ssa_dom.c`, `compiler/ssa_loops.c`
- Create: `tests/compiler/ssa/cfg_test.c`; Modify: `Makefile` (`SSA_TEST_SOURCES`, `build/compiler-ssa-test`, target `test-compiler-ssa` added to `test-compiler`'s prerequisites, as `test-compiler-loop-stack` is)

**Interfaces:**
- Produces, in `ssa.h`:
  - `typedef struct SsaBlock { int first; int end; int *preds; int npreds; int *succs; int nsuccs; int idom; int loop_header; int loop_depth; int irreducible; ... } SsaBlock;` (instruction range `[first, end)` of the image; `loop_header` is the innermost header's block index or -1)
  - `typedef struct SsaFunc { Arena arena; Image *im; int begin; int end; SsaBlock *blocks; int nblocks; int *rpo; ... } SsaFunc;`
  - `int ssa_cfg_build(SsaFunc *f, Image *im, int begin, int end);` returns 0 if a `JMPI` has no known switch table (`codegen_switch.c`'s `LIT table; ADD; LOAD; JMPI` shape), else 1. Block 0 is the entry.
  - `void ssa_dom_compute(SsaFunc *f);` `int ssa_dominates(const SsaFunc *f, int a, int b);`
  - `void ssa_loops_find(SsaFunc *f);` (sets `loop_header`, `loop_depth`, `irreducible`)
  - `void ssa_func_free(SsaFunc *f);`

- [ ] **Step 1: Write the failing tests** in `cfg_test.c`, building images with `emit_label`/`emit_imm`/`emit_ref` as `tests/compiler/loop_stack/flow_test.c` does:
  - `straight_line`: 1 block, no loops.
  - `if_else_join`: 4 blocks; join block has 2 preds; `ssa_dominates(f, 0, join)` is 1; `idom(join) == 0`.
  - `while_loop`: header has `loop_depth` 1, body 1, exit 0; `loop_header(body) == header`.
  - `nested_loops`: inner body `loop_depth` 2.
  - `goto_irreducible`: two entries into a cycle; both cycle blocks have `irreducible` 1 and `loop_depth` 0.
  - `switch_table`: the codegen switch shape yields one successor per case target plus default; an unknown `JMPI` makes `ssa_cfg_build` return 0.
- [ ] **Step 2: Run** `make build/compiler-ssa-test && build/compiler-ssa-test`. Expected: build fails (no `ssa.h`).
- [ ] **Step 3: Implement** the three files. Blocks start at labels and after transfers (`JMP`, `JZ`, `RET`, `IRET`, `JMPI`, `HALT`); dominators by Cooper–Harvey–Kennedy over reverse post-order; natural loops from back edges whose head dominates the tail; a retreating edge whose head does not dominate marks its cycle irreducible.
- [ ] **Step 4: Run** `build/compiler-ssa-test`. Expected: all cases PASS.
- [ ] **Step 5: Run** `PATH=/usr/bin:$PATH LC_ALL=C make test`, then commit `cons32cc: control-flow graph, dominators and loops for the SSA optimiser`.

### Task 2: Tag check for joins

**Files:**
- Modify: kernel, `system/libgfx`, `system/libsnd`, `system/lisp`, `compiler/runtime` sources as found; `docs/adr/0035-value-model.md` §7 (append a "Phase 2, joins" list)

**Interfaces:** none produced; consumes `__shared`/`__device` (phase 1).

- [ ] **Step 1: List candidates.** For each untagged global or static written in an interrupt handler (`fn->is_interrupt` functions and what they call), a trap handler, another task, or a device path, find reads in other functions that a join could merge: a read before and after an `if`, or in two branches compared later. Start with ADR 0035's named ones: `scheduling`, `taken`, `windows_ready`, `depth` (`kernel/sched.c`).
- [ ] **Step 2: Tag** each one that must be read fresh with `__shared` (or `__device` for MMIO not using `__builtin_mmio_*`), and leave lock-protected data untagged with the reason recorded.
- [ ] **Step 3: Record** every object, tagged or deliberately left, with one line of reason in ADR 0035 §7 under "Phase 2, joins".
- [ ] **Step 4: Run** `PATH=/usr/bin:$PATH LC_ALL=C make test`. Expected: PASS, and phase 1 benches unchanged within noise (tags on read-once data cost nothing). Commit `kernel, system: tags for data read across joins`.

### Task 3: Phase 1 reuse across joins, with a depth charge

**Files:**
- Modify: `compiler/value_state.c`, `compiler/value_plan.c`, `compiler/value_guides.c`, `compiler/codegen_value_reuse.c`; Test: `tests/compiler/load_reuse/shapes.c`, `tests/compiler/load_reuse/joins.c` (new), `tests/compiler/programs/load_reuse.c`

**Interfaces:**
- Consumes: Task 1's `ssa_cfg_build`, `ssa_dom_compute`, `ssa_loops_find` on the function's range.
- Produces: a state at each block entry equal to the intersection of its predecessors' exit states (back-edge predecessors count as "nothing known" in this task); `value_guides` charges a hold when the function's static depth plus `VALUE_ENTRY_DEPTH` passes 64, where `VALUE_ENTRY_DEPTH` is a constant in `value_guides.h` set from Task 4's measurement (start at 0).

- [ ] **Step 1: Write the failing shapes** in `load_reuse/joins.c` with `// loads:` lines (default, `--no-load-reuse`): `diamond_both_load` (a global loaded in both arms and after the join: 2 with reuse, 3 without), `diamond_one_arm_store` (stored in one arm: the load after the join stays), `join_after_call_in_arm` (a call in one arm kills it), and the existing `after_join` line updated to its new count.
- [ ] **Step 2: Run** `sh tests/compiler/run.sh build/cons32cc build/cons32-monitor build/cons32-native build/elflink`. Expected: the new lines FAIL.
- [ ] **Step 3: Implement** the meet and the depth charge.
- [ ] **Step 4: Run** the same command and `make test`. Expected: PASS; runtime results in `programs/load_reuse.c` match host cc.
- [ ] **Step 5: Commit** `cons32cc: value reuse meets at joins and charges for depth`.

### Task 4: Step 1 measurement and the two regressions

**Files:**
- Modify: `docs/research/perf-log.md`, `compiler/value_guides.h` (`VALUE_ENTRY_DEPTH`), and whatever the cause turns out to be

- [ ] **Step 1: Profile** `cons32_puts` of 40 characters and the one-page hold save, reuse off against on, with the native opcode profile (`--profile`, `simulator/monitor/profile.odin`) and a PC-sampled profile, and find where the extra clocks go (held values, spills past 64, or fetch layout of a loop head).
- [ ] **Step 2: Set** `VALUE_ENTRY_DEPTH` to the typical entry depth measured with `make bench-stacks` and the REPL profile; record the figure and how it was taken in a comment.
- [ ] **Step 3: Fix** the cause where it belongs, or record it as layout noise with the evidence.
- [ ] **Step 4: Measure** the full set (spec "Measurement at each step") against `--no-load-reuse` and main 12ad1c2; write a perf log entry "cons32cc phase 2, step 1".
- [ ] **Step 5: Run** `make test`; commit `cons32cc: step 1 measurement; <cause> of the puts regression`.

### Task 5: SSA form and lifting of stack code

**Files:**
- Create: `compiler/ssa_lift.c`, `compiler/ssa_lift_stack.c`, `compiler/ssa_dump.c`; Modify: `compiler/ssa.h`, `compiler/options.c`, `compiler/options.h`, `compiler/main.c`
- Test: `tests/compiler/ssa/lift_test.c`, `tests/compiler/run_ssa.sh`, `tests/compiler/ssa_shapes/lift.c`; Modify: `tests/compiler/run.sh` (source `run_ssa.sh`)

**Interfaces:**
- Produces, in `ssa.h`:
  - `typedef struct SsaOp { int code; int nargs; int *args; uint32_t imm; OperandKind kind; int ref; uint8_t access; int mem_in; int mem_out; int block; int id; } SsaOp;` (`code` is an `Op`, or `SSA_PARAM` for a block parameter, `SSA_UNDEF`); values are op ids.
  - `SsaBlock` gains `int *params; int nparams; int *ops; int nops; int *exit_stack; int exit_depth;` (exit stack: value ids of the stack words live out, bottom first).
  - `typedef enum SsaRefusal { SSA_OK, SSA_REFUSE_FIXED, SSA_REFUSE_CONTEXT, SSA_REFUSE_JMPI, SSA_REFUSE_EFFECT, SSA_REFUSE_INTERRUPT, SSA_REFUSE_VARIADIC, SSA_REFUSE_DEPTH, SSA_REFUSE_COUNT } SsaRefusal;`
  - `SsaRefusal ssa_lift(SsaFunc *f);` (after Task 1's functions)
  - `void ssa_dump(const SsaFunc *f, const char *name, Buffer *out);`
  - Options: `--ssa` (use the SSA path; off by default until Task 17) and `--ssa-dump` (print each lifted function's SSA to stderr).
- Dump format, one line each: `function NAME`, `block B<n> preds B<a>,B<b> succs ... idom B<d> depth <k> params v<i>,...`, `  v<n> = <MNEMONIC>[.tracked|.fresh|.device] <operands> [m<in> -> m<out>]`, `  exit v<i>,...`.

- [ ] **Step 1: Write the failing tests.** `lift_test.c`: `LIT 2; LIT 3; ADD` lifts to three ops with `ADD` args the two `LIT`s; a diamond whose arms push different values gives the join one parameter fed by both; `CALL` with recorded `pop` 2 `push` 1 consumes two values and defines one; `PICK 1`/`PUT 1`/`XCH 1`/`DUP`/`OVER`/`SWAP`/`ROT`/`DROP` produce no ops, only stack permutation. `ssa_shapes/lift.c` with `// ssa-has: FUNC TEXT` lines checked by `run_ssa.sh` against `--ssa-dump` output (e.g. `// ssa-has: add2 = ADD v`).
- [ ] **Step 2: Run** `build/compiler-ssa-test` and `run.sh`. Expected: FAIL.
- [ ] **Step 3: Implement** lifting in reverse post-order, using each instruction's stack effect (`effect`/`pop`/`push` on `Insn`, as `stack_locals_flow.c` reads them) and the join depth agreement already proven by that flow; a mismatch refuses with `SSA_REFUSE_EFFECT`. `fn->is_interrupt` refuses `SSA_REFUSE_INTERRUPT`; `fixed` refuses `SSA_REFUSE_FIXED`; `RDCTX`/`WRCTX`/`SPILL`/`SETTVEC`/`SETIVEC`/`IRET`/`EI`/`DI` refuse `SSA_REFUSE_CONTEXT`.
- [ ] **Step 4: Run** both. Expected: PASS. **Step 5:** `make test`; commit `cons32cc: lift stack code into SSA, with --ssa-dump`.

### Task 6: Frame slots as SSA variables, memory states, refusal report

**Files:**
- Create: `compiler/ssa_vars.c`, `compiler/ssa_memory.c`, `compiler/ssa_refuse.c`; Modify: `compiler/ssa_lift.c`, `compiler/options.c` (`--ssa-report`)
- Test: `tests/compiler/ssa/vars_test.c`, `tests/compiler/ssa_shapes/vars.c`, `tests/compiler/ssa_shapes/memory.c`

**Interfaces:**
- Produces: an SSA variable for each frame offset reached only by whole-word `LDL`/`STL` of that exact offset and never by `LEAL`; `LDL` becomes a use and `STL` a definition, with phis as block parameters placed by Braun et al. (incomplete-block sealing in RPO, trivial-phi removal). Memory: one `m` token chain; each load/store records a base (`SSA_BASE_SYMBOL` with ref and byte range, `SSA_BASE_FRAME` with offset range, `SSA_BASE_POINTER`); `int ssa_memory_clobbers(const SsaOp *store_or_call, const SsaOp *load);` returns 1 when the effect may change the load's bytes. `--ssa-report` prints `ssa: <name> refused <reason>` per refused function and a final `ssa: lifted N refused M (<reason> K ...)` line to stderr.

- [ ] **Step 1: Write the failing tests.** `vars_test.c`: a local assigned in both arms of an `if` and read after gets a join parameter; a loop counter gets a header parameter fed by entry and back edge; an `LEAL`-taken local stays `LDL`/`STL` ops. `ssa_shapes/vars.c`: `// ssa-not: FUNC LDL` for a plain counter loop; `// ssa-has: FUNC LDL` for `addr_taken` (passes `&x`), `vararg_sum` (variadic: refused, `// ssa-refused: vararg_sum variadic`) and `ret_record` (struct return: the return slot stays memory). `memory.c`: a store to global `a` does not clobber a load of global `b` (`ssa_memory_clobbers` 0); a pointer store clobbers both; a call clobbers everything; a `.fresh` load keeps its own token step.
- [ ] **Step 2: Run** the tests. Expected: FAIL. **Step 3: Implement.** **Step 4: Run.** Expected: PASS.
- [ ] **Step 5:** `make test`; commit `cons32cc: frame slots as SSA variables, memory states and the refusal report`.

### Task 7: Naive lowering and the round trip

**Files:**
- Create: `compiler/ssa_lower_naive.c`, `compiler/codegen_ssa.c`; Modify: `compiler/codegen.c` (`gen_function`), `compiler/gen.h`, `compiler/ssa.h`, `Makefile`
- Test: `tests/compiler/run.sh` (repeat every program with `--ssa`, as it repeats them as ELF objects)

**Interfaces:**
- Produces: `int ssa_lower_naive(SsaFunc *f, Image *im);` writes the function's new instructions in place of `[begin, end)` the way `gen_stack_locals` replaces its range; `int gen_ssa_function(Gen *g, int enter, int marker);` returns 1 when the SSA path handled the function, else 0 and `gen_function` continues with `gen_stack_locals` as today. Makefile variable `CONS32CC_SSA ?= 0` adds `-DCONS32CC_SSA_DEFAULT=$(CONS32CC_SSA)` to the `build/cons32cc` compile, so `make test CONS32CC_SSA=1` (from a clean `build/`) builds every guest program through the SSA path.
- Naive lowering: ops in block order; a value with one use, consumed next in stack order, stays a temporary; any other value is stored to a fresh frame slot and reloaded at each use; block parameters are stored by each predecessor before its transfer. The old stack-locals pass then runs on the result.

- [ ] **Step 1: Add** the `--ssa` repeat of `programs/` to `run.sh`: results and balanced stacks must match, and the `-S` output must still reassemble byte for byte with `cons32-native`.
- [ ] **Step 2: Run** `run.sh`. Expected: FAIL (`--ssa` does nothing yet, or wrong code).
- [ ] **Step 3: Implement** both files and the hook.
- [ ] **Step 4: Run** `run.sh`, then `rm -rf build && PATH=/usr/bin:$PATH LC_ALL=C make test CONS32CC_SSA=1`. Expected: PASS, with `--ssa-report` showing which kernel functions were refused and why.
- [ ] **Step 5:** `rm -rf build && make test`; commit `cons32cc: SSA round trip with naive lowering (--ssa)`.

### Task 8: Step 2 measurement

**Files:** Modify: `docs/research/perf-log.md`

- [ ] **Step 1: Measure** the spec's full set, `CONS32CC_SSA=1` builds against `0`, plus `--ssa-report` coverage for kernel.o, LISP.o, DUEL and ROBOLISP, host compile time and peak arena bytes per function (add a counter behind `--ssa-report`).
- [ ] **Step 2: Write** the perf log entry "cons32cc phase 2, step 2". Slower is expected; the bar is correctness.
- [ ] **Step 3:** `make test`; commit `docs: step 2 measurement of the SSA round trip`.

### Task 9: Tag check for loops

**Files:** Modify: sources as found; `docs/adr/0035-value-model.md` §7 ("Phase 2, loops")

- [ ] **Step 1: List** every loop in the kernel, LIBGFX, LIBSND, the Lisp runtime and libc whose body has no call and reads an untagged object some other context writes (wait, poll and spin loops, handler flags, ring indexes, tick counts).
- [ ] **Step 2: Tag** those `__shared`/`__device`, or record why the loop is safe (a call or lock inside it, which clobbers memory).
- [ ] **Step 3: Record** them in ADR 0035 §7 "Phase 2, loops".
- [ ] **Step 4:** `make test`; commit `kernel, system: tags for data polled in loops`.

### Task 10: SCCP and DCE

**Files:** Create: `compiler/ssa_sccp.c`, `compiler/ssa_fold.c`, `compiler/ssa_dce.c`; Modify: `compiler/codegen_ssa.c`; Test: `tests/compiler/ssa/sccp_test.c`, `tests/compiler/ssa_shapes/sccp.c`, `tests/compiler/programs/ssa_opt.c` (new, run-time results vs host cc)

**Interfaces:** `int ssa_sccp(SsaFunc *f);` `int ssa_dce(SsaFunc *f);` each returns the number of changes; SCCP replaces constant values with `LIT` ops and turns a `JZ` on a constant into a jump, deleting unreachable blocks; folding is in `ssa_fold.c` (`int ssa_fold(int code, uint32_t a, uint32_t b, uint32_t *out);` returns 0 for division or modulo by zero and for any op it does not fold).

- [ ] **Step 1: Failing tests:** constant through a join folds (`x = c ? 4 : 4; return x * 2` lowers with `LIT 8`); a branch on a constant drops the dead arm; `div_by_zero_const` (`return 7 / z` with `z` a constant 0) still traps (`// trap: <divide-by-zero reason from spec/isa/native-v6.md>`); `dead_division` (result unused) still traps; an unused pure `ADD` disappears (`// asm-not:`); an unused `.fresh` load stays.
- [ ] **Step 2: Run.** FAIL. **Step 3: Implement.** **Step 4: Run** `run.sh` and `make test CONS32CC_SSA=1` from a clean build. PASS.
- [ ] **Step 5:** `make test`; commit `cons32cc: SCCP and DCE on SSA`.

### Task 11: GVN and store-to-load forwarding

**Files:** Create: `compiler/ssa_gvn.c`, `compiler/ssa_gvn_table.c`; Test: `tests/compiler/ssa/gvn_test.c`, `tests/compiler/ssa_shapes/gvn.c`, additions to `programs/ssa_opt.c`

**Interfaces:** `int ssa_gvn(SsaFunc *f);` dominator-tree walk with a scoped hash table keyed by (code, args, imm, ref, access, mem_in for loads). Two `.tracked` loads with equal address values and equal memory state are one value. A `.tracked` store with a symbol or frame base followed, on a dominated path with no clobber per `ssa_memory_clobbers`, by a load of the same base and range forwards the stored value.

- [ ] **Step 1: Failing tests:** `queue_first`'s shape (`if (a[i]) return a[i];`) has one load; `diamond_load_after_join` has one load in total when both arms leave memory unclobbered; `store_then_load` forwards; `fresh_twice` keeps two loads; `device_twice` keeps two loads in order; `call_between` keeps two loads; `pointer_store_between` keeps two loads.
- [ ] **Step 2: Run.** FAIL. **Step 3: Implement.** **Step 4: Run** `run.sh`, `make test CONS32CC_SSA=1`. PASS.
- [ ] **Step 5:** `make test`; commit `cons32cc: global value numbering and store forwarding`.

### Task 12: LICM

**Files:** Create: `compiler/ssa_licm.c`; Modify: `compiler/ssa_loops.c` (`int ssa_loop_preheader(SsaFunc *f, int header);` creates one when the header has more than one outside predecessor, returns its block); Test: `tests/compiler/ssa/licm_test.c`, `tests/compiler/ssa_shapes/licm.c`, additions to `programs/ssa_opt.c`

**Interfaces:** `int ssa_licm(SsaFunc *f);` hoists pure ops with invariant operands and `.tracked` loads whose memory state is not clobbered by any op in the loop, to the preheader, innermost loops first. Skips loops marked `irreducible`. Never moves trapping ops out of a loop that may run zero times, unless the loop is guarded by a test the hoisted copy can share.

- [ ] **Step 1: Failing tests:** `invariant_global_in_loop` (a tracked global read each iteration, no store or call in the loop: one load, in the preheader); `fresh_poll_loop` (a `__shared` flag: the load stays in the loop); `store_in_loop` (a store to the same global: stays); `call_in_loop`: stays; `irreducible_goto`: nothing moves; `zero_trip_division`: an invariant `DIV` in a loop that may not run stays inside.
- [ ] **Step 2: Run.** FAIL. **Step 3: Implement.** **Step 4: Run** `run.sh`, `make test CONS32CC_SSA=1` (kernel suites must not hang). PASS.
- [ ] **Step 5:** `make test`; commit `cons32cc: loop-invariant code motion`.

### Task 13: Step 3 measurement

**Files:** Modify: `docs/research/perf-log.md`, `compiler/ssa_cost.c` (create with the measured `LIT.long` cost constant)

- [ ] **Step 1: Measure** the full set (passes on, naive lowering) against `CONS32CC_SSA=0`, including how many loads each pass removed statically (`--ssa-report` counts per pass).
- [ ] **Step 2: Measure** `LIT.long` clocks with the existing xch/stack bench method and record it in `ssa_cost.c`.
- [ ] **Step 3:** perf log entry "cons32cc phase 2, step 3"; `make test`; commit `docs: step 3 measurement of the SSA passes`.

### Task 14: Liveness and the cost model

**Files:** Create: `compiler/ssa_live.c`; Modify: `compiler/ssa_cost.c`, `compiler/ssa.h`; Test: `tests/compiler/ssa/live_test.c`, `tests/compiler/ssa/cost_test.c`

**Interfaces:**
- `void ssa_live_compute(SsaFunc *f);` live-in/live-out sets per block and a live range per value.
- `uint32_t ssa_block_weight(const SsaFunc *f, int block);` returns 8 to the power of `min(loop_depth, 4)`; the only source of weights (the PGO hook; a comment says a future `--profile-use` replaces its body).
- `typedef enum SsaHome { SSA_HOME_TEMP, SSA_HOME_SLOT, SSA_HOME_REMAKE, SSA_HOME_FRAME } SsaHome;`
- `SsaHome ssa_cost_choose(const SsaFunc *f, int value, int depth_here);` uses weighted uses, the costs in Global Constraints, `VALUE_ENTRY_DEPTH` for the spill charge past 64, and returns `SSA_HOME_REMAKE` for constants and constant addresses.

- [ ] **Step 1: Failing tests:** liveness of a diamond and a loop; `ssa_block_weight` is 1, 8, 64, 512, 4096, 4096 for depths 0–5; a constant chooses REMAKE; a load used three times in a loop chooses SLOT; a value used once next in order chooses TEMP; a value held where depth would pass 64 with high entry depth chooses FRAME.
- [ ] **Step 2: Run.** FAIL. **Step 3: Implement.** **Step 4: Run.** PASS. **Step 5:** `make test`; commit `cons32cc: liveness and the SSA cost model`.

### Task 15: Stack allocation and lowering

**Files:** Create: `compiler/ssa_alloc.c`, `compiler/ssa_lower.c`, `compiler/ssa_edges.c`; Modify: `compiler/codegen_ssa.c`; Test: `tests/compiler/ssa/alloc_test.c`, `tests/compiler/ssa_shapes/alloc.c`, `programs/ssa_opt.c`

**Interfaces:** `int ssa_alloc(SsaFunc *f);` assigns each SLOT value a slot index below the block's temporaries, sharing slots between values whose live ranges do not overlap, at most `STACK_LOCALS_MAX` slots, every access at depth ≤ 62; values that don't fit become FRAME. `int ssa_lower(SsaFunc *f, Image *im);` replaces the naive lowering in `gen_ssa_function` (the naive one stays reachable as `--ssa-naive` for tests): `PICK`/`DUP`/`OVER` for slot reads, `PUT` for writes, `LDL`/`STL` for FRAME, re-emitted `LIT` for REMAKE; `ENTER`/`LEAVE` only when a FRAME home exists. `ssa_edges.c` reconciles block parameters at each edge as a parallel copy with `PUT`/`XCH`, breaking cycles with one extra `PICK`.

- [ ] **Step 1: Failing tests:** two non-overlapping values share one slot; 13 simultaneously live values give one FRAME home; `deep_expression` with 70 live words falls back to FRAME/`LDL` and never emits a far `PICK` (`// asm-not: PICK.long`); a swap of two loop-carried values at the back edge is one `XCH`; all `programs/` still match under `--ssa`.
- [ ] **Step 2: Run.** FAIL. **Step 3: Implement.** **Step 4: Run** `run.sh`, `make test CONS32CC_SSA=1`. PASS. **Step 5:** `make test`; commit `cons32cc: SSA stack allocation and lowering`.

### Task 16: Shuffle reduction

**Files:** Create: `compiler/ssa_shuffle.c`; Test: `tests/compiler/ssa_shapes/shuffle.c`

**Interfaces:** `int ssa_shuffle(SsaFunc *f, Image *im, int begin, int end);` after lowering: for commutative ops (`ADD`, `MUL`, `AND`, `OR`, `XOR`, `EQ`) chooses operand order that removes a `SWAP`/`XCH 1`; folds `PICK n; PUT n+1` and adjacent `PICK`/`DROP` pairs; for non-commutative compares uses the reversed compare (`LT`↔`GT`) instead of a swap.

- [ ] **Step 1: Failing tests** with `// asm-seq-not:` for `SWAP | ADD`, `XCH 1 | MUL`, and `SWAP | LT` in three small functions.
- [ ] **Step 2: Run.** FAIL. **Step 3: Implement.** **Step 4: Run.** PASS. **Step 5:** `make test`; commit `cons32cc: shuffle reduction after SSA lowering`.

### Task 17: Default, records and final measurement

**Files:** Modify: `compiler/options.c` (SSA on by default, `--no-ssa` selects the old path; `--ssa` kept as an accepted no-op), `Makefile` (`CONS32CC_SSA` default 1), `docs/adr/0036-ssa-optimiser.md` (new), `spec/abi/c-calling-v1.md`, `docs/compiler-optimisations.md`, `docs/research/perf-log.md`

- [ ] **Step 1: Measure** the full set: SSA path against `--no-ssa`, and against main 12ad1c2, each bench on its own, repeated when noisy. Apply the spec's end-state rule: default on only if it gains overall and every bench slower than noise has an understood reason; otherwise keep it opt-in and say why.
- [ ] **Step 2: Write** ADR 0036 (design, rulings, refusal coverage, tags added in Tasks 2 and 9, measurements, phase 3 candidates: inliner, type-based aliasing, PGO through `ssa_block_weight`), update `c-calling-v1.md` where stack use changes, move the SSA rows in `docs/compiler-optimisations.md` from In progress to On by default or Behind a flag, and add "loop-head alignment" if the measurements support it.
- [ ] **Step 3: Run** `rm -rf build && PATH=/usr/bin:$PATH LC_ALL=C make -k test-all` and record its exit status captured directly, not through a pipe.
- [ ] **Step 4:** commit `cons32cc: SSA optimiser on by default; ADR 0036`. Report to the owner and ask whether to run `make test-selfhost`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
