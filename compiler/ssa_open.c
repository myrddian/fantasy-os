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

/* Opens positions with LIT 0 up to, not including, top. Needs no temporaries: with any, it sets
 * fault instead. */
static void open_to(SsaEmit *e, int top)
{
    if (e->open < top && e->t != 0) {
        e->fault = 1;
        return;
    }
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

/* The highest slot position among uses[0, n), -1 for none. */
static int reads(const SsaEmit *e, const SsaUse *uses, int n)
{
    int most = -1;
    int k;

    for (k = 0; k < n; k++) {
        int p = uses[k].src == SSA_SRC_SLOT ? e->a->where[uses[k].value] : -1;

        most = p > most ? p : most;
    }
    return most;
}

/* The highest position that step s, with its leaves pushed early, reads or writes, -1 for none. A
 * store that may open its position is left out and given in *opens, with its value in *value. */
static int reaches(const SsaEmit *e, const SsaStep *s, int *opens, int *value)
{
    const SsaOp *op = &e->f->ops[s->op];
    int most = reads(e, s->pre, s->npre);
    int p = s->emit ? reads(e, s->uses, s->nuses) : -1;

    most = p > most ? p : most;
    if (s->emit && s->result == SSA_RES_SLOT) {
        int at = e->a->where[s->op];

        if (ssa_sched_under(e->a, s) + op->nres == 1) {
            *opens = at;
            *value = s->op;
        } else {
            most = at > most ? at : most;
        }
    }
    return most;
}

/* A return block has no edge copies or live-out slots. Walk its resolved schedule back to
 * front, remembering the highest position that any remaining step will read or write. Close
 * the suffix above it before a call, before even its argument tree if that tree is on the
 * stack already. Only move drops to a point with nothing above the slots. */
static void plan_closing(const SsaEmit *e, int b)
{
    const SsaSched *sc = &e->a->sched[b];
    int most = -1;
    int call = 0;
    int i;

    if (e->a->nslots == 0 || e->f->blocks[b].nsuccs != 0 || sc->n == 0 ||
        e->f->ops[sc->steps[sc->n - 1].op].code != OP_RET) {
        return;
    }
    for (i = sc->n - 1; i >= 0; i--) {
        SsaStep *s = &sc->steps[i];
        int code = e->f->ops[s->op].code;
        int opens = -1;
        int value = -1;
        int pos = reaches(e, s, &opens, &value);

        most = pos > most ? pos : most;
        most = opens > most ? opens : most;
        if (code == OP_CALL || code == OP_CALLI) {
            call = 1;
        }
        if (call && e->a->temps[s->op] == 0) {
            s->close = (char)(e->a->nslots - (most + 1));
            call = 0;
        }
    }
}

void ssa_open_enter(SsaEmit *e, int b)
{
    const SsaFunc *f = e->f;

    plan_closing(e, b);
    e->elide = -1;
    if (b > 0) {
        e->open = e->region[b] ? e->open_out[f->blocks[b].preds[0]] : e->a->nslots;
    }
}

void ssa_open_stretch(SsaEmit *e, int b, int i)
{
    const SsaSched *sc = &e->a->sched[b];
    int copy;
    int opens = -1;
    int value = -1;
    int most = -1;
    int j;

    if (e->t != 0) {
        return;
    }
    e->elide = -1;
    if (i < sc->n && sc->steps[i].close > 0) {
        int keep = e->a->nslots - sc->steps[i].close;

        while (e->open > keep) {
            ssa_emit(e, OP_DROP, 0);
            e->open--;
        }
    }
    if (!e->region[b] || e->open >= e->a->nslots) {
        return;
    }
    copy = leaves_region(e, b) ? sc->copy : -1;
    for (j = i; j < sc->n && (j == i || e->a->temps[sc->steps[j].op] > 0); j++) {
        int p;

        if (j == copy) {
            if (j > i) {
                ssa_open_all(e); /* the copy comes under temporaries */
            }
            return;
        }
        p = reaches(e, &sc->steps[j], &opens, &value);
        most = p > most ? p : most;
    }
    if (j == sc->n && j == copy && e->a->exit_temps[b] > 0) {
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
