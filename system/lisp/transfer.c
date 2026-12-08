/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "transfer.h"

void lisp_mark_cleanup(LispWorld *world, LispFrame *frame, LispValue forms, LispValue environment)
{
    lisp_store(world, &frame->cleanup, forms);
    lisp_store(world, &frame->cleanup_environment, environment);
    frame->cleanup_is_call = false;
}

void lisp_mark_cleanup_function(LispWorld *world, LispFrame *frame, LispValue function)
{
    lisp_store(world, &frame->cleanup, function);
    frame->cleanup_environment = LISP_NIL;
    frame->cleanup_is_call = true;
}

void lisp_clear_cleanup(LispWorld *world, LispFrame *frame)
{
    (void)world;
    frame->cleanup = LISP_NIL;
    frame->cleanup_environment = LISP_NIL;
    frame->cleanup_is_call = false;
}

static bool active_target(const LispProcess *process, const LispFrame *target)
{
    if (target == NULL) {
        return true;
    }
    for (const LispFrame *frame = process->frame; frame != NULL; frame = frame->caller) {
        if (frame == target) {
            return true;
        }
    }
    return false;
}

void lisp_begin_transfer(LispWorld *world, LispProcess *process, LispFrame *target,
                         uint32_t mode, LispValue primary, LispValue values)
{
    if (mode == 0 || !active_target(process, target)) {
        lisp_error(world, "control-error: inactive transfer target");
        return;
    }
    process->transfer_target = target;
    process->transfer_mode = mode;
    process->transfer_error = NULL;
    lisp_store(world, &process->transfer_primary, primary);
    lisp_store(world, &process->transfer_values, values);
}

static void clear_transfer(LispProcess *process)
{
    process->transfer_mode = 0;
    process->transfer_target = NULL;
    process->transfer_primary = LISP_NIL;
    process->transfer_values = LISP_UNBOUND;
    process->transfer_error = NULL;
}

/* Pending values live on the cleanup frame while the cleanup runs. A new transfer
 * unwinds this frame and discards the previous destination and its values. */
static void run_cleanup(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue cleanup = frame->cleanup;
    LispValue environment = frame->cleanup_environment;
    bool call = frame->cleanup_is_call;

    lisp_clear_cleanup(world, frame);
    lisp_frame_begin(world, frame, FRAME_TRANSFER_CLEANUP,
                     process->transfer_primary, process->transfer_values);
    frame->transfer_target = process->transfer_target;
    frame->transfer_mode = process->transfer_mode;
    frame->transfer_error = process->transfer_error;
    clear_transfer(process);

    if (call) {
        lisp_push_apply(world, process, cleanup, LISP_NIL);
    } else {
        lisp_push_form(world, process, FRAME_SEQUENCE, cleanup, environment);
    }
}

void lisp_cleanup_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    const char *error = frame->transfer_error;
    lisp_begin_transfer(world, process, frame->transfer_target, frame->transfer_mode,
                        frame->slots[0], frame->slots[1]);
    process->transfer_error = error;
}

void lisp_transfer_step(LispWorld *world, LispProcess *process)
{
    LispFrame *frame = process->frame;
    if (frame == NULL) {
        world->error = process->transfer_error;
        process->result = LISP_NIL;
        process->values = LISP_UNBOUND;
        process->state = LISP_DONE;
        clear_transfer(process);
    } else if (frame == process->transfer_target) {
        frame->transfer_mode = process->transfer_mode;
        lisp_store(world, &frame->value, process->transfer_primary);
        lisp_store(world, &frame->values, process->transfer_values);
        clear_transfer(process);
    } else if (frame->cleanup != LISP_NIL) {
        run_cleanup(world, process, frame);
    } else {
        lisp_drop_frames(world, process);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
