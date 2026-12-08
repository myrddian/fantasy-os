/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"
#include "transfer.h"
#include "condition.h"
#include "device_bridge.h"

#include <kernel.h>
#include <stdlib.h>

#define PROCESS_QUANTUM 8u

bool lisp_execution_init(LispWorld *world)
{
    if (world->execution != NULL) {
        return true;
    }
    LispExecution *execution = calloc(1, sizeof(LispExecution));
    if (execution == NULL) {
        lisp_error(world, "storage-condition: cannot allocate process table");
        return false;
    }
    execution->active = LISP_NO_PROCESS;
    execution->next_id = 1;
    world->execution = execution;
    return true;
}

void lisp_enqueue(LispExecution *execution, uint32_t id)
{
    execution->ready[(execution->first + execution->count) % LISP_PROCESS_LIMIT] = id;
    execution->count++;
}

LispProcess *lisp_find_process(LispWorld *world, uint32_t id)
{
    LispExecution *execution = world->execution;
    for (uint32_t i = 0; i < LISP_PROCESS_LIMIT; i++) {
        LispProcess *process = &execution->processes[i];
        if (process->state != LISP_FREE && process->id == id) {
            return process;
        }
    }
    return NULL;
}

static bool start(LispWorld *world, uint32_t index, uint32_t id,
                  LispFrameKind kind, LispValue form, LispValue env)
{
    LispExecution *execution = world->execution;
    LispProcess *process = &execution->processes[index];
    LispFrame *frame = lisp_push_form(world, process, kind, form, env);
    if (frame == NULL) {
        return false;
    }
    lisp_store(world, &process->specials, index == 0 ? world->specials : LISP_NIL);
    process->result = LISP_NIL;
    process->values = LISP_UNBOUND;
    process->error = NULL;
    process->transfer_mode = 0;
    process->transfer_target = NULL;
    process->transfer_primary = LISP_NIL;
    process->transfer_values = LISP_UNBOUND;
    process->transfer_error = NULL;
    process->id = id;
    process->max_frames = 1;
    process->join_id = 0;
    process->state = LISP_READY;
    lisp_enqueue(execution, index);
    return true;
}

bool lisp_spawn_owned(LispWorld *world, LispFrameKind kind, LispValue form,
                      LispValue environment, uint32_t *id)
{
    LispExecution *execution = world->execution;
    for (uint32_t i = 1; i < LISP_PROCESS_LIMIT; i++) {
        if (execution->processes[i].state == LISP_FREE &&
            execution->next_id <= (uint32_t)LISP_FIX_MAX) {
            *id = execution->next_id;
            if (!start(world, i, *id, kind, form, environment)) {
                return false;
            }
            execution->next_id++;
            return true;
        }
    }
    lisp_error(world, "storage-condition: process limit");
    return false;
}

static void step(LispWorld *world, LispProcess *process)
{
    LispFrame *frame = process->frame;
    if (world->error != NULL) {
        lisp_condition_error(world, process);
        return;
    }
    if (process->transfer_mode != 0) {
        lisp_transfer_step(world, process);
        return;
    }
    lisp_dispatch_frame(world, process, frame);
}

static void quantum(LispWorld *world, LispProcess *process, uint32_t index)
{
    LISP_APPLICATION_POLL();
    LispValue outer_specials = world->specials;
    const char *outer_error = world->error;
    uint32_t roots = lisp_root_mark(world);
    lisp_store(world, &world->dispatch_specials, outer_specials);
    world->specials = process->specials;
    world->error = process->error;
    world->execution->active = index;
    process->state = LISP_RUNNING;
    process->yield = false;
    /* While a collection is pending, the collector takes one slice after every frame step, as
     * it always has, but inside the quantum: the dispatcher round around each step is not
     * repeated. The poll after the quantum takes the slice for its last step. */
    for (uint32_t i = 0; i < PROCESS_QUANTUM && process->state == LISP_RUNNING; i++) {
        step(world, process);
        if (process->yield) {
            break;
        }
        if (i + 1u < PROCESS_QUANTUM && process->state == LISP_RUNNING && lisp_gc_pending(world)) {
            lisp_gc_safe_point(world);
        }
    }
    if (lisp_root_mark(world) != roots) {
        lisp_root_restore(world, roots);
        lisp_error(world, "program-error: unbalanced temporary roots");
    }
    lisp_store(world, &process->specials, world->specials);
    process->error = world->error;
    world->execution->active = LISP_NO_PROCESS;
    world->specials = outer_specials;
    world->dispatch_specials = LISP_NIL;
    world->error = outer_error;
    if (process->state == LISP_RUNNING) {
        process->state = LISP_READY;
    } else if (process->state != LISP_READY && process->state != LISP_DONE) {
        world->execution->waiting = true;
    }
}

bool lisp_run_ready(LispWorld *world)
{
    LispExecution *execution = world->execution;
    if (execution == NULL || execution->active != LISP_NO_PROCESS || world->root_count != 0) {
        return false;
    }
#ifdef LISP_DEVICE_BRIDGE
    lisp_device_service(world);
#endif
    lisp_wake_waiters(world);
    if (execution->count == 0) {
        return false;
    }
    uint32_t index = execution->ready[execution->first];
    execution->first = (execution->first + 1u) % LISP_PROCESS_LIMIT;
    execution->count--;
    LispProcess *process = &execution->processes[index];
    quantum(world, process, index);
    lisp_gc_poll(world);
    if (process->state == LISP_READY) {
        lisp_enqueue(execution, index);
    }
#ifdef LISP_DEVICE_BRIDGE
    if (process->state == LISP_DONE) {
        lisp_device_process_done(world, process);
    }
#endif
    return true;
}

bool lisp_workers_pending(const LispWorld *world)
{
#ifdef LISP_DEVICE_BRIDGE
    if (lisp_device_pending(world)) {
        return true;
    }
#endif
    const LispExecution *execution = world->execution;
    if (execution != NULL) {
        for (uint32_t i = 1; i < LISP_PROCESS_LIMIT; i++) {
            LispProcessState state = execution->processes[i].state;
            if (state != LISP_FREE && state != LISP_DONE) {
                return true;
            }
        }
    }
    return false;
}

static void run_exclusive(LispWorld *world, LispProcess *process)
{
    LispExecution *execution = world->execution;
    /* The source reader owns a C shadow root until the form returns. Keep its process on the
     * dispatcher until that root can be released, while leaving kernel preemption enabled. */
    execution->count--;
    while (process->state == LISP_READY) {
        quantum(world, process, 0);
        lisp_gc_poll(world);
    }
    if (process->state != LISP_DONE) {
        process->error = "program-error: source evaluation cannot block";
        process->state = LISP_READY;
        while (process->state == LISP_READY) {
            quantum(world, process, 0);
            lisp_gc_poll(world);
        }
    }
}

LispValue lisp_eval(LispWorld *world, LispValue form, LispValue environment, uint32_t depth)
{
    if (depth >= LISP_DEPTH || !lisp_execution_init(world)) {
        return lisp_error(world, "storage-condition: evaluation nesting limit");
    }
    LispExecution *execution = world->execution;
    if (execution->active != LISP_NO_PROCESS || execution->processes[0].state != LISP_FREE) {
        return lisp_error(world, "program-error: nested evaluator request");
    }
    if (!start(world, 0, 0, FRAME_EVAL, form, environment)) {
        return LISP_NIL;
    }
    return lisp_wait_eval(world);
}

void lisp_queue_top(LispWorld *world)
{
    world->execution->processes[0].state = LISP_READY;
    lisp_enqueue(world->execution, 0);
}

LispValue lisp_wait_eval(LispWorld *world)
{
    LispProcess *process = &world->execution->processes[0];
    if (world->root_count != 0) {
        run_exclusive(world, process);
    } else {
        while (process->state != LISP_DONE) {
            if (process->state == LISP_WAIT_DEBUG) {
                world->debugger(world, process);
            } else if (!lisp_run_ready(world)) {
#if __CONS32_PROFILE__ && defined(LISP_DEVICE_BRIDGE)
                lisp_device_idle(world);
#else
                TaskSleep(1);
#endif
            }
        }
    }
    world->error = process->error;
    process->state = LISP_FREE;
    return process->result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
