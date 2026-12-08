/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include <string.h>

/* Statements (C99 6.8). Loops and switches are tracked so that break, continue and case
 * find their targets; labels have function scope. */

static Node *new_stmt(Parser *ps, NodeKind kind, const Token *tok)
{
    return node_new(ps->arena, kind, tok);
}

static Label *find_label(Parser *ps, const Token *name)
{
    Label *l;

    for (l = ps->fn->labels; l != NULL; l = l->next) {
        if (strcmp(l->name, name->text) == 0) {
            return l;
        }
    }
    l = arena_alloc(ps->arena, sizeof *l);
    l->name = name->text;
    l->tok = name;
    l->id = ps->prog->next_id;
    ps->prog->next_id++;
    l->next = ps->fn->labels;
    ps->fn->labels = l;
    return l;
}

static Node *parse_paren_condition(Parser *ps, const char *what)
{
    Node *e;

    ps_expect(ps, "(");
    e = sema_condition(ps, parse_expr(ps), what);
    ps_expect(ps, ")");
    return e;
}

/* Parses a loop body with n as the target of break and continue. */
static Node *loop_body(Parser *ps, Node *n)
{
    Node *outer_break = ps->breakable;
    Node *outer_loop = ps->loop;
    Node *body;

    ps->breakable = n;
    ps->loop = n;
    body = parse_stmt(ps);
    ps->breakable = outer_break;
    ps->loop = outer_loop;
    return body;
}

/* An else-if chain is built in a loop, so its length does not count as nesting. */
static Node *parse_if(Parser *ps, Node *n)
{
    Node *first = n;

    for (;;) {
        n->cond = parse_paren_condition(ps, "if");
        n->then = parse_stmt(ps);
        if (!ps_accept_keyword(ps, "else")) {
            return first;
        }
        if (!ps_at_keyword(ps, "if")) {
            n->els = parse_stmt(ps);
            return first;
        }
        n->els = new_stmt(ps, ND_IF, ps->tok);
        n = n->els;
        ps_advance(ps);
    }
}

static Node *parse_do(Parser *ps, Node *n)
{
    n->body = loop_body(ps, n);
    if (!ps_accept_keyword(ps, "while")) {
        ps_syntax_error(ps, "expected 'while'", NULL);
        return n;
    }
    n->cond = parse_paren_condition(ps, "do");
    ps_expect(ps, ";");
    return n;
}

static Node *parse_for(Parser *ps, Node *n)
{
    scope_push(ps);
    ps_expect(ps, "(");
    if (ps_at_declaration(ps)) {
        n->for_init = new_stmt(ps, ND_BLOCK, ps->tok);
        n->for_init->body = parse_declaration(ps, 0);
    } else if (!ps_accept(ps, ";")) {
        n->for_init = new_stmt(ps, ND_EXPR_STMT, ps->tok);
        n->for_init->lhs = sema_rvalue(ps, parse_expr(ps));
        ps_expect(ps, ";");
    }
    if (!ps_at(ps, ";")) {
        n->cond = sema_condition(ps, parse_expr(ps), "for");
    }
    ps_expect(ps, ";");
    if (!ps_at(ps, ")")) {
        n->inc = sema_rvalue(ps, parse_expr(ps));
    }
    ps_expect(ps, ")");
    n->body = loop_body(ps, n);
    scope_pop(ps);
    return n;
}

static Node *parse_jump(Parser *ps, Node *n)
{
    if (n->kind == ND_BREAK) {
        n->target = ps->breakable;
        if (n->target == NULL) {
            ps_error(ps, n->tok, "break outside of a loop or switch");
        }
    } else if (n->kind == ND_CONTINUE) {
        n->target = ps->loop;
        if (n->target == NULL) {
            ps_error(ps, n->tok, "continue outside of a loop");
        }
    } else {
        const Token *name = ps_expect_ident(ps);

        if (name != NULL) {
            n->label = find_label(ps, name);
        }
    }
    ps_expect(ps, ";");
    return n;
}

static Node *parse_return(Parser *ps, Node *n)
{
    Type *ret = ps->fn->type->base;
    Node *e;

    if (ps->fn == ps->unit->toplevel) {
        ps_error(ps, n->tok, "return outside a function");
    }
    if (ps_accept(ps, ";")) {
        if (ret->kind != TY_VOID) {
            ps_error(ps, n->tok, "non-void function should return a value");
        }
        return n;
    }
    e = parse_expr(ps);
    ps_expect(ps, ";");
    if (ret->kind == TY_VOID) {
        if (!sema_is_error(e) && e->type->kind != TY_VOID) {
            ps_error(ps, n->tok, "void function should not return a value");
        }
        n->lhs = e;
        return n;
    }
    n->lhs = sema_convert_assign(ps, ret, e, e->tok, "return");
    return n;
}

static Node *parse_label(Parser *ps, Node *n)
{
    n->label = find_label(ps, n->tok);
    if (n->label->defined) {
        ps_error(ps, n->tok, "redefinition of label '%s'", n->tok->text);
    }
    n->label->defined = 1;
    n->label->tok = n->tok;
    ps_advance(ps);
    ps_advance(ps);
    if (ps_at(ps, "}")) {
        ps_error(ps, ps->tok, "label at end of compound statement");
        return n;
    }
    n->body = parse_stmt(ps);
    return n;
}

typedef struct StmtKeyword {
    const char *name;
    NodeKind kind;
    Node *(*parse)(Parser *ps, Node *n);
} StmtKeyword;

static const StmtKeyword stmt_keywords[] = {
    {"if", ND_IF, parse_if},           {"while", ND_WHILE, NULL},
    {"do", ND_DO, parse_do},           {"for", ND_FOR, parse_for},
    {"switch", ND_SWITCH, parse_switch}, {"case", ND_CASE, parse_case},
    {"default", ND_DEFAULT, parse_default}, {"break", ND_BREAK, parse_jump},
    {"continue", ND_CONTINUE, parse_jump}, {"goto", ND_GOTO, parse_jump},
    {"return", ND_RETURN, parse_return}, {NULL, ND_BLOCK, NULL}};

/* HolyC32 adds the bare string print statement and asm blocks (holyc_statement). */
static Node *statement(Parser *ps)
{
    const Token *tok = ps->tok;
    Node *n = holyc_statement(ps);
    int i;

    if (n != NULL) {
        return n;
    }
    if (ps_at(ps, "{")) {
        return parse_compound(ps, 1);
    }
    if (ps_accept(ps, ";")) {
        return new_stmt(ps, ND_BLOCK, tok);
    }
    if (tok->kind == TK_IDENT && token_is(tok->next, ":") && !ps_is_keyword(tok)) {
        return parse_label(ps, new_stmt(ps, ND_LABEL, tok));
    }
    for (i = 0; stmt_keywords[i].name != NULL && tok->kind == TK_IDENT; i++) {
        if (strcmp(tok->text, stmt_keywords[i].name) == 0) {
            n = new_stmt(ps, stmt_keywords[i].kind, tok);
            ps_advance(ps);
            if (n->kind == ND_WHILE) {
                n->cond = parse_paren_condition(ps, "while");
                n->body = loop_body(ps, n);
                return n;
            }
            return stmt_keywords[i].parse(ps, n);
        }
    }
    n = new_stmt(ps, ND_EXPR_STMT, tok);
    n->lhs = sema_rvalue(ps, parse_expr(ps));
    ps_expect(ps, ";");
    return n;
}

Node *parse_stmt(Parser *ps)
{
    Node *n;

    if (!ps_nest(ps, NEST_STMT)) {
        n = new_stmt(ps, ND_BLOCK, ps->tok);
        ps_skip_statement(ps);
        ps->panic = 0; /* the statement is consumed whole: nothing left to cascade */
        return n;
    }
    if (c_leak_statement(ps, 0)) {
        n = new_stmt(ps, ND_BLOCK, ps->tok); /* a HolyC32 construct: reported, skipped */
    } else {
        n = statement(ps);
    }
    ps_unnest(ps, NEST_STMT);
    return n;
}

Node *parse_compound(Parser *ps, int new_scope)
{
    Node *block = new_stmt(ps, ND_BLOCK, ps->tok);
    Node **tail = &block->body;

    if (!ps_accept(ps, "{")) {
        ps_syntax_error(ps, "expected '{'", NULL);
        return block;
    }
    if (new_scope) {
        scope_push(ps);
    }
    while (!ps_at(ps, "}") && ps->tok->kind != TK_EOF) {
        const Token *before = ps->tok;
        int is_label = ps->tok->kind == TK_IDENT && token_is(ps->tok->next, ":");
        Node *items = !is_label && ps_at_declaration(ps) ? parse_declaration(ps, 0)
                                                          : parse_stmt(ps);

        for (; items != NULL; items = items->next) {
            *tail = items;
            tail = &items->next;
        }
        ps_sync(ps);
        if (ps->tok == before) {
            ps_advance(ps);
        }
    }
    ps_expect(ps, "}");
    if (new_scope) {
        scope_pop(ps);
    }
    return block;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
