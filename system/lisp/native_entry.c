/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "transfer.h"
#include "primitive_slots.h"


LispFrame *lisp_push_native(LispWorld *world, LispProcess *process, LispValue closure,
                             const LispNativeEntry *entries, uint32_t count, uint32_t slots)
{
    if (entries == NULL || count == 0) {
        lisp_error(world, "program-error: missing native entries");
        return NULL;
    }
    LispFrame *frame = lisp_push_frame(world, process, FRAME_NATIVE, slots);
    if (frame != NULL) {
        lisp_store(world, &frame->closure, closure);
        lisp_store(world, &frame->specials, world->specials);
        frame->restores_specials = true;
        frame->entry_count = count;
        frame->entries = entries;
        frame->call_pending = false;
    }
    return frame;
}

LispValue lisp_native_read_slot(LispWorld *world, const LispFrame *frame, uint32_t index)
{
    if (index >= frame->slot_count) {
        return lisp_error(world, "program-error: invalid native slot");
    }
    return frame->slots[index];
}

void lisp_native_write_slot(LispWorld *world, LispFrame *frame, uint32_t index, LispValue value)
{
    if (index >= frame->slot_count) {
        lisp_error(world, "program-error: invalid native slot");
        return;
    }
    if (frame->values_slot == index) {
        frame->values = LISP_UNBOUND;
        frame->values_slot = LISP_NO_SLOT;
    }
    lisp_store(world, &frame->slots[index], value);
}

uint32_t lisp_native_next(LispWorld *world, LispFrame *frame, uint32_t continuation)
{
    if (continuation >= frame->entry_count) {
        lisp_error(world, "program-error: invalid native continuation");
        return LISP_ERROR;
    }
    frame->continuation = continuation;
    return LISP_NEXT;
}

uint32_t lisp_native_call(LispWorld *world, LispProcess *process, LispFrame *frame,
                          uint32_t function, uint32_t argument, uint32_t count,
                          uint32_t result, uint32_t resume)
{
    if (process->frame != frame || frame->call_pending || function >= frame->slot_count ||
        result >= frame->slot_count || argument > frame->slot_count ||
        count > frame->slot_count - argument) {
        lisp_error(world, "program-error: invalid native call request");
        return LISP_ERROR;
    }
    if (lisp_native_next(world, frame, resume) != LISP_NEXT) {
        return LISP_ERROR;
    }
    frame->call_function = function;
    frame->first_argument = argument;
    frame->argument_count = count;
    frame->result_slot = result;
    frame->call_pending = true;
    return LISP_CALL;
}

uint32_t lisp_native_return(LispWorld *world, LispFrame *frame, uint32_t index)
{
    if (frame->values_slot != index) {
        frame->values = LISP_UNBOUND;
    }
    lisp_store(world, &frame->value, lisp_native_read_slot(world, frame, index));
    return world->error == NULL ? LISP_RETURN : LISP_ERROR;
}

static bool native_stack_room(void)
{
#ifdef LISP_HOST_COMPILER
    return false;
#else
    return __builtin_stackroom() != 0;
#endif
}

static void transfer_call(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (!frame->call_pending) {
        lisp_error(world, "program-error: native call without a request");
        return;
    }
    if (lisp_native_enter_slots(world, process, frame)) {
        frame->call_pending = false;
        return;
    }
    LispValue arguments = lisp_slot_arguments(world, frame);
    if (world->error != NULL) {
        return;
    }
    LispFrame *child = lisp_push_apply(world, process, frame->slots[frame->call_function], arguments);
    if (child != NULL) {
        child->return_slot = frame->result_slot;
    }
    frame->call_pending = false;
}

void lisp_native_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->transfer_mode == LISP_TRANSFER_RETURN) {
        lisp_return_values(world, process, frame->value, frame->values);
        return;
    }
    if (frame->continuation >= frame->entry_count || frame->entries[frame->continuation] == NULL) {
        lisp_error(world, "program-error: invalid native continuation");
        return;
    }
    if (!native_stack_room()) {
        lisp_error(world, "storage-condition: native stack reserve");
        return;
    }
    LispNativeEntry entry = frame->entries[frame->continuation];
    uint32_t action = entry(world, process, frame);
    if (world->error != NULL) {
        return;
    }
    if (frame->call_pending && action != LISP_CALL) {
        lisp_error(world, "program-error: unused native call request");
        return;
    }
    switch (action) {
    case LISP_NEXT:
        break;
    case LISP_CALL:
        transfer_call(world, process, frame);
        break;
    case LISP_RETURN:
        lisp_return_values(world, process, frame->value, frame->values);
        break;
    case LISP_YIELD:
        process->yield = true;
        break;
    default:
        lisp_error(world, "program-error: unsupported native action");
        break;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
