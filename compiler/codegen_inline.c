/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#define INLINE_NODES 12

typedef struct Inline_Expression {
    Node nodes[INLINE_NODES];
    const Obj *parameter;
    Node *argument;
    int count;
    int used_argument;
    int seen_value;
} Inline_Expression;

static int is_integer_operation(NodeKind kind)
{
    return kind == ND_CAST || kind == ND_NEG || kind == ND_BITNOT || kind == ND_NOT ||
           (kind >= ND_ADD && kind <= ND_GE && kind != ND_DIV && kind != ND_MOD);
}

/* Prepare a bounded copy before emitting anything. Every node in the callee is pure integer
 * arithmetic. Its single parameter occurrence is replaced with the caller's converted value.
 * It must be the first value emitted, so evaluation sees the original caller's stack state. */
static Node *copy_expression(Inline_Expression *expr, Node *node)
{
    Node *copy;

    if (node == NULL || !type_is_integer(node->type) || expr->count == INLINE_NODES) {
        return NULL;
    }
    copy = &expr->nodes[expr->count++];
    if (node->kind == ND_VAR) {
        if (node->obj != expr->parameter || expr->seen_value) {
            return NULL;
        }
        expr->seen_value = 1;
        expr->used_argument = 1;
        return expr->argument;
    }
    if (node->kind == ND_NUM) {
        expr->seen_value = 1;
        return node;
    }
    if (!is_integer_operation(node->kind)) {
        return NULL;
    }
    *copy = *node;
    copy->lhs = copy_expression(expr, node->lhs);
    if (node->rhs != NULL) {
        copy->rhs = copy_expression(expr, node->rhs);
        if (copy->rhs == NULL) {
            return NULL;
        }
    }
    return copy->lhs != NULL ? copy : NULL;
}

/* Select a private definition with one return, at most one integer parameter and no locals.
 * Retain the emitted function so indirect calls and address uses still see its original ABI. */
static Node *single_return(const Obj *callee)
{
    const Type *type = callee->type;
    const Obj *param = callee->params;
    Node *statement;

    if (!callee->is_defined || callee->linkage != LINK_INTERNAL || callee->def_runtime ||
        callee->is_interrupt || !type->is_prototype || type->is_variadic ||
        type->param_count > 1 || !type_is_integer(type->base) || callee->locals != param ||
        (param != NULL && (param->next != NULL || !type_is_integer(param->type) ||
                           param->type->is_volatile))) {
        return NULL;
    }
    statement = callee->body->body;
    if (statement == NULL || statement->kind != ND_RETURN || statement->next != NULL) {
        return NULL;
    }
    return statement->lhs;
}

int gen_inline_static_call(Gen *g, Node *call, const Obj *callee)
{
    Node *value = single_return(callee);
    Inline_Expression expr;

    if (value == NULL || !call->func_type->is_prototype ||
        call->arg_count != callee->type->param_count) {
        return 0;
    }
    expr.parameter = callee->params;
    expr.argument = call->args;
    expr.count = 0;
    expr.used_argument = 0;
    expr.seen_value = 0;
    value = copy_expression(&expr, value);
    if (value == NULL || (expr.argument != NULL && !expr.used_argument)) {
        return 0;
    }
    gen_expr(g, value);
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
