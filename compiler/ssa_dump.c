/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ssa.h"

/* The text form of a lifted function, one line per block header, operation and exit stack:
 *
 *   function NAME
 *   block B<n> preds B<a>,B<b> succs ... idom B<d> depth <k> params v<i>,...
 *     v<n> = <MNEMONIC>[.tracked|.fresh|.device] <operands> [m<in> [-> m<out>]] [@<base>]
 *     exit v<i>,...
 *
 * An empty list or a missing dominator prints as "-". Operands are the immediate or symbol, then
 * the values, separated by ", "; a branch names its target block. A variable's parameter prints
 * as an operation after its block's header, "PHI <offset>" or "PHI.memory" with the value from
 * each predecessor, "-" from an unreachable one; the entry block lists SSA_UNDEF and SSA_MEMORY
 * first when the function has them. The memory states are the operations that made them. A base
 * is @<symbol>:<lo>..<hi>, @frame:<lo>..<hi>, with * for an unknown range, or @ptr. */

static void put_int(Buffer *out, int v)
{
    char digits[12];
    unsigned int u = v < 0 ? 0u - (unsigned int)v : (unsigned int)v;
    int n = 0;

    do {
        digits[n++] = (char)('0' + u % 10u);
        u /= 10u;
    } while (u != 0);
    if (v < 0) {
        buf_putc(out, '-');
    }
    while (n > 0) {
        buf_putc(out, digits[--n]);
    }
}

/* Prints " " then PREFIX<n> for each of the list, separated by ",", or " -". */
static void put_list(Buffer *out, const char *prefix, const int *list, int n)
{
    int i;

    buf_putc(out, ' ');
    if (n == 0) {
        buf_putc(out, '-');
    }
    for (i = 0; i < n; i++) {
        buf_puts(out, i > 0 ? "," : "");
        buf_puts(out, prefix);
        put_int(out, list[i]);
    }
}

static void put_header(Buffer *out, const SsaFunc *f, int b)
{
    const SsaBlock *block = &f->blocks[b];

    buf_puts(out, "block B");
    put_int(out, b);
    buf_puts(out, " preds");
    put_list(out, "B", block->preds, block->npreds);
    buf_puts(out, " succs");
    put_list(out, "B", block->succs, block->nsuccs);
    buf_puts(out, " idom");
    put_list(out, "B", &block->idom, block->idom >= 0);
    buf_puts(out, " depth ");
    put_int(out, block->loop_depth);
    if (f->rpo_index[b] < 0) {
        buf_puts(out, " unreachable\n");
        return;
    }
    buf_puts(out, " params");
    put_list(out, "v", block->params, block->nparams);
    buf_putc(out, '\n');
}

static void put_mnemonic(Buffer *out, const SsaOp *op)
{
    static const char *const access[] = { "", ".tracked", ".fresh", ".device" };

    if (op->code == SSA_PARAM || op->code == SSA_UNDEF || op->code == SSA_MEMORY) {
        buf_puts(out, op->code == SSA_PARAM ? "PARAM" : op->code == SSA_UNDEF ? "UNDEF" : "MEMORY");
        return;
    }
    if (op->code == SSA_PHI) {
        buf_puts(out, op->imm == SSA_MEMORY_VAR ? "PHI.memory" : "PHI");
        return;
    }
    buf_puts(out, op_mnemonic(op->code));
    if (op->access < sizeof access / sizeof access[0]) {
        buf_puts(out, access[op->access]);
    }
}

/* The immediate as signed decimal, or the symbol: a branch's block, else its name plus offset. */
static int put_immediate(Buffer *out, const SsaFunc *f, const SsaOp *op)
{
    const Image *im = f->im;

    if ((op->kind == OPND_IMM && op->code != SSA_PARAM) ||
        (op->code == SSA_PHI && op->imm != SSA_MEMORY_VAR)) {
        buf_putc(out, ' ');
        put_int(out, (int)op->imm);
        return 1;
    }
    if (op->kind != OPND_REF || op->ref < 0 || op->ref >= f->nsyms) {
        return 0;
    }
    if ((op->code == OP_JMP || op->code == OP_JZ) && f->sym_block[op->ref] >= 0) {
        buf_puts(out, " B");
        put_int(out, f->sym_block[op->ref]);
        return 1;
    }
    if (op->ref >= im->sym_count) {
        return 0;
    }
    buf_putc(out, ' ');
    if (im->syms[op->ref].name != NULL) {
        buf_puts(out, im->syms[op->ref].name);
    } else {
        buf_puts(out, "__L");
        put_int(out, op->ref);
    }
    if (op->imm != 0) {
        buf_putc(out, '+');
        put_int(out, (int)op->imm);
    }
    return 1;
}

static void put_base(Buffer *out, const SsaFunc *f, const SsaOp *op)
{
    const Image *im = f->im;
    int named = op->base_ref >= 0 && op->base_ref < im->sym_count;

    if (op->base == SSA_BASE_POINTER) {
        buf_puts(out, " @ptr");
        return;
    }
    if (op->base == SSA_BASE_FRAME) {
        buf_puts(out, " @frame:");
    } else if (named && im->syms[op->base_ref].name != NULL) {
        buf_puts(out, " @");
        buf_puts(out, im->syms[op->base_ref].name);
        buf_putc(out, ':');
    } else {
        buf_puts(out, " @__L");
        put_int(out, op->base_ref);
        buf_putc(out, ':');
    }
    if (op->base_hi == 0x7fffffff) {
        buf_putc(out, '*');
        return;
    }
    put_int(out, op->base_lo);
    buf_puts(out, "..");
    put_int(out, op->base_hi);
}

static void put_op(Buffer *out, const SsaFunc *f, int id)
{
    const SsaOp *op = &f->ops[id];
    int any;
    int i;

    buf_puts(out, "  v");
    put_int(out, id);
    buf_puts(out, " = ");
    put_mnemonic(out, op);
    any = put_immediate(out, f, op);
    for (i = 0; i < op->nargs; i++) {
        buf_puts(out, any ? ", " : " ");
        if (op->args[i] < 0) {
            buf_putc(out, '-');
        } else {
            buf_putc(out, 'v');
            put_int(out, op->args[i]);
        }
        any = 1;
    }
    if (op->mem_in >= 0) {
        buf_puts(out, " m");
        put_int(out, op->mem_in);
    }
    if (op->mem_out >= 0) {
        buf_puts(out, " -> m");
        put_int(out, op->mem_out);
    }
    if (op->base != SSA_BASE_NONE) {
        put_base(out, f, op);
    }
    buf_putc(out, '\n');
}

void ssa_dump(const SsaFunc *f, const char *name, Buffer *out)
{
    int b;
    int i;

    buf_puts(out, "function ");
    buf_puts(out, name);
    buf_putc(out, '\n');
    for (b = 0; b < f->nblocks; b++) {
        const SsaBlock *block = &f->blocks[b];

        put_header(out, f, b);
        if (f->rpo_index[b] < 0) {
            continue;
        }
        if (b == 0 && f->undef >= 0) {
            put_op(out, f, f->undef);
        }
        if (b == 0 && f->memory >= 0) {
            put_op(out, f, f->memory);
        }
        for (i = 0; i < block->nparams; i++) {
            if (f->ops[block->params[i]].code == SSA_PHI) {
                put_op(out, f, block->params[i]);
            }
        }
        for (i = 0; i < block->nops; i++) {
            put_op(out, f, block->ops[i]);
        }
        buf_puts(out, "  exit");
        put_list(out, "v", block->exit_stack, block->exit_depth);
        buf_putc(out, '\n');
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
