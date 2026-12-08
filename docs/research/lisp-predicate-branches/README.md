<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Guarded EQ and fixnum less-than in conditionals

A stock v6 guest executing a 100-iteration compiled Lisp loop spent **461.77 ms per call** using ordinary named comparisons. Giving EQ and two-argument fixnum < a direct path to the selected continuation reduced that to **357.16 ms**. On the previously optimized argument-slot runtime, the incremental saving was **13.98 ms per call** using the runtime's cached builtin identity.

## What changed

The experimental Lisp compiler recognizes two-argument EQ and < at an IF test or a COND clause with a separate body. It leaves predicate values used as data, test-only COND clauses, local functions, and other arities on their usual paths. It evaluates the operands once into rooted argument slots. One shared native helper checks the live function cell after operand evaluation, checks both fixnum tags for <, compares, then selects the true or false continuation directly. Ordered comparison of the signed, already-tagged words preserves fixnum order. A fallback entry calls the live function on the same operands and tests its primary return value normally. The existing continuation machinery handles scheduling. These experimental tail bridge IDs are 26 and 27.

The shared helper contains native EQ, signed LT and conditional jumps. The C32M caller still makes one transfer to that helper. This experiment measures avoiding ordinary named dispatch, the Lisp boolean result slot and its separate NIL-test entry. It does not measure inlining the native comparison at the C32M call site. The simpler guard verifies the builtin name; the second version can use a previously resolved builtin-table entry after checking the current function cell. A cold or mismatched cache takes the ordinary path.

## 16 MHz guest timings

Each row compares old and new Lisp modules on identical guest executables and firmware. The controls differ between rows. A loop timing covers Return through the expected 150 result and next prompt, with 4,000-clock polling, averaged over 60 consecutive calls. Each call evaluates the two eligible predicates 150 times in total. The EMACS benchmark measures 60 individually paced inserts through completed redisplay on the usual 7,840-byte file.

| Runtime and guard | Loop before | Loop after | Paced key before | Paced key after |
| --- | ---: | ---: | ---: | ---: |
| Original builtin call path, name guard | 461.77 ms | 357.16 ms | 334.98 ms | 332.65 ms |
| Direct argument slots, name guard | 175.41 ms | 170.56 ms | 272.98 ms | 271.78 ms |
| Direct argument slots, cached identity guard | 175.20 ms | 161.22 ms | 273.38 ms | 272.08 ms |

A breakpoint replay of the original-path loop's first invocation counted 452 ordinary named-call helper entries before and 302 after. The new EQ and < helpers ran 50 and 100 times. Lisp dispatcher entries went from 1,666 to 1,516. Individual repetitions vary with incremental collection. These are deterministic workload means, not constant per-instruction latencies.

With the original call path and name guard, seed-81 Robo Maze training took 14.671 s before and 14.642 s after. The starter turn mean was 212.61 to 211.44 ms and the evolved turn mean 288.88 to 286.38 ms. Both runs chose genome 9 and matched the 24-turn state transcript. The compiler produced four eligible EQ sites in FACTORY and none in EVOLVE. EMACS had three EQ and five < sites. The specialization expands the compiled modules because each eligible site retains its ordinary call and branch for fallback. EMACS launch was 84 ms slower in this matched comparison.

## Verification

The guest cases check signed fixnum limits and equal operands, object identity on distinct and shared lists, a type condition, local shadowing, and multiple values returned from a chosen branch. Two already compiled predicates observe new global definitions of < and EQ installed while an operand is evaluated. Effects during argument evaluation establish that the left and right operands ran once in order. The replacement functions return a non-NIL symbol, exercising the fallback truth test.

Run `python3 -B docs/research/lisp-predicate-branches/reproduce.py` at revision `4379071`. Add `--maze` to include Robo Maze. All experimental executables, compiler modules, and disks are built privately. [Clock samples](measurements.tsv) · [Compiler and runtime patch](guarded.patch) · [Cached guard patch relative to the direct-slot runtime](cached-predicate.patch)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
