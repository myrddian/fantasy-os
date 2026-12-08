/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "arguments.h"

enum ArgumentSlot {
    ACTUALS = 2, FORMALS, KEY_START, ACTUAL_COUNT, KEY_NAME, KEY_VALUE
};

void lisp_begin_arguments(LispWorld *world, LispFrame *frame, LispValue params, LispValue arguments)
{
    lisp_store(world, &frame->slots[ACTUALS], arguments);
    lisp_store(world, &frame->slots[FORMALS], params);
    frame->mode = REQUIRED;
    frame->phase = BODY_SCAN;
    lisp_start_list_scan(world, frame, arguments);
}

static bool take_actual(LispWorld *world, LispFrame *frame, LispValue *value)
{
    LispValue *slots = frame->slots;
    if (slots[ACTUAL_COUNT] == lisp_fixnum(0) && slots[ACTUALS] == LISP_NIL) {
        return false;
    }
    if (slots[ACTUAL_COUNT] == lisp_fixnum(0) || !lisp_take(world, &slots[ACTUALS], value)) {
        lisp_error(world, "program-error: argument list changed");
        return false;
    }
    slots[ACTUAL_COUNT] -= 4u;
    return true;
}

static void prepare_defaults(LispFrame *frame)
{
    /* Pending name, initializer and actual argument slots now hold a complete plan.
     * No lookup from a mutable APPLY tail is needed once defaults start running. */
    for (uint32_t i = ACTUALS; i < LISP_INPUT_BASE; i++) {
        frame->slots[i] = LISP_NIL;
    }
    frame->index = LISP_INPUT_BASE;
    frame->phase = BODY_BIND;
}

static void set_parameter(LispWorld *world, LispFrame *frame, LispValue form, LispParameterMode mode)
{
    LispParameter input;
    if (mode == AFTER_REST || frame->limit + INPUT_WORDS > frame->slot_count ||
        !lisp_expand_parameter(world, form, mode, &input)) {
        lisp_error(world, "program-error: malformed lambda list");
        return;
    }
    LispValue value = LISP_UNBOUND;
    if (mode == REST) {
        value = frame->slots[ACTUALS];
        frame->mode = AFTER_REST;
    } else if (mode != KEY && !take_actual(world, frame, &value) && mode == REQUIRED) {
        lisp_error(world, "program-error: missing argument");
        return;
    }
    LispValue *plan = frame->slots + frame->limit;
    lisp_store(world, &plan[INPUT_NAME], input.name);
    lisp_store(world, &plan[INPUT_INIT], input.init);
    lisp_store(world, &plan[INPUT_SUPPLIED], input.supplied);
    lisp_store(world, &plan[INPUT_VALUE], value);
    frame->limit += INPUT_WORDS;
}

static void next_formal(LispWorld *world, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    LispParameterMode mode = (LispParameterMode)frame->mode;
    if (slots[FORMALS] == LISP_NIL) {
        if (mode == KEY) {
            frame->phase = BODY_KEYWORD;
        } else if (mode == REST) {
            lisp_error(world, "program-error: malformed lambda list");
        } else if (mode != AFTER_REST &&
                   (slots[ACTUALS] != LISP_NIL || slots[ACTUAL_COUNT] != lisp_fixnum(0))) {
            lisp_error(world, "program-error: too many arguments");
        } else {
            prepare_defaults(frame);
        }
        return;
    }
    LispValue form;
    bool marker;
    if (!lisp_take(world, &slots[FORMALS], &form) ||
        !lisp_parameter_marker(world, form, &mode, &marker)) {
        lisp_error(world, "program-error: malformed lambda list");
        return;
    }
    frame->mode = mode;
    if (!marker) {
        set_parameter(world, frame, form, mode);
    } else if (mode == KEY) {
        slots[KEY_START] = lisp_fixnum((int32_t)frame->limit);
    }
}

static void next_keyword(LispWorld *world, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (slots[ACTUALS] == LISP_NIL && slots[ACTUAL_COUNT] == lisp_fixnum(0)) {
        prepare_defaults(frame);
        return;
    }
    if (!take_actual(world, frame, &slots[KEY_NAME]) ||
        !take_actual(world, frame, &slots[KEY_VALUE])) {
        lisp_error(world, "program-error: malformed keyword arguments");
        return;
    }
    const LispValue *symbol = lisp_object(world, slots[KEY_NAME], LISP_SYMBOL);
    if (symbol == NULL || symbol[LISP_SYM_PACKAGE] != LISP_KEYWORD_PACKAGE) {
        lisp_error(world, "program-error: unknown keyword argument");
        return;
    }
    frame->index = (uint32_t)lisp_number(slots[KEY_START]);
    frame->phase = BODY_KEY_MATCH;
}

static void match_keyword(LispWorld *world, LispFrame *frame)
{
    if (frame->index >= frame->limit) {
        lisp_error(world, "program-error: unknown keyword argument");
        return;
    }
    LispValue *plan = frame->slots + frame->index;
    LispValue *slots = frame->slots;
    if (lisp_same_name(world, slots[KEY_NAME], plan[INPUT_NAME])) {
        if (plan[INPUT_VALUE] == LISP_UNBOUND) {
            lisp_store(world, &plan[INPUT_VALUE], slots[KEY_VALUE]);
        }
        frame->phase = BODY_KEYWORD;
    } else {
        frame->index += INPUT_WORDS;
    }
}

void lisp_argument_plan_step(LispWorld *world, LispFrame *frame)
{
    switch (frame->phase) {
    case BODY_SCAN:
        if (lisp_list_scan_step(world, frame, "program-error: expected a proper argument list")) {
            frame->slots[ACTUAL_COUNT] = lisp_fixnum((int32_t)frame->limit);
            frame->limit = LISP_INPUT_BASE;
            frame->phase = BODY_FORMALS;
        }
        break;
    case BODY_FORMALS:
        next_formal(world, frame);
        break;
    case BODY_KEYWORD:
        next_keyword(world, frame);
        break;
    default:
        match_keyword(world, frame);
        break;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
