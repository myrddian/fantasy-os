/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"
#include "heap.h"

enum {
    ROOT_GLOBAL, ROOT_SHADOW, ROOT_PROCESS, ROOT_FRAME
};

static void next_group(LispCollector *gc)
{
    gc->root_kind++;
    gc->root_index = 0;
    gc->root_slot = 0;
}

static void shade_shadow(LispWorld *world, LispCollector *gc)
{
    if (gc->root_index >= world->root_count) {
        next_group(gc);
        return;
    }
    const LispRootSpan *span = &world->roots[gc->root_index];
    if (gc->root_slot < span->count) {
        lisp_gc_shade(world, span->slots[gc->root_slot++]);
    } else {
        gc->root_index++;
        gc->root_slot = 0;
    }
}

static void shade_process(LispWorld *world, LispCollector *gc)
{
    LispExecution *execution = world->execution;
    if (execution == NULL || gc->root_index == LISP_PROCESS_LIMIT) {
        next_group(gc);
        gc->root_frame = execution == NULL ? NULL : execution->gc_frames;
        return;
    }
    const LispProcess *process = &execution->processes[gc->root_index];
    if (process->state == LISP_FREE) {
        gc->root_index++;
        gc->root_slot = 0;
    } else if (gc->root_slot == 0) {
        lisp_gc_shade(world, process->specials);
        gc->root_slot++;
    } else if (gc->root_slot == 1) {
        lisp_gc_shade(world, process->result);
        gc->root_slot++;
    } else if (gc->root_slot == 2) {
        lisp_gc_shade(world, process->values);
        gc->root_slot++;
    } else if (gc->root_slot == 3) {
        lisp_gc_shade(world, process->transfer_primary);
        gc->root_slot++;
    } else {
        lisp_gc_shade(world, process->transfer_values);
        gc->root_index++;
        gc->root_slot = 0;
    }
}

/* The registry links remain stable across recycling. Published slots are shaded by the
 * insertion barrier even when a frame slot has already been visited in this cycle. */
static bool shade_frame(LispWorld *world, LispCollector *gc)
{
    const LispFrame *frame = gc->root_frame;
    if (frame == NULL) {
        return false;
    }
    uint32_t field = gc->root_slot;
    if (!frame->gc_live || field >= frame->slot_count + 7u) {
        gc->root_frame = frame->gc_next;
        gc->root_slot = 0;
        return true;
    }
    LispValue value;
    if (field == 0) {
        value = frame->closure;
    } else if (field == 1) {
        value = frame->specials;
    } else if (field == 2) {
        value = frame->value;
    } else if (field == 3) {
        value = frame->values;
    } else if (field == 4) {
        value = frame->cleanup;
    } else if (field == 5) {
        value = frame->cleanup_environment;
    } else if (field == 6) {
        value = frame->scope;
    } else {
        value = frame->slots[field - 7u];
    }
    lisp_gc_shade(world, value);
    gc->root_slot++;
    return true;
}

bool lisp_gc_root_step(LispWorld *world)
{
    LispCollector *gc = &world->heap->gc;
    switch (gc->root_kind) {
    case ROOT_GLOBAL:
        if (gc->root_index < LISP_INTERN_BUCKETS) {
            lisp_gc_shade(world, world->interned[gc->root_index++]);
        } else if (gc->root_index == LISP_INTERN_BUCKETS) {
            lisp_gc_shade(world, world->specials);
            gc->root_index++;
        } else if (gc->root_index == LISP_INTERN_BUCKETS + 1u) {
            lisp_gc_shade(world, world->dispatch_specials);
            gc->root_index++;
        } else {
            lisp_gc_shade(world, world->emergency_condition);
            next_group(gc);
        }
        break;
    case ROOT_SHADOW:
        shade_shadow(world, gc);
        break;
    case ROOT_PROCESS:
        shade_process(world, gc);
        break;
    case ROOT_FRAME:
        return shade_frame(world, gc);
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
