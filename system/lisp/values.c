/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"

LispValue lisp_values_list(LispWorld *world, LispValue primary, LispValue values)
{
    return values == LISP_UNBOUND ? lisp_cons(world, primary, LISP_NIL) : values;
}

LispValue lisp_two_values(LispWorld *world, LispValue primary, LispValue second)
{
    LispExecution *execution = world->execution;
    if (execution == NULL || execution->active == LISP_NO_PROCESS || world->error != NULL) {
        return primary;
    }
    LispFrame *frame = execution->processes[execution->active].frame;
    if (frame != NULL && lisp_reserve(world, 2, 0)) {
        LispValue tail = lisp_cons(world, second, LISP_NIL);
        lisp_store(world, &frame->values, lisp_cons(world, primary, tail));
    }
    return primary;
}

LispValue lisp_values_op(LispWorld *world, const char *name, LispValue arguments)
{
    LispValue list = arguments;
    if (name[6] == '-') {
        uint32_t count;
        if (!lisp_take(world, &arguments, &list) || arguments != LISP_NIL ||
            !lisp_list_length(world, list, &count)) {
            return lisp_error(world, "program-error: VALUES-LIST needs one proper list");
        }
        /* A caller may mutate the argument list after the call. Snapshot its spine. */
        LispValue copy = LISP_NIL;
        LispValue *tail = &copy;
        if (!lisp_reserve(world, count, 0)) {
            return LISP_NIL;
        }
        LispValue item;
        while (lisp_take(world, &list, &item)) {
            lisp_store(world, tail, lisp_cons(world, item, LISP_NIL));
            tail = lisp_pair(world, *tail) + 1u;
        }
        list = copy;
    }
    LispExecution *execution = world->execution;
    if (execution != NULL && execution->active != LISP_NO_PROCESS) {
        LispFrame *frame = execution->processes[execution->active].frame;
        lisp_store(world, &frame->values, list);
    }
    LispValue primary = LISP_NIL;
    lisp_take(world, &list, &primary);
    return primary;
}

void lisp_multiple_list_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->phase == 0) {
        LispValue form;
        LispValue rest = frame->slots[0];
        if (!lisp_take(world, &rest, &form) || rest != LISP_NIL) {
            lisp_error(world, "program-error: MULTIPLE-VALUE-LIST takes one form");
            return;
        }
        frame->phase = 1;
        lisp_push_eval(world, process, form, frame->slots[1]);
    } else {
        LispValue list = lisp_values_list(world, frame->value, frame->values);
        lisp_return_frame(world, process, list);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
