/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"

enum LoopPhase { LOOP_PARSE, LOOP_BIND, LOOP_SCAN, LOOP_BODY, LOOP_FINISH };

static void parse(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    LispValue header, init;
    if (!lisp_take(world, &slots[0], &header) || !lisp_take(world, &header, &slots[2]) ||
        !lisp_bindable(world, slots[2]) || !lisp_take(world, &header, &init) ||
        (header != LISP_NIL && !lisp_take(world, &header, &slots[3])) || header != LISP_NIL) {
        lisp_error(world, "program-error: malformed iteration binding");
        return;
    }
    lisp_store(world, &frame->specials, world->specials);
    frame->restores_specials = true;
    frame->phase = LOOP_BIND;
    lisp_push_eval(world, process, init, slots[1]);
}

static void bind(LispWorld *world, LispFrame *frame)
{
    LispValue value = frame->value;
    if ((frame->mode & LISP_LOOP_COUNTED) != 0) {
        if ((value & 3u) != 0) {
            /* The compiled loop meets a bad count in its first (< index count) test. */
            bool stand_in = (frame->mode & LISP_LOOP_STAND_IN) != 0;
            lisp_error(world, stand_in ? "type-error: expected a fixnum"
                                       : "type-error: DOTIMES requires a fixnum");
            return;
        }
        int32_t count = lisp_number(value);
        frame->limit = count < 0 ? 0u : (uint32_t)count;
        value = lisp_fixnum(0);
        lisp_bind(world, frame->slots[2], value, &frame->slots[1]);
        frame->phase = LOOP_BODY;
    } else {
        lisp_store(world, &frame->slots[4], value);
        lisp_start_list_scan(world, frame, value);
        frame->phase = LOOP_SCAN;
    }
}

static void iterate(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    LispValue value = LISP_NIL;
    bool another = frame->index < frame->limit;
    if ((frame->mode & LISP_LOOP_COUNTED) != 0) {
        value = lisp_fixnum((int32_t)frame->index);
    } else if ((another && !lisp_take(world, &slots[4], &value)) ||
               (!another && slots[4] != LISP_NIL)) {
        lisp_error(world, "type-error: DOLIST input changed");
        return;
    }
    lisp_assign(world, slots[2], slots[1], value);
    if (!another) {
        frame->phase = LOOP_FINISH;
        lisp_push_eval(world, process, slots[3], slots[1]);
        return;
    }
    frame->index++;
    lisp_push_form(world, process, FRAME_SEQUENCE, slots[0], slots[1]);
}

void lisp_loop_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    switch (frame->phase) {
    case LOOP_PARSE:
        parse(world, process, frame);
        break;
    case LOOP_BIND:
        bind(world, frame);
        break;
    case LOOP_SCAN:
        if (lisp_list_scan_step(world, frame, "type-error: DOLIST requires a proper list")) {
            lisp_bind(world, frame->slots[2], LISP_NIL, &frame->slots[1]);
            frame->phase = LOOP_BODY;
        }
        break;
    case LOOP_BODY:
        iterate(world, process, frame);
        break;
    default:
        if ((frame->mode & LISP_LOOP_STAND_IN) != 0) {
            lisp_return_values(world, process, frame->value, frame->values);
        } else {
            lisp_return_frame(world, process, frame->value);
        }
        break;
    }
}


LispValue lisp_native_dolist_next(LispWorld *world, LispFrame *frame, uint32_t cursor,
                                 uint32_t count, uint32_t element)
{
    LispValue list = lisp_native_read_slot(world, frame, cursor);
    LispValue remaining = lisp_native_read_slot(world, frame, count);
    if (world->error != NULL) {
        return LISP_NIL;
    }
    if ((remaining & 3u) != 0 || lisp_number(remaining) < 0) {
        return lisp_error(world, "program-error: invalid DOLIST count");
    }
    if (remaining == lisp_fixnum(0) && list == LISP_NIL) {
        lisp_native_write_slot(world, frame, element, LISP_NIL);
        return LISP_NIL;
    }
    const LispValue *pair = lisp_pair(world, list);
    if (remaining == lisp_fixnum(0) || pair == NULL) {
        return lisp_error(world, "type-error: DOLIST input changed");
    }
    lisp_native_write_slot(world, frame, cursor, pair[1]);
    lisp_native_write_slot(world, frame, count, remaining - lisp_fixnum(1));
    lisp_native_write_slot(world, frame, element, pair[0]);
    return LISP_TRUE;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
