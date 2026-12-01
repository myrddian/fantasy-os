#include "ssa_lower.h"

#include <string.h>

/*
 * The schedule of step 4's lowering (ssa_lower.h): per block, the steps the lowering writes, with
 * where each operand comes from and where each result goes. It is built once, before the dry run,
 * from the operations in block order and the plain temporaries of ssa_live_compute, and resolved
 * once the homes are chosen.
 */

/* 1 when operation o takes its second operand, a temporary, in place and its first pushed after
 * it: ssa_lower_settle_temps kept a reversible operation's second operand and not its first. */
static int is_reversed(const SsaFunc *f, const SsaOp *o)
{
    const char *temp = f->live->temp;

    return ssa_lower_reversible(o) && (o->args[0] < 0 || !temp[o->args[0]]) && o->args[1] >= 0 &&
           temp[o->args[1]];
}

/* How operation code takes its two operands reversed (SSA_ORDER_*). */
static int order_of(int code)
{
    switch (code) {
    case OP_ADD:
    case OP_AND:
    case OP_OR:
    case OP_XOR:
    case OP_EQ:
    case OP_MUL:
        return SSA_ORDER_SAME;
    case OP_LT:
    case OP_GT:
        return SSA_ORDER_FLIP;
    default:
        return SSA_ORDER_SWAP;
    }
}

/* The step of operation op, which comes in block order: its leading temporaries in place, the
 * other operands pushed, or a reversed operation's second operand in place and its first pushed. */
static void make_step(SsaFunc *f, SsaStep *s, int op)
{
    const SsaOp *o = &f->ops[op];
    int lead = ssa_alloc_leading(f, o);
    int rev = is_reversed(f, o);
    int k;

    s->op = op;
    s->nuses = o->nargs;
    s->uses = arena_alloc(&f->arena, sizeof *s->uses * (size_t)(o->nargs > 0 ? o->nargs : 1));
    for (k = 0; k < o->nargs; k++) {
        s->uses[k].value = o->args[rev ? 1 - k : k];
        s->uses[k].src = (char)(k < lead || (rev && k == 0) ? SSA_SRC_STACK : SSA_SRC_HOME);
    }
    s->order = (char)(rev ? order_of(o->code) : SSA_ORDER_SAME);
    s->emit = (char)ssa_alloc_emitted(o);
    if (!s->emit || o->nres == 0) {
        s->result = SSA_RES_NONE;
    } else {
        s->result = (char)(f->live->temp[op] ? SSA_RES_STACK : SSA_RES_POP);
    }
}

void ssa_sched_build(SsaFunc *f, SsaAlloc *a)
{
    int k;
    int i;

    a->sched = arena_alloc(&f->arena, sizeof *a->sched * (size_t)(f->nblocks + 1));
    memset(a->sched, 0, sizeof *a->sched * (size_t)(f->nblocks + 1));
    for (k = 0; k < f->nrpo; k++) {
        int b = f->rpo[k];
        const SsaBlock *block = &f->blocks[b];
        SsaSched *s = &a->sched[b];

        s->n = block->nops;
        s->steps = arena_alloc(&f->arena, sizeof *s->steps * (size_t)(block->nops + 1));
        for (i = 0; i < block->nops; i++) {
            make_step(f, &s->steps[i], block->ops[i]);
        }
        s->copy = ssa_alloc_copy_at(f, b);
    }
}

int ssa_sched_source(const SsaFunc *f, const SsaAlloc *a, int v)
{
    if (v < 0 || v == f->undef) {
        return SSA_SRC_ZERO;
    }
    if (ssa_lower_is_constant(&f->ops[v]) || a->home[v] == SSA_HOME_REMAKE) {
        return SSA_SRC_REMAKE;
    }
    if (a->home[v] == SSA_HOME_SLOT) {
        return SSA_SRC_SLOT;
    }
    return a->home[v] == SSA_HOME_FRAME ? SSA_SRC_FRAME : SSA_SRC_HOME;
}

/* Where the result of operation op goes when it leaves the stack. */
static int result_of(const SsaAlloc *a, int op)
{
    if (a->home[op] == SSA_HOME_SLOT) {
        return SSA_RES_SLOT;
    }
    return a->home[op] == SSA_HOME_FRAME ? SSA_RES_FRAME : SSA_RES_DROP;
}

void ssa_sched_resolve(const SsaFunc *f, SsaAlloc *a)
{
    int b;
    int j;
    int k;

    for (b = 0; b < f->nblocks; b++) {
        for (j = 0; j < a->sched[b].n; j++) {
            SsaStep *s = &a->sched[b].steps[j];

            for (k = 0; k < s->nuses; k++) {
                if (s->uses[k].src != SSA_SRC_STACK) {
                    s->uses[k].src = (char)ssa_sched_source(f, a, s->uses[k].value);
                }
            }
            if (a->home[s->op] == SSA_HOME_REMAKE) {
                s->emit = 0;
                s->result = SSA_RES_NONE;
            } else if (s->result != SSA_RES_NONE && s->result != SSA_RES_STACK) {
                s->result = (char)result_of(a, s->op);
            }
        }
    }
}

const SsaStep *ssa_sched_find(const SsaFunc *f, const SsaAlloc *a, int op)
{
    const SsaSched *sc = &a->sched[f->ops[op].block];
    int j;

    for (j = 0; j < sc->n && sc->steps[j].op != op; j++) {
    }
    return j < sc->n ? &sc->steps[j] : NULL;
}

int ssa_sched_stacked(const SsaStep *s)
{
    int k = 0;

    while (s != NULL && k < s->nuses && s->uses[k].src == SSA_SRC_STACK) {
        k++;
    }
    return k;
}
