/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ast.h"

#include "diag.h"

/*
 * Whole-program checks after parsing (the per-expression checks run as the tree is built):
 * tentative definitions are completed (C99 6.9.2p2), and every object with storage must have
 * a complete type by then. A static function that is used must be defined (6.9p3).
 */

static void finish_object(Obj *obj, Arena *a)
{
    if (obj->has_init || !obj->is_defined) {
        return;
    }
    if (obj->type->kind == TY_ARRAY && obj->type->array_len < 0) {
        obj->type = type_array(a, obj->type->base, 1);
    }
    if (!type_is_complete(obj->type)) {
        char text[80] = "";

        type_describe(obj->type, text, (int)sizeof text);
        diag_error(obj->tok->file, obj->tok->line, obj->tok->col,
                   "variable has incomplete type '%s'", text);
    }
}

/* Handlers end with IRET, so calling one directly corrupts the return stack. Calls through a
 * function pointer cannot be seen here (spec/lang/holyc32-v1.md#interrupt-handlers). */
static void check_interrupt_calls(Program *p)
{
    CallSite *reversed = NULL;
    CallSite *s;

    while (p->direct_calls != NULL) { /* recorded newest first: report in source order */
        s = p->direct_calls;
        p->direct_calls = s->next;
        s->next = reversed;
        reversed = s;
    }
    p->direct_calls = reversed;
    for (s = p->direct_calls; s != NULL; s = s->next) {
        const Token *at = s->at;

        if (s->callee->is_interrupt) {
            diag_error(at->file, at->line, at->col,
                       "cannot call interrupt handler '%s' directly; install it with "
                       "SetInterruptHandler or __builtin_setivec", s->callee->name);
        }
    }
}

int sema_check(Program *p)
{
    static Arena arena;
    Obj *obj;

    check_interrupt_calls(p);
    for (obj = p->objects; obj != NULL; obj = obj->next) {
        if (!obj->is_function) {
            finish_object(obj, &arena);
        } else if (obj->linkage == LINK_INTERNAL && obj->is_used && obj->body == NULL) {
            diag_error(obj->tok->file, obj->tok->line, obj->tok->col,
                       "function '%s' is used but never defined", obj->name);
        }
    }
    return diag_count();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
