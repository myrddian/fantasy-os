<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0035 · The value model in cons32cc: storage classes, source tags and reuse

**Status:** Accepted. Phase 1 is implemented on branch `codegen-reload-cse`; phase 2 is open
(§9). It amends the [C calling convention](../../spec/abi/c-calling-v1.md#value-reuse), the
[C builtins](../../spec/lang/c-builtins-v1.md#source-tags) and
[HolyC32](../../spec/lang/holyc32-v1.md#source-tags), and builds on
[ADR 0034](0034-stack-resident-locals.md). Items marked *ruling* were decided by the writer and
are open to the owner's correction.

## Context

The [codegen study](../research/codegen-study-2026-11-30.md) counted, on main, 531 repeated
global addressings and 110 identical loads recomputed with no store or call between them in
`kernel.o`, and 715 and 69 in ROBOLISP. The compiler treated every value alike and loaded or
formed it again at each mention.

The owner's direction ([the optimisation list](../compiler-optimisations.md#rule-track-values-by-default-mark-the-exceptions)):
the compiler tracks what it has loaded and computed and reuses it, for every object that is not
marked, as C allows. The source says what kind of data each object is through tags. An object
that an interrupt, another task or a device changes behind the code's back is the exception,
and code must not rely on re-reads of objects that are not marked. The compiler needs a model of
what is where, when, and how to use it, rather than pattern matching:

- storage classes, each with rules for where it may live, what invalidates a copy and what it
  costs to hold or re-make;
- a value-state table per function;
- one policy that decides, for each use, whether to take a held copy, re-make the value or
  reload it.

## Decision

### 1. Storage classes

`compiler/value_classes.c` puts every value the code generator makes into one class.

| Class | What it is | Where a copy may live | What kills a held copy | Hold or re-make |
| --- | --- | --- | --- | --- |
| Constant | an immediate, `LIT n` | nowhere: it is the instruction | nothing | always re-pushed (owner's rule) |
| Constant address | `LIT sym+k`, `LEAL k`, either plus a constant | a temporary on the stack | nothing: never stale | held when its uses pay (3 clocks for `LIT.long`, 2 for `LEAL`) |
| Stack-slot local | a word local whose address is never formed | its own slot ([ADR 0034](0034-stack-resident-locals.md)) | its own `STL`, which makes a new version | never held twice: its `PICK` is already 1 clock |
| Computed | an operation on other values | a temporary | any of its operands dying | held when its uses pay |
| Frame | the memory of a local whose address is formed, or a record | a temporary | a store to the frame that may overlap it, a store through an unknown pointer, a call, a fresh access | held when its uses pay |
| Global | the memory of an untagged global or static | a temporary | a store to the same symbol that may overlap it, a store through an unknown pointer, a call, a fresh access | held when its uses pay |
| Pointer | memory reached through any other address | a temporary | any store, a call, a fresh access | held when its uses pay |
| Fresh | a `volatile` or `__shared` object | nowhere | — | read at every use |
| Device | a `__device` object | nowhere | — | read at every use, never merged, dropped or reordered |

An address is classified by how it was formed: a symbol plus an offset, a frame offset, either
of those plus or minus an integer, or anything else. The offset is exact when every addend is a
constant. A load reads a width of 1, 2 or 4 bytes at that address, and a store writes one, so
two accesses to one object overlap only when their byte ranges do. A store to `pr.b` leaves
`pr.a` valid, and a store to `table[i]` kills every load of `table` but no other global.

*Ruling:* an address formed from a symbol stays inside that symbol's object, and one formed from
a frame offset stays in the frame, as C 6.5.6 requires of pointer arithmetic. Code that indexes
from one object into the next, which C leaves undefined, can see a stale value. Integer
addresses, pointers loaded from memory and anything the classifier cannot follow are the
pointer class, which every store kills, and a store through one kills everything.

Calls and `CALLI`, every native operation with an effect the model does not follow (the block
operations, `EI`, `DI`, `WAITIRQ`, context reads and writes, `SETIVEC`, `SPILL`), and every load
or store the code generator did not mark as an object access, such as those of an `asm` block,
kill every memory value. Constants, addresses and stack-slot locals survive them, since nothing
else can reach a local whose address is never formed.

*Ruling:* a fresh or device access is a barrier too: what the code read before a `volatile`,
`__shared` or `__device` access it reads again after it. So a flag that says data is ready
orders the reads of that data, as it does on main.

### 2. Source tags

Two declaration qualifiers, accepted in C and in HolyC32, say what kind of data an object is:

- **`__shared`**: data that an interrupt handler or another task writes. It is read fresh at
  every use and never held. It compiles exactly as `volatile` does but says why.
- **`__device`**: a hardware register. It is read fresh, and its accesses are never merged,
  dropped or reordered relative to each other.
- **`volatile`** stays and behaves as `__shared` does.
- **Untagged** objects get full tracking and reuse.

They are kinds of volatile. The type keeps which kinds were written (`QUAL_*` in
`compiler/type.h`) and every rule for `volatile` applies to each:

- **Combinations.** Any of them may be written together. Each adds its kind, and an object
  with `__device` among them is a device object. `__shared volatile int x` is `__shared`.
- **Pointer targets.** As with `volatile`, the qualifier before the `*` tags the target and
  the one after it tags the pointer: `__shared int *p` reads `*p` fresh, `int *__shared p`
  reads `p` fresh. A pointer to tagged data converts to a pointer to any kind of volatile, and
  never to an untagged one: "assignment discards '__shared' qualifier" names the dropped kind,
  `__device` first, then `__shared`, then `volatile`.
- **Members and records.** A tagged member is read fresh wherever it is reached, and a member
  of a tagged record takes the record's tags, as `volatile` does (C 6.5.2.3).
- **Arrays.** Tagging an array tags its elements (C 6.7.3p8).
- **Compatibility.** Two types are compatible when both or neither are volatile of some kind.
  A redeclaration may say a different kind, and the composite type has both
  (`extern volatile int t;` then `__shared int t;`). An untagged and a tagged declaration of
  one object conflict, as `int` and `volatile int` do.
- **HolyC32 device declarations** (`device U32 MODE @ ADDR;`) are `__device` objects.
- **Other compilers.** `cons32.h` defines both tags as `volatile` when `__CONS32__` is not
  defined, for host builds of shared headers.

*Ruling:* `__shared` and `__device` are reserved identifiers in both dialects, beside
`__interrupt`. They need no HolyC32 spelling of their own.

### 3. The value-state table

`compiler/value_state.c` keeps, for the function being compiled, one entry per value: the
operation and operands that compute it, its class, what an address points into and at which
offset, the width a load read, and whether it is still valid. Two computations are the same
value when the same operation applies to the same operands. A local's value names its version,
which each of its stores replaces. A memory value is valid until a kill rule (§1) ends it; its
entry stays, but a lookup passes it by, so the next load is a new value with a new first copy.

The table also models the data stack, as the flow pass of ADR 0034 does, and reuses its proof:
the scan runs on a function whose depths are known at every instruction. A value lives in
memory only until the policy gives it a temporary, a word local that the stack-locals pass
keeps at a known depth. So "where it lives" is that depth or memory.

Phase 1 covered straight-line regions and knew nothing at a label. Joins now meet
(`compiler/value_blocks.c`, `value_meet.c`), over the control-flow graph of
[the SSA design](../superpowers/specs/2026-11-30-compiler-ssa-design.md) (`compiler/ssa.h`):

- A block that only continues a conditional branch (no label) goes on with its state, stack
  included. Any other block starts from the **meet** of its predecessors' exit states: a value is
  available when every path in has it, with no store, call or fresh access since, and a local
  keeps its version only when every path agrees; a local set on one path is a new version, as a
  phi would be.
- Nothing is known at the entry, at a loop head or any block with a jump back into it (a
  predecessor that is not earlier in the code), on an irreducible cycle, in unreachable code, and
  everywhere in a function whose graph has a `JMPI` that is not a known switch table.
- A held value lives in a temporary, a slot, not at a stack position, so every path into a join
  writes the same slot and it is at one depth on all of them. When each path computes the value
  itself (both arms of an `if` load `g`) there are several first copies, one per path, which the
  join makes one *group*: each stores into the group's temporary and the uses after the join read
  it. Every path runs forward through the code, so a temporary's span from its first first copy
  to the last of its uses and its first copies (each one writes the temporary) holds it on every
  path, and temporaries are still shared by span.
- A value a kill ended on any path is never taken up again (`dead`), but one that only lacks a
  first copy on this path may be: two arms that each load `g` compute the same value.

### 4. The guides

`compiler/value_guides.c` is the one policy. For each value it answers:

- **May it be held at all?** Constants, stack-slot locals, fresh and device reads may not.
- **What does a use save** by taking the held copy? The clocks of the instructions it replaces,
  from the codegen study's table, less the 1 clock of the `PICK`. A local's `LDL` in them counts
  1 clock, since the pass makes it a `PICK`.
- **What does holding cost?** `DUP` and `PUT` at the first copy, the temporary's opening `LIT 0`
  and closing `DROP`, and 2 clocks for each local that the stack-locals pass would otherwise open
  for free with its first store: a first copy in the function's opening statements ends that
  opening (ADR 0034 §4), so each later local costs a `LIT 0` and a `PUT`.
- **How likely is a use?** Each count is weighted by its loop depth, as the stack-locals pass
  weighs a local's uses, and a use that a forward branch after the first copy may skip counts
  half for each such branch (a forward branch past the use, or one that skips an early return, a
  `break` or a `goto` out; one whose join the code has reached before the use does not skip
  it). A group's first copies each run on one path, so it costs what the dearest costs. *Ruling:* there is no profile, and a use in the fall-through of an `if`
  runs on only some of the paths that pay for the copy. Without the halving the Lisp REPL form
  took 4 % more clocks than main; counting only uses before the first branch lost on every bench.

**The depth charge.** A temporary lives in a slot below the expression temporaries, so it deepens
the function by one word for good. When the function's static depth, its locals on the stack and
the temporaries already held plus this one, plus `VALUE_ENTRY_DEPTH` (the words its callers have
in use, set from measurement) pass the 64-entry buffer, the new temporary also costs a spill and
a refill for each word past it (`guide_depth_charge`), and is held only when the group's benefit
is larger. Sharing a temporary adds no depth and is not charged.

A use that is not taken from a held copy re-makes the value (an address or an operation) or
reloads it (memory). `compiler/value_plan.c` then gives the values worth more than they cost a
temporary each, the largest first, sharing one between values whose spans do not overlap.

The budget is the stack-locals pass's: at most 12 slots per function (`STACK_LOCALS_MAX`), each
within depth 62, where `PICK`, `PUT` and `XCH` cost 1 clock ([native v6](../../spec/isa/native-v6.md)).
When the pass would leave a temporary in the frame, or push one of the function's own locals out
to make room, either of which costs more than it saves, the function's code is put back and the
plan made again with fewer temporaries, down to none (`compiler/codegen_value_reuse.c`). The
policy is kept apart from the model so that the inliner and shuffle reduction of phase 2 can ask
it the same questions.

### 5. Where it runs and the off switch

The model runs inside the stack-locals pass, after the flow proof and before the slots are
chosen, on every function that pass rewrites. It needs stack locals, so `--no-stack-locals`
turns it off too, and interrupt handlers, variadic functions and the other functions that pass
leaves in their frames (ADR 0034 §5) get no reuse. `--no-load-reuse` turns it off alone, for A/B
measurements. Generated code follows the calling convention unchanged, so objects compiled either
way link together.

### 6. The interrupt-handler warning: not built

The optional warning for an untagged global written in an interrupt handler and read outside it
is not built. *Ruling:* it is not cheap. The compiler has no warning channel, only errors and
notes, so it would need one. The kernel's handler writes almost nothing itself: `sched_interrupt`
calls `tick`, `queue_wake`, `input_interrupt` and the other routines, in other files that the
kernel compiles one at a time, so a check of the handler's own body would find almost nothing,
and a useful one needs the whole program's call graph. The audit (§7) does the work instead.

### 7. The audit

Reuse by default is safe only where everything that interrupts, other tasks or devices write is
tagged. The kernel, LIBGFX, LIBSND, the Lisp runtime and the C library were read for such
objects. The rules applied:

- **T1.** A file-scope scalar or pointer that `sched_interrupt`'s call tree, a task switch or the
  host writes is `__shared`.
- **T2.** One that another task polls or reads without the lock is `__shared`.
- **T3.** Records reached through pointers and touched only under `kernel_lock` are not tagged.
  The lock's `DI` and every call are barriers (§1), so no value crosses into or out of a locked
  section, and the interrupt handler cannot run inside one.
- **D1.** A device register is `__device`. A device memory window, which both the CPU and the
  devices write (frame buffers, text and font RAM, tile RAM and maps, palettes, sprite RAM, glyph
  RAM, the Copper banks, the Blitter's scratch and the disk buffer), stays `volatile`.

Tagged `__shared`:

| Object | File | Why |
| --- | --- | --- |
| `sched_running` | `kernel/sched.c`, `kernel/kernel.h` | a switch from the handler changes the running task (owner's list) |
| `ticks` | `kernel/sched.c` | the tick counter; `TimeMs` reads it with interrupts on |
| `slice_left` | `kernel/sched.c` | each tick counts it down |
| `in_interrupt` | `kernel/sched.c` | the handler sets and clears it |
| `windowed` | `kernel/sched.c` | was `volatile`; a window's flag |
| `switch_owed` | `kernel/sched.c` | a switch the handler asks for in a window |
| `ready_head`, `ready_tail`, `sleepers` | `kernel/queue.c` | the tick wakes sleepers onto the ready queues (owner's list); the walk's link pointers too |
| `alarms` | `kernel/timing/alarms.c` | Timer 1's handler takes alarms off |
| `frames`, `frame_tail`, `blits`, `blit_tail`, `sound_waiter`, `sound_mask` | `kernel/timing/events.c` | the frame, Blitter and sound handlers take waiters off (`TaskLink`) |
| `span_chain`, `span_start`, `span_end` | `kernel/irq_span.c`, `.h` | the handler's span bookkeeping; `span_chain` was `volatile` |
| `input_paused` | `kernel/input_drain.c`, `kernel/kernel.h` | the input handler masks and unmasks the FIFO; read with interrupts on |
| `moved_count` | `kernel/input_drain.c` | was `volatile`; the handler counts the events it moves |
| `reading` | `kernel/input_queue.c` | the input handler clears a reader's flag as it wakes it |
| `vcon_repaint_row`, `vcon_view_top` | `kernel/vcon_screen.c`, `kernel/vcon.h` | a tick's repaint step and console show; `vcon_settle` polls the row without the lock |
| `shown`, `view_bottom`, `unshown_id` | `kernel/vcon_screen.c` | a tick's console show |
| `vcon_seq_row` | `kernel/vcon_seq.c`, `kernel/vcon.h` | cleared as the sequencer's row completes |
| `pending`, `pending_owner`, `show_id`, `show_bottom`, `show_owner` | `kernel/console_switch.c` | a console key's steps, which the tick takes |
| `record` | `kernel/con_record.c` | the host writes its request into the console record; the tick serves it |
| `lessee` | `kernel/scene_lease.c` | read without the lock by `SceneLessee` |
| `Workspace.state` | `kernel/workspace.h` | was `volatile`; the host writes it |
| `GraphicsHold.abandoned` | `kernel/graphics_lend.h` | was `volatile`; the copier reads it between steps without the lock |

Tagged `__device`: every register macro in `compiler/runtime/include/cons32.h` and
`cons32_copper_blitter.h` (input FIFO, timers, disk, mailbox, text mode and cursor, interrupt
controller, sound, voices, video, scene, Copper selects, raster, Blitter, `CONS32_REGION`,
`CONS32_RAM_SIZE`), the sequencer banks `SEQ_BANK` (`kernel/seq_internal.h`), its pending word
(`kernel/seq_wait.c`), `SEQ_FEATURES` and `SEQ_STATE` (`system/libsnd/mod_sequence.c`),
`SEQ_CHANNEL_BASE` (`system/libgfx/queue_seq.c`), the hold's register table
(`kernel/graphics_save.c`) and the voice register a clip writes (`system/libsnd/synth_clip.c`).
These were `volatile` already, so their code is unchanged. Accesses through
`__builtin_mmio_*` were left as they are.

Read and left untagged:

- `depth` in `kernel/sched.c`: the handler raises and restores it, so a task reads what it left.
- `scheduling`, `taken`, `windows_ready`: written under the lock or at boot, and read by the trap
  handler, which runs with interrupts off.
- The Task records, the tasks' links and states, `kernel_task_table`, the console input queues
  (`ConsoleInput`, which a resize's move copies under the lock a chunk at a time), `input.c`'s
  `held` and `taken`, the graphics hold, lend and lease records, `fs.c`, `fat.c`, the pipes and
  `task_made`: T3.
- `info_block` (`kernel/info.c`), `kernel/boot.c`'s page probe, `kernel/symbols.c`'s shim
  stores, the HolyC32 monitor's peeks and pokes, and the device memory windows: they stay
  `volatile`.
- LIBGFX, LIBSND, the Lisp runtime and the C library start no task and install no handler. Their
  device state is reached through the registers above, kernel calls or `volatile` pointers to
  descriptor memory (`system/libgfx/queue.c`), and they poll nothing else.
- Kernel test programs (`kernel/test/`) already mark what their tasks share `volatile`.

#### Phase 2, joins

Before reuse meets at joins (§9), the same sources were read again for an untagged object that an
interrupt handler (`sched_interrupt` and what it calls), the trap path (`KernelTrap`), another
task or a device writes, and that code reads on both sides of a join: before and after an `if`,
or in two arms and compared later. Such a pair is at risk only when some path between the reads
has no call, lock, window, yield, `EI`, `DI` or fresh access (§1), and an interrupt, a switch or
a trap can come between them. Back edges still meet with nothing known, so a polling loop is not
at risk yet; step 3's loop-invariant hoisting needs this check again.

**Nothing new is tagged.** Rules T1 to T3 never depended on straight-line regions: a tagged object
is read fresh wherever it is read, and T3 data is reached only under `kernel_lock`, where no
interrupt runs and every lock, unlock, window and yield is a call. Interrupt handlers get no reuse
at all (§5). A trap never returns into the trapped code: `KernelTrap` ends the task or enters a
recovery continuation afresh, so nothing held before a trap is used after it. LIBGFX, LIBSND, the
Lisp runtime and the C library are as phase 1 found them.

Read and left untagged:

| Object | File | Why it is safe across a join |
| --- | --- | --- |
| `depth` | `kernel/sched.c` | the handler raises and restores it and a switch saves and loads it per task, so across any instruction a task reads what it left; `kernel_unlock`'s reads on both sides of its join run with interrupts off |
| `scheduling`, `taken` | `kernel/sched.c` | written in `Schedule` and `sched_trap_reset` with interrupts off; `sched_trap_recoverable` reads each once, from the trap handler's fresh entry or `vcon_seq_available`, and outside `Schedule` they read false and NULL in every task |
| `windows_ready`, `idle_task` | `kernel/sched.c` | written once at boot; `kernel_window` reads `windows_ready` once |
| `kernel_window_hook`, `trap_line_hook`, `input_drain_stalled`, `vcon_resize_hook`, `vcon_swap_hook`, `save_test_lose` | `kernel/sched.c`, `trap.c`, `input_drain.c`, `vcon_resize.c`, `graphics_save.c` | a test kernel's stand-ins, set before the test runs |
| `trap_frame` | `kernel/trap.c` | trap delivery writes it before `KernelTrap`'s fresh entry, and it holds still while the handler runs with interrupts off (a window makes no switch) |
| `printing`, `kernel_crash_record` | `kernel/trap.c` | the trap path's; the crash record is only written, for the host |
| `serving`, `taken` | `kernel/con_record.c` | only the tick and boot touch them |
| `row_source`, `row_handle`, `row_generation`, `row_owner` | `kernel/vcon_seq.c` | written from the tick, the input handler or a locked call; read under the lock, and `vcon_seq_wait` reads `row_generation` again after its `kernel_lock` |
| `kept` | `kernel/console_switch.c` | the tick and the console keys write it; `PaletteSet`, `SeqOpen`, a borrow, a resume and a task's end read it under the lock |
| `seq_jobs` | `kernel/seq_jobs.c` | the tick, the sequencer handler and its reap write them; tasks read them under the lock, and `SeqOpen`'s unlocked `prepare` reads a job no handler touches yet (owned, generation 0) |
| `held`, `taken` | `kernel/input.c` | only `input_queue_put`, from the handler or under the lock |
| `Workspace` fields but `state` | `kernel/workspace.h` | the host writes them only while `state` is idle or done, and every read follows a fresh access of `state`, a barrier (§1) |
| `owner`, `kill_pending`; `worker`, `parked`; `lessor`; the graphics `owner`; `task_made`; the hold and lend records; the `VConsole` fields a tick's show writes | `kernel/fs.c`, `graphics_worker.c`, `scene_lease.c`, `graphics.c`, `task.c`, `graphics_*.c`, `vcon*.c` | T3: under the lock |
| `trap_world`, `trap_process`, `trap_frame`, `trap_pc` | `system/lisp/guest_trap.c` | written before the `TrapGuard` call; `recovered_divide` reads them from a fresh entry |
| buffers a device fills | `kernel/disk_file.c`, LIBGFX | a disk sector or Blitter target is read after the wait call; the ring `snd_pcm_prepare` fills is written by the CPU and only read by the sequencer |
| the test programs' unmarked statics | `kernel/test/` | read only after a call (`TaskWait`, a kernel call, a window) |

#### Phase 2, loops

Before global value numbering carries tracked loads around back edges and loop-invariant code
motion hoists them (§9), the same sources were read again for loops at risk: a loop with no
operation that clobbers the load (§1 and `compiler/ssa_memory.c`) whose body reads an untagged
object at a loop-invariant address that an interrupt handler, the trap path, another task or a
device writes. Hoisted, such a read happens once before the loop, and a polling loop spins
forever. Calls, `CALLI`, the block operations, `OUTW`, `WAITIRQ`, device stores, unmarked stores
and stores through pointers clobber all tracked memory, so a loop that calls anything (a yield,
a lock, a wait, `kernel_window`) is safe. A store to a known symbol clobbers only that symbol's
overlapping bytes, and a fresh or device load clobbers nothing tracked, so a loop that polls a
`__device` status register still has its other untagged reads hoisted.

The builtins were sorted the same way. The block, `OUTW`, `WAITIRQ` and `PAIRSET` builtins
record their stack effect and clobber all memory. `__builtin_ei`, `__builtin_di`,
`__builtin_rdctx`, `__builtin_wrctx`, `__builtin_setivec`, `__builtin_settvec` and
`__builtin_switch_context`, and `__builtin_mmio_read32` and `__builtin_mmio_write32`, whose code
is wrapped in `RDCTX` and `DI`, put the whole function on the old path (refusal "context"), as do
asm blocks ("fixed"), interrupt handlers and variadic functions. No builtin leaves a loop
without a clobber.

The sweep was made with the compiler: a diagnostic build, not kept, listed for every natural loop
of every function the lifter accepts each tracked load whose address is loop-invariant and that
nothing in the loop clobbers. It ran on the SSA form as lifted, before constant propagation, so it
is a close approximation of what value numbering and hoisting may move, not the exact set: step 3
runs constant propagation first, and a call in a branch it proves never taken (`while (flag == 0)
{ if (0) TaskYield(); }`) disappears and leaves a call-free loop. A search of the swept trees for
`if (0)`, `if (false)` and the like found no such dead call, only `do { } while (0)` macros. The
binding check comes later: the value-numbering and hoisting passes print every load they reuse
across a back edge or hoist, and that list is checked against this table before hoisting counts
as done.

The sweep ran over every source of the kernel, `kernel/test/`, `tests/kernel/` (with
`programs/`), LIBGFX, LIBSND, the Lisp runtime and its device layer, the C library, the shell and
the tools. No function in them was refused for a reason a later step may lift (`jmpi`, `effect`,
`depth`), so the diagnostic saw every function the optimiser will touch. Three were refused as
variadic, which stays on the old path: `Print` and `cons32_print` (`compiler/runtime/print.c`)
and `console_print` (`kernel/console.c`), formatters that poll nothing. A search for empty-bodied
`while` loops found none. The loops it listed are bounded scans and walks; none waits on another
context.

**Nothing new is tagged.** Every polling loop in these sources calls something in its body
(`TaskYield`, `TaskSleep`, `TaskWait`, a lock, a kernel call, a window), reads a tagged object, or
is in a function the lifter refuses. The task-end race that the kernel test run found
(`kernel/test/task_end_window_test.c`) polls with `TaskYield` in its loop. LIBGFX had no loop
listed.

Listed and left untagged:

| Loop | File | Why it is safe |
| --- | --- | --- |
| `free_id` (`last_id`, the task table) | `kernel/task.c` | T3: under the lock |
| `vcon_surface_task_end` (`orphan_count`) | `kernel/vcon_pixels.c` | T3: under the lock; the arm that calls returns |
| `memory_pages_used` (`page_count`) | `kernel/memory.c` | `page_count` is written once at boot |
| `nearest_target` (`symbol_count`) | `kernel/symbols.c` | `SymExport` adds under the lock and `SymName` scans without it; the scan is bounded, so a count read once at its start is a schedule the old code allows (the export lands after the scan) |
| `mark_words`, `check_disjoint` | `kernel/memory.c`, `kernel/elf.c` | the function's own frame and arguments |
| `empty_slot`, `large_slot` (`slots`, `large`) | `compiler/runtime/buddy.c` | the C library's heap lock, held across every change and search (`spec/abi/kernel-v2.md#program-lock`) |
| `turned`, `all_blank` | `kernel/test/graphics_lend_edge_test.c`, `vcon_ring_test.c` | their own frame slots; `turned` reads the threads' counters after `TaskSleep` |
| `page_holds` (`window`) | `kernel/test/hold_filler.c` | the pointer is a constant; what it reaches is `volatile` |
| `release` | `tests/kernel/programs/heaplock.c` | the task's own `Churn` record |
| `read_instrument`, `mod_row_tempo`, `can_delegate` | `system/libsnd/mod_load.c`, `mod_tick.c`, `synth_clip_seq.c` | the program's own loader, song and clip records; LIBSND installs no handler |
| `register_parameter`, `band_module_id`, `lookup`, `lisp_prepare_binding_names`, `find_fit`, `validate_blocks`, `name_bytes`, `read_literal_bytes`, `graph_id`, `needs_bars`, `lisp_spawn_owned`, `join_allowed`, `lisp_device_idle` | `system/lisp/` | the Lisp task's own world: its processes are stepped by that one task, and `lisp_device_idle`'s loop only finds the next wake, then calls `SleepEdges` |
| `FsckInChain`, `BufJoin` | `system/tools/fsck.HC`, `system/tools/vi/vi.HC` | the tool's own tables |

**Post-pass check.** Once value numbering and hoisting were in, every source the sweep covered
was compiled again with `--ssa --ssa-report`. The passes print `ssa: NAME gvn-loop OBJECT` for each
load that value numbering gives a value from around a back edge, and `ssa: NAME licm OBJECT` for
each load hoisting moves out of a loop, so this list is exactly what they did, after constant
propagation. Hoisting moves a load only from a loop's header, ahead of anything else that may trap
or touch memory, so its list is a subset of the sweep's. Seventeen lines came out, and each one is
a function of the table above, reading the object named there:

| Pass | Functions (object) |
| --- | --- |
| `licm` | `empty_slot`, `large_slot`, `mod_row_tempo`, `can_delegate`, `band_module_id`, `lookup`, `validate_blocks`, `name_bytes`, `graph_id`, `release` (pointer); `memory_pages_used` (`page_count`); `nearest_target` (`symbol_count`); `BufJoin` (`Buf`) |
| `gvn-loop` | `register_parameter`, `lisp_prepare_binding_names`, `needs_bars`, `join_allowed` (pointer) |

No object outside the table was listed, so nothing new is tagged.

### 8. What it does not do

It never moves, merges or drops a load or store: a held value replaces later loads or address
computations of the same value, and nothing else changes. It does not forward a stored value to
a later load of the same address, and it carries nothing across a label.

### 9. Phase 2

On a later branch:

- real meets at joins, keeping what every predecessor has (the intersection of their states);
- values carried around loop back edges, with availability proven at the head;
- type-based aliasing for pointer memory, which needs types on the instruction stream;
- the inliner and shuffle reduction asking the same model and guides;
- a guide cost for holding a value where the stack is already near the 64-entry buffer, which
  phase 1 does not charge (see the measurements).

Each makes tagging matter more. A value carried around a loop that polls an untagged flag would
never see the flag change, which the audit exists to prevent.

## Measurements

Three clean builds, every bench on its own ([perf log](../research/perf-log.md)): main 12ad1c2,
this branch with reuse off and with it on. Reuse off matches main to the clock on every bench, so
the tags cost nothing and the changes below are reuse alone. Timing is measurement, never a test
assertion. Instructions executed come from an exact native opcode profile.

| Measure | Off (= main) | On | Change |
| --- | ---: | ---: | ---: |
| DUEL `elf_parse`, clocks | 5,599,537 | 5,539,145 | −1.08 % |
| DUEL `elf_parse`, instructions executed | 2,787,943 | 2,755,421 | −1.17 % |
| Boot to the console bench's first phase, clocks | 11,281,740 | 11,249,501 | −0.29 % |
| `cons32_puts` of 40 characters, clocks | 7,171 | 7,458 | +4.0 % |
| Lisp REPL form, edges | 27,810,000 | 27,670,000 | −0.50 % |
| Lisp REPL form, instructions executed | 15,536,318 | 15,470,795 | −0.42 % |
| REPL: dispatches deeper than the 64-entry buffer | 11.8 % | 15.2 % | |
| REPL: entries spilled to RAM | 3,136 | 4,677 | +49 % |
| Trap data stack peak, test kernel, words of 512 | 28 | 33 | |
| `.text`: kernel.o / LISP.o / DUEL / ROBOLISP, bytes | 89,538 / 126,504 / 101,362 / 230,128 | 89,102 / 126,454 / 100,824 / 229,536 | −0.5 / −0.04 / −0.5 / −0.3 % |
| Static: same global addressed again, kernel.o / ROBOLISP | 531 / 715 | 473 / 643 | |
| Static: identical address and load recomputed, kernel.o / ROBOLISP | 110 / 69 | 87 / 42 | |

Phase 1's gain is about 1 % of instructions on the loader and 0.4 % on the REPL; loads fall by
0.3–1.0 % at run time. The cost is depth: each held value is one more stack word, and the REPL
spills more past the buffer, though still under 0.1 % of its clocks. The guides do not charge for
depth past 64 yet; phase 2 should. Clock rows carry about ±1.5 % of fetch-layout noise.

## Consequences

- **Reuse is the default.** Code that reads an untagged object twice may see one value, even if
  an interrupt or another task changed it between the reads. Such data must be tagged.
- **The tags document intent.** `volatile` keeps working, and `__shared` and `__device` say
  which kind of fresh read an object needs.
- **Timing-exact code moves.** A kernel test that killed a writer three ticks into its file write
  now kills it one tick in, as the write takes only a few ticks (`kernel/test/fat_task_test.c`).
- **Tests.** `tests/compiler/load_reuse/` checks the shapes with and without reuse, including the
  class rules, the tags in both dialects and the depth fallback.
  `tests/compiler/programs/load_reuse.c` checks the results at run time against host cc, and
  `tests/compiler/sema/source_tags.*` and `tests/compiler/diagnostics/source_tags.c` the tag rules.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
