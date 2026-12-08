/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa_lower.h"

#include <string.h>

/*
 * Which values of a block stay on the stack from their definition to their one use
 * (ssa_lower_settle_temps, ssa_lower.h). A simulated stack holds the temporaries in the order the
 * code leaves them. An operation takes in place the operands that are on top in order; a
 * temporary it cannot take so goes to a slot instead.
 *
 * Step 4 settles in tree order. The tree walker pushed every operand where the expression has it,
 * but a leaf (a constant, or a value with a home) has no operation of its own and is pushed only
 * when its consumer asks. For op(leaf, T) that comes after T, out of order. Here such a leaf is
 * pushed early instead, at the operation where T's tree starts (its first operation, the start of
 * the first temporary it takes in place, and so on down), so op takes both in place. A leaf moves
 * only past operations that cannot change it: it is pure, its home holds it until its last use,
 * and a value made inside T's tree is not moved before its making.
 */

/* The k leading operands of op that are the top k words of stack[0, depth) in order. */
static int matched(const char *temp, const int *stack, const SsaOp *op, int depth)
{
    int k;
    int i;

    for (k = op->nargs < depth ? op->nargs : depth; k > 0; k--) {
        for (i = 0; i < k && temp[op->args[i]] && stack[depth - k + i] == op->args[i]; i++) {
        }
        if (i == k) {
            return k;
        }
    }
    return 0;
}

int ssa_lower_reversible(const SsaOp *op)
{
    return op->code < SSA_PARAM && op->code != OP_RET && op->nargs == 2;
}

int ssa_lower_order(int code)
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

/* 1 when op, with no leading temporary in place, may take its second operand, a temporary on top,
 * in place and its first pushed after it. */
static int reversed(const char *temp, const int *stack, const SsaOp *op, int depth)
{
    return ssa_lower_reversible(op) && depth > 0 && op->args[1] >= 0 && temp[op->args[1]] &&
           stack[depth - 1] == op->args[1];
}

static int is_temp(const char *temp, int v)
{
    return v >= 0 && temp[v];
}

/* 1 when operand v of an operation of block b may be pushed before the operation at index at: no
 * value, a constant, a parameter, a value of another block, or one made before at. */
static int early(const SsaFunc *f, const SsaTree *t, int b, int v, int at)
{
    const SsaOp *op;

    if (v < 0 || v == f->undef) {
        return 1;
    }
    op = &f->ops[v];
    return op->block != b || !ssa_lower_is_insn_value(op) || ssa_lower_is_constant(op) || t->at[v] < at;
}

/* 1 when op can take its operands up to m, a temporary, in tree order: the q temporaries among them
 * the top q words of stack in order, and each leaf before one of them early at that one's start. */
static int fits(const SsaFunc *f, const char *temp, const int *stack, int depth, const SsaOp *op, int b,
                const SsaTree *t, int m, int *q)
{
    int n = 0;
    int at = -1;
    int a;
    int k;

    for (a = 0; a <= m; a++) {
        n += is_temp(temp, op->args[a]);
    }
    if (!is_temp(temp, op->args[m]) || n > depth) {
        return 0;
    }
    for (a = m, k = depth - 1; a >= 0; a--) {
        if (is_temp(temp, op->args[a])) {
            if (stack[k] != op->args[a]) {
                return 0;
            }
            at = t->start[k--];
        } else if (!early(f, t, b, op->args[a], at)) {
            return 0;
        }
    }
    *q = n;
    return 1;
}

/* The operands op takes in place in tree order, up to its last temporary for which that works,
 * with the temporaries among them in *q; 0 when none. A RET keeps its own rule. */
static int tree_extent(const SsaFunc *f, const char *temp, const int *stack, int depth, const SsaOp *op,
                       int b, const SsaTree *t, int *q)
{
    int m;

    if (op->code >= SSA_PARAM || op->code == OP_RET) {
        return 0;
    }
    for (m = op->nargs - 1; m >= 0; m--) {
        if (fits(f, temp, stack, depth, op, b, t, m, q)) {
            return m + 1;
        }
    }
    return 0;
}

/* Clears temporary v, which its operation cannot take in place, and takes it off the stack. */
static int clear(char *temp, int *stack, int *start, int depth, int v)
{
    int s;

    temp[v] = 0;
    for (s = 0; s < depth && stack[s] != v; s++) {
    }
    if (s == depth) {
        return depth;
    }
    memmove(stack + s, stack + s + 1, sizeof *stack * (size_t)(depth - s - 1));
    if (start != NULL) {
        memmove(start + s, start + s + 1, sizeof *start * (size_t)(depth - s - 1));
    }
    return depth - 1;
}

void ssa_lower_settle_temps(const SsaFunc *f, char *temp, int *stack, int b, SsaTree *tree)
{
    const SsaBlock *block = &f->blocks[b];
    int *start = tree != NULL ? tree->start : NULL;
    int depth = 0;
    int i;
    int a;

    for (i = 0; i < block->nops; i++) {
        const SsaOp *op = &f->ops[block->ops[i]];
        int k = matched(temp, stack, op, depth);
        int q = k;
        int r = 0;
        int first;

        if (tree != NULL) {
            int n = 0;
            int c = tree_extent(f, temp, stack, depth, op, b, tree, &n);

            r = k == 0 && reversed(temp, stack, op, depth) &&
                (c == 0 || ssa_lower_order(op->code) != SSA_ORDER_SWAP);
            if (!r && c > k) {
                k = c;
                q = n;
            }
        }
        for (a = k; a < op->nargs; a++) {
            if (is_temp(temp, op->args[a]) && !(r && a == 1)) {
                depth = clear(temp, stack, start, depth, op->args[a]);
            }
        }
        first = q + r > 0 && start != NULL ? start[depth - q - r] : i;
        depth -= q + r;
        if (temp[op->id]) {
            if (start != NULL) {
                start[depth] = first;
            }
            stack[depth++] = op->id;
        }
        if (tree != NULL) {
            tree->at[op->id] = i;
            tree->rev[op->id] = (char)r;
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
