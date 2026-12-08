/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#include <stdlib.h>

/* Calls, the callee's argument prologue and the variadic operations
 * (spec/abi/c-calling-v1.md#calls and #variadic-functions). */

static Obj *direct_callee(const Node *n)
{
    const Node *f = n->lhs;

    if (f->kind == ND_ADDR && f->lhs->kind == ND_VAR && f->lhs->obj->is_function) {
        return f->lhs->obj;
    }
    return NULL;
}

/* Pushes the result pointer, the arguments and the variadic word count, then calls. The result
 * is left as the convention says: nothing, a scalar word or the result pointer. */
void gen_call(Gen *g, Node *n)
{
    const Type *ft = n->func_type;
    Obj *callee = direct_callee(n);
    uint32_t variadic_words = 0;
    int words = 0;
    int push = n->type->kind == TY_VOID ? 0 : 1;
    Node *arg;
    int i = 0;

    if (!g->inline_scan && g->inline_static_leaves && callee != NULL &&
        callee->inline_policy != INLINE_NEVER && callee->inline_policy != INLINE_ALWAYS &&
        gen_inline_static_call(g, n, callee)) {
        return;
    }
    if (type_is_record(n->type)) {
        if (n->obj == NULL) {
            gen_internal_error(n, "a record result outside a function");
            return;
        }
        gen_imm(g, OP_LEAL, (uint32_t)gen_slot(g, n->obj));
        words++;
    }
    for (arg = n->args; arg != NULL; arg = arg->next, i++) {
        uint32_t arg_words = 1;

        if (type_is_record(arg->type)) {
            arg_words = (uint32_t)gen_push_record(g, arg);
        } else {
            gen_expr(g, arg);
        }
        if (ft->is_variadic && i >= ft->param_count) {
            variadic_words += arg_words;
        }
        words += (int)arg_words;
    }
    if (ft->is_variadic) {
        gen_imm(g, OP_LIT, variadic_words);
        words++;
    }
    if (callee != NULL) {
        if (g->inline_scan) {
            n->value = (uint32_t)g->im->count + 2;
        } else if (g->inline_planned && n->value == 1 &&
                   (g->inline_depth == 0 || callee->inline_policy == INLINE_ALWAYS)) {
            gen_inline_body(g, callee, n);
            return;
        }
        gen_jump(g, OP_CALL, gen_obj_ref(g, callee));
        gen_set_effect(g, g->im->count - 1, words, push);
        return;
    }
    gen_expr(g, n->lhs);
    if (g->inline_scan) {
        n->value = (uint32_t)g->im->count + 2;
    }
    gen_op(g, OP_CALLI);
    gen_set_effect(g, g->im->count - 1, words + 1, push);
}

/* Copies the W variadic words below the count into a frame extension at RSP - 4W. */
static void gen_variadic_prologue(Gen *g)
{
    int fits = gen_new_label(g);
    int loop = gen_new_label(g);
    int done = gen_new_label(g);

    gen_imm(g, OP_STL, (uint32_t)g->count_slot);
    gen_imm(g, OP_RDCTX, 1);
    gen_imm(g, OP_LDL, (uint32_t)g->count_slot);
    gen_imm(g, OP_LIT, 2);
    gen_op(g, OP_SHL);
    gen_op(g, OP_SUB);
    gen_op(g, OP_DUP);
    gen_imm(g, OP_RDCTX, 4);
    gen_op(g, OP_ULT);
    gen_jump(g, OP_JZ, fits);
    gen_imm(g, OP_ENTER, 0xFFFFFFFCu); /* always traps with reason 4 */
    gen_label(g, fits);
    gen_op(g, OP_DUP);
    gen_imm(g, OP_STL, (uint32_t)g->va_slot);
    gen_imm(g, OP_WRCTX, 1);
    gen_label(g, loop);
    gen_imm(g, OP_LDL, (uint32_t)g->count_slot);
    gen_jump(g, OP_JZ, done);
    gen_imm(g, OP_LDL, (uint32_t)g->count_slot);
    gen_imm(g, OP_LIT, 1);
    gen_op(g, OP_SUB);
    gen_op(g, OP_DUP);
    gen_imm(g, OP_STL, (uint32_t)g->count_slot);
    gen_imm(g, OP_LIT, 2);
    gen_op(g, OP_SHL);
    gen_imm(g, OP_LDL, (uint32_t)g->va_slot);
    gen_op(g, OP_ADD);
    gen_op(g, OP_STORE);
    gen_jump(g, OP_JMP, loop);
    gen_label(g, done);
}

/* Pops the caller's words into the frame: the variadic part, the parameters from the last one
 * back, then the result pointer. */
void gen_prologue_args(Gen *g, Obj *fn)
{
    Obj **params;
    Obj *p;
    int count = 0;

    if (fn->type->is_variadic) {
        gen_variadic_prologue(g);
    }
    for (p = fn->params; p != NULL; p = p->next_param) {
        count++;
    }
    params = malloc(sizeof *params * (size_t)(count > 0 ? count : 1));
    if (params == NULL) {
        abort();
    }
    count = 0;
    for (p = fn->params; p != NULL; p = p->next_param) {
        params[count++] = p;
    }
    while (count > 0) {
        p = params[--count];
        if (type_is_record(p->type)) {
            gen_pop_record(g, gen_slot(g, p), p->type->size);
        } else {
            gen_imm(g, OP_STL, (uint32_t)gen_slot(g, p));
        }
    }
    free(params);
    if (type_is_record(fn->type->base)) {
        gen_imm(g, OP_STL, (uint32_t)g->ret_slot);
    }
}

void gen_va_start(Gen *g, Node *n)
{
    gen_imm(g, OP_LDL, (uint32_t)g->va_slot);
    gen_addr(g, n->lhs);
    gen_op(g, OP_STORE);
}

/* ap -> the argument's address, advancing ap past its words; a scalar is then loaded. */
void gen_va_arg(Gen *g, Node *n)
{
    const Type *t = n->type;
    uint32_t step = type_is_record(t) ? ((uint32_t)t->size + 3u) & ~3u : 4u;

    if (g->loop_stack != NULL) {
        loop_stack_unsafe_memory(g->loop_stack);
    }
    gen_addr(g, n->lhs);
    gen_op(g, OP_DUP);
    gen_op(g, OP_LOAD);
    gen_op(g, OP_DUP);
    gen_imm(g, OP_LIT, step);
    gen_op(g, OP_ADD);
    gen_op(g, OP_ROT);
    gen_op(g, OP_STORE);
    if (!type_is_record(t)) {
        gen_op(g, OP_LOAD);
        gen_convert(g, ty_uint, t);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
