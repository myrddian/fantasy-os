#include "ssa.h"

/*
 * Natural loops. An edge t -> h is a back edge when h dominates t; the loop of h is h and
 * every block that reaches a back edge's tail without passing through h. A retreating edge
 * (to a block no later in reverse post-order) whose head does not dominate its tail closes a
 * cycle with several entries: every block on such a cycle is marked irreducible and counts in
 * no loop.
 */

typedef struct LoopScratch {
    char *member;
    char *forward;
    int *work;
    int *size; /* per header: the number of blocks in its loop */
} LoopScratch;

/* Marks the loop of header h in member and returns its size. */
static int collect_loop(const SsaFunc *f, LoopScratch *s, int h)
{
    int top = 0;
    int size = 1;
    int i;

    for (i = 0; i < f->nblocks; i++) {
        s->member[i] = 0;
    }
    s->member[h] = 1;
    for (i = 0; i < f->blocks[h].npreds; i++) {
        int t = f->blocks[h].preds[i];

        if (ssa_dominates(f, h, t) && !s->member[t]) {
            s->member[t] = 1;
            s->work[top++] = t;
            size++;
        }
    }
    while (top > 0) {
        const SsaBlock *b = &f->blocks[s->work[--top]];

        for (i = 0; i < b->npreds; i++) {
            int p = b->preds[i];

            if (!s->member[p] && f->rpo_index[p] >= 0) {
                s->member[p] = 1;
                s->work[top++] = p;
                size++;
            }
        }
    }
    return size;
}

static int is_header(const SsaFunc *f, int h)
{
    int i;

    for (i = 0; i < f->blocks[h].npreds; i++) {
        if (ssa_dominates(f, h, f->blocks[h].preds[i])) {
            return 1;
        }
    }
    return 0;
}

static void find_natural(SsaFunc *f, LoopScratch *s)
{
    int h;
    int b;

    for (h = 0; h < f->nblocks; h++) {
        if (f->rpo_index[h] < 0 || !is_header(f, h)) {
            continue;
        }
        s->size[h] = collect_loop(f, s, h);
        for (b = 0; b < f->nblocks; b++) {
            if (!s->member[b]) {
                continue;
            }
            f->blocks[b].loop_depth++;
            if (f->blocks[b].loop_header < 0 || s->size[h] < s->size[f->blocks[b].loop_header]) {
                f->blocks[b].loop_header = h;
            }
        }
    }
}

/* Marks the blocks that lie on a path from s to t: reachable from s and reaching t. */
static void mark_cycle(SsaFunc *f, LoopScratch *sc, int s, int t)
{
    int top = 0;
    int b;
    int i;

    for (b = 0; b < f->nblocks; b++) {
        sc->forward[b] = 0;
        sc->member[b] = 0;
    }
    for (sc->work[top++] = s, sc->forward[s] = 1; top > 0;) {
        const SsaBlock *blk = &f->blocks[sc->work[--top]];

        for (i = 0; i < blk->nsuccs; i++) {
            if (!sc->forward[blk->succs[i]]) {
                sc->forward[blk->succs[i]] = 1;
                sc->work[top++] = blk->succs[i];
            }
        }
    }
    for (sc->work[top++] = t, sc->member[t] = 1; top > 0;) {
        int cur = sc->work[--top];

        if (sc->forward[cur]) {
            f->blocks[cur].irreducible = 1;
        }
        for (i = 0; i < f->blocks[cur].npreds; i++) {
            int p = f->blocks[cur].preds[i];

            if (!sc->member[p]) {
                sc->member[p] = 1;
                sc->work[top++] = p;
            }
        }
    }
}

static void find_irreducible(SsaFunc *f, LoopScratch *sc)
{
    int t;
    int i;

    for (t = 0; t < f->nblocks; t++) {
        if (f->rpo_index[t] < 0) {
            continue;
        }
        for (i = 0; i < f->blocks[t].nsuccs; i++) {
            int h = f->blocks[t].succs[i];

            if (f->rpo_index[h] <= f->rpo_index[t] && !ssa_dominates(f, h, t)) {
                mark_cycle(f, sc, h, t);
            }
        }
    }
}

void ssa_loops_find(SsaFunc *f)
{
    LoopScratch s;
    size_t n = (size_t)(f->nblocks > 0 ? f->nblocks : 1);
    int b;

    if (f->nrpo == 0) {
        return;
    }
    s.member = arena_alloc(&f->arena, n);
    s.forward = arena_alloc(&f->arena, n);
    s.work = arena_alloc(&f->arena, sizeof *s.work * n);
    s.size = arena_alloc(&f->arena, sizeof *s.size * n);
    for (b = 0; b < f->nblocks; b++) {
        f->blocks[b].loop_header = -1;
        f->blocks[b].loop_depth = 0;
        f->blocks[b].irreducible = 0;
    }
    find_natural(f, &s);
    find_irreducible(f, &s);
}
