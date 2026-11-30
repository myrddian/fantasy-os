#include "ssa_lower.h"

/*
 * Opening the slot positions at entry (docs/adr/0034-stack-resident-locals.md, "Opening"). The
 * positions above the arguments do not exist until they are opened, bottom-up. Rather than a
 * LIT 0 for each at entry, the entry block opens them as it goes: at each point where it has no
 * temporaries, it looks at the stretch of code up to the next such point. When that stretch ends
 * by storing a value to the next position to open, with nothing else on the stack, the store goes
 * and the value becomes the position. Any position the stretch reaches below that, or that it
 * needs at all otherwise, is opened first with LIT 0, at the point where nothing is above. The
 * same goes on through the blocks that follow the entry with nothing to copy between them (its
 * chain). The exit copy at the chain's end needs every position, so the stretch that holds it
 * opens them all. The chain dominates every later block, so a value that opens its position comes
 * before any other use of it. An entry that a jump reaches again (a loop to the top of the
 * function) opens them all at once.
 */

/* Opens positions with LIT 0 up to, not including, top. Needs no temporaries. */
static void open_to(SsaEmit *e, int top)
{
    while (e->open < top) {
        ssa_emit(e, OP_LIT, 0);
        e->open++;
    }
}

/* The last block of the entry's chain: each next block is the previous one's only successor and
 * comes right after it, it has no other predecessor and takes no parameter, so nothing is copied
 * between them. The prologue's marker label, for one, ends the entry block. */
static int chain_end(const SsaFunc *f)
{
    int b = 0;

    for (;;) {
        const SsaBlock *block = &f->blocks[b];
        int s = block->nsuccs == 1 ? block->succs[0] : -1;
        int last = block->nops > 0 ? f->ops[block->ops[block->nops - 1]].code : -1;

        if (s != b + 1 || f->blocks[s].npreds != 1 || f->blocks[s].nparams != 0 || last == OP_JZ ||
            last == OP_JMPI) {
            return b;
        }
        b = s;
    }
}

void ssa_open_start(SsaEmit *e)
{
    const SsaFunc *f = e->f;

    e->open = f->arg_words;
    e->elide = -1;
    e->chain = chain_end(f);
    if (f->blocks[0].npreds > 0) {
        open_to(e, e->a->nslots);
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

static int emitted(const SsaOp *op)
{
    return op->code != OP_ENTER && op->code != OP_LEAVE && !ssa_lower_is_constant(op);
}

void ssa_open_stretch(SsaEmit *e, int b, int i)
{
    const SsaFunc *f = e->f;
    const SsaBlock *block = &f->blocks[b];
    int copy = b == e->chain && block->nsuccs > 0 ? ssa_alloc_copy_at(f, b) : -1;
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
            ssa_open_all(e);
            return;
        }
        p = emitted(op) ? reaches(e, op, &opens, &value) : -1;
        most = p > most ? p : most;
    }
    if (j == block->nops && j == copy) {
        ssa_open_all(e);
        return;
    }
    if (opens >= 0 && opens >= e->open && opens > most) {
        open_to(e, opens);
        e->elide = value;
        return;
    }
    open_to(e, most + 1);
}
