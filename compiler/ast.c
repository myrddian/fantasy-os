/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ast.h"

Node *node_new(Arena *a, NodeKind kind, const Token *tok)
{
    Node *n = arena_alloc(a, sizeof *n);

    n->kind = kind;
    n->tok = tok;
    return n;
}

Node *node_num(Arena *a, uint32_t value, Type *type, const Token *tok)
{
    Node *n = node_new(a, ND_NUM, tok);

    n->value = value;
    n->type = type;
    return n;
}

/* C99 6.3.2.1: an lvalue designates an object. A member is one when its struct is, and
 * p->m always is, because it is a member of *p. */
int node_is_lvalue(const Node *n)
{
    switch (n->kind) {
    case ND_VAR: return !n->obj->is_function;
    case ND_DEREF:
    case ND_COMPOUND_LIT: return 1;
    case ND_MEMBER: return node_is_lvalue(n->lhs);
    default: return 0;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
