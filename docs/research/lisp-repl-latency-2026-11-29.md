# Lisp REPL latency, 2026-11-29

The bus-idle bench types `(let ((a nil)) (dotimes (i 300 (length a)) (setq a (cons (* i i) a))))` into the Lisp REPL and found about 105M edges of fixed cost before the loop runs, then about 160k edges a turn ([bus-idle note](bus-idle-2026-11-29.md)). At 16 MHz that is 6.5 s before a one-line form starts. The REPL is meant to become the GUI's command shell, so this note finds where the edges go. It is measurement only: nothing in the Lisp runtime was changed on this branch. Main at a8cf7af, M1 Max reference host, `build/bench-lisp-repl.img` (system.img with `SESSION=/BIN/LISP`).

## Method

- **Edges per form.** A scratch Odin tool, built on `simulator/machine` and not committed, boots the image, types each form a frame at a time and counts edges from Return until the result line and a fresh `LISP>` prompt are on screen. It checks every 10k edges, so counts are ±10k. The bench form takes 153.7M, as in the bus-idle note.
- **Where the time goes.** The same tool samples every 1,000 edges: the IR address, plus the return addresses in the frame chain (`machine.frame_chain`). The samples are resolved against the symbols of `build/programs/LISP`, which loads at 0x67000. This gives self and inclusive shares per C function.
- **Event counts.** Breakpoints at function entries (`machine.run_until`) count calls exactly.
- **Opcode mix.** An MCP session runs `profile_start`, Return, run to a breakpoint on `lisp_print`, then `profile_stop` and `profile_read`.
- **Fix estimates.** Each candidate fix was built in a throwaway worktree and timed with the same forms. None of those edits is on this branch.

## Which path the image uses

The image boots cold, because there is no band in `/SYS/LISP`. PRELUDE.LSP is loaded from source. The native compiler comes from the cached `/LISP/COMP.B2` (187,568 bytes), not a seed bootstrap, and PRE.B2 and COND.B2 load from cache too. The banner reads "CONS-32 Lisp native REPL". No file named LISP.SYS exists in the tree.

In this REPL, `lisp_eval` interprets ordinary calls, LET, IF and SETQ. A form that holds DOTIMES, DOLIST, LAMBDA, DEFUN, FLET, LABELS, BLOCK, LOOP and the rest of the native-only syntax is handed to the native compiler instead (`eval_frame` and `eval_list` in `system/lisp/eval.c`). Each such form is wrapped as an anonymous `%LAMBDA-DEF` and run through `%CC-COMPILE` (`compile_definition`, `system/lisp/native_define.c:16`). The result is encoded and installed as a module, then called once. The bench's LET stays interpreted, and the DOTIMES inside it is compiled.

## Cost per form

| Form | Native REPL | Seed REPL (`run lisp --seed`) |
| --- | ---: | ---: |
| `(+ 1 2)`, `(+ 40 2)` | 0.17M | 0.17M |
| `(let ((a nil)) (setq a (cons 1 a)) (length a))` | 0.69M | — |
| `(dotimes (i 3))` | 56–70M | — |
| `(defun sq (x) (* x x))` | 18.6M | — |
| `(sq 7)` | 0.25M | — |
| Bench form, 300 turns | 153.7M | 41.2M |
| Bench form again, same session | 139–149M | 55.6M |
| Bench form, 3,000 turns | 583–598M | 585.9M |
| `(let ((a nil)) (%dotimes (i 310 …)) …)`, interpreted loop in the native REPL | 42.0M | — |

The cost is not a fixed charge on every form. A form that is only interpreted costs 0.1–0.7M. The 100M appears whenever a form needs the native compiler, and it is paid again on every such form, identical or not. Nothing is cached, and a second session form costs about as much as the first. The spread of 56–70M for the same empty DOTIMES comes from where the incremental collector is in its cycle when the form starts.

## Phases of the bench form

Timeline of the 153.7M edges, from the sampled stacks:

| Phase | Edges | Share |
| --- | ---: | ---: |
| Reader (`lisp_read`) | 0.29M | 0.2 % |
| Interpreted LET, up to the DOTIMES frame | 0.13M | 0.1 % |
| Native compiler `%CC-COMPILE` on the DOTIMES form | 99.3M | 64.6 % |
| `module_encode` | 1.2M | 0.8 % |
| `lisp_module_install` | 0.94M | 0.6 % |
| The 300 turns, and the print | 51.9M | 33.8 % |

So the "105M fixed cost" is about 99M of compiling plus 2M of encoding and installing. Macro expansion as a separate C frame (`expand_macro`) is under 0.1 %. The compiler expands DOTIMES itself, so that work is inside the 99M.

## Where the compiler's edges go

Inclusive shares of the 99.3M compile window. The rows overlap, because they are nested.

| Inclusive | Function | File |
| ---: | --- | --- |
| 98.6 % | `lisp_run_ready`, the process scheduler loop | `system/lisp/process.c:170` |
| 66.7 % | `quantum` | `process.c:105` |
| 58.6 % | `lisp_dispatch_frame`, one frame step | `dispatch_frame.c` |
| 30.3 % | `lisp_native_step`, running a compiled continuation | `native_entry.c:122` |
| 27.2 % | `lisp_call_step` and `apply_function`, the APPLY frame of a call | `calls.c:217` |
| 19.4 % | `lisp_apply_builtin`, of which `find_builtin` 6 %, `lisp_list_op` 5 %, `lisp_return_values` 2.5 % | `primitives.c:148` |
| 16.4 % | `lisp_gc_shade`, the write barrier, through `lisp_store` 15.8 % | `gc.c:46` |
| 16.1 % | `transfer_call`, the compiled-to-generic call bridge | `native_entry.c:97` |
| 15.5 % | `lisp_gc_poll` and `lisp_gc_slice`, collector work | `gc.c:200` |
| 10.7 % | `wake_waiters`, self time | `process.c:137` |
| 3.5 % | `free` and the buddy allocator | libc |
| < 1 % | heap-resident compiled code itself | module pages |

Event counts for one compile, `(dotimes (i 3))`, 62–70M edges:

| Event | Calls |
| --- | ---: |
| `quantum` | 5,520 |
| `lisp_dispatch_frame` | 5,520 |
| `wake_waiters`, `lisp_gc_poll`, `lisp_module_reap`, `lisp_device_service` | 5,520 each |
| GC mark steps | 10,604 |
| GC sweep steps | 0 |
| GC cycles started | 1 |
| `transfer_call` | about 1,480 |
| `lisp_apply_builtin` | about 1,230 |
| `lisp_store` | about 37,600 |
| `lisp_gc_shade` | about 48,000 |
| `lisp_named` | 3,115 |

The counts above `transfer_call` are from this form. The `transfer_call`, `lisp_apply_builtin`, `lisp_store` and `lisp_gc_shade` counts are from `(dotimes (i 10) (sq i))`, a very similar compile.

The opcode profile of the whole bench form has 63M dispatches. The heaviest opcodes by edges are:

- LDL 18 % and STL 12 %, local loads and stores;
- JZ 10 %;
- C call linkage 22 %: ENTER 8 %, LEAVE 5 %, CALL 5 % and RET 4 %;
- LIT 8 % and LOAD 7 %.

That is 1.35M C calls, about 100 for every Lisp frame step. The profile run also showed about 50M non-idle edges after the result printed. They are the collector finishing its cycle in `next_character` (`repl.c:39`) while the prompt waits. That is CPU time but not latency, because a key is taken as soon as it arrives.

### Why it is slow

1. **One frame step per scheduler quantum.** `quantum` may run 8 steps, but it stops when `lisp_gc_pending` is true (`process.c:118`). The collector has a debt limit of at most 4,096 slots (`storage.c:38`) and marks 2 objects a slice (`LISP_GC_QUOTA`, `heap.h:14`). A mark of the live world, which includes the compiler's 187 KB module, outlasts a whole compile: 10,604 mark steps, no sweep. So the collector is always pending, and every one of the 5,520 steps pays the full overhead of a quantum: `wake_waiters` (a `TimeMs` call and a scan of the process table), a GC slice, `release_arena`, `lisp_module_reap` and the device service. Outside the frame steps, `lisp_run_ready` takes 39 % of edges, about 4,400 a step. The GC slice is 15.5 points of that, and the rest is scheduling.
2. **The write barrier is always on.** While the collector marks, every `lisp_store` shades its value. That is about 37,600 stores in one compile, and the barrier is 16 % of edges.
3. **Compiled code calls primitives through the interpreter.** In compiled code, a call to CONS, `+` or EQ goes through `call_named` (`module_bridge.c:93`), returns `LISP_CALL` and enters `transfer_call`. There it conses an argument list and pushes a FRAME_APPLY. A later step reaches `apply_primitive`, `find_builtin` and the builtin, which dispatches on its name by `strcmp` (for example `lisp_list_op`, `list.c:193`). Then `lisp_return_values` resumes the continuation. One primitive call costs three or four frame steps, each paying item 1. Under 1 % of edges are spent in the compiled code itself.
4. **The steps are big.** At 11,200–11,700 edges per frame step, even the step bodies are expensive. The runtime's C is call-heavy and works on the stack frame, so frame setup and locals take half the opcodes.

## The 160k edges a turn

The loop body is compiled code, not interpretation, but compiled code that hands every operation back to the interpreter's machinery. From the breakpoint counts at 10 and 310 turns, each turn costs:

- about 17 frame steps, and so 17 quanta;
- 4 `transfer_call`s and 4 `lisp_apply_builtin`s. These are `*` and CONS, plus, inferred from the count, the step and the end test of DOTIMES;
- one `read_global` and one `write_global` for `a`, which lives in the interpreted LET's environment and is found by `lisp_lookup` (`module_bridge.c:4`);
- 8 conses and about 96 barrier stores.

Inclusive shares for the loop window are:

- scheduler overhead about 27 %, of which `wake_waiters` is 12 %;
- collector work 18 %;
- the barrier 15 %;
- the call bridge, `transfer_call` and `lisp_call_step`, 34 %;
- the heap-resident compiled code, with what it calls, 8 %.

The seed interpreter runs the same turn for 130–200k edges, so compiling the loop buys at most about 20 % a turn.

## Fix options

Each saving was measured on the bench form, `(dotimes (i 3))` and the 3,000-turn form, with each change built in a throwaway worktree. None is on this branch.

| Change | Bench, 300 turns | `(dotimes (i 3))` | 3,000 turns |
| --- | ---: | ---: | ---: |
| Today | 153.7M | 62.0M | 586M |
| A. `quantum` runs its 8 steps while GC is pending (`process.c:118`) | 100.0M (−35 %) | 41.3M | 370M (−37 %) |
| A2. A, with `LISP_GC_QUOTA` at 16 to keep GC progress per step | 107.9M (−30 %) | 35.6M | 346M (−41 %) |
| B. GC debt limit at half the pair slots (`storage.c:38`) | 88.3M (−43 %) | 36.2M | 337M (−42 %) |
| A and B | 86.3M (−44 %) | 35.4M | 328M (−44 %) |
| C. Interpret top-level DOTIMES and DOLIST (`eval.c:32`) | 41.2M (−73 %) | 0.11M | 694M (+18 %) |
| A, B and C | 40.1M (−74 %) | 0.11M | 392M (−33 %) |

1. **Stop paying the scheduler and the barrier on every step, about −35 to −45 %.** A and B both remove the "collector always pending" effect, and they overlap: together they save 44 % on the bench form and on long loops alike. A better form of the fix than either experiment would keep GC latency bounded:
   - let the quantum run a fixed number of steps;
   - give the collector a quota sized to the allocation debt, not a fixed 2 marks a slice;
   - sample `TimeMs` and scan the process table only when some process is actually waiting.

   B by itself trades heap headroom for speed, and that needs the collector-latency acceptance criteria of ADR 0018 rechecked.
2. **Do not compile what the REPL types, about −73 % on short forms.** The first REPL form that needs the native compiler costs 35–100M only because the compile path is slow. Interpreting the top-level DOTIMES, DOLIST and the other native-only forms (they already have interpreter frames: `%DOTIMES`, FRAME_LOOP) makes a one-line form cost what the seed REPL charges. It makes long loops slower, though: +18 % at 3,000 turns, or −33 % with fix 1. A policy that interprets first and compiles a form only after it runs long, or only on `:compile`, gets most of both.
3. **Call primitives directly from compiled code, estimated −30 to −50 %, not measured.** Give `module_bridge` an entry that calls a builtin's C function on argument slots, with no consed list, no APPLY frame and no name-string dispatch. Open-code fixnum `+`, `1+`, `<`, `EQ`, CAR, CDR and CONS in the compiler. A bridged call takes three or four frame steps where a direct call would take one. A turn makes 4 bridged calls in its 17 steps, and a compile makes about 1,480 in about 6,300 steps. `transfer_call` and `lisp_call_step` together hold 34–43 % of edges. This makes compiled code worth having and speeds the compiler itself, because the compiler is compiled Lisp too. Direct lexical access to an enclosing interpreted LET (`read_global` through `lisp_lookup`) is a smaller part of the same work.

Fixes 1 and 2 are small, local changes. At 16 MHz the bench form takes 9.6 s today, 6.5 s of it before the first turn. Fix 2 brings it to about 2.6 s, and a form with a short loop to under 0.1 s. Fix 1 with fix 2 keeps long loops a third faster than today. Fix 3 is compiler work and would bring the turns and the compiler down further.

## Small findings

- `make bench-native-profile` fails at its Lisp step on this host. The breakpoint at `lisp_print` is hit, but the script's jq check rejects the result. The first `jq` on PATH here is Anaconda's jq 1.6, which also breaks `make test` with a jq syntax error. With `/usr/bin` first on PATH, `make test` runs.
- Builtin lookup by name, `find_builtin` with `lisp_named` (`primitives.c:114`), is 6 % of compile edges. Only 3,115 `lisp_named` calls are made, but each costs about 650 edges.
- Boot to the first prompt was not measured here.
