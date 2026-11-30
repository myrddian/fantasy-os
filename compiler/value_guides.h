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
 * 65 words outside its deep-recursion test. 48 is the REPL's figure less the result word, rounded
 * to the setting benched: from 0 to 32 it changes no code, at 48 a few library functions. */
#ifndef VALUE_ENTRY_DEPTH
#define VALUE_ENTRY_DEPTH 48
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
