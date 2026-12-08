/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"
#include "device_bridge.h"

#include <stdlib.h>

#define FRAME_CHUNK 16u

static LispFrame *alloc_frame(LispWorld *world)
{
    LispExecution *execution = world->execution;
    if (execution->free_frames == NULL) {
        LispFrame *chunk = malloc(FRAME_CHUNK * sizeof(LispFrame));
        if (chunk == NULL) {
            lisp_error(world, "storage-condition: cannot allocate logical frames");
            return NULL;
        }
        for (uint32_t i = 0; i < FRAME_CHUNK; i++) {
            chunk[i].caller = execution->free_frames;
            chunk[i].gc_next = execution->gc_frames;
            execution->gc_frames = &chunk[i];
            chunk[i].gc_live = false;
            execution->free_frames = &chunk[i];
        }
    }
    LispFrame *frame = execution->free_frames;
    execution->free_frames = frame->caller;
    return frame;
}

LispFrame *lisp_push_frame(LispWorld *world, LispProcess *process, LispFrameKind kind,
                           uint32_t slots)
{
    if (process->frames >= LISP_FRAME_LIMIT || slots > LISP_NATIVE_SLOTS) {
        lisp_error(world, "storage-condition: logical frame limit");
        return NULL;
    }
    LispFrame *frame = alloc_frame(world);
    if (frame == NULL) {
        return NULL;
    }
    frame->slots = frame->local;
    if (slots > LISP_FRAME_INLINE) {
        frame->slots = malloc(slots * sizeof(LispValue));
        if (frame->slots == NULL) {
            frame->caller = world->execution->free_frames;
            world->execution->free_frames = frame;
            lisp_error(world, "storage-condition: cannot allocate frame slots");
            return NULL;
        }
    }
    for (uint32_t i = 0; i < slots; i++) {
        frame->slots[i] = LISP_NIL;
    }
    frame->slot_count = slots;
    frame->caller = process->frame;
    frame->closure = LISP_NIL;
    frame->cleanup = LISP_NIL;
    frame->scope = LISP_NIL;
    frame->cleanup_environment = LISP_NIL;
    frame->cleanup_is_call = false;
    frame->transfer_mode = 0;
    frame->transfer_target = NULL;
    frame->transfer_error = NULL;
    frame->specials = LISP_NIL;
    frame->value = LISP_NIL;
    frame->values = LISP_UNBOUND;
    frame->values_slot = LISP_NO_SLOT;
    frame->continuation = 0;
    frame->return_slot = LISP_NO_SLOT;
    frame->kind = kind;
    frame->phase = 0;
    frame->restores_specials = false;
    frame->binding_names = NULL;
    frame->gc_live = true;
    process->frame = frame;
    process->frames++;
    if (process->frames > process->max_frames) {
        process->max_frames = process->frames;
    }
    return frame;
}

void lisp_frame_begin(LispWorld *world, LispFrame *frame, LispFrameKind kind, LispValue form, LispValue env)
{
    frame->kind = kind;
    frame->phase = 0;
    frame->index = 0;
    frame->limit = 0;
    frame->mode = 0;
    frame->values = LISP_UNBOUND;
    frame->values_slot = LISP_NO_SLOT;
    lisp_store(world, &frame->slots[0], form);
    lisp_store(world, &frame->slots[1], env);
    for (uint32_t i = 2; i < frame->slot_count; i++) {
        frame->slots[i] = LISP_NIL;
    }
}

/* lisp_push_frame already initialized the slots, phase and multiple-value state. */
LispFrame *lisp_push_form(LispWorld *world, LispProcess *process, LispFrameKind kind,
                          LispValue first, LispValue second)
{
    LispFrame *frame = lisp_push_frame(world, process, kind, LISP_FRAME_INLINE);
    if (frame != NULL) {
        frame->index = 0;
        frame->limit = 0;
        frame->mode = 0;
        lisp_store(world, &frame->slots[0], first);
        lisp_store(world, &frame->slots[1], second);
    }
    return frame;
}

LispFrame *lisp_push_eval(LispWorld *world, LispProcess *process, LispValue form, LispValue env)
{
    return lisp_push_form(world, process, FRAME_EVAL, form, env);
}

static void pop_frame(LispWorld *world, LispProcess *process)
{
    LispFrame *frame = process->frame;
#ifdef LISP_DEVICE_BRIDGE
    lisp_device_frame_drop(world, frame);
#endif
    process->frame = frame->caller;
    process->frames--;
    if (frame->restores_specials) {
        lisp_store(world, &world->specials, frame->specials);
    }
    lisp_release_binding_names(frame);
    if (frame->slots != frame->local) {
        free(frame->slots);
    }
    frame->gc_live = false;
    frame->caller = world->execution->free_frames;
    world->execution->free_frames = frame;
}

void lisp_return_frame(LispWorld *world, LispProcess *process, LispValue result)
{
    lisp_return_values(world, process, result, LISP_UNBOUND);
}

void lisp_return_values(LispWorld *world, LispProcess *process, LispValue result, LispValue values)
{
    if (world->error != NULL) {
        return;
    }
    uint32_t slot = process->frame->return_slot;
    pop_frame(world, process);
    if (process->frame == NULL) {
        lisp_store(world, &process->result, result);
        lisp_store(world, &process->values, values);
        process->state = LISP_DONE;
    } else {
        LispFrame *caller = process->frame;
        if (slot != LISP_NO_SLOT) {
            lisp_native_write_slot(world, caller, slot, result);
        } else {
            lisp_store(world, &caller->value, result);
        }
        caller->values_slot = slot;
        lisp_store(world, &caller->values, values);
    }
}

void lisp_drop_frames(LispWorld *world, LispProcess *process)
{
    if (process->frame != NULL) {
        pop_frame(world, process);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
