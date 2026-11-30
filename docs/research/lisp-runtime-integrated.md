# Packaged Lisp runtime performance at 16 MHz

On the packaged EMACS, paced inserts 49–60 took **257.75 ms per key**, saving 1,216,000
guest clocks per key over the editor-only revision. A compiled 300-iteration sum ran in
287 ms. The same sum in the REPL interpreter took 1,135 ms. Robo Maze trained its champion
45% faster on seed 81 and 47% faster on seed 217. The editor, compiler, game and player
pilot all ran their Lisp source through the normal packaged environment.

## Guest clock measurements

The before column is the packaged editor at `4379071`, which already contains the undo
and redisplay fixes on top of main `5529400`. The after column adds the runtime, Lisp
compiler and stock firmware changes. Each clock is a simulator guest clock. Divide by
16,000 for milliseconds. Clock columns are totals across the listed actions.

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
For interpreter work, the next comparison is bypassing temporary argument lists for ordinary
primitive calls while preserving the interpreted call frame and debugger restarts.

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
