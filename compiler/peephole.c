/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "peephole_internal.h"

/*
 * Peephole rewrites over the finished instruction list, before layout. The list is compacted
 * in place: each entry is appended to the output and the output's tail is then rewritten
 * until no rule applies, so one rewrite can enable the next. Every rule matches adjacent
 * entries only. A label is an entry of its own, so no rule ever spans a jump target, and data
 * words (OP_WORD) match no rule. The rules, each of which leaves every value, memory write
 * and control transfer of the program unchanged:
 *
 *   STL n; LDL n                  ->  DUP; STL n      reload of the value just stored
 *   LDL n; LDL n                  ->  LDL n; DUP
 *   PICK n; PUT n+1               ->  (nothing)       stores x_n over itself; DUP and OVER are
 *                                                     PICK 0 and PICK 1
 *   LIT a; ADD; LIT b; ADD        ->  LIT a+b; ADD    modulo 2^32, as ADD is
 *   LIT 0; ADD                    ->  (nothing)       x + 0 is x
 *   LIT 0; EQ; LIT 0; EQ; JZ L    ->  JZ L            !!x is 0 exactly when x is
 *   paired array word addresses -> one address plus a stack copy and offset
 *   JMP L, then label L           ->  label L         also when other labels come between
 *   entries after JMP, JMPI, RET, IRET or HALT, up to the next label or data word: removed,
 *   since only a label can be the target of a jump or a table
 *
 * peephole_fold.c folds constants and redundant masks, peephole_branch.c rewrites compares,
 * conditional jumps and the order of pure operands, and peephole_store.c drops narrowing before
 * a narrow store and joins constant offsets into a symbol's addend.
 *
 * Entries written in a HolyC32 asm block are pinned (Insn.fixed): no rule matches a pinned
 * entry, so none applies across, into or out of a block; dead-code removal keeps them; and a
 * pinned JMP or RET starts no dead code, so the code after a block is kept too.
 *
 * The frame rules are sound because the code generator reaches a volatile local through LEAL
 * and a load or store, never LDL or STL, so every LDL and STL here names an ordinary slot.
 * Only the clocks, the code size and the peak data-stack depth change (STL; LDL needs one
 * entry more for a moment). A rule is kept only while some test program exercises it.
 */

int peep_is_imm(const Insn *in, Op op, uint32_t v)
{
    return in->op == op && in->kind == OPND_IMM && in->imm == v;
}

int peep_is_op(const Insn *in, Op op)
{
    return in->op == op && in->kind == OPND_NONE;
}

static int same_slot(const Insn *a, Op op_a, const Insn *b, Op op_b)
{
    return a->op == op_a && b->op == op_b && a->kind == OPND_IMM && b->kind == OPND_IMM &&
           a->imm == b->imm;
}

void peep_set_op(Insn *in, Op op)
{
    in->op = op;
    in->kind = OPND_NONE;
    in->imm = 0;
    in->ref = -1;
}

int peep_is_lit(const Insn *in)
{
    return in->op == OP_LIT && in->kind == OPND_IMM;
}

int peep_is_pure_push(const Insn *in)
{
    return (in->op == OP_LIT && in->kind != OPND_NONE) ||
           ((in->op == OP_LDL || in->op == OP_LEAL) && in->kind == OPND_IMM);
}

int peep_is_compare(const Insn *in)
{
    return in->kind == OPND_NONE && (in->op == OP_EQ || in->op == OP_ULT || in->op == OP_LT ||
                                     in->op == OP_GT || in->op == OP_LE);
}

/* The number of unpinned entries at the end of out[0..n), up to 6 for the short rewrites. */
static int unpinned_tail(const Insn *out, int n)
{
    int k = 0;

    while (k < 6 && k < n && !out[n - 1 - k].fixed) {
        k++;
    }
    return k;
}

/* A word copy a[i] = a[i +/- k] can leave its destination address on the data stack.
 * Match two addresses with the same named base and ordinary frame local. The old source
 * address base + 4*(i +/- k) equals (base + 4*i) +/- 4*k modulo 2^32. Keep the original
 * element read before the store, with no intervening writes or calls. Frame writes and
 * expression stack bounds are preserved. */
static int share_index_address(Insn *out, int *n)
{
    enum { SOURCE = 8, COPY = 14, WORD_SHIFT = 2, SHARED_COPY = 11 };
    Insn *source;
    const Insn *destination;
    Insn delta;
    Insn adjust;
    int i;

    if (*n < COPY || !peep_is_op(&out[*n - 1], OP_STORE)) {
        return 0;
    }
    source = out + *n - COPY;
    destination = source + SOURCE;
    for (i = 0; i < COPY; i++) {
        if (source[i].fixed) {
            return 0;
        }
    }
    /* The address terms are `LIT base; LDL i`, then an optional source adjustment. */
    if (source[0].op != OP_LIT || source[0].kind != OPND_REF ||
        destination[0].op != OP_LIT || destination[0].kind != OPND_REF ||
        source[0].ref != destination[0].ref || source[0].imm != destination[0].imm ||
        !same_slot(&source[1], OP_LDL, &destination[1], OP_LDL) || !peep_is_lit(&source[2]) ||
        (!peep_is_op(&source[3], OP_ADD) && !peep_is_op(&source[3], OP_SUB))) {
        return 0;
    }
    /* Both scale the element index by four and add it to the base. */
    if (!peep_is_imm(&source[4], OP_LIT, WORD_SHIFT) || !peep_is_op(&source[5], OP_SHL) ||
        !peep_is_op(&source[6], OP_ADD) || !peep_is_op(&source[7], OP_LOAD) ||
        !peep_is_imm(&destination[2], OP_LIT, WORD_SHIFT) || !peep_is_op(&destination[3], OP_SHL) ||
        !peep_is_op(&destination[4], OP_ADD)) {
        return 0;
    }
    delta = source[2];
    adjust = source[3];
    delta.imm <<= WORD_SHIFT;

    /* Calculate the destination, read through its adjusted copy, then store. */
    source[2] = destination[2];
    peep_set_op(&source[3], OP_SHL);
    peep_set_op(&source[4], OP_ADD);
    peep_set_op(&source[5], OP_DUP);
    source[6] = delta;
    source[7] = adjust;
    peep_set_op(&source[8], OP_LOAD);
    peep_set_op(&source[9], OP_SWAP);
    peep_set_op(&source[10], OP_STORE);
    *n -= COPY - SHARED_COPY;
    return 1;
}

/* The depth a DUP, OVER or PICK copies, or -1. */
static int copy_depth(const Insn *in)
{
    if (peep_is_op(in, OP_DUP) || peep_is_op(in, OP_OVER)) {
        return in->op == OP_DUP ? 0 : 1;
    }
    return in->op == OP_PICK && in->kind == OPND_IMM && in->imm < 255u ? (int)in->imm : -1;
}

static int self_store(const Insn *t, int free)
{
    int depth = free >= 2 ? copy_depth(&t[-2]) : -1;

    return depth >= 0 && peep_is_imm(&t[-1], OP_PUT, (uint32_t)depth + 1u);
}

/* Rewrites the tail of out[0..*n) once, joining symbol addends with addends. Returns 1 when a
 * rule applied. */
static int rewrite_tail(Insn *out, int *n, int addends)
{
    Insn *t = out + *n;
    int free = unpinned_tail(out, *n);

    if (free >= 2 && same_slot(&t[-2], OP_STL, &t[-1], OP_LDL)) {
        t[-1] = t[-2];
        peep_set_op(&t[-2], OP_DUP);
        return 1;
    }
    if (free >= 2 && same_slot(&t[-2], OP_LDL, &t[-1], OP_LDL)) {
        peep_set_op(&t[-1], OP_DUP);
        return 1;
    }
    if (self_store(t, free)) {
        *n -= 2;
        return 1;
    }
    if (free >= 4 && peep_is_lit(&t[-4]) && peep_is_op(&t[-3], OP_ADD) && peep_is_lit(&t[-2]) &&
        peep_is_op(&t[-1], OP_ADD)) {
        t[-4].imm += t[-2].imm;
        *n -= 2;
        return 1;
    }
    if (free >= 2 && peep_is_imm(&t[-2], OP_LIT, 0) && peep_is_op(&t[-1], OP_ADD)) {
        *n -= 2;
        return 1;
    }
    if (free >= 5 && peep_is_imm(&t[-5], OP_LIT, 0) && peep_is_op(&t[-4], OP_EQ) &&
        peep_is_imm(&t[-3], OP_LIT, 0) && peep_is_op(&t[-2], OP_EQ) && t[-1].op == OP_JZ) {
        t[-5] = t[-1];
        *n -= 4;
        return 1;
    }
    if (peep_fold(t, n, free) || peep_branch(t, n, free) || peep_store(t, n, free, addends)) {
        return 1;
    }
    return share_index_address(out, n);
}

/* A jump to the label being appended, before any labels already there, becomes a fall-through. */
static void fall_through(Insn *out, int *n, int label)
{
    int j = *n;
    int k;

    while (j > 0 && out[j - 1].op == OP_LABEL) {
        j--;
    }
    if (j == 0 || out[j - 1].op != OP_JMP || out[j - 1].fixed || out[j - 1].kind != OPND_REF ||
        out[j - 1].ref != label || out[j - 1].imm != 0) {
        return;
    }
    for (k = j - 1; k < *n - 1; k++) {
        out[k] = out[k + 1];
    }
    (*n)--;
}

static int ends_flow(Op op)
{
    return op == OP_JMP || op == OP_JMPI || op == OP_RET || op == OP_IRET || op == OP_HALT;
}

static void rewrite(Image *im, int *positions, int addends)
{
    int n = 0;
    int dead = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        Insn in = im->code[i];

        if (positions != NULL) {
            positions[i] = n;
        }
        if (in.op == OP_LABEL || in.op == OP_WORD || in.fixed) {
            dead = 0;
        } else if (dead) {
            continue;
        }
        if (in.op == OP_LABEL) {
            fall_through(im->code, &n, in.ref);
            if (positions != NULL) {
                positions[i] = n;
            }
        }
        im->code[n++] = in;
        while (rewrite_tail(im->code, &n, addends)) {
        }
        dead = n > 0 && ends_flow(im->code[n - 1].op) && !im->code[n - 1].fixed;
    }
    if (positions != NULL) {
        positions[im->count] = n;
    }
    im->count = n;
}

void peephole(Image *im, int *positions)
{
    rewrite(im, positions, 1);
}

void peephole_lift(Image *im)
{
    rewrite(im, NULL, 0);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
