/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"

#include <kernel.h>

static bool one_arg(LispWorld *world, LispValue args, LispValue *value)
{
    if (!lisp_take(world, &args, value) || args != LISP_NIL) {
        lisp_error(world, "program-error: expected one process argument");
        return false;
    }
    return true;
}

static bool integer_arg(LispWorld *world, LispValue args, uint32_t *value)
{
    LispValue arg;
    if (!one_arg(world, args, &arg)) {
        return false;
    }
    if ((arg & 3u) != 0 || lisp_number(arg) < 0) {
        lisp_error(world, "type-error: expected a nonnegative fixnum");
        return false;
    }
    *value = (uint32_t)lisp_number(arg);
    return true;
}

static bool join_allowed(LispWorld *world, LispProcess *process, LispProcess *worker)
{
    if (worker == NULL || worker == process || worker->id == 0) {
        return false;
    }
    LispExecution *execution = world->execution;
    for (uint32_t i = 0; i < LISP_PROCESS_LIMIT; i++) {
        LispProcess *other = &execution->processes[i];
        if (other != process && other->state != LISP_FREE && other->join_id == worker->id) {
            return false;
        }
    }
    for (LispProcess *cursor = worker; cursor != NULL && cursor->join_id != 0;) {
        if (cursor->join_id == process->id) {
            return false;
        }
        cursor = lisp_find_process(world, cursor->join_id);
    }
    return true;
}

static void join(LispWorld *world, LispProcess *process, LispValue args)
{
    uint32_t id;
    if (!integer_arg(world, args, &id)) {
        return;
    }
    LispProcess *worker = lisp_find_process(world, id);
    if (!join_allowed(world, process, worker)) {
        lisp_error(world, "control-error: process cannot be joined");
        return;
    }
    if (worker->state != LISP_DONE) {
        process->join_id = id;
        process->state = LISP_WAIT_JOIN;
        return;
    }
    LispValue result = worker->result;
    LispValue values = worker->values;
    const char *error = worker->error;
    worker->state = LISP_FREE;
    process->join_id = 0;
    if (error != NULL) {
        lisp_error(world, error);
    } else {
        lisp_return_values(world, process, result, values);
    }
}

bool lisp_is_process_call(LispWorld *world, LispValue name)
{
    return lisp_named(world, name, "CONSOLE-EVENT") || lisp_named(world, name, "%SPAWN") ||
           lisp_named(world, name, "%JOIN") || lisp_named(world, name, "%SLEEP") || lisp_named(world, name, "%YIELD");
}

void lisp_process_call(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue name = frame->slots[0];
    LispValue args = frame->slots[1];
    if (world->root_count != 0) {
        lisp_error(world, "program-error: process operation during seed evaluation");
        return;
    }
    if (lisp_named(world, name, "%SPAWN")) {
        LispValue function;
        uint32_t id;
        if (!lisp_take(world, &args, &function)) {
            lisp_error(world, "program-error: %SPAWN requires a function");
        } else if (lisp_spawn_owned(world, FRAME_APPLY, function, args, &id)) {
            lisp_return_frame(world, process, lisp_fixnum((int32_t)id));
        }
    } else if (lisp_named(world, name, "%JOIN")) {
        join(world, process, args);
    } else if (lisp_named(world, name, "%YIELD")) {
        if (args != LISP_NIL) {
            lisp_error(world, "program-error: %YIELD takes no arguments");
        } else {
            process->yield = true;
            lisp_return_frame(world, process, LISP_NIL);
        }
    } else if (lisp_named(world, name, "CONSOLE-EVENT")) {
        if (args != LISP_NIL) {
            lisp_error(world, "program-error: CONSOLE-EVENT takes no arguments");
        } else if (process->id != 0) {
            lisp_error(world, "control-error: CONSOLE-EVENT requires the foreground process");
        } else if (EventAvail()) {
            lisp_return_frame(world, process, lisp_fixnum(GetEvent()));
        } else {
            process->state = LISP_WAIT_EVENT;
        }
    } else if (frame->phase != 0) {
        lisp_return_frame(world, process, LISP_NIL);
    } else {
        uint32_t delay;
        if (integer_arg(world, args, &delay)) {
            frame->phase = 1;
            process->wake = TimeMs() + delay;
            process->state = LISP_WAIT_TIME;
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
