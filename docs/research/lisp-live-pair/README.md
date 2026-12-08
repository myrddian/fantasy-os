<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# A checked cons read on the 16 MHz CONS-32 guest

A boot-loaded microprogram sped up the packaged EMACS editor by **5.27 ms per paced key** and a list-heavy guest Lisp compile by **36.14 ms per definition**. Teaching the Lisp compiler to emit the existing native CAR and CDR instructions had a larger effect on compilation and a smaller effect on typing.

## Measurements

Both comparisons use the cycle-counted simulator at 16,000 clocks per millisecond and revision `4379071`. Each row shows the mean for one action. The first pair of rows substitutes the implementation of `lisp_take` at the same address. The second pair enables compiler specialization while holding the guest executables, microprogram and fast helper fixed.

| Change | Guest action | Before (ms) | After (ms) | Clocks saved | Time saved |
| --- | --- | ---: | ---: | ---: | ---: |
| Checked pair read | Paced insertion, 60 keys | 334.93 | 329.67 | 84,267 | 5.27 ms |
| Checked pair read | Compile list walker, 9 definitions | 3,853.61 | 3,817.47 | 578,222 | 36.14 ms |
| Guarded CAR/CDR emission | Paced insertion, 60 keys | 329.60 | 327.70 | 30,400 | 1.90 ms |
| Guarded CAR/CDR emission | Compile list walker, 9 definitions | 3,818.33 | 3,729.94 | 1,414,222 | 88.39 ms |

For the helper alone, inserts 49–60 averaged 332.92 ms before and 329.58 ms after. Twelve queued letters took 945 ms and 934 ms **in total**. On the previously profiled experimental runtime with the other assists enabled, substituting this same helper saved 64,267 clocks per paced key (4.02 ms) and 391,556 per compile (24.47 ms). An earlier disk build with identical guarded compiler cache and LISP executable measured a compiler-specialization saving of 96.58 ms per definition. The table uses the fresh reproduction build throughout.

EMACS opened a 7,840-byte, 160-line file. Each paced key was delivered after the previous redisplay completed. The driver checked the hardware cursor, mode line and interrupt-wait state every 16,000 clocks. The queued trial restored the ready editor snapshot. The compile driver timed Return through the printed function name and next REPL prompt, polling every 4,000 clocks. It compiled the same DEFUN nine times, including eight redefinitions, and verified the returned dotted-pair/list result after every compile. The timed interval includes the reader, compiler, installation and REPL response. See the [timing samples](measurements.tsv) and [compile workload](compile/main.odin).

## What the microprogram saves

The existing helper already calls `lisp_pair` once, reads its two words, and stores the results through two GC barriers. The experimental selector takes the current world's arena base, high-water mark, live bitmap and candidate value on the data stack. It checks alignment, tag, bounds and bitmap membership, then issues two normal bus reads. The caller gets the head, tail and a success flag. The caller still performs both barrier stores and preserves the original store order when an output aliases the source cdr. The bitmap and both reads still cost guest clocks. See the [microprogram](live-pair.uasm) and [native caller](take.s32).

| Exact entry-to-return replay | Live pairs | Rejections | Current helper clocks | Prototype helper clocks | Clocks saved inside helper |
| --- | ---: | ---: | ---: | ---: | ---: |
| First paced insert | 915 | 152 | 641,635 | 549,147 | 92,488 |
| First compile | 6,284 | 545 | 3,852,052 | 3,250,240 | 601,812 |

On the first insert, a success saved about 100 clocks and a rejection saved 7. The whole key improved from 416 ms to 410 ms. The original helper occupied about 9.6% of that key's clocks. Its frequency explains why optimizing it is measurable, and its share sets a ceiling on how much typing latency it can remove. In the first implementation the guest compiler spilled operands and results through a full native frame. That version averaged 336.47 ms per key. Keeping the arguments and both results on the native data stack made the difference.

## What the Lisp compiler emits

Previously a compiled call to a globally named CAR or CDR used the ordinary named-call bridge. Runtime list traversal also frequently reads both fields inside `lisp_take`, independently of which opcodes the Lisp compiler emits. The [compiler experiment](guarded-compiler.patch) specializes a one-argument global CAR or CDR. The guard runs after argument evaluation and checks the live function binding and eligibility for an arena read. It handles NIL and falls back through the normal call path for a replacement function or an ineligible argument. Local functions keep their lexical binding.

| Exact native instructions executed | Old CAR / CDR | Guarded CAR / CDR |
| --- | ---: | ---: |
| First paced insert | 0 / 0 | 2 / 2 |
| Compiling the first list walker definition | 0 / 0 | 291 / 62 |
| Running the compiled walker on three elements | 0 / 0 | 2 / 2 |

The guarded compiler cache contains 86 CAR and 56 CDR sites. The packaged EMACS module contains seven of each. The compiler timing includes bypassing ordinary call machinery at eligible sites. It does not estimate the isolated latency of a raw CAR or CDR. Larger generated modules also have a cost. In these images the compiler cache grew from 187,568 to 191,152 bytes and editor launch rose from 11,040 to 11,083 ms.

## Reproduction and checks

From the repository root run `PYTHONDONTWRITEBYTECODE=1 python3 docs/research/lisp-live-pair/reproduce.py`. The script builds a private control store and four disk images under `build/live-pair-reproduction`. The reference image has the original compiler-generated helper body relocated into the same space as the fast caller. Both use the same calling convention and barrier targets. The control store uses reserved v6 selector 20 in these experimental images. A production ISA allocation and FPGA timing are outside this measurement.

The runner includes 16 instruction-boundary fixtures with mid-instruction snapshot replay and guest Lisp checks for NIL, dotted pairs, type conditions, lexical shadowing, redefinition during argument evaluation, and a captured original function. Additional tests on the measured images exercised six output-alias and rejection cases and rejected two malformed compiled modules. The packaged editor editing suite, Lisp conditions suite and REPL loop suite passed on the guarded image. In EMACS, Esc : defined GREET to insert A, bound Ctrl-T to the symbol, then redefined GREET to insert B. The two presses produced AB with the original binding.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
