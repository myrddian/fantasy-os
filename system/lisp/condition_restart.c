/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "condition.h"
#include "transfer.h"
#include "guest_trap.h"

#include <string.h>

bool lisp_restart_invoke(LispWorld *world, LispProcess *process, LispValue name, LispValue args)
{
    for (LispFrame *scope = process->frame; scope != NULL; scope = scope->caller) {
        if (scope->kind == FRAME_CONDITION_SIGNAL && scope->mode == SIGNAL_WARNING &&
            lisp_named(world, name, "MUFFLE-WARNING") && args == LISP_NIL) {
            lisp_begin_transfer(world, process, scope, TRANSFER_MUFFLE, LISP_NIL, LISP_UNBOUND);
            return true;
        }
        if (scope->kind == FRAME_CONDITION_SIGNAL && lisp_named(world, name, "USE-VALUE") &&
            lisp_can_retry_signal(world, scope)) {
            LispValue replacement;
            if (!lisp_take(world, &args, &replacement) || args != LISP_NIL) {
                return false;
            }
            lisp_begin_transfer(world, process, scope, TRANSFER_RETRY, replacement, LISP_UNBOUND);
            return true;
        }
        if (scope->kind != FRAME_CONDITION_SCOPE || scope->mode != SCOPE_RESTART ||
            lisp_scope_inactive(process->frame, scope)) {
            continue;
        }
        LispValue clauses = scope->slots[0], clause;
        while (lisp_take(world, &clauses, &clause)) {
            LispValue candidate, function;
            if (lisp_take(world, &clause, &candidate) && candidate == name &&
                lisp_take(world, &clause, &function)) {
                lisp_store(world, &scope->slots[2], function);
                lisp_begin_transfer(world, process, scope, TRANSFER_RESTART, args, LISP_UNBOUND);
                return true;
            }
        }
    }
    if (process->id == 0 && lisp_named(world, name, "ABORT") && args == LISP_NIL) {
        world->debugger_aborted = true;
        lisp_condition_abort(world, process, NULL);
        return true;
    }
    return false;
}

static void signal_primitive(LispWorld *world, LispFrame *frame, LispValue args, uint32_t mode)
{
    LispValue item;
    if (!lisp_take(world, &args, &item)) {
        lisp_error(world, "program-error: expected a condition or format string");
        return;
    }
    LispValue condition = item;
    if (lisp_object(world, item, LISP_CONDITION) != NULL) {
        if (args != LISP_NIL) {
            lisp_error(world, "program-error: condition takes no format arguments");
        } else if (mode == SIGNAL_WARNING) {
            LispValue warning = lisp_intern(world, "WARNING", 7);
            if (!lisp_condition_matches(world, item, warning)) {
                lisp_error(world, "type-error: WARN expects a warning condition");
            }
        }
    } else {
        const char *name = mode == SIGNAL_WARNING ? "WARNING" :
                           mode == SIGNAL_ERROR ? "ERROR" : "CONDITION";
        LispValue kind = lisp_intern(world, name, (uint32_t)strlen(name));
        LispValue report = lisp_format_string(world, item, args);
        if (world->error == NULL) {
            condition = lisp_condition_new(world, kind, report, LISP_NIL);
        }
    }
    if (world->error == NULL) {
        lisp_condition_begin(world, frame, condition, mode, NULL);
    }
}

bool lisp_condition_primitive(LispWorld *world, LispProcess *process, LispFrame *frame,
                               LispValue name, LispValue args)
{
    if (lisp_named(world, name, "ERROR")) {
        signal_primitive(world, frame, args, SIGNAL_ERROR);
    } else if (lisp_named(world, name, "WARN")) {
        signal_primitive(world, frame, args, SIGNAL_WARNING);
    } else if (lisp_named(world, name, "SIGNAL")) {
        signal_primitive(world, frame, args, SIGNAL_NOTICE);
    } else if (lisp_named(world, name, "%WITH-HANDLER-BIND")) {
        lisp_scope_primitive(world, frame, SCOPE_HANDLER_BIND, args);
    } else if (lisp_named(world, name, "%WITH-HANDLER-CASE")) {
        lisp_scope_primitive(world, frame, SCOPE_HANDLER_CASE, args);
    } else if (lisp_named(world, name, "%WITH-RESTARTS")) {
        lisp_scope_primitive(world, frame, SCOPE_RESTART, args);
    } else if (lisp_named(world, name, "INVOKE-RESTART")) {
        LispValue restart;
        if (!lisp_take(world, &args, &restart) || !lisp_restart_invoke(world, process, restart, args)) {
            lisp_error(world, "control-error: inactive restart");
        }
    } else if (lisp_named(world, name, "%NATIVE-DIVIDE")) {
        lisp_guest_divide(world, process, frame, args);
    } else {
        return false;
    }
    return true;
}

static bool named_call(LispWorld *world, LispFrame *operation, const char *name)
{
    return operation != NULL && operation->kind == FRAME_APPLY &&
           lisp_named(world, operation->slots[0], name);
}

static LispValue *bad_argument(LispWorld *world, LispFrame *operation, const char *message)
{
    if (operation == NULL || operation->kind != FRAME_APPLY || operation->slot_count < 2 ||
        message == NULL) {
        return NULL;
    }
    LispValue *head = lisp_pair(world, operation->slots[1]);
    if (named_call(world, operation, "CAR") || named_call(world, operation, "CDR")) {
        return head != NULL && head[1] == LISP_NIL && strncmp(message, "type-error", 10) == 0
            ? head : NULL;
    }
    if ((!named_call(world, operation, "/") && !named_call(world, operation, "%NATIVE-DIVIDE")) ||
        strcmp(message, "division-by-zero") != 0 || head == NULL) {
        return NULL;
    }
    LispValue first = head[1] == LISP_NIL ? operation->slots[1] : head[1];
    LispValue *cell = lisp_pair(world, first);
    while (cell != NULL) {
        if (cell[0] == lisp_fixnum(0)) {
            return cell;
        }
        cell = lisp_pair(world, cell[1]);
    }
    return NULL;
}

bool lisp_condition_retry(LispWorld *world, LispProcess *process, LispValue replacement)
{
    LispFrame *signal = process->frame;
    LispFrame *operation = signal->caller;
    const LispValue *cell = bad_argument(world, operation, signal->signal_message);
    uint32_t count;
    if (cell == NULL || !lisp_list_length(world, operation->slots[1], &count) ||
        !lisp_reserve(world, count, 0)) {
        return false;
    }
    LispValue list = LISP_NIL, *tail = &list;
    for (const LispValue *old = lisp_pair(world, operation->slots[1]); old != NULL;
         old = lisp_pair(world, old[1])) {
        LispValue node = lisp_cons(world, old == cell ? replacement : old[0], LISP_NIL);
        lisp_store(world, tail, node);
        tail = &lisp_pair(world, node)[1];
    }
    lisp_store(world, &operation->slots[1], list);
    lisp_drop_frames(world, process);
    return true;
}

bool lisp_can_retry_signal(LispWorld *world, const LispFrame *signal)
{
    return signal != NULL && bad_argument(world, signal->caller, signal->signal_message) != NULL;
}

bool lisp_condition_retry_available(LispWorld *world, const LispProcess *process)
{
    return lisp_can_retry_signal(world, process->frame);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
