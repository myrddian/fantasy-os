#ifndef CONS32_COMPILER_SSA_HOLD_H
#define CONS32_COMPILER_SSA_HOLD_H

#include "ssa.h"

/* ssa_hold.c: before step 4's liveness, gives each loop that reads a literal needing a LIT.long one
 * copy of it, made in the loop's preheader (ssa_loop_preheader) and marked held, which its uses in
 * the loop's own blocks read instead. A held literal is a value like any other: ssa_cost_choose
 * keeps it in a slot when the PICKs pay for the slot, and otherwise it is written again at each use
 * as a constant is (SSA_HOME_REMAKE). Inner loops come first, so each copy lives across the
 * innermost loop that reads it. Returns the copies made. */
int ssa_hold_literals(SsaFunc *f);

#endif
