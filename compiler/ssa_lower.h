#ifndef CONS32_COMPILER_SSA_LOWER_H
#define CONS32_COMPILER_SSA_LOWER_H

#include "ssa.h"

/* The state of step 2's lowering (ssa_lower_naive.c), shared with its plan of where each value
 * lives (ssa_lower_plan.c). Everything is in the arena of the SsaFunc. */
typedef struct SsaLower {
    SsaFunc *f;
    int *uses;      /* per value: its uses, by operations and by successors' parameters */
    int *left;      /* per value: the loads still to come */
    char *cross;    /* per value: used outside its block or passed to a block parameter */
    char *temp;     /* per value: kept on the stack from its definition to its one use */
    int *slot;      /* per value: its frame slot, or -1 */
    int *pslot;     /* per block parameter: the slot its predecessors store, or -1 */
    int *mark;      /* per value: 1 + the last block that passes it to a successor */
    int *pool;      /* the free slots of values that live within one block */
    int npool;
    int nslots;
    uint32_t frame; /* the frame bytes below which the slots lie */
    int *stack;     /* scratch for ssa_lower_settle_temps */
    Insn *out;      /* the new code, with room for all of it */
    int n;
    int enter;      /* the index in out of the ENTER, or -1 */
} SsaLower;

/* A stack word or variable parameter of a block, rather than the memory state's. */
int ssa_lower_is_var_param(const SsaOp *op);
/* A constant (LIT), which is written again at each use instead of being kept. */
int ssa_lower_is_constant(const SsaOp *op);
/* A value defined by an instruction, rather than a parameter, SSA_UNDEF or SSA_MEMORY. */
int ssa_lower_is_insn_value(const SsaOp *op);
/* The value that block b passes to parameter p of its successor s. */
int ssa_lower_passed(const SsaFunc *f, int b, int s, int p);

/* Allocates the state for f. ssa_lower_count_uses then counts every value's uses and marks the
 * candidates to stay on the stack. */
void ssa_lower_setup(SsaLower *lo, SsaFunc *f);
void ssa_lower_count_uses(SsaLower *lo);
/* Settles which values of block b stay on the stack: a candidate in temp (per value) that is not
 * on top in operand order when its one use comes is cleared, to go to a slot instead. stack is
 * scratch with room for every value. Step 2's lowering and step 4's liveness (ssa_live.c) share
 * it, so both agree on which values are expression-shaped. */
void ssa_lower_settle_temps(const SsaFunc *f, char *temp, int *stack, int b);
/* Makes each label a pass gave a block (ssa_cfg_insert_block) a symbol of im, and points the jumps
 * to it there. */
void ssa_lower_bind_labels(SsaFunc *f, Image *im);
/* The position in block b of the last operation whose value b passes to a successor, or -1. */
int ssa_lower_last_passed(SsaLower *lo, int b);

#endif
