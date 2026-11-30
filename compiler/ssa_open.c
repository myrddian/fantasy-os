#include "ssa_lower.h"

#include <string.h>

/*
 * Opening the slot positions (docs/adr/0034-stack-resident-locals.md, "Opening"). The positions
 * above the arguments do not exist until they are opened, bottom-up. Rather than a LIT 0 for each
 * at entry, the entry opens them as it goes: at each point where it has no temporaries, it looks at
 * the stretch of code up to the next such point. When that stretch ends by storing a value to the
 * next position to open, with nothing else on the stack, the store goes and the value becomes the
 * position. Any position the stretch reaches below that, or that it needs at all otherwise, is
 * opened first with LIT 0, at the point where nothing is above.
 *
 * The same goes on in the entry's region: each block whose only predecessor is in the region,
 * comes after it and takes no parameter starts with what that predecessor left open, so an early
 * return there drops only those. A block of the region with a successor outside it opens the rest
 * before its exit copy. When the copy is at a point with no temporaries (a JMP or a fall-through),
 * the parameter that lives at each next position is pushed there from its source instead of a
 * LIT 0 and a PUT. The region's blocks each have one predecessor, so what is open at each is
 * known, and a value opens its position before any other use of it. An entry that a jump reaches
 * again (a loop to the top of the function) opens them all at once.
 */

/* Opens positions with LIT 0 up to, not including, top. Needs no temporaries. */
static void open_to(SsaEmit *e, int top)
{
    while (e->open < top) {
        ssa_emit(e, OP_LIT, 0);
        e->open++;
    }
}

/* Marks the entry's region (above) in e->region and makes room for what each block leaves open. */
static void find_region(SsaEmit *e)
{
    SsaFunc *f = e->f;
    int b;

    e->region = arena_alloc(&f->arena, (size_t)f->nblocks + 1);
    e->open_out = arena_alloc(&f->arena, sizeof *e->open_out * (size_t)(f->nblocks + 1));
    memset(e->region, 0, (size_t)f->nblocks + 1);
    e->region[0] = f->blocks[0].npreds == 0;
    for (b = 1; b < f->nblocks; b++) {
        const SsaBlock *block = &f->blocks[b];
        int p = block->npreds == 1 ? block->preds[0] : -1;
        const SsaBlock *pred = p >= 0 ? &f->blocks[p] : NULL;
        int last = pred != NULL && pred->nops > 0 ? f->ops[pred->ops[pred->nops - 1]].code : -1;

        e->region[b] = (char)(p >= 0 && p < b && e->region[p] && block->nparams == 0 &&
                              f->rpo_index[b] >= 0 && last != OP_JMPI);
    }
    e->placed = arena_alloc(&f->arena, (size_t)f->nops + 1);
    memset(e->placed, 0, (size_t)f->nops + 1);
}

void ssa_open_start(SsaEmit *e)
{
    const SsaFunc *f = e->f;

    e->open = f->arg_words;
    e->elide = -1;
    find_region(e);
    if (!e->region[0]) {
        open_to(e, e->a->nslots);
    }
}

void ssa_open_enter(SsaEmit *e, int b)
{
    const SsaFunc *f = e->f;

    e->elide = -1;
    if (b > 0) {
        e->open = e->region[b] ? e->open_out[f->blocks[b].preds[0]] : e->a->nslots;
    }
}

void ssa_open_leave(SsaEmit *e, int b)
{
    e->open_out[b] = e->open;
}

/* 1 when block b of the region has a successor outside it, whose parameters its exit copy writes
 * and which needs every position. */
static int leaves_region(const SsaEmit *e, int b)
{
    const SsaBlock *block = &e->f->blocks[b];
    int i;

    for (i = 0; i < block->nsuccs; i++) {
        if (!e->region[block->succs[i]]) {
            return 1;
        }
    }
    return 0;
}

/* The parameter of block b's only successor that lives at position pos, or -1. */
static int param_at(const SsaEmit *e, int b, int pos)
{
    const SsaFunc *f = e->f;
    const SsaBlock *succ = &f->blocks[f->blocks[b].succs[0]];
    int i;

    for (i = 0; i < succ->nparams; i++) {
        int p = succ->params[i];

        if (ssa_lower_is_var_param(&f->ops[p]) && e->a->home[p] == SSA_HOME_SLOT && e->a->where[p] == pos) {
            return p;
        }
    }
    return -1;
}

void ssa_open_copy(SsaEmit *e, int b)
{
    const SsaFunc *f = e->f;
    const SsaBlock *block = &f->blocks[b];
    int i;

    if (!leaves_region(e, b)) {
        ssa_edges_copy(e, b, -1); /* nothing to copy: the successors are in the region */
        return;
    }
    if (e->t != 0 || block->nsuccs != 1 || e->open >= e->a->nslots) {
        ssa_open_all(e);
        ssa_edges_copy(e, b, -1);
        return;
    }
    while (e->open < e->a->nslots) {
        int p = param_at(e, b, e->open);

        if (p >= 0) {
            ssa_emit_load(e, ssa_lower_passed(f, b, block->succs[0], p));
            e->t--;
            e->placed[p] = 1;
        } else {
            ssa_emit(e, OP_LIT, 0);
        }
        e->open++;
    }
    ssa_edges_copy(e, b, -1);
    for (i = 0; i < f->blocks[block->succs[0]].nparams; i++) {
        e->placed[f->blocks[block->succs[0]].params[i]] = 0;
    }
}

void ssa_open_all(SsaEmit *e)
{
    open_to(e, e->a->nslots);
    e->elide = -1;
}

/* The position of v, when it is a slot, else -1. */
static int position(const SsaEmit *e, int v)
{
    return v >= 0 && v < e->f->nops && e->a->home[v] == SSA_HOME_SLOT ? e->a->where[v] : -1;
}

/* The highest position that op reads or writes, -1 for none. A store that may open its position
 * is left out and given in *opens, with its value in *value. */
static int reaches(const SsaEmit *e, const SsaOp *op, int *opens, int *value)
{
    const SsaFunc *f = e->f;
    int lead = ssa_alloc_leading(f, op);
    int most = -1;
    int k;

    for (k = lead; k < op->nargs; k++) {
        int p = position(e, op->args[k]);

        most = p > most ? p : most;
    }
    if (op->nres && position(e, op->id) >= 0) {
        if (e->a->temps[op->id] - lead + op->nres == 1) {
            *opens = position(e, op->id);
            *value = op->id;
        } else {
            most = position(e, op->id) > most ? position(e, op->id) : most;
        }
    }
    return most;
}

void ssa_open_stretch(SsaEmit *e, int b, int i)
{
    const SsaFunc *f = e->f;
    const SsaBlock *block = &f->blocks[b];
    int copy = leaves_region(e, b) ? ssa_alloc_copy_at(f, b) : -1;
    int opens = -1;
    int value = -1;
    int most = -1;
    int j;

    if (e->t != 0) {
        return;
    }
    e->elide = -1;
    if (e->open >= e->a->nslots) {
        return;
    }
    for (j = i; j < block->nops && (j == i || e->a->temps[block->ops[j]] > 0); j++) {
        const SsaOp *op = &f->ops[block->ops[j]];
        int p;

        if (j == copy) {
            if (j > i) {
                ssa_open_all(e); /* the copy comes under temporaries */
            }
            return;
        }
        p = ssa_alloc_emitted(op) ? reaches(e, op, &opens, &value) : -1;
        most = p > most ? p : most;
    }
    if (j == block->nops && j == copy && e->a->exit_temps[b] > 0) {
        ssa_open_all(e); /* the copy comes under temporaries */
        return;
    }
    if (opens >= 0 && opens >= e->open && opens > most) {
        open_to(e, opens);
        e->elide = value;
        return;
    }
    open_to(e, most + 1);
}
