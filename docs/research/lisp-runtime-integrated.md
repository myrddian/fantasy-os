<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Packaged Lisp runtime performance at 16 MHz

On the packaged EMACS, paced inserts 49–60 took **257.75 ms per key**, saving 1,216,000
guest clocks per key over the editor-only revision. A compiled 300-iteration sum ran in
287 ms. A follow-up using the same argument slots in the REPL interpreter brought the
interpreted sum from 1,135 to 979 ms. A second change to single-assignment `SETQ` brought
it to 723 ms. Robo Maze trained its champion
45% faster on seed 81 and 47% faster on seed 217. The editor, compiler, game and player
pilot all ran their Lisp source through the normal packaged environment.

## Guest clock measurements

The before column is the packaged editor at `4379071`, which already contains the undo
and redisplay fixes on top of main `5529400`. The after column measures the runtime, Lisp
compiler and stock firmware at `c204e86`. The interpreter follow-up uses that revision as its
baseline. Divide simulator guest clocks by 16,000 for milliseconds. Clock columns are totals
across the listed actions.

| Action | Count | Before clocks | After clocks | Before ms/action | After ms/action |
| --- | ---: | ---: | ---: | ---: | ---: |
| Launch EMACS | 1 | 175,744,000 | 171,824,000 | 10,984 | 10,739 |
| First insert | 1 | 6,672,000 | 5,200,000 | 417 | 325 |
| Paced inserts 1–12 | 12 | 64,240,000 | 48,688,000 | 334.58 | 253.58 |
| Paced inserts 49–60 | 12 | 64,080,000 | 49,488,000 | 333.75 | 257.75 |
| 12 letters queued together, whole burst | 1 | 15,136,000 | 12,064,000 | 946 | 754 |
| Ctrl-B | 12 | 30,960,000 | 25,040,000 | 161.25 | 130.42 |
| Ctrl-N between visible rows | 1 | 4,528,000 | 3,584,000 | 283 | 224 |
| Compile and install list walker | 9 | 557,876,000 | 399,684,000 | 3,874.14 | 2,775.58 |
| 100-iteration predicate loop | 60 | 443,424,000 | 123,904,000 | 461.90 | 129.07 |
| Compiled sum, 300 iterations | 30 | 444,804,000 | 137,832,000 | 926.67 | 287.15 |
| Build and count 300 conses | 30 | 486,676,000 | 160,148,000 | 1,013.91 | 333.64 |
| 300 calls to a compiled Lisp function | 30 | 516,440,000 | 204,296,000 | 1,075.92 | 425.62 |
| Interpreted sum, 300 iterations | 30 | 568,932,000 | 544,572,000 | 1,185.28 | 1,134.53 |
| Copy 4,096 preallocated characters | 30 | 8,096,000 | 7,512,000 | 16.87 | 15.65 |
| Robo Maze starter turn, seed 81 | 12 | 40,273,209 | 34,407,819 | 209.76 | 179.21 |
| Evolved turn, seed 81 | 12 | 56,532,226 | 41,063,782 | 294.44 | 213.87 |
| Train, seed 81 | 1 | 234,642,772 | 130,009,914 | 14,665.17 | 8,125.62 |
| Robo Maze starter turn, seed 217 | 12 | 40,309,940 | 33,662,664 | 209.95 | 175.33 |
| Evolved turn, seed 217 | 12 | 58,131,556 | 43,260,478 | 302.77 | 225.31 |
| Train, seed 217 | 1 | 270,569,630 | 142,968,814 | 16,910.60 | 8,935.55 |

Main originally took 455.00 and 609.42 ms for the early and late paced groups, 978 ms
for the queued burst, and 1,644 ms for Ctrl-N. The measurements above isolate the subsequent
runtime work from those initial editor gains. [Original editor comparison](emacs-interactive-editing.md)

The EMACS driver opens a 7,840-byte, 160-line file. Each paced action waits for the expected
hardware cursor, mode line and interrupt wait at 1 ms intervals. Burst input starts from a
restored editor-ready snapshot. The REPL drivers time Return through the expected result and
next prompt, polled every 4,000 clocks. The list walker is compiled nine times and its result
is checked after every definition. Each 30-call group starts from the same post-setup snapshot.
The game driver times each complete input-to-ready turn and verifies the 24 displayed states
and selected genome on each seed. Both images chose genome 9 on seed 81 and genome 12 on 217.
[Individual clock samples](lisp-runtime/timings.tsv)

## What saved time

* **Builtin calls.** A compiled caller already owns a rooted range of evaluated arguments. Common
  arithmetic operations, predicates, sequence and structure reads can consume that range directly. Builtins
  that need to signal an error still go through ordinary apply. In the earlier isolated test,
  direct slots alone cut the compiled sum from 927 to 358 ms and late typing from 334 to 273 ms.
  Direct vector and byte reads were particularly valuable in Robo Maze. [Call-path study](lisp-compiler-and-microcode.md)
* **Compiled tests and loops.** A guarded branch can consume EQ identity or the signed ordering of
  two tagged fixnums after evaluation of both operands. It saves creating a Lisp boolean, dispatching
  a named call and retesting the result against NIL. This applies to IF, COND clauses with bodies and
  the DOTIMES loop check. Lexical assignment and the loop-variable write also use fewer continuations.
  The shared helper still costs one transfer. [Matched predicate experiment](lisp-predicate-branches/README.md)
* **List traversal and microcode.** STACKROOM checks both native stack reserves. LIVEPAIR checks slot
  membership against the current world's bitmap once, including for unpinned arenas. A successful
  list advance can use both fields. LENGTH uses one validation per pair with cycle detection, and
  NTH validates the suffix even after it finds the requested element. The packaged compiler emits
  validated CAR/CDR reads where the live global binding and active arena permit them. The older
  two-field microcode prototype alone saved 5.27 ms per paced key and 36.14 ms per list-heavy
  compile on its original matched control. [Isolated helper experiment](lisp-live-pair/README.md)
* **Incremental marking.** Shading now computes the bitmap word and mask once for the live and
  epoch checks, and flips the epoch bit only for a live white slot. The prior integrated build
  entered the bitmap membership helper 10,311 times on its first insert. The final build entered
  it 2,805 times with the same 835 safe points. Immediate-value stores also avoid a shading call.
* **Interpreter frames.** New evaluation and application frames already have NIL-filled slots.
  Removing a second clear preserves the logical frames, rooted arguments and scheduler steps.
  Adding this change to the otherwise integrated image reduced the interpreted sum from 1,166.92
  to 1,134.53 ms. The same comparison for the compiled sum was 286.20 to 287.15 ms.

The compiler contains 90 CAR reads, 58 CDR reads and 63 predicate sites. EMACS contains 7, 7
and 42 respectively. The factory and evolution modules contain 18 and 5 predicate sites and
zero CAR or CDR reads. The compiler module grew from 187,568 to 200,976 bytes and the EMACS
module from 257,112 to 258,212 bytes. Robo Maze's board and
sensor code use vector and byte reads. Its turn and training improvements illustrate the reach
of the calling convention even when there are zero source-level CAR and CDR sites.
[Game experiment](robo-maze-lisp/README.md)

## What still consumes a key

| First paced insert | Editor-only | Final |
| --- | ---: | ---: |
| Native dispatcher entries | 770 | 759 |
| Native calls staged | 219 | 204 |
| Logical frames pushed | 227 | 121 |
| Cons allocations | 345 | 133 |
| Incremental GC slice entries | 952 | 835 |
| New collections started | 0 | 0 |

Each dispatcher safe point services the incremental collector. The original 952 entries came
from 833 in-quantum safe points and 119 end-of-quantum polls during a single key. Much of the
allocation came from call overhead. Of its 345 cons allocations, 339 built temporary argument lists.
The final key still did marking work from an existing collection. Removing a few polls would
change collection progress for every runnable process. Reducing the amount of work per poll
and the number of objects the program creates preserved the scheduler and collector budgets.

Across the first 12 final keys, 11,947 running PC samples put 10.0% in `lisp_gc_shade`, 7.0%
in `lisp_object_record`, 5.6% in `shade_region`, 4.7% in `lisp_pair` and 3.4% in the native
dispatcher itself. On seed-81 training, shading and object validation each held 6.2% of running
samples. Across the 30 interpreted sums, shading held 12.5%, pair validation 7.8%, the store
barrier 6.9% and frame allocation 4.5%. These are exclusive running-PC samples, so callers'
percentages exclude their callees.

I also measured an upper-bound experiment for three small Lisp wrappers on a private image.
Substituting the body of EM-TEXT, EM-POINT and EM-SIZE directly at their call sites reduced late
typing from 267.08 to 258.08 ms on the same earlier integrated runtime. This experiment skips
three replaceable bindings. Nine milliseconds per key is the observed opportunity before paying
for identity guards on that build. The shipped editor continues to call the current bindings.
The measurements favor cheaper validated object access and marking as general runtime targets.

## Interpreted builtin calls

A directly typed `(let ((s 0)) (dotimes (i 300 s) (setq s (+ s i))))` builds an evaluator
frame for each operand. At `c204e86` it also consed the two values into an argument list,
which the arithmetic builtin immediately traversed. Compiled code was already passing
those values in slots. Both paths now use the same checked primitive and fallback argument
builder. Interpreted calls stage up to three primary values in GC-traced slots, keep the
ordinary apply scheduling boundary and read the live function cell again at application.
A replacement function receives the values already evaluated. A type or arity mismatch
enters ordinary application with a proper argument list, including the debugger restart path.

| 300-iteration workload | Before clocks/run | Slot clocks/run | Before ms/run | Slot ms/run |
| --- | ---: | ---: | ---: | ---: |
| Interpreted sum | 18,152,400 | 15,663,867 | 1,134.53 | 978.99 |
| Compiled sum | 4,594,400 | 4,597,733 | 287.15 | 287.36 |
| Interpreted list build and length | 19,413,200 | 16,776,133 | 1,213.33 | 1,048.51 |

Each mean covers 30 warm invocations from Return to the expected result and next prompt,
polled every 4,000 guest clocks. The images used the same kernel, microcode, compiler cache
and benchmark disk contents with only `/BIN/LISP` replaced. Total interpreted clocks fell
from 544,572,000 to 469,916,000, a 13.7% reduction. The compiled control differed by
0.21 ms per run. Running the checked-in REPL driver against a normally repackaged disk
independently gave 978.93 ms interpreted and 287.35 ms compiled. Each sum returned 44850.
The list workload conses each loop index onto an accumulator and checks that its length is
300. It exercises argument staging when the builtin itself must allocate a pair.
[Individual guest timings](lisp-runtime/interpreter-slots.tsv)

| Function entries in the first warm interpreted sum | Before | Slot calls |
| --- | ---: | ---: |
| Generic builtin applications | 300 | 0 |
| Successful slot applications | 0 | 300 |
| Cons allocations | 1,226 | 626 |
| `lisp_take` list reads | 8,753 | 7,853 |
| `lisp_store` writes | 30,742 | 27,442 |
| Logical frame pushes | 1,205 | 1,205 |
| Source-list scan steps | 1,502 | 1,502 |
| Incremental GC slices | 5,723 | 5,723 |

The counts come from replaying each image's pre-Return snapshot to its measured prompt
clock with guest function-entry breakpoints. The saved return address at each allocation
identifies its caller. All 600 eliminated allocations came from building argument lists in
`routine_call`. There were zero new collector starts in either replay.

Across all 30 sums the profiler recorded 136,143 running PC samples before and 117,479
after. The largest exclusive shares after the change were `lisp_gc_shade` (12.4%),
`lisp_pair` (8.2%), `lisp_store` (7.2%) and `lisp_push_frame` (5.1%). The corresponding
baseline shares were 12.5%, 7.8%, 6.9% and 4.5%. The interpreter still traverses source
forms and repeatedly enters the evaluator. Each replay pushed 600 child evaluations for
the two operands of `+`, 300 for the right-hand side of `SETQ` and 300 sequence frames for
the loop body.

## Single-assignment SETQ

At `e651372`, interpreting `(setq s (+ s i))` copied the variable and value form into
two temporary cons cells every iteration. The first experiment retained the general list
scan and passed the validated form straight to the evaluator. The shipped version checks
two live cons cells, the terminating NIL and a bindable variable in one interpreter step.
It roots the variable in the assignment frame and pushes the ordinary evaluation frame for
the right-hand side. Longer and malformed forms go through the full validator.

| 300-iteration workload, mean ms at 16 MHz | Argument-slot baseline | Frame after general scan | Direct single assignment |
| --- | ---: | ---: | ---: |
| Interpreted sum | 978.99 | 812.25 | 722.81 |
| Interpreted list build and length | 1,048.51 | 877.98 | 787.80 |
| Interpreted two-assignment sum | 1,387.08 | 1,367.05 | 1,372.19 |
| Compiled sum | 287.36 | 276.28 | 276.25 |

Each column uses the same kernel, firmware, compiler cache and input. Only the Lisp
executable on the benchmark disk changes. The driver checks the result and prompt after
each of 30 warm runs. The interpreted sum fell from 15,663,867 to 11,564,933 clocks per
run, saving 256.18 ms (26.2%). The list workload returned 300 in every run. The compiled
and two-assignment controls also start after an interpreted warm-up, so their means include
changes in the heap and collector state at entry. The changed code runs in the interpreter’s
assignment frame.
[Individual guest timings](lisp-runtime/setq-timings.tsv)

Replaying the first warm sum reduced total cons allocations from 626 to 26. Calls to
`lisp_append_binding` fell from 301 to one, for the enclosing `LET`. Logical frame pushes
stayed at 1,205. List-scan steps fell from 1,502 to 902, and incremental GC slice entries
from 5,723 to 4,223. Across all 30 sums, 86,737 running PC samples put 10.5% in GC shading,
9.0% in pair validation, 7.1% in stores and 7.1% in frame allocation.

The packaged regression mutates the source variable during a yielding right-hand side
and verifies the original binding receives the primary value. It also checks empty and
sequential assignments, invalid targets, dotted tails and cycles, including rejection before
any right-hand-side side effect.

## Compiler lookup and growing work vectors

On `96a24fa`, the fifth list-walker compilation made 22 lexical-function lookups across
117 environment entries. None contained a local function. The compiler now remembers the
last environment it proved has no function bindings. Each compilation owns its cache.
Extending the lexical scope constructs a new environment, and an environment containing
local functions still resolves the nearest binding. Global calls retain live redefinition.

The compiler also used to allocate 4,096 block slots, 4,096 literal slots and 512 closure
template slots for every compilation. The list walker used 28, 12 and one respectively.
The work vectors now start at 128, 128 and 32 slots and double independently on demand.
The block vector grows when reserving a block so that forward references keep their indices.

| Compile and install, mean ms at 16 MHz | Baseline | Lookup only | Growth only | Both | Time saved |
| --- | ---: | ---: | ---: | ---: | ---: |
| Increment | 367.78 | 361.58 | 305.19 | 301.08 | 18.1% |
| Sum function | 1,956.50 | 1,870.11 | 1,707.81 | 1,640.53 | 16.1% |
| Lexically shadowed CAR | 939.75 | 928.44 | 833.92 | 826.92 | 12.0% |
| List walker | 2,779.81 | 2,452.58 | 2,473.53 | 2,192.64 | 21.1% |
| CONDITIONS.LSP | 12,199.70 | 10,381.15 | 11,436.10 | 9,788.20 | 19.8% |
| PRELUDE.LSP | 54,903.33 | 45,586.33 | 53,258.67 | 44,271.17 | 19.4% |

Each column uses the same guest executable, kernel and firmware with the corresponding
compiler source and compiled cache installed. Baseline is `96a24fa` and lookup only is
`68978f2`. Each workload begins at its image's post-startup snapshot. The driver times
Return through the expected result and next prompt, polling every 4,000 guest clocks.
The function means cover nine definitions each, CONDITIONS five builds and PRELUDE three.
Each trial invokes the installed code and checks the result outside the timed interval.
Replaying the first trial for each workload produced byte-identical modules across all
four images. PRELUDE used 541 blocks and 301 literals, growing both vectors multiple times.
[Individual guest clocks](lisp-runtime/compiler-workspace.tsv)

The packaged regression interleaves two compilations during macro expansion and checks
global macros, nested FLET, recursive LABELS and captured function references. A second
fixture compiles 33 closures in one module using 297 blocks and 165 literals. It invokes
closures from the beginning, middle and end after all three vectors grow.

The packaged native Lisp compiler rebuilt its complete source on the guest, installed
the result and rebuilt itself a second time. Both passes used 3,321 blocks and 1,688
literals and produced the same 205,028 bytes as the packaged compiler cache (SHA-256
`d28415bc0a6360c62d168879c279922c167d3c6155715151050a3149da33143a`). Each newly
installed compiler also compiled an increment function that returned 42 for input 41.

The combined column can be reproduced from the repository root with the packaged image.

```sh
make build/bench-emacs.img build/kernel.c32n build/native-stack-v6.c32u
odin build docs/research/lisp-live-pair/compile -collection:cons32=. -o:speed -out:build/compiler-workspace-bench
build/compiler-workspace-bench build/bench-emacs.img build/native-stack-v6.c32u workspace
```

## Reproduction and coverage

Run `python3 -B docs/research/lisp-runtime/measure.py` from the repository root. Use
`--checkout /path/to/checkout` to measure a separate revision with the same drivers.
The script uses the normal packaged images, writes clocks into `build/lisp-runtime-bench`
and checks the game transcript hashes. Host wall time and FPGA timing are outside this study.

The machine regressions exercise bitmap boundaries, stack thresholds, short stacks, bitmap
bus errors and in-flight snapshot replay. The packaged Lisp probes cover numeric limits,
wrong types, list cycles, lexical shadowing, operand side effects, redefinition during
argument evaluation, multiple values and saved function objects. The packaged EMACS editing
test defines GREET at Esc-:, binds Ctrl-T once, redefines GREET and verifies the same binding
inserts the new text. The collector's peer and bounded-slice regressions run in `make test`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
