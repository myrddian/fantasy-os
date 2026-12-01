#include "ssa_sink.h"

#include "ssa_lower.h"

#include <string.h>

/*
 * Sinking before step 4 (ssa_sink.h). The tree walker writes p++ as p + 4 before the access that
 * reads p, so in SSA form the new value is made while the old one is still live, the two
 * interfere, and the back edge copies the new value into the old one's home. Moving the increment
 * to just after the old value's last use in the block ends that interference.
 *
 * Legality comes from the SSA form alone. The operation is pure: arithmetic that ssa_fold folds,
 * no division (which traps), no memory state in or out (ssa_memory.c), so no load, store or call
 * orders it. Its operands are constants, parameters or values of other blocks: each is defined
 * before it, so still dominates it where it lands, and no value made in the block that it would
 * take as a plain stack temporary is left behind (a constant is written again at its use). It
 * moves later within its own block, past no operation that uses it, so it still dominates every
 * use. It moves past no call, no fresh or device access, no ENTER or LEAVE and no branch, so the
 * order of the operations that have effects is unchanged, and it stays before the exit copy.
 */

/* An operation that may move: pure arithmetic that cannot trap. */
static int sinks(const SsaOp *op)
{
    int arity = ssa_fold_arity(op->code);

    if (op->effect || op->nres != 1 || op->mem_in >= 0 || op->mem_out >= 0 || arity == 0 ||
        op->nargs != arity) {
        return 0;
    }
    return op->code != OP_DIV && op->code != OP_MOD && op->code != OP_DIVU && op->code != OP_MODU;
}

/* 1 when operand v of an operation of block b is no temporary made in b: no value, a constant, a
 * parameter, or a value of another block. */
static int leaf(const SsaFunc *f, int b, int v)
{
    const SsaOp *op;

    if (v < 0 || v == f->undef) {
        return 1;
    }
    op = &f->ops[v];
    return op->block != b || !ssa_lower_is_insn_value(op) || ssa_lower_is_constant(op);
}

/* An operation nothing moves past: a call, a fresh or device access, the frame's edges, a branch. */
static int barrier(const SsaOp *op)
{
    if (op->effect || op->access == ACCESS_FRESH || op->access == ACCESS_DEVICE) {
        return 1;
    }
    switch (op->code) {
    case OP_CALL:
    case OP_CALLI:
    case OP_ENTER:
    case OP_LEAVE:
    case OP_JMP:
    case OP_JZ:
    case OP_JMPI:
    case OP_RET: return 1;
    default: return 0;
    }
}

static int reads(const SsaOp *op, int v)
{
    int k;

    for (k = 0; k < op->nargs; k++) {
        if (op->args[k] == v) {
            return 1;
        }
    }
    return 0;
}

/* Moves operation x, passed to parameter q, after the last operation of its block that reads q,
 * when that is legal. Returns 1 when it moved. */
static int sink_one(SsaFunc *f, int x, int q)
{
    const SsaOp *op = &f->ops[x];
    SsaBlock *block = &f->blocks[op->block];
    int last = -1;
    int i;
    int k;

    if (!sinks(op)) {
        return 0;
    }
    for (k = 0; k < op->nargs; k++) {
        if (!leaf(f, op->block, op->args[k])) {
            return 0;
        }
    }
    for (i = 0; i < block->nops && block->ops[i] != x; i++) {
    }
    for (k = i + 1; k < block->nops; k++) {
        last = reads(&f->ops[block->ops[k]], q) ? k : last;
    }
    if (last < 0) {
        return 0;
    }
    for (k = i + 1; k <= last; k++) {
        if (barrier(&f->ops[block->ops[k]]) || reads(&f->ops[block->ops[k]], x)) {
            return 0;
        }
    }
    memmove(block->ops + i, block->ops + i + 1, sizeof *block->ops * (size_t)(last - i));
    block->ops[last] = x;
    return 1;
}

int ssa_sink(SsaFunc *f)
{
    int moved = 0;
    int r;
    int j;
    int k;

    for (r = 0; r < f->nrpo; r++) {
        const SsaBlock *block = &f->blocks[f->rpo[r]];

        for (j = 0; j < block->nparams; j++) {
            int q = block->params[j];

            if (!ssa_lower_is_var_param(&f->ops[q])) {
                continue;
            }
            for (k = 0; k < block->npreds; k++) {
                int p = block->preds[k];
                int x = f->rpo_index[p] >= 0 ? ssa_lower_passed(f, p, f->rpo[r], q) : -1;

                if (x >= 0 && x != f->undef && x < f->nops) {
                    moved += sink_one(f, x, q);
                }
            }
        }
    }
    return moved;
}
