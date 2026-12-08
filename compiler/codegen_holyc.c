/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

/* Code for the HolyC32 additions (spec/lang/holyc32-v1.md): native-op intrinsics, which the C
 * builtins share, asm blocks and the routine that runs every file's top-level statements. */

/* The HolyC32 intrinsics and the C builtins that are one opcode (builtins.c): the operands,
 * then the opcode. */
void gen_native(Gen *g, Node *n)
{
    if (g->loop_stack != NULL) {
        g->loop_stack->raw_native = 1;
    }
    if ((Op)n->value == OP_RDCTX) {
        gen_imm(g, OP_RDCTX, n->lhs->value); /* the operand word, a constant code */
        return;
    }
    if ((Op)n->value == OP_WRCTX) {
        gen_expr(g, n->rhs);
        gen_imm(g, OP_WRCTX, n->lhs->value);
        return;
    }
    if (n->lhs != NULL) {
        gen_expr(g, n->lhs);
    }
    if (n->rhs != NULL) {
        gen_expr(g, n->rhs);
    }
    if (n->args != NULL && (Op)n->value != OP_LIVEPAIR) {
        gen_block_transfer(g, n);
    } else if ((Op)n->value == OP_LOAD || (Op)n->value == OP_STORE) {
        gen_scalar_access(g, (Op)n->value);
    } else {
        if (n->args != NULL) {
            gen_expr(g, n->args);
        }
        gen_op(g, (Op)n->value);
        gen_set_effect(g, g->im->count - 1, (n->lhs != NULL) + (n->rhs != NULL) + (n->args != NULL),
                       n->type->kind != TY_VOID);
    }
}

/* The block's instructions as written, each pinned against the peephole pass. */
void gen_asm(Gen *g, Node *n)
{
    const AsmInsn *a;

    for (a = n->asm_insns; a != NULL; a = a->next) {
        int i;

        if (a->ref != NULL) {
            i = emit_ref(g->im, (Op)a->op, gen_obj_ref(g, a->ref), 0);
        } else if (a->has_operand) {
            i = emit_imm(g->im, (Op)a->op, a->imm);
        } else {
            i = emit_op(g->im, (Op)a->op);
        }
        g->im->code[i].fixed = 1;
        g->im->code[i].form = (uint8_t)a->native_form;
    }
}

/* A CALL of each unit's top-level routine, in the order the files were given. */
void gen_toplevel_calls(Gen *g)
{
    int i;

    for (i = 0; i < g->prog->unit_count; i++) {
        if (g->prog->units[i].toplevel != NULL) {
            gen_jump(g, OP_CALL, gen_obj_ref(g, g->prog->units[i].toplevel));
            gen_set_effect(g, g->im->count - 1, 0, 0);
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
