#include "ssa_lower.h"
#include "stack_locals.h"

#include <stdlib.h>
#include <string.h>

/*
 * Step 4's lowering (ssa_lower.h) from the homes of ssa_alloc. The blocks are written in their
 * original order with their labels; an unreachable block keeps only its labels, or all of itself
 * when it is a switch table's data. The entry copies an argument whose home is the frame there,
 * and it and its region open the slots above the arguments as they go (ssa_open.c). Within a block
 * the steps of its schedule (ssa_sched.c) are written in order with their original instructions:
 * an operand that is not on the stack already is pushed from where the step says, and a result
 * goes to its home at once, or stays on the stack as a temporary, or is dropped when it is never
 * used. The exit copy (ssa_edges.c) goes at the schedule's copy point, before the block's branch;
 * a copy split off it goes after a JZ, or into a stub after the function. A return PUTs its
 * result over position 0 and drops the other open positions.
 */

/* The labels of a block, a pass's first, and an unreachable block's switch-table words. */
static void put_labels(SsaEmit *e, const SsaBlock *block, int reachable)
{
    const Insn *code = e->f->im->code;
    int data = !reachable;
    int i;

    if (block->label >= 0) {
        ssa_emit(e, OP_LABEL, 0)->ref = block->label;
    }
    for (i = block->first; i < block->end; i++) {
        data = data && (code[i].op == OP_LABEL || code[i].op == OP_WORD);
    }
    for (i = block->first; i < block->end; i++) {
        if (code[i].op == OP_LABEL || data) {
            *ssa_emit_next(e) = code[i];
        }
    }
}

/* The weight from which a loop's head is hot. */
#define ALIGN_WEIGHT 8u

/* Marks the labels of each hot loop's head, which image_layout.c starts at a word address. Before
 * the splice, while the block ranges still name the function's old code. */
static void align_heads(const SsaFunc *f, Image *im)
{
    int b;
    int i;

    for (b = 0; b < f->nblocks; b++) {
        const SsaBlock *block = &f->blocks[b];

        if (f->rpo_index[b] < 0 || block->loop_header != b || ssa_block_weight(f, b) < ALIGN_WEIGHT) {
            continue;
        }
        if (block->label >= 0) {
            im->syms[block->label].align = 1;
        }
        for (i = block->first; i < block->end; i++) {
            if (im->code[i].op == OP_LABEL) {
                im->syms[im->code[i].ref].align = 1;
            }
        }
    }
}

/* Pushes the operands of step s that are not on the stack already, from where it says. */
static void load_uses(SsaEmit *e, const SsaStep *s)
{
    int k;

    for (k = 0; k < s->nuses; k++) {
        if (s->uses[k].src != SSA_SRC_STACK) {
            ssa_emit_source(e, s->uses[k].value, s->uses[k].src);
        }
    }
}

/* Begins opening the slots above the arguments, and copies each argument whose home is the
 * frame. */
static void prologue(SsaEmit *e, int frame)
{
    const SsaFunc *f = e->f;
    const SsaBlock *entry = &f->blocks[0];
    int i;

    if (frame) {
        ssa_emit(e, OP_ENTER, e->frame + 4u * (uint32_t)e->a->nframe);
    }
    ssa_open_start(e);
    for (i = 0; i < entry->nparams; i++) {
        int p = entry->params[i];

        if (f->ops[p].code == SSA_PARAM && e->a->home[p] == SSA_HOME_FRAME) {
            ssa_emit_pick(e, (int)f->ops[p].imm);
            ssa_emit_store(e, p);
        }
    }
}

/* A return: its result over position 0, the other positions dropped. */
static void put_return(SsaEmit *e, const SsaStep *s, int frame)
{
    const SsaOp *op = &e->f->ops[s->op];
    int drops = e->open;

    load_uses(e, s);
    if (op->nargs == 1 && drops > 0) {
        ssa_emit(e, OP_PUT, ssa_emit_depth(e, 0));
        e->t--;
        drops--;
    }
    while (drops-- > 0) {
        ssa_emit(e, OP_DROP, 0);
    }
    if (frame) {
        ssa_emit(e, OP_LEAVE, 0);
    }
    *ssa_emit_next(e) = ssa_emit_insn(e->f, op);
    e->t -= op->nargs;
}

/* A step other than a return: its operands, its operation, then its result where it says. */
static void put_op(SsaEmit *e, const SsaStep *s, int stub)
{
    const SsaOp *op = &e->f->ops[s->op];
    Insn *in;

    load_uses(e, s);
    if (s->order == SSA_ORDER_SWAP) {
        ssa_emit(e, OP_SWAP, 0);
    }
    in = ssa_emit_next(e);
    *in = ssa_emit_insn(e->f, op);
    if (s->order == SSA_ORDER_FLIP) {
        in->op = op->code == OP_LT ? OP_GT : OP_LT;
    }
    if (op->code == OP_JZ && stub >= 0) {
        in->ref = stub;
    }
    e->t += op->nres - op->nargs;
    if (op->nres && op->id == e->elide) {
        e->open++;
        e->t--;
        e->elide = -1;
    } else if (s->result != SSA_RES_NONE && s->result != SSA_RES_STACK) {
        ssa_emit_result(e, op->id, s->result);
    }
}

static void emit_block(SsaEmit *e, int b, int frame, const int *stubs)
{
    const SsaFunc *f = e->f;
    const SsaSched *sc = &e->a->sched[b];
    int i;

    put_labels(e, &f->blocks[b], f->rpo_index[b] >= 0);
    if (f->rpo_index[b] < 0) {
        return;
    }
    e->t = 0;
    ssa_open_enter(e, b);
    if (b == 0) {
        prologue(e, frame);
    }
    for (i = 0; i <= sc->n; i++) {
        const SsaStep *s;
        int code;

        if (e->region[b]) {
            ssa_open_stretch(e, b, i);
        }
        if (i == sc->copy && e->region[b]) {
            ssa_open_copy(e, b);
        } else if (i == sc->copy) {
            ssa_edges_copy(e, b, -1);
        }
        if (i == sc->n) {
            break;
        }
        s = &sc->steps[i];
        code = f->ops[s->op].code;
        if (!s->emit) {
            continue;
        }
        if (code == OP_RET) {
            put_return(e, s, frame);
            continue;
        }
        put_op(e, s, stubs[b]);
        if (code == OP_JZ && (e->a->split[b] & SSA_SPLIT_NEXT)) {
            ssa_edges_copy(e, b, b + 1);
        }
    }
    ssa_open_leave(e, b);
}

/* The stub of each block whose JZ target's copy is split off: the copy, then a JMP to the target. */
static void emit_stubs(SsaEmit *e, const int *stubs)
{
    const SsaFunc *f = e->f;
    int b;

    for (b = 0; b < f->nblocks; b++) {
        const SsaBlock *block = &f->blocks[b];
        Insn *in;

        if (stubs[b] < 0) {
            continue;
        }
        ssa_emit(e, OP_LABEL, 0)->ref = stubs[b];
        e->t = 0;
        e->open = e->a->nslots;
        ssa_edges_copy(e, b, ssa_edges_target(f, b));
        in = ssa_emit_next(e);
        *in = ssa_emit_insn(f, &f->ops[block->ops[block->nops - 1]]);
        in->op = OP_JMP;
    }
}

/* 1 when the function keeps its frame: a FRAME value, or an LDL, STL or LEAL that stays memory. */
static int keeps_frame(const SsaFunc *f)
{
    int k;
    int i;

    if (f->alloc->nframe > 0) {
        return 1;
    }
    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        for (i = 0; i < block->nops; i++) {
            int code = f->ops[block->ops[i]].code;

            if (code == OP_LDL || code == OP_STL || code == OP_LEAL) {
                return 1;
            }
        }
    }
    return 0;
}

/* 1 when every reachable LEAVE comes just before its block's closing RET. */
static int leaves_ok(const SsaFunc *f)
{
    int k;
    int i;

    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        for (i = 0; i < block->nops; i++) {
            if (f->ops[block->ops[i]].code == OP_LEAVE &&
                (i + 2 != block->nops || f->ops[block->ops[i + 1]].code != OP_RET)) {
                return 0;
            }
        }
    }
    return 1;
}

/* Enough entries for the new code: each operation with its loads and its store, each return's
 * drops, each block's openings, each copy (four entries a parameter at most) twice over for a
 * stub, and every original entry. ssa_emit_next checks it all the same. */
static int room(const SsaFunc *f)
{
    int n = 2 * f->alloc->nslots + f->arg_words + 2;
    int b;
    int i;

    for (b = 0; b < f->nblocks; b++) {
        const SsaBlock *block = &f->blocks[b];

        n += block->end - block->first + 1 + f->alloc->nslots;
        for (i = 0; i < block->nops; i++) {
            n += f->ops[block->ops[i]].nargs + f->alloc->nslots + 3;
        }
        for (i = 0; i < block->nsuccs; i++) {
            n += 8 * f->blocks[block->succs[i]].nparams + 3;
        }
    }
    return n;
}

/* Puts the n entries of out in place of [begin, end) of im. */
static void splice(const SsaFunc *f, Image *im, const Insn *out, int n)
{
    int tail = im->count - f->end;
    int need = f->begin + n + tail;

    if (need > im->cap) {
        Insn *code = realloc(im->code, sizeof *code * (size_t)need);

        if (code == NULL) {
            abort();
        }
        im->code = code;
        im->cap = need;
    }
    memmove(im->code + f->begin + n, im->code + f->end, sizeof *im->code * (size_t)tail);
    memcpy(im->code + f->begin, out, sizeof *out * (size_t)n);
    im->count = need;
}

/* A new label for the stub of each block whose JZ target's copy is split off, else -1. */
static int *make_stubs(SsaFunc *f, Image *im)
{
    int *stubs = arena_alloc(&f->arena, sizeof *stubs * (size_t)(f->nblocks + 1));
    int b;

    for (b = 0; b < f->nblocks; b++) {
        stubs[b] = f->rpo_index[b] >= 0 && (f->alloc->split[b] & SSA_SPLIT_TARGET) ? image_new_id(im) : -1;
    }
    return stubs;
}

int ssa_lower(SsaFunc *f, Image *im)
{
    SsaEmit e;
    int *stubs;
    int frame;
    int b;

    if (f->alloc == NULL || f->nrpo == 0 || im->code[f->begin].op != OP_ENTER) {
        return -SSA_STEP4_NO_ENTER;
    }
    if (!leaves_ok(f)) {
        return -SSA_STEP4_LEAVE;
    }
    memset(&e, 0, sizeof e);
    e.f = f;
    e.a = f->alloc;
    e.frame = im->code[f->begin].imm;
    e.cap = room(f);
    e.out = arena_alloc(&f->arena, sizeof *e.out * (size_t)e.cap);
    frame = keeps_frame(f);
    ssa_lower_bind_labels(f, im);
    stubs = make_stubs(f, im);
    for (b = 0; b < f->nblocks; b++) {
        emit_block(&e, b, frame, stubs);
    }
    emit_stubs(&e, stubs);
    if (e.fault) {
        return -SSA_STEP4_CHECK;
    }
    if (e.far) {
        return -SSA_STEP4_FAR;
    }
    align_heads(f, im);
    splice(f, im, e.out, e.n);
    for (b = 0; b < f->nblocks; b++) {
        if (f->blocks[b].label >= 0) {
            im->syms[f->blocks[b].label].in_image = 1;
        }
        if (stubs[b] >= 0) {
            im->syms[stubs[b]].in_image = 1;
        }
    }
    return f->alloc->nslots;
}
