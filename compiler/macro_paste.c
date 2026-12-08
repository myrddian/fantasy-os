/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "preproc_internal.h"

#include "diag.h"

#include <string.h>

/* The # and ## operators (C99 6.10.3.2 and 6.10.3.3). */

static const char *arena_text(Pp *pp, const Buffer *b)
{
    char *text = arena_alloc(pp->arena, b->len + 1u);

    if (b->len != 0) {
        memcpy(text, b->data, b->len);
    }
    return text;
}

/* Spells arg as a string literal: whitespace between tokens becomes one space, and '"' and
 * '\' inside string and character literals are escaped. */
Token *macro_stringize(Pp *pp, const Token *at, const Token *arg)
{
    Token *t = pp_copy(pp, at);
    const Token *a;
    Buffer text;

    buf_init(&text);
    buf_putc(&text, '"');
    for (a = arg; a->kind != TK_EOF; a = a->next) {
        const char *p;

        if (a != arg && (a->flags & (TF_SPACE | TF_BOL)) != 0) {
            buf_putc(&text, ' ');
        }
        for (p = a->text; *p != '\0'; p++) {
            if ((a->kind == TK_STRING || a->kind == TK_CHAR) && (*p == '"' || *p == '\\')) {
                buf_putc(&text, '\\');
            }
            buf_putc(&text, *p);
        }
    }
    buf_putc(&text, '"');
    t->kind = TK_STRING;
    t->flags &= ~TF_WIDE; /* the spelling of a wide literal stringizes to a narrow string */
    t->text = arena_text(pp, &text);
    t->len = (int)text.len;
    t->hide = NULL;
    buf_free(&text);
    return t;
}

/* Joins right onto left in place. A placemarker on either side yields the other operand. */
Token *macro_paste(Pp *pp, Token *left, const Token *right)
{
    Token *next = left->next;
    Token *joined;
    Buffer text;

    if (right->kind == TK_PLACEMARKER) {
        return left;
    }
    if (left->kind == TK_PLACEMARKER) {
        unsigned flags = left->flags;

        *left = *right;
        left->flags = (flags & ~TF_WIDE) | (right->flags & TF_WIDE);
        left->next = next;
        return left;
    }
    buf_init(&text);
    buf_puts(&text, left->text);
    buf_puts(&text, right->text);
    joined = lex_text(pp->arena, left->file, text.data, pp->dialect);
    if (joined->kind == TK_EOF || joined->next->kind != TK_EOF) {
        diag_error(left->file, left->line, left->col,
                   "pasting \"%s\" and \"%s\" does not give a valid preprocessing token",
                   left->text, right->text);
    } else {
        left->kind = joined->kind;
        left->text = joined->text;
        left->len = joined->len;
        left->flags = (left->flags & ~TF_WIDE) | (joined->flags & TF_WIDE);
    }
    buf_free(&text);
    return left;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
