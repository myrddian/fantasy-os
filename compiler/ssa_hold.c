#include "ssa_hold.h"

#include "native_pack.h"
#include "ssa_lower.h"

/*
 * Long literals held in slots (review item 5). A literal outside -128 to 127, or a symbol's
 * address, is a LIT.long: 6 bytes and 2 to 4 clocks (image_parity.c). A PICK of a slot is 2 bytes
 * and 1 clock at any half-word. Every literal is a constant on the SSA path, written again at each
 * use; this pass gives a loop its own copy, made once before the loop, so that the allocator can
 * weigh a slot against writing it again.
 */

static int long_literal(const SsaOp *op)
{
    uint8_t extension;

    return ssa_lower_is_constant(op) && (op->kind != OPND_IMM || !packed_short(OP_LIT, op->imm, 0, &extension));
}

static int same_literal(const SsaOp *a, const SsaOp *b)
{
    return a->kind == b->kind && a->imm == b->imm && (a->kind != OPND_REF || a->ref == b->ref);
}

/* 1 when an operation of block b of the loop of header h reads a long literal. */
static int reads_literal(const SsaFunc *f, int h)
{
    int b;
    int i;
    int k;

    for (b = 0; b < f->nblocks; b++) {
        const SsaBlock *block = &f->blocks[b];

        for (i = 0; f->rpo_index[b] >= 0 && block->loop_header == h && i < block->nops; i++) {
            const SsaOp *op = &f->ops[block->ops[i]];

            for (k = 0; k < op->nargs; k++) {
                if (op->args[k] >= 0 && long_literal(&f->ops[op->args[k]])) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

/* Puts op at the end of block p, before its jump if it has one. */
static void append(SsaFunc *f, int p, int op)
{
    SsaBlock *pre = &f->blocks[p];
    int *ops = arena_alloc(&f->arena, sizeof *ops * (size_t)(pre->nops + 1));
    int last = pre->nops > 0 ? f->ops[pre->ops[pre->nops - 1]].code : -1;
    int tail = last == OP_JMP || last == OP_JZ || last == OP_JMPI;
    int i;

    for (i = 0; i < pre->nops - tail; i++) {
        ops[i] = pre->ops[i];
    }
    ops[pre->nops - tail] = op;
    if (tail) {
        ops[pre->nops] = pre->ops[pre->nops - 1];
    }
    pre->ops = ops;
    pre->nops++;
}

/* The copy of literal v held in preheader p, made at its end the first time: first is the first
 * copy made for this loop, and the copies are the ops from it on. */
static int copy_of(SsaFunc *f, int p, int first, int v)
{
    int id;

    for (id = first; id < f->nops; id++) {
        if (same_literal(&f->ops[id], &f->ops[v])) {
            return id;
        }
    }
    id = ssa_new_op(f, OP_LIT, 0, p);
    f->ops[id] = f->ops[v];
    f->ops[id].id = id;
    f->ops[id].block = p;
    f->ops[id].held = 1;
    append(f, p, id);
    return id;
}

/* Gives the loop of header h, with preheader p, its copies. Returns the copies made. */
static int hold(SsaFunc *f, int h, int p)
{
    int first = f->nops;
    int b;
    int i;
    int k;

    for (b = 0; b < f->nblocks; b++) {
        const SsaBlock *block = &f->blocks[b];

        for (i = 0; f->rpo_index[b] >= 0 && block->loop_header == h && i < block->nops; i++) {
            int id = block->ops[i];

            for (k = 0; k < f->ops[id].nargs; k++) {
                int v = f->ops[id].args[k];

                if (v >= 0 && long_literal(&f->ops[v])) {
                    f->ops[id].args[k] = copy_of(f, p, first, v);
                }
            }
        }
    }
    return f->nops - first;
}

int ssa_hold_literals(SsaFunc *f)
{
    int depth = 0;
    int made = 0;
    int b;

    for (b = 0; b < f->nblocks; b++) {
        if (f->rpo_index[b] >= 0 && f->blocks[b].loop_depth > depth) {
            depth = f->blocks[b].loop_depth;
        }
    }
    for (; depth > 0; depth--) {
        for (b = f->nblocks - 1; b > 0; b--) {
            const SsaBlock *block = &f->blocks[b];
            int p;

            if (f->rpo_index[b] < 0 || block->loop_header != b || block->loop_depth != depth ||
                !reads_literal(f, b)) {
                continue;
            }
            p = ssa_loop_preheader(f, b);
            if (p >= 0) {
                made += hold(f, p == b ? b + 1 : b, p);
            }
        }
    }
    return made;
}
