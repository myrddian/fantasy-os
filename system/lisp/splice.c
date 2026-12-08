/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"

enum SplicePhase { SPLICE_SCAN, SPLICE_LAST, SPLICE_TAIL, SPLICE_PREFIX };

void lisp_begin_splice(LispWorld *world, LispFrame *frame)
{
    LispValue args = frame->slots[1], function;
    uint32_t indirect = frame->index;
    if (!lisp_take(world, &args, &function) || args == LISP_NIL) {
        lisp_error(world, "program-error: APPLY requires a function and a list");
        return;
    }
    lisp_frame_begin(world, frame, FRAME_SPLICE, args, function);
    frame->mode = indirect;
    lisp_store(world, &frame->slots[3], args);
    lisp_start_list_scan(world, frame, args);
}

static void select_tail(LispWorld *world, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (!lisp_next_form(world, frame, &slots[2], "program-error: APPLY arguments changed")) {
        return;
    }
    if (frame->index == frame->limit) {
        lisp_store(world, &slots[0], slots[3]);
        slots[3] = LISP_NIL;
        slots[5] = lisp_fixnum((int32_t)(frame->limit - 1u));
        lisp_start_list_scan(world, frame, slots[2]);
        frame->phase = SPLICE_TAIL;
    }
}

static void copy_prefix(LispWorld *world, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    LispValue item;
    if (!lisp_take(world, &slots[0], &item)) {
        lisp_error(world, "program-error: APPLY arguments changed");
        return;
    }
    if (frame->index != frame->limit) {
        LispValue cell = lisp_cons(world, item, LISP_NIL);
        if (world->error != NULL) {
            return;
        }
        if (slots[3] == LISP_NIL) {
            lisp_store(world, &slots[3], cell);
        } else {
            lisp_store(world, &lisp_pair(world, slots[4])[1], cell);
        }
        lisp_store(world, &slots[4], cell);
        frame->index++;
        return;
    }
    if (slots[0] != LISP_NIL || item != slots[2]) {
        lisp_error(world, "program-error: APPLY arguments changed");
        return;
    }
    if (slots[3] == LISP_NIL) {
        lisp_store(world, &slots[3], slots[2]);
    } else {
        lisp_store(world, &lisp_pair(world, slots[4])[1], slots[2]);
    }
    uint32_t indirect = frame->mode;
    lisp_frame_begin(world, frame, FRAME_APPLY, slots[1], slots[3]);
    frame->index = indirect;
}

void lisp_splice_step(LispWorld *world, LispFrame *frame)
{
    switch (frame->phase) {
    case SPLICE_SCAN:
        if (lisp_list_scan_step(world, frame, "program-error: APPLY requires a function and a list")) {
            frame->phase = SPLICE_LAST;
        }
        break;
    case SPLICE_LAST:
        select_tail(world, frame);
        break;
    case SPLICE_TAIL:
        if (lisp_list_scan_step(world, frame, "type-error: APPLY requires a proper list")) {
            frame->limit = (uint32_t)lisp_number(frame->slots[5]);
            frame->phase = SPLICE_PREFIX;
        }
        break;
    default:
        copy_prefix(world, frame);
        break;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
