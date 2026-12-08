/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_VALUE_GUIDES_H
#define CONS32_COMPILER_VALUE_GUIDES_H

#include "value_model.h"

/*
 * The guides (value_guides.c): the one policy that decides, for each value the model knows, whether
 * a later use takes a held copy or re-makes or reloads the value, and whether holding it is worth
 * a slot. The budget itself, 12 slots within depth 62, is the stack-locals pass's. The policy is
 * kept apart from the model so that later passes, such as an inliner or shuffle reduction, can ask
 * it the same questions.
 */

/* The stack words a function's callers have in use when it starts, added to its own depth when
 * the guides ask whether a held value still fits the 64-entry buffer. Measured as the logical
 * data-stack depth on return from each call (docs/research/perf-log.md, "cons32cc phase 2, step
 * 1"): median 51 over the 404,008 calls of the Lisp REPL form, the one run that passes the buffer
 * (15.5 % of its dispatches deeper than 64); 33 on boot, 37 in the loader's DUEL check, 16 in the
 * console bench, which never pass it. `make bench-stacks` puts the task slots' data peaks at 50 to
 * 65 words outside its deep-recursion test. The REPL median less one result word is 50. Of the
 * settings swept (0, 16, 32, 48), 48 is closest; only it changes any library code. */
#ifndef VALUE_ENTRY_DEPTH
#define VALUE_ENTRY_DEPTH 48
#endif

/* The same for the SSA path's step 4 (ssa_cost.c, ssa_alloc_calls.c), where the 64 entries are a
 * register file: a function may use as many positions as fit above these words and its own peak
 * of temporaries, up to SSA_REG_CAP, and a value live across a call is charged for the spills the
 * callee's words would cause above them. Measured as VALUE_ENTRY_DEPTH is, the median logical
 * depth on return from a call less the result word, on boot under step 4: 31 (DUEL 35, console
 * 17, the REPL 62, its recursion). A sweep at a cap of 12 (docs/research/perf-log.md, "cons32cc
 * phase 2, step 4b") kept it: 26, boot's figure once step 4b runs, gains 0.3 % on the loader and
 * the console but loses 2.7 % on the REPL, whose spills triple; 36 to 48 cut the REPL's spills to
 * almost none but put so many values in the frame that it loses 6.6 to 16 %. VALUE_ENTRY_DEPTH stays
 * the old path's, measured on its code. */
#ifndef VALUE_SSA_ENTRY_DEPTH
#define VALUE_SSA_ENTRY_DEPTH 31
#endif

/* The data-stack words a call adds, its arguments included, when the callee's are not known: a
 * CALLI, or a function not lowered by step 4 before the caller, which includes every callee
 * defined later in the unit or in another one. The median Symbol.stack_need of the 6,953 function
 * lowerings of a CONS32CC_SSA=1 build (p10 5, p90 34, at most 59), with the unknown callees in
 * them counted at 16; a sweep of 16, 23 and 32 kept it (perf log, step 4b, fix round 1). */
#ifndef VALUE_CALLEE_DEPTH
#define VALUE_CALLEE_DEPTH 23
#endif

/* The share, in eighths, of a spill and a fill that the SSA path charges a word held across a call
 * to a callee whose words are not known (a CALLI, or a callee step 4 has not lowered before the
 * caller) where VALUE_CALLEE_DEPTH words would pass the buffer above the callers' expected words
 * (ssa_alloc_calls.c). Known callees that pass it, and calls of a function to itself, are charged
 * in full. A sweep (docs/research/perf-log.md, "task R2, fix round 1") of 0, 1 and 2 kept 1: the
 * three are within 2 K clocks on the four fixed-end workloads, and 1 spills the fewest REPL and
 * console entries. */
#ifndef SSA_CALL_SPILL_EIGHTHS
#define SSA_CALL_SPILL_EIGHTHS 1
#endif

/* The SSA path's soft cap on one function's positions, whatever the budget allows: headroom for
 * the interrupt handlers that push on the interrupted task's stack, for callees, and for the
 * buffer a task switch saves. From a sweep of 8, 12, 16, 24, 32 and no cap on boot, the REPL, the
 * loader, DUEL and the console bench (perf log, step 4b): every cap matches the best within the
 * ±1.5 % rule (8 is 1.3 % slower on the REPL), and 12 to no cap are within 0.05 % of each other.
 * 12 was chosen for fewer spills, 2,933 on the REPL against 8's 3,093 (ruling R14). */
#ifndef SSA_REG_CAP
#define SSA_REG_CAP 12
#endif

/* The entries of the on-chip data stack (spec/isa/native-v6.md). */
#define VALUE_STACK_ENTRIES 64

/* The clocks of an instruction as the stack-locals pass leaves it, from the codegen study. */
int32_t guide_clocks(const Insn *in);

/* Whether a value of class cls may be held at all. Constants are re-pushed, fresh and device
 * reads are never held, and an address or a load is held only when a use would save clocks. */
int guide_holdable(ValueClass cls, const Insn *last);

/* What holding a value costs, at the loop weight of its first copy: DUP and PUT there, LIT 0 and
 * DROP to open and close its slot, and a LIT 0 and a PUT for each of the lost locals the
 * stack-locals pass would otherwise have opened for free with their first store. */
int32_t guide_hold_cost(int weight, int lost);

/* What one use saves by taking the held copy, one PICK, instead of running the instructions from
 * start to end again, at the use's loop weight. A use past branches conditional branches after
 * the first copy runs on only some of the paths through it, so it counts half for each. */
int32_t guide_use_saving(const Insn *code, int start, int end, int weight, int branches);

/* What one more held temporary costs once it pushes the function past the stack buffer: the
 * function's static depth in words, the entry words its callers leave and the temporaries held
 * with this one, against VALUE_STACK_ENTRIES. Each word past the end of the buffer is spilled and
 * refilled, 6 clocks as measured, and the charge is 0 while it fits. */
int32_t guide_depth_charge(int entry, int depth, int held);

/* Adds two benefits, capped so that a heavily weighted group cannot overflow. */
int32_t guide_add(int32_t total, int32_t more);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
