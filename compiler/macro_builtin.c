/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "preproc_internal.h"

#include <string.h>

/* The predefined macros (C99 6.10.8), including __FILE__ and __LINE__. */

/* Expands __FILE__ or __LINE__ at the token at. */
Token *macro_builtin(Pp *pp, const Macro *m, const Token *at)
{
    Token *t = pp_copy(pp, at);
    Buffer text;

    buf_init(&text);
    if (m->kind == MACRO_FILE) {
        t->kind = TK_STRING;
        literal_quote(&text, at->file, (int)strlen(at->file));
    } else {
        char digits[12];
        int n = 0;
        unsigned value = (unsigned)at->line;

        t->kind = TK_NUMBER;
        do {
            digits[n++] = (char)('0' + value % 10u);
            value /= 10u;
        } while (value != 0u);
        while (n > 0) {
            buf_putc(&text, digits[--n]);
        }
    }
    t->text = memcpy(arena_alloc(pp->arena, text.len + 1u), text.data, text.len + 1u);
    t->len = (int)text.len;
    buf_free(&text);
    t->next = at->next;
    return t;
}

/* CONS-32 is freestanding, so __STDC_HOSTED__ is 0. __DATE__ and __TIME__ are not defined:
 * output must not depend on the clock. The ISA and profile macros carry separate bytes. */
void macro_init(Pp *pp, int isa, int keep_frames)
{
    char isa_macro[] = "__CONS32_ISA__ 0";
    const char profile_macro[] = "__CONS32_PROFILE__ 1";

    macro_predefine(pp, "__FILE__", MACRO_FILE);
    macro_predefine(pp, "__LINE__", MACRO_LINE);
    macro_predefine(pp, "__STDC__ 1", MACRO_NORMAL);
    macro_predefine(pp, "__STDC_VERSION__ 199901L", MACRO_NORMAL);
    macro_predefine(pp, "__STDC_HOSTED__ 0", MACRO_NORMAL);
    macro_predefine(pp, "__CONS32__ 1", MACRO_NORMAL);
    isa_macro[sizeof isa_macro - 2u] = (char)('0' + (isa & 0xff));
    macro_predefine(pp, isa_macro, MACRO_NORMAL);
    macro_predefine(pp, profile_macro, MACRO_NORMAL);
    if (keep_frames) {
        macro_predefine(pp, "__CONS32_FRAMES__ 1", MACRO_NORMAL);
    }
    if (pp->dialect == DIALECT_HOLYC) {
        macro_predefine(pp, "__HOLYC32__ 1", MACRO_NORMAL);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
