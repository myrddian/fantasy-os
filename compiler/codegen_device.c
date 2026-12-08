/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

/* Language counts never select MOVE's raw reverse bit. Evaluate all arguments even
 * for an out-of-range count and return it unchanged without touching either address. */
void gen_block_transfer(Gen *g, Node *n)
{
    gen_expr(g, n->args);
    if (n->args->kind == ND_NUM && n->args->value <= 0x7fffffffu) {
        gen_op(g, (Op)n->value);
        gen_set_effect(g, g->im->count - 1, 3, 1);
        return;
    }
    int invalid = gen_new_label(g);
    int done = gen_new_label(g);

    gen_op(g, OP_DUP);
    gen_imm(g, OP_LIT, 0x80000000u);
    gen_op(g, OP_ULT);
    gen_jump(g, OP_JZ, invalid);
    gen_op(g, (Op)n->value);
    gen_set_effect(g, g->im->count - 1, 3, 1);
    gen_jump(g, OP_JMP, done);
    gen_label(g, invalid);
    gen_op(g, OP_ROT);
    gen_op(g, OP_DROP);
    gen_op(g, OP_SWAP);
    gen_op(g, OP_DROP);
    gen_label(g, done);
}

/* Keep the access adjacent to RDCTX 18. Even an explicit RAM read would replace
 * the reply. Stack bookkeeping after the sample can safely use RAM. */
static void access_reply(Gen *g, Op op)
{
    int at = emit_op(g->im, op);

    g->im->code[at].fixed = 1;
    at = emit_imm(g->im, OP_RDCTX, 18); /* emit may move the code array: index after it */
    g->im->code[at].fixed = 1;
}

/* addr out saved_ie -> out saved_ie data kind -> saved_ie kind. */
static void read_reply(Gen *g)
{
    gen_op(g, OP_ROT);
    access_reply(g, OP_LOAD);
    gen_op(g, OP_OVER);
    gen_imm(g, OP_PICK, 4);
    gen_op(g, OP_STORE);
    gen_op(g, OP_SWAP);
    gen_op(g, OP_DROP);
    gen_op(g, OP_ROT);
    gen_op(g, OP_DROP);
}

/* addr value saved_ie -> saved_ie value addr -> saved_ie kind. */
static void write_reply(Gen *g)
{
    gen_op(g, OP_ROT);
    gen_op(g, OP_ROT);
    gen_op(g, OP_SWAP);
    access_reply(g, OP_STORE);
}

void gen_scalar_access(Gen *g, Op op)
{
    int done = gen_new_label(g);

    gen_imm(g, OP_RDCTX, 7);
    gen_op(g, OP_DI);
    if (op == OP_LOAD) {
        read_reply(g);
    } else {
        write_reply(g);
    }
    gen_op(g, OP_SWAP);
    gen_jump(g, OP_JZ, done);
    gen_op(g, OP_EI);
    gen_label(g, done);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
