<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0034 · Stack-resident locals in cons32cc

**Status:** Accepted, implemented on branch codegen-stack-locals. This is phase 2 of
[ADR 0033](0033-stack-exchange.md), which the owner asked for. It amends the
[C calling convention](../../spec/abi/c-calling-v1.md#stack-resident-locals) and the compiler
half of [ADR 0010](0010-phase5a-platform-and-compiler.md). Items marked *ruling* were decided by
the writer and are open to the owner's correction.

## Context

ADR 0033 made `PICK n`, `PUT n` and `XCH n` cost 1 clock up to depth 62, against 4 for `LDL`
and 5 for `STL`. The owner's argument is that with cheap deep access, a one-pass compiler needs
no register allocator, no profile and no whole-program analysis to keep its locals in the
64-entry stack buffer. Simple local bookkeeping should be enough. The
[codegen study](../research/codegen-study-2026-11-30.md) (fix 2, row 7) found `LDL` and `STL`
were 21–39 % of every workload's clocks, plus `ENTER`, `LEAVE` and the prologue's `STL` of each
argument.

## Decision

### 1. Where the pass runs

`cons32cc` still generates each function with every local in a frame slot. At the end of the
function, the function's own instructions get the ordinary peephole pass. Then a new pass,
`compiler/codegen_stack_locals.c` with `stack_locals_*.c`, rewrites them. The pass runs after
the peephole pass, so the frame rules (`STL n; LDL n`, pure-operand order and the rest) have
already applied, and before layout. A label after the prologue keeps the peephole pass out of
the prologue until the pass has read it. The image's final peephole pass then runs as before.

### 2. Static depth tracking

The pass computes the depth of the function's own temporaries at every instruction. It starts
from the words the caller pushed and follows every branch, `switch` table and fall-through with
a worklist (`stack_locals_flow.c`). Each instruction needs a known stack effect. Calls, `CALLI`
and the native operations of builtins record theirs on the instruction when they are generated,
because the stream alone does not say how many words a `CALL` pops. Two paths that join must
agree on the depth, and each return must leave exactly its result.

### 3. Which locals move

A *slot* is a 4-byte local without volatile storage, or a record result's pointer. It moves when
every reachable access to its four bytes is an `LDL` or `STL` of exactly its offset. So its
address is never formed (`LEAL`), and it is never reached in parts or as a member.

- **Parameters** stay where the caller pushed them, from the bottom up, as long as each one
  qualifies. The first parameter that does not, and every one after it, is popped into the
  frame as before. Their prologue `STL`s go.
- **Other locals** follow if the function uses them, the most used first, each use weighted by
  8 per loop level, up to 4 levels (*ruling*).
- **At most 12 slots** per function (`STACK_LOCALS_MAX`, *ruling*). 6 cost 4 points of the REPL
  bench, and 16 gained 0.1–0.3 % over 12 on each bench, so 12 keeps each frame's share of the
  buffer smaller for a measured nothing.
- **Depth.** The deepest access, at L slots under the function's deepest temporaries, must be
  at most 62, the near form. Otherwise the least used locals stay in the frame. A function whose
  parameters alone exceed it keeps its frame.

Bottom-up, the stack holds the kept parameters, then the other locals, then the temporaries. A
slot at position p is at depth L − 1 − p + t below a top with t temporaries, so `LDL` becomes
`PICK` of that depth (`DUP` and `OVER` for 0 and 1) and `STL` becomes `PUT` of it.

### 4. Opening, returns and joins

- **Opening.** A function's first statements often initialize locals one at a time. Where such
  a store would put its value exactly where the next slot goes, the store goes and the value
  becomes the slot (`stack_locals_open.c`). This stops at the first statement that branches,
  or that reads or writes a local not yet open. The remaining locals are opened there with
  `LIT 0`, at a point where the function has no temporaries.
- **Returns.** A return stores its result over the bottom slot with `PUT L` and drops the
  others. When a function has more than one return, the others jump to the last one's cleanup,
  so the code shrinks (*ruling*). Their depths are equal, as the flow has checked.
- **Frames.** With no frame access left, `ENTER` and `LEAVE` go too. Otherwise the frame stays
  for the slots that did not move.
- **Calls, loops and joins** need no extra code. The slots are below every temporary and every
  call's arguments, so a callee, which preserves the stack under its arguments, preserves them.
  A loop's back edge and every other join already have equal depths. That is the condition for
  the rewrite, and all of the slots exist at every reachable instruction after the prologue.
- **Unreachable instructions** are dropped, since they have no depth.
- **A new peephole rule** removes `PICK n; PUT n+1`, which stores a word over itself. This is
  what returning the bottom parameter leaves.

### 5. What keeps its frame

The pass leaves a function unchanged when it contains:

- inline assembly or any other pinned instruction, which covers `__builtin_mmio_read32` and
  `__builtin_mmio_write32` (pinned around `RDCTX 18`);
- `RDCTX` or `WRCTX` of codes 0–6, the stack and frame registers. This covers the kernel's
  exports, which read their own FP to find their caller (`calling_program`);
- `SPILL` or `__builtin_switch_context`;
- a `CALL` or `CALLI` without a recorded effect, a `JMPI` that is not a switch table, or any
  other instruction with no known effect;
- a join whose depths disagree, or a return with more or less than its result.

Variadic functions and interrupt handlers also keep their frames. The pass does not run with
`--cache-loop-locals` or `--verify-loop-stacks`, whose proofs are written against frame code.
There is no `setjmp` in the runtime. If one is added, it falls under the `WRCTX` rule.

A plain volatile access to a device register, `*(volatile uint32_t *)REG = v`, is an ordinary
`LIT.long; STORE` and does not keep the frame: `void w(uint32_t v)` becomes `DUP; LIT.long;
STORE; DROP; RET`. That is correct, since the pass never moves or reorders a memory access and
only volatile locals must stay in memory. What changes is the shape: the kernel's strict
device-guard leaf ([kernel-v4](../../spec/abi/kernel-v4.md#strict-device-leaf)) must end in
`RET` or `LEAVE; RET` right after the access, so a guard on a leaf that takes a parameter is now
refused with `KERR_INVALID`. It fails closed. The guard tests use leaves without parameters.

### 6. The calling convention

What a caller pushes and what a callee leaves are unchanged. So objects, the linker, the kernel's
exports and hand-written callers need nothing. Two things change: a function's part of the data
stack is no longer empty between statements, and a function may have no frame. The
[amendment](../../spec/abi/c-calling-v1.md#stack-resident-locals) records both.

- **Interrupts and task switches** already preserve the logical data stack. A handler runs above
  the interrupted slots and temporaries, and SPILL and the fill path move them as needed.
- **Trap reason 2** can come earlier, since the locals of every active function are on the data
  stack. Each takes as many words fewer of the return stack, which also holds 16 KiB per task.
  Twelve slots and the near limit bound each function's share, but nothing bounds a call chain.
  `make bench-stacks` measures the high-water marks instead. On the test kernel's trap,
  task-end and console paths the trap data stack peaked at 39 words and its return stack at 78,
  and a task's console path at 44 data words. The trap data stack grew from 256 to 512 words,
  more than six times the trap path and a console path together, for 1 KiB of kernel BSS. A
  task slot's 4,096 data words leave the same margin on every path but the kernel tests that
  fill a slot on purpose.

### 7. Debugger, MCP and crash backtraces (*ruling*)

The compiler emits no debug information for locals, so nothing that knew a local's frame slot
breaks. The debugger and the MCP observe API show the data stack, where the slots are ordinary
entries. A frameless function has no saved FP, so an FP walk skips its caller. Every `CALL`
still pushes its return address, so the kernel's crash record (`kernel/backtrace.c`, which MCP
`crash_report` resolves) and the desktop Stacks pane (`machine.call_chain`) scan the return stack
from RSP instead. They take a frame's return address where FP names one, and otherwise any word
that points just after a `CALL` or `CALLI`. MCP `stack_read` keeps `frames` as the FP chain and
adds `calls`, the scan. `--no-stack-locals` gives the frame code back. A per-PC depth table can
come later if a source-level debugger needs one.

### 8. Default on

The pass is on by default for every output, ELF objects and runtime functions included, because
`make test-all` passes. `--no-stack-locals` turns it off.

## Measurement

Measured against main 204468f, each bench on its own. Guest clocks are exact.
[perf-log](../research/perf-log.md) has the full table.

| Workload | Main 204468f | Stack-resident locals | Change |
| --- | ---: | ---: | ---: |
| `make bench-loader`, DUEL `elf_parse`, clocks | 7,316,947 | 5,194,300 | −29.0 % |
| `make bench-loader`, boot to the first check, clocks | 17,308,083 | 10,886,985 | −37.1 % |
| `make bench-console`, boot to the first phase, clocks | 13,628,355 | 8,779,204 | −35.6 % |
| `make bench-console`, `cons32_putc`, clocks | 661 | 561 | −15.1 % |
| `make bench-console`, `ConPutAt`, clocks | 784 | 664 | −15.3 % |
| Lisp REPL bench form, edges | 48,270,000 | 27,670,000 | −42.7 % |
| `.text`: kernel.o / DUEL / LISP.o, bytes | 69,544 / 94,042 / 126,668 | 68,648 / 93,568 / 126,504 | −1.3 / −0.5 / −0.1 % |

Every interrupts-off span the console bench measures is shorter. The emulator runs about 7 %
fewer guest edges a second on the DUEL frame, a host cost of the new instruction mix that the
fewer edges per task outweigh. `make bench-xch` now also
compiles the study's loops in C:

| Loop, per unit | Hand-written, stack exchange | Compiled, stack locals | Compiled, frame |
| --- | ---: | ---: | ---: |
| Loader walk, per instruction | 43 | 46 | 67 |
| `memcpy` word loop, per word | 31 | 33 | 57 |
| Relocation loop with the stub callee, per entry | 256 | 193 | 326 |
| `lisp_bitmap_has` and its loop, per call | 46 | 56 | 104 |

The walk keeps the `forms` table's address in a `LIT.long`. The hand version keeps it on the
stack, which the pass does not do for globals. The hand bitmap code tests `(w >> n) & 1`, where
the compiled code tests `(w & (1 << n)) != 0` and normalises the bool. The hand relocation loop
was translated from main 473148d, before the peephole bundle.

The gains are larger than the study's −18 to −32 % because each access costs 1 clock, the low
end of its range. The prologue's `STL`s and most `ENTER` and `LEAVE` pairs go as well.

## Consequences

- **Timing-exact code moves.** Timer 1's arming routine was remeasured, as packed-native-v6
  requires. The far store is now accepted 20 or 21 edges after the sample, by fetch slot, and
  the near one 22. So the correction is slot-dependent again.
- **Tests that pin frame code** use `--no-stack-locals`. The Lisp divide audit and the trap-guard
  DSP check follow the new code.
- **Code is slightly smaller**, though each opened local costs a `LIT 0` and each slot a `DROP`
  at the shared cleanup.
- **Device guard leaves.** A guarded device leaf that takes a parameter is refused (§5). It
  fails closed, and the guard tests use leaves without parameters.

## Open items

- Globals such as the walk's `forms` table, and constants, could also be kept on the stack.
- Locals of 1 or 2 bytes are reached through `LEAL` and stay in the frame.
- A per-PC depth table for a source-level debugger.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
