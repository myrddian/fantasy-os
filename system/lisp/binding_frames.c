/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"

static void function_body(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->phase < BODY_BIND) {
        lisp_argument_plan_step(world, frame);
        return;
    }
    if (frame->index == frame->limit) {
        lisp_frame_begin(world, frame, FRAME_SEQUENCE, frame->slots[0], frame->slots[1]);
        return;
    }
    LispValue *input = frame->slots + frame->index;
    bool supplied = input[INPUT_VALUE] != LISP_UNBOUND;
    if (!supplied && frame->phase == BODY_BIND) {
        frame->phase = BODY_DEFAULT;
        lisp_push_eval(world, process, input[INPUT_INIT], frame->slots[1]);
        return;
    }
    LispValue value = supplied ? input[INPUT_VALUE] : frame->value;
    if (!lisp_bind_in_scope(world, input[INPUT_NAME], value, frame->scope, &frame->slots[1])) {
        return;
    }
    if (input[INPUT_SUPPLIED] != LISP_NIL &&
        !lisp_bind_in_scope(world, input[INPUT_SUPPLIED], supplied ? LISP_TRUE : LISP_NIL,
                            frame->scope, &frame->slots[1])) {
        return;
    }
    frame->index += INPUT_WORDS;
    frame->phase = BODY_BIND;
}

enum LetPhase { LET_START, LET_SCAN, LET_CLEAR, LET_CHECK, LET_PROBE,
                LET_INPUT, LET_BIND, LET_PARALLEL };

static void let_record(LispWorld *world, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (lisp_append_binding(world, &slots[6], &slots[7], slots[3], frame->value)) {
        frame->phase = LET_CHECK;
    }
}

static void let_validate(LispWorld *world, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (frame->phase == LET_PROBE) {
        if (lisp_probe_binding_name(world, frame, slots[3])) {
            let_record(world, frame);
        }
        return;
    }
    if (frame->limit == 0 && slots[2] == LISP_NIL) {
        lisp_release_binding_names(frame);
        lisp_store(world, &slots[2], slots[6]);
        slots[6] = LISP_NIL;
        slots[7] = LISP_NIL;
        lisp_store(world, &slots[4], slots[1]);
        lisp_store(world, &frame->specials, world->specials);
        frame->restores_specials = true;
        frame->phase = LET_INPUT;
        return;
    }
    LispValue binding;
    if (frame->limit == 0 || !lisp_take(world, &slots[2], &binding)) {
        lisp_error(world, "program-error: expected a binding list");
        return;
    }
    frame->limit--;
    if (!lisp_unpack_binding(world, binding, &slots[3], &frame->value)) {
        lisp_error(world, "program-error: malformed LET binding");
    } else if (frame->mode != 0) {
        let_record(world, frame);
    } else {
        lisp_begin_binding_probe(frame, slots[3]);
        frame->phase = LET_PROBE;
    }
}

static void let_prepare(LispWorld *world, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    switch (frame->phase) {
    case LET_START:
        if (!lisp_take(world, &slots[0], &slots[2])) {
            lisp_error(world, "program-error: LET requires bindings");
            return;
        }
        if (lisp_special_declarations(world, &slots[0], &frame->scope)) {
            lisp_start_list_scan(world, frame, slots[2]);
            frame->phase = LET_SCAN;
        }
        break;
    case LET_SCAN:
        if (lisp_list_scan_step(world, frame, "program-error: expected a binding list")) {
            if (frame->mode != 0 || frame->limit == 0) {
                frame->phase = LET_CHECK;
            } else if (lisp_prepare_binding_names(world, frame)) {
                frame->phase = LET_CLEAR;
            }
        }
        break;
    case LET_CLEAR:
        if (lisp_clear_binding_names(frame)) {
            frame->phase = LET_CHECK;
        }
        break;
    default:
        let_validate(world, frame);
        break;
    }
}

static void let_bindings(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (frame->phase < LET_INPUT) {
        let_prepare(world, frame);
        return;
    }
    if (frame->phase == LET_BIND) {
        if (frame->mode != 0) {
            lisp_bind_in_scope(world, slots[3], frame->value, frame->scope, &slots[4]);
        } else if (lisp_reserve(world, 2, 0)) {
            LispValue entry = lisp_cons(world, slots[3], frame->value);
            lisp_store(world, &slots[5], lisp_cons(world, entry, slots[5]));
        }
        frame->phase = LET_INPUT;
        return;
    }
    LispValue entry;
    if (frame->phase == LET_PARALLEL) {
        if (lisp_take(world, &slots[5], &entry)) {
            const LispValue *pair = lisp_pair(world, entry);
            lisp_bind_in_scope(world, pair[0], pair[1], frame->scope, &slots[4]);
        } else if (lisp_mark_special_references(world, frame->scope, &slots[4])) {
            lisp_frame_begin(world, frame, FRAME_SEQUENCE, slots[0], slots[4]);
        }
        return;
    }
    if (lisp_take(world, &slots[2], &entry)) {
        const LispValue *pair = lisp_pair(world, entry);
        lisp_store(world, &slots[3], pair[0]);
        frame->phase = LET_BIND;
        lisp_push_eval(world, process, pair[1], slots[frame->mode == 0 ? 1 : 4]);
    } else {
        frame->phase = LET_PARALLEL;
    }
}

enum SetqPhase { SETQ_START, SETQ_SCAN, SETQ_CHECK, SETQ_VALUE, SETQ_ASSIGN };

/* A proper (name form) is its entire assignment plan. Capture the target before evaluating
 * the RHS, which may yield or mutate the source list. */
static bool setq_single(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    const LispValue *first = lisp_pair(world, slots[0]);
    const LispValue *last = first == NULL ? NULL : lisp_pair(world, first[1]);
    if (last == NULL || last[1] != LISP_NIL || !lisp_bindable(world, first[0])) {
        return false;
    }
    lisp_store(world, &slots[2], first[0]);
    frame->phase = SETQ_ASSIGN;
    lisp_push_eval(world, process, last[0], slots[1]);
    slots[0] = LISP_NIL;
    return true;
}

static void setq_prepare(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    switch (frame->phase) {
    case SETQ_START:
        if (setq_single(world, process, frame)) {
            return;
        }
        lisp_start_list_scan(world, frame, slots[0]);
        frame->phase = SETQ_SCAN;
        return;
    case SETQ_SCAN:
        if (lisp_list_scan_step(world, frame, "program-error: malformed SETQ")) {
            frame->phase = SETQ_CHECK;
        }
        return;
    default:
        break;
    }
    if (frame->limit == 0 && slots[0] == LISP_NIL) {
        lisp_store(world, &slots[0], slots[4]);
        slots[4] = LISP_NIL;
        slots[5] = LISP_NIL;
        frame->value = LISP_NIL;
        frame->phase = SETQ_VALUE;
        return;
    }
    if (frame->limit < 2 || !lisp_take(world, &slots[0], &slots[2]) ||
        !lisp_bindable(world, slots[2]) ||
        !lisp_take(world, &slots[0], &frame->value)) {
        lisp_error(world, "program-error: malformed SETQ");
        return;
    }
    frame->limit -= 2u;
    lisp_append_binding(world, &slots[4], &slots[5], slots[2], frame->value);
}

static void setq(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (frame->phase < SETQ_VALUE) {
        setq_prepare(world, process, frame);
        return;
    }
    if (frame->phase == SETQ_ASSIGN) {
        lisp_assign(world, slots[2], slots[1], frame->value);
    }
    LispValue entry;
    if (lisp_take(world, &slots[0], &entry)) {
        const LispValue *pair = lisp_pair(world, entry);
        lisp_store(world, &slots[2], pair[0]);
        frame->phase = SETQ_ASSIGN;
        lisp_push_eval(world, process, pair[1], slots[1]);
    } else {
        lisp_return_frame(world, process, frame->value);
    }
}

static void special(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (frame->phase == 0) {
        LispValue init = LISP_NIL, doc;
        bool always = frame->mode != 0;
        if (!lisp_take(world, &slots[0], &slots[2]) || !lisp_bindable(world, slots[2])) {
            lisp_error(world, "program-error: expected a special variable");
            return;
        }
        bool initialize = slots[0] != LISP_NIL;
        if ((always || initialize) && !lisp_take(world, &slots[0], &init)) {
            lisp_error(world, "program-error: missing special initializer");
            return;
        }
        if (slots[0] != LISP_NIL &&
            (!lisp_take(world, &slots[0], &doc) || lisp_object(world, doc, LISP_STRING) == NULL ||
             slots[0] != LISP_NIL)) {
            lisp_error(world, "program-error: malformed special declaration");
            return;
        }
        if (initialize && (always || lisp_special_unbound(world, slots[2]))) {
            frame->phase = 1;
            lisp_push_eval(world, process, init, slots[1]);
            return;
        }
    }
    lisp_proclaim_special(world, slots[2], frame->value, frame->phase != 0);
    lisp_return_frame(world, process, slots[2]);
}

void lisp_binding_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    switch (frame->kind) {
    case FRAME_BODY:
        function_body(world, process, frame);
        break;
    case FRAME_LET:
        let_bindings(world, process, frame);
        break;
    case FRAME_SETQ:
        setq(world, process, frame);
        break;
    default:
        special(world, process, frame);
        break;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
