<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# SSA against the normal path, re-measured after R0 to R5, 2026-12-01

This repeats the measurements of [the SSA study](ssa-study-2026-12-01.md) on c669459, after the
review-driven tasks R0 to R5. It compares the SSA path with the normal path now, with the study,
and with each prediction of the review (`.superpowers/sdd/2026-11-30-compiler-ssa/fable-review.md`).
Nothing in the compiler, the ISA or the microcode was changed.

- **SSA** is a build with `CONS32CC_SSA=1`. Since the study it has gained bounds checks and one
  schedule per block (R0), operand order and the function peephole before the lift (R1), the
  repriced call charge (R2), tree-order emission (R3), sinking and coalescing (R4), and half-word
  order with pads off the loop path (R5).
- **Normal** is the same sources built with `CONS32CC_SSA=0`. R5's half-word order applies to it
  too.

## Summary

**The SSA path is now faster than the normal path on every fixed-end workload.** At the study it
was slower on all of them. Guest clocks are exact and every run reproduces to the clock.

| Workload | Normal | SSA | SSA vs normal now | At the study |
| --- | ---: | ---: | ---: | ---: |
| Boot: loader bench, power-on to the first check | 12,753,122 | 12,529,652 | −1.8 % | +9.0 % |
| Loader: DUEL `elf_parse` | 5,528,386 | 5,450,020 | −1.4 % | +5.4 % |
| Lisp REPL bench form | 31,139,987 | 30,039,984 | −3.5 % (range −3.1 to −3.8 %) | +1.6 % |
| Guest CC compiling `/SRC/T/hello.c` | 67,429,719 | 66,779,111 | −1.0 % | +3.3 % |
| **Four fixed-end workloads** | **116,851,214** | **114,798,767** | **−1.76 %** | **+3.5 %** |
| Console bench, 43 rows | | | geomean −0.3 % (18 faster, 12 slower) | +1.1 % |
| DUEL frames 300–330 and 450–480, program work | | | +0.6 % and +0.2 % | +1.6 % and +1.4 % |
| DUEL frames, the same calls priced per call | | | −1.1 % to −2.8 % | |

- **The REPL range.** Over 29 boot delays, 15 boot-stage sizes and 11 kernel and Lisp runtime
  layouts on each path, the SSA path is 3.1 to 3.8 % faster. None of these moved the REPL by more
  than 1.4 %. The ±6 % swing that R5 found does reproduce with R5's own slow image: the extra
  clocks are collector work. In that window the collector runs 10.5 % more slices and 15 % more
  mark steps for the same form. Where the collector stands when Return is pressed decides how
  much of a cycle falls inside the window. Today's two builds do nearly the same collector work
  (4,907 slices on normal, 4,959 on SSA), so the −3.5 % is not flattered by it. Section 6 has the
  data.
- **Static mix.** The SSA path's extra text has fallen from +13.5 % to +5.4 % over all programs,
  and its extra instructions from +17.2 % to +7.6 %. The review's two warnings have eased:
  - LIBGFX's static estimate is 1.058, down from 1.164 at the study.
  - DUEL's is 1.101, down from 1.175.
  - The estimator itself overstates the SSA path. It never counted a long-form back edge as a
    loop, and the normal path needs long back edges more often. Counting them gives 1.017 for
    LIBGFX and 1.037 for DUEL.
  - The dynamic DUEL frames agree with the corrected figures, not the old ones.
- **Spills.** Two of the five windows still spill more on SSA than on normal:
  - REPL: 4,274 against 4,766 on normal.
  - Study console run: 42,749 against 41,437 (+3.2 %).
  - Console bench window: 289 against 203.
  - Boot: 39 against 49.
  - Guest CC: 538 against 577.

  **Every spill in the two console windows is the `SPILL` in `Schedule`**, which writes the
  outgoing task's buffered entries to RAM at a context switch. None of them is a buffer overflow.
  The count is the depth that tasks hold when they switch. Of the study console run's +1,312
  entries, `TaskSleep` gives +4,851. It holds four words under its call to `Schedule` against two
  on the normal path: the pieces of its `ms / 10` expansion that GVN shares keep their slots until
  the return, though they are dead at the call. Then `save_copy` gives −2,036 and `step` −1,964.
  With `kernel/sched.c` alone compiled on the normal path, the run flushes 37,881 entries, 8.6 %
  fewer than the normal path.

  The console bench window measures a fixed 60 M clocks, not a fixed amount of work. The faster
  SSA build fits 34 context switches into it against 29 on normal. Per switch it flushes 8.5
  entries against 7.0.
- **R4 is not what raised the console run.** Without R4 the study console run flushes 44,985
  entries, more than with it. The console window falls to 215 mostly because only 27 switches
  fit into the window (7.96 entries a switch against 8.50).
- **Interrupt path.** `seq_tick` now costs the same on both paths: 176 clocks a call each, where
  the study measured +8 %. `tick` is still +7.6 % (157 to 169 clocks): it writes `LIT.long &ticks`
  four times where the normal path keeps the address on the stack. The timer's expiry lateness is
  45 and 46 clocks against 38 and 39, down from 63 and 64 at the study. The masked spans and the
  trap stack are within their bounds (section 6).

**The review's predictions** (rows marked "estimate" in the review were not measured there):

| Item | Predicted | Measured | Held? |
| --- | --- | --- | --- |
| Verdict after items 1–5 | 1.1 to 1.5 % faster than normal | 1.76 % faster | Yes, slightly better |
| 0, checks and one schedule (R0) | 0, enabler | 0; 555 objects byte-identical | Yes |
| 1a, operand order (R1) | 1.8 M | 1.49 M | Mostly |
| 2, peephole before the lift (R1) | 0.5 M | 1.37 M | Better: the peephole brought more than the compare folds |
| 3, call charge (R2) | 0.8–0.9 M; about 28 M on the console run | 0.43 M; 6.0 M | No: `save_copy` still has frame words (+8.9 M on the console run) |
| 3, spills rise toward 26 K on the REPL | | 3,697 at R2, 4,274 now, below normal | The warning did not come true |
| 1b, tree order (R3) | +0.8 M; 17–35 % of the extra text | 1.08 M; 42 % | Better |
| 4, sinking and coalescing (R4) | 0.6 M | 0.98 M | Better |
| 5, long literals (R5) | 0.3 M | 0.29 M, by half-word order and pads; held literals dropped | In clocks only. An odd `LIT.long` costs about 1 clock more, not 2 |
| Load time from smaller code | 0.6–0.8 M | CC load +1.77 M → +0.35 M against normal; boot now faster | Better |
| Static warning, LIBGFX +16 %, DUEL +17.5 % | Re-run it | 1.058 and 1.101; 1.017 and 1.037 counting long back edges | Eased; frames show −1.1 to −2.8 % on the same calls |
| Risk 7, interrupt path | Items 1 and 3 return it | `seq_tick` 0 %, `tick` +7.6 %, lateness 45 against 38 | Partly |
| 6–8, branch sense, block-local values, closing by last use | 1.3–2.8 M, hypotheses | Not built. `LIT 0; EQ; JZ` is 1.16 M on SSA; immediate reuse 1.84 M | Open |

## Method

The method is the study's, with these changes. Scratchpad paths are relative to
`/private/tmp/claude-501/-Users-enzoreyes-fantasy-os/3aa3c6e8-fd48-4cf2-8e33-92f91817dfcd/scratchpad/`.

- **Builds.** Two clean `git archive` exports of c669459, `r6/ssa` and `r6/normal`, built with the
  study's target list.
- **The profiler.** `r6/vmprof4` is the study's `vmprof3` plus a per-address count of the entries
  each dispatch spilled and filled (`ROWS.sp`). Its clocks equal `vmprof3`'s and R5's final figures
  to the clock.
- **Context switches.** `r6/vmprof5` adds a shadow call stack per return-stack base. At each
  `SPILL` it charges the flushed entries, top down, to the frames that hold them.
- **Attribution.** `r6/attrib2.py` is `attrib.py` with spill columns. `r6/percall.py` gives entries
  and clocks per function, and `r6/flushmap.py` maps flushed entries to functions.
- **Spill windows.** All five come from `vmprof4`, as `vmprof2` measured them before:
  - REPL form;
  - study console run, phase 1 to halt;
  - console bench window, the first 60 M clocks of `kernel-console-bench.c32n`;
  - boot window, the first 16 M clocks of `kernel.c32n` with `system.img`;
  - guest CC.

  `vmprof4` reproduces R5's spill counts to within 7 entries (REPL 4,274 against 4,281).

  To repeat the fixed-work console measurement, run `make bench-console` and read the
  `phase 1 through halt` line. The clock starts when the guest writes the phase-1 marker and
  stops on halt. It covers all 43 phases and the setup between them. The tool
  counts a buffer entry leaving or arriving on the edge that completes its bus transfer.
  Ordinary stack instructions and task-context writes retire on separate edges.
  On the normal image this gives 1,052,957,220 clocks, 40,338 entries spilled and 40,317
  filled. The historical profiler also counted 1,099 apparent spills on retiring `WRCTX`
  instructions as the task's stack pointer changed. It includes the edge that writes the phase
  marker and one observation after halt when the clock had already stopped. Its fixed-work
  fill count agrees exactly.
  [Stack buffer and bus timing](../../spec/microarchitecture/processor-v1.md#bus-unit-and-timing)
- **DUEL program work** is the DUEL, LIBGFX and LIBSND functions without the study's seven poll
  functions. The list was recovered from the study's own figures by subset sum; it matches all
  three windows to the clock. Three helpers that the poll loops call more often on a faster build
  are also left out: `gfx_scene_idle`, `gfx_irq_save` and `gfx_irq_restore`. "The same calls
  priced per call" multiplies the normal path's entries into each function by the SSA path's
  clocks per entry. It compares equal work when the two paths draw different things in a window.
- **Static mix.** `r6/static2.py` is the study's `static.py`. With `LONG_BACK=1` it also counts a
  long-form `JMP` or `JZ` whose target lies inside its own function before it as a loop. Each table
  gives both, and the study's objects were re-run through it for comparison. The 88 test programs
  are the study's list; 93 now exist, and adding the five new ones changes nothing reported here.
- **REPL layouts.** `r6/stages/` adds a delay loop of 1,000 to 25,000 iterations to the boot
  stage, with the same code size for every count, and a fine sweep of 1,001 to 1,016. It also adds
  an uncalled function of 0 to 32 stores, which changes only the stage's size. `r6/lay2/` prepends
  an uncalled function of 1 to 13 stores to `kernel/args.c` or `system/lisp/argument_plan.c`, and
  rebuilds the kernel and the REPL image.
- **R4 variants** (`r6/nosink`, `nocoal`, `nor4`) are HEAD with `ssa_sink` not called, with no copy
  coalesced, or both. The hybrid `r6/hyb` is the SSA build with `kernel/sched.c`'s object from the
  normal build.

## 1. Instructions and clocks by group

**Boot (loader bench, power-on to the first check)**

| Group | Normal insns | SSA insns | Normal clocks | SSA clocks | Delta clocks |
| --- | ---: | ---: | ---: | ---: | ---: |
| Stack shuffles | 2,440,234 | 2,564,169 | 2,633,145 | 2,670,314 | +37,169 |
| LIT short | 1,232,320 | 1,181,404 | 1,351,807 | 1,203,894 | −147,913 |
| LIT.long | 122,083 | 119,147 | 156,901 | 185,273 | +28,372 |
| LDL/STL/LEAL | 45,282 | 38,549 | 153,564 | 141,730 | −11,834 |
| Loads | 460,147 | 430,973 | 1,909,078 | 1,821,591 | −87,487 |
| Stores | 225,770 | 226,444 | 873,760 | 787,574 | −86,186 |
| CALL/CALLI/RET | 72,922 | 71,818 | 530,052 | 515,782 | −14,270 |
| ENTER/LEAVE | 16,434 | 14,859 | 180,790 | 163,463 | −17,327 |
| JMP/JZ/JMPI | 716,178 | 719,306 | 2,306,681 | 2,283,052 | −23,629 |
| ALU | 1,594,828 | 1,532,699 | 2,545,303 | 2,644,940 | +99,637 |
| **Total** | **6,927,429** | **6,900,599** | **12,753,122** | **12,529,652** | **−223,470 (−1.8 %)** |

At the study the SSA path ran 19.7 % more instructions at boot. It now runs 0.4 % fewer.

**Loader: DUEL `elf_parse`.** 2,756,043 against 2,617,931 instructions; 5,528,386 against
5,450,020 clocks (−1.4 %). Shuffles −18 K, short `LIT`s −59 K, branches −51 K and calls −26 K
clocks. Frame operations are +33 K and ALU +78 K.

**Lisp REPL bench form**

| Group | Normal insns | SSA insns | Normal clocks | SSA clocks | Delta clocks |
| --- | ---: | ---: | ---: | ---: | ---: |
| Stack shuffles | 5,333,977 | 5,464,936 | 6,266,771 | 6,587,608 | +320,837 |
| LIT short | 3,273,494 | 2,690,717 | 3,552,185 | 2,841,320 | −710,865 |
| LIT.long | 267,935 | 249,713 | 423,842 | 368,664 | −55,178 |
| LDL/STL/LEAL | 46,674 | 161,723 | 159,509 | 654,002 | +494,493 |
| Loads | 1,141,036 | 1,019,553 | 3,977,818 | 3,464,549 | −513,269 |
| CALL/CALLI/RET | 807,118 | 809,849 | 5,891,668 | 5,924,143 | +32,475 |
| ENTER/LEAVE | 46,650 | 41,466 | 513,181 | 456,153 | −57,028 |
| JMP/JZ/JMPI | 1,181,188 | 1,101,403 | 4,622,347 | 4,329,735 | −292,612 |
| ALU | 3,128,387 | 2,865,003 | 4,772,326 | 4,462,657 | −309,669 |
| **Total** | **15,512,034** | **14,690,942** | **31,139,987** | **30,039,984** | **−1,100,003 (−3.5 %)** |

The extra shuffle clocks were +1.51 M at the study and are now +0.32 M. Frame words are still
+0.49 M (+0.75 M at the study), mostly `quantum` (287 K of frame clocks on SSA, none on normal)
and `lisp_list_scan_step` (125 K against 15 K).

**Guest CC (load and compile).** 26,840,015 against 26,766,802 instructions; 67,429,719 against
66,779,111 clocks (−1.0 %).

- Shuffles are +0.73 M, against +3.28 M at the study.
- Loads are −0.79 M and branches −0.44 M.
- The compiler itself is −2.2 % (46.46 M to 45.45 M).
- The kernel is +0.35 M (20.95 M to 21.31 M), mostly loading CC's 6.1 % longer text. At the study
  the kernel was +1.77 M.

**Console bench, phase 1 to halt.** The total is +0.9 % (1,052,957,222 to 1,062,557,349), but
waits make up most of the run:

- Without `WAITIRQ` and `spinning_borrower`, which only waits, the run is 872,863,378 against
  879,618,627 (+0.77 %).
- `next_tick` polls `TimeMs` until the tick moves. Its loop runs 60 % more often on SSA because
  `TimeMs` is a frameless leaf there, 13 clocks a call against 36. So `next_tick` is +11.3 M and
  `TimeMs` −10.8 M.
- The one large real loss is `save_copy`, +8.9 M (+41 %; it was +16.5 M at the study). `step`,
  its callee, is known when `save_copy` is lowered. With R2's call charge, `step`'s recorded stack
  need puts `to`, `from`, `words`, `n` and `&h->refused` in the frame. The loop then runs 12 frame
  operations an iteration where the normal path runs 6.
- The console bench's own rows give a geometric mean of 0.997. The rows bounded by sleeps step by
  a tick as before.

**DUEL frames 360–390** are vblank-bound at 8.0 M clocks on both paths. `ENTER`/`LEAVE` are
−356 K, as frameless helpers such as `sched_current`, `TaskId` and `gfx_access` show. Frame words
are +98 K. Program work is in section 5.

## 2. Where the time goes, by function

Exact per-function clocks, SSA minus normal (`r6/fdiff.py`, raw in `r6/out/*/W.fn`):

| Workload | Largest SSA losses | Largest SSA gains |
| --- | --- | --- |
| Boot | `walk` +68 K, `memcpy` +43 K, `check_symbols` +5 K | `memset` −181 K, `elf_text_long` −30 K, `signed_byte` −28 K, `check_relocations` −21 K |
| `elf_parse` | `walk` +65 K, `check_symbols` +9 K, `elf_text_start` +5 K | `elf_text_long` −77 K, `signed_byte` −34 K, `text_relocation` −16 K |
| REPL | `shade_region` +165 K, `quantum` +140 K, `lisp_list_scan_step` +69 K | `lisp_gc_shade` −743 K, `lisp_object_record` −166 K, `lisp_frame_begin` −123 K, `lisp_pair` −119 K |
| Guest CC | kernel `walk` +424 K, `lx_peek_at` +116 K, `forward` +62 K, `check_relocations` +58 K | `lx_peek` −250 K, `reserve` −192 K, `cons32_scalar_copy` −186 K, `matches` −162 K |
| Console run | `next_tick` +11.3 M (poll), `save_copy` +8.9 M, `tick_in` +0.3 M, `vcon_write` +0.3 M | `TimeMs` −10.8 M, `step` −1.4 M, `info_block` −0.3 M, `bench_put_at` −0.3 M |

- Several of the study's worst functions are now gains: `lisp_frame_begin` (+90 K then),
  `memset` (+91 K then), `memcpy` (+408 K then, +43 K now) and `strcmp` (+262 K then, −91 K now).
- The REPL has 159 functions gaining and 74 losing, where the study had 93 and 144.
- `walk` is still the loader's largest loss, though smaller than at the study.
- `quantum` still keeps the two LICM hoists in frame words. The review's LICM profit test
  (item 9) was not built.

## 3. The patterns

The study's pattern figures (`patterns.py`), exact over the located code of the four fixed-end
workloads, in clocks:

| Pattern | Study, sum of deltas | Now, normal | Now, SSA | Sum of deltas now |
| --- | ---: | ---: | ---: | ---: |
| `PUT` then `PICK` at once | +2,516 K | 1,062 K | 1,363 K | +301 K |
| Shuffles before a `JMP` (edge copies) | +915 K | 755 K | 972 K | +217 K |
| `LDL`/`STL`/`LEAL` | +872 K | 2,982 K | 3,612 K | +631 K |
| `LIT 1; XOR` or `LIT 0; EQ` before `JZ` | +527 K | 2,286 K | 2,245 K | −41 K |
| `LIT.long` at an odd half-word (2 each) | +418 K | 395 K | 418 K | +24 K |
| `DROP`s before `RET`/`LEAVE` | +318 K | 2,878 K | 2,861 K | −18 K |
| `ENTER`/`LEAVE` | +4 K | 5,557 K | 5,402 K | −155 K |
| Opening `LIT 0` at entry | −476 K | 938 K | 459 K | −478 K |
| All shuffles | +6,179 K | 19,815 K | 20,882 K | +1,067 K |

The review's classifier (`fable/cls.py`) over the same four workloads gives these, normal and
then SSA:

- inversions with a slot leaf: 156 K and 362 K;
- inversions with a constant leaf: 27 K and 8 K. The study had 2.62 M of inversions on SSA;
- a multi-use value used at once (`PUT n; PICK n-1`): 30 K and 1,839 K. The normal path's form of
  it, `DUP; PUT`, is 947 K and 73 K;
- `LIT 0; EQ; JZ`: 1,186 K and 1,161 K.

The SSA path's remaining excess is frame words (+0.63 M), the immediate reuse of a value that has
more than one use (item 7, not built), and edge copies (+0.22 M). Executed `NOP`s are 5,256 on the
SSA path against 4,084 on normal, down from 72 K in the study's compile alone.

## 4. The static mix across the system

Columns are as in the study. The study's two estimates are given first, then today's.

| Program | `.text` normal | `.text` SSA (study) | `.text` SSA now | Shuffles per useful op N / S | Frame ops N / S | Static estimate S/N, study / now | Counting long back edges, study / now | Functions SSA wins / loses / ties |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| kernel | 88,978 | 98,204 | 91,872 (+3.3 %) | 0.42 / 0.55 | 1,924 / 2,015 | 1.049 / 1.036 | 1.103 / 1.042 | 309 / 379 / 142 |
| libc | 6,194 | 7,064 | 6,524 (+5.3 %) | 0.68 / 0.84 | 115 / 115 | 1.065 / 1.020 | 1.065 / 1.020 | 25 / 31 / 7 |
| LIBGFX | 45,246 | 49,726 | 47,018 (+3.9 %) | 0.44 / 0.61 | 1,211 / 1,394 | 1.164 / 1.058 | 1.135 / 1.017 | 100 / 153 / 40 |
| LIBSND | 33,428 | 36,414 | 34,366 (+2.8 %) | 0.43 / 0.62 | 562 / 649 | 1.073 / 1.033 | 1.071 / 1.032 | 88 / 128 / 29 |
| Lisp runtime (`LISP.o`) | 128,462 | 153,680 | 138,912 (+8.1 %) | 0.49 / 0.69 | 3,890 / 6,525 | 1.200 / 1.119 | 1.245 / 1.162 | 153 / 532 / 61 |
| DUEL | 100,898 | 111,108 | 104,756 (+3.8 %) | 0.44 / 0.61 | 2,494 / 2,961 | 1.175 / 1.101 | 1.114 / 1.037 | 243 / 357 / 83 |
| ROBOLISP | 231,618 | 267,708 | 246,224 (+6.3 %) | 0.46 / 0.66 | 6,522 / 9,701 | 1.191 / 1.113 | 1.192 / 1.112 | 388 / 904 / 148 |
| SHELL | 8,990 | 10,248 | 9,532 (+6.0 %) | 0.44 / 0.67 | 225 / 271 | 1.103 / 1.130 | 1.115 / 1.057 | 19 / 31 / 6 |
| Tools (28 objects) | 195,564 | 231,594 | 212,322 (+8.6 %) | 0.49 / 0.71 | 5,266 / 8,213 | 1.146 / 1.124 | 1.122 / 1.068 | 232 / 911 / 165 |
| CC (self-build) | 240,398 | 260,688 | 255,016 (+6.1 %) | 0.49 / 0.70 | 2,460 / 4,835 | 1.045 / 1.063 | 1.108 / 1.014 | 505 / 738 / 114 |
| `tests/compiler/programs` (88) | 89,392 | 88,682 | 86,068 (−3.7 %) | 0.28 / 0.33 | 1,712 / 1,628 | 1.009 / 0.976 | 1.021 / 0.989 | 287 / 154 / 188 |

CC's normal text grew from 229,574 to 240,398 bytes with the compiler's own sources. Over all
programs, instruction counts by group, normal against SSA:

| Group | Normal | SSA | Change | At the study |
| --- | ---: | ---: | ---: | ---: |
| Shuffles | 145,569 | 190,693 | +31 % | +57 % |
| Frame operations | 21,065 | 29,558 | +40 % | +64 % |
| `ENTER`/`LEAVE` | 5,316 | 8,749 | +65 % | +78 % |
| Branches | 48,425 | 39,048 | −19 % | −19 % |
| Short `LIT`s | 90,073 | 81,173 | −10 % | −7 % |
| Loads | 32,643 | 29,930 | −8 % | −9 % |
| All | 491,252 | 528,711 | +7.6 % | +17.2 % |

**About the static estimate.**

- **Long back edges.** The estimator weights each instruction 8 per enclosing loop, up to 4096.
  It never counted a long-form back edge as a loop. The normal path needs the long form for a
  loop body over 256 bytes, which the SSA path's shorter code often avoids. DUEL's `kickoff` and
  `soccer_series` were 865 and 873 on normal against 5,652 and 8,028 on SSA, only because of that.
  Counting long back edges lowers LIBGFX from 1.058 to 1.017 and DUEL from 1.101 to 1.037.
- **No execution weights.** The estimate weights by loop depth, not by what runs. `LISP.o` stays
  at 1.12 to 1.16, while the REPL runs 3.5 % faster. Cold functions with deep loops dominate the
  figure: `lisp_restart_invoke`, `package_vector` and `collect_specials`.
- **Alignment.** One function's estimate moves with its half-word alignment: `glyph_masked` is
  +1,444 in DUEL and −2,443 in ROBOLISP with the same code.

Treat the static estimate as a code-size indicator, not a speed forecast. The SSA path still has
more frame operations and `ENTER`/`LEAVE` statically, from frameful functions that the normal path
keeps on the stack (`quantum`, `save_copy`).

## 5. DUEL frames

| Window | Program work, study's definition: normal / SSA | Without the poll helpers too | At the study, same | Same calls priced per call |
| --- | ---: | ---: | ---: | ---: |
| Frames 300–330 | 1,450,610 / 1,478,484 (+1.9 %) | 1,102,080 / 1,108,509 (+0.6 %) | +1.6 % | −1.1 % |
| Frames 360–390 | 2,387,807 / 2,947,714 (+23.4 %) | 2,118,553 / 2,694,076 (+27.2 %) | −25.3 % | −2.8 % |
| Frames 450–480 | 1,373,428 / 1,397,615 (+1.8 %) | 1,020,810 / 1,023,151 (+0.2 %) | +1.4 % | −1.4 % |

- The 360 window now catches the SSA build drawing more text than the normal one; at the study
  it was the other way round. The SSA build makes 1.6 times as many `atlas_word` calls there. Per
  call, `atlas_word` is 368 clocks against 397 and `glyph_expand` 85 against 101. That window
  measures the game's phase, not the code.
- The poll helpers `gfx_scene_idle`, `gfx_irq_save` and `gfx_irq_restore` run 11.6 % more calls
  on SSA in the steady windows (4,741 against 4,248), because the rest of the frame finishes
  sooner. Without them the steady windows are within 0.6 %.
- Priced on the same calls, the SSA path is 1.1 to 2.8 % cheaper.

## 6. Determinism

| Window | Spills / fills N | Spills / fills S | Spill stall clocks N / S | Longest IE-low span N / S | Data stack median / peak N / S |
| --- | ---: | ---: | ---: | ---: | ---: |
| Boot (loader bench) | 13 / 0 | 11 / 0 | 0 / 0 | 3,183 / 3,069 | 20 / 51, 14 / 44 |
| `elf_parse` | 0 / 0 | 0 / 0 | 0 / 0 | 1,642 / 1,562 | 36 / 57, 33 / 44 |
| **REPL form** | 4,766 / 4,755 | 4,274 / 4,271 | 29,113 / 26,547 | 6,703 / 6,542 | 54 / 140, 49 / 113 |
| **Study console run** | 41,437 / 40,317 | 42,749 / 41,748 | 203,574 / 210,339 | 7,022 / 6,548 | 16 / 69, 16 / 71 |
| **Console bench window** (60 M) | 203 / 173 | 289 / 256 | 467 / 682 | | |
| **Boot window** (16 M) | 49 / 28 | 39 / 23 | 130 / 102 | | |
| **Guest CC** | 577 / 584 | 538 / 537 | 3,288 / 3,095 | 64,872 / 64,587 | 54 / 185, 55 / 192 |
| DUEL frames 360–390 | 1,019 / 896 | 1,702 / 1,565 | 5,021 / 4,215 | 4,315 / 4,002 | 20 / 67, 23 / 74 |
| DUEL frames 300 and 450 | 0 | 0 | 0 | | |

The five windows the owner tracks are in bold. Against the study, SSA spills have risen in both
the REPL (2,729 then) and the console run (38,402 then). R2 moved values from the frame back onto
the stack and R3 pushes leaves early. The REPL is still below the normal path.

**Where the spills come from** (`vmprof4` per address, `vmprof5` per frame):

- **Console windows: all in `Schedule`.** Every spilled entry in the study console run and the
  console bench window is moved by the one `SPILL` in `Schedule`. The context switch writes the
  outgoing task's buffered entries to RAM before it reads the next task's context. So the count is
  the switches times the words the outgoing task holds in the buffer. It does not measure
  overflow, and it is deterministic for given code and input.

  | Console run, flushed entries by holder | Normal | SSA | Change |
  | --- | ---: | ---: | ---: |
  | `TaskSleep` | 223 | 5,074 | +4,851 |
  | `WaitFrame` | 266 | 536 | +270 |
  | `sched_interrupt` | 2,212 | 2,338 | +126 |
  | `save_copy` | 17,676 | 15,640 | −2,036 |
  | `step` (graphics save) | 1,964 | 0 | −1,964 |
  | All | 41,437 | 42,749 | +1,312 |

  - `TaskSleep` computes `ms / MS_PER_TICK` and `ms % MS_PER_TICK`. GVN shares the
    multiply-shift expansion, and the shared pieces keep their slots until the return: four words
    under the call to `Schedule` against two on the normal path. Those words are dead at the call.
  - `save_copy` and `step` hold fewer words on SSA, `save_copy` because its values live in the
    frame instead.
  - In the console bench window, the extra entries are held by `cons32_putc` (39 to 65),
    `bench_resizes` (26 to 45), `printer` (1 to 16) and `Schedule` (58 to 67).
  - The window is 60 M clocks, not a fixed amount of work. The SSA build reaches 34 switches in it
    against 29, 8.5 entries a switch against 7.0. In the console run, a fixed amount of work, it
    is 7.74 against 7.53.
- **REPL: deep recursion in the collector.** These are true overflow spills.
  - `shade_region` +811 and `lisp_gc_shade` +331 spill more on SSA.
  - `lisp_header_region` −1,781 spills less.
- **Guest CC and boot: fewer on SSA.** `find_root` −80 and `fs_check_buffer` −30; `strcmp` +24 and
  `transfer` +24.
- **DUEL frames 360–390:** 274 context switches against 186, because the window draws more. The
  extra entries are held by `BlitWait` (92 to 408), `gfx_run` and `Schedule`.

**Other measures.**

- **Interrupts off.** In the console bench the longest masked span is 6,548 on SSA (`hold save,
  1 page`) against 6,189 on normal (`6-key burst over graphics`). The bound is 8,295. At the study
  it was 6,220 against 6,426. The SSA figure has been 6,548 since R5 (R4 6,239).
- **Kernel timing test**, both runs:

  | Measure | Normal | SSA |
  | --- | ---: | ---: |
  | Masked wake | 6,237 / 6,290 | 6,185 / 6,189 |
  | Expiry lateness | 38 / 39 | 45 / 46 |
  | Return | 4,186 / 4,188 | 4,094 / 4,599 |

  The SSA path's second return, 4,599, is 505 clocks above its first. On normal the two runs are
  2 apart.
- **Trap stack.** The test kernel's trap data stack peaks at 29 words on SSA against 33, and the
  console bench's at 18 against 22.
- **Interrupt path**, clocks per call in the console run:

  | Function | Normal | SSA | Change |
  | --- | ---: | ---: | ---: |
  | `seq_tick` | 176 | 176 | 0 % |
  | `tick` | 157 | 169 | +7.6 % |
  | `sched_interrupt` | 358 | 359 | +0.1 % |
  | `frame_interrupt` | 40.3 | 42.1 | +4.5 % |
  | `sched_preempt` | 30.6 | 25.0 | −18.5 % |
  | `input_interrupt` | 49 | 25 | −49 % |

- **Other REPL forms.** The summing loop is −3.8 % (33.50 M to 32.24 M) and 100 two-element lists
  `(cons (list i i) a)` −2.8 % (13.36 M to 12.99 M). Spills are 2,961 against 4,211 and 2,568
  against 2,701.
- **The REPL's layout sensitivity.**

  | Variation (each on both paths) | Normal clocks | SSA clocks | SSA vs normal |
  | --- | ---: | ---: | ---: |
  | Boot delay loop, 1,000 to 25,000 iterations in 13 steps | 31.16 M to 31.57 M | 30.06 M to 30.49 M | −3.42 to −3.52 % |
  | Boot delay loop, 1,001 to 1,016 iterations | 31,157,761 to 31,158,219 | 30,059,982 to 30,059,990 | −3.52 % |
  | Boot-stage size, +0 to +320 bytes | 31,139,987 or 31,209,996 | 30,039,986 or 30,039,990 | −3.53 to −3.75 % |
  | Kernel or Lisp runtime layout, 11 pads | 31,109,940 to 31,139,999 | 30,039,984 to 30,128,647 | −3.15 to −3.53 % |
  | R5's slow image (`r5/kd.c32n`) | | 31,289,988 | |

  - Each 1,000 iterations of boot delay add about 17 K clocks to the form, alike on both paths.
    Why a later start costs the form more was not chased.
  - None of the boot-stage or layout changes reproduces R5's ±6 %. R5's slow image does: its
    window holds 12.87 M collector clocks against 11.73 M (+9.7 %), and the rest is within
    0.6 %. That is 520 more `lisp_gc_slice` calls and 1,177 more `mark_step` calls for the same
    form.
  - The collector is driven by allocation debt and runs a slice at each safe point. How far it has
    gone when Return is pressed decides how much of a cycle falls into the window.
  - R5's slow image has a different kernel object (held literals across the kernel), not only a
    different boot stage. That is the likelier cause. This is an explanation from counts: the
    collector's state at Return was not read directly.
  - A REPL figure is safe to compare when the two windows do about the same collector work. Today
    that is 4,907 slices against 4,959.

## 7. The cost model, checked again

The study's model (`model2.py`), unchanged, against today's runs:

| Workload | Normal measured | Model | Error | SSA measured | Model | Error | Measured delta | Model delta |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Boot | 12,753,122 | 12,970,881 | +1.7 % | 12,529,652 | 12,768,200 | +1.9 % | −223,470 | −202,681 |
| `elf_parse` | 5,528,386 | 5,551,002 | +0.4 % | 5,450,020 | 5,350,920 | −1.8 % | −78,366 | −200,083 |
| REPL | 31,139,987 | 31,176,958 | +0.1 % | 30,039,984 | 30,011,372 | −0.1 % | −1,100,003 | −1,165,586 |
| Compile | 67,429,719 | 67,741,498 | +0.5 % | 66,775,058 | 66,965,164 | +0.3 % | −654,661 | −776,334 |
| Console busy | 925,233,885 | 906,092,436 | −2.1 % | 933,815,060 | 914,242,341 | −2.1 % | +8,581,175 | +8,149,905 |

The model still fits within 2 %. It overstates the odd `LIT.long` penalty, which R5 measured at
about 1 clock, not 2, and so it misses `elf_parse`'s SSA figure by 1.8 %.

## Decisions for the owner

**1. R4 and the console windows.** Spills are buffer entries; "per switch" is entries per
context switch:

| Tree | Four workloads | vs normal | REPL | Console run (per switch) | Console window (switches, per switch) | Boot | CC |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Normal | 116,851,214 | | 4,766 | 41,437 (7.53) | 203 (29, 7.00) | 49 | 577 |
| **SSA, HEAD (R4 kept)** | 114,798,767 | −1.76 % | 4,274 | 42,749 (7.74) | 289 (34, 8.50) | 39 | 538 |
| No sinking | 115,754,883 | −0.94 % | 4,344 | 42,845 (7.76) | 259 (31, 8.35) | 39 | 557 |
| No coalescing | 115,076,218 | −1.52 % | 4,286 | 45,136 (8.13) | 246 (30, 8.20) | 39 | 547 |
| No R4 | 116,033,278 | −0.70 % | 4,386 | 44,985 (8.10) | 215 (27, 7.96) | 39 | 546 |
| HEAD, `sched.c` on the normal path | | | | **37,881** (6.80) | 279 (34, 8.21) | | |

- **A. Keep R4 (recommended).** It is worth 1.24 M clocks (1.06 %) on the four workloads. It
  lowers the fixed-work console run's spills: 42,749 against 44,985 without it. Its effect in the
  60 M window is +0.5 entries a switch, about 18 entries in that window. The console run's
  remaining excess over normal is +1,312 entries, about 6.8 K stall clocks in 1.06 G.
- **B. Limit R4.** Turning off sinking or coalescing costs 0.28 to 0.96 M. None of the variants
  brings the console run below normal, and turning off coalescing raises it to 45,136. No
  measured limit of R4 buys fewer spills.
- **C. Per-function choice of the fewer-spill path.** The measured case for this is
  `kernel/sched.c` (`TaskSleep`), not R4. Compiling that one file on the normal path drops the
  console run to 37,881, 8.6 % under the normal path. A compiler rule would do the same without a
  per-function switch: drop slots that are dead at a call before the call. That is the review's
  item 8, closing by last use, applied at calls. It is not built, and its gain on the other
  windows is not measured.
- **D. Change the metric.** The 60 M console window counts more context switches when the code is
  faster (34 against 29). Track the console run, a fixed amount of work, or entries per switch
  instead, and keep the window only as a cross-check.

**2. `save_copy` and the call charge.** R2 left `save_copy` with five frame words, because its
callee `step` is known and its recorded need trips the charge. That is +8.9 M on the console
run. The row it belongs to is bounded by sleeps, so the bench does not show it. The review's
"charge only when the callee's own need overflows" (model 1) lost 0.7 M on the REPL in R2's sweep.
Options:

- leave it;
- make an exception for loops whose call is the only thing in the loop that is deep;
- take `save_copy` from the normal path under a per-function choice (decision 1C).

**3. The interrupt path's gate.** The review asked that the default flip be gated on `seq_tick`
and the timer's lateness. `seq_tick` is now even with the normal path, but `tick` is +7.6 % and
lateness is 45 against 38 clocks. `tick` remakes `LIT.long &ticks` at each use. Keeping one
long-literal address on the stack across calls in a function with no loop was not part of R5's
held literals, which were dropped for raising spills. Decide whether 7 clocks of lateness blocks
the flip, or whether a narrow "hold an address used three or more times" rule should be tried
first.

**4. Next steps from the review.** Items 6 to 8 remain unbuilt:

- branch sense: `LIT 0; EQ; JZ` is 1.16 M clocks on SSA;
- block-local multi-use values: the immediate reuse figure is 1.84 M;
- closing by last use: closing drops are 2.86 M.

The LICM profit test (item 9) would help `quantum` (+140 K on the REPL). Item 8 at calls also
answers decision 1C.

## Files

These are in the scratchpad and not committed (`r6/`):

- `vmprof4/` and `vmprof5/` are the profilers. `bench.sh`, `bench2.sh`, `attr.sh`, `static.sh`
  and `lay.sh` run the measurements.
- `attrib2.py`, `percall.py`, `flushmap.py`, `fdiff.py`, `spdiff.py`, `gcsplit.py`, `static2.py`,
  `sdis.py`, `tables.py` and `model2.py` do the analysis.
- Raw outputs are in `out/` (`out5/` for the context-switch runs), `pat/`, `stages/`, `lay2/` and
  `kd/`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
