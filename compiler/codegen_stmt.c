/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"


/* Statements, local initializers and returns. Each statement starts and ends with the
 * function's part of the data stack empty. */

void gen_push_jump(Gen *g, const Node *target, int break_id, int continue_id)
{
    g->jumps = gen_grow(g->jumps, &g->jump_cap, g->jump_count + 1, sizeof *g->jumps);
    g->jumps[g->jump_count].target = target;
    g->jumps[g->jump_count].break_id = break_id;
    g->jumps[g->jump_count].continue_id = continue_id;
    g->jump_count++;
}

static const Jump *find_jump(Gen *g, const Node *target)
{
    int i;

    for (i = g->jump_count - 1; i >= 0; i--) {
        if (g->jumps[i].target == target) {
            return &g->jumps[i];
        }
    }
    return NULL;
}

static void gen_break(Gen *g, Node *n)
{
    const Jump *j = find_jump(g, n->target);

    if (j == NULL || (n->kind == ND_CONTINUE && j->continue_id < 0)) {
        gen_internal_error(n, "this jump");
        return;
    }
    gen_jump(g, OP_JMP, n->kind == ND_BREAK ? j->break_id : j->continue_id);
}

/* Frame slots are word aligned, so a string is stored a word at a time where it can be. */
static void gen_init_bytes(Gen *g, int32_t base, const InitItem *item, int zero_filled)
{
    int k = 0;

    while (k < item->len) {
        int32_t at = base + item->offset + k;
        uint32_t w = 0;
        int width = (at % 4 == 0 && k + 4 <= item->len) ? 4 : 1;
        int i;

        for (i = width - 1; i >= 0; i--) {
            w = (w << 8) | (unsigned char)item->bytes[k + i];
        }
        if (w != 0 || !zero_filled) {
            gen_imm(g, OP_LIT, w);
            if (width == 4) {
                gen_imm(g, OP_STL, (uint32_t)at);
            } else {
                gen_imm(g, OP_LEAL, (uint32_t)at);
                gen_op(g, OP_STOREB);
            }
        }
        k += width;
    }
}

static void gen_init_item(Gen *g, int32_t base, const InitItem *item, int zero_filled)
{
    int32_t at = base + item->offset;

    if (item->bytes != NULL) {
        gen_init_bytes(g, base, item, zero_filled);
    } else if (type_is_record(item->type)) {
        gen_imm(g, OP_LEAL, (uint32_t)at);
        gen_copy_value(g, item->expr, item->type);
        gen_op(g, OP_DROP);
    } else {
        gen_expr(g, item->expr);
        if (gen_is_word(item->type) && item->offset % 4 == 0) {
            gen_imm(g, OP_STL, (uint32_t)at);
        } else {
            gen_imm(g, OP_LEAL, (uint32_t)at);
            gen_store(g, item->type);
        }
    }
}

/* These expressions can read only constants and distinct automatic storage. */
static int independent_init_value(const Node *value, const Obj *target)
{
    if (value->kind == ND_NUM) {
        return 1;
    }
    if (value->type->is_volatile) {
        return 0;
    }
    while (value->kind == ND_MEMBER) {
        value = value->lhs;
    }
    return value->kind == ND_VAR && value->obj->is_local && value->obj != target;
}

static int independent_init_word(const Node *value, const Obj *target)
{
    if (value->kind == ND_ADD || value->kind == ND_SUB || value->kind == ND_MUL) {
        return independent_init_value(value->lhs, target) && independent_init_value(value->rhs, target);
    }
    return independent_init_value(value, target);
}

static int full_word_initializer(const Obj *obj, const Init *init)
{
    const InitItem *item;
    int offset = 0;

    if (obj->type->is_volatile) {
        return 0;
    }
    for (item = init->items; item != NULL; item = item->next) {
        if (item->offset != offset || !gen_is_word(item->type) || item->type->is_volatile ||
            item->expr == NULL || !independent_init_word(item->expr, obj)) {
            return 0;
        }
        offset += 4;
    }
    return offset == obj->type->size && !type_has_volatile_storage(obj->type);
}

void gen_local_init(Gen *g, Obj *obj, Init *init)
{
    int32_t base = gen_slot(g, obj);
    const InitItem *item;

    if (init == NULL) {
        return;
    }
    if (init->zero_fill && !full_word_initializer(obj, init)) {
        gen_zero_slot(g, base, obj->type->size);
    }
    for (item = init->items; item != NULL; item = item->next) {
        gen_init_item(g, base, item, init->zero_fill);
    }
}

/* With value NULL this is the fall-through at the end of the body: main returns 0, a record
 * function its result pointer and any other non-void function 0. */
void gen_return(Gen *g, Node *value)
{
    const Type *ret = g->fn->type->base;

    if (type_is_record(ret)) {
        gen_imm(g, OP_LDL, (uint32_t)g->ret_slot);
        if (value != NULL) {
            gen_copy_value(g, value, ret);
        }
    } else if (value != NULL && value->type->kind != TY_VOID) {
        gen_expr(g, value);
    } else if (value != NULL) {
        gen_discard(g, value);
    } else if (ret->kind != TY_VOID) {
        gen_imm(g, OP_LIT, 0);
    }
    if (g->inline_depth > 0) {
        gen_jump(g, OP_JMP, g->inline_exit);
        return;
    }
    gen_op(g, OP_LEAVE);
    gen_op(g, g->fn->is_interrupt ? OP_IRET : OP_RET); /* a handler returns with IRET */
}

/* The label of a statement that is only a break, continue or goto, or -1. */
static int jump_only(Gen *g, Node *n)
{
    const Jump *j;

    while (n->kind == ND_BLOCK && n->body != NULL && n->body->next == NULL) {
        n = n->body;
    }
    if (n->kind == ND_GOTO) {
        return gen_label_ref(g, n->label->id);
    }
    if (n->kind != ND_BREAK && n->kind != ND_CONTINUE) {
        return -1;
    }
    j = find_jump(g, n->target);
    if (j == NULL) {
        return -1;
    }
    return n->kind == ND_BREAK ? j->break_id : j->continue_id;
}

/* An else-if chain is walked in a loop, so its length costs no host recursion. An if whose
 * only statement jumps, with no else, jumps there when its condition holds. */
static void gen_if(Gen *g, Node *n)
{
    int end = gen_new_label(g);

    for (;;) {
        int els;
        int target = n->els == NULL ? jump_only(g, n->then) : -1;

        if (target >= 0) {
            gen_branch_true(g, n->cond, target);
            break;
        }
        els = gen_new_label(g);
        gen_branch_false(g, n->cond, els);
        gen_stmt(g, n->then);
        if (n->els == NULL) {
            gen_label(g, els);
            break;
        }
        gen_jump(g, OP_JMP, end);
        gen_label(g, els);
        if (n->els->kind != ND_IF) {
            gen_stmt(g, n->els);
            break;
        }
        n = n->els;
    }
    gen_label(g, end);
}

/* while, do and for: top, continue and break labels around cond, body and inc. */
static void gen_loop(Gen *g, Node *n)
{
    int top = gen_new_label(g);
    int next = gen_new_label(g);
    int end = gen_new_label(g);

    if (n->kind == ND_FOR && n->for_init != NULL) {
        gen_stmt(g, n->for_init);
    }
    if (g->loop_stack != NULL) {
        loop_stack_open(g->loop_stack, g->fn, n, top, next, end);
    }
    gen_push_jump(g, n, end, next);
    gen_label(g, top);
    if (n->kind != ND_DO && n->cond != NULL) {
        gen_branch_false(g, n->cond, end);
    }
    gen_stmt(g, n->body);
    gen_label(g, next);
    if (n->kind == ND_FOR && n->inc != NULL) {
        gen_discard(g, n->inc);
    }
    if (n->kind == ND_DO) {
        gen_branch_false(g, n->cond, end);
    }
    gen_jump(g, OP_JMP, top);
    gen_label(g, end);
    g->jump_count--;
    if (g->loop_stack != NULL) {
        loop_stack_close(g->loop_stack);
    }
}

static void gen_labeled(Gen *g, Node *n)
{
    int id;

    if (n->kind == ND_LABEL) {
        id = gen_label_ref(g, n->label->id);
    } else {
        id = gen_case_label(g, n);
    }
    if (id < 0) {
        gen_internal_error(n, "this label");
        return;
    }
    gen_label(g, id);
    gen_stmt(g, n->body);
}

void gen_stmt(Gen *g, Node *n)
{
    Node *s;

    switch (n->kind) {
    case ND_BLOCK:
        for (s = n->body; s != NULL; s = s->next) {
            gen_stmt(g, s);
        }
        return;
    case ND_EXPR_STMT: gen_discard(g, n->lhs); return;
    case ND_DECL: gen_local_init(g, n->obj, n->init); return;
    case ND_IF: gen_if(g, n); return;
    case ND_WHILE:
    case ND_DO:
    case ND_FOR: gen_loop(g, n); return;
    case ND_SWITCH: gen_switch(g, n); return;
    case ND_CASE:
    case ND_DEFAULT:
    case ND_LABEL: gen_labeled(g, n); return;
    case ND_BREAK:
    case ND_CONTINUE: gen_break(g, n); return;
    case ND_RETURN: gen_return(g, n->lhs); return;
    case ND_GOTO: gen_jump(g, OP_JMP, gen_label_ref(g, n->label->id)); return;
    case ND_ASM: gen_asm(g, n); return;
    default: gen_internal_error(n, "this statement"); return;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
