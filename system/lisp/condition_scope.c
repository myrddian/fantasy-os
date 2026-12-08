/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "condition.h"
#include "transfer.h"

enum { SCOPE_START, SCOPE_BODY, SCOPE_CLAUSE };

void lisp_scope_primitive(LispWorld *world, LispFrame *frame, uint32_t mode, LispValue args)
{
    LispValue clauses, body;
    uint32_t length;
    if (!lisp_take(world, &args, &clauses) || !lisp_take(world, &args, &body) ||
        args != LISP_NIL || !lisp_list_length(world, clauses, &length)) {
        lisp_error(world, "program-error: invalid dynamic clauses");
        return;
    }
    LispValue cursor = clauses, clause;
    while (lisp_take(world, &cursor, &clause)) {
        LispValue name, function;
        if (!lisp_take(world, &clause, &name) || !lisp_take(world, &clause, &function) ||
            clause != LISP_NIL || !lisp_bindable(world, name)) {
            lisp_error(world, "program-error: malformed dynamic clause");
            return;
        }
    }
    lisp_frame_begin(world, frame, FRAME_CONDITION_SCOPE, clauses, body);
    frame->mode = mode;
}

void lisp_scope_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->transfer_mode != 0) {
        uint32_t mode = frame->transfer_mode;
        frame->transfer_mode = 0;
        frame->phase = SCOPE_CLAUSE;
        LispValue args = frame->value;
        if (mode == TRANSFER_HANDLER) {
            args = lisp_cons(world, args, LISP_NIL);
        }
        if (world->error == NULL) {
            lisp_push_apply(world, process, frame->slots[2], args);
        }
    } else if (frame->phase == SCOPE_START) {
        frame->phase = SCOPE_BODY;
        lisp_push_apply(world, process, frame->slots[1], LISP_NIL);
    } else {
        lisp_return_values(world, process, frame->value, frame->values);
    }
}

bool lisp_scope_inactive(const LispFrame *start, const LispFrame *scope)
{
    if (scope->phase != SCOPE_BODY) {
        return true;
    }
    for (const LispFrame *frame = start; frame != scope; frame = frame->caller) {
        if (frame->kind == FRAME_CONDITION_SIGNAL && frame->handler_scope == scope) {
            return true;
        }
    }
    return false;
}

bool lisp_condition_named(LispWorld *world, LispValue name)
{
    return lisp_named(world, name, "ERROR") || lisp_named(world, name, "SIGNAL") ||
           lisp_named(world, name, "WARN") || lisp_named(world, name, "INVOKE-RESTART") ||
           lisp_named(world, name, "%WITH-HANDLER-BIND") ||
           lisp_named(world, name, "%WITH-HANDLER-CASE") ||
           lisp_named(world, name, "%WITH-RESTARTS") ||
           lisp_named(world, name, "%NATIVE-DIVIDE");
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
