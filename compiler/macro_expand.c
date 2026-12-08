/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "preproc_internal.h"

#include "diag.h"

#include <string.h>

/*
 * Macro replacement (C99 6.10.3) with hide sets: every token remembers the macros it came out
 * of, and a name in its own hide set is never expanded again, even after it leaves the
 * replacement that painted it (6.10.3.4p2). A function-like invocation's result is hidden from
 * the macro names common to the name token and the closing parenthesis.
 */

typedef struct Arg {
    Token *raw;      /* the argument as written, ending in TK_EOF */
    Token *expanded; /* fully replaced, made on first use */
} Arg;

Token *pp_copy(Pp *pp, const Token *t)
{
    Token *copy = arena_alloc(pp->arena, sizeof *copy);

    *copy = *t;
    copy->next = NULL;
    return copy;
}

Token *pp_eof(Pp *pp, const Token *at)
{
    Token *t = arena_alloc(pp->arena, sizeof *t);

    t->kind = TK_EOF;
    t->text = "";
    t->file = at->file;
    t->line = at->line;
    t->col = at->col;
    t->flags = TF_BOL;
    return t;
}

/* Appends copies of list (up to its TK_EOF) after *tail. */
static void append_copies(Pp *pp, Token **tail, const Token *list)
{
    for (; list->kind != TK_EOF; list = list->next) {
        (*tail)->next = pp_copy(pp, list);
        *tail = (*tail)->next;
    }
}

static int param_index(const Macro *m, const Token *t)
{
    int i;

    if (!m->is_function || t->kind != TK_IDENT) {
        return -1;
    }
    for (i = 0; i < m->param_count; i++) {
        if (strcmp(m->params[i], t->text) == 0) {
            return i;
        }
    }
    return -1;
}

static const Token *expanded_arg(Pp *pp, Arg *arg)
{
    if (arg->expanded == NULL) {
        Token head;
        Token *tail = &head;

        append_copies(pp, &tail, arg->raw);
        tail->next = pp_eof(pp, tail == &head ? arg->raw : tail);
        arg->expanded = macro_expand_all(pp, head.next);
    }
    return arg->expanded;
}

/* The tokens one body item turns into: a ## operand keeps its argument as written, and an
 * empty one becomes a placemarker. Returns the chunk's head, ending in TK_EOF. */
static Token *chunk_for(Pp *pp, const Macro *m, Arg *args, const Token **body, int pasting)
{
    const Token *b = *body;
    Token head;
    Token *tail = &head;
    int index = param_index(m, b);

    if (m->is_function && token_is(b, "#")) {
        b = b->next;
        *body = b;
        tail->next = macro_stringize(pp, b, args[param_index(m, b)].raw);
        tail = tail->next;
    } else if (index < 0) {
        tail->next = pp_copy(pp, b);
        tail = tail->next;
    } else if (pasting || (b->next != NULL && token_is(b->next, "##"))) {
        append_copies(pp, &tail, args[index].raw);
        if (tail == &head) {
            tail->next = pp_copy(pp, b);
            tail->next->kind = TK_PLACEMARKER;
            tail = tail->next;
        }
    } else {
        append_copies(pp, &tail, expanded_arg(pp, &args[index]));
    }
    tail->next = pp_eof(pp, b);
    return head.next;
}

/* Replaces the parameters of m's body and performs # and ## (C99 6.10.3.1 to 6.10.3.3). */
static Token *substitute(Pp *pp, const Macro *m, Arg *args)
{
    Token head;
    Token *tail = &head;
    Token *t;
    const Token *b;
    int pasting = 0;

    head.next = NULL;
    for (b = m->body; b != NULL; b = b->next) {
        Token *chunk;

        if (token_is(b, "##")) {
            pasting = 1;
            continue;
        }
        chunk = chunk_for(pp, m, args, &b, pasting);
        if (pasting && chunk->kind != TK_EOF) {
            macro_paste(pp, tail, chunk);
            chunk = chunk->next;
        }
        pasting = 0;
        for (; chunk->kind != TK_EOF; chunk = chunk->next) {
            tail->next = chunk;
            tail = chunk;
        }
    }
    tail->next = NULL;
    for (tail = &head; tail->next != NULL;) {
        t = tail->next;
        if (t->kind == TK_PLACEMARKER) {
            tail->next = t->next;
        } else {
            tail = t;
        }
    }
    return head.next;
}

/* Gives the replacement the invocation's position and hide set, then links rest after it. */
static Token *place(Pp *pp, Token *list, const Token *at, HideSet *hs, Token *rest)
{
    Token head;
    Token *t;

    head.next = list;
    for (t = &head; t->next != NULL; t = t->next) {
        Token *r = t->next;
        unsigned spacing = r == list ? at->flags : r->flags;

        r->file = at->file;
        r->line = at->line;
        r->col = at->col;
        r->hide = hs_union(pp, hs, r->hide);
        r->flags &= ~(TF_BOL | TF_SPACE);
        if ((spacing & (TF_BOL | TF_SPACE)) != 0) {
            r->flags |= TF_SPACE;
        }
    }
    t->next = rest;
    return head.next;
}

/* Splits the arguments of the invocation whose name is `name` (followed by its '('). Returns
 * the number of arguments, storing the first `capacity` in args, or -1 when unterminated. */
static int collect_args(Pp *pp, const Macro *m, const Token *name, Arg *args, int capacity,
                        Token **rparen)
{
    Token *t = name->next->next;
    int count = 0;

    for (;;) {
        Token head;
        Token *tail = &head;
        int depth = 0;
        int in_variadic = m->is_variadic && count >= m->param_count - 1;

        for (;;) {
            if (t->kind == TK_EOF || t->kind == TK_FILE_END) {
                diag_error(name->file, name->line, name->col,
                           "unterminated argument list invoking macro '%s'", m->name);
                *rparen = t;
                return -1;
            }
            if (depth == 0 && (token_is(t, ")") || (token_is(t, ",") && !in_variadic))) {
                break;
            }
            depth += token_is(t, "(") ? 1 : token_is(t, ")") ? -1 : 0;
            tail->next = pp_copy(pp, t);
            tail = tail->next;
            t = t->next;
        }
        tail->next = pp_eof(pp, t);
        if (count < capacity) {
            args[count].raw = head.next;
            args[count].expanded = NULL;
        }
        count++;
        if (token_is(t, ")")) {
            *rparen = t;
            return count;
        }
        t = t->next;
    }
}

static int check_arg_count(Pp *pp, const Macro *m, const Token *name, Arg *args, int count)
{
    if (m->param_count == 0 && count == 1 && args[0].raw->kind == TK_EOF) {
        return 1;
    }
    if (count == m->param_count) {
        return 1;
    }
    if (m->is_variadic && count == m->param_count - 1) {
        args[count].raw = pp_eof(pp, name);
        args[count].expanded = NULL;
        return 1;
    }
    diag_error(name->file, name->line, name->col, "macro '%s' expects %d arguments, got %d",
               m->name, m->param_count, count);
    return 0;
}

static Token *expand_function(Pp *pp, const Macro *m, Token *name)
{
    int capacity = m->param_count > 0 ? m->param_count : 1;
    Arg *args = arena_alloc(pp->arena, sizeof *args * (size_t)capacity);
    Token *rparen;
    HideSet *hs;
    int count = collect_args(pp, m, name, args, capacity, &rparen);

    if (count < 0) {
        return rparen;
    }
    if (!check_arg_count(pp, m, name, args, count)) {
        return rparen->next;
    }
    hs = hs_add(pp, hs_intersect(pp, name->hide, rparen->hide), m->name);
    return place(pp, substitute(pp, m, args), name, hs, rparen->next);
}

int macro_expand(Pp *pp, Token **tok)
{
    Token *t = *tok;
    Macro *m;

    if (t->kind != TK_IDENT) {
        return 0;
    }
    m = macro_find(pp, t->text);
    if (m == NULL || hs_has(t->hide, m->name)) {
        return 0;
    }
    if (m->kind != MACRO_NORMAL) {
        *tok = macro_builtin(pp, m, t);
    } else if (!m->is_function) {
        *tok = place(pp, substitute(pp, m, NULL), t, hs_add(pp, t->hide, m->name), t->next);
    } else if (token_is(t->next, "(")) {
        *tok = expand_function(pp, m, t);
    } else {
        return 0;
    }
    return 1;
}

Token *macro_expand_all(Pp *pp, Token *list)
{
    Token head;
    Token *tail = &head;

    while (list->kind != TK_EOF) {
        if (macro_expand(pp, &list)) {
            continue;
        }
        tail->next = list;
        tail = list;
        list = list->next;
    }
    tail->next = list;
    return head.next;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
