/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <stdlib.h>
#include <string.h>

/*
 * Step 2's lowering (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, "Lowering, step 2
 * form"). The blocks are written in their original order, each with its labels; an unreachable
 * block keeps only its labels, or all of itself when it is a switch table's data. Within a block
 * the operations keep their order and their original instructions:
 *
 * - A value whose one use is an operation of its own block, and which is on top of the stack in
 *   operand order when that operation comes, stays on the stack (ssa_lower_plan.c).
 * - A constant (LIT) is written again at each use.
 * - Any other value is stored to a frame slot after its definition and loaded at each use; one
 *   that is never used is dropped, and SSA_UNDEF is loaded as 0. A value that lives within its
 *   block takes a slot from a pool that its block's dead values return; any other value, and each
 *   block parameter, has a slot of its own.
 * - A block parameter has two slots. Each predecessor stores the parameter's value into the
 *   first, after the last operation that defines a value it passes; the block copies it into the
 *   second on entry. So a predecessor whose transfer may go to another block, or a back edge
 *   into the block, never overwrites a value still in use.
 * - The entry block pops the arguments into slots after its ENTER, the top word first, as the
 *   prologue does. The operands of a return are loaded before its LEAVE.
 *
 * The block boundaries hold no temporaries, so the stack-locals pass proves the result as it
 * proves any function.
 */

static Insn *put(SsaLower *lo, Op op, uint32_t imm)
{
    Insn *in = &lo->out[lo->n++];

    in->op = op;
    in->kind = op == OP_DROP || op == OP_LABEL ? OPND_NONE : OPND_IMM;
    in->imm = imm;
    in->ref = -1;
    in->form = NATIVE_AUTO;
    in->access = ACCESS_UNMARKED;
    return in;
}

/* The instruction of op: the one it was lifted from, or one made from its fields when a pass made
 * the operation (a folded LIT, a JZ settled into a JMP). */
static Insn insn_of(const SsaLower *lo, const SsaOp *op)
{
    Insn in;

    if (op->insn >= 0) {
        return lo->f->im->code[op->insn];
    }
    memset(&in, 0, sizeof in);
    in.op = (Op)op->code;
    in.kind = op->kind;
    in.imm = op->imm;
    in.ref = op->ref;
    in.form = NATIVE_AUTO;
    in.access = op->access;
    return in;
}

static uint32_t offset(const SsaLower *lo, int s)
{
    int32_t off = -(int32_t)(lo->frame + 4u * (uint32_t)(s + 1));

    return (uint32_t)off;
}

/* A value that lives within its block, whose slot returns to the pool after its last load. */
static int is_local(const SsaLower *lo, int v)
{
    return !lo->cross[v] && ssa_lower_is_insn_value(&lo->f->ops[v]);
}

static int value_slot(SsaLower *lo, int v)
{
    if (lo->slot[v] < 0) {
        lo->slot[v] = is_local(lo, v) && lo->npool > 0 ? lo->pool[--lo->npool] : lo->nslots++;
    }
    return lo->slot[v];
}

static int param_slot(SsaLower *lo, int p)
{
    if (lo->pslot[p] < 0) {
        lo->pslot[p] = lo->nslots++;
    }
    return lo->pslot[p];
}

static void load(SsaLower *lo, int v)
{
    if (v < 0 || v == lo->f->undef) {
        put(lo, OP_LIT, 0);
        return;
    }
    if (ssa_lower_is_constant(&lo->f->ops[v])) {
        lo->out[lo->n++] = insn_of(lo, &lo->f->ops[v]);
        return;
    }
    put(lo, OP_LDL, offset(lo, value_slot(lo, v)));
    if (--lo->left[v] == 0 && is_local(lo, v)) {
        lo->pool[lo->npool++] = lo->slot[v];
    }
}

static void store(SsaLower *lo, int v)
{
    put(lo, OP_STL, offset(lo, value_slot(lo, v)));
}

/* Loads the operands of op that are not on the stack already. */
static void load_args(SsaLower *lo, const SsaOp *op)
{
    int k = 0;

    while (k < op->nargs && lo->temp[op->args[k]]) {
        k++;
    }
    for (; k < op->nargs; k++) {
        load(lo, op->args[k]);
    }
}

static void lower_op(SsaLower *lo, const SsaOp *op)
{
    if (op->code == OP_ENTER) {
        lo->enter = lo->n;
    }
    if (ssa_lower_is_constant(op)) {
        return;
    }
    lo->out[lo->n++] = insn_of(lo, op);
    if (op->nres && !lo->temp[op->id]) {
        if (lo->uses[op->id] == 0) {
            put(lo, OP_DROP, 0);
        } else {
            store(lo, op->id);
        }
    }
}

/* Stores what block b passes into its successors' parameter slots. */
static void store_params(SsaLower *lo, int b)
{
    const SsaFunc *f = lo->f;
    const SsaBlock *block = &f->blocks[b];
    int i;
    int j;

    for (i = 0; i < block->nsuccs; i++) {
        const SsaBlock *succ = &f->blocks[block->succs[i]];

        for (j = 0; j < succ->nparams; j++) {
            int p = succ->params[j];

            if (ssa_lower_is_var_param(&f->ops[p]) && lo->uses[p] > 0) {
                load(lo, ssa_lower_passed(f, b, block->succs[i], p));
                put(lo, OP_STL, offset(lo, param_slot(lo, p)));
            }
        }
    }
}

/* The entry pops the arguments, the top word first; a join copies its parameters. */
static void enter_block(SsaLower *lo, int b)
{
    const SsaBlock *block = &lo->f->blocks[b];
    int i;

    for (i = block->nparams - 1; i >= 0 && b == 0; i--) {
        store(lo, block->params[i]);
    }
    for (i = 0; i < block->nparams && b != 0; i++) {
        int p = block->params[i];

        if (ssa_lower_is_var_param(&lo->f->ops[p]) && lo->uses[p] > 0) {
            put(lo, OP_LDL, offset(lo, param_slot(lo, p)));
            store(lo, p);
        }
    }
}

/* The labels of a block, a pass's first, and an unreachable block's switch-table words. */
static void put_labels(SsaLower *lo, const SsaBlock *block, int reachable)
{
    const Insn *code = lo->f->im->code;
    int data = !reachable;
    int i;

    if (block->label >= 0) {
        put(lo, OP_LABEL, 0)->ref = block->label;
        lo->f->im->syms[block->label].in_image = 1;
    }
    for (i = block->first; i < block->end; i++) {
        data = data && (code[i].op == OP_LABEL || code[i].op == OP_WORD);
    }
    for (i = block->first; i < block->end; i++) {
        if (code[i].op == OP_LABEL || data) {
            lo->out[lo->n++] = code[i];
        }
    }
}

/* A LEAVE at position i, which must come just before the block's closing RET. */
static int leave(SsaLower *lo, const SsaBlock *block, int i)
{
    const SsaOp *ret = i + 2 == block->nops ? &lo->f->ops[block->ops[i + 1]] : NULL;

    if (ret == NULL || ret->code != OP_RET) {
        return 0;
    }
    load_args(lo, ret);
    lower_op(lo, &lo->f->ops[block->ops[i]]);
    lower_op(lo, ret);
    return 1;
}

static int emit_block(SsaLower *lo, int b)
{
    const SsaFunc *f = lo->f;
    const SsaBlock *block = &f->blocks[b];
    int start = b == 0 && block->nops > 0 && f->ops[block->ops[0]].code == OP_ENTER;
    int last;
    int i;

    put_labels(lo, block, f->rpo_index[b] >= 0);
    if (f->rpo_index[b] < 0) {
        return 1;
    }
    ssa_lower_settle_temps(f, lo->temp, lo->stack, b, NULL);
    last = ssa_lower_last_passed(lo, b);
    if (start) {
        lower_op(lo, &f->ops[block->ops[0]]);
    }
    enter_block(lo, b);
    if (last < start) {
        store_params(lo, b);
    }
    for (i = start; i < block->nops; i++) {
        const SsaOp *op = &f->ops[block->ops[i]];

        if (op->code == OP_LEAVE) {
            if (!leave(lo, block, i)) {
                return 0;
            }
            break;
        }
        load_args(lo, op);
        lower_op(lo, op);
        if (i == last) {
            store_params(lo, b);
        }
    }
    return 1;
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

int ssa_lower_naive(SsaFunc *f, Image *im)
{
    SsaLower lo;
    int room;
    int b;

    if (f->nrpo == 0 || im->code[f->begin].op != OP_ENTER) {
        return -1;
    }
    room = ssa_lower_room(f, im->count, -1);
    if (room < 0) {
        return -1;
    }
    ssa_lower_bind_labels(f, im);
    ssa_lower_setup(&lo, f, room);
    ssa_lower_count_uses(&lo);
    for (b = 0; b < f->nblocks; b++) {
        if (!emit_block(&lo, b)) {
            return -1;
        }
    }
    if (lo.enter < 0) {
        return -1;
    }
    lo.out[lo.enter].imm = lo.frame + 4u * (uint32_t)lo.nslots;
    splice(f, im, lo.out, lo.n);
    return lo.nslots;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
