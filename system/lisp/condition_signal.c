/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "condition.h"
#include "transfer.h"

#include <cons32.h>

#define SIGNAL_CONDITION 0u
#define SIGNAL_REMAINING 1u

enum SignalPhase { SIGNAL_BEGIN, SIGNAL_SEARCH, SIGNAL_CLAUSES, SIGNAL_HANDLER_RETURN };

void lisp_condition_begin(LispWorld *world, LispFrame *frame, LispValue condition, uint32_t mode,
                          const char *message)
{
    lisp_frame_begin(world, frame, FRAME_CONDITION_SIGNAL, condition, LISP_NIL);
    frame->mode = mode;
    frame->signal_message = message;
    frame->handler_scope = NULL;
}

void lisp_condition_abort(LispWorld *world, LispProcess *process, const char *message)
{
    lisp_begin_transfer(world, process, NULL, TRANSFER_ABORT, LISP_NIL, LISP_UNBOUND);
    process->transfer_error = message;
}

void lisp_condition_error(LispWorld *world, LispProcess *process)
{
    const char *message = world->error;
    world->error = NULL;
    LispValue condition = lisp_condition_from_error(world, message);
    if (world->error != NULL) {
        world->error = NULL;
        condition = world->emergency_condition;
    }
    LispFrame *signal = lisp_push_frame(world, process, FRAME_CONDITION_SIGNAL, LISP_FRAME_INLINE);
    if (signal != NULL) {
        lisp_condition_begin(world, signal, condition, SIGNAL_ERROR, message);
    } else {
        world->error = NULL;
        lisp_condition_abort(world, process, message);
    }
}

static void unhandled(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->mode == SIGNAL_WARNING) {
        cons32_puts("Warning: ");
        lisp_condition_report(world, frame->slots[SIGNAL_CONDITION]);
        cons32_putc('\n');
    }
    if (frame->mode != SIGNAL_ERROR) {
        lisp_return_frame(world, process, LISP_NIL);
    } else if (process->id == 0 && world->debugger != NULL && world->root_count == 0) {
        process->state = LISP_WAIT_DEBUG;
    } else {
        if (process->id == 0 && world->unhandled_condition != NULL) {
            world->unhandled_condition(world, frame->slots[SIGNAL_CONDITION]);
        }
        lisp_condition_abort(world, process,
                             frame->signal_message != NULL ? frame->signal_message : "error: Lisp condition");
    }
}

static void next_scope(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispFrame *scope = frame->control_cursor;
    if (scope == NULL) {
        unhandled(world, process, frame);
        return;
    }
    frame->control_cursor = scope->caller;
    if (scope->kind == FRAME_CONDITION_SCOPE && scope->mode != SCOPE_RESTART &&
        !lisp_scope_inactive(frame, scope)) {
        frame->signal_scope = scope;
        lisp_store(world, &frame->slots[SIGNAL_REMAINING], scope->slots[0]);
        frame->phase = SIGNAL_CLAUSES;
    }
}

static void next_clause(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue clause, kind, function;
    LispValue condition = frame->slots[SIGNAL_CONDITION];
    LispFrame *scope = frame->signal_scope;
    if (!lisp_take(world, &frame->slots[SIGNAL_REMAINING], &clause)) {
        frame->phase = SIGNAL_SEARCH;
        return;
    }
    if (!lisp_take(world, &clause, &kind) || !lisp_take(world, &clause, &function) ||
        clause != LISP_NIL || !lisp_condition_matches(world, condition, kind)) {
        return;
    }
    if (scope->mode == SCOPE_HANDLER_CASE) {
        lisp_store(world, &scope->slots[2], function);
        lisp_begin_transfer(world, process, scope, TRANSFER_HANDLER, condition, LISP_UNBOUND);
    } else {
        LispValue arguments = lisp_cons(world, condition, LISP_NIL);
        if (world->error == NULL) {
            frame->handler_scope = scope;
            frame->phase = SIGNAL_HANDLER_RETURN;
            lisp_push_apply(world, process, function, arguments);
        }
    }
}

void lisp_condition_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->transfer_mode == TRANSFER_RETRY) {
        frame->transfer_mode = 0;
        if (!lisp_condition_retry(world, process, frame->value)) {
            lisp_error(world, "control-error: USE-VALUE is unavailable");
        }
        return;
    }
    if (frame->transfer_mode == TRANSFER_MUFFLE) {
        lisp_return_frame(world, process, LISP_NIL);
        return;
    }
    if (frame->phase == SIGNAL_BEGIN) {
        frame->control_cursor = frame->caller;
        frame->phase = SIGNAL_SEARCH;
    } else if (frame->phase == SIGNAL_HANDLER_RETURN) {
        frame->handler_scope = NULL;
        frame->phase = SIGNAL_CLAUSES;
    }
    if (frame->phase == SIGNAL_SEARCH) {
        next_scope(world, process, frame);
    } else {
        next_clause(world, process, frame);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
