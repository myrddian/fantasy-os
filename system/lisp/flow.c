/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"

bool lisp_next_form(LispWorld *world, LispFrame *frame, LispValue *form,
                    const char *error)
{
    LispValue *rest = &frame->slots[0];
    if (frame->index == frame->limit && *rest == LISP_NIL) {
        return false;
    }
    if (frame->index >= frame->limit || !lisp_take(world, rest, form)) {
        lisp_error(world, error);
        return false;
    }
    frame->index++;
    if ((frame->index == frame->limit) != (*rest == LISP_NIL)) {
        lisp_error(world, error);
        return false;
    }
    return true;
}

enum FlowPhase { FLOW_START, FLOW_SCAN, FLOW_BODY };

void lisp_start_list_scan(LispWorld *world, LispFrame *frame, LispValue list)
{
    lisp_store(world, &frame->slots[6], list);
    lisp_store(world, &frame->slots[7], list);
    frame->index = 0;
    frame->limit = 0;
}

bool lisp_list_scan_step(LispWorld *world, LispFrame *frame, const char *error)
{
    LispValue *slow = &frame->slots[6], *fast = &frame->slots[7];
    if (*slow == LISP_NIL) {
        *fast = LISP_NIL;
        return true;
    }
    LispValue ignored;
    if (frame->limit == 0xffffffffu || !lisp_take(world, slow, &ignored)) {
        lisp_error(world, error);
        return false;
    }
    frame->limit++;
    if (lisp_take(world, fast, &ignored)) {
        lisp_take(world, fast, &ignored);
    }
    if (*slow != LISP_NIL && *slow == *fast) {
        lisp_error(world, error);
        return false;
    }
    if (*slow == LISP_NIL) {
        *fast = LISP_NIL;
        return true;
    }
    return false;
}

static bool proper_forms(LispWorld *world, LispFrame *frame)
{
    if (frame->phase == FLOW_START) {
        lisp_start_list_scan(world, frame, frame->slots[0]);
        frame->phase = FLOW_SCAN;
    }
    return lisp_list_scan_step(world, frame, "program-error: expected a proper form list");
}

static void sequence(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (frame->phase != FLOW_BODY) {
        if (!proper_forms(world, frame)) {
            return;
        }
        frame->phase = FLOW_BODY;
        frame->value = LISP_NIL;
    }
    LispValue form;
    if (!lisp_next_form(world, frame, &form, "program-error: form list changed")) {
        lisp_return_values(world, process, frame->value, frame->values);
    } else if (slots[0] == LISP_NIL && !frame->restores_specials) {
        lisp_frame_begin(world, frame, FRAME_EVAL, form, slots[1]);
    } else {
        lisp_push_eval(world, process, form, slots[1]);
    }
}

static void conditional(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (frame->phase == 0) {
        LispValue condition;
        if (!lisp_take(world, &slots[0], &condition) ||
            !lisp_take(world, &slots[0], &slots[2]) ||
            (slots[0] != LISP_NIL && !lisp_take(world, &slots[0], &slots[3])) ||
            slots[0] != LISP_NIL) {
            lisp_error(world, "program-error: IF takes two or three forms");
            return;
        }
        frame->phase = 1;
        lisp_push_eval(world, process, condition, slots[1]);
    } else {
        lisp_frame_begin(world, frame, FRAME_EVAL, slots[frame->value == LISP_NIL ? 3 : 2],
                         slots[1]);
    }
}

static void boolean_forms(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    bool conjunction = frame->mode != 0;
    if (frame->phase != FLOW_BODY) {
        if (!proper_forms(world, frame)) {
            return;
        }
        frame->phase = FLOW_BODY;
        frame->value = conjunction ? LISP_TRUE : LISP_NIL;
    }
    LispValue form;
    if ((frame->value == LISP_NIL) == conjunction ||
        !lisp_next_form(world, frame, &form, "program-error: form list changed")) {
        lisp_return_frame(world, process, frame->value);
    } else if (slots[0] == LISP_NIL) {
        lisp_frame_begin(world, frame, FRAME_EVAL, form, slots[1]);
    } else {
        lisp_push_eval(world, process, form, slots[1]);
    }
}

static void when_forms(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (frame->phase == 0) {
        LispValue condition;
        if (!lisp_take(world, &slots[0], &condition)) {
            lisp_error(world, "program-error: expected a condition form");
            return;
        }
        frame->phase = 1;
        lisp_push_eval(world, process, condition, slots[1]);
    } else if ((frame->value != LISP_NIL) == (frame->mode != 0)) {
        lisp_return_frame(world, process, LISP_NIL);
    } else {
        lisp_frame_begin(world, frame, FRAME_SEQUENCE, slots[0], slots[1]);
    }
}

static void cond_forms(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (frame->phase != FLOW_BODY) {
        if (!proper_forms(world, frame)) {
            return;
        }
        frame->phase = FLOW_BODY;
        frame->value = LISP_NIL;
    }
    if (frame->value != LISP_NIL) {
        if (slots[2] == LISP_NIL) {
            lisp_return_frame(world, process, frame->value);
        } else {
            lisp_frame_begin(world, frame, FRAME_SEQUENCE, slots[2], slots[1]);
        }
        return;
    }
    LispValue form;
    if (!lisp_next_form(world, frame, &slots[2], "program-error: COND clauses changed")) {
        lisp_return_frame(world, process, LISP_NIL);
    } else if (!lisp_take(world, &slots[2], &form)) {
        lisp_error(world, "program-error: expected a COND clause");
    } else {
        lisp_push_eval(world, process, form, slots[1]);
    }
}

void lisp_flow_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    switch (frame->kind) {
    case FRAME_IF:
        conditional(world, process, frame);
        break;
    case FRAME_SEQUENCE:
        sequence(world, process, frame);
        break;
    case FRAME_BOOLEAN:
        boolean_forms(world, process, frame);
        break;
    case FRAME_WHEN:
        when_forms(world, process, frame);
        break;
    case FRAME_COND:
        cond_forms(world, process, frame);
        break;
    default:
        lisp_error(world, "program-error: unexpected continuation kind");
        break;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
