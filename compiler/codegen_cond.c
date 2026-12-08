/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

/*
 * Conditions compile as jumps to a true or a false label, never as a 0 or 1 that is then
 * tested. An && or || chain is walked on the spine, so its length costs no host recursion, and
 * each operand is evaluated left to right and only while the result is still open (C99 6.5.13,
 * 6.5.14). A ! flips the sense of the jump. Any other operand is evaluated once as a value and
 * tested against zero.
 */

static void gen_branch(Gen *g, Node *n, int label, int sense);

/* A chain of && (kind) or || jumps to label when its result is sense. */
static void gen_branch_chain(Gen *g, Node *n, int label, int sense)
{
    int direct = (n->kind == ND_LOGOR) == (sense != 0);
    int skip = direct ? -1 : gen_new_label(g);
    int base = gen_flatten(g, n, n->kind);
    int i;

    /* An && jumps out when an operand is false, an || when one is true. Otherwise only the
     * last operand decides, and an earlier one that settles the result skips past it. */
    for (i = base; i < g->spine_len; i++) {
        if (direct || i == g->spine_len - 1) {
            gen_branch(g, g->spine[i], label, sense);
        } else {
            gen_branch(g, g->spine[i], skip, !sense);
        }
    }
    g->spine_len = base;
    if (!direct) {
        gen_label(g, skip);
    }
}

/* Jumps to label when n is nonzero (sense 1) or zero (sense 0). */
static void gen_branch(Gen *g, Node *n, int label, int sense)
{
    while (n->kind == ND_NOT) {
        n = n->lhs;
        sense = !sense;
    }
    if (n->kind == ND_LOGAND || n->kind == ND_LOGOR) {
        gen_branch_chain(g, n, label, sense);
        return;
    }
    gen_expr(g, n);
    if (sense) {
        gen_imm(g, OP_LIT, 0);
        gen_op(g, OP_EQ);
    }
    gen_jump(g, OP_JZ, label);
}

void gen_branch_false(Gen *g, Node *n, int label)
{
    gen_branch(g, n, label, 0);
}

void gen_branch_true(Gen *g, Node *n, int label)
{
    gen_branch(g, n, label, 1);
}

/* The value of an && or || chain: 1 or 0 from its jumps. */
void gen_logical(Gen *g, Node *n)
{
    int no = gen_new_label(g);
    int end = gen_new_label(g);

    gen_branch_false(g, n, no);
    gen_imm(g, OP_LIT, 1);
    gen_jump(g, OP_JMP, end);
    gen_label(g, no);
    gen_imm(g, OP_LIT, 0);
    gen_label(g, end);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
